"""The whole way: browser interface, service, firmware in the simulator."""

import asyncio
import json
import re
from pathlib import Path

import pytest

from canportal.auth import Auth, set_password
from canportal.links import SerialLink
from canportal.web import PORTAL, make_app

PASSWORD = "nur für den Test"
DBC = (Path(__file__).parent / "example.dbc").read_bytes()


class Browser:
    def __init__(self, client):
        self.client = client
        self.portal = client.app[PORTAL]
        self.headers = {"Origin": str(client.make_url("/")).rstrip("/")}

    async def login(self, password=PASSWORD):
        return await self.client.post(
            "/login", data={"password": password}, headers=self.headers, allow_redirects=False
        )

    async def call(self, method, path, body=None, raw=None):
        data = raw if raw is not None else json.dumps(body)
        response = await self.client.request(method, path, data=data, headers=self.headers)
        return response.status, (await response.json()).get("error", "")

    async def until(self, condition, timeout=5):
        async with asyncio.timeout(timeout):
            while not condition():
                await asyncio.sleep(0.01)

    def log(self):
        return [(e["event"], e.get("id")) for e in self.portal.write_log.recent]


@pytest.fixture
async def open_portal(aiohttp_client, tmp_path):
    async def start(path):
        set_password(tmp_path / "password", PASSWORD)
        app = make_app(SerialLink(path), tmp_path, Auth(tmp_path / "password"))
        return Browser(await aiohttp_client(app))

    return start


@pytest.fixture
async def browser(open_portal, start_device):
    browser = await open_portal((await start_device()).path)
    await browser.login()
    await browser.until(lambda: browser.portal.live.all_rows())
    return browser


async def arm(browser, rate=20):
    allow = {"entries": [{"id": 0x123, "ext": False, "rate": rate}]}
    assert await browser.call("POST", "/api/allow", allow) == (200, "")
    assert await browser.call("POST", "/api/arm", {"seconds": 30}) == (200, "")
    await browser.until(lambda: browser.portal.bridge.writable)


async def test_nothing_without_login(open_portal, tmp_path):
    browser = await open_portal(str(tmp_path / "missing"))
    client = browser.client
    paths = {
        (route.method, re.sub(r"\{\w+\}", "x", route.resource.canonical))
        for route in client.app.router.routes()
        if route.method != "HEAD"
    }
    assert len(paths) > 15
    for method, path in paths - {("GET", "/login"), ("POST", "/login")}:
        response = await client.request(
            method, path, headers=browser.headers, allow_redirects=False
        )
        if path == "/":
            assert response.headers["Location"] == "/login"
        else:
            assert response.status == 401, (method, path)
    assert (await client.get("/static/app.js")).status == 401
    assert (await client.get("/static/style.css")).status == 200


async def test_login(open_portal, tmp_path):
    browser = await open_portal(str(tmp_path / "missing"))
    wrong = await browser.login("falsch")
    assert (wrong.headers["Location"], wrong.cookies) == ("/login#falsch", {})
    right = await browser.login()
    cookie = right.cookies["can_portal"]
    assert cookie["httponly"] and cookie["samesite"] == "Strict"
    assert (await browser.client.get("/")).status == 200
    await browser.client.post("/logout", headers=browser.headers, allow_redirects=False)
    assert (await browser.client.get("/api/dbc")).status == 401


async def test_foreign_page_is_refused(browser):
    for headers in ({}, {"Origin": "http://evil.example"}, {"Origin": "null"}):
        response = await browser.client.post("/api/lock", headers=headers)
        assert response.status == 403
        response = await browser.client.get("/ws", headers=headers)
        assert response.status == 403


async def test_no_device_is_not_connected(open_portal, tmp_path):
    browser = await open_portal(str(tmp_path / "missing"))
    await browser.login()
    ws = await browser.client.ws_connect("/ws", headers=browser.headers)
    await browser.until(lambda: "missing" in browser.portal.bridge.problem)
    await ws.receive_json()
    state = (await ws.receive_json())["state"]
    assert not state["connected"]
    assert state["device"] is state["status"] is None
    assert "Anschluss nicht vorhanden" in state["problem"]
    assert (await browser.call("POST", "/api/recordings/start"))[0] == 409
    assert (await browser.call("POST", "/api/arm", {"seconds": 10}))[0] == 409


async def test_live_view(browser):
    ws = await browser.client.ws_connect("/ws", headers=browser.headers)
    first = await ws.receive_json()
    assert first["full"]
    assert first["state"]["device"]["simulated"]
    assert first["state"]["status"]["state"] == "LISTEN_ONLY"
    update = await ws.receive_json()
    while update["full"]:
        update = await ws.receive_json()
    row = next(r for r in update["rows"] if r["id"] == 0x100)
    assert row["changed"] & 1 and row["count"] > 1

    # Logging out ends the view as well
    await browser.client.post("/logout", headers=browser.headers, allow_redirects=False)
    async with asyncio.timeout(2):
        while (await ws.receive()).type.name == "TEXT":
            pass
    assert ws.close_code == 4401


async def test_write(browser):
    frame = {"id": 0x123, "data": "0102"}
    status, error = await browser.call("POST", "/api/send", frame)
    assert (status, error) == (409, "Schreiben ist gesperrt")
    assert (await browser.call("POST", "/api/cyclic", frame | {"period_ms": 100}))[0] == 409
    await arm(browser)
    assert await browser.call("POST", "/api/send", frame) == (200, "")
    assert (await browser.call("POST", "/api/send", {"id": 0x124}))[0] == 409
    await browser.until(lambda: ("on_bus", 0x123) in browser.log())
    # The echo from the bus may arrive before or after the answer to 0x124
    assert [e for e in browser.log() if e[0] != "on_bus"] == [
        ("request", 0x123),
        ("refused", 0x123),
        ("allow", None),
        ("arm", None),
        ("request", 0x123),
        ("request", 0x124),
        ("refused", 0x124),
    ]
    assert browser.log().count(("on_bus", 0x123)) == 1
    assert await browser.call("POST", "/api/lock") == (200, "")
    assert (await browser.call("POST", "/api/send", frame))[0] == 409
    file = browser.portal.recorder.folder.parent / "writes.jsonl"
    assert len(file.read_text().splitlines()) == len(browser.log())


async def test_cyclic(browser):
    await arm(browser, rate=21)
    portal = browser.portal
    body = {"id": 0x123, "data": "aa", "period_ms": 50}
    assert "Obergrenze" in (await browser.call("POST", "/api/cyclic", body | {"period_ms": 20}))[1]
    assert await browser.call("POST", "/api/cyclic", body) == (200, "")
    await asyncio.sleep(2)
    sent = browser.log().count(("on_bus", 0x123))
    assert sent == pytest.approx(40, abs=4)
    assert portal.writer.cyclic_error == ""

    # The bridge locks by itself: the cyclic frame ends and does not come back
    await portal.bridge.command(0x85)
    await browser.until(lambda: not portal.writer.cyclic)
    assert "gesperrt" in portal.writer.cyclic_error
    sent = browser.log().count(("on_bus", 0x123))
    assert await browser.call("POST", "/api/arm", {"seconds": 30}) == (200, "")
    await asyncio.sleep(0.3)
    assert browser.log().count(("on_bus", 0x123)) == sent


@pytest.mark.parametrize(
    ("path", "body"),
    [
        ("/api/allow", []),
        ("/api/allow", {"entries": [5]}),
        ("/api/allow", {"entries": [{"id": 0x800, "rate": 1}]}),
        ("/api/allow", {"entries": [{"id": 1, "rate": 101}]}),
        ("/api/allow", {"entries": [{"id": True, "rate": 1}]}),
        ("/api/arm", {"seconds": 301}),
        ("/api/arm", {"seconds": "60"}),
        ("/api/send", {"id": 1, "data": "0"}),
        ("/api/send", {"id": 1, "data": "00" * 9}),
        ("/api/send", {"id": -1}),
        ("/api/cyclic", {"id": 1, "period_ms": 1}),
    ],
)
async def test_bad_input(open_portal, tmp_path, path, body):
    browser = await open_portal(str(tmp_path / "missing"))
    await browser.login()
    status, error = await browser.call("POST", path, body)
    assert status == 400 and error


async def test_record_and_replay(browser):
    portal = browser.portal
    assert await browser.call("POST", "/api/recordings/start") == (200, "")
    name = portal.recorder.name
    assert "SIMULATION" in name
    await asyncio.sleep(0.5)
    assert (await browser.call("DELETE", f"/api/recordings/{name}"))[0] == 400
    assert await browser.call("POST", "/api/recordings/stop") == (200, "")
    text = await (await browser.client.get(f"/api/recordings/{name}")).text()
    assert len(text.splitlines()) > 50

    before = portal.bridge.status.tx_ok
    assert await browser.call("POST", f"/api/recordings/{name}/replay", {"speed": 5}) == (200, "")
    await browser.until(lambda: not portal.state()["replay"]["running"])
    counts = sum(row["count"] for row in portal.table.all_rows())
    assert counts == len(text.splitlines())
    assert portal.state()["replay"] == {"name": name, "running": False, "error": ""}
    assert portal.bridge.status.tx_ok == before
    assert await browser.call("POST", "/api/replay/stop") == (200, "")
    assert portal.table is portal.live
    assert await browser.call("DELETE", f"/api/recordings/{name}") == (200, "")


async def test_dbc_upload(browser):
    assert await browser.call("PUT", "/api/dbc/a.dbc", raw=DBC) == (200, "")
    rows = {row["id"]: row["name"] for row in browser.portal.table.all_rows()}
    assert rows[0x100] == "Beispiel_Zaehler"
    status, error = await browser.call("PUT", "/api/dbc/b.dbc", raw=b"nonsense")
    assert status == 400 and "DBC" in error
    for name in ("..%2Fpassword", "%2Fetc%2Fpasswd", "..%2Fx.dbc"):
        assert (await browser.client.get(f"/api/recordings/{name}")).status == 404
        response = await browser.client.put(f"/api/dbc/{name}", data=DBC, headers=browser.headers)
        assert response.status == 400
    assert await browser.call("POST", "/api/dbc/select", {"name": None}) == (200, "")
    assert browser.portal.table.all_rows()[0]["name"] is None


async def test_unplugged_while_writing(open_portal, start_device):
    device = await start_device()
    browser = await open_portal(device.path)
    await browser.login()
    await browser.until(lambda: browser.portal.live.all_rows())
    await arm(browser)
    body = {"id": 0x123, "data": "aa", "period_ms": 100}
    assert await browser.call("POST", "/api/cyclic", body) == (200, "")
    device.process.kill()
    await browser.until(lambda: not browser.portal.bridge.connected)
    await browser.until(lambda: not browser.portal.writer.cyclic)
    state = browser.portal.state()
    assert not state["connected"] and state["allow"] == []
    assert state["simulated"]  # the made-up frames are still on display
    assert state["losses"]["interruptions"] == 1
