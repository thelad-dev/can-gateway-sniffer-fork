DISCLAIMER

THE MATERIAL AND INFORMATION SHARED IN THIS REPOSITORY IS FOR GENERAL INFORMATION AND EDUCATION PURPOSES ONLY. YOU SHOULD NOT RELY UPON THE MATERIAL OR INFORMATION ON THIS REPOSITORY AS A BASIS FOR MAKING ANY MODIFICATIONS, ADJUSTMENTS TO YOUR VEHICLE OR ALTER ANY OF ITS FUNCTIONALITY. WHILE THE INTENTION IS TO KEEP TE INFORMATION UP TO DATE AND CORRECT, IT IS PROVIDED "AS IS" WITHOUT WARRANTY OF ANY KIND EXPRESS OR IMPLIED ABOUT THE COMPLETENESS, ACCURACY, RELIABILITY, SUITABILITY WITH RESPECT TO THE INFORMATION, SOURCE CODE OR REFERENCES PROVIDED IN THIS REPOSITORY. ANY RELIANCE YOU PLACE ON SUCH MATERIAL IS THEREFORE STRICTLY AT YOUR OWN RISK. THE REPO MAINTAINER WILL NOT BE LIABLE FOR ANY FALSE, INACCURTE, INAPPROPIATE OR INCOMPLETE INFROMATION AND MATERIAL PRESENTED IN THIS REPOSITORY, OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF INCOME OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING IN CONNECTION WITH THE USE OR PERFORMACE OF THIS MATERIAL.

---



**CAN Gateway Sniffer**

A common issue of most vehicle "CAN hacking" solutions is that they rely on the diagnostic OBD port interface to retrieve information through the standard OBD-II PIDs or through the more advanced UDS protocol. In practice, only a very small fraction of the vehicle signals is exposed through the OBD-II PIDs, and although UDS is quite powerful, its full potential is only unlocked by the actual vehicle manufacturers.

The CAN Gateway Sniffer is able to monitor any signal from the internal CAN buses (a modern vehicle has typically more than 5), giving the user the possibility to reverse engineer its functionality (eg what signal corresponds to the wheel button press) and then perform some action by triggering a new CAN message (eg control start stop function, select driving mode). It is also possible to create CAN messages that update any of the virtual cockpit text fields. In this way, applications can be created that do not rely on a external LCD.

The device is capable of sniffing any CAN message of the internal bus (eg extended, convenience, drivetrain, diagnostic, infotainment)  which are connected to the CAN gateway device (typically named as J533). It can also react on them and trigger new CAN messages to alter any of the vehicle functionality. It is applicable to most recent VW/Audi/Skoda/Seat models.

The vehicle that was used to develop and test this application is an Audi Q3 F3 (2019). All CAN IDs and payloads in the code belong to that vehicle, other models are likely to differ.

**By default the firmware only listens.** Both controllers run in listen-only mode and nothing is transmitted, see [Transmitting](#transmitting). The functions below need a build with transmission enabled:

1) The press of the steering wheel "asterisk" button, enables/disables the vehicle "Start/Stop" functionality
2) Up/down on the "mirror adjustment select" knob selects the "Dynamic"/"Efficiency" drive select mode
3) The "mirror adjustment select" knob is meant to enable the car alarm "valet" mode. This does not work at the moment: the ignition check it depends on is disabled in the code
4) Control and status messages of the application are printed on the UART only
5) Standard OBD-II PID are used at the diagnostic bus (eg coolant temperature, fuel level) and the returned values are displayed at the virtual cockpit. Since there is no dedicated OBD-II PID for the oil temperature, the corresponding measurement is taken by sniffing the proper PID in the convenience CAN bus.

| Start-Stop control using steering wheel button | Drive Select control using steering wheel button |
| :--------------------------------------------: | :----------------------------------------------: |
|         ![](docs/images/start_stop.GIF)         |         ![](docs/images/drive_select.GIF)         |

![OBD PID display in virtual cockpit](docs/images/obd_pids_vc.jpg)


---



**HW Setup**

The target is to accomplish this with as few off-the-self components as possible, use the least invasive method to tap on the vehicle wiring and use a reliable low-power embedded MCU to sniff and send messages to the CAN buses. This is accomplished with only 3 components and no custom PCBs. The CAN boards need a small modification first, see the warning below.

1. The adapter used to tap on any of the CAN bus is the one provided from Kufatec. It is a simple male-female extension cord that connects on the CAN gateway and exposes 6 twisted wire pairs, one for each CAN bus that gets into the gateway (extended, convenience, drivetrain, diagnostic, infotainment).

https://www.kufatec.com/en/accessories-spare-parts/cables/can-bus-gateway-adapter-plug-play-44479

![](docs/images/can-bus-gateway-adapter-plug-und-play.jpeg)

2. The chosen MCU is the DA1469x from Renesas (former Dialog Semi) and especially the DA1469x USB DK. It contains an ARM-M33 running up to 96MHz, 512KB RAM, 2MB Flash as well as a BLE 5.2 compliant radio. It has a very small form factor that can easily fit next to the CAN Gateway, it is very low power, it can be powered by the vehicle USB port and has two Microbus slots which can fit two MCP2518FD to control up to two internal CAN bus at the same time.

https://gr.mouser.com/ProductDetail/Dialog-Semiconductor/DA14695-00HQDEVKT-U?qs=sGAEpiMZZMuqBwn8WqcFUj2aNd7i9W7uLeT7ecJEyQiKZqyOLvNA6Q%3D%3D

![](docs/images/DA14695-00HQDEVKT-U_SPL.jpeg)

3. The MCP2518FD is a complete CAN solution, which can be used as a control node in a CAN network. It connects directly to the vehicle CAN bus wires and exposes a mikrobus interface to the MCU (I2C interface, interrupt lines, etc). It practically provides a reliable high-speed CAN interface to the MCU, providing multiple operating modes (CAN 2.0, CAN FD, Listen Only mode, Sleep and Low Power mode…), CAN bit stream processing (decoding and encoding of the CAN messages, error handling…), TX prioritizing, RX filtering, FIFO buffer, interrupt engine, and more.

https://www.mikroe.com/mcp2518fd-click

![](docs/images/mcp2518fd-click-inside-image-a.jpeg)

**Check both CAN boards before connecting them to a vehicle:**

- **Bus termination:** according to the [schematic](docs/datasheets/mcp2518fd-2-click-schematic-v100.pdf) the board has a fixed 120 Ohm termination (R1 and R2, 60.4 Ohm each) between CANH and CANL, without a jumper. A vehicle bus is already terminated, an additional termination disturbs it even in listen-only mode. Remove or disconnect R1/R2 and measure between CANH and CANL on the unpowered board: 120 Ohm must no longer be there.
- **Clock jumper:** the "20/40 MHZ" jumper must be set to 40 MHz. The firmware computes the bit rate (500 kBit/s) for 40 MHz, with the other setting the bit rate is wrong.

---



**SW Setup**

Install the dependencies (Debian/Ubuntu)

`apt-get install git gcc-arm-none-eabi libnewlib-arm-none-eabi cmake make python3 python3-pip`

`pip3 install ezFlashCLI` (only needed for flashing)

Get the DA1469x SDK 10.0.10.118 from Renesas (formerly Dialog Semiconductor). The download may need an account, and Renesas may only offer newer versions, which have not been tried with this project.

https://www.renesas.com/en/products/da14699

Unpack it into the root of this repository, so that `SDK_10.0.10.118/sdk/` exists.

To configure the project (CMake with Unix Makefiles)

> ./Config.sh

To build the project, the result is `build/arm-release/q3obdutility.bin`

> ./Build.sh

To flash the binary in the USB DK

> ./Flash.sh

In case the image flashing fails, an "ezFlashCLI erase_flash" command should be issued first.

### Transmitting

`CAN_TX_ENABLED` in `application/can_bus_api.h` decides at build time whether the device takes part in the bus:

- `0` (default): both controllers run in listen-only mode, they neither acknowledge frames nor send error frames. No frame is loaded into a transmit FIFO and the periodic OBD requests are not started. Messages such as "Button pressed!" on the UART only show what would have been sent.
- `1`: the device acknowledges frames, polls OBD PIDs every 10 seconds from boot on, writes the vehicle values into the virtual cockpit and sends button frames.

There is no way to change this at runtime. Set the value, rebuild and flash again.

If a controller does not reach the selected mode, it is taken off the bus and "CAN0 mode change failed" or "CAN1 mode change failed" is printed on the UART.

### Host test

> ./tests/run.sh

This needs only gcc, no SDK and no hardware. It runs the application and the CAN driver against two simulated controllers and replays the frames from `docs/convenience_canbus_pid_list.txt`. The default build must not put a single frame into a transmit FIFO, the build with `CAN_TX_ENABLED=1` must send exactly the expected ones. It does not replace a test on the target or in a vehicle.


---



**CAN bridge with web portal**

`bridge/` contains a second, independent firmware for the same hardware and a web portal for a notebook with Windows 10 or Linux. The board forwards the bus over USB or BLE, the portal shows the frames per CAN ID, decodes them with a DBC file, records them and can write frames. Nothing in it is specific to a vehicle and it does not use the SDK or the firmware described above.

It always starts in listen-only mode. Writing has to be enabled in the portal for a limited time, only for the CAN IDs on a list, which is empty at first. The firmware enforces this and goes back to listen-only when the time is up, the connection breaks or the device restarts.

On the hardware I have tested SPI, internal loopback, USB, listen-only mode and the write lock, without a bus connected. A real bus and BLE pairing are still untested. The documentation is in German:

- [First setup on the bench](Docs/Markdown/erster-aufbau.md), start here
- [Firmware](bridge/firmware/README.md) and [portal](bridge/portal/README.md)
- [BLE or USB, link budget](Docs/Markdown/funkstrecke.md), [protocol](Docs/Markdown/protokoll.md), [plan](Docs/Markdown/plan-can-ble-portal.md)



---



**PID value decoding**

A list of the available internal pids that are used by the application can be found in the docs folder.

For example the PID 0x5BF corresponds to the button events comming from the sterring wheel,
while the PID 0x17333310 controls the text information fields that are displayed to the virtual cockpit.

The functionality that corresponds to each PID was found through reverse engineering, by capturing all
the PID activity in each canbus and then analysing the candump by using SavvyCAN

https://www.savvycan.com
