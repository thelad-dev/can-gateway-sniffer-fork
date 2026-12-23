"""Ways to reach the bridge. Both carry the same messages."""

import asyncio
import contextlib
import sys
import threading
from collections.abc import Callable
from typing import Protocol

import serial
from serial.tools import list_ports

from .protocol import StreamDecoder, frame_stream

# USB IDs of the firmware. The J-Link on the board is a serial port as well, with other IDs.
BOARD_USB_ID = (0x2FE3, 0x0004)
READ_TIMEOUT_S = 0.1
WRITE_TIMEOUT_S = 0.5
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
    """The serial port of the bridge itself, not the one of the J-Link next to it."""
    found = [p.device for p in list_ports.comports() if (p.vid, p.pid) == BOARD_USB_ID]
    if len(found) > 1:
        raise LinkError(f"Mehrere Boards gefunden: {', '.join(found)}. Eines mit --device angeben")
    if not found:
        raise LinkError("Kein Board mit der Firmware der CAN-Brücke am USB gefunden")
    return found[0]


class SerialLink:
    """USB (CDC ACM), or the pseudo terminal of the simulator. Without a port it finds the board.

    A thread reads, because Windows has no serial ports in its event loop.
    """

    name = "USB"

    def __init__(self, port: str | None = None) -> None:
        self._port = port
        self._serial: serial.SerialBase | None = None
        self._reader: threading.Thread | None = None
        self._write_lock = asyncio.Lock()

    async def open(self, on_message: OnMessage, on_closed: OnClosed) -> None:
        port = self._port or await asyncio.to_thread(find_board)
        try:
            device = await asyncio.to_thread(
                serial.serial_for_url, port, timeout=READ_TIMEOUT_S, write_timeout=WRITE_TIMEOUT_S
            )
        except (OSError, ValueError) as error:  # SerialException is an OSError
            raise LinkError(f"{port} lässt sich nicht öffnen: {_reason(error)}") from error
        self._serial = device
        loop = asyncio.get_running_loop()
        decoder = StreamDecoder()

        def received(data: bytes) -> None:
            if self._serial is device:
                for message in decoder.feed(data):
                    on_message(message)

        def lost() -> None:
            if self._serial is device:
                on_closed("Gerät entfernt")

        def read() -> None:
            try:
                while self._serial is device:
                    if data := device.read(device.in_waiting or 1):
                        loop.call_soon_threadsafe(received, data)
            except (OSError, TypeError, AttributeError):
                # pyserial also raises the last two if the port is closed meanwhile
                with contextlib.suppress(RuntimeError):  # event loop already closed
                    loop.call_soon_threadsafe(lost)

        self._reader = threading.Thread(target=read, name="serial", daemon=True)
        self._reader.start()

    async def send(self, message: bytes) -> None:
        device = self._serial
        if device is None:
            raise LinkError("Verbindung ist geschlossen")
        try:
            async with self._write_lock:
                await asyncio.to_thread(device.write, frame_stream(message))
        except serial.SerialTimeoutException as error:
            raise LinkError("Gerät nimmt keine Daten an") from error
        except (OSError, TypeError, AttributeError) as error:
            raise LinkError("Gerät entfernt") from error

    async def close(self) -> None:
        device, self._serial = self._serial, None
        if device is None:
            return
        if self._reader:
            await asyncio.to_thread(self._reader.join, 5 * READ_TIMEOUT_S)
        with contextlib.suppress(OSError):
            await asyncio.to_thread(device.close)


def _reason(error: Exception) -> str:
    text = str(error)
    if "PermissionError" in text or "Permission denied" in text:
        return "kein Zugriff. Ein anderes Programm benutzt den Anschluss" + (
            "" if sys.platform == "win32" else ", oder dem Benutzer fehlt die Gruppe dialout"
        )
    if "FileNotFoundError" in text or "No such file" in text:
        return "Anschluss nicht vorhanden"
    return text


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
    """auto, serial:COM5, serial:/dev/ttyACM0 or ble:AA:BB:CC:DD:EE:FF"""
    if spec == "auto":
        return SerialLink()
    kind, _, target = spec.partition(":")
    if kind == "serial" and target:
        return SerialLink(target)
    if kind == "ble" and target:
        return BleLink(target)
    raise ValueError(
        f"Gerät '{spec}' nicht verstanden, erwartet auto, serial:ANSCHLUSS oder ble:ADRESSE"
    )
