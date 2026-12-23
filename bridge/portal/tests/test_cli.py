"""The command line against a running portal with the stand-in of test_socket.py."""

import asyncio
import json
import subprocess
import sys

import pytest
from test_socket import browser, stand_in  # noqa: F401

from canportal import cli
from canportal.auth import CLI_ACCESS, write_cli_access
from canportal.web import CLI_ROUTES, routes


@pytest.fixture
def data(browser, tmp_path):  # noqa: F811
    url = str(browser.client.make_url("/"))
    browser.portal.auth.cli_token = write_cli_access(tmp_path / CLI_ACCESS, url)
    return tmp_path


async def test_status(browser, data, capsys):  # noqa: F811
    await cli.status(data)
    text = capsys.readouterr().out
    assert "SIMULATION" in text and "verbunden über USB, 500 kBit/s" in text
    assert "Schreiben: gesperrt (Start)" in text and "Mitschnitt: keiner" in text
    await browser.arm()
    await cli.status(data)
    assert "Schreiben: FREI" in capsys.readouterr().out


async def test_read(browser, data, capsys):  # noqa: F811
    await cli.read(data, 1, ["100", "200-2FF"], False)
    *lines, last = capsys.readouterr().out.splitlines()
    assert lines and all(" can0 100#" in line for line in lines)
    assert last.startswith(f"# SIMULATION, {len(lines)} Rahmen in 1 s, verloren: Controller 0")
    await cli.read(data, 1, ["200-2FF"], False)
    assert "0 Rahmen" in capsys.readouterr().out
    with pytest.raises(cli.CliError, match="Hex-Stellen"):
        await cli.read(data, 1, ["1"], False)
    assert not browser.portal.readers


async def test_decode(browser, data, capsys):  # noqa: F811
    from test_web import DBC

    browser.portal.dbc.save("a.dbc", DBC)
    await cli.read(data, 1, [], True)
    assert "Beispiel_Zaehler: Zaehler=" in capsys.readouterr().out


async def test_record(browser, data, capsys):  # noqa: F811
    await cli.record(data, "start")
    with pytest.raises(cli.CliError, match="läuft schon"):
        await cli.record(data, "start")
    await browser.until(lambda: browser.portal.recorder.count)
    await cli.record(data, "stop")
    with pytest.raises(cli.CliError, match="keine Aufzeichnung"):
        await cli.record(data, "stop")
    await cli.record(data, "list")
    text = capsys.readouterr().out
    assert "Gestartet: " in text and "SIMULATION, verloren: Controller 0" in text


async def test_can_do_nothing_else(browser, data):  # noqa: F811
    """Every route of the portal, so that a new one is not open by accident."""
    token = json.loads((data / CLI_ACCESS).read_text())["token"]
    await browser.client.post("/logout", headers=browser.headers)
    browser.client.session.cookie_jar.clear()
    refused = 0
    for route in routes:
        path = route.path.replace("{name}", "x")
        if (route.method, route.path) in CLI_ROUTES or path in ("/login", "/logout"):
            continue
        for origin in ({}, browser.headers):
            response = await browser.client.request(
                route.method,
                path,
                headers={"Authorization": f"Bearer {token}"} | origin,
                allow_redirects=False,
            )
            assert response.status in (302, 401, 403), (route.method, path)
            refused += 1
    assert refused >= 26
    wrong = {"Authorization": "Bearer falsch"}
    for method, path in CLI_ROUTES:
        assert (await browser.client.request(method, path, headers=wrong)).status in (401, 403)
    browser.portal.auth.cli_token = ""
    assert not browser.portal.auth.valid_cli("Bearer ")


def test_second_portal_keeps_the_token(tmp_path):
    first = write_cli_access(tmp_path / CLI_ACCESS, "http://127.0.0.1:1/")
    assert write_cli_access(tmp_path / CLI_ACCESS, "http://127.0.0.1:1/") == first


def test_portal_is_not_running(tmp_path):
    for _ in range(2):  # never started, then started once and stopped again
        with pytest.raises(cli.CliError, match="läuft nicht"):
            asyncio.run(cli.status(tmp_path))
        write_cli_access(tmp_path / CLI_ACCESS, "http://127.0.0.1:1/")


A = """(1.0) can0 100#0001AA
(1.1) can0 100#0102AA
(1.2) can0 200#05
(1.3) can0 300#01
(1.4) can0 1ABCDE01#0000
"""
B = """(1.0) can0 100#0203AB
(1.1) can0 100#0001AB
(1.2) can0 200#0506
(1.4) can0 1ABCDE01#0001
(1.5) can0 1ABCDE01#0002
(1.6) can0 400#
"""


def test_compare(tmp_path):
    folder = tmp_path / "recordings"
    folder.mkdir()
    (folder / "a.log").write_text(A)
    (folder / "b.log").write_text(B)
    (folder / "a.json").write_text(json.dumps({"simulated": True, "frames": 5}))
    command = [sys.executable, "-m", "canportal", "--data", tmp_path, "compare", "a.log"]
    result = subprocess.run([*command, folder / "b.log"], capture_output=True, encoding="utf-8")
    assert result.stdout.splitlines() == [
        "A = a.log: 5 Rahmen, SIMULATION, nicht beendet oder ohne Angaben",
        "B = b.log: ? Rahmen, nicht beendet oder ohne Angaben",
        "Nur in A: 300",
        "Nur in B: 400",
        "Fester Wert, in B ein anderer:",
        "  100 Byte 2: AA -> AB",
        "  200 Byte 1: fehlt -> 06",
        "Nur in einem fest oder ohne gemeinsamen Wert:",
        "  1ABCDE01 Byte 1: 00 -> 01 02",
        "Ohne klaren Unterschied, bewegt sich in beiden: 2 Bytes",
    ]
    result = subprocess.run([*command, "fehlt.log"], capture_output=True, encoding="utf-8")
    assert result.returncode == 1 and "nicht lesbar" in result.stderr
