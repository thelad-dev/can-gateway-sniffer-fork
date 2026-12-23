# Plan: CAN-Brücke mit Funkstrecke und lokalem Webportal

Ziel: Ein DA14695-Board mit aufgestecktem MCP2518FD Click hängt am CAN-Bus und reicht die Rahmen an einen Rechner weiter. Hauptweg ist ein Notebook mit Windows 10 am USB-Kabel, Linux, ein Raspberry Pi und BLE bleiben möglich. Dort zeigt ein lokales Webportal den Bus live an, deutet ihn über DBC-Dateien, zeichnet auf und kann nach bewusster Freischaltung schreiben.

## Annahme

- Gemeint ist das **DA14695-00HQDEVKT-U** (DA14695 USB Development Kit). Erkennbar an: schmale Platine mit USB-Stecker am Rand, zwei mikroBUS-Steckplätzen, Aufdruck "DA14695", einem J-Link-Chip von SEGGER und einer Taste K1. Das größere DA14695-00HQDEVKT-P (Pro) besteht aus Grundplatine und aufgesteckter Tochterkarte; dafür wäre ein eigenes Overlay nötig.
- Das Click-Board entspricht dem Schaltplan `docs/datasheets/mcp2518fd-2-click-schematic-v100.pdf`.
- Es geht zuerst um einen klassischen CAN-Bus mit 500 kBit/s. CAN FD ist nicht enthalten.
- Portal und Browser laufen auf demselben Notebook oder im selben lokalen Netz.

## Zwei Wege

1. **Eigene Zephyr-Firmware mit eigenem Protokoll (gewählt).** Dieselben Nachrichten laufen über USB und über BLE. Die Schreibsperre sitzt in der Firmware.
2. **Fertige Firmware CANnectivity (`gs_usb`) plus SocketCAN (verworfen).** Der Raspberry Pi bekäme ohne eigenen Code eine normale `can0`-Schnittstelle, mit der auch SavvyCAN direkt arbeitet. Dagegen spricht: Jeder Prozess auf dem Raspberry Pi dürfte schreiben, eine Liste erlaubter IDs, eine Obergrenze und ein Zeitablauf in der Firmware fehlen, und BLE gibt es nicht. Wer nur mithören will, fährt mit einem USB-CAN-Adapter und SavvyCAN weiterhin am einfachsten.

Übernommen werden vorhandene Bausteine, wo sie passen: Zephyr (CAN, BLE, USB, COBS), `python-can` für Mitschnittdateien, `cantools` für DBC, `pyserial` für USB, `bleak` für BLE, `aiohttp` für den Webteil. Mitschnitte entstehen im candump-Format, das SavvyCAN öffnen kann.

## Befunde, die den Weg bestimmen

- **CAN-Treiber und GPIO-Treiber passen in Zephyr nicht zusammen.** `can_mcp251xfd` verlangt einen Pegel-Interrupt, `gpio_smartbond` lehnt ihn mit `-ENOTSUP` ab. Die Firmware würde bauen, der CAN-Controller aber nie starten. Gilt auch für v4.5.1 und main; im CAN-Treiber ist keine Änderung vorgesehen (Zephyr-Issue 117799). Lösung hier: ein kleiner GPIO-Vorsatz im eigenen Ordner, der den Pegel-Interrupt aus der Flanke und dem gelesenen Pegel nachbildet. Zephyr selbst bleibt ungepatcht.
- **Der eingebaute Funk des Raspberry Pi 4 und 5 kann voraussichtlich kein 2M PHY.** Die Rechnung in `funkstrecke.md` geht deshalb von 1M aus.
- **Zephyr v4.5.0 statt v4.5.1.** v4.5.1 ist vom 17.12.2026 und damit jünger als 14 Tage. Es enthält zwei Korrekturen am BLE-Treiber dieses Chips. Ab dem 31.12.2026 sollte auf v4.5.1 gewechselt werden, möglichst vor dem ersten BLE-Versuch.
- **Zufallszahlen.** Das Board erlaubt in Zephyr bei BLE einen Test-Zufallsgenerator. Für die Kopplung wird er abgeschaltet und der Hardware-Zufallsgenerator erzwungen.

## Sperrlogik

- Start immer in Listen-Only. Der Controller sendet dann nichts, auch keine Quittungen.
- Schreiben braucht drei Schritte: Liste erlaubter IDs setzen (nach dem Start leer), freischalten mit Dauer (höchstens 300 s), Rahmen senden.
- Zurück auf Listen-Only bei: Ablauf, ausdrücklichem Sperren, Verbindungsabbruch, 2 s ohne Lebenszeichen des Portals, Bus-Off, Neustart. Ein Watchdog startet die Firmware neu, falls sie hängt.
- Obergrenze je ID und insgesamt, geprüft über ein gleitendes Fenster von einer Sekunde.
- Freischalten wird abgelehnt, solange der Bus stumm ist. So fällt ein falsch gesteckter Taktjumper auf, bevor mit falscher Bitrate gesendet wird. Für den Tischaufbau gibt es einen ausdrücklichen Schalter dafür.

## Ablehnung: was ein erfahrener Kollege bemängeln würde

- eine Sperre, die nur im Portal sitzt oder an einer blockierten Funkstrecke hängen bleibt
- verlorene Rahmen, die niemand sieht
- eine Simulation, die wie ein echtes Gerät aussieht
- "baut" als Beleg für "läuft"
- geratene Fahrzeugwerte oder mitgelieferte Rahmen

## Nachweis

- `west build -b da14695_dk_usb` gelingt
- Tests für Protokoll, Sperrlogik und GPIO-Vorsatz auf `native_sim`
- Portal-Tests unter Windows bei GitHub Actions, mit nachgebildetem Gerät
- Portal-Tests gegen die echte Firmware als `native_sim`-Programm mit simuliertem Bus
- Portal im Browser: Notebook mit 1366x768, Desktop und Handy

Ohne Gerät nicht belegbar: Funkstrecke, Durchsatz, USB am echten Chip, SPI-Zeitverhalten, Kopplung, Verhalten am Bus. Ohne Windows-Notebook: Treiber, Gerätesuche und Start per Doppelklick.

## Grenze

- Die alte Firmware (`application/`, `config/`, `mcp25xxfd_driver/`, `tests/`, Build-Skripte) bleibt unverändert.
- In diesem Schritt kein Flashen, kein Gerät, kein Fahrzeug, keine Einrichtung auf einem Raspberry Pi.
- Keine Fahrzeugwerte, keine fertigen Rahmen, keine DBC-Datei für ein Fahrzeug.
- Wiedergabe zeigt einen Mitschnitt im Portal an. Sie sendet nichts auf den Bus.

## Reihenfolge

1. Funkstrecke rechnen
2. Protokoll
3. Firmware
4. Portal
5. Anleitung für den Tischaufbau
