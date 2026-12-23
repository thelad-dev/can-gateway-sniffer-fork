"""Command line: can-portal passwd, can-portal serve."""

import argparse
import getpass
import logging
import os
import sys
from pathlib import Path

from aiohttp import web

from .auth import Auth, set_password
from .links import make_link
from .web import make_app


def main() -> None:
    default_data = (
        Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share") / "can-portal"
    )
    parser = argparse.ArgumentParser(prog="can-portal", description="Webportal der CAN-Brücke")
    parser.add_argument("--data", type=Path, default=default_data, help="Datenordner")
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("passwd", help="Passwort für die Anmeldung setzen")
    serve = commands.add_parser("serve", help="Portal starten")
    serve.add_argument(
        "--device",
        default="auto",
        help="auto (Board am USB suchen), serial:PFAD oder ble:AA:BB:CC:DD:EE:FF",
    )
    serve.add_argument("--listen", default="127.0.0.1", help="Adresse, Vorgabe nur dieser Rechner")
    serve.add_argument("--port", type=int, default=8080)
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
    web.run_app(
        make_app(link, args.data, Auth(password_file)),
        host=args.listen,
        port=args.port,
        access_log=None,
    )


if __name__ == "__main__":
    main()
