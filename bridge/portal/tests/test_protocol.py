import re
from pathlib import Path

import pytest

from canportal import protocol
from canportal.protocol import Code, Frame, State, Type

VECTORS = Path(__file__).parents[2] / "protocol" / "vectors.h"


@pytest.fixture(scope="module")
def vectors():
    found = {
        name: bytes.fromhex("".join(re.findall(r'"([0-9a-f]+)"', body)))
        for name, body in re.findall(r"^VECTOR\((\w+),(.*?)\)", VECTORS.read_text(), re.S | re.M)
    }
    assert len(found) == 10
    return found


def test_decode(vectors):
    info = protocol.decode(vectors["VEC_INFO"])
    assert info == protocol.Info(True, "1.2.3", 500000, 0x11223344, 16, 100, 200, 300)

    status = protocol.decode(vectors["VEC_STATUS"])
    assert status == protocol.Status(State.WRITE, 2, 2, 1, 130, 2, 59000, 5000, 4990, 10, 1, 12, 2)

    assert protocol.decode(vectors["VEC_RESULT"]) == protocol.Result(
        513, Type.SEND, Code.ID_NOT_ALLOWED
    )

    base = 0x100000005
    frames = protocol.decode(vectors["VEC_FRAMES"])
    assert (frames.sent_before, frames.dropped) == (1000, 3)
    assert frames.frames == [
        Frame(0x123, b"\xaa\xbb", time_us=base, length=2),
        Frame(0x1ABCDE01, b"\x7f", ext=True, tx=True, time_us=base + 300, length=1),
        Frame(0x7FF, rtr=True, time_us=base + 65535, length=4),
    ]


def test_encode(vectors):
    allow = protocol.allow_payload([(0x123, False, 10), (0x1ABCDE01, True, 1)])
    send = protocol.send_payload(Frame(0x123, b"\1\2\3"))
    assert protocol.encode(Type.HELLO, 1) == vectors["VEC_HELLO"]
    assert protocol.encode(Type.KEEPALIVE, 2) == vectors["VEC_KEEPALIVE"]
    assert protocol.encode(Type.ALLOW, 3, allow) == vectors["VEC_ALLOW"]
    assert protocol.encode(Type.ARM, 4, protocol.arm_payload(60, True)) == vectors["VEC_ARM"]
    assert protocol.encode(Type.LOCK, 5) == vectors["VEC_LOCK"]
    assert protocol.encode(Type.SEND, 6, send) == vectors["VEC_SEND"]


def test_malformed(vectors):
    for name in ("VEC_INFO", "VEC_FRAMES", "VEC_STATUS", "VEC_RESULT"):
        with pytest.raises(protocol.ProtocolError):
            protocol.decode(vectors[name][:-1])
    with pytest.raises(protocol.ProtocolError):
        protocol.decode(b"")
    with pytest.raises(protocol.ProtocolError, match="Protokollversion 2"):
        protocol.decode(b"\2" + vectors["VEC_INFO"][1:])


def test_stream_recovers():
    a, b, c = b"\0\1\0", b"second", bytes(range(240))
    stream = bytearray(protocol.frame_stream(a) + protocol.frame_stream(b))
    stream[8] ^= 0x40  # damages the second message
    stream += b"\5garbage" + protocol.frame_stream(c)
    decoder = protocol.StreamDecoder()
    messages = [m for byte in stream for m in decoder.feed(bytes([byte]))]
    assert messages == [a, c]
    assert decoder.errors == 2
