"""Command line: can-portal passwd, can-portal serve."""

import argparse
import asyncio
import getpass
import logging
import os
import sys
import webbrowser
from pathlib import Path

from aiohttp import web

from . import cli
from .auth import CLI_ACCESS, Auth, set_password, write_cli_access
from .links import make_link
from .web import PORTAL, make_app

URL = web.AppKey("url", str)


def default_data() -> Path:
    if sys.platform == "win32":
        base = os.environ["LOCALAPPDATA"]
    else:
        base = os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share"
    return Path(base) / "can-portal"


async def open_browser(app: web.Application) -> None:
    asyncio.get_running_loop().call_later(1, webbrowser.open, app[URL])


def main() -> None:
    parser = argparse.ArgumentParser(prog="can-portal", description="Webportal der CAN-Brücke")
    parser.add_argument("--data", type=Path, default=default_data(), help="Datenordner")
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("passwd", help="Passwort für die Anmeldung setzen")
    serve = commands.add_parser("serve", help="Portal starten")
    serve.add_argument(
        "--device",
        default="auto",
        help="auto (Board am USB suchen), serial:ANSCHLUSS oder ble:AA:BB:CC:DD:EE:FF",
    )
    serve.add_argument("--listen", default="127.0.0.1", help="Adresse, Vorgabe nur dieser Rechner")
    serve.add_argument("--port", type=int, default=8080)
    serve.add_argument("--open", action="store_true", help="Browser öffnen")
    commands.add_parser("status", help="Stand des laufenden Portals zeigen")
    read = commands.add_parser("read", help="Rahmen mitlesen, im candump-Format")
    read.add_argument("--seconds", type=int, default=5, help="Dauer, Vorgabe 5")
    read.add_argument(
        "--id", action="append", default=[], help="nur diese IDs, etwa 100 oder 200-2FF, mehrfach"
    )
    read.add_argument("--decode", action="store_true", help="Bedeutung aus der DBC-Datei anfügen")
    record = commands.add_parser("record", help="Mitschnitt starten, beenden, auflisten")
    record.add_argument("action", choices=("start", "stop", "list"))
    compare = commands.add_parser("compare", help="Zwei Mitschnitte vergleichen")
    compare.add_argument("a", help="Name aus record list oder Pfad")
    compare.add_argument("b")
    args = parser.parse_args()
    if args.command in ("status", "read", "record", "compare"):
        cli.run(args)
        return

    os.umask(0o077)
    args.data.mkdir(parents=True, exist_ok=True)
    password_file = args.data / "password"

    first_start = args.command == "serve" and not password_file.exists() and sys.stdin.isatty()
    if first_start:
        print("Erster Start: Bitte ein Passwort für die Anmeldung im Browser festlegen.")
    if args.command == "passwd" or first_start:
        password = getpass.getpass("Neues Passwort: ")
        if password != getpass.getpass("Wiederholen: "):
            sys.exit("Die Eingaben sind verschieden")
        try:
            set_password(password_file, password)
        except ValueError as error:
            sys.exit(str(error))
    if args.command == "passwd":
        return

    if not password_file.exists():
        sys.exit("Erst ein Passwort setzen: can-portal passwd")
    try:
        link = make_link(args.device)
    except ValueError as error:
        sys.exit(str(error))
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s")
    auth = Auth(password_file)
    app = make_app(link, args.data, auth)
    host = "127.0.0.1" if args.listen == "0.0.0.0" else args.listen
    app[URL] = f"http://{host}:{args.port}/"
    auth.cli_token = write_cli_access(args.data / CLI_ACCESS, app[URL])
    if args.open:
        app.on_startup.append(open_browser)
    try:
        web.run_app(app, host=args.listen, port=args.port, access_log=None)
    except OSError as error:
        sys.exit(f"Das Portal läuft vermutlich schon: {error}")
    if app[PORTAL].failed:
        sys.exit(1)


if __name__ == "__main__":
    main()
