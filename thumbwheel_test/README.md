# Three-way thumbwheel test

Standalone ESP-IDF 5.5.1 C project for an original ESP32-WROOM development board. It only reads three GPIOs and logs them to the serial console.

## Wiring

Disconnect power before wiring. On the tested switch the side tab marked C is common. Keep the two confirmed direction wires in place and add the centre wire. The seller's rear view shows the three bottom pads in order 3, 2, 1 from left to right.

| Contact | ESP32-WROOM |
|---|---|
| Side tab C | GND |
| Up | GPIO25 |
| Down | GPIO26 |
| Centre pad 2 (press, to verify) | GPIO27 |

Use the GPIO numbers on the board. Leave 3V3 and 5V disconnected from the switch. The inputs have internal pull-ups. If directions are reversed, swap the two signal wires or change UP_PIN and DOWN_PIN in components/input/input.c.

## Run

Activate ESP-IDF and run these commands from this project directory with the WROOM board connected. Select the correct serial port with `-p PORT` if needed.

```sh
idf.py set-target esp32
idf.py build flash monitor
```

Open the monitor at 115200 baud. Move up, release, move down, release, then press straight in and release. Hold each action for at least 100 ms during the first test.

| State | GPIO25 | GPIO26 | GPIO27 |
|---|---|---|---|
| IDLE | 1 | 1 | 1 |
| UP | 0 | 1 | 1 |
| DOWN | 1 | 0 | 1 |
| PRESS | 1 | 1 | 0 |

The diagnostic prints the levels after five matching samples spaced 5 ms apart. On release it prints one gesture. AMBIGUOUS means multiple contacts were active together or a different contact closed before a stable release. The edge counters include mechanical bounce, so multiple edges can represent one gesture.

Exit the monitor with Ctrl+].

## If the monitor only shows IDLE

The diagnostic prints a live sample once per second. The three edge counters show how many changes the GPIO interrupts detected since the last report, in GPIO25 / GPIO26 / GPIO27 order. Contact bounce can produce multiple edges for one movement.

1. Disconnect the switch with power off. Power up with the diagnostic firmware running and check for the live reports.
2. With the switch disconnected, jumper GPIO25 to board GND for one second, then remove the jumper. Expect UP, then IDLE. Repeat with GPIO26 for DOWN and GPIO27 for PRESS. Use the GPIO labels on the board, not the physical header positions. Avoid the supply pins.
3. If all three tests pass, check the switch with a continuity meter disconnected from power. Verify the common contact, the solder joints, and the connection from COM to board GND. Breadboard ground rails may be split.
4. If the live samples stay high and all counters stay zero even during the jumper tests, verify the board pinout, jumper and ground point. If the counters change but the gesture never appears, hold each position longer and check contact stability.

## Host test

```sh
cc -std=c17 -Wall -Wextra -Werror -Icomponents/input/private_include \
  components/input/contacts.c tests/contacts_test.c -o /tmp/wheel_contacts_test
/tmp/wheel_contacts_test
```
