"""Messages between bridge and portal, see Docs/Markdown/protokoll.md."""

import binascii
import struct
from dataclasses import dataclass
from enum import IntEnum

from cobs import cobs

VERSION = 1
MAX_MESSAGE = 244
ID_EXT = 0x80000000

_LEN_MASK, _EXT, _RTR, _TX = 0x0F, 0x10, 0x20, 0x40


class Type(IntEnum):
    INFO = 0x01
    FRAMES = 0x02
    STATUS = 0x03
    RESULT = 0x04
    HELLO = 0x81
    KEEPALIVE = 0x82
    ALLOW = 0x83
    ARM = 0x84
    LOCK = 0x85
    SEND = 0x86


class Code(IntEnum):
    OK = 0
    LOCKED = 1
    ID_NOT_ALLOWED = 2
    RATE = 3
    INVALID = 4
    BUS_SILENT = 5
    LIST_EMPTY = 6
    LOCK_FIRST = 7
    NO_SESSION = 8
    CAN_ERROR = 9
    VERSION = 10
    TX_STUCK = 11


class State(IntEnum):
    LISTEN_ONLY = 0
    WRITE = 1
    FAULT = 2


class ProtocolError(Exception):
    """The message does not follow the protocol."""


@dataclass(frozen=True, slots=True)
class Frame:
    id: int
    data: bytes = b""
    ext: bool = False
    rtr: bool = False
    tx: bool = False
    time_us: int = 0
    length: int = 0  # requested length of an RTR frame

    @property
    def info(self) -> int:
        length = self.length if self.rtr else len(self.data)
        return length | (_EXT if self.ext else 0) | (_RTR if self.rtr else 0)


@dataclass(frozen=True, slots=True)
class Info:
    simulated: bool
    firmware: str
    bitrate: int
    boot_id: int
    max_ids: int
    max_per_id: int
    max_total: int
    max_arm_s: int


@dataclass(frozen=True, slots=True)
class Frames:
    sent_before: int
    dropped: int
    frames: list[Frame]


@dataclass(frozen=True, slots=True)
class Status:
    state: State
    reason: int
    bus: int
    tec: int
    rec: int
    n_allow: int
    remaining_ms: int
    rx_total: int
    sent: int
    dropped: int
    overruns: int
    tx_ok: int
    tx_err: int


@dataclass(frozen=True, slots=True)
class Result:
    seq: int
    type: int
    code: Code


def encode(msg_type: Type, seq: int, payload: bytes = b"") -> bytes:
    return struct.pack("<BBH", VERSION, msg_type, seq & 0xFFFF) + payload


def allow_payload(entries: list[tuple[int, bool, int]]) -> bytes:
    """Entries are (id, 29 bit, frames per second)."""
    return b"".join(
        struct.pack("<IH", can_id | (ID_EXT if ext else 0), rate) for can_id, ext, rate in entries
    )


def arm_payload(seconds: int, silent_bus: bool) -> bytes:
    return struct.pack("<HB", seconds, 1 if silent_bus else 0)


def send_payload(frame: Frame) -> bytes:
    return struct.pack("<BI", frame.info, frame.id) + (b"" if frame.rtr else frame.data)


def decode(message: bytes) -> Info | Frames | Status | Result:
    try:
        version, msg_type, _seq = struct.unpack_from("<BBH", message)
        if version != VERSION:
            raise ProtocolError(f"Protokollversion {version}, erwartet {VERSION}")
        payload = message[4:]
        if msg_type == Type.INFO:
            flags, a, b, c, *rest = struct.unpack("<BBBBIIBHHH", payload)
            return Info(bool(flags & 1), f"{a}.{b}.{c}", *rest)
        if msg_type == Type.STATUS:
            state, *rest = struct.unpack("<BBBBBBIIIIIII", payload)
            return Status(State(state), *rest)
        if msg_type == Type.RESULT:
            seq, cmd_type, code = struct.unpack("<HBB", payload)
            return Result(seq, cmd_type, Code(code))
        if msg_type == Type.FRAMES:
            return _decode_frames(payload)
    except (struct.error, ValueError) as error:
        raise ProtocolError(f"Nachricht nicht lesbar: {error}") from error
    raise ProtocolError(f"Unbekannter Nachrichtentyp 0x{msg_type:02x}")


def _decode_frames(payload: bytes) -> Frames:
    base_us, sent_before, dropped = struct.unpack_from("<QII", payload)
    pos = 16
    frames = []
    while pos < len(payload):
        info, dt = struct.unpack_from("<BH", payload, pos)
        ext, rtr, length = bool(info & _EXT), bool(info & _RTR), info & _LEN_MASK
        (can_id,) = struct.unpack_from("<I" if ext else "<H", payload, pos + 3)
        pos += 7 if ext else 5
        data = b"" if rtr else payload[pos : pos + length]
        if length > 8 or (not rtr and len(data) != length):
            raise ValueError("Rahmen abgeschnitten")
        pos += len(data)
        frames.append(Frame(can_id, data, ext, rtr, bool(info & _TX), base_us + dt, length))
    return Frames(sent_before, dropped, frames)


def frame_stream(message: bytes) -> bytes:
    """Wraps a message for a byte stream (USB)."""
    crc = struct.pack("<H", binascii.crc_hqx(message, 0))
    return b"\0" + cobs.encode(message + crc) + b"\0"


class StreamDecoder:
    """Finds messages in a byte stream and skips everything damaged."""

    def __init__(self) -> None:
        self._buffer = bytearray()
        self.errors = 0

    def feed(self, data: bytes) -> list[bytes]:
        *chunks, rest = (self._buffer + data).split(b"\0")
        self._buffer = rest[-2 * MAX_MESSAGE :]
        messages = []
        for chunk in chunks:
            if not chunk:
                continue
            try:
                raw = cobs.decode(bytes(chunk))
            except cobs.DecodeError:
                self.errors += 1
                continue
            if len(raw) > 2 and binascii.crc_hqx(raw[:-2], 0) == int.from_bytes(raw[-2:], "little"):
                messages.append(raw[:-2])
            else:
                self.errors += 1
        return messages
