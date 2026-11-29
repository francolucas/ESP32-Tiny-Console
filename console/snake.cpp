#include "hal.h"
#include "games.h"

namespace {
constexpr int16_t CELL = 10;
constexpr int16_t HUD_H = 20;
constexpr int MAX_CELLS = 32 * 32;
const char *const BEST_KEY = "best_snake";

struct Tuning {
  uint32_t stepMsStart;  // time per step at the start
  uint32_t stepMsMin;    // fastest it gets
  uint32_t stepMsDecrease;  // per food eaten
  bool wrapWalls;        // true: leaving one side comes back on the other
};
const Tuning kTuning[DIFFICULTY_COUNT] = {
  {300, 180, 3, true},    // EASY
  {150, 60, 4, false},    // NORMAL
  {110, 45, 5, false},    // HARD
};

constexpr uint16_t COL_HEAD = C_GREEN;
constexpr uint16_t COL_BODY = C_DKGREEN;
constexpr uint16_t COL_FOOD = C_RED;

enum State { READY, PLAYING, PAUSED, OVER };

int16_t cols, rows, originX, originY;
uint16_t body[MAX_CELLS];      // ring buffer of cell indices, head at body[headPos]
bool occupied[MAX_CELLS];
int headPos, length;
int16_t food;
int8_t dirX, dirY;
int8_t queue[2][2];            // buffered turns, so quick taps aren't lost between steps
int queueLen;
uint32_t score, best, stepMs, lastStepMs;
State state;
Tuning tuning;

void drawCell(int cell, uint16_t color) {
  const int16_t x = originX + (cell % cols) * CELL, y = originY + (cell / cols) * CELL;
  if (color == C_BLACK) gfx->fillRect(x, y, CELL, CELL, C_BLACK);
  else gfx->fillRect(x + 1, y + 1, CELL - 2, CELL - 2, color);
}

void drawFood() {
  const int16_t x = originX + (food % cols) * CELL, y = originY + (food / cols) * CELL;
  gfx->fillCircle(x + CELL / 2, y + CELL / 2, CELL / 2 - 2, COL_FOOD);
}

void drawHud(const char *status = nullptr) {
  gfx->fillRect(0, 0, gfx->width(), HUD_H - 1, C_BLACK);
  if (status) {
    Ui::textCentered(3, 2, C_YELLOW, C_BLACK, status);
    return;
  }
  char buf[24];
  snprintf(buf, sizeof(buf), "SCORE %lu", (unsigned long)score);
  Ui::text(TFT_CORNER_INSET + 4, 3, 2, C_WHITE, C_BLACK, buf);
  snprintf(buf, sizeof(buf), "BEST %lu", (unsigned long)best);
  Ui::text(gfx->width() - TFT_CORNER_INSET - 4 - Ui::textWidth(buf, 2), 3, 2, C_GREY, C_BLACK, buf);
}

void placeFood() {
  int freeCells = cols * rows - length;
  if (freeCells <= 0) { food = -1; return; }
  int n = random(freeCells);
  for (int c = 0; c < cols * rows; c++) {
    if (occupied[c]) continue;
    if (n-- == 0) { food = c; break; }
  }
  drawFood();
}

void reset() {
  cols = (gfx->width() - 2 * TFT_CORNER_INSET) / CELL;
  rows = (gfx->height() - HUD_H - 6) / CELL;
  originX = (gfx->width() - cols * CELL) / 2;
  originY = HUD_H + 2;

  tuning = kTuning[difficulty()];
  gfx->fillScreen(C_BLACK);
  // Open (wrap-around) walls are drawn in green so they look different from deadly ones.
  gfx->drawRect(originX - 1, originY - 1, cols * CELL + 2, rows * CELL + 2, tuning.wrapWalls ? C_DKGREEN : C_DKGREY);

  memset(occupied, 0, sizeof(occupied));
  length = 3;
  headPos = length - 1;
  const int16_t startX = cols / 2 - 2, startY = rows / 2;
  for (int i = 0; i < length; i++) {
    body[i] = startY * cols + startX + i;
    occupied[body[i]] = true;
    drawCell(body[i], i == length - 1 ? COL_HEAD : COL_BODY);
  }
  dirX = 1;
  dirY = 0;
  queueLen = 0;
  score = 0;
  best = Storage::getU32(bestKey(BEST_KEY), 0);
  stepMs = tuning.stepMsStart;
  placeFood();
  state = READY;
  drawHud("D-PAD TO START");
}

void queueTurn(int8_t dx, int8_t dy) {
  int8_t lastX = queueLen ? queue[queueLen - 1][0] : dirX;
  int8_t lastY = queueLen ? queue[queueLen - 1][1] : dirY;
  if ((dx == lastX && dy == lastY) || (dx == -lastX && dy == -lastY)) return;  // no-op or reversal
  if (queueLen < 2) {
    queue[queueLen][0] = dx;
    queue[queueLen][1] = dy;
    queueLen++;
  }
}

void gameOver(bool won) {
  state = OVER;
  bool newBest = score > best;
  if (newBest) {
    best = score;
    Storage::putU32(bestKey(BEST_KEY), best);
  }
  Serial.printf("Snake (%s): %s, score %lu\n", difficultyName(difficulty()), won ? "won" : "game over",
                (unsigned long)score);
  char line[24];
  snprintf(line, sizeof(line), newBest ? "NEW BEST %lu" : "SCORE %lu", (unsigned long)score);
  Ui::dialog(won ? "YOU WIN" : "GAME OVER", won ? C_GREEN : C_RED, line, "PRESS: AGAIN   HOLD: MENU");
}

void step() {
  if (queueLen) {
    dirX = queue[0][0];
    dirY = queue[0][1];
    queue[0][0] = queue[1][0];
    queue[0][1] = queue[1][1];
    queueLen--;
  }

  const int head = body[headPos];
  int16_t nx = head % cols + dirX, ny = head / cols + dirY;
  if (tuning.wrapWalls) {
    nx = (nx + cols) % cols;
    ny = (ny + rows) % rows;
  } else if (nx < 0 || nx >= cols || ny < 0 || ny >= rows) {
    gameOver(false);
    return;
  }

  const int next = ny * cols + nx;
  const bool eating = next == food;
  if (!eating) {
    // The tail moves away this step, so the snake may move into the cell it frees.
    const int tail = body[(headPos - length + 1 + MAX_CELLS) % MAX_CELLS];
    occupied[tail] = false;
    drawCell(tail, C_BLACK);
  }
  if (occupied[next]) { gameOver(false); return; }

  drawCell(head, COL_BODY);
  headPos = (headPos + 1) % MAX_CELLS;
  body[headPos] = next;
  occupied[next] = true;
  drawCell(next, COL_HEAD);

  if (eating) {
    length++;
    score++;
    stepMs = max(tuning.stepMsMin, stepMs - tuning.stepMsDecrease);
    drawHud();
    placeFood();
    if (food < 0) gameOver(true);
  }
}
}  // namespace

void snakeBegin() { reset(); }

bool snakeUpdate(uint32_t now) {
  if (Input::actionLongPress()) return false;

  if (state == OVER) {
    if (Input::actionClick()) reset();
    return true;
  }

  if (state != PAUSED) {
    if (Input::pressed(BTN_UP)) queueTurn(0, -1);
    if (Input::pressed(BTN_DOWN)) queueTurn(0, 1);
    if (Input::pressed(BTN_LEFT)) queueTurn(-1, 0);
    if (Input::pressed(BTN_RIGHT)) queueTurn(1, 0);
  }

  if (state == READY) {
    if (queueLen || Input::anyDpadPressed()) {
      state = PLAYING;
      lastStepMs = now;
      drawHud();
    }
    return true;
  }

  if (Input::actionClick()) {
    state = state == PAUSED ? PLAYING : PAUSED;
    drawHud(state == PAUSED ? "PAUSED" : nullptr);
    lastStepMs = now;
  }

  if (state == PLAYING && now - lastStepMs >= stepMs) {
    lastStepMs = now;
    step();
  }
  return true;
}
