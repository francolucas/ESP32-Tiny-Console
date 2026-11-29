#include "hal.h"
#include "games.h"

namespace {
constexpr int      N         = 4;
constexpr int16_t  HUD_H     = 20;
constexpr int16_t  CELL      = 49;
constexpr int16_t  GAP       = 3;
constexpr int16_t  BOARD_SZ  = N * CELL + (N + 1) * GAP;  // 211 px
constexpr int16_t  TILE_RAD  = 4;
constexpr uint32_t POP_MS    = 200;
const char *const  BEST_KEY  = "best_2048";

// Distinct high-contrast RGB565 palette so kids can match tiles by colour too.
constexpr uint16_t C_BOARD    = 0x4208;  // warm dark grey frame
constexpr uint16_t C_TILE_0   = 0x2104;  // empty cell
constexpr uint16_t C_TILE_2   = 0xEF5D;  // off-white
constexpr uint16_t C_TILE_4   = 0xFFE8;  // warm cream
constexpr uint16_t C_TILE_8   = 0xFD20;  // orange
constexpr uint16_t C_TILE_16  = 0xFA60;  // coral
constexpr uint16_t C_TILE_32  = 0xF800;  // bright red
constexpr uint16_t C_TILE_64  = 0xD80B;  // crimson
constexpr uint16_t C_TILE_128 = 0xFFE0;  // bright yellow
constexpr uint16_t C_TILE_256 = 0xFEA0;  // gold
constexpr uint16_t C_TILE_512 = 0x07E0;  // green
constexpr uint16_t C_TILE_1K  = 0x07FF;  // cyan
constexpr uint16_t C_TILE_2K  = 0xF81F;  // magenta
constexpr uint16_t C_TILE_HI  = 0x03DF;  // bright blue

struct Tuning {
  uint16_t winTile;
  uint8_t  fourPct;  // % chance a newly spawned tile is a 4 instead of a 2
};
const Tuning kTuning[DIFFICULTY_COUNT] = {
  {512,  5},   // EASY
  {2048, 10},  // NORMAL
  {2048, 30},  // HARD
};

enum State { PLAYING, WON_DIALOG, OVER };

int16_t boardX, boardY;
uint16_t grid[N][N];
uint16_t prevGrid[N][N];
uint32_t score, best, prevScore;
bool canUndo;
bool wonReached;
bool bestDirty;
int8_t popRow, popCol;
uint32_t popUntilMs;
State state;
Tuning tuning;

void tileColors(uint16_t v, uint16_t &bg, uint16_t &fg) {
  fg = C_WHITE;
  switch (v) {
    case 0:    bg = C_TILE_0;   fg = C_TILE_0; return;
    case 2:    bg = C_TILE_2;   fg = C_BLACK;  return;
    case 4:    bg = C_TILE_4;   fg = C_BLACK;  return;
    case 8:    bg = C_TILE_8;   return;
    case 16:   bg = C_TILE_16;  return;
    case 32:   bg = C_TILE_32;  return;
    case 64:   bg = C_TILE_64;  return;
    case 128:  bg = C_TILE_128; fg = C_BLACK;  return;
    case 256:  bg = C_TILE_256; fg = C_BLACK;  return;
    case 512:  bg = C_TILE_512; fg = C_BLACK;  return;
    case 1024: bg = C_TILE_1K;  fg = C_BLACK;  return;
    case 2048: bg = C_TILE_2K;  return;
    default:   bg = C_TILE_HI;  return;
  }
}

void saveBest() {
  if (!bestDirty) return;
  Storage::putU32(bestKey(BEST_KEY), best);
  bestDirty = false;
}

void drawHud() {
  gfx->fillRect(0, 0, gfx->width(), HUD_H, C_BLACK);
  char buf[24];
  snprintf(buf, sizeof(buf), "SCORE %lu", (unsigned long)score);
  Ui::text(TFT_CORNER_INSET + 4, 3, 2, C_WHITE, C_BLACK, buf);
  snprintf(buf, sizeof(buf), "BEST %lu", (unsigned long)best);
  Ui::text(gfx->width() - TFT_CORNER_INSET - 4 - Ui::textWidth(buf, 2), 3, 2, C_GREY, C_BLACK, buf);
}

void drawCell(int r, int c, bool highlight = false) {
  const int16_t x = boardX + GAP + c * (CELL + GAP);
  const int16_t y = boardY + GAP + r * (CELL + GAP);
  const uint16_t v = grid[r][c];
  uint16_t bg, fg;
  tileColors(v, bg, fg);

  gfx->fillRoundRect(x, y, CELL, CELL, TILE_RAD, bg);
  if (highlight) {
    gfx->drawRoundRect(x, y, CELL, CELL, TILE_RAD, C_WHITE);
    gfx->drawRoundRect(x + 1, y + 1, CELL - 2, CELL - 2, TILE_RAD - 1, C_WHITE);
  }
  if (v == 0) return;

  char buf[8];
  snprintf(buf, sizeof(buf), "%u", v);
  const int len = strlen(buf);
  const uint8_t sz = len <= 2 ? 3 : 2;
  // Built-in 6x8 font has a 1px blank column on the right of each glyph.
  const int16_t visW = (len * 6 - 1) * sz;
  const int16_t visH = 7 * sz;
  Ui::text(x + (CELL - visW) / 2, y + (CELL - visH) / 2, sz, fg, bg, buf);
}

void drawBoard() {
  gfx->fillRoundRect(boardX, boardY, BOARD_SZ, BOARD_SZ, 6, C_BOARD);
  for (int r = 0; r < N; r++) {
    for (int c = 0; c < N; c++) {
      drawCell(r, c, r == popRow && c == popCol);
    }
  }
}

void spawnTile(uint32_t now, bool flash) {
  int empty[N * N];
  int count = 0;
  for (int r = 0; r < N; r++) {
    for (int c = 0; c < N; c++) {
      if (grid[r][c] == 0) empty[count++] = r * N + c;
    }
  }
  if (count == 0) return;
  const int pick = empty[random(count)];
  const int r = pick / N, c = pick % N;
  grid[r][c] = (random(100) < tuning.fourPct) ? 4 : 2;
  if (flash) {
    popRow = r;
    popCol = c;
    popUntilMs = now + POP_MS;
  }
}

bool hasMoves() {
  for (int r = 0; r < N; r++) {
    for (int c = 0; c < N; c++) {
      const uint16_t v = grid[r][c];
      if (v == 0) return true;
      if (c + 1 < N && grid[r][c + 1] == v) return true;
      if (r + 1 < N && grid[r + 1][c] == v) return true;
    }
  }
  return false;
}

// Slides a 4-cell line toward index 0, merging equal adjacent tiles once.
bool slideLine(uint16_t line[N], uint32_t &points) {
  uint16_t compact[N] = {0, 0, 0, 0};
  int out = 0;
  for (int i = 0; i < N; i++) {
    if (line[i]) compact[out++] = line[i];
  }
  uint16_t merged[N] = {0, 0, 0, 0};
  int m = 0;
  for (int i = 0; i < out; i++) {
    if (i + 1 < out && compact[i] == compact[i + 1]) {
      merged[m++] = compact[i] * 2;
      points += merged[m - 1];
      i++;
    } else {
      merged[m++] = compact[i];
    }
  }
  bool changed = false;
  for (int i = 0; i < N; i++) {
    if (line[i] != merged[i]) changed = true;
    line[i] = merged[i];
  }
  return changed;
}

bool applyMove(int dr, int dc, uint32_t now) {
  uint16_t before[N][N];
  memcpy(before, grid, sizeof(grid));
  const uint32_t scoreBefore = score;
  bool moved = false;
  uint32_t points = 0;

  if (dc != 0) {  // LEFT (-1) or RIGHT (+1)
    for (int r = 0; r < N; r++) {
      uint16_t line[N];
      for (int i = 0; i < N; i++) line[i] = dc < 0 ? grid[r][i] : grid[r][N - 1 - i];
      if (slideLine(line, points)) moved = true;
      for (int i = 0; i < N; i++) {
        if (dc < 0) grid[r][i] = line[i];
        else grid[r][N - 1 - i] = line[i];
      }
    }
  } else {  // UP (-1) or DOWN (+1)
    for (int c = 0; c < N; c++) {
      uint16_t line[N];
      for (int i = 0; i < N; i++) line[i] = dr < 0 ? grid[i][c] : grid[N - 1 - i][c];
      if (slideLine(line, points)) moved = true;
      for (int i = 0; i < N; i++) {
        if (dr < 0) grid[i][c] = line[i];
        else grid[N - 1 - i][c] = line[i];
      }
    }
  }
  if (!moved) return false;

  // Clear previous pop highlight before painting updated tiles.
  if (popRow >= 0) {
    const int pr = popRow, pc = popCol;
    popRow = popCol = -1;
    if (before[pr][pc] == grid[pr][pc]) drawCell(pr, pc, false);
  }

  memcpy(prevGrid, before, sizeof(grid));
  prevScore = scoreBefore;
  canUndo = true;

  score += points;
  if (score > best) {
    best = score;
    bestDirty = true;
  }

  spawnTile(now, true);
  drawHud();
  for (int r = 0; r < N; r++) {
    for (int c = 0; c < N; c++) {
      const bool isPop = (r == popRow && c == popCol);
      if (grid[r][c] != before[r][c] || isPop) drawCell(r, c, isPop);
    }
  }

  if (!wonReached) {
    for (int r = 0; r < N; r++) {
      for (int c = 0; c < N; c++) {
        if (grid[r][c] >= tuning.winTile) {
          wonReached = true;
          saveBest();
          state = WON_DIALOG;
          char line[24];
          snprintf(line, sizeof(line), "REACHED %u!", tuning.winTile);
          Ui::dialog("YOU WIN!", C_GREEN, line, "PRESS: KEEP GOING  HOLD: MENU");
          return true;
        }
      }
    }
  }

  if (!hasMoves()) {
    state = OVER;
    const bool newBest = bestDirty;
    saveBest();
    Serial.printf("2048 (%s): game over, score %lu\n", difficultyName(difficulty()), (unsigned long)score);
    char line[24];
    snprintf(line, sizeof(line), newBest ? "NEW BEST %lu" : "SCORE %lu", (unsigned long)score);
    Ui::dialog("GAME OVER", C_RED, line, "PRESS: AGAIN   HOLD: MENU");
  }
  return true;
}

void undo() {
  if (!canUndo) return;
  uint16_t old[N][N];
  memcpy(old, grid, sizeof(grid));
  memcpy(grid, prevGrid, sizeof(grid));
  score = prevScore;
  canUndo = false;
  popRow = popCol = -1;
  drawHud();
  for (int r = 0; r < N; r++) {
    for (int c = 0; c < N; c++) {
      if (grid[r][c] != old[r][c]) drawCell(r, c, false);
    }
  }
}

void reset() {
  tuning = kTuning[difficulty()];
  boardX = (gfx->width() - BOARD_SZ) / 2;
  boardY = HUD_H + 4;

  gfx->fillScreen(C_BLACK);
  gfx->drawFastHLine(0, HUD_H, gfx->width(), C_DKGREY);

  memset(grid, 0, sizeof(grid));
  score = 0;
  best = Storage::getU32(bestKey(BEST_KEY), 0);
  canUndo = false;
  wonReached = false;
  bestDirty = false;
  popRow = popCol = -1;
  state = PLAYING;

  const uint32_t now = millis();
  spawnTile(now, false);
  spawnTile(now, false);
  drawHud();
  drawBoard();
}
}  // namespace

void game2048Begin() { reset(); }

bool game2048Update(uint32_t now) {
  if (Input::actionLongPress()) {
    saveBest();
    return false;
  }

  if (state == OVER) {
    if (Input::actionClick()) reset();
    return true;
  }

  if (state == WON_DIALOG) {
    if (Input::actionClick()) {
      state = PLAYING;
      popRow = popCol = -1;
      drawBoard();
    }
    return true;
  }

  if (popRow >= 0 && (int32_t)(now - popUntilMs) >= 0) {
    const int pr = popRow, pc = popCol;
    popRow = popCol = -1;
    drawCell(pr, pc, false);
  }

  if (Input::actionClick()) {
    undo();
    return true;
  }

  if (Input::pressed(BTN_LEFT))  applyMove(0, -1, now);
  else if (Input::pressed(BTN_RIGHT)) applyMove(0, +1, now);
  else if (Input::pressed(BTN_UP))    applyMove(-1, 0, now);
  else if (Input::pressed(BTN_DOWN))  applyMove(+1, 0, now);
  return true;
}
