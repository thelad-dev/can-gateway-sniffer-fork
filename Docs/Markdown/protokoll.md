# Protokoll zwischen CAN-Brücke und Portal, Version 1

Dieselben Nachrichten laufen über USB und BLE. Alle Zahlen sind little-endian. Maßgeblich ist der Code in `bridge/firmware/src/proto.c`; die Beispielnachrichten in `bridge/protocol/vectors.h` prüfen Firmware und Portal gegeneinander.

## Transport

- **BLE:** eine Nachricht je Notification beziehungsweise Write. Das Paket ist dort bereits abgegrenzt und durch eine Prüfsumme gesichert.
- **USB (CDC ACM):** Nachricht plus CRC-16/XMODEM (`crc16_itu_t` in Zephyr, `binascii.crc_hqx` in Python, Startwert 0, little-endian angehängt), zusammen COBS-kodiert, davor und danach ein Null-Byte. Nach einer Störung findet der Empfänger am nächsten Null-Byte wieder an.

Eine Nachricht ist höchstens 244 Byte lang.

## Kopf, 4 Byte

| Feld | Typ | Bedeutung |
| --- | --- | --- |
| version | u8 | 1 |
| type | u8 | siehe unten, Portal zu Gerät ab 0x80 |
| seq | u16 | Folgenummer je Richtung, plus 1 je Nachricht |

Eine Nachricht mit anderer Version wird nicht gedeutet. Das Gerät antwortet mit `RESULT` und Code `VERSION`.

## Gerät zu Portal

### 0x01 INFO, Antwort auf HELLO

| Feld | Typ |
| --- | --- |
| flags | u8, Bit 0: Bus ist simuliert |
| fw | 3 x u8, Firmware-Version |
| bitrate | u32 |
| boot_id | u32, Zufallswert je Start |
| max_ids | u8 |
| max_per_id | u16, Rahmen je Sekunde |
| max_total | u16, Rahmen je Sekunde |
| max_arm_s | u16, längste Freischaltung |

### 0x02 FRAMES

| Feld | Typ | Bedeutung |
| --- | --- | --- |
| base_us | u64 | Zeit seit Start des Geräts, Mikrosekunden |
| sent_before | u32 | in dieser Sitzung bereits abgeschickte Rahmen, ohne diese Nachricht |
| dropped | u32 | in dieser Sitzung im Gerät verworfene Rahmen (Warteschlange voll) |
| Rahmen | variabel | bis zum Ende der Nachricht |

Ein Rahmen:

| Feld | Typ | Bedeutung |
| --- | --- | --- |
| info | u8 | Bit 0 bis 3 Länge (0 bis 8), Bit 4 29-Bit-ID, Bit 5 RTR, Bit 6 selbst gesendet |
| dt_us | u16 | Abstand zu `base_us` |
| id | u16 oder u32 | u32 bei 29-Bit-ID |
| data | Länge | entfällt bei RTR |

Der Zeitstempel entsteht, wenn die Firmware den Rahmen aus dem Controller geholt hat. Er hinkt dem Bus um die SPI-Übertragung hinterher und löst auf dem DA14695 etwa 30 µs auf (Zähler mit 32768 Hz).

"Selbst gesendet" heißt: Der Controller hat den Rahmen gesendet und eine Quittung vom Bus bekommen.

### 0x03 STATUS, alle 250 ms und bei jeder Änderung

| Feld | Typ | Bedeutung |
| --- | --- | --- |
| state | u8 | 0 Listen-Only, 1 Schreiben frei, 2 Fehler (Controller vom Bus) |
| reason | u8 | Grund der letzten Sperre |
| bus | u8 | 0 aktiv, 1 Warnung, 2 passiv, 3 Bus-Off, 4 gestoppt |
| tec, rec | 2 x u8 | Fehlerzähler |
| n_allow | u8 | Zahl der erlaubten IDs |
| remaining_ms | u32 | Rest der Freischaltung |
| rx_total | u32 | empfangene Rahmen seit Start |
| sent | u32 | in dieser Sitzung abgeschickte Rahmen |
| dropped | u32 | wie in FRAMES |
| overruns | u32 | Überläufe im CAN-Controller seit Start, je Überlauf mindestens ein Rahmen |
| tx_ok, tx_err | 2 x u32 | selbst gesendete Rahmen und Fehlschläge seit Start |

Gründe: 0 Start, 1 Befehl, 2 Zeit abgelaufen, 3 Verbindung weg, 4 kein Lebenszeichen, 5 Bus-Off, 6 CAN-Fehler.

### 0x04 RESULT, Antwort auf Befehle

| Feld | Typ |
| --- | --- |
| seq | u16, Folgenummer des Befehls |
| type | u8, Typ des Befehls |
| code | u8 |

Codes: 0 OK, 1 gesperrt, 2 ID nicht erlaubt, 3 Obergrenze erreicht, 4 ungültig, 5 Bus stumm, 6 Liste leer, 7 erst sperren, 8 keine Sitzung, 9 CAN-Fehler, 10 falsche Version, 11 früherer Rahmen seit über 100 ms nicht auf dem Bus.

Ein angenommenes HELLO beantwortet INFO statt RESULT. KEEPALIVE bekommt nur dann ein RESULT, wenn es keine Sitzung gibt.

Bei SEND heißt OK: vom Controller angenommen. Ob der Rahmen auf dem Bus war, zeigt erst das Echo in FRAMES.

## Portal zu Gerät

| Typ | Name | Inhalt |
| --- | --- | --- |
| 0x81 | HELLO | leer. Beginnt eine Sitzung, setzt die Sitzungszähler zurück und sperrt |
| 0x82 | KEEPALIVE | leer. Alle 500 ms |
| 0x83 | ALLOW | je Eintrag u32 id (Bit 31: 29-Bit-ID) und u16 Rahmen je Sekunde. Ersetzt die ganze Liste, leer erlaubt |
| 0x84 | ARM | u16 Sekunden, u8 Flags (Bit 0: auch bei stummem Bus) |
| 0x85 | LOCK | leer |
| 0x86 | SEND | u8 info wie bei FRAMES, u32 id, Daten |

## Sitzung

Es gibt höchstens eine Sitzung. Meldet sich ein zweites Portal über die andere Strecke, bekommt es `NO_SESSION`, bis die erste endet. Eine Sitzung endet, wenn die BLE-Verbindung abbricht oder 2 s lang keine Nachricht kommt. Dabei sperrt das Gerät und leert die Liste erlaubter IDs.

## Verluste

| Stelle | Erkennung |
| --- | --- |
| Empfangspuffer im CAN-Controller läuft über | `overruns` |
| Warteschlange in der Firmware voll, weil die Strecke zu langsam ist | `dropped` |
| Nachricht auf der Strecke verloren | `sent_before` und `sent` gegen die Zahl der angekommenen Rahmen |

Nicht gezählt wird, was beim Wechsel zwischen Mithören und Schreiben vorbeikommt: Der Controller ist dabei einige Millisekunden vom Bus getrennt.

Das Portal zeigt alle drei getrennt an und schreibt sie zu jedem Mitschnitt.
