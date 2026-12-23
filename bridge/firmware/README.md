# Firmware der CAN-Brücke

Läuft auf dem DA14695 USB Development Kit (`da14695_dk_usb`) mit einem MCP2518FD Click in Steckplatz 2 (mikroBUS 2). Unabhängig von der Firmware im Hauptordner. Basis ist Zephyr v4.5.0.

Aufbau und erster Test: [erster-aufbau.md](../../Docs/Markdown/erster-aufbau.md). Vorher nichts an ein Fahrzeug anschließen.

## Einrichten

Etwa 2,1 GB Plattenplatz. Der Arbeitsordner liegt außerhalb dieses Repos.

```sh
mkdir zephyr-ws && cd zephyr-ws
python3 -m venv .venv && . .venv/bin/activate
pip install west ninja 'cmake>=3.28'
git clone --depth 1 -b v4.5.0 https://github.com/zephyrproject-rtos/zephyr
west init -l zephyr
west config manifest.project-filter -- '-.*,+hal_renesas,+cmsis_6,+mbedtls,+tf-psa-crypto,+tf-psa-crypto-drivers'
west config update.narrow true
west update -o=--depth=1
pip install -r zephyr/scripts/requirements-base.txt
west blobs fetch hal_renesas
```

Dazu das [Zephyr SDK 1.0.1](https://github.com/zephyrproject-rtos/sdk-ng/releases/tag/v1.0.1): das Archiv `minimal` auspacken und die Toolchain `arm-zephyr-eabi` in dessen Ordner `gnu/`. Den Pfad in `ZEPHYR_SDK_INSTALL_DIR` angeben.

`west blobs fetch` lädt drei Binärdateien. Gelinkt wird nur `libcmac.a`, das Programm für den Bluetooth-Teil des Chips (Apache-2.0). `libdave2d.a` und `libentropy.a` (Renesas Open License, nur für Renesas-Chips) verlangt Zephyr beim Konfigurieren, obwohl sie hier nicht benutzt werden. Keine der Dateien gehört in dieses Repo.

## Bauen

```sh
export ZEPHYR_BASE=$PWD/zephyr
west build -b da14695_dk_usb -d build/bridge PFAD/ZUM/REPO/bridge/firmware
```

Andere Bitrate: `-- -DCONFIG_CAN_DEFAULT_BITRATE=250000` anhängen. Vorgabe sind 500 kBit/s.

## Simulator

Dieselbe Firmware als Linux-Programm mit erfundenem Busverkehr. Sie meldet sich als Simulation, das Portal zeigt das an.

```sh
west build -b native_sim/native/64 -d build/sim PFAD/ZUM/REPO/bridge/firmware
build/sim/zephyr/zephyr.exe
```

Das Programm nennt nach dem Start den Pfad der Schnittstelle (`uart_1 connected to pseudotty: /dev/pts/N`). `-load=N` erzeugt N zusätzliche Rahmen je Sekunde, `-silent` einen stummen Bus.

## Tests

```sh
for t in core level_irq bridge; do
  west build -b native_sim/native/64 -d build/$t PFAD/ZUM/REPO/bridge/firmware/tests/$t &&
  build/$t/zephyr/zephyr.exe
done
```

| Test | prüft |
| --- | --- |
| `core` | Protokoll gegen die gemeinsamen Beispiele, Regeln der Schreibsperre |
| `level_irq` | Pegel-Interrupt aus Flanken, siehe unten |
| `bridge` | Der Controller verlässt den Schreibmodus wirklich: bei Ablauf, blockierter Strecke, fehlendem Lebenszeichen, Abbruch, Bus-Off und Fehlern beim Umschalten |

Der vierte Test, `tests/click`, läuft nur auf dem Board (`-b da14695_dk_usb`). Er prüft SPI, Interrupt und CAN-Controller im internen Loopback, ohne Bus, siehe [erster-aufbau.md](../../Docs/Markdown/erster-aufbau.md).

Die Tests im Simulator ersetzen keinen Versuch am Gerät. Am Board geprüft sind SPI, interner Loopback, USB, Listen-Only und die Sperre, alles ohne Bus. Nicht belegt sind Empfang und Senden an einem echten Bus, BLE mit Kopplung und der Watchdog.

## Warum `gpio_level_irq.c`

Der CAN-Treiber von Zephyr verlangt einen Pegel-Interrupt, der GPIO-Treiber des DA1469x bietet nur Flanken und lehnt ab. Ohne den Vorsatz baut die Firmware, der CAN-Controller startet aber nicht. Siehe https://github.com/zephyrproject-rtos/zephyr/issues/117799.
