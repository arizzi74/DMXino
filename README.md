# DMXino

DMXino is a one-universe Wi-Fi DMX512 controller for a RobotDyn-compatible UNO WiFi R3. The ESP8266 handles pairing, encrypted lighting commands and DMX output. The ATmega328P displays the status it receives over the onboard UART.

## Wiring guide

Select a diagram to open its full-size view.

[![System architecture showing the ESP8266 driving DMX and the ATmega328P controlling the OLED](Hardware/previews/01-system-architecture.png)](Hardware/01-system-architecture.png)

### Board headers

Use the 12-pin **ESP header** for ESP8266 GPIO2 and GPIO4. Use the Arduino power header for MAX485 power and the ATmega digital header for the OLED. Match the labels on your board revision before wiring.

[![UNO WiFi R3 header locator showing ESP GPIO2 and GPIO4, Arduino 5V and GND, and ATmega D8 through D11](Hardware/previews/02-board-header-locator.png)](Hardware/02-board-header-locator.png)

### ESP8266 to MAX485

| Wire colour | Board pin | MAX485 pin |
|---|---|---|
| GREEN | ESP GPIO2, UART1 TX | DI |
| ORANGE | ESP GPIO4 | DE |
| VIOLET | Arduino 5V | VCC |
| WHITE | Arduino GND | GND |

Tie `/RE` to VCC, leave `RO` open, and connect a 10 kΩ resistor from DE to GND. Use a 5 V MAX485 module whose DI and DE inputs accept 3.3 V signals without 5 V pull-ups. GPIO2 must stay HIGH during ESP8266 boot.

[![MAX485 schematic showing the four harness wires, the receiver-disable jumper and the DE pull-down](Hardware/previews/03-esp8266-rs485-wiring.png)](Hardware/03-esp8266-rs485-wiring.png)

### DMX output and termination

| MAX485 | Female three-pin XLR |
|---|---|
| A | Pin 3, Data+ |
| B | Pin 2, Data− |
| GND | Pin 1, signal common |

On the prototype fixture, the male connector marked **OUT** is the DMX input. Place a 120 Ω terminator across pins 2 and 3 at the end of the chain.

[![MAX485-to-XLR wiring and 120-ohm termination at the last fixture](Hardware/previews/04-dmx-xlr-and-termination.png)](Hardware/04-dmx-xlr-and-termination.png)

### ATmega328P to OLED

| ATmega pin | OLED pin |
|---|---|
| D11 | GND |
| D10 | VCC |
| D9 | SCL |
| D8 | SDA |

The SSD1306 display uses software I²C at address `0x3C`. This GPIO-powered wiring is for the prototype's 5 V-compatible module with current draw under 20 mA, including startup. Check the power and logic requirements of any replacement module.

[![OLED schematic showing D11 to GND, D10 to VCC, D9 to SCL and D8 to SDA](Hardware/previews/05-oled-wiring.png)](Hardware/05-oled-wiring.png)

### DIP routing

Disconnect power before switching modes. Keep the DMX cable unplugged during initial programming.

| Mode | Switches ON | All others |
|---|---|---|
| Normal operation | 1, 2 | OFF |
| ATmega upload and bench test | 3, 4 | OFF |
| ESP8266 upload | 5, 6, 7 | OFF |
| ESP8266 monitor | 5, 6 | OFF |

Reset the ESP8266 after selecting bootloader mode.

[![DIP switch positions for normal operation, ATmega and ESP8266 uploads, and ESP8266 monitoring](Hardware/previews/06-dip-switch-modes.png)](Hardware/06-dip-switch-modes.png)

See the [full hardware guide](Hardware/HARDWARE.md) for pinout references and electrical details.

## Firmware and builds

| Project | FQBN | Dependency |
|---|---|---|
| `dmx-display-atmega328p` | `arduino:avr:uno` | Arduino AVR Boards 1.8.8, U8g2 2.36.19 |
| `dmx-controller-esp8266` | `esp8266:esp8266:generic` | ESP8266 Arduino core 3.1.2 |

Run the build commands from the repository root with Arduino CLI 1.6.0. The ATmega uses a 16 MHz clock, a 57600-baud STK500 upload and an application UART at 115200 baud, 8N1. The ESP8266EX has a 26 MHz crystal and 4 MB SPI flash. The network firmware uses the Generic ESP8266 target, 80 MHz CPU clock, DOUT flash mode, the 4 MB layout with a 1 MB LittleFS partition, and a manual bootloader upload at 115200 baud. The EEPROM configuration sector is at the same address in both 4 MB layouts.

```sh
arduino-cli compile --clean --fqbn arduino:avr:uno \
  --build-property build.extra_flags=-DSERIAL_RX_BUFFER_SIZE=256 \
  dmx-display-atmega328p

arduino-cli compile \
  --fqbn esp8266:esp8266:generic:xtal=80,baud=115200,eesz=4M1M,FlashMode=dout,ResetMethod=ck,dbg=Disabled \
  --build-property "compiler.cpp.extra_flags=-DDMX_ENABLE_OUTPUT -DDMX_ENABLE_NETWORK_API" \
  dmx-controller-esp8266
```

The ATmega build uses a 256-byte UART receive buffer and services UART input between OLED rows. Build with `--clean` so the AVR core and sketch use the same buffer size. Add `--build-property compiler.cpp.extra_flags=-DDMX_DISPLAY_DIAGNOSTICS` to report the OLED address and link transitions during the isolated USB test. The normal ATmega build sends only `ACK|V=1` after accepting a complete status message.

For a controlled interruption test in normal DIP mode, the ESP8266 build option `-DDMX_UART_TIMEOUT_TEST` pauses status messages for 12 seconds each 30-second cycle while leaving Wi-Fi running. The OLED should show `ESP OFFLINE` five seconds into the pause and return to the live screen after transmission resumes.

Add `--build-property compiler.cpp.extra_flags=-DDMX_USB_PROVISIONING` for direct USB provisioning while UART0 is routed to USB. The build accepts one newline-terminated `WIFI|<hex SSID>|<hex station PSK>|<hex setup PSK>` frame and saves the settings to flash. Hex is an encoding for the wired input. Wait for the UART status stream, then send the frame in 12-byte chunks spaced 4 ms apart. Use a private USB session with logging disabled and keep credentials out of shell history. The setup AP uses WPA2. With no stored setup password it uses a fresh random password internally. The firmware publishes its status on UART0.

Add `--build-property compiler.cpp.extra_flags=-DDMX_ENABLE_OUTPUT` for the DMX test after the transceiver checks. GPIO4 stays low until UART1 is initialized. The output driver uses hardware timer 1 to schedule BREAK, mark after break, and FIFO refills on UART1. Start code and all 512 channels initialize to zero. A bench waveform capture is required to validate timing.

For the isolated fixture test, compile with `-DDMX_ENABLE_OUTPUT -DDMX_USB_SLOT_TEST` in `compiler.cpp.extra_flags`. The newline-terminated USB command `DMX|CHECK` reports the transmitter's completed-frame count and the measured GPIO4 logic level. This checks the running firmware and local enable pin. A waveform capture or fixture test is needed for the RS-485 output. After confirming the fixture address and channel map, `SLOT|<channel>|<level>` tests one slot and `PAIR|<channel>|<level>|<channel>|<level>` tests two together. Both commands return the test slots to zero after one second. Slot testing is a bench-only build option.

The preferred LXESP8266DMX driver was inspected at commit `760972edc8e9239692a7a47f3db275ac64f7d5b8`. It installs its own shared UART interrupt handler, while the ESP8266 Arduino core uses that interrupt for UART0 reception. The timer-driven driver leaves the core handler in place. [LXESP8266DMX driver](https://github.com/claudeheintz/LXESP8266DMX/blob/760972edc8e9239692a7a47f3db275ac64f7d5b8/src/LXESP8266UARTDMX.cpp), [ESP8266 core UART driver](https://github.com/esp8266/Arduino/blob/3.1.2/cores/esp8266/uart.cpp)

## UART protocol

Both application UARTs run at 115200 baud, 8N1. The ESP8266 sends version 1 status once per second and when a field changes. Fields are bounded and pairing codes retain leading zeros. The ATmega clears the displayed pairing code after five seconds without a valid status. The example below uses a test code.

```text
STATUS|V=1|MODE=STA|IP=192.168.1.42|CODE=048392|WIFI=1|DMX=1|CLIENTS=0
ACK|V=1
```

## Wi-Fi setup and control protocol

In setup mode, join the WPA2 network `DMX-SETUP` using the eight-digit Wi-Fi key on the OLED. Open `http://192.168.4.1/` and enter the station network name (SSID) and password. The controller saves those settings to EEPROM. The setup AP stays available when the join fails and closes once the controller gets a station IP. A station outage returns to setup after 15 seconds. In fallback, the radio serves the setup AP until you submit the form or reboot. The setup form travels over the WPA2 setup link.

On boards that wire `ESP REBOOT` to ESP8266 GPIO13, hold the button for five seconds while the controller is running to forget the saved network name and password and enter setup mode. The setup key and stored per-network pairing codes are kept. The controller changes Wi-Fi mode without rebooting and retains the current DMX levels. A new hold requires a release first. [RobotDyn schematic](https://myosuploads3.banggood.com/products/20181118/20181118210405Schematic.pdf)

The [IP control protocol specification](PROTOCOL.md) covers HTTP transport, pairing, encrypted packets and DMX commands.
