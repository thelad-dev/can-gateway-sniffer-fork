"""The lock and the loss counters, tested on the firmware itself."""

import asyncio
import time

import pytest

from canportal import protocol
from canportal.links import LinkError
from canportal.protocol import Code, Frame, State, Type

FRAME = Frame(0x123, b"\1\2")


async def allow(bridge, *entries):
    return await bridge.command(Type.ALLOW, protocol.allow_payload(list(entries)))


async def arm(bridge, seconds=30, silent=False):
    return await bridge.command(Type.ARM, protocol.arm_payload(seconds, silent))


async def send(bridge, frame=FRAME):
    return await bridge.command(Type.SEND, protocol.send_payload(frame))


async def make_writable(recorder, seconds=30, rate=10):
    await recorder.until(lambda: recorder.frames)
    assert await allow(recorder.bridge, (0x123, False, rate)) == Code.OK
    assert await arm(recorder.bridge, seconds) == Code.OK
    await recorder.until(lambda: recorder.bridge.writable)


async def test_reads_and_marks_simulation(start_device, connect):
    recorder = await connect(await start_device())
    assert recorder.bridge.info.simulated
    assert recorder.bridge.status.state == State.LISTEN_ONLY
    await asyncio.sleep(1.1)
    ids = {(f.id, f.ext) for _, f in recorder.frames}
    assert ids == {(0x100, False), (0x210, False), (0x1ABCDE01, True), (0x3F0, False)}
    times = [t for t, f in recorder.frames if f.id == 0x100]
    assert len(times) == pytest.approx(110, abs=15)
    assert all(b > a for a, b in zip(times, times[1:], strict=False))
    assert abs(times[-1] - time.time()) < 0.5
    counters = [f.data[0] for _, f in recorder.frames if f.id == 0x100]
    assert all((b - a) % 256 == 1 for a, b in zip(counters, counters[1:], strict=False))
    assert vars(recorder.bridge.losses) == {
        "controller": 0,
        "firmware": 0,
        "link": 0,
        "interruptions": 0,
    }


async def test_starts_locked_with_empty_list(start_device, connect):
    recorder = await connect(await start_device())
    bridge = recorder.bridge
    await recorder.until(lambda: recorder.frames)
    assert bridge.status.n_allow == 0
    assert await send(bridge) == Code.LOCKED
    assert await arm(bridge) == Code.LIST_EMPTY
    assert await allow(bridge, (0x123, False, 10)) == Code.OK
    assert await send(bridge) == Code.LOCKED
    assert not any(f.tx for _, f in recorder.frames)


async def test_write_only_what_is_allowed(start_device, connect):
    recorder = await connect(await start_device())
    bridge = recorder.bridge
    await make_writable(recorder, rate=3)
    assert await send(bridge, Frame(0x124)) == Code.ID_NOT_ALLOWED
    assert await send(bridge, Frame(0x123, ext=True)) == Code.ID_NOT_ALLOWED
    codes = [await send(bridge) for _ in range(5)]
    assert codes == [Code.OK] * 3 + [Code.RATE] * 2
    await recorder.until(lambda: sum(f.tx for _, f in recorder.frames) == 3)
    assert {(f.id, f.data) for _, f in recorder.frames if f.tx} == {(0x123, b"\1\2")}
    assert await allow(bridge) == Code.LOCK_FIRST
    assert await bridge.command(Type.LOCK) == Code.OK
    assert await send(bridge) == Code.LOCKED


async def test_time_runs_out(start_device, connect):
    recorder = await connect(await start_device())
    await make_writable(recorder, seconds=1)
    start = time.monotonic()
    await recorder.until(lambda: not recorder.bridge.writable)
    assert time.monotonic() - start < 1.3
    assert recorder.bridge.status.reason == 2
    assert await send(recorder.bridge) == Code.LOCKED


async def test_silent_bus(start_device, connect):
    recorder = await connect(await start_device("--silent"))
    assert await allow(recorder.bridge, (0x123, False, 10)) == Code.OK
    assert await arm(recorder.bridge) == Code.BUS_SILENT
    assert await arm(recorder.bridge, silent=True) == Code.OK


async def test_portal_gone_locks(start_device, connect):
    """The portal dies without a word while writing is enabled."""
    device = await start_device()
    first = await connect(device)
    await make_writable(first)
    await first.stop()
    await asyncio.sleep(2.5)
    second = await connect(device)
    status = second.bridge.status
    assert (status.state, status.n_allow, status.reason) == (State.LISTEN_ONLY, 0, 4)


async def test_restarted_portal_does_not_inherit_the_lock(start_device, connect):
    device = await start_device()
    first = await connect(device)
    await make_writable(first)
    await first.stop()
    second = await connect(device)
    assert second.bridge.status.state == State.LISTEN_ONLY
    assert second.bridge.status.n_allow == 0


async def test_device_gone(start_device, connect):
    device = await start_device()
    recorder = await connect(device)
    device.process.kill()
    await recorder.until(lambda: not recorder.bridge.connected)
    assert recorder.bridge.status is None
    assert recorder.bridge.losses.interruptions == 1
    with pytest.raises(LinkError):
        await send(recorder.bridge)


async def test_full_bus_without_loss(start_device, connect):
    """More than 500 kbit/s can carry."""
    recorder = await connect(await start_device("--load=5000"))
    await asyncio.sleep(3)
    assert len(recorder.frames) > 13000
    assert recorder.bridge.losses.link == recorder.bridge.losses.firmware == 0


async def test_losses_are_counted(start_device, connect):
    """Every frame is either delivered or counted as lost."""
    recorder = await connect(await start_device("--load=3000"))
    bridge = recorder.bridge
    handle, skipped = bridge._handle_frames, []

    def drop_some(message):
        if len(skipped) < 5 and bridge.received > 500:
            skipped.append(len(message.frames))
        else:
            handle(message)

    bridge._handle_frames = drop_some
    await recorder.until(lambda: len(skipped) == 5)
    await asyncio.sleep(0.5)
    assert bridge.losses.link == sum(skipped)
