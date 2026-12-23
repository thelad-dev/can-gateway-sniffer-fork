"""Recordings in candump format, readable by SavvyCAN, candump tools and python-can."""

import asyncio
import json
import shutil
import time
from collections.abc import Callable
from dataclasses import asdict
from pathlib import Path

import can
from can.io import CanutilsLogReader, CanutilsLogWriter

from .bridge import Losses
from .protocol import Frame

MIN_FREE_BYTES = 500_000_000


def _losses_since(start: Losses, now: Losses) -> dict[str, int]:
    before = asdict(start)
    return {key: value - before[key] for key, value in asdict(now).items()}


class Recorder:
    """Writes NAME.log and, next to it, NAME.json with source and losses."""

    def __init__(self, folder: Path, losses: Callable[[], Losses]) -> None:
        self.folder = folder
        self._losses = losses
        self._writer: CanutilsLogWriter | None = None
        self._start_losses = Losses()
        self._meta: dict = {}
        self._next_disk_check = 0.0
        self.name: str | None = None
        self.count = 0
        self.error = ""
        folder.mkdir(parents=True, exist_ok=True)

    def start(self, source: str, simulated: bool) -> None:
        if self._writer:
            raise ValueError("Aufzeichnung läuft schon")
        name = time.strftime("%Y%m%d-%H%M%S") + ("-SIMULATION" if simulated else "") + ".log"
        self._check_disk()
        if (self.folder / name).exists():
            raise ValueError("Bitte einen Moment warten")
        self._writer = CanutilsLogWriter(self.folder / name, channel="can0")
        self._start_losses = Losses(**asdict(self._losses()))
        self._meta = {"source": source, "simulated": simulated, "start": time.time()}
        self.name, self.count, self.error = name, 0, ""
        self._write_meta(complete=False)

    def add(self, frames: list[tuple[float, Frame]]) -> None:
        if not self._writer:
            return
        try:
            if time.monotonic() > self._next_disk_check:
                self._check_disk()
            for timestamp, f in frames:
                self._writer.on_message_received(
                    can.Message(
                        timestamp=timestamp,
                        arbitration_id=f.id,
                        is_extended_id=f.ext,
                        is_remote_frame=f.rtr,
                        is_rx=not f.tx,
                        dlc=f.length if f.rtr else len(f.data),
                        data=None if f.rtr else f.data,
                    )
                )
        except (OSError, ValueError) as error:
            self.stop()
            self.error = f"Aufzeichnung abgebrochen: {error}"
            return
        self.count += len(frames)

    def stop(self) -> None:
        if self._writer:
            writer, self._writer = self._writer, None
            try:
                writer.stop()
                self._write_meta(complete=True)
            except OSError as error:
                self.error = f"Aufzeichnung unvollständig: {error}"
            self.name = None

    def _check_disk(self) -> None:
        self._next_disk_check = time.monotonic() + 5
        if shutil.disk_usage(self.folder).free < MIN_FREE_BYTES:
            raise ValueError("weniger als 500 MB frei")

    def _write_meta(self, complete: bool) -> None:
        self._meta |= {
            "complete": complete,
            "frames": self.count,
            "lost": _losses_since(self._start_losses, self._losses()),
        }
        if complete:
            self._meta["end"] = time.time()
        (self.folder / self.name).with_suffix(".json").write_text(json.dumps(self._meta))

    def list(self) -> list[dict]:
        entries = []
        for path in sorted(self.folder.glob("*.log"), reverse=True):
            try:
                meta = json.loads(path.with_suffix(".json").read_text())
            except (OSError, ValueError):
                meta = {}
            entries.append(
                {"name": path.name, "size": path.stat().st_size, "active": path.name == self.name}
                | {key: meta.get(key) for key in ("simulated", "frames", "lost", "complete")}
            )
        return entries

    def delete(self, name: str) -> None:
        if name == self.name:
            raise ValueError("Aufzeichnung läuft noch")
        (self.folder / name).unlink()
        (self.folder / name).with_suffix(".json").unlink(missing_ok=True)


async def replay(
    path: Path, speed: float, deliver: Callable[[list[tuple[float, Frame]]], None]
) -> None:
    """Delivers a recording at its original pace. Only for display, nothing goes to the bus."""
    start_wall = time.monotonic()
    start_log: float | None = None
    batch: list[tuple[float, Frame]] = []
    with CanutilsLogReader(path) as reader:
        for message in reader:
            if start_log is None:
                start_log = message.timestamp
            due = start_wall + (message.timestamp - start_log) / speed
            if (wait := due - time.monotonic()) > 0.01 or len(batch) >= 500:
                deliver(batch)
                batch = []
                await asyncio.sleep(max(0, wait))
            frame = Frame(
                message.arbitration_id,
                bytes(message.data),
                message.is_extended_id,
                message.is_remote_frame,
                not message.is_rx,
                length=message.dlc,
            )
            batch.append((message.timestamp, frame))
    deliver(batch)
