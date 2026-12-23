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

from .auth import Auth, set_password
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
    args = parser.parse_args()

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
    app = make_app(link, args.data, Auth(password_file))
    if args.open:
        app[URL] = f"http://{args.listen}:{args.port}/"
        app.on_startup.append(open_browser)
    try:
        web.run_app(app, host=args.listen, port=args.port, access_log=None)
    except OSError as error:
        sys.exit(f"Das Portal läuft vermutlich schon: {error}")
    if app[PORTAL].failed:
        sys.exit(1)


if __name__ == "__main__":
    main()
