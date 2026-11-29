# Console

## Controls

| Where | Control | Action |
|---|---|---|
| Menu | D-pad | Move between the game icons and the difficulty bar |
| Menu | Action button | Play selected game |
| Menu | Hold Action button + UP / DOWN | Brightness (saved on release) |
| Menu, difficulty bar | Action button, or LEFT / RIGHT | Change difficulty: 1 dot EASY / 2 dots NORMAL / 3 dots HARD (saved) |
| Snake | D-pad | Steer |
| Breakout | D-pad LEFT / RIGHT | Move the paddle |
| Breakout | Action button (ball on paddle) | Launch the ball |
| Flappy | Action button, or UP | Flap |
| Flappy | DOWN | Pause / resume |
| 2048 | D-pad | Slide tiles |
| 2048 | Action button | Undo last move (or keep playing after reaching the goal tile) |
| Frogger | D-pad | Hop across roads and rivers |
| Tetris | D-pad LEFT / RIGHT | Move piece |
| Tetris | D-pad DOWN | Soft drop |
| Tetris | Action button, or UP | Rotate clockwise |
| Pac-Man | D-pad | Steer through the maze |
| Space Invaders | D-pad LEFT / RIGHT | Move laser cannon |
| Space Invaders | Action button, or UP | Fire laser |
| Space Invaders | DOWN | Pause / resume |
| Racer | D-pad LEFT / RIGHT | Steer (auto-accelerates) |
| Racer | D-pad UP / DOWN | Turbo boost / Brake |
| Snake / Breakout / Frogger / Pac-Man / Racer | Action button | Pause / resume |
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
| 2048 goal tile / 4-tile chance | 512 / 5% | 2048 / 10% | 2048 / 30% |
| Frogger speed / log width | 0.65–1.15 / 70 px | 0.95–1.75 / 56 px | 1.35–2.40 / 46 px |
| Tetris drop speed / ghost | 850→260 ms / on | 600→120 ms / on | 380→75 ms / off |
| Pac-Man ghosts / lives / fright | 3 / 5 / 9 s | 4 / 3 / 6.5 s | 4 / 3 / 4 s |
| Space Invaders march / lives / shots | 560→110 ms / 5 / 2 | 430→75 ms / 3 / 2 | 320→55 ms / 3 / 1 |
| Racer start / checkpoint / cars | 45 s / +20 s / 3 | 35 s / +16 s / 4 | 28 s / +13 s / 5 |

To fine-tune, edit the `kTuning` table at the top of `console/snake.cpp`, `console/breakout.cpp`, `console/flappy.cpp`, `console/game2048.cpp`, `console/frogger.cpp`, `console/tetris.cpp`, `console/pacman.cpp`, `console/invaders.cpp` or `console/racer.cpp`.

## Adding a game

Each game is a `begin()` / `update(now)` pair in its own `.cpp` file. `update` returns `false` when the player wants to leave. Declare the pair in `console/games.h` and add a line to `kGames[]` in `console/console.ino`; the menu picks it up automatically. `hal.h` provides the display (`gfx`), debounced input (`Input::`), high-score storage (`Storage::`) and text helpers (`Ui::`).

Hardware settings (pins, display, backlight) live in `console/config.h`.
