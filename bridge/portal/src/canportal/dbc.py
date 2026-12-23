"""Meaning of the frames from a DBC file. The portal comes without any."""

import logging
from pathlib import Path

import cantools
from cantools.database import Database, UnsupportedDatabaseFormatError
from cantools.database.errors import Error as CantoolsError

from .protocol import Frame

log = logging.getLogger(__name__)


class DbcError(Exception):
    """The file is no usable DBC file."""


class DbcStore:
    def __init__(self, folder: Path) -> None:
        self._folder = folder
        self._messages: dict[tuple[bool, int], cantools.database.can.Message] = {}
        self.active: str | None = None
        folder.mkdir(parents=True, exist_ok=True)

    def names(self) -> list[str]:
        return sorted(p.name for p in self._folder.glob("*.dbc"))

    def save(self, name: str, content: bytes) -> None:
        """Slow with a large file. Also selects it."""
        database = self._parse(content)
        (self._folder / name).write_bytes(content)
        self._use(name, database)

    def select(self, name: str | None) -> None:
        if name is None:
            self._messages, self.active = {}, None
            return
        self._use(name, self._parse((self._folder / name).read_bytes()))

    def _use(self, name: str, database: Database) -> None:
        self._messages = {(m.is_extended_frame, m.frame_id): m for m in database.messages}
        self.active = name

    def delete(self, name: str) -> None:
        (self._folder / name).unlink()
        if name == self.active:
            self.select(None)

    @staticmethod
    def _parse(content: bytes) -> Database:
        try:
            database = cantools.database.load_string(content.decode("cp1252"), "dbc")
        except (CantoolsError, UnsupportedDatabaseFormatError, UnicodeDecodeError) as error:
            raise DbcError(f"Keine lesbare DBC-Datei: {error}") from error
        if not isinstance(database, Database):
            raise DbcError("Keine DBC-Datei")
        return database

    def decode(self, frame: Frame) -> tuple[str | None, list[list[str]]]:
        """Name of the message and [signal, value, unit]."""
        message = self._messages.get((frame.ext, frame.id))
        if message is None:
            return None, []
        if frame.rtr:
            return message.name, []
        try:
            values = message.decode(frame.data, allow_truncated=True)
        except Exception as error:  # foreign file, must not stop the display
            return message.name, [["nicht lesbar", str(error), ""]]
        signals = []
        for name, value in values.items():
            unit = message.get_signal_by_name(name).unit or ""
            text = f"{value:.6g}" if isinstance(value, float) else str(value)
            signals.append([name, text, unit])
        return message.name, signals
