# Erster Aufbau: Tisch, dann Fahrzeug

Noch ist nichts davon an echter Hardware gelaufen. Firmware, Sperre und Portal sind im Simulator geprüft. Diese Anleitung ist deshalb zugleich der erste Versuch: Weicht ein Schritt vom erwarteten Ergebnis ab, dort anhalten und nicht zum nächsten gehen.

**Bis Schritt 6 bleibt das Fahrzeug aus dem Spiel.**

## Was gebraucht wird

- DA14695 USB Development Kit (DA14695-00HQDEVKT-U) und MCP2518FD Click
- Rechner oder Raspberry Pi mit USB
- für Schritt 4 zwei weitere aktive CAN-Knoten, zum Beispiel zwei USB-CAN-Adapter. Mit nur einem geht es auch, siehe dort
- Multimeter, für Schritt 6 Lötkolben

## 1. Boards ansehen

1. Das Development Kit hat einen USB-Stecker am Rand, zwei mikroBUS-Steckplätze, einen J-Link-Chip von SEGGER und die Taste K1. Besteht das Board stattdessen aus einer Grundplatine mit aufgesteckter Karte, ist es das Pro-Kit. Dafür passt die Firmware nicht.
2. Jumper am Click-Board (Bezeichnungen laut [Schaltplan](../../docs/datasheets/mcp2518fd-2-click-schematic-v100.pdf)):

   | Jumper | Stellung |
   | --- | --- |
   | 20/40 MHz | **40 MHz**. Sonst stimmt die Bitrate nicht |
   | VIO SEL | **3V3**. Der DA14695 verträgt keine 5 V an seinen Pins |
   | STBY | Auslieferungszustand, Transceiver aktiv |

3. Das Click-Board stromlos in **Steckplatz 1** (mikroBUS 1) stecken, Kerbe auf Kerbe. Steckplatz 2 bleibt leer.
4. Ohne Strom zwischen CANH und CANL messen: rund 120 Ohm. Das ist der feste Busabschluss R1/R2. Am Tisch ist er nützlich, am Fahrzeug muss er weg (Schritt 6).

## 2. Flashen

Die Firmware nach [bridge/firmware/README.md](../../bridge/firmware/README.md) bauen. Ab dem 31.12.2026 vorher auf Zephyr v4.5.1 wechseln: Es enthält zwei Korrekturen am BLE-Treiber dieses Chips.

Der Flash enthält danach nur noch diese Firmware, die bisherige ist weg. Zum Flashen gehören die J-Link-Software von SEGGER und `ezFlashCLI`:

```sh
pip install ezFlashCLI
west flash -d build/bridge
```

Meldungen der Firmware kommen über den J-Link als serielle Schnittstelle, 115200 Baud:

```sh
picocom -b 115200 /dev/serial/by-id/*J-Link*
```

Erwartet: Zephyr meldet sich nach einem Reset. `CAN controller does not answer` heißt: Click-Board sitzt falsch, steht im falschen Steckplatz oder VIO SEL steht falsch.

## 3. Verbindung über USB, noch ohne Bus

1. `ls /dev/serial/by-id/` zeigt neben dem J-Link einen Eintrag mit `CAN_bridge`. Fehlt er, erreicht der USB-Anschluss des Chips den Rechner nicht. Dann hier anhalten.
2. Portal nach [bridge/portal/README.md](../../bridge/portal/README.md) starten, mit diesem Eintrag als `--device serial:...`.
3. Erwartet: "Verbunden: USB", "Nur lesen", kein Hinweis auf eine Simulation, keine Rahmen.
4. Eine beliebige ID in die Liste setzen und ohne den Schalter für den stummen Bus freischalten. Erwartet: Ablehnung, weil der Bus stumm ist.

## 4. Mithören am Tischbus

Aufbau: CANH an CANH, CANL an CANL, GND verbinden. An beiden Enden der Leitung je 120 Ohm. Das Click-Board bringt seine schon mit und gehört deshalb an ein Ende. Gemessen ohne Strom: rund 60 Ohm zwischen CANH und CANL. Am DB9-Stecker liegt CANH auf Pin 7, CANL auf Pin 2, GND auf Pin 3.

**Zwei aktive Knoten sind nötig.** Die Brücke quittiert im Mithörbetrieb nichts. Sendet nur ein einzelner Knoten, bekommt er keine Quittung, wiederholt endlos und zählt Fehler. Im Portal kommt dann nichts an, obwohl alles richtig verdrahtet ist.

1. Knoten A und B auf 500 kBit/s stellen, beide aktiv. Mit SocketCAN: `ip link set can0 up type can bitrate 500000`.
2. Auf A `cangen can0 -g 10 -I i -L 8 -n 6000` starten.
3. Erwartet: 6000 Rahmen im Portal, 0 verloren, keine Fehler an A.
4. Dann mit voller Last: `cangen can0 -g 0 -I i -L 8 -n 200000`. Rahmenzahl und Verluste notieren. Erst dieser Versuch zeigt, ob SPI und USB einen vollen Bus tragen.

Mit nur einem zweiten Knoten: In Schritt 5 freischalten, mit dem Schalter für den stummen Bus. Freigeschaltet quittiert die Brücke, und der andere Knoten kann senden.

## 5. Schreiben am Tischbus

1. ID `123` mit 10 je Sekunde erlauben, für 30 Sekunden freischalten, Daten `01 02` einmal senden. Erwartet: Der andere Knoten zeigt den Rahmen (`candump can0`), im Schreibprotokoll steht "Auf dem Bus".
2. Zyklisch mit 200 ms senden und die Zeit ablaufen lassen. Erwartet: Nach 30 Sekunden kommt nichts mehr.
3. Wieder freischalten, zyklisch senden und nacheinander prüfen, dass der andere Knoten sofort oder nach höchstens etwa 2 Sekunden nichts mehr empfängt:
   - "Schreiben sperren"
   - USB-Kabel ziehen
   - Portal beenden, auch hart mit `kill -9`
   - Reset am Board
4. Danach steht das Portal jedes Mal auf "Nur lesen", nach Abbruch und Reset ist die Liste leer.

**Erst wenn alle vier Fälle stimmen, geht es weiter.**

### BLE

1. Taste K1 drücken. Das öffnet das Koppeln für 60 Sekunden.
2. Auf dem Raspberry Pi `bluetoothctl` starten, dann `scan on`, das Gerät `CAN-Bridge` suchen, `scan off`, `pair ADRESSE`.
3. Den sechsstelligen Schlüssel eingeben, den die Firmware auf der J-Link-Schnittstelle ausgibt.
4. Portal mit `--device ble:ADRESSE` starten.
5. Den Versuch mit voller Last aus Schritt 4 wiederholen und die Verluste mit [funkstrecke.md](funkstrecke.md) vergleichen. `btmgmt phy` zeigt, ob der Funk 2M PHY kann.
6. Die vier Fälle aus Schritt 5 wiederholen, statt des Kabels `bluetoothctl disconnect ADRESSE`.

Es kann nur ein Rechner gekoppelt sein, ein neuer ersetzt den alten.

## 6. Vor dem Fahrzeug

1. **R1 und R2 auf dem Click-Board auslöten.** Ein fertiger Fahrzeugbus ist schon abgeschlossen, ein weiterer Abschluss stört ihn auch beim reinen Mithören.
2. Am stromlosen Board zwischen CANH und CANL messen. Rund 120 Ohm dürfen nicht mehr da sein, sondern mehrere Kiloohm.
3. Taktjumper noch einmal ansehen: 40 MHz.
4. Der Tischbus braucht ab jetzt zwei eigene Abschlüsse. Schritt 4 damit wiederholen.

## 7. Am Fahrzeug

Nur im Stand, nicht auf öffentlicher Straße und nicht während der Fahrt.

1. Bitrate des Busses klären. Die Vorgabe ist 500 kBit/s. Mit falscher Bitrate kommt im Mithörbetrieb nichts an, es stört aber auch nicht.
2. Bei ausgeschaltetem Fahrzeug anschließen, erst GND, dann CANH und CANL. Polung prüfen.
3. Nur mithören und aufzeichnen. Fahrzeug einschalten und auf Warnmeldungen achten. Erscheint eine, die vorher nicht da war: ausschalten, abklemmen.
4. Schreiben ist ein eigener, späterer Schritt. Er setzt voraus, dass die ID, ihre Bedeutung und ihr üblicher Abstand am eigenen Fahrzeug aufgezeichnet und verstanden sind. IDs von Lenkung, Bremse, Airbag, Antrieb und Wegfahrsperre gehören nicht auf die Liste. Die Brücke kann solche IDs nicht erkennen, sie lässt genau das zu, was auf der Liste steht.

Aufzeichnungen aus dem Fahrzeug können die Fahrgestellnummer und Bewegungsdaten enthalten. Nicht veröffentlichen.
