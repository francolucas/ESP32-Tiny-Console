#include "hal.h"
#include "games.h"

namespace {
constexpr int16_t HUD_H = 20;
constexpr int COLS = 10;
constexpr int ROWS = 5;                // maximum; the difficulty may use fewer
constexpr int16_t BRICK_H = 10;
constexpr int16_t GAP = 2;
constexpr int16_t PADDLE_H = 6;
constexpr int16_t BALL = 5;
constexpr int16_t HINT_H = 16;
constexpr int16_t PADDLE_STEP = 14;   // px per encoder detent: one knob turn (20 detents) ~ full width
constexpr int16_t PADDLE_SPEED = 10;  // max px per frame the paddle glides toward the knob position
constexpr uint32_t FRAME_MS = 16;     // ~60 fps physics
constexpr float MAX_BOUNCE = 1.05f;   // ~60 degrees from vertical at the paddle edges
const char *const BEST_KEY = "best_brk";

struct Tuning {
  int16_t paddleW;
  float speedStart;   // ball speed, px per frame
  float speedLevelUp; // added each level
  float speedMax;
  int lives;
  int rows;           // brick rows, up to ROWS
};
const Tuning kTuning[DIFFICULTY_COUNT] = {
  {80, 1.6f, 0.15f, 2.8f, 5, 3},  // EASY
  {48, 2.6f, 0.30f, 5.0f, 3, 5},  // NORMAL
  {36, 3.2f, 0.35f, 5.5f, 3, 5},  // HARD
};
const uint16_t kRowColors[ROWS] = {C_RED, C_ORANGE, C_YELLOW, C_GREEN, C_CYAN};

enum State { SERVE, PLAYING, PAUSED, OVER };

int16_t fieldL, fieldR, fieldT, paddleY, brickX0, brickY0, brickW, hintY;
bool bricks[ROWS][COLS];
int bricksLeft;
float bx, by, vx, vy, speed;
int16_t ballDrawnX = -1, ballDrawnY = -1;  // -1 = not on screen
int16_t paddleX, paddleTarget, paddleDrawnX = -1;
uint32_t score, best, lastFrameMs;
int lives, level;
State state;
Tuning tuning;
int rows;
int16_t paddleW;

int16_t brickLeft(int c) { return brickX0 + c * (brickW + GAP); }
int16_t brickTop(int r) { return brickY0 + r * (BRICK_H + GAP); }

void drawBrick(int r, int c, uint16_t color) {
  gfx->fillRect(brickLeft(c), brickTop(r), brickW, BRICK_H, color);
}

void drawHud() {
  gfx->fillRect(0, 0, gfx->width(), HUD_H, C_BLACK);
  char buf[24];
  snprintf(buf, sizeof(buf), "SCORE %lu", (unsigned long)score);
  Ui::text(TFT_CORNER_INSET + 4, 3, 2, C_WHITE, C_BLACK, buf);
  snprintf(buf, sizeof(buf), "LV%d  x%d", level, lives);
  Ui::text(gfx->width() - TFT_CORNER_INSET - 4 - Ui::textWidth(buf, 2), 3, 2, C_GREY, C_BLACK, buf);
}

void showHint(const char *text) {
  gfx->fillRect(fieldL, hintY, fieldR - fieldL, HINT_H, C_BLACK);
  Ui::textCentered(hintY, 2, C_YELLOW, C_BLACK, text);
}

void clearHint() {
  gfx->fillRect(fieldL, hintY, fieldR - fieldL, HINT_H, C_BLACK);
  if (ballDrawnX >= 0 && ballDrawnY + BALL > hintY && ballDrawnY < hintY + HINT_H) ballDrawnX = -1;  // ball was wiped too
}

void drawPaddle() {
  if (paddleDrawnX == paddleX) return;
  const int16_t dx = paddleX - paddleDrawnX;
  if (paddleDrawnX < 0 || abs(dx) >= paddleW) {
    if (paddleDrawnX >= 0) gfx->fillRect(paddleDrawnX, paddleY, paddleW, PADDLE_H, C_BLACK);
    gfx->fillRect(paddleX, paddleY, paddleW, PADDLE_H, C_CYAN);
  } else if (dx > 0) {  // only repaint the strips that changed
    gfx->fillRect(paddleDrawnX, paddleY, dx, PADDLE_H, C_BLACK);
    gfx->fillRect(paddleDrawnX + paddleW, paddleY, dx, PADDLE_H, C_CYAN);
  } else {
    gfx->fillRect(paddleX + paddleW, paddleY, -dx, PADDLE_H, C_BLACK);
    gfx->fillRect(paddleX, paddleY, -dx, PADDLE_H, C_CYAN);
  }
  paddleDrawnX = paddleX;
}

void eraseBall() {
  if (ballDrawnX < 0) return;
  gfx->fillRect(ballDrawnX, ballDrawnY, BALL, BALL, C_BLACK);
  if (ballDrawnY + BALL > paddleY && ballDrawnY < paddleY + PADDLE_H) {
    paddleDrawnX = -1;  // the erase may have clipped the paddle
    drawPaddle();
  }
  ballDrawnX = -1;
}

void drawBall() {
  const int16_t ix = (int16_t)bx, iy = (int16_t)by;
  if (ix == ballDrawnX && iy == ballDrawnY) return;
  eraseBall();
  if (iy >= gfx->height()) return;
  gfx->fillRect(ix, iy, BALL, BALL, C_WHITE);
  ballDrawnX = ix;
  ballDrawnY = iy;
}

void buildBricks() {
  for (int r = 0; r < rows; r++) {
    for (int c = 0; c < COLS; c++) {
      bricks[r][c] = true;
      drawBrick(r, c, kRowColors[r]);
    }
  }
  bricksLeft = rows * COLS;
}

void placeBallOnPaddle() {
  bx = paddleX + (paddleW - BALL) / 2.0f;
  by = paddleY - BALL - 1;
}

void serve(const char *hint) {
  state = SERVE;
  placeBallOnPaddle();
  showHint(hint);
}

void launch() {
  const float a = random(-50, 51) / 100.0f;  // up to ~30 degrees either side
  vx = speed * sinf(a);
  vy = -speed * cosf(a);
  state = PLAYING;
  clearHint();
}

void gameOver() {
  state = OVER;
  eraseBall();
  const bool newBest = score > best;
  if (newBest) {
    best = score;
    Storage::putU32(bestKey(BEST_KEY), best);
  }
  Serial.printf("Breakout (%s): game over, score %lu, level %d\n", difficultyName(difficulty()),
                (unsigned long)score, level);
  char line[24];
  snprintf(line, sizeof(line), newBest ? "NEW BEST %lu" : "SCORE %lu", (unsigned long)score);
  Ui::dialog("GAME OVER", C_RED, line, "CLICK: AGAIN   HOLD: MENU");
}

void loseLife() {
  lives--;
  eraseBall();
  drawHud();
  if (lives <= 0) gameOver();
  else serve("CLICK TO LAUNCH");
}

void nextLevel() {
  level++;
  speed = min(tuning.speedMax, speed + tuning.speedLevelUp);
  eraseBall();
  buildBricks();
  drawHud();
  char hint[24];
  snprintf(hint, sizeof(hint), "LEVEL %d - CLICK", level);
  serve(hint);
}

// Returns true if the ball hit a brick during this sub-step; (px, py) is where it was before.
bool hitBrick(float px, float py) {
  if (by > brickTop(rows)) return false;
  for (int r = 0; r < rows; r++) {
    for (int c = 0; c < COLS; c++) {
      if (!bricks[r][c]) continue;
      const int16_t x = brickLeft(c), y = brickTop(r);
      if (bx + BALL <= x || bx >= x + brickW || by + BALL <= y || by >= y + BRICK_H) continue;

      // Already overlapping horizontally before the move -> came in from above/below.
      const bool fromAboveOrBelow = px + BALL > x && px < x + brickW;
      if (fromAboveOrBelow) vy = -vy;
      else vx = -vx;

      bricks[r][c] = false;
      bricksLeft--;
      drawBrick(r, c, C_BLACK);
      score += (rows - r) * 10;  // top rows are worth more
      drawHud();
      return true;
    }
  }
  return false;
}

void physicsFrame() {
  const int sub = (int)ceilf(speed / 2.0f);  // small sub-steps so the ball can't tunnel through bricks
  for (int s = 0; s < sub; s++) {
    const float px = bx, py = by;
    bx += vx / sub;
    by += vy / sub;

    if (bx < fieldL) { bx = fieldL; vx = fabsf(vx); }
    if (bx + BALL > fieldR) { bx = fieldR - BALL; vx = -fabsf(vx); }
    if (by < fieldT) { by = fieldT; vy = fabsf(vy); }

    if (vy > 0 && py + BALL <= paddleY + 0.01f && by + BALL >= paddleY &&
        bx + BALL > paddleX && bx < paddleX + paddleW) {
      // Bounce angle depends on where the ball hits the paddle.
      float hit = ((bx + BALL / 2.0f) - (paddleX + paddleW / 2.0f)) / (paddleW / 2.0f);
      hit = constrain(hit, -1.0f, 1.0f);
      vx = speed * sinf(hit * MAX_BOUNCE);
      vy = -speed * cosf(hit * MAX_BOUNCE);
      by = paddleY - BALL;
    }

    if (hitBrick(px, py)) {
      bx = px;  // step back out of the brick so it can't hit two at once
      by = py;
      if (bricksLeft == 0) { nextLevel(); return; }
    }

    if (by > gfx->height()) { loseLife(); return; }
  }
}

void movePaddle() {
  const int16_t dx = constrain(paddleTarget - paddleX, -PADDLE_SPEED, PADDLE_SPEED);
  paddleX += dx;
}

void reset() {
  const int16_t w = gfx->width(), h = gfx->height();
  tuning = kTuning[difficulty()];
  rows = tuning.rows;
  paddleW = tuning.paddleW;
  fieldL = 4;
  fieldR = w - 4;
  fieldT = HUD_H + 1;
  paddleY = h - 18;
  brickW = (fieldR - fieldL - (COLS - 1) * GAP) / COLS;
  brickX0 = fieldL + (fieldR - fieldL - (COLS * brickW + (COLS - 1) * GAP)) / 2;
  brickY0 = fieldT + 20;
  hintY = brickTop(rows) + 40;

  gfx->fillScreen(C_BLACK);
  gfx->drawFastHLine(0, HUD_H, w, C_DKGREY);
  gfx->drawFastVLine(fieldL - 1, HUD_H, h - HUD_H, C_DKGREY);
  gfx->drawFastVLine(fieldR, HUD_H, h - HUD_H, C_DKGREY);

  score = 0;
  lives = tuning.lives;
  level = 1;
  speed = tuning.speedStart;
  best = Storage::getU32(bestKey(BEST_KEY), 0);
  paddleX = paddleTarget = (fieldL + fieldR - paddleW) / 2;
  paddleDrawnX = -1;
  ballDrawnX = -1;

  buildBricks();
  drawHud();
  drawPaddle();
  serve("CLICK TO LAUNCH");
  drawBall();
  lastFrameMs = millis();
}
}  // namespace

void breakoutBegin() { reset(); }

bool breakoutUpdate(uint32_t now) {
  if (Input::encLongPress()) return false;

  if (state == OVER) {
    if (Input::encClick()) reset();
    return true;
  }

  if (state != PAUSED) {
    paddleTarget = constrain(paddleTarget + Input::encDelta() * PADDLE_STEP, fieldL, fieldR - paddleW);
  }

  if (Input::encClick()) {
    if (state == SERVE) {
      launch();
    } else if (state == PLAYING) {
      state = PAUSED;
      showHint("PAUSED");
    } else {
      state = PLAYING;
      clearHint();
      lastFrameMs = now;
    }
  }
  if (state == PAUSED) return true;

  int frames = 0;
  while (now - lastFrameMs >= FRAME_MS && frames < 3) {
    lastFrameMs += FRAME_MS;
    frames++;
    movePaddle();
    if (state == SERVE) placeBallOnPaddle();
    else physicsFrame();
    if (state == OVER) return true;
  }
  if (now - lastFrameMs > 100) lastFrameMs = now;  // don't try to catch up after a long stall

  if (frames) {
    drawPaddle();
    drawBall();
  }
  return true;
}
