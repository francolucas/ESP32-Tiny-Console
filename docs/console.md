# Console

## Controls

| Where | Control | Action |
|---|---|---|
| Menu | D-pad UP / DOWN | Select a game |
| Menu | Action button, or RIGHT | Play |
| Menu | Hold Action button + UP / DOWN | Brightness (saved on release) |
| Menu, LEVEL row | Action button, or LEFT / RIGHT | Change difficulty: EASY / NORMAL / HARD (saved) |
| Snake | D-pad | Steer |
| Breakout | D-pad LEFT / RIGHT | Move the paddle |
| Breakout | Action button (ball on paddle) | Launch the ball |
| Flappy | Action button, or UP | Flap |
| Flappy | DOWN | Pause / resume |
| Snake / Breakout | Action button | Pause / resume |
| Any game | Hold Action button for 2 s | Back to the menu |
| Game over | Action button | Play again |

High scores, brightness and difficulty are stored in flash (NVS), so they survive power-off. Each difficulty keeps its own high scores.

## Difficulty

| | EASY | NORMAL | HARD |
|---|---|---|---|
| Snake step time (start → fastest) | 300 → 180 ms | 150 → 60 ms | 110 → 45 ms |
| Snake walls | Wrap around (green border) | Deadly | Deadly |
| Breakout paddle width | 80 px | 48 px | 36 px |
| Breakout ball speed (start / max) | 1.6 / 2.8 | 2.6 / 5.0 | 3.2 / 5.5 |
| Breakout lives / brick rows | 5 / 3 | 3 / 5 | 3 / 5 |
| Flappy pipe gap | 82 px | 64 px | 52 px |
| Flappy pipe speed / spacing | 1.6 / 132 px | 2.1 / 114 px | 2.6 / 104 px |

To fine-tune, edit the `kTuning` table at the top of `console/snake.cpp`, `console/breakout.cpp` or `console/flappy.cpp`.

## Adding a game

Each game is a `begin()` / `update(now)` pair in its own `.cpp` file. `update` returns `false` when the player wants to leave. Declare the pair in `console/games.h` and add a line to `kGames[]` in `console/console.ino`; the menu picks it up automatically. `hal.h` provides the display (`gfx`), debounced input (`Input::`), high-score storage (`Storage::`) and text helpers (`Ui::`).

Hardware settings (pins, display, backlight) live in `console/config.h`.
