# Funkstrecke: BLE oder USB?

**Ergebnis: beides über dasselbe Protokoll, USB zuerst.** USB trägt einen voll ausgelasteten Bus mit großer Reserve und ist der Weg für Inbetriebnahme und vollständige Mitschnitte. BLE reicht rechnerisch für einen Bus bis etwa 50 % Last, am eingebauten Funk eines Raspberry Pi mit wenig Reserve darüber.

Alle Durchsatzwerte der Strecken sind gerechnet oder zitiert. Gemessen ist nur, wie schnell das Board die Rahmen beim CAN-Controller abholt: rund 2800 je Sekunde, siehe [Eine zweite Engstelle](#eine-zweite-engstelle). Bei USB begrenzt das und nicht das Kabel.

## Was vom Bus kommt

Klassisches CAN, 500 kBit/s, 8 Datenbytes, inklusive 3 Bit Pause zwischen den Rahmen. Der kleinere Wert gilt ohne Stopfbits, der größere im schlechtesten Fall.

| Rahmen | Bits | Rahmen/s bei 100 % Last |
| --- | --- | --- |
| 11-Bit-ID | 111 bis 135 | 3704 bis 4505 |
| 29-Bit-ID | 131 bis 160 | 3125 bis 3817 |

Welche Last der Bus im Fahrzeug hat, ist unbekannt. Gerechnet wird mit 30 %, 50 % und 70 %, dazu 100 % als Grenze.

## Was über die Strecke muss

Das Protokoll (`protokoll.md`) braucht je Rahmen 5 Byte plus Daten (11-Bit-ID) und je Paket 20 Byte Kopf. In eine BLE-Notification mit 244 Byte passen 17 Rahmen mit 8 Datenbytes.

| Buslast | Rahmen/s | Pakete/s | Nutzdaten |
| --- | --- | --- | --- |
| 30 % | 1220 | 72 | 138 kBit/s |
| 50 % | 2033 | 120 | 231 kBit/s |
| 70 % | 2846 | 167 | 323 kBit/s |
| 100 % | 4065 | 239 | 461 kBit/s |

Mit 29-Bit-IDs sind es bei gleicher Last weniger Rahmen, die Datenrate liegt 2 bis 3 % niedriger. Kürzere Rahmen erhöhen die Zahl der Rahmen je Sekunde und verschieben die Grenze etwas nach unten.

## Was BLE tragen kann

Ein Sendezyklus besteht aus Datenpaket, 150 µs Pause, leerer Antwort, 150 µs Pause. Mit 251 Byte Nutzlast im Link Layer (davon 244 für die Anwendung) und Verschlüsselung:

| Verbindung | Zyklus | Obergrenze Anwendung |
| --- | --- | --- |
| 2M PHY, 251 Byte | 1408 µs | 1386 kBit/s |
| 1M PHY, 251 Byte | 2500 µs | 781 kBit/s |
| 1M PHY, 27 Byte (ohne Längenerweiterung) | 708 µs | 226 kBit/s |

Zum Abgleich:

- Nordic nennt für seinen eigenen Stack 1321 kBit/s (2M) und 738 kBit/s (1M) bei 50 ms Ereignislänge. Die Rechnung passt also zur Praxis unter Laborbedingungen.
- Mit einem Linux-Rechner und BlueZ sind in einem Zephyr-Issue rund 640 kBit/s bei 2M PHY dokumentiert, also knapp die Hälfte der Obergrenze.

**Welcher PHY geht am Raspberry Pi?** Der Raspberry Pi 4 und 5 nutzt den CYW43455. Eine Untersuchung von Argenox führt 2M PHY dort als nicht unterstützt. Das ist eine einzelne Quelle. Am eigenen Gerät zeigt es `btmgmt phy`: Steht `LE2MTX LE2MRX` nicht unter "Supported phys", bleibt es bei 1M.

Nimmt man wie im BlueZ-Beispiel die halbe Obergrenze als erreichbar an, ergibt sich:

| Strecke | erreichbar (Annahme) | 30 % | 50 % | 70 % | 100 % |
| --- | --- | --- | --- | --- | --- |
| 1M PHY, eingebauter Funk | 390 kBit/s | ja | ja, Faktor 1,7 | knapp, Faktor 1,2 | nein |
| 2M PHY, USB-Dongle mit BT 5 | 690 kBit/s | ja | ja, Faktor 3 | ja, Faktor 2,1 | ja, Faktor 1,5 |
| ohne Längenerweiterung | 113 kBit/s | nein | nein | nein | nein |

WLAN auf 2,4 GHz teilt sich beim eingebauten Funk Chip und Antenne mit Bluetooth und drückt den Wert weiter. 5-GHz-WLAN oder ein Netzwerkkabel vermeidet das.

## Was USB tragen kann

USB Full Speed überträgt im Bulk-Betrieb höchstens 19 Pakete zu 64 Byte je Millisekunde, das sind 9728 kBit/s. Ein voll ausgelasteter Bus braucht 461 kBit/s, also rund 5 % davon. Das Board wird über dasselbe Kabel versorgt.

## Entscheidung

| | USB | BLE |
| --- | --- | --- |
| Reserve bei 50 % Last | etwa 40-fach | etwa 1,7-fach (1M, Annahme) |
| Kopplung | entfällt, Kabel steckt | nötig, mit Passkey |
| Raspberry Pi | muss beim Board liegen | darf einige Meter entfernt sein |
| geeignet für | Inbetriebnahme, vollständige Mitschnitte | Ansehen, einzelne Tasten suchen, Schreiben |

Das Board muss im Fahrzeug ohnehin mit Strom versorgt werden. Kann der Raspberry Pi daneben liegen, ist USB die bessere Wahl. BLE lohnt sich, wenn er woanders liegen soll. Weil beide Wege dieselben Nachrichten übertragen, lässt sich das später ohne Umbau wechseln.

Reicht die Strecke nicht, gehen Rahmen verloren. Das wird gezählt und im Portal angezeigt.

## Eine zweite Engstelle

Zwischen CAN-Controller und Prozessor liegt SPI mit 16 MHz. Der Zephyr-Treiber holt die Rahmen über mehrere SPI-Zugriffe ab. Gemessen am Board, im internen Loopback und mit dem Portal am USB: Salven von 64 Rahmen mit voller Busgeschwindigkeit kommen vollständig an, abgeholt werden dabei rund 2800 Rahmen/s. Kürzere Spitzen fängt der Empfangspuffer mit 32 Rahmen auf. Ein dauerhaft voller Bus mit rund 4000 Rahmen/s verliert also Rahmen. Läuft der Empfangspuffer im Controller über, erscheint das im Portal als eigener Zähler "Überläufe im Controller".

## Quellen

- Bluetooth Core Specification, Vol 6, Part B: Paketaufbau, T_IFS 150 µs, Längenerweiterung bis 251 Byte (Grundlage der Rechnung)
- ISO 11898-1: Rahmenaufbau und Bitstopfen (Grundlage der Rechnung)
- USB 2.0 Specification, Abschnitt 5.8.4: Bulk-Übertragung bei Full Speed
- Nordic, Bluetooth Low Energy data throughput: https://docs.nordicsemi.com/r/bundle/sds_s145/page/sds/s1xx/ble_data_throughput/ble_data_throughput.html
- BLE-Durchsatz mit BlueZ: https://github.com/zephyrproject-rtos/zephyr/issues/31742
- BLE-Funktionen der Raspberry-Pi-Modelle: https://argenox.com/library/bluetooth-low-energy/using-raspberry-pi-ble
