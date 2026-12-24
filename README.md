# 🩷 Wobble Buddy

A squishy pink desk pet that lives on a 1.44" screen. He wobbles, blinks, shuffles around, and droops toward gravity when it changes direction.

Built with an Arduino Uno, which has only 2 KB of memory.

[![The buddy sliding from wall to wall as the button is pressed](docs/demo.gif)](docs/demo.mp4)

*The real device. Each button press turns gravity by 90°. [Watch the full video](docs/demo.mp4).*

## ✨ What he does

- **Wobbles like jelly.** His body is a small physics simulation, not a set of drawn frames.
- **Droops with gravity.** Each button press turns gravity by 90°, and he slides to the new "floor".
- **Stays upright.** His face turns to match, and he blinks and hops when left alone.

## 📍 Status

| Part | State |
|---|---|
| Screen, animation and button | ✅ Working on the real device |
| ADXL345 tilt sensor | 🔜 Code written and tested in simulation, waiting to be soldered |
| Case | 🔜 Planned |

**Coming next:** once the tilt sensor is soldered on, turning the device itself will move him. This is the simulated version:

<img src="docs/preview.gif" width="320" alt="Simulated preview of the buddy drooping as the device is turned">

## 🧠 How it works

**The body** is a ring of 16 points. Springs hold neighbouring points together, internal air pressure keeps him plump, and gravity pulls him onto the nearest edge. Squashing and jiggling come out of the physics.

**The memory problem:** one full-colour 128×128 picture takes 32 KB, 16 times more than the Uno has. So the picture is never stored. Each row of pixels is worked out just before it is sent, and only the area around the buddy is refreshed. In simulation this runs at about 15 pictures a second.

## 🧰 Parts

- Arduino Uno R3
- 1.44" 128×128 SPI colour screen (red board, ST7735 type)
- Push button
- 5 × 1kΩ resistors, because the Uno sends 5V signals and the screen expects 3.3V
- Breadboard and jumper wires
- Optional: ADXL345 tilt sensor

## 🔌 Wiring

![Wiring diagram](docs/wiring.png)

| Screen pin | Uno pin | Through |
|---|---|---|
| VCC | 5V | wire |
| GND | GND | wire |
| LED | 3.3V | wire |
| CS | 10 | 1kΩ |
| RESET | 8 | 1kΩ |
| A0 | 9 | 1kΩ |
| SDA | 11 | 1kΩ |
| SCK | 13 | 1kΩ |

**Button:** one leg to pin 2, the diagonally opposite leg to GND.

**ADXL345 (optional):** VCC and CS to 3.3V, GND and SDO to GND, SDA to A4, SCL to A5.

## 🚀 Run it

1. Open `wobble_buddy/wobble_buddy.ino` in the [Arduino IDE](https://www.arduino.cc/en/software).
2. Choose **Arduino Uno** and your port.
3. Press **Upload**. There are no extra libraries to install.

If a tilt sensor is connected, the code finds it at startup. The button then switches between the 8 ways the sensor can be mounted, and the choice is remembered.

## 🐛 Bugs I hit

**The screen was plain white.** The backlight was on but no picture appeared. The data (SDA) and clock (SCK) wires were swapped. `screen_test/screen_test.ino` was written for this problem: it tries every order of the five signal wires, then shows on screen which ones to move.

**Quick button taps could be missed.** The first version only checked the button between pictures. Pin 2 now interrupts the Uno the moment the button changes, so short taps count.

| Other problems | Fix in `wobble_buddy.ino` |
|---|---|
| Buddy looks blue or purple | Set `SWAP_RED_BLUE` to `false` |
| Fuzzy strip on one edge | Try 0 to 3 for `X_SHIFT` and `Y_SHIFT` |

## 🙏 Credits

- Hardware build, wiring and testing by Isabel. Code written with Claude.
- Screen start-up settings are based on the [Adafruit ST7735 library](https://github.com/adafruit/Adafruit-ST7735-Library).
