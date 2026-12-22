# Three-way thumbwheel on the LilyGO T5 4.7-inch S3

The ESP32-WROOM test established that this MP3-style wheel uses the **side tab marked C** as common. The three bottom terminals are independent signals. Keep the four wires identified when moving the switch between boards.

| Contact | ESP32-WROOM test | LilyGO reader |
|---|---|---|
| Side tab C | GND | **GND** |
| Up, terminal 3 | GPIO25 | **IO10** |
| Down, terminal 1 | GPIO26 | **IO39** |
| Press, centre terminal 2 | GPIO27 | **IO48** |

In the seller's rear view, with the wheel at the top, the bottom pads run **3, 2, 1** from left to right. The PCB footprint is mirrored. Follow the direction wires proven on the [prototype](../thumbwheel_test/README.md) if the orientation differs.

## Installation

On the [V2.3 schematic](https://github.com/Xinyuan-LilyGO/LilyGo-EPD47/blob/esp32s3/schematic/T5-ePaper-S3-V2.3.pdf), the 40-pin header P8 exposes all four connections together.

| Wheel | Header pin | Schematic label | GPIO |
|---|---|---|---|
| Up | 19 | MOSI | 10 |
| Down | 24 | CS | 39 |
| Press | 23 | SCLK | 48 |
| Common | 25 | GND | Ground |

Use the SPI clock at pin 23 beside CS. The I²C SCL at pin 5 is GPIO17. Avoid connector P5 for the wheel. Its nets 15 and 16 go to GPIO15 and GPIO16 and also to the microSD socket J4.

1. Disconnect USB and the battery from the reader and disconnect the prototype completely. Check the [LilyGO S3 Lite pinout](https://wiki.lilygo.cc/products/t5-series/t5-e-paper-s3-lite/) against the board revision. These GPIO numbers refer to signal labels, not header positions.
2. Connect the four wires above. Use the actual C tab for ground. Leave 3V3 and 5V unconnected. The firmware enables internal pull-ups. Avoid sharing these pins with another SPI accessory.
3. Insulate the joints, check for bridges and secure the wires. Keep IO21 accessible. Leave IO00 and RST alone.
4. Flash the ESP32-S3 project from the reader root. Check the startup log for `Wheel up GPIO10, down GPIO39, press GPIO48`. The external wheel option is enabled by default in **Reader buttons**.

## Controls

| Gesture | Library | Reading | Settings |
|---|---|---|---|
| Up | Previous item | Previous page | Previous option |
| Down | Next item | Next page | Next option |
| Centre tap under 0.7 s | Open book or activate action | Reading menu | Select |
| Centre hold 0.7 to under 3 s | Rescan | Library | Return |
| Centre hold 3 to under 5 s | Wi-Fi transfer | Redraw current page | Return |
| Centre hold at least 5 s | Settings | Settings | Return |

In the [reading menu](user-guide.md#reading-menu-and-contents), tap to resume or move down once and press for Contents. In both screens, Up and Down move the highlight, a tap selects and a centre hold goes back one screen. Browsing preserves your place.

Release the centre to act. A direction fires once on stable contact. Return to idle before moving again. The [IO21 fallback](user-guide.md#buttons) stays active. Any navigation gesture exits Wi-Fi mode.

## Hardware checks

- Look for one `wheel up`, `wheel down` or `wheel press` log per action. Check that the book advances once per detent. If reversed, swap the direction wires with power disconnected.
- Test opening and resuming a book, selecting settings and using Wi-Fi with the microSD inserted.
- Choose Sleep now. Move the wheel up and release to wake, then repeat with IO21. Neither wake press should navigate. The [ESP32-S3 GPIO table](https://docs.espressif.com/projects/esp-idf/en/v5.5.1/esp32s3/api-reference/peripherals/gpio.html) identifies IO10 and IO21 as RTC pins. IO39 and IO48 cannot wake the device through EXT1.
