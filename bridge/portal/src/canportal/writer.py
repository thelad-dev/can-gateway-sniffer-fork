"""Everything that leads to a frame on the bus. The bridge has the last word on each of them."""

import asyncio
import contextlib
import json
import logging
import time
from collections import deque
from pathlib import Path

from . import protocol
from .bridge import Bridge
from .links import LinkError
from .protocol import Code, Frame, Type

log = logging.getLogger(__name__)

MIN_PERIOD_MS = 11  # the bridge accepts at most 100 frames per second and ID
MAX_OUTSTANDING = 8

MESSAGES = {
    Code.OK: "OK",
    Code.LOCKED: "Schreiben ist gesperrt",
    Code.ID_NOT_ALLOWED: "Diese ID steht nicht auf der Liste erlaubter IDs",
    Code.RATE: "Obergrenze je Sekunde erreicht",
    Code.INVALID: "Das Gerät hält die Eingabe für ungültig",
    Code.BUS_SILENT: (
        "Bus ist stumm: In den letzten 2 Sekunden kam kein gültiger Rahmen. "
        "Verdrahtung, Bitrate und Taktjumper prüfen"
    ),
    Code.LIST_EMPTY: "Die Liste erlaubter IDs ist leer",
    Code.LOCK_FIRST: "Erst sperren, dann die Liste ändern",
    Code.NO_SESSION: "Keine Sitzung mit dem Gerät",
    Code.CAN_ERROR: "Der CAN-Controller meldet einen Fehler",
    Code.TX_STUCK: (
        "Ein früherer Rahmen kommt nicht auf den Bus. Vermutlich quittiert ihn kein anderer Knoten"
    ),
    Code.VERSION: "Firmware und Portal sprechen verschiedene Protokollversionen",
}


class Refused(Exception):
    """The command had no effect, the text says why."""


class NoAnswer(Refused):
    """Nobody knows if the command had an effect."""


class WriteLog:
    """Every frame that should be written, one JSON object per line."""

    def __init__(self, path: Path) -> None:
        self._file = path.open("a", encoding="utf-8")
        path.chmod(0o600)
        self.recent: deque[dict] = deque(maxlen=200)

    def add(self, event: str, frame: Frame | None = None, **details) -> None:
        """Raises Refused, because without a log entry nothing goes out."""
        entry = {"time": time.time(), "event": event, **details}
        if frame:
            entry |= {"id": frame.id, "ext": frame.ext, "rtr": frame.rtr, "data": frame.data.hex()}
        try:
            self._file.write(json.dumps(entry, ensure_ascii=False) + "\n")
            self._file.flush()
        except OSError as error:
            raise Refused(f"Schreibprotokoll nicht beschreibbar: {error.strerror}") from error
        self.recent.append(entry)

    def close(self) -> None:
        self._file.close()


class Writer:
    def __init__(self, bridge: Bridge, write_log: WriteLog) -> None:
        self._bridge = bridge
        self._log = write_log
        self._cyclic: dict[tuple[bool, int], tuple[dict, asyncio.Task]] = {}
        self._allow: list[dict] = []
        self.cyclic_error = ""

    @property
    def allow(self) -> list[dict]:
        """What the bridge has. It empties its list when a session ends."""
        status = self._bridge.status
        return self._allow if status and status.n_allow == len(self._allow) else []

    @property
    def cyclic(self) -> list[dict]:
        return [entry for entry, _ in self._cyclic.values()]

    async def _command(self, msg_type: Type, payload: bytes = b"") -> None:
        try:
            code = await self._bridge.command(msg_type, payload)
        except LinkError as error:
            raise NoAnswer(str(error)) from error
        if code != Code.OK:
            raise Refused(MESSAGES[code])

    async def _logged(self, msg_type: Type, payload: bytes, frame: Frame | None = None) -> None:
        try:
            await self._command(msg_type, payload)
        except Refused as refused:
            with contextlib.suppress(Refused):  # the reason is what counts here
                self._log.add("refused", frame, reason=str(refused))
            raise

    async def set_allow(self, entries: list[tuple[int, bool, int]], client: str) -> None:
        info = self._bridge.info
        if info and len(entries) > info.max_ids:
            raise Refused(f"Höchstens {info.max_ids} IDs")
        self._log.add("allow", client=client, entries=entries)
        try:
            await self._logged(Type.ALLOW, protocol.allow_payload(entries))
        except NoAnswer:
            self._allow = []  # the bridge has the old or the new list
            raise
        self._allow = [{"id": i, "ext": ext, "rate": rate} for i, ext, rate in entries]

    async def arm(self, seconds: int, silent_bus: bool, client: str) -> None:
        self._log.add("arm", client=client, seconds=seconds, silent_bus=silent_bus)
        self.cyclic_error = ""
        await self._logged(Type.ARM, protocol.arm_payload(seconds, silent_bus))

    async def lock(self, client: str) -> None:
        self.stop_cyclic()
        await self._command(Type.LOCK)
        self._log.add("lock", client=client)

    async def lock_unattended(self) -> None:
        """Nobody is left who could stop the writing."""
        try:
            await self.lock("Portal, kein Browser verbunden")
        except Refused as error:
            log.warning("Sperren ohne Browser: %s", error)
        else:
            self.cyclic_error = "Gesperrt, weil kein Browser mehr verbunden war"

    async def send(self, frame: Frame, client: str, cyclic: bool = False) -> None:
        self._log.add("request", frame, client=client, cyclic=cyclic)
        await self._logged(Type.SEND, protocol.send_payload(frame), frame)

    def on_frames(self, frames: list[tuple[float, Frame]]) -> None:
        for _, frame in frames:
            if frame.tx:
                try:
                    self._log.add("on_bus", frame)
                except Refused as error:
                    log.error("%s", error)

    # -------------------------------------------------------------- cyclic --

    def start_cyclic(self, frame: Frame, period_ms: int, client: str) -> None:
        if not self._bridge.writable:
            raise Refused(MESSAGES[Code.LOCKED])
        rate = next(
            (e["rate"] for e in self.allow if (e["id"], e["ext"]) == (frame.id, frame.ext)), 0
        )
        if not rate:
            raise Refused(MESSAGES[Code.ID_NOT_ALLOWED])
        # One more than needed, otherwise the slightest jitter exceeds the limit
        needed = 1000 // period_ms + 1
        if rate < needed:
            raise Refused(f"Für {period_ms} ms muss die Obergrenze bei {needed} je Sekunde liegen")
        self.stop_cyclic(frame.ext, frame.id)
        entry = {
            "id": frame.id,
            "ext": frame.ext,
            "data": frame.data.hex(),
            "period_ms": period_ms,
        }
        task = asyncio.create_task(self._run_cyclic(frame, period_ms / 1000, client))
        self._cyclic[(frame.ext, frame.id)] = (entry, task)
        self.cyclic_error = ""

    def stop_cyclic(self, ext: bool | None = None, can_id: int | None = None) -> None:
        keys = list(self._cyclic) if can_id is None else [(bool(ext), can_id)]
        for key in keys:
            if key in self._cyclic:
                self._cyclic.pop(key)[1].cancel()

    async def _run_cyclic(self, frame: Frame, period: float, client: str) -> None:
        """Ends with the first refusal, and with it when writing is locked again."""
        loop = asyncio.get_running_loop()
        due = loop.time()
        try:
            async with asyncio.TaskGroup() as group:
                outstanding: set[asyncio.Task] = set()
                while True:
                    if len(outstanding) >= MAX_OUTSTANDING:
                        raise Refused("Die Verbindung ist für diesen Abstand zu langsam")
                    task = group.create_task(self.send(frame, client, cyclic=True))
                    outstanding.add(task)
                    task.add_done_callback(outstanding.discard)
                    due = max(due + period, loop.time())
                    await asyncio.sleep(due - loop.time())
        except* Refused as errors:
            self.cyclic_error = f"0x{frame.id:X} angehalten: {errors.exceptions[0]}"
        finally:
            key = (frame.ext, frame.id)
            if key in self._cyclic and self._cyclic[key][1] is asyncio.current_task():
                del self._cyclic[key]
