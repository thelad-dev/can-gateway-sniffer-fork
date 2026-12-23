"""The way from the browser to a serial port without the simulator, so it also runs on Windows.

The other end is a stand-in that speaks the protocol over TCP. It says nothing about the
firmware, test_device.py and test_web.py do that.
"""

import asyncio
import contextlib
import json
import struct

import pytest

from canportal import web
from canportal.auth import Auth, set_password
from canportal.links import LinkError, SerialLink
from canportal.protocol import Code, StreamDecoder, Type, frame_stream
from canportal.web import PORTAL, make_app


class StandIn:
    def __init__(self):
        self.commands = []
        self.sent = 0
        self.armed = False
        self.silent = False  # no frames from the bus
        self.deaf = False  # has ended the session

    async def serve(self, reader, writer):
        decoder = StreamDecoder()
        with contextlib.suppress(ConnectionError):
            while data := await reader.read(4096):
                for message in decoder.feed(data):
                    self.writer = writer  # whoever only connects gets nothing
                    self.answer(message[1], int.from_bytes(message[2:4], "little"))
        writer.close()

    def answer(self, command, seq):
        if self.deaf:
            self.reply(Type.RESULT, struct.pack("<HBB", seq, command, Code.NO_SESSION))
            return
        if command == Type.HELLO:
            self.reply(
                Type.INFO, struct.pack("<BBBBIIBHHH", 1, 0, 1, 0, 500000, 1, 16, 100, 200, 300)
            )
            self.armed = False
        elif command != Type.KEEPALIVE:
            self.commands.append(command)
            code = Code.LOCKED if command == Type.SEND and not self.armed else Code.OK
            self.armed = command == Type.ARM or (self.armed and command != Type.LOCK)
            self.reply(Type.RESULT, struct.pack("<HBB", seq, command, code))
        if not self.silent:
            frame = struct.pack(
                "<QIIBHHB", self.sent * 1000, self.sent, 0, 1, 0, 0x100, self.sent & 0xFF
            )
            self.reply(Type.FRAMES, frame)
            self.sent += 1
        self.reply(
            Type.STATUS,
            struct.pack(
                "<BBBBBBIIIIIII", self.armed, 0, 0, 0, 0, 1, 1000, 0, self.sent, 0, 0, 0, 0
            ),
        )

    def reply(self, msg_type, payload):
        self.writer.write(frame_stream(struct.pack("<BBH", 1, msg_type, 0) + payload))


@pytest.fixture
async def stand_in():
    device = StandIn()
    device.server = await asyncio.start_server(device.serve, "127.0.0.1", 0)
    device.port = f"socket://127.0.0.1:{device.server.sockets[0].getsockname()[1]}"
    yield device
    device.server.close()


class Browser:
    def __init__(self, client):
        self.client = client
        self.portal = client.app[PORTAL]
        self.headers = {"Origin": str(client.make_url("/")).rstrip("/")}

    async def call(self, path, body=None):
        response = await self.client.post(path, data=json.dumps(body), headers=self.headers)
        return response.status

    async def until(self, condition):
        async with asyncio.timeout(5):
            while not condition():
                await asyncio.sleep(0.01)

    async def arm(self):
        assert await self.call("/api/allow", {"entries": [{"id": 0x123, "rate": 100}]}) == 200
        assert await self.call("/api/arm", {"seconds": 10}) == 200
        await self.until(lambda: self.portal.bridge.writable)


@pytest.fixture
async def browser(stand_in, tmp_path, aiohttp_client):
    set_password(tmp_path / "password", "nur für den Test")
    app = make_app(SerialLink(stand_in.port), tmp_path, Auth(tmp_path / "password"))
    browser = Browser(await aiohttp_client(app))
    await browser.client.post(
        "/login", data={"password": "nur für den Test"}, headers=browser.headers
    )
    await browser.until(lambda: browser.portal.bridge.connected)
    return browser


async def test_browser_to_port(stand_in, browser):
    portal = browser.portal
    await browser.until(portal.live.all_rows)
    assert portal.live.all_rows()[0]["id"] == 0x100
    assert await browser.call("/api/recordings/start") == 200
    assert await browser.call("/api/send", {"id": 0x123}) == 409
    await browser.arm()
    assert await browser.call("/api/send", {"id": 0x123}) == 200
    assert stand_in.commands == [Type.SEND, Type.ALLOW, Type.ARM, Type.SEND]
    await browser.until(lambda: portal.recorder.count >= 4)
    assert await browser.call("/api/recordings/stop") == 200
    (recording,) = portal.recorder.list()
    path = f"/api/recordings/{recording['name']}"
    assert "100#" in await (await browser.client.get(path)).text()
    assert (await browser.client.delete(path, headers=browser.headers)).status == 200
    assert portal.bridge.losses.link == 0

    stand_in.writer.close()
    await browser.until(lambda: not portal.bridge.connected)
    assert portal.bridge.problem == "Gerät entfernt"
    await browser.until(lambda: portal.bridge.connected)  # and it comes back by itself


async def test_device_ends_the_session(stand_in, browser):
    """It still answers, but only to say that there is no session."""
    await browser.arm()
    stand_in.deaf = True
    await browser.until(lambda: not browser.portal.bridge.connected)
    assert browser.portal.bridge.problem == "Gerät hat die Sitzung beendet"
    stand_in.deaf = False
    await browser.until(lambda: browser.portal.bridge.connected)
    assert not browser.portal.bridge.writable


async def test_record_before_the_first_frame(stand_in, tmp_path, aiohttp_client):
    stand_in.silent = True
    set_password(tmp_path / "password", "nur für den Test")
    app = make_app(SerialLink(stand_in.port), tmp_path, Auth(tmp_path / "password"))
    browser = Browser(await aiohttp_client(app))
    await browser.client.post(
        "/login", data={"password": "nur für den Test"}, headers=browser.headers
    )
    await browser.until(lambda: browser.portal.bridge.connected)
    assert await browser.call("/api/recordings/start") == 200
    stand_in.silent = False
    await browser.until(lambda: browser.portal.recorder.count >= 2)


async def test_locks_without_a_browser(stand_in, browser, monkeypatch):
    monkeypatch.setattr(web, "UNATTENDED_S", 0.6)
    async with browser.client.ws_connect("/ws", headers=browser.headers):
        await browser.arm()
        await asyncio.sleep(1)
        assert browser.portal.bridge.writable
        assert await browser.call("/api/cyclic", {"id": 0x123, "period_ms": 50}) == 200
    await browser.until(lambda: not browser.portal.bridge.writable)
    assert Type.LOCK in stand_in.commands
    assert browser.portal.writer.cyclic == []
    assert "kein Browser" in browser.portal.writer.cyclic_error


async def test_write_log_full(browser, monkeypatch):
    class Full:
        def write(self, _):
            raise OSError(28, "No space left on device")

        def close(self):
            pass

    portal = browser.portal
    async with browser.client.ws_connect("/ws", headers=browser.headers):
        await browser.arm()
        assert await browser.call("/api/cyclic", {"id": 0x123, "period_ms": 50}) == 200
        monkeypatch.setattr(portal.write_log, "_file", Full())
        await browser.until(lambda: portal.writer.cyclic == [])
        assert "nicht beschreibbar" in portal.writer.cyclic_error
        assert await browser.call("/api/send", {"id": 0x123}) == 409


async def test_too_many_ids(stand_in, browser):
    entries = [{"id": i, "rate": 1} for i in range(17)]
    assert await browser.call("/api/allow", {"entries": entries}) == 409
    assert stand_in.commands == []


async def test_large_login_is_refused(browser):
    response = await browser.client.post(
        "/login", data={"password": "x" * 100_000}, headers=browser.headers
    )
    assert response.status == 413


async def test_port_does_not_exist():
    with pytest.raises(LinkError, match="Anschluss nicht vorhanden"):
        await SerialLink("COM250").open(lambda _: None, lambda _: None)
