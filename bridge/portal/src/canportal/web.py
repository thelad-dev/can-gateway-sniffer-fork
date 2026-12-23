"""HTTP and WebSocket interface of the portal."""

import asyncio
import json
import logging
import re
from dataclasses import asdict, replace
from pathlib import Path

from aiohttp import WSMsgType, web

from .auth import Auth, is_local
from .bridge import Bridge
from .cli import losses_text, parse_ids
from .dbc import DbcError, DbcStore
from .links import Link
from .protocol import Frame
from .recording import Recorder, losses_since, replay
from .table import LiveTable
from .writer import MIN_PERIOD_MS, Refused, WriteLog, Writer

log = logging.getLogger(__name__)

STATIC = Path(__file__).parent / "static"
COOKIE = "can_portal"
PUSH_S = 0.2
MAX_REQUEST = 64 * 1024
MAX_UPLOAD = 20 * 1024 * 1024  # DBC files
UNATTENDED_S = 5

BUS_STATES = ("aktiv", "Warnung", "passiv", "Bus-Off", "gestoppt")
LOCK_REASONS = (
    "Start",
    "von Hand gesperrt",
    "Zeit abgelaufen",
    "Verbindung abgebrochen",
    "Portal ohne Lebenszeichen",
    "Bus-Off",
    "CAN-Fehler",
)


# All the command line may do. Enabling and writing stay with a person in the browser.
CLI_ROUTES = {
    ("GET", "/api/state"),
    ("GET", "/api/frames"),
    ("GET", "/api/recordings"),
    ("POST", "/api/recordings/start"),
    ("POST", "/api/recordings/stop"),
}


class BadInput(Exception):
    """Input that makes no sense, the text is shown to the user."""


# ------------------------------------------------------------------- input --


async def _json(request: web.Request) -> dict:
    try:
        body = await request.json()
    except ValueError as error:
        raise BadInput("JSON erwartet") from error
    if not isinstance(body, dict):
        raise BadInput("JSON-Objekt erwartet")
    return body


def _int(body: dict, key: str, low: int, high: int) -> int:
    value = body.get(key)
    if type(value) is not int or not low <= value <= high:
        raise BadInput(f"{key}: ganze Zahl von {low} bis {high} erwartet")
    return value


def _can_id(body: dict) -> tuple[int, bool]:
    ext = body.get("ext") is True
    return _int(body, "id", 0, 0x1FFFFFFF if ext else 0x7FF), ext


def _frame(body: dict) -> Frame:
    can_id, ext = _can_id(body)
    data = body.get("data", "")
    if not isinstance(data, str) or not re.fullmatch(r"([0-9a-fA-F]{2}){0,8}", data):
        raise BadInput("data: 0 bis 8 Byte als Hex-Paare erwartet")
    return Frame(can_id, bytes.fromhex(data), ext)


def _file(folder_names: list[str], name: str) -> str:
    """Only names from the folder listing, so no path can slip in."""
    if name not in folder_names:
        raise web.HTTPNotFound(text="Datei nicht gefunden")
    return name


# ------------------------------------------------------------------ portal --


class FrameReader:
    """Frames for one listener on the command line."""

    MAX_WAITING = 20_000

    def __init__(self, ranges: list[tuple[bool, int, int]]) -> None:
        self._ranges = ranges
        self._waiting: list[tuple[float, Frame]] = []
        self.skipped = 0  # the listener was too slow

    def add(self, frames: list[tuple[float, Frame]]) -> None:
        if self._ranges:
            frames = [
                (t, f)
                for t, f in frames
                if any(f.ext == ext and low <= f.id <= high for ext, low, high in self._ranges)
            ]
        room = self.MAX_WAITING - len(self._waiting)
        self._waiting += frames[:room]
        self.skipped += len(frames[room:])

    def take(self) -> list[tuple[float, Frame]]:
        frames, self._waiting = self._waiting, []
        return frames


class Portal:
    def __init__(self, link: Link, data: Path, auth: Auth) -> None:
        self.auth = auth
        self.dbc = DbcStore(data / "dbc")
        self.live = LiveTable(self.dbc)
        self.replayed = LiveTable(self.dbc)
        self.bridge = Bridge(link, self._on_frames, self._wake)
        self.recorder = Recorder(data / "recordings", lambda: self.bridge.losses)
        self.write_log = WriteLog(data / "writes.jsonl")
        self.writer = Writer(self.bridge, self.write_log)
        self.replay_name: str | None = None
        self.replay_error = ""
        self._replay_task: asyncio.Task | None = None
        self._clients: dict[web.WebSocketResponse, str] = {}  # with the session they belong to
        self._changed = asyncio.Event()
        self._rate = 0
        self.readers: set[FrameReader] = set()
        self._attended = 0.0  # when a browser was connected last
        self.failed = False
        self._simulated: bool | None = None  # origin of the frames in the live table

    def _wake(self) -> None:
        self._changed.set()

    def _on_frames(self, frames: list[tuple[float, Frame]]) -> None:
        simulated = self.bridge.info.simulated if self.bridge.info else None
        if simulated != self._simulated:
            # Never mix made-up and real frames
            if self._simulated is not None:
                self.live.clear()
                self.recorder.stop()
            self._simulated = simulated
        for timestamp, frame in frames:
            self.live.add(timestamp, frame)
        self.recorder.add(frames)
        self.writer.on_frames(frames)
        for reader in self.readers:
            reader.add(frames)

    @property
    def table(self) -> LiveTable:
        return self.replayed if self.replay_name else self.live

    # -------------------------------------------------------------- replay --

    async def start_replay(self, name: str, speed: float) -> None:
        await self.stop_replay()
        self.replayed.clear()
        self.replay_name, self.replay_error = name, ""
        self._replay_task = asyncio.create_task(self._replay(name, speed))
        self._wake()

    async def _replay(self, name: str, speed: float) -> None:
        def deliver(frames: list[tuple[float, Frame]]) -> None:
            for timestamp, frame in frames:
                self.replayed.add(timestamp, frame)

        try:
            await replay(self.recorder.folder / name, speed, deliver)
        except (OSError, ValueError, IndexError) as error:
            self.replay_error = f"Datei nicht lesbar: {error}"

    async def stop_replay(self) -> None:
        if self._replay_task:
            self._replay_task.cancel()
            await asyncio.gather(self._replay_task, return_exceptions=True)
        self._replay_task, self.replay_name = None, None
        self._wake()

    # --------------------------------------------------------------- state --

    def state(self) -> dict:
        info, status = self.bridge.info, self.bridge.status
        connected = self.bridge.connected
        return {
            "connected": connected,
            "problem": "" if connected else self.bridge.problem,
            "link": self.bridge.link.name,
            "simulated": info.simulated if connected else bool(self._simulated),
            "device": asdict(info) if connected else None,
            "status": asdict(status)
            | {
                "state": status.state.name,
                "bus": BUS_STATES[status.bus] if status.bus < len(BUS_STATES) else "unbekannt",
                "reason": LOCK_REASONS[status.reason]
                if status.reason < len(LOCK_REASONS)
                else "unbekannt",
            }
            if connected
            else None,
            "rate": self._rate if connected else None,
            "received": self.bridge.received,
            "losses": asdict(self.bridge.losses),
            "allow": self.writer.allow,
            "cyclic": self.writer.cyclic,
            "cyclic_error": self.writer.cyclic_error,
            "recording": {
                "name": self.recorder.name,
                "count": self.recorder.count,
                "error": self.recorder.error,
            },
            "replay": {
                "name": self.replay_name,
                "running": bool(self._replay_task and not self._replay_task.done()),
                "error": self.replay_error,
            },
            "dbc": self.dbc.active,
            "table_full": self.table.overflow,
        }

    def _message(self, table: LiveTable, full: bool, rows: list[dict]) -> str:
        source = "replay" if table is self.replayed else "live"
        return json.dumps(
            {"state": self.state(), "table": f"{source}{table.generation}", "full": full}
            | {"rows": rows}
        )

    async def push(self) -> None:
        """Sends all browsers what changed, five times a second and when the lock changes."""
        shown: str | None = None
        received, since = self.bridge.received, asyncio.get_running_loop().time()
        while True:
            try:
                async with asyncio.timeout(PUSH_S):
                    await self._changed.wait()
            except TimeoutError:
                pass
            self._changed.clear()
            now = asyncio.get_running_loop().time()
            if now - since >= 1:
                self._rate = round((self.bridge.received - received) / (now - since))
                received, since = self.bridge.received, now
            if self._clients or not self.bridge.writable:
                self._attended = now
            elif now - self._attended > UNATTENDED_S:
                await self.writer.lock_unattended()
            table = self.table
            key = f"{table is self.live}{table.generation}{self.dbc.active}"
            updates = table.updates()
            full = key != shown
            shown = key
            text = self._message(table, full, table.all_rows() if full else updates)
            await asyncio.gather(*(self._send(client, text) for client in list(self._clients)))

    async def _send(self, client: web.WebSocketResponse, text: str) -> None:
        try:
            async with asyncio.timeout(2):
                if self.auth.valid(self._clients.get(client)):
                    await client.send_str(text)
                    return
                self._clients.pop(client, None)
                await client.close(code=4401, message=b"Abgemeldet")
        except (ConnectionError, TimeoutError):
            self._clients.pop(client, None)

    async def serve_websocket(self, request: web.Request) -> web.WebSocketResponse:
        ws = web.WebSocketResponse(heartbeat=4)
        await ws.prepare(request)
        table = self.table
        await ws.send_str(self._message(table, True, table.all_rows()))
        self._clients[ws] = request.cookies[COOKIE]
        try:
            async for message in ws:
                if message.type == WSMsgType.ERROR:
                    break
        finally:
            self._clients.pop(ws, None)
        return ws

    async def close(self) -> None:
        self.writer.stop_cyclic()
        await self.stop_replay()
        self.recorder.stop()
        self.write_log.close()
        for client in list(self._clients):
            await client.close()


PORTAL = web.AppKey("portal", Portal)
routes = web.RouteTableDef()

# ------------------------------------------------------------------ access --


@web.middleware
async def guard(request: web.Request, handler) -> web.StreamResponse:
    portal = request.app[PORTAL]
    if not is_local(request.remote):
        raise web.HTTPForbidden(text="Nur aus dem lokalen Netz")
    cli = (request.method, request.path) in CLI_ROUTES and portal.auth.valid_cli(
        request.headers.get("Authorization")
    )
    if not cli and (request.method != "GET" or request.path == "/ws"):
        # A foreign page must not be able to use the session of the browser
        origin = request.headers.get("Origin", "")
        if origin.partition("://")[2] != request.host:
            raise web.HTTPForbidden(text="Anfrage von fremder Seite")
    public = request.path in ("/login", "/static/style.css") or request.path.startswith(
        "/static/fonts/"
    )
    if not public and not cli and not portal.auth.valid(request.cookies.get(COOKIE)):
        if request.path == "/":
            raise web.HTTPFound("/login")
        raise web.HTTPUnauthorized(text="Bitte anmelden")
    try:
        response = await handler(request)
    except (BadInput, DbcError, ValueError) as error:
        response = web.json_response({"error": str(error)}, status=400)
    except Refused as error:
        response = web.json_response({"error": str(error)}, status=409)
    return response


async def security_headers(_request: web.Request, response: web.StreamResponse) -> None:
    response.headers["Content-Security-Policy"] = (
        "default-src 'self'; img-src 'self' data:; "
        "frame-ancestors 'none'; base-uri 'none'; form-action 'self'"
    )
    response.headers["X-Content-Type-Options"] = "nosniff"
    response.headers["Referrer-Policy"] = "same-origin"
    response.headers.setdefault("Cache-Control", "no-cache")


@routes.get("/login")
async def login_page(_request: web.Request) -> web.FileResponse:
    return web.FileResponse(STATIC / "login.html")


@routes.post("/login")
async def login(request: web.Request) -> web.Response:
    form = await request.post()
    token = await request.app[PORTAL].auth.login(
        str(form.get("password", "")), request.remote or ""
    )
    if token is None:
        log.warning("Falsches Passwort von %s", request.remote)
        raise web.HTTPSeeOther("/login#falsch")
    response = web.HTTPSeeOther("/")
    response.set_cookie(COOKIE, token, httponly=True, samesite="Strict", path="/")
    raise response


@routes.post("/logout")
async def logout(request: web.Request) -> web.Response:
    request.app[PORTAL].auth.logout(request.cookies.get(COOKIE))
    raise web.HTTPSeeOther("/login")


@routes.get("/")
async def index(_request: web.Request) -> web.FileResponse:
    return web.FileResponse(STATIC / "index.html")


@routes.get("/ws")
async def websocket(request: web.Request) -> web.WebSocketResponse:
    return await request.app[PORTAL].serve_websocket(request)


# ----------------------------------------------------------------- writing --


@routes.post("/api/allow")
async def set_allow(request: web.Request) -> web.Response:
    entries = (await _json(request)).get("entries")
    if not isinstance(entries, list) or not all(isinstance(e, dict) for e in entries):
        raise BadInput("entries: Liste erwartet")
    parsed = [(*_can_id(e), _int(e, "rate", 1, 100)) for e in entries]
    await request.app[PORTAL].writer.set_allow(parsed, request.remote)
    return web.json_response({})


@routes.post("/api/arm")
async def arm(request: web.Request) -> web.Response:
    body = await _json(request)
    seconds = _int(body, "seconds", 1, 300)
    await request.app[PORTAL].writer.arm(seconds, body.get("silent_bus") is True, request.remote)
    return web.json_response({})


@routes.post("/api/lock")
async def lock(request: web.Request) -> web.Response:
    await request.app[PORTAL].writer.lock(request.remote)
    return web.json_response({})


@routes.post("/api/send")
async def send(request: web.Request) -> web.Response:
    await request.app[PORTAL].writer.send(_frame(await _json(request)), request.remote)
    return web.json_response({})


@routes.post("/api/cyclic")
async def start_cyclic(request: web.Request) -> web.Response:
    body = await _json(request)
    period = _int(body, "period_ms", MIN_PERIOD_MS, 60000)
    request.app[PORTAL].writer.start_cyclic(_frame(body), period, request.remote)
    return web.json_response({})


@routes.post("/api/cyclic/stop")
async def stop_cyclic(request: web.Request) -> web.Response:
    body = await _json(request)
    can_id, ext = _can_id(body) if "id" in body else (None, None)
    request.app[PORTAL].writer.stop_cyclic(ext, can_id)
    return web.json_response({})


@routes.get("/api/state")
async def state(request: web.Request) -> web.Response:
    return web.json_response(request.app[PORTAL].state())


def _line(portal: Portal, time: float, frame: Frame, decode: bool) -> str:
    can_id = f"{frame.id:08X}" if frame.ext else f"{frame.id:03X}"
    data = f"R{frame.length}" if frame.rtr else frame.data.hex().upper()
    line = f"({time:.6f}) can0 {can_id}#{data}" + (" T" if frame.tx else "")
    if decode:
        name, signals = portal.dbc.decode(frame)
        if name:
            line += f"  {name}: " + ", ".join(f"{n}={v} {u}".strip() for n, v, u in signals)
    return line + "\n"


@routes.get("/api/frames")
async def frames(request: web.Request) -> web.StreamResponse:
    """Live frames as text for a limited time."""
    portal = request.app[PORTAL]
    seconds = request.query.get("seconds", "")
    if not seconds.isdecimal() or not 1 <= int(seconds) <= 3600:
        raise BadInput("Dauer: 1 bis 3600 Sekunden")
    reader = FrameReader(parse_ids(request.query.get("ids", "")))
    decode = request.query.get("decode") == "1"
    if not portal.bridge.connected:
        raise Refused("Kein Gerät verbunden")
    before, count = replace(portal.bridge.losses), 0
    simulated = portal.bridge.info.simulated
    response = web.StreamResponse(headers={"Content-Type": "text/plain; charset=utf-8"})
    await response.prepare(request)
    portal.readers.add(reader)
    try:
        end = asyncio.get_running_loop().time() + int(seconds)
        while (left := end - asyncio.get_running_loop().time()) > 0:
            await asyncio.sleep(min(PUSH_S, left))
            if received := reader.take():
                count += len(received)
                text = "".join(_line(portal, t, f, decode) for t, f in received)
                await response.write(text.encode())
    finally:
        portal.readers.discard(reader)
    lost = losses_text(losses_since(before, portal.bridge.losses))
    note = "SIMULATION, " if simulated else ""
    slow = f"; {reader.skipped} nicht ausgegeben, weil zu viele" if reader.skipped else ""
    await response.write(f"# {note}{count} Rahmen in {seconds} s, {lost}{slow}\n".encode())
    return response


@routes.get("/api/writes")
async def writes(request: web.Request) -> web.Response:
    return web.json_response(list(request.app[PORTAL].write_log.recent)[::-1])


# -------------------------------------------------- recordings and replay --


@routes.get("/api/recordings")
async def recordings(request: web.Request) -> web.Response:
    return web.json_response(request.app[PORTAL].recorder.list())


@routes.post("/api/recordings/start")
async def start_recording(request: web.Request) -> web.Response:
    portal = request.app[PORTAL]
    if not portal.bridge.connected:
        raise Refused("Kein Gerät verbunden")
    portal.recorder.start(portal.bridge.link.name, portal.bridge.info.simulated)
    return web.json_response({"name": portal.recorder.name})


@routes.post("/api/recordings/stop")
async def stop_recording(request: web.Request) -> web.Response:
    recorder = request.app[PORTAL].recorder
    if not recorder.name:
        raise Refused("Es läuft keine Aufzeichnung")
    name = recorder.name
    recorder.stop()
    return web.json_response({"name": name})


def _recording(request: web.Request) -> str:
    recorder = request.app[PORTAL].recorder
    return _file([e["name"] for e in recorder.list()], request.match_info["name"])


@routes.get("/api/recordings/{name}")
async def download_recording(request: web.Request) -> web.FileResponse:
    name = _recording(request)
    return web.FileResponse(
        request.app[PORTAL].recorder.folder / name,
        headers={
            "Content-Disposition": f'attachment; filename="{name}"',
            "Content-Type": "text/plain",
        },
    )


@routes.delete("/api/recordings/{name}")
async def delete_recording(request: web.Request) -> web.Response:
    portal, name = request.app[PORTAL], _recording(request)
    if portal.replay_name == name:
        await portal.stop_replay()
    portal.recorder.delete(name)
    return web.json_response({})


@routes.post("/api/recordings/{name}/replay")
async def start_replay(request: web.Request) -> web.Response:
    portal, name = request.app[PORTAL], _recording(request)
    if name == portal.recorder.name:
        raise Refused("Aufzeichnung läuft noch")
    speed = _int(await _json(request), "speed", 1, 100)
    await portal.start_replay(name, speed)
    return web.json_response({})


@routes.post("/api/replay/stop")
async def stop_replay(request: web.Request) -> web.Response:
    await request.app[PORTAL].stop_replay()
    return web.json_response({})


# --------------------------------------------------------------------- DBC --


@routes.get("/api/dbc")
async def dbc_files(request: web.Request) -> web.Response:
    return web.json_response(request.app[PORTAL].dbc.names())


@routes.put("/api/dbc/{name}")
async def upload_dbc(request: web.Request) -> web.Response:
    name = request.match_info["name"]
    if not re.fullmatch(r"[\w][\w .()+-]{0,100}\.dbc", name):
        raise BadInput("Dateiname: Buchstaben, Ziffern, Leerzeichen, .()+- und Endung .dbc")
    dbc = request.app[PORTAL].dbc
    content = await request.clone(client_max_size=MAX_UPLOAD).read()
    await asyncio.to_thread(dbc.save, name, content)
    return web.json_response({})


@routes.post("/api/dbc/select")
async def select_dbc(request: web.Request) -> web.Response:
    dbc, name = request.app[PORTAL].dbc, (await _json(request)).get("name")
    await asyncio.to_thread(dbc.select, None if name is None else _file(dbc.names(), name))
    return web.json_response({})


@routes.delete("/api/dbc/{name}")
async def delete_dbc(request: web.Request) -> web.Response:
    dbc = request.app[PORTAL].dbc
    dbc.delete(_file(dbc.names(), request.match_info["name"]))
    return web.json_response({})


# --------------------------------------------------------------------- app --


def make_app(link: Link, data: Path, auth: Auth) -> web.Application:
    app = web.Application(middlewares=[guard], client_max_size=MAX_REQUEST)
    app[PORTAL] = portal = Portal(link, data, auth)
    app.on_response_prepare.append(security_headers)
    app.add_routes(routes)
    app.router.add_static("/static", STATIC)

    async def background(_app: web.Application):
        def ended(task: asyncio.Task) -> None:
            if not task.cancelled() and (error := task.exception()):
                # Better no portal than one that shows old data
                log.critical("Portal wird beendet", exc_info=error)
                portal.failed = True
                raise web.GracefulExit

        tasks = [asyncio.create_task(portal.bridge.run()), asyncio.create_task(portal.push())]
        for task in tasks:
            task.add_done_callback(ended)
        yield
        for task in tasks:
            task.cancel()
        await asyncio.gather(*tasks, return_exceptions=True)

    async def shut_down(_app: web.Application) -> None:
        await portal.close()

    app.cleanup_ctx.append(background)
    app.on_shutdown.append(shut_down)
    return app
