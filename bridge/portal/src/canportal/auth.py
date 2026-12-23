"""Password, sessions and the limit to the local network."""

import asyncio
import hashlib
import hmac
import ipaddress
import json
import os
import secrets
import time
from pathlib import Path
from weakref import WeakValueDictionary

SESSION_S = 12 * 3600
MIN_PASSWORD = 10
CLI_ACCESS = "cli.json"
_SCRYPT = {"n": 2**14, "r": 8, "p": 1}


def set_password(path: Path, password: str) -> None:
    if len(password) < MIN_PASSWORD:
        raise ValueError(f"Mindestens {MIN_PASSWORD} Zeichen")
    salt = secrets.token_bytes(16)
    digest = hashlib.scrypt(password.encode(), salt=salt, **_SCRYPT)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.unlink(missing_ok=True)
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, "w") as file:
        file.write(f"{salt.hex()}:{digest.hex()}\n")


def write_cli_access(path: Path, url: str) -> str:
    """Lets the command line of this user find the running portal. Returns the token.

    The token stays the same: a second portal that fails to start must not lock out the first.
    """
    try:
        token = json.loads(path.read_text())["token"]
    except (OSError, ValueError, KeyError):
        token = secrets.token_urlsafe(32)
    path.unlink(missing_ok=True)
    with os.fdopen(os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w") as file:
        json.dump({"url": url, "token": token}, file)
    return token


def is_local(address: str | None) -> bool:
    """Loopback, private networks and link-local addresses, nothing from the internet."""
    try:
        ip = ipaddress.ip_address((address or "").partition("%")[0])
    except ValueError:
        return False
    if isinstance(ip, ipaddress.IPv6Address) and ip.ipv4_mapped:
        ip = ip.ipv4_mapped
    return ip.is_loopback or ip.is_private or ip.is_link_local


class Auth:
    def __init__(self, path: Path) -> None:
        salt, digest = path.read_text().strip().split(":")
        self._salt, self._digest = bytes.fromhex(salt), bytes.fromhex(digest)
        self._sessions: dict[str, float] = {}
        self.cli_token = ""  # reads and records, nothing else
        self._gates: WeakValueDictionary[str, asyncio.Lock] = WeakValueDictionary()

    async def login(self, password: str, client: str = "") -> str | None:
        """One attempt at a time from each address, a wrong one costs a second."""
        async with self._gates.setdefault(client, asyncio.Lock()):
            digest = await asyncio.to_thread(
                hashlib.scrypt, password.encode(), salt=self._salt, **_SCRYPT
            )
            if not hmac.compare_digest(digest, self._digest):
                await asyncio.sleep(1)
                return None
        now = time.monotonic()
        self._sessions = {t: end for t, end in self._sessions.items() if end > now}
        token = secrets.token_urlsafe(32)
        self._sessions[token] = now + SESSION_S
        return token

    def valid(self, token: str | None) -> bool:
        return self._sessions.get(token or "", 0) > time.monotonic()

    def valid_cli(self, header: str | None) -> bool:
        expected = f"Bearer {self.cli_token}".encode()
        return bool(self.cli_token) and hmac.compare_digest((header or "").encode(), expected)

    def logout(self, token: str | None) -> None:
        self._sessions.pop(token or "", None)
