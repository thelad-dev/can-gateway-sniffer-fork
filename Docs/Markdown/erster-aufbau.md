# Erster Aufbau: Tisch, dann Fahrzeug

Sichern, Zurückspielen, Flashen, der erste Test und die Verbindung über USB sind an echter Hardware gelaufen, unter Linux und ohne Bus. Ab Schritt 4 und bei BLE ist alles nur im Simulator geprüft. Weicht ein Schritt vom erwarteten Ergebnis ab, dort anhalten und nicht zum nächsten gehen.

**Bis Schritt 6 bleibt das Fahrzeug aus dem Spiel.**

## Was gebraucht wird

- DA14695 USB Development Kit (DA14695-00HQDEVKT-U) und MCP2518FD Click
- zum Sichern und Flashen ein Linux-Rechner
- für das Portal ein Notebook mit Windows 10 oder Linux. Ein Raspberry Pi kann später folgen
- für Schritt 4 zwei weitere aktive CAN-Knoten, zum Beispiel zwei USB-CAN-Adapter. Mit nur einem geht es auch, siehe dort
- Multimeter, für Schritt 6 Lötkolben

## 1. Boards ansehen

1. Das Development Kit hat einen USB-Stecker am Rand, zwei mikroBUS-Steckplätze, einen J-Link-Chip von SEGGER und die Taste K1. Besteht das Board stattdessen aus einer Grundplatine mit aufgesteckter Karte, ist es das Pro-Kit. Dafür passt die Firmware nicht.
2. Am Rechner meldet es sich mit `lsusb` als SEGGER J-Link (`1366:0105`, mit serieller Schnittstelle). Dazu kommt das eigene USB des Chips. Was dort steht, bestimmt die Firmware auf dem Board, zum Beispiel `2dcf:6003` "DA1469x CDC/SmartMSD device" mit einem kleinen Massenspeicher.
3. Jumper am Click-Board (Bezeichnungen laut [Schaltplan](../../docs/datasheets/mcp2518fd-2-click-schematic-v100.pdf)):

   | Jumper | Stellung |
   | --- | --- |
   | 20/40 MHz | **40 MHz**. Sonst stimmt die Bitrate nicht |
   | VIO SEL | **3V3**. Der DA14695 verträgt keine 5 V an seinen Pins |
   | STBY | Auslieferungszustand, Transceiver aktiv |

4. Click-Board noch nicht aufstecken. Ohne Strom zwischen CANH und CANL messen: rund 120 Ohm. Das ist der feste Busabschluss R1/R2. Am Tisch ist er nützlich, am Fahrzeug muss er weg (Schritt 6).

## 2. Vorhandene Firmware sichern, dann flashen

### Programme

Alles kommt in einen eigenen Ordner im Benutzerverzeichnis, ohne Systempakete:

```sh
mkdir -p ~/da14695 && cd ~/da14695
python3 -m venv venv && . venv/bin/activate
pip install ezFlashCLI==1.0.29
ezFlashCLI list
```

- **ezFlashCLI** liest und schreibt den Flash über den J-Link. MIT-Lizenz.
- **J-Link-Bibliothek von SEGGER**: Version 7.98i liegt dem Paket schon bei. Die J-Link-Software von SEGGER muss dafür nicht installiert werden. Sie ist proprietär und kostenlos, darf aber nur mit echten J-Link-Sonden oder lizenzierten Produkten benutzt werden. Der J-Link auf dem Development Kit ist einer. Weitergeben darf man die Bibliothek nicht. Wer `ezFlashCLI` startet, stimmt dieser Lizenz zu.
- **Zugriffsrecht auf den J-Link**: Findet `ezFlashCLI list` nichts, fehlt unter Linux die udev-Regel. Das ist der einzige Schritt, der einmal Administratorrechte braucht. `ezFlashCLI` nennt den genauen Kopierbefehl. Danach `sudo udevadm control --reload` und das Board neu einstecken.

Hängen mehrere J-Links am Rechner, vor jeden Befehl die Seriennummer setzen: `ezFlashCLI -j NUMMER ...`.

### Sichern

Schon `probe` hält das laufende Programm an, das eigene USB des Chips verschwindet dann. `ezFlashCLI go` startet es wieder. Der Inhalt bleibt dabei unverändert.

Meldet ein Befehl "Cannot connect to J-Link", denselben Befehl wiederholen. Das kommt gelegentlich vor.

1. Baustein bestimmen:

   ```sh
   ezFlashCLI probe
   ```

   Steht dort "Device Id: Not Found", hier anhalten. Dann passt das Lesen nicht zum Baustein.

2. Größe bestimmen. Die Zahl im Namen ist die Größe in Megabit: `W25Q32JW` und `MX25U3235F` haben 32 MBit, also 4 MB = `0x400000`. 16 MBit sind `0x200000`, 64 MBit `0x800000`. Im Zweifel ins Datenblatt sehen, nicht in die Datenbank von ezFlashCLI: Dort sind einzelne Größen falsch.

3. Zweimal vollständig lesen und vergleichen, hier für 4 MB. Ein Durchgang dauert rund 40 Sekunden:

   ```sh
   ezFlashCLI read_flash_bin 0 0x400000 sicherung-1.bin
   ezFlashCLI read_flash_bin 0 0x400000 sicherung-2.bin
   cmp sicherung-1.bin sicherung-2.bin && echo gleich
   ```

   Weichen sie ab, noch einmal lesen. Bleibt es dabei, nicht flashen.

4. Prüfen, ob die Sicherung echt und vollständig ist:

   ```sh
   stat -c %s sicherung-1.bin                    # genau 4194304
   head -c 2 sicherung-1.bin                     # Pp, Kennung des Produktkopfs
   od -A x -t x1z -N 32 -j 0x2000 sicherung-1.bin # beginnt meist mit Qq, Kennung des Programms
   cmp <(head -c 2097152 sicherung-1.bin) <(tail -c 2097152 sicherung-1.bin)
   sha256sum sicherung-1.bin > sicherung-1.sha256
   ```

   Fehlt `Pp` am Anfang, ist nicht der Flash-Inhalt gelesen worden. Der letzte `cmp` muss einen Unterschied melden. Sind beide Hälften gleich, ist der Baustein kleiner als angenommen und wurde doppelt gelesen.

5. Die Datei an einen zweiten Ort kopieren. Nicht veröffentlichen und nicht in dieses Repo legen: Sie enthält fremde Software und kann Schlüssel aus einer Kopplung enthalten.

Gesichert ist damit der ganze QSPI-Flash. Der einmal beschreibbare Speicher im Chip (OTP) gehört nicht dazu, keiner der Schritte hier ändert ihn. Die Befehle `write_otp` und `erase_flash` nicht benutzen.

### Zurückspielen

```sh
sha256sum -c sicherung-1.sha256
ezFlashCLI write_flash 0 sicherung-1.bin
ezFlashCLI read_flash_bin 0 0x400000 kontrolle.bin
cmp sicherung-1.bin kontrolle.bin && echo gleich
ezFlashCLI go
```

Die Sicherung überschreibt den ganzen Baustein, ein Löschen vorher ist nicht nötig. Danach das Board neu einstecken. Es muss sich mit `lsusb` wieder so melden wie vor dem ersten Flashen.

**Das Zurückspielen einmal ausprobieren, solange noch nichts davon abhängt**, am besten gleich nach dem ersten Test unten. Bricht ein Schreibvorgang ab, startet das Board nicht mehr, der J-Link erreicht den Chip aber weiter. Dann den Vorgang wiederholen.

### Erster Test: nur Board und Click-Board

An den CAN-Anschluss kommt nichts, kein Kabel und kein Bus.

1. Board vom USB trennen. Click-Board in **Steckplatz 2** (mikroBUS 2) stecken, Kerbe auf Kerbe. Steckplatz 1 bleibt leer. Wieder einstecken.
2. Arbeitsordner nach [bridge/firmware/README.md](../../bridge/firmware/README.md) einrichten. In derselben Umgebung `ezFlashCLI==1.0.29` installieren, `west flash` ruft es auf.
3. Test bauen und flashen. **Damit ist die bisherige Firmware überschrieben**, die Sicherung muss vorher geprüft sein:

   ```sh
   west build -b da14695_dk_usb -d build/click PFAD/ZUM/REPO/bridge/firmware/tests/click
   west flash -d build/click
   ```

   Endet das Flashen mit "Download failed", stehen falsche Daten im Flash. Dann `ezFlashCLI go` aufrufen und noch einmal flashen, bis "Flash image success" erscheint.

4. Ausgabe über die serielle Schnittstelle des J-Link lesen, 115200 Baud. Danach den Reset-Taster drücken oder `ezFlashCLI go` aufrufen, der Test läuft dann von vorn:

   ```sh
   picocom -b 115200 /dev/serial/by-id/*J-Link*
   ```

5. Erwartet: drei Zeilen `PASS` und `PROJECT EXECUTION SUCCESSFUL`. `ezFlashCLI go` startet den Chip mehrmals hintereinander, abgebrochene Ausgaben davor sind normal.

| Test | prüft | wenn er scheitert |
| --- | --- | --- |
| Start | Controller antwortet über SPI, Takt läuft | "no answer": Sitz, Steckplatz und VIO SEL prüfen |
| `test_1_registers` | tausendmal dasselbe Register gelesen | SPI unzuverlässig, Takt in `boards/da14695_dk_usb.overlay` senken |
| `test_2_frames` | Rahmen aller Längen kommen unverändert zurück | "not received": Der Interrupt kommt nicht an |
| `test_3_full_load` | 4000 Rahmen so schnell wie möglich, keiner verloren | SPI oder Interrupt zu langsam, Ausgabe notieren |

Der Controller läuft dabei im **internen Loopback**: Er empfängt seine eigenen Rahmen, der Sendepin bleibt in Ruhe. Der Test liest vor dem Senden nach, dass dieser Modus wirklich eingestellt ist. Transceiver, CANH und CANL prüft er nicht. Der Taktjumper fällt nur mittelbar auf: Bei 20 MHz ist SPI mit 16 MHz zu schnell für den Controller, der Test scheitert dann vermutlich gleich am Anfang. Gemessen sind rund 1400 Rahmen je Sekunde. Das begrenzt der Prozessor, der hier zugleich sendet und empfängt, nicht der Bus.

Danach das Zurückspielen ausprobieren.

### Brücke flashen

Ab dem 31.12.2026 vorher auf Zephyr v4.5.1 wechseln: Es enthält zwei Korrekturen am BLE-Treiber dieses Chips.

```sh
west flash -d build/bridge
```

Meldungen kommen wieder über den J-Link. `CAN controller does not answer` darf nicht erscheinen, wenn der erste Test bestanden ist.

## 3. Verbindung über USB, noch ohne Bus

1. Unter Linux zeigt `ls /dev/serial/by-id/` neben dem J-Link einen Eintrag mit `CAN_bridge`. Unter Windows erscheint im Geräte-Manager unter "Anschlüsse (COM & LPT)" ein serielles USB-Gerät, dessen Hardware-ID `VID_2FE3&PID_0004` enthält. Für den J-Link keinen Treiber installieren, das Portal braucht ihn nicht. Fehlt der Anschluss, erreicht der USB-Anschluss des Chips den Rechner nicht. Dann hier anhalten.
2. Portal nach [bridge/portal/README.md](../../bridge/portal/README.md) starten. Es findet das Board selbst.
3. Erwartet: "Verbunden: USB", "Nur lesen", kein Hinweis auf eine Simulation, keine Rahmen.
4. Eine beliebige ID in die Liste setzen und ohne den Schalter für den stummen Bus freischalten. Erwartet: Ablehnung, weil der Bus stumm ist.

## 4. Mithören am Tischbus

Aufbau: CANH an CANH, CANL an CANL, GND verbinden. An beiden Enden der Leitung je 120 Ohm. Das Click-Board bringt seine schon mit und gehört deshalb an ein Ende. Gemessen ohne Strom: rund 60 Ohm zwischen CANH und CANL. Am DB9-Stecker liegt CANH auf Pin 7, CANL auf Pin 2, GND auf Pin 3.

**Zwei aktive Knoten sind nötig.** Die Brücke quittiert im Mithörbetrieb nichts. Sendet nur ein einzelner Knoten, bekommt er keine Quittung, wiederholt endlos und zählt Fehler. Im Portal kommt dann nichts an, obwohl alles richtig verdrahtet ist.

1. Knoten A und B auf 500 kBit/s stellen, beide aktiv. Mit SocketCAN: `ip link set can0 up type can bitrate 500000`.
2. Auf A `cangen can0 -g 10 -I i -L 8 -n 6000` starten.
3. Erwartet: 6000 Rahmen im Portal, 0 verloren, keine Fehler an A.
4. Dann mit voller Last: `cangen can0 -g 0 -I i -L 8 -n 200000`. Rahmenzahl und Verluste notieren. Hier sind Verluste zu erwarten: Die Brücke holt rund 2800 Rahmen/s ab, siehe [funkstrecke.md](funkstrecke.md#eine-zweite-engstelle).

Mit nur einem zweiten Knoten: In Schritt 5 freischalten, mit dem Schalter für den stummen Bus. Freigeschaltet quittiert die Brücke, und der andere Knoten kann senden.

## 5. Schreiben am Tischbus

1. ID `123` mit 10 je Sekunde erlauben, für 30 Sekunden freischalten, Daten `01 02` einmal senden. Erwartet: Der andere Knoten zeigt den Rahmen (`candump can0`), im Schreibprotokoll steht "Auf dem Bus".
2. Zyklisch mit 200 ms senden und die Zeit ablaufen lassen. Erwartet: Nach 30 Sekunden kommt nichts mehr.
3. Wieder freischalten, zyklisch senden und nacheinander prüfen, dass der andere Knoten sofort oder nach höchstens etwa 2 Sekunden nichts mehr empfängt:
   - "Schreiben sperren"
   - USB-Kabel ziehen
   - Portal beenden, auch hart mit `kill -9` oder dem Task-Manager
   - den Browser schließen. Hier dürfen es etwa 6 Sekunden sein
   - Reset am Board
4. Danach steht das Portal jedes Mal auf "Nur lesen", nach Abbruch und Reset ist die Liste leer.

**Erst wenn alle fünf Fälle stimmen, geht es weiter.**

### BLE

Erst nötig, wenn das Kabel wegfallen soll. Der Hauptweg ist USB.

1. Taste K1 drücken. Das öffnet das Koppeln für 60 Sekunden.
2. Auf dem Rechner mit dem Portal `bluetoothctl` starten, dann `scan on`, das Gerät `CAN-Bridge` suchen, `scan off`, `pair ADRESSE`.
3. Den sechsstelligen Schlüssel eingeben, den die Firmware auf der J-Link-Schnittstelle ausgibt.
4. Portal mit `--device ble:ADRESSE` starten.
5. Den Versuch mit voller Last aus Schritt 4 wiederholen und die Verluste mit [funkstrecke.md](funkstrecke.md) vergleichen. `btmgmt phy` zeigt, ob der Funk 2M PHY kann.
6. Die Fälle aus Schritt 5 wiederholen, statt des Kabels `bluetoothctl disconnect ADRESSE`.

Diese Schritte gelten für Linux. Unter Windows ist BLE nicht erprobt.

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

### Deutung am MQB e-Golf

**Ungeprüft am Fahrzeug, bis ein eigener Mitschnitt sie bestätigt.** Das Projekt [opendbc](https://github.com/commaai/opendbc) (MIT-Lizenz) pflegt mit [`vw_mqb.dbc`](https://github.com/commaai/opendbc/blob/dfc2b59919384371df3ae7fcd931f86515ea9c77/opendbc/dbc/vw_mqb.dbc) eine Beschreibung für die MQB-Plattform und führt den e-Golf 2014 bis 2020 dort als unterstützt auf. Die Datei liegt nicht in diesem Repo. Herunterladen und im Portal unter "DBC-Datei" laden, das Portal liest ihre 113 Botschaften ein.

- Sie beschreibt nur einen Teil des Verkehrs. IDs ohne Bedeutung sind normal.
- Welcher Bus des Fahrzeugs welche dieser Botschaften trägt, steht nicht darin.
- Bestätigen heißt: stehendes Fahrzeug, eine Sache ändern, etwa Blinker, Tür oder Licht, und in der Aufzeichnung nachsehen, ob genau das passende Signal folgt.
- Die Datei enthält auch Botschaften von Lenkung, Bremse und Airbag. Sie dient hier nur zum Lesen.

Aufzeichnungen aus dem Fahrzeug können die Fahrgestellnummer und Bewegungsdaten enthalten. Nicht veröffentlichen.
