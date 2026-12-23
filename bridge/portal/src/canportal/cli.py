"""Commands that print text: status, read, record, compare. They cannot write to the bus."""

import asyncio
import codecs
import json
import os
import re
import sys
from collections import defaultdict
from pathlib import Path

import aiohttp
from can.io import CanutilsLogReader

from .auth import CLI_ACCESS

NOT_RUNNING = "Das Portal läuft nicht. Erst start-windows.cmd oder can-portal serve starten"


class CliError(Exception):
    """The text is shown to the user."""


# ----------------------------------------------------- the running portal --


def _access(data: Path) -> tuple[str, dict[str, str]]:
    try:
        access = json.loads((data / CLI_ACCESS).read_text(encoding="utf-8"))
    except FileNotFoundError as error:
        raise CliError(NOT_RUNNING) from error
    return access["url"], {"Authorization": f"Bearer {access['token']}"}


async def _request(data: Path, method: str, path: str, params=None, stream=False):
    url, headers = _access(data)
    timeout = aiohttp.ClientTimeout(total=None if stream else 10)
    try:
        async with (
            aiohttp.ClientSession(url, headers=headers, timeout=timeout) as session,
            session.request(method, path, params=params) as response,
        ):
            if response.status != 200:
                text = await response.text()
                try:
                    text = json.loads(text)["error"]
                except (ValueError, KeyError):
                    pass
                raise CliError(text)
            if not stream:
                return await response.json()
            decoder = codecs.getincrementaldecoder("utf-8")()
            async for chunk in response.content.iter_any():
                sys.stdout.write(decoder.decode(chunk))
                sys.stdout.flush()
    except aiohttp.ClientConnectorError as error:
        raise CliError(NOT_RUNNING) from error
    except (aiohttp.ClientError, TimeoutError) as error:
        raise CliError(f"Das Portal antwortet nicht: {error}") from error


def losses_text(losses: dict[str, int]) -> str:
    return (
        f"verloren: Controller {losses['controller']}, Gerät {losses['firmware']}, "
        f"Strecke {losses['link']}; Abbrüche {losses['interruptions']}"
    )


async def status(data: Path) -> None:
    state = await _request(data, "GET", "/api/state")
    if state["simulated"]:
        print("SIMULATION: Die Rahmen sind erfunden")
    if not state["connected"]:
        print(f"Gerät: nicht verbunden ({state['problem']})")
    else:
        device, live = state["device"], state["status"]
        print(f"Gerät: verbunden über {state['link']}, {device['bitrate'] // 1000} kBit/s")
        print(f"Bus: {live['bus']}, {state['rate']} Rahmen je Sekunde")
        if live["state"] == "WRITE":
            print(f"Schreiben: FREI, noch {live['remaining_ms'] // 1000} s")
        else:
            print(f"Schreiben: gesperrt ({live['reason']})")
    print(f"Empfangen: {state['received']}, {losses_text(state['losses'])}")
    recording = state["recording"]
    print(
        f"Mitschnitt: läuft, {recording['name']}, {recording['count']} Rahmen"
        if recording["name"]
        else f"Mitschnitt: keiner {recording['error']}".rstrip()
    )
    print(f"DBC-Datei: {state['dbc'] or 'keine'}")


async def read(data: Path, seconds: int, ids: list[str], decode: bool) -> None:
    params = {"seconds": seconds, "ids": ",".join(ids), "decode": int(decode)}
    await _request(data, "GET", "/api/frames", params, stream=True)


async def record(data: Path, action: str) -> None:
    if action == "list":
        for entry in await _request(data, "GET", "/api/recordings"):
            print(_describe(entry["name"], entry))
        return
    entry = await _request(data, "POST", f"/api/recordings/{action}")
    print(f"{'Gestartet' if action == 'start' else 'Beendet'}: {entry['name']}")


# -------------------------------------------------------------- comparison --


def _describe(name: str, meta: dict) -> str:
    text = f"{name}: {meta.get('frames', '?')} Rahmen"
    if meta.get("simulated"):
        text += ", SIMULATION"
    if not meta.get("complete"):
        text += ", nicht beendet oder ohne Angaben"
    elif lost := meta.get("lost"):
        text += ", " + losses_text(lost)
    return text


def _load(folder: Path, name: str) -> tuple[dict[tuple[bool, int], list[set[int]]], str]:
    """All values each byte had, per ID, and a description."""
    path = folder / name if (folder / name).is_file() else Path(name)
    values: dict[tuple[bool, int], list[set[int]]] = defaultdict(list)
    try:
        with CanutilsLogReader(path) as reader:
            for message in reader:
                seen = values[(message.is_extended_id, message.arbitration_id)]
                for i, byte in enumerate(message.data):
                    if i == len(seen):
                        seen.append(set())
                    seen[i].add(byte)
    except (OSError, ValueError, IndexError) as error:
        raise CliError(f"{name} ist nicht lesbar: {error}") from error
    try:
        meta = json.loads(path.with_suffix(".json").read_text())
    except (OSError, ValueError):
        meta = {}
    return dict(values), _describe(path.name, meta)


def _id(key: tuple[bool, int]) -> str:
    return f"{key[1]:08X}" if key[0] else f"{key[1]:03X}"


def _values(values: set[int]) -> str:
    if len(values) <= 4:
        return " ".join(f"{v:02X}" for v in sorted(values)) or "fehlt"
    return f"{min(values):02X}..{max(values):02X} ({len(values)} Werte)"


def compare(folder: Path, first: str, second: str) -> list[str]:
    a, about_a = _load(folder, first)
    b, about_b = _load(folder, second)
    lines = [f"A = {about_a}", f"B = {about_b}"]
    for title, here, there in (("Nur in A", a, b), ("Nur in B", b, a)):
        only = sorted(here.keys() - there.keys())
        lines.append(f"{title}: {', '.join(map(_id, only)) or 'keine'}")
    fixed, changed, busy = [], [], 0
    for key in sorted(a.keys() & b.keys()):
        for i in range(max(len(a[key]), len(b[key]))):
            old = a[key][i] if i < len(a[key]) else set()
            new = b[key][i] if i < len(b[key]) else set()
            text = f"  {_id(key)} Byte {i}: {_values(old)} -> {_values(new)}"
            if old == new:
                continue
            if len(old) <= 1 and len(new) <= 1:
                fixed.append(text)
            elif len(old) <= 1 or len(new) <= 1 or not old & new:
                changed.append(text)
            else:
                busy += 1
    lines += ["Fester Wert, in B ein anderer:", *(fixed or ["  keine"])]
    lines += ["Nur in einem fest oder ohne gemeinsamen Wert:", *(changed or ["  keine"])]
    lines.append(f"Ohne klaren Unterschied, bewegt sich in beiden: {busy} Bytes")
    return lines


def parse_ids(text: str) -> list[tuple[bool, int, int]]:
    """100,200-2FF,1ABCDE01 as (extended, first, last). As in candump, 8 digits are a 29-bit ID."""
    ranges = []
    for part in filter(None, text.split(",")):
        match = re.fullmatch(r"([0-9A-Fa-f]{3}|[0-9A-Fa-f]{8})(?:-([0-9A-Fa-f]{3,8}))?", part)
        if not match or (match[2] and len(match[2]) != len(match[1])):
            raise ValueError(f"'{part}': ID mit 3 oder 8 Hex-Stellen oder Bereich wie 200-2FF")
        ranges.append((len(match[1]) == 8, int(match[1], 16), int(match[2] or match[1], 16)))
    return ranges


def run(args) -> None:
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(encoding="utf-8")  # Windows uses its old code page for pipes
    try:
        match args.command:
            case "status":
                asyncio.run(status(args.data))
            case "read":
                asyncio.run(read(args.data, args.seconds, args.id, args.decode))
            case "record":
                asyncio.run(record(args.data, args.action))
            case "compare":
                print("\n".join(compare(args.data / "recordings", args.a, args.b)))
    except CliError as error:
        sys.exit(str(error))
    except KeyboardInterrupt:
        pass
    except BrokenPipeError:  # as with | head
        os.dup2(os.open(os.devnull, os.O_WRONLY), sys.stdout.fileno())
