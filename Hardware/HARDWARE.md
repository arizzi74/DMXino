# DMXino hardware and wiring

**Revision 1.3 · Tested prototype**

The ESP8266 controls one DMX512 universe over Wi-Fi. The ATmega328P drives the OLED and receives status over the onboard UART bridge. This guide documents the tested low-voltage prototype. The exact UNO WiFi R3 board revision is unconfirmed.

## Contents

- [1. Hardware and architecture](#1-hardware-and-architecture)
- [2. Board headers](#2-board-headers)
- [3. ESP8266 to RS-485](#3-esp8266-to-rs-485)
- [4. RS-485 to DMX XLR](#4-rs-485-to-dmx-xlr)
- [5. OLED display](#5-oled-display)
- [6. Internal UART and DIP switches](#6-internal-uart-and-dip-switches)
- [7. Firmware configuration](#7-firmware-configuration)
- [8. Bring-up and validation](#8-bring-up-and-validation)
- [9. References](#9-references)

## 1. Hardware and architecture

![The ESP8266 drives the MAX485 and exchanges status with the ATmega328P, which drives the OLED on D8 through D11](01-system-architecture.png)

| Part | Tested prototype |
| --- | --- |
| Dual-MCU board | RobotDyn-compatible UNO WiFi R3 with micro-USB, an eight-position DIP switch and a 12-pin ESP header |
| Main controller | ESP8266EX with 3.3 V GPIO, a 26 MHz crystal and 4 MB SPI flash. Firmware runs at 80 MHz. |
| Display controller | ATmega328P at 16 MHz, 5 V logic, 32 KB flash and 2 KB SRAM |
| USB interface | CH340-family USB-to-serial bridge |
| RS-485 module | 5 V MAX485 breakout. DI and DE accepted 3.3 V drive on the tested module. |
| OLED | Four-pin 128 × 64 I²C module, working SSD1306 driver at address `0x3C` |
| DMX output | Female three-pin XLR. Use a 120 Ω terminator at the end of the chain. |
| Test fixture | LED PAR of unconfirmed model. Start address `d017`, with verified master and RGB slots. |

The ESP8266 handles setup, pairing, the encrypted control API and continuous DMX transmission. The ATmega handles only status display. In normal mode, DIP switches 1 and 2 connect their UARTs through the board's level-adapted serial bridge. The design keeps the DMX transmitter independent of display updates.

## 2. Board headers

![Component-side board locator highlighting ESP GPIO2 and GPIO4, Arduino 5V and GND, and ATmega D8 through D11](02-board-header-locator.png)

The locator follows the RobotDyn reference layout with the **micro-USB connector at the bottom**. The ESP header is near the 16 MHz crystal. Match the labels on your revision before connecting power or signals. [RobotDyn reference pinout][board-pinout]

```text
          ESP header, component side
          ┌───────────────────────────────┐
Top       │ GND    GPIO0   RXD    TOUT    │
Middle    │ TXD    GPIO12  GPIO16 3.3V    │
Bottom    │ GPIO4  GPIO2   CH_PD  RESET   │
          └───────────────────────────────┘
               16 MHz crystal below
               USB connector at bottom
```

- **ESP GPIO2 and GPIO4** are on the ESP header. The Arduino pins marked D2 and D4 belong to the ATmega.
- **5V and GND** for the MAX485 are on the Arduino power header. The nearby `VIN` and ESP `3.3V` pins serve other purposes.
- **D8 through D11** are on the Arduino digital header and connect to the OLED.

## 3. ESP8266 to RS-485

![The four harness wires and the local MAX485 connections for receiver disable and driver enable](03-esp8266-rs485-wiring.png)

| Wire colour | Board pin | MAX485 pin | Function |
| --- | --- | --- | --- |
| **GREEN** | ESP GPIO2 | DI | UART1 TX, DMX data |
| **ORANGE** | ESP GPIO4 | DE | Driver enable, active HIGH |
| **VIOLET** | Arduino 5V | VCC | Transceiver supply |
| **WHITE** | Arduino GND | GND | Common signal reference |

The module uses a logic header marked `DI DE RE RO` and a power/bus header marked `VCC B A GND`. Follow the printed pin names and verify the A/B screw terminal markings or continuity.

| Local connection | Function |
| --- | --- |
| `/RE` to MAX485 VCC | Holds the active-low receiver enable HIGH |
| 10 kΩ from DE to GND | Holds the driver disabled during reset and startup |
| `RO` left open | This circuit sends DMX only |

The MAX485 datasheet specifies a 4.75–5.25 V supply and a 2.0 V minimum logic HIGH for its driver/control inputs. The tested breakout was checked for 3.3 V input compatibility and the absence of 5 V pull-ups on DI and DE. Verify both on replacement modules. GPIO2 is an ESP boot strap and must remain HIGH at reset. Keep ESP8266 GPIOs within their 3.3 V logic limits. [MAX485 datasheet][max485] · [ESP8266 boot modes][espboot]

## 4. RS-485 to DMX XLR

![RS-485 A to XLR pin 3, B to pin 2, GND to pin 1, and a 120-ohm terminator at the last fixture](04-dmx-xlr-and-termination.png)

| MAX485 signal | Female XLR contact | DMX function |
| --- | ---: | --- |
| A | 3 | Data+ |
| B | 2 | Data− |
| GND | 1 | Signal common |

Use the contact numbers moulded into the connector. The mating-face and solder-side views are mirrored. A and B use the twisted pair in the DMX cable. The XLR carries only the data pair and signal common. The four harness colours above apply to the board-to-MAX485 side.

The tested fixture's printed labels are reversed. Its **male connector marked OUT is the input**, and its female connector marked IN is the thru output. Connect each fixture's thru to the next fixture's input. Place the **120 Ω terminator between pins 2 and 3** at the last fixture. This prototype uses a three-pin output for fixture compatibility. The five-pin DMX512-A connector uses the same primary signal assignments on pins 1–3. [DMX cabling and termination][etc]

This prototype uses a non-isolated breakout with a shared signal ground. Stage installations call for suitable isolation and protection. [DMX cabling and termination][etc]

## 5. OLED display

![Prototype OLED connection from ATmega D11, D10, D9 and D8 to GND, VCC, SCL and SDA](05-oled-wiring.png)

Viewed from the **front** with the connector at the top, this module's header reads `GND | VCC | SCL | SDA`, left to right.

| OLED pin | ATmega header | Function |
| --- | --- | --- |
| GND | D11 | Output held LOW as the module's return |
| VCC | D10 | Output held HIGH to power the module |
| SCL | D9 | Software I²C clock |
| SDA | D8 | Software I²C data |

The builder confirmed 5 V power and I²C compatibility and a current draw under 20 mA, including startup, for this specific OLED. For a different module, check its ratings and use a compatible dedicated supply and ground where required. This particular GPIO-powered wiring is tied to the tested module and sketch.

The firmware checks addresses 0x3C and 0x3D on the software I²C bus, then runs the SSD1306 at 100 kHz. The tested seven-bit address was `0x3C`. U8x8 uses an eight-bit address when explicitly setting it, so `0x3C` becomes `0x3C << 1`. [U8g2 and U8x8][u8g2]

```cpp
#include <U8x8lib.h>
U8X8_SSD1306_128X64_NONAME_SW_I2C oled(9, 8, U8X8_PIN_NONE);
```

The display shows setup mode and its Wi-Fi key, the station IP and pairing code, or remote status. A five-second interruption in the UART status stream clears stale pairing information and shows `ESP OFFLINE`.

## 6. Internal UART and DIP switches

![DIP positions for normal operation, ATmega upload, ESP8266 upload and ESP8266 monitoring](06-dip-switch-modes.png)

| Mode | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| **Normal operation** | ON | ON | OFF | OFF | OFF | OFF | OFF | OFF |
| Upload ATmega328P | OFF | OFF | ON | ON | OFF | OFF | OFF | OFF |
| Upload ESP8266 | OFF | OFF | OFF | OFF | ON | ON | ON | OFF |
| Monitor ESP8266 | OFF | OFF | OFF | OFF | ON | ON | OFF | OFF |
| Serial bridges disconnected | OFF | OFF | OFF | OFF | OFF | OFF | OFF | OFF |

Switches 1 and 2 connect the two hardware UARTs at 115200 baud, 8N1. The ESP8266's UART1 is dedicated to DMX. Switch 7 pulls ESP GPIO0 LOW for bootloader entry. Switch 8 is reserved on the reference board. [RobotDyn board reference][board] · [ESP8266 boot modes][espboot]

Disconnect power and the DMX cable before changing modes for programming. Follow the switch block's physical `ON` marking and return to switches 1 and 2 ON for normal operation.

In normal operation, hold **ESP REBOOT** for five seconds to clear the station credentials and enter setup mode. The tested button pulls ESP GPIO13 LOW. The OLED then shows `DMX-SETUP` and `192.168.4.1`. [RobotDyn schematic][board-schematic]

## 7. Firmware configuration

| Resource | Allocation |
| --- | --- |
| ESP8266 UART0, GPIO1 TX / GPIO3 RX | ATmega status link via the onboard bridge at 115200 baud, 8N1 |
| ESP8266 UART1, GPIO2 TX | DMX data at 250000 baud, 8N2 |
| ESP8266 GPIO4 | MAX485 DE, active HIGH |
| ESP8266 GPIO13 | Active-low Wi-Fi reset button |
| ATmega USART0, D0 RX / D1 TX | ESP8266 status link |
| ATmega D8 / D9 | OLED software I²C SDA / SCL |
| ATmega D10 / D11 | Tested OLED supply / return |

The ESP8266 firmware uses hardware timer 1 with UART1, initializes start code and all 512 slots to zero and enables DE after initialization. The Arduino CLI build targets `esp8266:esp8266:generic` with 4 MB flash and a 1 MB LittleFS partition. The ATmega build targets `arduino:avr:uno`. See the [project README](../README.md#firmware-and-builds) for build flags and upload notes, and the [IP control protocol](../PROTOCOL.md) for the encrypted HTTP API.

## 8. Bring-up and validation

1. Check the module ratings and board labels, then wire the RS-485 and OLED connections above.
2. Compile and upload both sketches with the DMX cable disconnected. Verify the OLED boots and shows setup status in normal DIP mode.
3. Attach a single terminated fixture at a known start address and test its verified slots. Start with all slots at zero.
4. Check the setup form, encrypted pairing and DMX readback. Confirm a five-second button hold returns the controller to setup.

The tested LED PAR used start address `d017`. Its first four slots were verified by one-colour tests and Wi-Fi fades.

| DMX slot | Function |
| ---: | --- |
| 17 | Master intensity |
| 18 | Red |
| 19 | Green |
| 20 | Blue |

The bench tests verified Wi-Fi control, physical RGB output, zero-level blackout, OLED status and the Wi-Fi reset across a power cycle. Instrumented waveform timing at the XLR remains a separate test. See the [bench results](BENCH_RESULTS.md).

## 9. References

- [RobotDyn UNO WiFi R3 product and DIP switch reference][board]
- [RobotDyn reference pinout][board-pinout] and [schematic][board-schematic]
- [Analog Devices MAX485 family datasheet][max485]
- [Espressif ESP8266 boot-mode selection][espboot]
- [Arduino UNO R3 hardware reference][uno]
- [U8g2 and U8x8 documentation][u8g2]
- [ETC DMX512 cabling and termination guidance][etc]

[board]: https://robotdyn.com/uno-wifi-r3-atmega328p-esp8266-32mb-flash-usb-ttl-ch340g-micro-usb
[board-pinout]: https://skule.sormo.no/index.php/component/eshop/download-pdf?product_id=310
[board-schematic]: https://myosuploads3.banggood.com/products/20181118/20181118210405Schematic.pdf
[max485]: https://www.analog.com/media/en/technical-documentation/data-sheets/MAX1487-MAX491.pdf
[espboot]: https://docs.espressif.com/projects/esptool/en/latest/esp8266/advanced-topics/boot-mode-selection.html
[uno]: https://docs.arduino.cc/hardware/uno-rev3/
[u8g2]: https://github.com/olikraus/u8g2
[etc]: https://support.etcconnect.com/ETC/Getting_Started_with_ETC_and_FAQ/DMX512-Info
