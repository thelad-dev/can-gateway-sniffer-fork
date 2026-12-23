"""Ways to reach the bridge. Both carry the same messages."""

import asyncio
import os
import tty
from collections.abc import Callable
from pathlib import Path
from typing import Protocol

from .protocol import StreamDecoder, frame_stream

SERIAL_BY_ID = Path("/dev/serial/by-id")
OnMessage = Callable[[bytes], None]
OnClosed = Callable[[str], None]


class LinkError(Exception):
    """The link could not be opened or broke down."""


class Link(Protocol):
    name: str

    async def open(self, on_message: OnMessage, on_closed: OnClosed) -> None: ...
    async def send(self, message: bytes) -> None: ...
    async def close(self) -> None: ...


def find_board() -> str:
    """The USB port of the bridge itself, not the one of the J-Link next to it."""
    found = sorted(SERIAL_BY_ID.glob("*CAN_bridge*"))
    if len(found) > 1:
        raise LinkError("Mehrere Boards gefunden, bitte eines mit --device angeben")
    if not found:
        raise LinkError("Kein Board mit der Firmware der CAN-Brücke am USB gefunden")
    return str(found[0])


class SerialLink:
    """USB (CDC ACM), or the pseudo terminal of the simulator. Without a path it finds the board."""

    name = "USB"

    def __init__(self, path: str | None = None) -> None:
        self._path = path
        self._fd: int | None = None

    async def open(self, on_message: OnMessage, on_closed: OnClosed) -> None:
        path = self._path or find_board()
        try:
            fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        except PermissionError as error:
            raise LinkError(f"{path}: kein Zugriff, meist fehlt die Gruppe dialout") from error
        except OSError as error:
            raise LinkError(f"{path}: {error.strerror}") from error
        try:
            tty.setraw(fd)
        except (OSError, tty.error) as error:
            os.close(fd)
            raise LinkError(f"{path}: keine serielle Schnittstelle") from error
        self._fd = fd
        decoder = StreamDecoder()

        def readable() -> None:
            try:
                data = os.read(fd, 65536)
            except BlockingIOError:
                return
            except OSError as error:
                data = b""
                reason = error.strerror or "Lesefehler"
            else:
                reason = "Gerät entfernt"
            if not data:
                asyncio.get_running_loop().remove_reader(fd)
                on_closed(reason)
                return
            for message in decoder.feed(data):
                on_message(message)

        asyncio.get_running_loop().add_reader(fd, readable)

    async def send(self, message: bytes) -> None:
        if self._fd is None:
            raise LinkError("Verbindung ist geschlossen")
        data = frame_stream(message)
        try:
            written = os.write(self._fd, data)
        except OSError as error:
            raise LinkError(error.strerror or "Schreibfehler") from error
        if written != len(data):
            raise LinkError("Gerät nimmt keine Daten an")

    async def close(self) -> None:
        if self._fd is not None:
            asyncio.get_running_loop().remove_reader(self._fd)
            os.close(self._fd)
            self._fd = None


class BleLink:
    """Needs a pairing made with bluetoothctl beforehand."""

    name = "BLE"
    TO_PORTAL = "7c4d0002-5b1e-4e57-9a55-3f1b6d2c8e90"
    TO_BRIDGE = "7c4d0003-5b1e-4e57-9a55-3f1b6d2c8e90"

    def __init__(self, address: str) -> None:
        self._address = address
        self._client = None

    async def open(self, on_message: OnMessage, on_closed: OnClosed) -> None:
        from bleak import BleakClient
        from bleak.exc import BleakError

        client = BleakClient(
            self._address, disconnected_callback=lambda _: on_closed("Funkverbindung abgebrochen")
        )
        try:
            await client.connect()
            self._client = client
            await client.start_notify(self.TO_PORTAL, lambda _, data: on_message(bytes(data)))
        except (BleakError, OSError, TimeoutError, EOFError) as error:
            await self.close()
            raise LinkError(f"{self._address}: {error or 'nicht erreichbar'}") from error

    async def send(self, message: bytes) -> None:
        from bleak.exc import BleakError

        if self._client is None:
            raise LinkError("Verbindung ist geschlossen")
        try:
            await self._client.write_gatt_char(self.TO_BRIDGE, message, response=False)
        except (BleakError, OSError, EOFError) as error:
            raise LinkError(str(error)) from error

    async def close(self) -> None:
        from bleak.exc import BleakError

        client, self._client = self._client, None
        if client is not None:
            try:
                await client.disconnect()
            except (BleakError, OSError, EOFError):
                pass  # already gone


def make_link(spec: str) -> Link:
    """auto, serial:/dev/ttyACM0 or ble:AA:BB:CC:DD:EE:FF"""
    if spec == "auto":
        return SerialLink()
    kind, _, target = spec.partition(":")
    if kind == "serial" and target:
        return SerialLink(target)
    if kind == "ble" and target:
        return BleLink(target)
    raise ValueError(
        f"Gerät '{spec}' nicht verstanden, erwartet auto, serial:PFAD oder ble:ADRESSE"
    )
