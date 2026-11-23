# Hardware

ESP32-C3 Super Mini · 1.69" 240×280 ST7789V2 TFT · KY-040 rotary encoder · 4-button D-pad.

## Pin map

| Function            | Module pin | GPIO | Notes |
|---------------------|-----------|------|-------|
| TFT SCLK            | SCL       | 5    | SPI through the GPIO matrix |
| TFT MOSI            | SDA       | 6    | |
| TFT reset           | RES       | 7    | |
| TFT data/command    | DC        | 8    | Strapping pin; also drives the onboard LED, which flickers during SPI traffic |
| TFT chip select     | CS        | 9    | Strapping pin (BOOT button) |
| TFT backlight       | BLK       | 10   | LEDC PWM, 5 kHz, 8-bit |
| Encoder CLK         | CLK       | 2    | Strapping pin; must be HIGH at reset (the KY-040 rest state is HIGH) |
| Encoder DT          | DT        | 1    | |
| Encoder switch      | SW        | 0    | INPUT_PULLUP |
| D-pad UP            | —         | 21   | To GND, INPUT_PULLUP. This is UART0 TX: don't hold it during reset |
| D-pad RIGHT         | —         | 4    | To GND, INPUT_PULLUP |
| D-pad DOWN          | —         | 3    | To GND, INPUT_PULLUP |
| D-pad LEFT          | —         | 20   | To GND, INPUT_PULLUP. This is UART0 RX |

The display and the KY-040 are both powered from 3.3V. GPIO20 and GPIO21 are used as buttons, so Serial runs over native USB CDC (USB CDC On Boot must be enabled).

## Display settings

The panel is a 1.69" 240×280 ST7789V2 with rounded glass corners. It's configured with a row offset of 20, because the 280 visible rows sit in the middle of the controller's 320-row memory. The border's corners are hidden by the rounded glass, which is expected. Everything you might need to change is in the **DISPLAY CONFIG** block at the top of `hwtest/hwtest.ino` (and in `console/config.h` for the console):

- `TFT_DRIVER_*`: ST7789 (default), ST7735, GC9A01 or ILI9341.
- `TFT_WIDTH` / `TFT_HEIGHT` / `TFT_ROTATION`.
- `TFT_IPS`: flip this if the colours look inverted (for example, red shows as cyan).
- `TFT_*_OFFSET*`: if the border is missing on one edge and there's noise on the opposite edge, the offset is wrong.
- `TFT_SPI_HZ`: 20 MHz by default, for jumper wires.

If the backlight comes on but nothing is ever drawn, try the `Arduino_HWSPI` bus line that's commented out in the sketch.

## Hardware test (`hwtest/`)

Run it whenever the wiring changes: `make flash SKETCH=hwtest`, then `make monitor`.

On boot it runs a display self-test: red, green, blue, white and black fills, then a border with coloured corner markers. After that it shows a live status screen for the D-pad, the rotary encoder and the backlight. Every event is also logged to Serial (115200 baud), so you can test the inputs even if the display doesn't work.

What to check:

1. The Serial boot report shows every input idling at `1`. A `0` means a short or a miswired button.
2. The self-test colours appear in order: red, green, blue, white, black. Then the border is visible on all four edges, with corner markers TL=red, TR=green, BL=blue, BR=yellow.
3. Each D-pad box lights up while its button is held, and Serial shows `UP pressed` / `UP released`.
4. Each encoder detent changes the position by exactly 1 (`ENC +1 (pos 14)`). If one click counts as 2, set `ENC_TRANSITIONS_PER_DETENT = 2`. If the direction is backwards, set `ENC_REVERSE = true`.
5. Clicking the encoder switch lights the indicator and increments the click counter on release. Holding the switch and turning changes the backlight bar and the actual brightness. A press used this way isn't counted as a click.
