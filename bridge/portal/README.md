# Portal der CAN-Brücke

Lokaler Webdienst für den Raspberry Pi. Zeigt die Rahmen je CAN-ID live an, deutet sie über eine DBC-Datei, zeichnet auf und schreibt nach Freischaltung einzelne oder zyklische Rahmen. Die Schreibsperre sitzt in der [Firmware](../firmware), das Portal kann sie nicht umgehen.

## Starten

Braucht Python ab 3.11 und [uv](https://docs.astral.sh/uv/).

```sh
cd bridge/portal
uv sync --no-dev
uv run --no-dev can-portal passwd
uv run --no-dev can-portal serve --device serial:/dev/serial/by-id/NAME_DES_GERÄTS
```

Danach http://127.0.0.1:8080 öffnen. Über BLE heißt das Gerät `ble:AA:BB:CC:DD:EE:FF` und muss vorher gekoppelt sein, siehe [erster-aufbau.md](../../Docs/Markdown/erster-aufbau.md).

Ohne Hardware läuft das Portal gegen den Simulator, den die [Firmware-Anleitung](../firmware/README.md#simulator) beschreibt: `--device serial:/dev/pts/N`. Portal und Aufzeichnungen kennzeichnen das als Simulation.

## Zugriff aus dem Netz

Das Portal hört nur auf dem eigenen Rechner, bis `--listen` eine andere Adresse nennt, etwa die LAN-Adresse des Raspberry Pi. Es beantwortet nur Anfragen aus privaten Netzen und nur nach Anmeldung. Die Übertragung ist unverschlüsseltes HTTP: Wer im selben Netz mitlesen kann, sieht auch das Passwort. In einem Netz mit fremden Geräten besser bei `127.0.0.1` bleiben und einen SSH-Tunnel benutzen (`ssh -L 8080:127.0.0.1:8080 ...`). Keine Portweiterleitung ins Internet einrichten.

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

`/etc/systemd/system/can-portal.service`, Benutzer und Pfade anpassen:

```ini
[Unit]
Description=CAN portal
After=network-online.target bluetooth.target
Wants=network-online.target

[Service]
User=BENUTZER
WorkingDirectory=PFAD/ZUM/REPO/bridge/portal
ExecStart=PFAD/ZUM/REPO/bridge/portal/.venv/bin/can-portal serve --device serial:/dev/serial/by-id/NAME_DES_GERÄTS --listen LAN-ADRESSE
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
