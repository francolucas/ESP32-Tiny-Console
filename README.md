# ESP32 Tiny Console

A pocket game console (icon menu, Snake, Breakout, Flappy, 2048, Frogger, Tetris, Pac-Man, Space Invaders, Racer) on an **ESP32-C3 Super Mini** with a 1.69" ST7789 TFT, a D-pad and an action button.

## Getting started

**1. Install the tools** (once per machine)

```sh
brew install arduino-cli           # macOS (make is already installed)
# Linux/Windows: https://arduino.github.io/arduino-cli/latest/installation/
make setup
```

**2. Build and flash**

Plug the board in over USB, then:

```sh
make flash      # builds console/ and uploads it
make monitor    # optional: serial log at 115200
```

The first build downloads the exact ESP32 core and display library pinned in [`console/sketch.yaml`](console/sketch.yaml), so every machine builds the same firmware.

## Wiring

```text
   1.69" ST7789V2 TFT           ESP32-C3 Super Mini
  ┌──────────────────┐          ┌───[ USB-C ]───┐
  │  GND ──► GND     │          │   (top view)  │
  │  VCC ──► 3.3V    │          │               │
  │  SCL ────────────┼──────────┤ 5          5V │  (unused)
  │                  │          │               │
  │  SDA ────────────┼──────────┤ 6         GND ├──► GND rail (TFT, buttons)
  │                  │          │               │
  │  RES ────────────┼──────────┤ 7         3V3 ├──► 3.3V rail (TFT VCC)
  │                  │          │               │
  │  DC  ──► GPIO1   │          │ 8           4 ├───[ RIGHT  ]───► GND
  │                  │          │               │
  │  CS  ────────────┼──────────┤ 9           3 ├───[  DOWN  ]───► GND
  │                  │          │               │
  │  BLK ────────────┼──────────┤ 10          2 │  (unused — strapping pin)
  └──────────────────┘          │               │
   GND ◄───[ LEFT ]─────────────┤ 20          1 ├──► TFT DC
                                │               │
   GND ◄───[  UP  ]─────────────┤ 21          0 ├───[ ACTION ]───► GND
                                └───────────────┘
```

- **Power:** The ST7789V2 display runs on **3.3V** (not 5V). Run short, direct jumpers from `3V3` and `GND` to the display to avoid breadboard voltage dips.
- **Buttons:** All 5 buttons (`UP`, `DOWN`, `LEFT`, `RIGHT`, `ACTION`) connect their GPIO directly to `GND` using internal `INPUT_PULLUP` — no external resistors needed.
- **Boot pins:** **GPIO2** and **GPIO8** (onboard LED / strapping pin) are left unused for cleaner boot and SPI signalling. Don't hold **UP** (GPIO21) during reset.

See [`docs/hardware.md`](docs/hardware.md) for the full pin table, display settings, and `hwtest` bring-up checklist.

## Commands

| Command | What it does |
|---|---|
| `make` | Build only |
| `make flash` | Build and upload |
| `make monitor` | Serial monitor |
| `make ports` | List connected boards |
| `make flash SKETCH=hwtest` | Flash the hardware test instead of the console |
| `make flash PORT=/dev/ttyACM0` | Use a specific port |

No `make`? Run arduino-cli directly: `arduino-cli compile console` and `arduino-cli upload -p <port> console`.

## USB driver

None needed. The ESP32-C3 has native USB, so the board appears as a standard serial device (macOS `/dev/cu.usbmodem*`, Linux `/dev/ttyACM*`, Windows `COMx`). There's no CH340 or CP210x chip to install drivers for.

- **Linux:** add yourself to the serial group, then log out and in: `sudo usermod -aG dialout $USER`
- **Board not found?** Put it in download mode: hold **BOOT**, tap **RESET**, release **BOOT**. Flash again, then tap **RESET** to start.

## Toolchain (pinned)

| | Version |
|---|---|
| Board | ESP32C3 Dev Module, USB CDC On Boot **enabled**, Flash Mode **DIO** |
| esp32 core | 3.3.12 |
| GFX Library for Arduino | 1.6.9 |

Using the Arduino IDE instead? Select those board options, install those versions, and open `console/console.ino`.

## Repo layout

| Path | What |
|---|---|
| `console/` | The console firmware. Settings and pins are in `config.h` |
| `hwtest/` | Hardware bring-up test. Run it whenever the wiring changes |
| [`docs/console.md`](docs/console.md) | Controls, difficulty and how to add a game |
| [`docs/hardware.md`](docs/hardware.md) | Pin map, display settings and hardware test checklist |
