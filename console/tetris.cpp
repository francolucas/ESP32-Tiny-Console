#include "hal.h"
#include "games.h"

namespace {
constexpr int      COLS         = 10;
constexpr int      ROWS         = 20;
constexpr int16_t  CELL         = 11;   // 10*11 = 110 px wide, 20*11 = 220 px tall
constexpr int16_t  BOARD_X      = 34;
constexpr int16_t  BOARD_Y      = 10;
constexpr int16_t  SIDE_X       = 160;
constexpr uint32_t DAS_DELAY_MS = 180;
constexpr uint32_t DAS_RATE_MS  = 65;
constexpr uint32_t SOFT_DROP_MS = 50;
constexpr uint32_t OVER_LOCK_MS = 400;
const char *const  BEST_KEY     = "best_tetris";

constexpr uint16_t C_MAGENTA = 0xF81F;
constexpr uint16_t C_LTBLUE  = 0x03DF;

// 7 classic tetrominoes: I, O, T, S, Z, J, L. Each rotation is a 4x4 bitmask (row 0 = top nibble).
constexpr uint16_t kShapes[7][4] = {
  {0x0F00, 0x2222, 0x00F0, 0x4444},  // I
  {0x6600, 0x6600, 0x6600, 0x6600},  // O
  {0x4E00, 0x4640, 0x0E40, 0x4C40},  // T
  {0x6C00, 0x4620, 0x06C0, 0x8C40},  // S
  {0xC600, 0x2640, 0x0C60, 0x4C80},  // Z
  {0x8E00, 0x6440, 0x0E20, 0x44C0},  // J
  {0x2E00, 0x4460, 0x0E80, 0xC440},  // L
};
constexpr uint16_t kColors[7] = {
  C_CYAN, C_YELLOW, C_MAGENTA, C_GREEN, C_RED, C_LTBLUE, C_ORANGE,
};

struct Tuning {
  uint32_t dropMsStart;
  uint32_t dropMsMin;
  uint32_t dropMsStep;  // faster each level (10 lines)
  bool showGhost;
};
const Tuning kTuning[DIFFICULTY_COUNT] = {
  {850, 260, 55, true},   // EASY
  {600, 120, 50, true},   // NORMAL
  {380,  75, 40, false},  // HARD
};

enum State : uint8_t { PLAYING, OVER };

// Cell values: 0 = empty, 1..7 = piece colour index + 1, 8 = ghost outline.
uint8_t board[ROWS][COLS];
uint8_t shown[ROWS][COLS];

uint8_t bag[7];
int bagPos;
uint8_t curType, curRot, nextType;
int8_t curX, curY;

uint32_t score, best, lines, level;
uint32_t lastDropMs, dasNextMs, gameOverMs;
int8_t dasDir;
bool bestDirty;
State state;
Tuning tuning;

bool shapeBit(uint8_t type, uint8_t rot, int r, int c) {
  return (kShapes[type][rot] & (0x8000u >> (r * 4 + c))) != 0;
}

void saveBest() {
  if (!bestDirty) return;
  Storage::putU32(bestKey(BEST_KEY), best);
  bestDirty = false;
}

uint32_t dropIntervalMs() {
  const uint32_t dec = (level - 1) * tuning.dropMsStep;
  return dec >= tuning.dropMsStart - tuning.dropMsMin ? tuning.dropMsMin : (tuning.dropMsStart - dec);
}

void refillBag() {
  for (int i = 0; i < 7; i++) bag[i] = i;
  for (int i = 6; i > 0; i--) {
    int j = random(i + 1);
    uint8_t tmp = bag[i];
    bag[i] = bag[j];
    bag[j] = tmp;
  }
  bagPos = 0;
}

uint8_t takePiece() {
  if (bagPos >= 7) refillBag();
  return bag[bagPos++];
}

bool fits(uint8_t type, uint8_t rot, int x, int y) {
  for (int r = 0; r < 4; r++) {
    for (int c = 0; c < 4; c++) {
      if (!shapeBit(type, rot, r, c)) continue;
      const int nx = x + c, ny = y + r;
      if (nx < 0 || nx >= COLS || ny >= ROWS) return false;
      if (ny >= 0 && board[ny][nx] != 0) return false;
    }
  }
  return true;
}

int ghostY() {
  int gy = curY;
  while (fits(curType, curRot, curX, gy + 1)) gy++;
  return gy;
}

void drawBlock(int16_t px, int16_t py, uint16_t color) {
  gfx->fillRect(px, py, CELL, CELL, C_BLACK);
  gfx->fillRect(px + 1, py + 1, CELL - 2, CELL - 2, color);
  gfx->drawFastHLine(px + 1, py + 1, CELL - 3, C_WHITE);
}

void drawCell(int r, int c, uint8_t val) {
  const int16_t px = BOARD_X + c * CELL;
  const int16_t py = BOARD_Y + r * CELL;
  if (val == 0) {
    gfx->fillRect(px, py, CELL, CELL, C_BLACK);
  } else if (val == 8) {
    gfx->fillRect(px, py, CELL, CELL, C_BLACK);
    gfx->drawRect(px + 1, py + 1, CELL - 2, CELL - 2, C_DKGREY);
  } else {
    drawBlock(px, py, kColors[val - 1]);
  }
}

void renderBoard() {
  uint8_t frame[ROWS][COLS];
  memcpy(frame, board, sizeof(frame));

  if (state == PLAYING) {
    if (tuning.showGhost) {
      const int gy = ghostY();
      for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
          if (!shapeBit(curType, curRot, r, c)) continue;
          const int ny = gy + r, nx = curX + c;
          if (ny >= 0 && ny < ROWS && nx >= 0 && nx < COLS && frame[ny][nx] == 0) {
            frame[ny][nx] = 8;
          }
        }
      }
    }
    for (int r = 0; r < 4; r++) {
      for (int c = 0; c < 4; c++) {
        if (!shapeBit(curType, curRot, r, c)) continue;
        const int ny = curY + r, nx = curX + c;
        if (ny >= 0 && ny < ROWS && nx >= 0 && nx < COLS) {
          frame[ny][nx] = curType + 1;
        }
      }
    }
  }

  for (int r = 0; r < ROWS; r++) {
    for (int c = 0; c < COLS; c++) {
      if (frame[r][c] != shown[r][c]) {
        drawCell(r, c, frame[r][c]);
        shown[r][c] = frame[r][c];
      }
    }
  }
}

void drawNextBox() {
  const int16_t bx = SIDE_X + 4, by = 24, bw = 96, bh = 54;
  gfx->fillRect(bx + 1, by + 1, bw - 2, bh - 2, C_BLACK);
  gfx->drawRect(bx, by, bw, bh, C_DKGREY);

  // Measure bounding box of rotation 0 so the preview piece is centred cleanly.
  int minC = 4, maxC = -1, minR = 4, maxR = -1;
  for (int r = 0; r < 4; r++) {
    for (int c = 0; c < 4; c++) {
      if (!shapeBit(nextType, 0, r, c)) continue;
      if (c < minC) minC = c;
      if (c > maxC) maxC = c;
      if (r < minR) minR = r;
      if (r > maxR) maxR = r;
    }
  }
  const int16_t pw = (maxC - minC + 1) * CELL;
  const int16_t ph = (maxR - minR + 1) * CELL;
  const int16_t x0 = bx + (bw - pw) / 2;
  const int16_t y0 = by + (bh - ph) / 2;
  for (int r = minR; r <= maxR; r++) {
    for (int c = minC; c <= maxC; c++) {
      if (shapeBit(nextType, 0, r, c)) {
        drawBlock(x0 + (c - minC) * CELL, y0 + (r - minR) * CELL, kColors[nextType]);
      }
    }
  }
}

void drawStats() {
  char buf[16];
  snprintf(buf, sizeof(buf), "%-7lu", (unsigned long)score);
  Ui::text(SIDE_X + 4, 102, 2, C_WHITE, C_BLACK, buf);

  snprintf(buf, sizeof(buf), "%-7lu", (unsigned long)best);
  Ui::text(SIDE_X + 4, 140, 2, C_GREY, C_BLACK, buf);

  snprintf(buf, sizeof(buf), "%-5lu", (unsigned long)lines);
  Ui::text(SIDE_X + 4, 178, 2, C_CYAN, C_BLACK, buf);

  snprintf(buf, sizeof(buf), "%-4lu", (unsigned long)level);
  Ui::text(SIDE_X + 4, 214, 2, C_YELLOW, C_BLACK, buf);
}

void spawnPiece(uint32_t now) {
  curType = nextType;
  nextType = takePiece();
  curRot = 0;
  curX = 3;
  curY = -1;
  if (!fits(curType, curRot, curX, curY)) {
    state = OVER;
    gameOverMs = now;
    const bool newBest = bestDirty;
    saveBest();
    renderBoard();
    Serial.printf("Tetris (%s): game over, score %lu, lines %lu\n", difficultyName(difficulty()),
                  (unsigned long)score, (unsigned long)lines);
    char line[24];
    snprintf(line, sizeof(line), newBest ? "NEW BEST %lu" : "SCORE %lu", (unsigned long)score);
    Ui::dialog("GAME OVER", C_RED, line, "PRESS: AGAIN   HOLD: MENU");
    return;
  }
  drawNextBox();
  lastDropMs = now;
}

void addScore(uint32_t pts) {
  score += pts;
  if (score > best) {
    best = score;
    bestDirty = true;
  }
}

void lockPiece(uint32_t now) {
  for (int r = 0; r < 4; r++) {
    for (int c = 0; c < 4; c++) {
      if (!shapeBit(curType, curRot, r, c)) continue;
      const int ny = curY + r, nx = curX + c;
      if (ny >= 0 && ny < ROWS && nx >= 0 && nx < COLS) {
        board[ny][nx] = curType + 1;
      }
    }
  }

  int cleared = 0;
  for (int r = ROWS - 1; r >= 0; r--) {
    bool full = true;
    for (int c = 0; c < COLS; c++) {
      if (board[r][c] == 0) { full = false; break; }
    }
    if (!full) continue;
    cleared++;
    for (int y = r; y > 0; y--) {
      memcpy(board[y], board[y - 1], COLS);
    }
    memset(board[0], 0, COLS);
    r++;  // re-check shifted row
  }

  if (cleared > 0) {
    static const uint16_t kLinePts[5] = {0, 100, 300, 500, 800};
    addScore(kLinePts[min(cleared, 4)] * level);
    lines += cleared;
    level = 1 + lines / 10;
  }

  drawStats();
  spawnPiece(now);
}

void tryRotate() {
  const uint8_t nr = (curRot + 1) & 3;
  static const int8_t kKicks[] = {0, -1, +1, -2, +2};
  for (int8_t dx : kKicks) {
    if (fits(curType, nr, curX + dx, curY)) {
      curRot = nr;
      curX += dx;
      return;
    }
  }
}

void reset() {
  tuning = kTuning[difficulty()];
  gfx->fillScreen(C_BLACK);

  // Playfield border
  gfx->drawRect(BOARD_X - 2, BOARD_Y - 2, COLS * CELL + 4, ROWS * CELL + 4, C_GREY);
  gfx->drawRect(BOARD_X - 1, BOARD_Y - 1, COLS * CELL + 2, ROWS * CELL + 2, C_DKGREY);

  // Static sidebar labels
  Ui::text(SIDE_X + 4,  12, 1, C_GREY, C_BLACK, "NEXT");
  Ui::text(SIDE_X + 4,  90, 1, C_GREY, C_BLACK, "SCORE");
  Ui::text(SIDE_X + 4, 128, 1, C_GREY, C_BLACK, "BEST");
  Ui::text(SIDE_X + 4, 166, 1, C_GREY, C_BLACK, "LINES");
  Ui::text(SIDE_X + 4, 202, 1, C_GREY, C_BLACK, "LEVEL");

  memset(board, 0, sizeof(board));
  memset(shown, 0xFF, sizeof(shown));  // force initial draw
  score = 0;
  lines = 0;
  level = 1;
  best = Storage::getU32(bestKey(BEST_KEY), 0);
  bestDirty = false;
  dasDir = 0;
  state = PLAYING;

  refillBag();
  nextType = takePiece();
  spawnPiece(millis());
  drawStats();
  renderBoard();
}
}  // namespace

void tetrisBegin() { reset(); }

bool tetrisUpdate(uint32_t now) {
  if (Input::actionLongPress()) {
    saveBest();
    return false;
  }

  if (state == OVER) {
    if (now - gameOverMs >= OVER_LOCK_MS && Input::actionClick()) reset();
    return true;
  }

  // Horizontal movement with smooth DAS repeat
  int8_t moveX = 0;
  if (Input::pressed(BTN_LEFT)) {
    moveX = -1;
    dasDir = -1;
    dasNextMs = now + DAS_DELAY_MS;
  } else if (Input::pressed(BTN_RIGHT)) {
    moveX = +1;
    dasDir = +1;
    dasNextMs = now + DAS_DELAY_MS;
  } else if (dasDir != 0) {
    bool still = dasDir < 0 ? Input::held(BTN_LEFT) : Input::held(BTN_RIGHT);
    if (!still) {
      dasDir = 0;
    } else if ((int32_t)(now - dasNextMs) >= 0) {
      moveX = dasDir;
      dasNextMs = now + DAS_RATE_MS;
    }
  }
  if (moveX != 0 && fits(curType, curRot, curX + moveX, curY)) {
    curX += moveX;
  }

  // Rotate on Action press or D-pad UP
  if (Input::pressed(BTN_ACTION) || Input::pressed(BTN_UP)) {
    tryRotate();
  }

  // Gravity / soft drop
  const bool softDrop = Input::held(BTN_DOWN);
  const uint32_t interval = softDrop ? min(SOFT_DROP_MS, dropIntervalMs()) : dropIntervalMs();
  if (now - lastDropMs >= interval) {
    lastDropMs = now;
    if (fits(curType, curRot, curX, curY + 1)) {
      curY++;
      if (softDrop) {
        addScore(1);
        drawStats();
      }
    } else {
      lockPiece(now);
    }
  }

  if (state == PLAYING) renderBoard();
  return true;
}
