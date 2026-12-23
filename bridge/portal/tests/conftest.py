"""Runs the real firmware as a Linux program with a simulated bus."""

import asyncio
import os
import re
from pathlib import Path

import pytest

from canportal.bridge import Bridge
from canportal.links import SerialLink

FIRMWARE = os.environ.get("BRIDGE_SIM", "")


class Device:
    def __init__(self, process, path):
        self.process = process
        self.path = path


@pytest.fixture
async def start_device():
    if not FIRMWARE:
        pytest.skip("BRIDGE_SIM zeigt nicht auf die native_sim-Firmware (zephyr.exe)")
    assert Path(FIRMWARE).is_file(), f"{FIRMWARE} fehlt"
    processes = []

    async def start(*options: str) -> Device:
        process = await asyncio.create_subprocess_exec(
            FIRMWARE, *options, stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.STDOUT
        )
        processes.append(process)
        async with asyncio.timeout(5):
            while line := await process.stdout.readline():
                if match := re.search(rb"uart_1 connected to pseudotty: (\S+)", line):
                    return Device(process, match[1].decode())
        raise AssertionError("Simulator gestartet, aber keine Schnittstelle genannt")

    yield start
    for process in processes:
        if process.returncode is None:
            process.kill()
        await process.wait()


class Recorder:
    """Bridge plus everything it delivered."""

    def __init__(self, path):
        self.frames = []
        self.bridge = Bridge(SerialLink(path), self.frames.extend)
        self.task = asyncio.create_task(self.bridge.run())

    async def until(self, condition, timeout=5.0):
        async with asyncio.timeout(timeout):
            while not condition():
                await asyncio.sleep(0.01)

    async def stop(self):
        self.task.cancel()
        await asyncio.gather(self.task, return_exceptions=True)


@pytest.fixture
async def connect():
    recorders = []

    async def open_bridge(device: Device) -> Recorder:
        recorder = Recorder(device.path)
        recorders.append(recorder)
        await recorder.until(lambda: recorder.bridge.connected)
        return recorder

    yield open_bridge
    for recorder in recorders:
        await recorder.stop()
