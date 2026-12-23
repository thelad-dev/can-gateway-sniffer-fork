# Portal der CAN-Brücke

Lokaler Webdienst für ein Notebook am USB-Kabel des Boards, unter Windows 10 oder Linux. Zeigt die Rahmen je CAN-ID live an, deutet sie über eine DBC-Datei, zeichnet auf und schreibt nach Freischaltung einzelne oder zyklische Rahmen. Die Schreibsperre sitzt in der [Firmware](../firmware), das Portal kann sie nicht umgehen.

## Starten unter Windows

`start-windows.cmd` doppelklicken. Fehlt [uv](https://docs.astral.sh/uv/), fragt das Skript nach und lädt es in den Benutzerordner. uv holt dann Python und die Pakete. Administratorrechte sind nicht nötig, und es wird kein Treiber installiert: Windows 10 bringt den Treiber für den USB-Anschluss des Boards mit.

Beim ersten Start fragt das Fenster nach einem Passwort, danach öffnet sich der Browser. Das Portal läuft, solange das Fenster offen ist.

Erprobt sind unter Windows bisher nur die automatischen Tests auf einem Server von GitHub, mit einem nachgebildeten Gerät. Offen sind auf einem echten Notebook: der Doppelklick, die Erkennung des Boards als COM-Anschluss, voller Busverkehr und BLE.

## Starten unter Linux

Braucht [uv](https://docs.astral.sh/uv/).

```sh
uv run --no-dev --directory bridge/portal can-portal serve --open
```

Meldet das Portal "kein Zugriff", fehlt dem Benutzer die Gruppe `dialout` (`sudo usermod -aG dialout $USER`, danach neu anmelden). macOS müsste ebenso gehen, ist aber nicht erprobt.

## Gerät wählen

Das Portal findet das Board selbst, auch wenn es erst später oder erneut eingesteckt wird. Bei mehreren Boards eines angeben: `--device serial:COM5` oder `--device serial:/dev/serial/by-id/NAME`. Über BLE heißt das Gerät `ble:AA:BB:CC:DD:EE:FF` und muss vorher gekoppelt sein, siehe [erster-aufbau.md](../../Docs/Markdown/erster-aufbau.md).

Ohne Hardware läuft das Portal gegen den Simulator, den die [Firmware-Anleitung](../firmware/README.md#simulator) beschreibt, nur unter Linux: `--device serial:/dev/pts/N`. Portal und Aufzeichnungen kennzeichnen das als Simulation.

## Kommandozeile

Für Skripte und Assistenten, während das Portal läuft, auf demselben Rechner und unter demselben Benutzer. Unter Windows heißt der Aufruf `%USERPROFILE%\.local\bin\uv`, falls `uv` nicht gefunden wird.

```sh
uv run --no-dev --directory bridge/portal can-portal status
uv run --no-dev --directory bridge/portal can-portal read --seconds 5 --id 100 --id 200-2FF --decode
uv run --no-dev --directory bridge/portal can-portal record start
uv run --no-dev --directory bridge/portal can-portal record stop
uv run --no-dev --directory bridge/portal can-portal record list
uv run --no-dev --directory bridge/portal can-portal compare RUHE.log TASTE.log
```

- `read` gibt die Rahmen im candump-Format aus, `T` am Ende heißt selbst gesendet. Die letzte Zeile nennt Anzahl und Verluste.
- `compare` zeigt, welche IDs nur in einem Mitschnitt vorkommen und welche Bytes sich unterscheiden. Oben stehen Bytes, die in beiden fest sind, aber verschieden: die besten Kandidaten für einen Schalter. Zähler und Messwerte, die sich ohnehin bewegen, werden nur gezählt. Beide Mitschnitte gleich lang und im selben Zustand aufnehmen und dabei nur eine Sache ändern.

Schreiben und Freischalten gibt es hier nicht. Das geht nur im Browser nach der Anmeldung. Der Zugang der Kommandozeile liegt im Datenordner in `cli.json`, das Portal lässt damit nur Mitlesen und Mitschneiden zu. Vor einem Programm, das unter demselben Benutzer absichtlich am Portal vorbei auf den USB-Anschluss zugreift, schützt das nicht.

## Zugriff aus dem Netz

Das Portal hört nur auf dem eigenen Rechner, bis `--listen` eine andere Adresse nennt, etwa die LAN-Adresse des Rechners. Es beantwortet nur Anfragen aus privaten Netzen und nur nach Anmeldung. Die Übertragung ist unverschlüsseltes HTTP: Wer im selben Netz mitlesen kann, sieht auch das Passwort. In einem Netz mit fremden Geräten besser bei `127.0.0.1` bleiben und einen SSH-Tunnel benutzen (`ssh -L 8080:127.0.0.1:8080 ...`). Keine Portweiterleitung ins Internet einrichten.

## Dateien

Alles liegt unter Windows in `%LOCALAPPDATA%\can-portal`, unter Linux in `~/.local/share/can-portal`, änderbar mit `--data` vor dem Befehl. Nichts davon gehört in ein öffentliches Repo.

| Datei | Inhalt |
| --- | --- |
| `password` | Passwort als scrypt-Hash |
| `cli.json` | Adresse und Zugang für die Kommandozeile |
| `writes.jsonl` | jede Freischaltung und jeder Schreibauftrag, seine Ablehnung und das Echo vom Bus. Wird nie automatisch gelöscht |
| `recordings/*.log` | Aufzeichnungen im candump-Format, lesbar mit SavvyCAN und den can-utils. Daneben eine `.json` mit Herkunft und Verlusten |
| `dbc/*.dbc` | geladene DBC-Dateien |

Eine Aufzeichnung endet von selbst, wenn weniger als 500 MB frei sind.

## Was die Anzeige bedeutet

- **Verloren im CAN-Controller**: Überläufe im Controller. Jeder steht für mindestens einen Rahmen, die genaue Zahl kennt niemand.
- **Verloren im Gerät**: Die Warteschlange der Firmware war voll, weil die Strecke zu langsam ist.
- **Verloren auf der Strecke**: abgeschickt, aber nicht angekommen.
- **Verbindungsabbrüche**: Was währenddessen am Bus war, ist unbekannt.
- **Freischalten und Sperren** nehmen den Controller für einige Millisekunden vom Bus. Rahmen aus dieser Zeit fehlen und werden nicht gezählt.
- **Vom Gerät angenommen** heißt noch nicht gesendet. Erst "Auf dem Bus" im Schreibprotokoll belegt, dass ein anderer Knoten den Rahmen quittiert hat. Fehlt es, ist das kein Beweis für das Gegenteil: Beim Sperren und bei Verlusten kann das Echo verloren gehen.

Zyklische Rahmen taktet das Portal, nicht die Firmware. Der Abstand schwankt deshalb um einige Millisekunden, über BLE stärker.

## Ohne Browser wird gesperrt

Ist bei freigeschaltetem Schreiben einige Sekunden lang kein angemeldeter Browser verbunden, sperrt das Portal. Bricht das Netz ab, statt dass der Browser schließt, dauert es bis zu etwa 15 Sekunden. Wer schneller sperren muss, zieht den Stecker.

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
