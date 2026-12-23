import asyncio
import json
import os
import stat
from pathlib import Path
from types import SimpleNamespace

import pytest

from canportal import links, recording
from canportal.auth import Auth, is_local, set_password
from canportal.bridge import Bridge, Losses
from canportal.dbc import DbcError, DbcStore
from canportal.links import LinkError, find_board
from canportal.protocol import Frame
from canportal.recording import Recorder, replay
from canportal.table import LiveTable

DBC = (Path(__file__).parent / "example.dbc").read_bytes()


def test_table_shows_changes(tmp_path):
    table = LiveTable(DbcStore(tmp_path))
    table.add(1.0, Frame(1, b"\1\2\3"))
    table.add(1.0, Frame(1, b"\1", ext=True))  # same number, different ID
    assert [r["changed"] for r in table.updates()] == [0, 0]
    table.add(1.1, Frame(1, b"\1\5\3"))
    table.add(1.2, Frame(1, b"\1\5\3\4"))
    (row,) = table.updates()
    assert (row["changed"], row["count"], row["data"]) == (0b1010, 3, "01050304")
    assert row["period"] == pytest.approx(0.1)
    assert table.updates() == []
    assert len(table.all_rows()) == 2


def test_dbc(tmp_path):
    store = DbcStore(tmp_path)
    frame = Frame(0x100, b"\x07\x64")
    assert store.decode(frame) == (None, [])
    store.save("a.dbc", DBC)
    assert store.decode(frame) == (
        "Beispiel_Zaehler",
        [["Zaehler", "7", ""], ["Wert", "10", "Einheit"]],
    )
    assert store.decode(Frame(0x100, b"\x07"))[1] == [["Zaehler", "7", ""]]  # too short
    assert store.decode(Frame(0x1ABCDE01 & 0x7FF, b"\1")) == (None, [])
    assert store.decode(Frame(0x100, rtr=True, length=2)) == ("Beispiel_Zaehler", [])
    with pytest.raises(DbcError):
        store.save("b.dbc", b"no dbc \xff")
    assert store.names() == ["a.dbc"]
    store.delete("a.dbc")
    assert (store.names(), store.active) == ([], None)


async def test_recording_round_trip(tmp_path):
    losses = Losses(link=5)
    recorder = Recorder(tmp_path, lambda: losses)
    frames = [
        (1000.000001, Frame(0x123, b"\1\2", length=2)),
        (1000.01, Frame(0x1ABCDE01, b"", ext=True, tx=True)),
        (1000.02, Frame(0x7FF, rtr=True, length=4)),
    ]
    recorder.start("USB", simulated=True)
    name = recorder.name
    recorder.add(frames)
    assert recorder.list()[0]["complete"] is False
    losses.link += 2
    losses.interruptions += 1
    recorder.stop()

    (entry,) = recorder.list()
    assert "SIMULATION" in name and entry["simulated"] and entry["complete"]
    assert entry["frames"] == 3
    assert entry["lost"] == {"controller": 0, "firmware": 0, "link": 2, "interruptions": 1}

    played = []
    await replay(tmp_path / name, 10, played.extend)
    assert [(f.id, f.ext, f.rtr, f.tx, f.data, f.length) for _, f in played] == [
        (0x123, False, False, False, b"\1\2", 2),
        (0x1ABCDE01, True, False, True, b"", 0),
        (0x7FF, False, True, False, b"", 0),  # python-can does not store the length
    ]
    assert [t for t, _ in played] == pytest.approx([t for t, _ in frames], abs=1e-6)
    recorder.delete(name)
    assert list(tmp_path.iterdir()) == []


def test_recording_stops_when_disk_is_full(tmp_path, monkeypatch):
    recorder = Recorder(tmp_path, Losses)
    recorder.start("USB", simulated=False)
    monkeypatch.setattr(recording, "MIN_FREE_BYTES", 2**70)
    recorder._next_disk_check = 0
    recorder.add([(1.0, Frame(1))])
    assert recorder.name is None
    assert "500 MB" in recorder.error
    with pytest.raises(ValueError, match="500 MB"):
        recorder.start("USB", simulated=False)


async def test_password(tmp_path):
    path = tmp_path / "password"
    with pytest.raises(ValueError, match="10 Zeichen"):
        set_password(path, "kurz")
    set_password(path, "nur für den Test")
    if os.name == "posix":
        assert stat.S_IMODE(path.stat().st_mode) == 0o600
    assert "Test" not in path.read_text()
    auth = Auth(path)
    assert await auth.login("falsch") is None
    token = await auth.login("nur für den Test")
    assert auth.valid(token)
    # Wrong attempts from one address do not hold up another
    wrong = [asyncio.create_task(auth.login("falsch", "10.0.0.9")) for _ in range(5)]
    await asyncio.sleep(0)
    async with asyncio.timeout(0.9):
        assert await auth.login("nur für den Test", "10.0.0.8")
    for task in wrong:
        task.cancel()
    auth.logout(token)
    assert not auth.valid(token)
    assert not auth.valid(None)


@pytest.mark.parametrize(
    ("address", "local"),
    [
        ("127.0.0.1", True),
        ("10.1.2.3", True),
        ("::1", True),
        ("fe80::1%eth0", True),
        ("::ffff:10.1.2.3", True),
        ("8.8.8.8", False),
        ("::ffff:8.8.8.8", False),
        ("2001:4860:4860::8888", False),
        (None, False),
        ("", False),
    ],
)
def test_is_local(address, local):
    assert is_local(address) is local


def test_meta_file_is_json(tmp_path):
    recorder = Recorder(tmp_path, Losses)
    recorder.start("BLE", simulated=False)
    name = recorder.name
    recorder.stop()
    meta = json.loads((tmp_path / name).with_suffix(".json").read_text())
    assert (meta["source"], meta["simulated"], meta["complete"]) == ("BLE", False, True)
    assert "SIMULATION" not in name


def test_find_board(monkeypatch):
    jlink = SimpleNamespace(device="COM3", vid=0x1366, pid=0x0105)
    board = SimpleNamespace(device="COM5", vid=0x2FE3, pid=0x0004)
    ports = [jlink, SimpleNamespace(device="COM1", vid=None, pid=None)]
    monkeypatch.setattr(links.list_ports, "comports", lambda: ports)
    with pytest.raises(LinkError, match="Kein Board"):
        find_board()
    ports.append(board)
    assert find_board() == "COM5"
    ports.append(board)
    with pytest.raises(LinkError, match="Mehrere"):
        find_board()


def test_counters_wrap():
    bridge = Bridge(None, lambda _: None)
    bridge._session.position = bridge._session.dropped = 2**32 - 2
    bridge._account(3, 1)
    assert (bridge.losses.link, bridge.losses.firmware) == (5, 3)
    bridge._account(1, 0)  # an older message
    assert (bridge.losses.link, bridge.losses.firmware) == (5, 3)
