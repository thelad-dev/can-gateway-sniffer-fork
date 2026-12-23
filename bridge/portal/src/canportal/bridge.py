"""Session with the bridge: connects, keeps alive, sends commands, counts losses."""

import asyncio
import logging
import time
from collections.abc import Callable
from dataclasses import dataclass, field

from . import protocol
from .links import Link, LinkError
from .protocol import Code, Frame, Frames, Info, ProtocolError, Result, State, Status, Type

log = logging.getLogger(__name__)

KEEPALIVE_S = 0.5
SILENCE_S = 2.0  # STATUS comes every 250 ms
RETRY_S = 2.0
COMMAND_TIMEOUT_S = 1.0


@dataclass
class Losses:
    """Frames that did not make it to the portal, since the portal started."""

    controller: int = 0  # overruns of the CAN controller, each at least one frame
    firmware: int = 0  # queue in the firmware full
    link: int = 0  # lost between bridge and portal
    interruptions: int = 0  # lost connections; what passed by meanwhile is unknown


def _ahead(counter: int, known: int) -> int:
    """How far a 32-bit counter of the bridge is ahead, 0 if it is behind."""
    distance = (counter - known) % 2**32
    return distance if distance < 2**31 else 0


@dataclass
class _Session:
    position: int = 0  # frames the bridge sent and the portal accounted for
    dropped: int = 0
    overruns: int | None = None
    pending: dict[int, asyncio.Future[Code]] = field(default_factory=dict)


class Bridge:
    def __init__(
        self,
        link: Link,
        on_frames: Callable[[list[tuple[float, Frame]]], None],
        on_change: Callable[[], None] = lambda: None,
    ) -> None:
        self.link = link
        self.info: Info | None = None  # set only while a device answers
        self.status: Status | None = None
        self.problem = "Verbindung wird aufgebaut"
        self.losses = Losses()
        self.received = 0
        self._on_frames = on_frames
        self._on_change = on_change
        self._session = _Session()
        self._seq = 0
        self._closed: asyncio.Event = asyncio.Event()
        self._last_message = 0.0
        self._clock_offset: float | None = None

    @property
    def connected(self) -> bool:
        return self.info is not None and self.status is not None

    @property
    def writable(self) -> bool:
        return self.status is not None and self.status.state == State.WRITE

    # ------------------------------------------------------------ session --

    async def run(self) -> None:
        """Runs until cancelled and connects again and again."""
        while True:
            try:
                await self._run_session()
            except LinkError as error:
                self._set_problem(str(error))
            finally:
                await self._end_session()
            await asyncio.sleep(RETRY_S)

    async def _run_session(self) -> None:
        self._closed = asyncio.Event()
        self._session = _Session()
        await self.link.open(self._on_message, self._on_closed)
        self._last_message = time.monotonic()
        while True:
            await self._post(Type.KEEPALIVE if self.info else Type.HELLO)
            try:
                await asyncio.wait_for(self._closed.wait(), KEEPALIVE_S)
                return
            except TimeoutError:
                pass
            if time.monotonic() - self._last_message > SILENCE_S:
                raise LinkError("Gerät antwortet nicht")

    async def _end_session(self) -> None:
        if self.connected:
            self.losses.interruptions += 1
            log.warning("Verbindung verloren: %s", self.problem)
        self.info = None
        self.status = None
        self._clock_offset = None
        for future in self._session.pending.values():
            if not future.done():
                future.set_exception(LinkError("Verbindung verloren"))
        await self.link.close()
        self._on_change()

    def _on_closed(self, reason: str) -> None:
        self._set_problem(reason)
        self._closed.set()

    def _set_problem(self, text: str) -> None:
        if text != self.problem:
            log.info("%s", text)
        self.problem = text

    # ------------------------------------------------------------ receive --

    def _on_message(self, raw: bytes) -> None:
        try:
            message = protocol.decode(raw)
        except ProtocolError as error:
            self._set_problem(str(error))
            return
        self._last_message = time.monotonic()
        match message:
            case Info():
                self.info = message
                self._session = _Session(pending=self._session.pending)
                self._set_problem("")
            case Result():
                self._handle_result(message)
            case Status() if self.info:
                self._handle_status(message)
            case Frames() if self.info:
                self._handle_frames(message)

    def _handle_result(self, result: Result) -> None:
        future = self._session.pending.pop(result.seq, None)
        if future and not future.done():
            future.set_result(result.code)
        elif result.code == Code.NO_SESSION and self.info:
            # It heard nothing for too long and has locked
            self._on_closed("Gerät hat die Sitzung beendet")
        elif result.code == Code.NO_SESSION and result.type == Type.HELLO:
            self._set_problem("Ein anderes Portal ist mit dem Gerät verbunden")

    def _handle_status(self, status: Status) -> None:
        changed = self.status is None or (self.status.state, self.status.n_allow) != (
            status.state,
            status.n_allow,
        )
        self._account(status.sent, status.dropped)
        if self._session.overruns is not None:
            self.losses.controller += _ahead(status.overruns, self._session.overruns)
        self._session.overruns = status.overruns
        self.status = status
        if changed:
            self._on_change()

    def _handle_frames(self, message: Frames) -> None:
        self._account(message.sent_before, message.dropped)
        self._session.position += len(message.frames)
        self.received += len(message.frames)
        if not message.frames:
            return
        if self._clock_offset is None:
            self._clock_offset = time.time() - message.frames[-1].time_us / 1e6
        self._on_frames([(self._clock_offset + f.time_us / 1e6, f) for f in message.frames])

    def _account(self, sent: int, dropped: int) -> None:
        missing = _ahead(sent, self._session.position)
        self.losses.link += missing
        self._session.position += missing
        missing = _ahead(dropped, self._session.dropped)
        self.losses.firmware += missing
        self._session.dropped += missing

    # ------------------------------------------------------------ commands --

    async def _post(self, msg_type: Type, payload: bytes = b"") -> int:
        seq = self._seq = (self._seq + 1) & 0xFFFF
        await self.link.send(protocol.encode(msg_type, seq, payload))
        return seq

    async def command(self, msg_type: Type, payload: bytes = b"") -> Code:
        """Raises LinkError if the bridge does not answer."""
        if not self.connected:
            raise LinkError("Kein Gerät verbunden")
        future: asyncio.Future[Code] = asyncio.get_running_loop().create_future()
        pending = self._session.pending
        seq = (self._seq + 1) & 0xFFFF
        pending[seq] = future
        try:
            await self._post(msg_type, payload)
            return await asyncio.wait_for(future, COMMAND_TIMEOUT_S)
        except TimeoutError as error:
            raise LinkError("Gerät hat nicht geantwortet, Ausgang unbekannt") from error
        finally:
            pending.pop(seq, None)
