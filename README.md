# The Abyssal Balance

An escape-room puzzle station built on a Raspberry Pi Pico. The player scans an RFID card, then turns a knob to run two pumps, one filling a tank and one draining it, until the water sits at a marked level. A touch button checks the level. If it is right, a UV LED lights up a hidden clue, a camera on the host computer reads the clue, and the Pico shows it on its LCD. If it is wrong, the station drains the tank and the player tries again.

It was built for the Embedded Systems course (CSEN 701) at the German University in Cairo, Winter 2025, as the team's station 4.

## How a round goes

1. **Scan.** The LCD asks for a card. Any MFRC522-readable card starts the game.
2. **Fill.** The potentiometer drives the pumps: turned right, pump 1 fills; turned left, pump 2 drains; in the middle (45 to 55 %) both stop. The LCD shows the target, the live water reading and which pump is running.
3. **Check.** The touch button stops both pumps at once, in the interrupt, then compares the water sensor with the target (ADC 1600 ± 150).
4. **Win.** The UV LED turns on and the Pico sends `OCR_REQUEST` over USB serial. The host program photographs the card under the UV light, reads it with Tesseract and replies `TEXT:<clue>`. The LCD shows the clue, or after 10 seconds without an answer tells the player to read it themselves. A touch starts a new game.
5. **Miss.** Pump 2 drains the tank to ADC 1200 or below, then the player has another go.

The restart button returns to the card scan from anywhere.

What the 20x4 LCD shows while playing, while draining after a miss, and after a win:

```
+--------------------+   +--------------------+   +--------------------+
|Target 1600 +/-150  |   |Not quite. Draining |   |YOU WIN! The clue:  |
|Water  1432   35.0% |   |Water  1514 -> 1200 |   |MIX 9:5:2           |
|Pump 1 filling      |   |Pump 2 draining     |   |                    |
|Touch to check      |   |Then try again      |   |Touch to play again |
+--------------------+   +--------------------+   +--------------------+
```

The clue is read from a camera frame that is cleaned up before OCR (grey scale, contrast equalisation, denoising, then a black-and-white threshold):

| Camera frame | What Tesseract reads |
|---|---|
| ![The clue card under the UV light](docs/ocr-original.jpg) | ![The same frame after preprocessing](docs/ocr-processed.jpg) |

## Hardware

| Part | Connection |
|---|---|
| Raspberry Pi Pico (RP2040) | |
| 20x4 LCD with PCF8574 I2C backpack (address 0x27) | I2C0: SDA GP0, SCL GP1 |
| Touch button | GP2 to ground (internal pull-up) |
| UV LED (395 nm) with resistor | GP3 |
| Restart push button | GP4 to ground (internal pull-up) |
| L298N H-bridge | IN1-IN4 GP10-GP13, ENA GP14, ENB GP15 (PWM, 1 kHz) |
| Two 12 V DC pumps | L298N outputs A (fill) and B (drain) |
| MFRC522 RFID reader | SPI0: MISO GP16, CS GP17, SCK GP18, MOSI GP19, RST GP20 |
| Water level sensor | ADC0 (GP26) |
| 10 kΩ potentiometer | ADC1 (GP27) |
| USB camera | the host computer |

The pumps run from their own 12 V supply through the L298N; only the logic signals come from the Pico. Tie the grounds together.

## Firmware

You need the [Pico SDK](https://github.com/raspberrypi/pico-sdk) (2.x), CMake and the Arm GNU toolchain:

```sh
sudo apt install cmake gcc-arm-none-eabi libnewlib-arm-none-eabi build-essential
git clone --depth 1 --branch 2.1.1 https://github.com/raspberrypi/pico-sdk.git
git -C pico-sdk submodule update --init lib/tinyusb
export PICO_SDK_PATH=$PWD/pico-sdk

cmake -S firmware -B firmware/build
cmake --build firmware/build
```

Hold BOOTSEL while plugging in the Pico and copy `firmware/build/abyssal_balance.uf2` to the drive that appears. The settings (target level, tolerance, drain level, pump speed, OCR timeout) are `#define`s at the top of `firmware/main.c`.

## Host program

The OCR side runs on the computer the Pico and the camera are plugged into. It needs Python 3 and [Tesseract](https://github.com/tesseract-ocr/tesseract):

```sh
pip install -r host/requirements.txt
python host/ocr_host.py
```

It finds the Pico by its USB vendor ID (or use `--port COM5` / `--port /dev/ttyACM0`), opens camera 0 (`--camera N` for another), echoes the Pico's log, and answers each `OCR_REQUEST`. In its window, Space reads the current frame by hand, P shows the processed image and Q quits. Each read is saved under `captures/`. To test the OCR without the hardware:

```sh
python host/ocr_host.py --image docs/ocr-original.jpg
```

### Serial protocol

USB serial at 115200 baud, one message per line:

| Direction | Line | Meaning |
|---|---|---|
| Pico → host | `OCR_REQUEST` | The player won and the UV LED is on: read the clue. |
| host → Pico | `TEXT:<clue>` | The text that was read (`NO TEXT` if none). |
| Pico → host | anything else | Log output, e.g. `[STATUS] water=1432 (35.0%) pot=78% Pump 1 filling uv=off` once a second. |

## Changes from the course version

The [first commit](https://github.com/abdelrahmananbar/pico-water-balance/tree/05ac8ef) holds the code as it was submitted. The submission left out the pump driver, the water sensor driver, the LCD header and the build file, so it couldn't be built from the repository alone. This version can:

- The pump driver and the water sensor now live in `firmware/main.c`, written to match the interface the original `main.c` used and the behaviour in the project report (1 kHz PWM on ENA/ENB, pump 1 fills and pump 2 drains). `CMakeLists.txt` and `pico_sdk_import.cmake` are new.
- The restart button on GP4, described in the report but missing from the code, is wired in.
- The Pico SDK allows one GPIO interrupt callback per core, so the touch and restart buttons now share one callback that checks which pin fired. The interrupt only stops the pumps and sets a flag; printing and waiting moved out of it, and both buttons are debounced.
- The LCD used two of its four lines and cleared itself before each screen, so it flickered and cycled through pages every two seconds. Each state now has one four-line screen that is overwritten in place and refreshed ten times a second, and long clues wrap at a space.
- The host program no longer has a hard-coded Windows Tesseract path or an interactive port prompt, recognises the Pico instead of taking the first COM port, and reads the camera from one thread only (the serial thread used to grab frames at the same time as the preview loop).
- The UV LED and push-button drivers that `main.c` never used were removed, along with the unused `numpy` requirement.

## Continuous integration

GitHub Actions builds the firmware with the Pico SDK and the Arm toolchain on every push and keeps the `.uf2` as an artifact, and checks that the host program compiles.

## Layout

```
firmware/main.c            game logic, pump driver, water sensor
firmware/lcd_driver.c      20x4 I2C LCD
firmware/rfid_driver.c/h   MFRC522 over SPI
firmware/potentiometer.c/h knob position and direction
firmware/CMakeLists.txt    Pico SDK build
host/ocr_host.py           camera, OCR and serial link
docs/                      the OCR example images
```
