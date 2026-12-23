# Portal der CAN-Brücke

Lokaler Webdienst für ein Linux-Notebook am USB-Kabel des Boards, ebenso für einen Raspberry Pi. Zeigt die Rahmen je CAN-ID live an, deutet sie über eine DBC-Datei, zeichnet auf und schreibt nach Freischaltung einzelne oder zyklische Rahmen. Die Schreibsperre sitzt in der [Firmware](../firmware), das Portal kann sie nicht umgehen.

## Starten

Braucht Python ab 3.11 und [uv](https://docs.astral.sh/uv/).

```sh
uv run --no-dev --directory bridge/portal can-portal serve
```

Der erste Start lädt die Pakete und fragt nach einem Passwort. Danach http://127.0.0.1:8080 öffnen. Das Board findet das Portal selbst, auch wenn es erst später oder erneut eingesteckt wird. Meldet das Portal "kein Zugriff", fehlt dem Benutzer die Gruppe `dialout` (`sudo usermod -aG dialout $USER`, danach neu anmelden).

Bei mehreren Boards eines auswählen: `--device serial:/dev/serial/by-id/NAME`. Über BLE heißt das Gerät `ble:AA:BB:CC:DD:EE:FF` und muss vorher gekoppelt sein, siehe [erster-aufbau.md](../../Docs/Markdown/erster-aufbau.md).

Ohne Hardware läuft das Portal gegen den Simulator, den die [Firmware-Anleitung](../firmware/README.md#simulator) beschreibt: `--device serial:/dev/pts/N`. Portal und Aufzeichnungen kennzeichnen das als Simulation.

**macOS und Windows** sind nicht vorgesehen und nicht erprobt:

- macOS: Die Gerätesuche fehlt, `--device serial:/dev/cu.usbmodem...` müsste genügen. Bluetooth ist nur unter Linux eingebunden.
- Windows: `links.py` benutzt `tty` und `add_reader`, beides gibt es dort nicht. Nötig wäre eine zweite serielle Anbindung, etwa mit `pyserial`. Bis dahin hilft WSL2 mit durchgereichtem USB (`usbipd-win`).

## Zugriff aus dem Netz

Das Portal hört nur auf dem eigenen Rechner, bis `--listen` eine andere Adresse nennt, etwa die LAN-Adresse des Rechners. Es beantwortet nur Anfragen aus privaten Netzen und nur nach Anmeldung. Die Übertragung ist unverschlüsseltes HTTP: Wer im selben Netz mitlesen kann, sieht auch das Passwort. In einem Netz mit fremden Geräten besser bei `127.0.0.1` bleiben und einen SSH-Tunnel benutzen (`ssh -L 8080:127.0.0.1:8080 ...`). Keine Portweiterleitung ins Internet einrichten.

## Dateien

Alles liegt in `~/.local/share/can-portal`, änderbar mit `--data` vor dem Befehl. Nichts davon gehört in ein öffentliches Repo.

| Datei | Inhalt |
| --- | --- |
| `password` | Passwort als scrypt-Hash |
| `writes.jsonl` | jede Freischaltung und jeder Schreibauftrag, seine Ablehnung und das Echo vom Bus. Wird nie automatisch gelöscht |
| `recordings/*.log` | Aufzeichnungen im candump-Format, lesbar mit SavvyCAN und den can-utils. Daneben eine `.json` mit Herkunft und Verlusten |
| `dbc/*.dbc` | geladene DBC-Dateien |

Eine Aufzeichnung endet von selbst, wenn weniger als 500 MB frei sind.

## Was die Anzeige bedeutet

- **Verloren im CAN-Controller**: Überläufe im Controller. Jeder steht für mindestens einen Rahmen, die genaue Zahl kennt niemand.
- **Verloren im Gerät**: Die Warteschlange der Firmware war voll, weil die Strecke zu langsam ist.
- **Verloren auf der Strecke**: abgeschickt, aber nicht angekommen.
- **Verbindungsabbrüche**: Was währenddessen am Bus war, ist unbekannt.
- **Vom Gerät angenommen** heißt noch nicht gesendet. Erst "Auf dem Bus" im Schreibprotokoll belegt, dass ein anderer Knoten den Rahmen quittiert hat.

Zyklische Rahmen taktet das Portal, nicht die Firmware. Der Abstand schwankt deshalb um einige Millisekunden, über BLE stärker.

## Als Dienst

Für einen Raspberry Pi, der dauerhaft läuft. Vorher `uv sync --no-dev` und `can-portal passwd` als dieser Benutzer ausführen. `/etc/systemd/system/can-portal.service`, Benutzer und Pfade anpassen:

```ini
[Unit]
Description=CAN portal
After=network-online.target bluetooth.target
Wants=network-online.target

[Service]
User=BENUTZER
WorkingDirectory=PFAD/ZUM/REPO/bridge/portal
ExecStart=PFAD/ZUM/REPO/bridge/portal/.venv/bin/can-portal serve --listen LAN-ADRESSE
Restart=on-failure
NoNewPrivileges=yes

[Install]
WantedBy=multi-user.target
```

Der Benutzer braucht für USB die Gruppe `dialout`. Der Dienst ist auf einem Raspberry Pi noch nicht erprobt.

## Tests

```sh
BRIDGE_SIM=PFAD/ZU/build/sim/zephyr/zephyr.exe uv run pytest
uv run ruff check . && uv run ruff format --check .
```

`BRIDGE_SIM` ist die Firmware als Linux-Programm. Ohne die Variable werden die Tests übersprungen, die Sperre, Verluste und den ganzen Weg bis zum simulierten Bus prüfen.
