"""One row per CAN ID with the latest data and what changed."""

from dataclasses import dataclass

from .dbc import DbcStore
from .protocol import Frame

MAX_ROWS = 4096  # 29 bit IDs could otherwise fill the memory


@dataclass(slots=True)
class Row:
    frame: Frame
    count: int
    time: float
    period: float | None = None  # seconds, smoothed
    changed: int = 0  # bit n: byte n changed since the last snapshot
    dirty: bool = True


class LiveTable:
    def __init__(self, dbc: DbcStore) -> None:
        self._dbc = dbc
        self._rows: dict[tuple[bool, int], Row] = {}
        self.generation = 0  # changes when the table starts over
        self.overflow = False

    def clear(self) -> None:
        self._rows.clear()
        self.overflow = False
        self.generation += 1

    def add(self, time: float, frame: Frame) -> None:
        key = (frame.ext, frame.id)
        row = self._rows.get(key)
        if row is None:
            if len(self._rows) >= MAX_ROWS:
                self.overflow = True
                return
            self._rows[key] = Row(frame, 1, time)
            return
        old, new = row.frame.data, frame.data
        if old != new:
            for i in range(max(len(old), len(new))):
                if old[i : i + 1] != new[i : i + 1]:
                    row.changed |= 1 << i
        gap = max(0.0, time - row.time)
        row.period = gap if row.period is None else row.period + (gap - row.period) / 8
        row.frame, row.time, row.dirty = frame, time, True
        row.count += 1

    def all_rows(self) -> list[dict]:
        return [self._as_dict(row, 0) for row in self._rows.values()]

    def updates(self) -> list[dict]:
        """Rows that got a frame since the last call."""
        rows = []
        for row in self._rows.values():
            if row.dirty:
                rows.append(self._as_dict(row, row.changed))
                row.dirty, row.changed = False, 0
        return rows

    def _as_dict(self, row: Row, changed: int) -> dict:
        frame = row.frame
        name, signals = self._dbc.decode(frame)
        return {
            "id": frame.id,
            "ext": frame.ext,
            "rtr": frame.rtr,
            "tx": frame.tx,
            "data": frame.data.hex(),
            "count": row.count,
            "time": row.time,
            "period": row.period,
            "changed": changed,
            "name": name,
            "signals": signals,
        }
