# DMXino

DMXino is a one-universe Wi-Fi DMX512 controller for a RobotDyn-compatible UNO WiFi R3. The ESP8266 handles pairing, encrypted lighting commands and DMX output. The ATmega328P displays the status it receives over the onboard UART.

## Hardware

See the [hardware guide and wiring diagrams](Hardware/HARDWARE.md) for the tested pinout, XLR termination and DIP modes.

The development board is an Arduino UNO WiFi R3, RobotDyn-compatible. The board revision and the RS-485 chip marking still need physical confirmation.

| Connection | Board pin | Peripheral pin | Wire colour |
|---|---|---|---|
| DMX data | ESP GPIO2, UART1 TX | RS-485 DI | GREEN |
| Driver enable | ESP GPIO4 | RS-485 DE | ORANGE |
| Transceiver supply | Arduino 5V | RS-485 VCC | VIOLET |
| Common ground | Arduino GND | RS-485 GND | WHITE |
| OLED ground | ATmega D11 | OLED GND | |
| OLED supply | ATmega D10 | OLED VCC | |
| Software I²C clock | ATmega D9 | OLED SCL | |
| Software I²C data | ATmega D8 | OLED SDA | |

The OLED test passed with the SSD1306 driver at 7-bit address `0x3C`. The display module was confirmed for 5 V power and logic and less than 20 mA including startup. D8 through D11 are reserved for this display wiring.

The user confirmed the 5 V MAX485, 3.3 V-compatible DI and DE inputs, absence of 5 V pull-ups on those inputs, and GPIO2 held high at boot. They confirmed the four wires above, /RE tied to VCC, a 10 kΩ pull-down from DE to GND, and RO left disconnected. The fixture XLR was unplugged for the initial transmitter test.

| RS-485 | Female XLR output |
|---|---|
| A | Pin 3, Data+ |
| B | Pin 2, Data− |
| GND | Pin 1, signal common |

The fixture's verified input is its male connector marked OUT. Terminate the last fixture with 120 Ω. The XLR wire colours are unspecified.

## Firmware and builds

| Project | FQBN | Dependency |
|---|---|---|
| `dmx-display-atmega328p` | `arduino:avr:uno` | Arduino AVR Boards 1.8.8, U8g2 2.36.19 |
| `dmx-controller-esp8266` | `esp8266:esp8266:generic` | ESP8266 Arduino core 3.1.2 |

Both projects were built with Arduino CLI 1.6.0. Run the build commands from the repository root. The ATmega uses a 16 MHz clock and a verified 57600-baud STK500 upload. Its application UART runs at 115200 baud, 8N1. The ESP8266 ROM reported an ESP8266EX with a 26 MHz crystal and 4 MB SPI flash. The network firmware uses the Generic ESP8266 target, 80 MHz CPU clock, DOUT flash mode, the 4 MB layout with a 1 MB LittleFS partition, and a manual bootloader upload at 115200 baud. The EEPROM configuration sector is at the same address in both 4 MB layouts.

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

Add `--build-property compiler.cpp.extra_flags=-DDMX_USB_PROVISIONING` for direct USB provisioning while UART0 is routed to USB. The build accepts one newline-terminated `WIFI|<hex SSID>|<hex station PSK>|<hex setup PSK>` frame and saves the settings to flash. Hex is an encoding for the wired input. Wait for the UART status stream before sending. The successful bench test sent the frame in 12-byte chunks spaced 4 ms apart. Use a private USB session with logging disabled and keep credentials out of shell history. The setup AP uses WPA2. With no stored setup password it uses a fresh random password internally. The firmware publishes its status on UART0.

Add `--build-property compiler.cpp.extra_flags=-DDMX_ENABLE_OUTPUT` for the DMX test after the transceiver checks. GPIO4 stays low until UART1 is initialized. The output driver uses hardware timer 1 to schedule BREAK, mark after break, and FIFO refills on UART1. Start code and all 512 channels initialize to zero. A bench waveform capture is required to validate timing.

For the isolated fixture test, compile with `-DDMX_ENABLE_OUTPUT -DDMX_USB_SLOT_TEST` in `compiler.cpp.extra_flags`. The newline-terminated USB command `DMX|CHECK` reports the transmitter's completed-frame count and the measured GPIO4 logic level. This checks the running firmware and local enable pin. A waveform capture or fixture test is needed for the RS-485 output. After confirming the fixture address and channel map, `SLOT|<channel>|<level>` tests one slot and `PAIR|<channel>|<level>|<channel>|<level>` tests two together. Both commands return the test slots to zero after one second. Slot testing is a bench-only build option.

The preferred LXESP8266DMX driver was inspected at commit `760972edc8e9239692a7a47f3db275ac64f7d5b8`. It installs its own shared UART interrupt handler, while the ESP8266 Arduino core uses that interrupt for UART0 reception. The timer-driven driver leaves the core handler in place. [LXESP8266DMX driver](https://github.com/claudeheintz/LXESP8266DMX/blob/760972edc8e9239692a7a47f3db275ac64f7d5b8/src/LXESP8266UARTDMX.cpp), [ESP8266 core UART driver](https://github.com/esp8266/Arduino/blob/3.1.2/cores/esp8266/uart.cpp)

## DIP routing

Disconnect power before switching modes. Keep the DMX cable unplugged during initial programming.

| Mode | Switches ON | All others |
|---|---|---|
| ATmega upload and bench test | 3, 4 | OFF |
| ESP8266 upload | 5, 6, 7 | OFF |
| ESP8266 monitor | 5, 6 | OFF |
| Normal operation | 1, 2 | OFF |

Reset the ESP8266 after selecting bootloader mode. Confirm each mode at the board before an upload that requires a routing change.

## UART protocol

Both application UARTs run at 115200 baud, 8N1. The ESP8266 sends version 1 status once per second and when a field changes. Fields are bounded and pairing codes retain leading zeros. The ATmega clears the displayed pairing code after five seconds without a valid status. The example below uses a test code.

```text
STATUS|V=1|MODE=STA|IP=192.168.1.42|CODE=048392|WIFI=1|DMX=1|CLIENTS=0
ACK|V=1
```

## Wi-Fi setup and control protocol

In setup mode, join the WPA2 network `DMX-SETUP` using the eight-digit Wi-Fi key on the OLED. Open `http://192.168.4.1/` and enter the station network name (SSID) and password. The controller saves those settings to EEPROM. The setup AP stays available when the join fails and closes once the controller gets a station IP. A station outage returns to setup after 15 seconds. In fallback, the radio serves the setup AP until you submit the form or reboot. The setup form travels over the WPA2 setup link.

On boards that wire `ESP REBOOT` to ESP8266 GPIO13, hold the button for five seconds while the controller is running to forget the saved network name and password and enter setup mode. The setup key and stored per-network pairing codes are kept. The controller changes Wi-Fi mode without rebooting and retains the current DMX levels. A new hold requires a release first. [RobotDyn schematic](https://myosuploads3.banggood.com/products/20181118/20181118210405Schematic.pdf)

In station mode, connect over HTTP on port 80 to the numeric IPv4 address shown on the OLED. Both modes accept clients on their respective local subnets and require the numeric address in the HTTP `Host` header. Use HTTP/1.1 with `Content-Length` and `Content-Type: application/octet-stream` for the binary control requests. This firmware build requires no certificates.

### Pairing and session keys

The controller stores a six-digit code in LittleFS the first time it successfully joins an SSID. The same SSID reuses its code, including any leading zeros. The code is used in [SPAKE2-P256-SHA256-HKDF-HMAC](https://www.rfc-editor.org/rfc/rfc9382.html) to establish session keys. Each exchange uses fresh random scalars and proves that both parties know the code. The PIN and session keys stay off the wire.

| Request | Body | Successful response |
|---|---|---|
| `POST /v2/pair/start` | Client's 65-byte SPAKE2 point, `pA` | `200`, controller's 65-byte point, `pB` |
| `POST /v2/pair/finish` | Client's 32-byte confirmation, `cA` | `200`, controller's 32-byte confirmation, `cB` |
| `POST /v2/control` | Encrypted command packet | `200`, encrypted result packet |

Use the RFC 9382 P-256 points M and N. The client is role A with ASCII ID `client`. The controller is role B with ASCII ID `controller`. Use the ASCII string `DMXino v2` as SPAKE2 associated data. Encode P-256 points as uncompressed SEC1 and scalars as fixed-size 32-byte big-endian values. Derive scalar `w` as the first SHA-256 digest of the concatenation `ASCII("DMXino v2 PIN") || ASCII(six-digit PIN) || uint8(counter)` that represents an integer in `[1, n-1]`, where `n` is the P-256 group order and the counter starts at zero. The confirmation KDF uses HKDF-SHA256 with an absent salt and the info `ConfirmationKeysDMXino v2`. Use HMAC-SHA256 over the RFC 9382 transcript for both confirmations.

The client must verify `cB` before sending a control command. Expand the RFC's 16-byte `Ke` to 64 bytes using HKDF-SHA256 with an absent salt and ASCII info `DMXino v2 traffic keys`. The first 32 bytes protect requests and the last 32 protect responses. Each pairing has eight seconds to complete from the same source IP. The controller allows one start per second and up to five starts before a two-minute wait. A wrong proof returns `401`. A controller with a recent NOOP or pending exchange returns `409` on a new start. Rate limiting returns `429`. A successful pairing replaces the previous session. Revocation, a change of network address or mode, and reboot clear session keys.

### Encrypted commands

Use [ChaCha20-Poly1305](https://www.rfc-editor.org/rfc/rfc8439.html#section-2.8) with each direction's key. All command integers are unsigned and big-endian. The HTTP body is a four-byte packet sequence followed by ciphertext and the 16-byte tag. Use the four sequence bytes as AEAD associated data and prepend eight zero bytes to the sequence for the 12-byte nonce. Start at sequence 1 and increase it on every request. The server rejects unauthenticated packets and stale packet sequences with HTTP `401`, and sends authenticated replies with the corresponding request sequence. Verify the reply sequence and authentication tag before reading its result. Send one request at a time. The controller closes idle HTTP connections after about 2.5 seconds. Reconnect as needed and use a fresh packet sequence if a response is lost. Pair again before the packet sequence would wrap. HTTP paths, sizes, and timing are visible on the network.

The decrypted request starts with a one-byte operation. A decrypted response starts with a one-byte result code followed by data if the result is zero. Result codes are `0` success, `1` invalid arguments, `2` unknown operation, `3` non-increasing NOOP sequence, and `4` DMX unavailable.

| Operation | Request bytes after operation | Response bytes after success code |
|---|---|---|
| `1` NOOP | 4-byte NOOP sequence | Empty |
| `2` Status | Empty | Flags byte, 4-byte completed frame count, 4-byte last NOOP sequence |
| `3` Read channel | 2-byte channel, 1–512 | 1-byte level |
| `4` Write channel | 2-byte channel, 1–512, then 1-byte level | Empty |
| `5` Read universe | Empty | 512 levels in channel order |
| `6` Write universe | 512 levels in channel order | Empty |
| `7` Blackout | Empty | Empty |
| `8` Revoke session | Empty | Empty |

Status flag bits 0, 1, and 2 indicate DMX ready, a NOOP within the last ten seconds, and any accepted NOOP during this session, respectively. The last NOOP sequence is meaningful when bit 2 is set. Channel levels are 0–255. The transmitter swaps updates at the next DMX frame boundary. Readback includes queued updates. DMX holds the accepted levels through Wi-Fi loss; reset initializes all channels to zero.

Send a NOOP every few seconds with a strictly increasing NOOP sequence. During the ten seconds after a new NOOP, the OLED shows `REMOTE CONNECTED` and hides the IP and pairing code. When the timer expires the OLED shows the IP and pairing code again. Duplicate or stale NOOP sequences and other commands leave that timer unchanged.

## Bench results

| Check | Result |
|---|---|
| Original OLED wiring test | `0x3C` ACK, serial counter, and visual check passed on D11 through D8 |
| ATmega display firmware | Diagnostics image verified on `/dev/ttyUSB0`. OLED acknowledged at `0x3C`. Injected AP, paired remote, and pairing status frames received `ACK\|V=1`. Malformed, overlength, and boot-noise lines were ignored. Serial diagnostics verified link timeout and recovery. |
| ATmega production image | Flash verified on `/dev/ttyUSB0`. Production uses 9,546 bytes of flash and 834 bytes of static SRAM. The diagnostics build uses 9,818 bytes and 838 bytes respectively. |
| Pairing screen | The ATmega acknowledged the replay on the production image. The user confirmed that test IP `192.168.1.42` and large code `048392`, including its leading zero, were visible. |
| ESP8266 firmware | ROM probe found 4 MB flash. The 276,672-byte Wi-Fi provisioning image was written to `/dev/ttyUSB0` and hash-verified. The timed DMX slot-test image also compiled for the 4 MB layout. |
| ESP8266 boot and Wi-Fi | A normal boot in USB monitor mode produced three setup status frames at `192.168.4.1` with DMX disabled. The ESP8266 saved the isolated bench network configuration, restarted, obtained `192.168.117.46` by DHCP, and answered two ICMP echo requests. Three station frames contained a six-digit pairing code. The live code was omitted from the logs. The temporary station settings and host test network were removed. A separate Wi-Fi adapter detected the restored `DMX-SETUP` AP advertising WPA2. |
| Onboard UART in normal mode | With DIP switches 1 and 2 ON and the others OFF, the user power-cycled the board and confirmed the OLED showed `SETUP MODE`, `DMX-SETUP`, and `192.168.4.1`. This verifies ESP8266-to-ATmega setup status delivery over the onboard UART. |
| ESP REBOOT hold | The OLED stayed in setup mode during both the seven-second hold and the repeat ten-second hold. The Wi‑Fi scan was intermittent, so the duration of any ESP8266 interruption remains unknown. |
| Controlled UART timeout | The 275,584-byte bench image was written to the ESP8266 and hash-verified. With only DIP switches 1 and 2 ON, the user saw `SETUP MODE`, then `ESP OFFLINE` during the status pause, then `SETUP MODE` again. |
| Regular image restored | The previously verified 276,672-byte Wi‑Fi image was restored and its flash hash verified. With only DIP switches 1 and 2 ON after reboot, the user confirmed that the OLED stayed in `SETUP MODE` for at least 30 seconds. |
| DMX transmitter bench build | The 277,024-byte 4 MB image compiled with UART0 frame-count diagnostics and was uploaded to the ESP8266 on `/dev/ttyUSB0`. The ESP8266 uploader verified the flash hash. A host simulation checked DE gating on UART initialization failure, all-zero frames, and frame counting. |
| RS-485 bench wiring | The user confirmed the 5 V MAX485 module, GPIO compatibility, boot strap, four wire assignments, receiver disable, and DE pull-down. The fixture XLR was unplugged for this check. |
| DMX controller on hardware | In ESP8266 monitor mode, with the fixture unplugged and no nonzero slot commands sent, USB serial reported 512 slots and `DE=1`. Counts advanced from 526 to 682 over six samples, averaging 44.12 frames/s. The WPA2 setup AP was visible. Later rows record the fixture tests. Instrumented XLR timing remains open. |
| Fixture address and link | The user connected the light in DMX mode at `d017`, start address 17, and confirmed that its DMX indicator lit while the controller was sending zero on all slots. The user identified slot 17 as master intensity and slots 18 through 20 as RGB, in that order. |
| Paired-channel bench image | Compiled and flash-verified the 277,168-byte 4 MB image. A host check verified paired slot assignment, rejection of invalid or duplicate slots, one-second clearing, and the existing single-slot command. |
| Red fixture output | The controller acknowledged three one-second pulses with master slot 17 at 64 and red slot 18 at 128, then acknowledged an explicit zero command. The user observed three red pulses followed by darkness. The frame count advanced from 395 to 835 across the test. |
| Green and blue fixture output | The controller acknowledged one green pulse on slot 19 and one blue pulse on slot 20, both with master slot 17 at 64 and color level 128. The user saw green, then blue, then darkness. The frame count advanced from 2,457 to 2,766 and the final zero command was acknowledged. |
| Normal-mode integration | After a power cycle with only DIP switches 1 and 2 ON, the OLED showed setup mode at `192.168.4.1` and the connected light stayed dark with its DMX indicator lit. A separate Wi-Fi adapter detected `DMX-SETUP` advertising WPA2 after the reconnect. |
| Wi-Fi protocol and setup UI | Compiled the 448,320-byte ESP8266 image and the 9,950-byte ATmega image (898 bytes static SRAM). Host checks covered binary HTTP requests, framing rejection, channel bounds, setup form and CSRF validation, and complete universe replacement at the next simulated frame. |
| Updated OLED image | The 9,950-byte ATmega image was flashed and verified using 57600-baud STK500. USB replay verified ACKs for setup and station status with both idle and active client flags. A sample setup-key frame left the status stream intact. |
| Wi-Fi API on hardware | The 448,320-byte ESP8266 image was flashed and hash-verified. The HTTPS setup page loaded with certificate verification, rejected station-control routes in setup mode, and saved the selected isolated bench network. The ESP8266 joined at `192.168.117.46`. |
| HTTPS control and NOOP | Hardware HTTP checks passed bearer authorization, pairing, token revocation, full 512-byte write and readback, individual slots 1 and 512, invalid bounds, and confirmed blackout. The DMX frame count advanced from 5,833 to 5,879 while traffic ran. A new NOOP hid the code in UART status, stale sequence numbers were rejected, and the same code returned after 10.0 seconds of silence. Live code and token stayed out of the logs. |
| Wi-Fi and pairing persistence | With monitor-mode wiring kept in place, a physical power cycle rejoined the saved isolated SSID and returned the same six-digit code. The temporary host network was removed after the check. The controller returned to WPA2 setup mode and served its setup page again over verified HTTPS at `192.168.4.1`. Its saved bench SSID can be replaced from the setup page. |
| Normal-mode setup screen | With only switches 1 and 2 ON and DMX unplugged, the user confirmed that the physical OLED displayed `SETUP MODE`, `DMX-SETUP`, `192.168.4.1`, and the Wi-Fi key. The key was kept private. |
| Short setup key | The 448,432-byte ESP8266 image was flashed and hash-verified. Host tests verified replacement of the former key format, handling of leading zeros, reuse of an already-short key, and the six-digit pairing code format. After reconnecting in normal mode, the user verified the eight digits on the OLED and a spare adapter detected `DMX-SETUP` advertising WPA2. |
| HTTP firmware and crypto checks | The 343,168-byte ESP8266 image was written to `/dev/ttyUSB0` and hash-verified. It uses 34,080 bytes of static RAM. Host checks exercised the RFC 9382 P-256 test vector, independent client pairing, ChaCha20-Poly1305 interoperability, wrong PIN and invalid point handling, authentication tag and sequence tampering, and maximum-length HTTP framing. |
| HTTP control on hardware | The port 80 setup form saved an isolated WPA2 network and the ESP8266 joined at `192.168.117.46`. Independent client pairing took about 1.1 seconds. The controller rejected a wrong code, enforced the five-attempt limit, and verified session revocation. Encrypted readback matched all 512 slots. Out-of-range, modified, and replayed packets were rejected. Frame count advanced from 5,957 to 5,965 during the command check. All slots were then set to zero and read back. The UART status carried the pairing code again after 10.0 seconds without a newer NOOP. After the isolated network was removed, fallback served the setup page over HTTP on port 80. With only DIP switches 1 and 2 ON, the user confirmed the OLED showed setup mode at `192.168.4.1`. The fixture stayed unplugged. |
| Host-side checks | Pairing tests covered leading zeros, rate and attempt limits, expiration, single use, and revocation. A mocked UART/timer test covered DE initialization order, BREAK/MAB scheduling, zero initialization, and the 512-slot bounds. |
| Encrypted control on the user's LAN | A host paired with the controller on the local network over port 80 in 1.05 seconds. The encrypted 512-slot write and readback matched. The fixture at `d017` showed red, green, and blue, then darkness. Final readback showed zeros in all 512 slots. Unauthenticated, tampered, and replayed packets were rejected. Increasing NOOPs were accepted and a duplicate was rejected. Active status cleared after the ten-second window while the DMX frame count advanced from 72,499 to 73,216. The test session was revoked. |
| Wi-Fi reset button | The 343,520-byte ESP8266 image was flashed on `/dev/ttyUSB0` and hash-verified. It rejoined the saved LAN on boot. A roughly six-second hold on `ESP REBOOT` opened setup mode, which stayed active after a power cycle with only DIP switches 1 and 2 ON. A host found the same board advertising `DMX-SETUP` with WPA2. Host checks covered presses held at startup, bounce, timer rollover, flash write failure, and setup key preservation. The fixture was unplugged for this test. |
| Wi-Fi effects after reset | After Wi-Fi was configured again, A host paired on the local network over port 80 using the original per-network code. The controller accepted 267 encrypted universe updates for a color sweep and warm amber fade on fixture slots 17–20. DMX frame count advanced from 9,709 to 10,741. The user saw smooth fades followed by darkness, and readback showed all 512 slots at zero. The controller rejected a modified packet, a replay, and a duplicate NOOP. The test session was revoked. |
| Remaining physical checks | Live station-mode pairing display, instrumented DMX waveform timing, and DMX continuity during Wi-Fi loss and an ATmega-only reset |
