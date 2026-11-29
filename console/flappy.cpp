#include "hal.h"
#include "games.h"
#include <math.h>

namespace {
constexpr int16_t HUD_H       = 20;
constexpr int16_t GROUND_H    = 14;
constexpr int16_t BIRD_X      = 68;
constexpr int16_t BIRD_W      = 14;
constexpr int16_t BIRD_H      = 10;
constexpr int16_t PIPE_W      = 24;
constexpr int16_t CAP_W       = 28;
constexpr int16_t CAP_H       = 8;
constexpr int16_t CAP_PAD     = (CAP_W - PIPE_W) / 2;
constexpr int     MAX_PIPES   = 4;
constexpr int16_t NO_DRAW     = -32000;
constexpr uint32_t FRAME_MS   = 16;   // ~60 fps physics
constexpr uint32_t OVER_LOCK_MS = 450; // prevent frantic mid-crash flaps from dismissing game over
constexpr float   MAX_FALL_VY = 5.5f;
const char *const BEST_KEY    = "best_flappy";

struct Tuning {
  int16_t gapH;
  float gravity;
  float flapVy;
  float pipeSpeed;
  int16_t pipeSpacing;
};
const Tuning kTuning[DIFFICULTY_COUNT] = {
  {82, 0.16f, -3.3f, 1.6f, 132},  // EASY
  {64, 0.22f, -3.9f, 2.1f, 114},  // NORMAL
  {52, 0.26f, -4.2f, 2.6f, 104},  // HARD
};

enum State { READY, PLAYING, PAUSED, OVER };

struct Pipe {
  bool active;
  bool scored;
  float x;
  int16_t drawnX;
  int16_t gapY;  // top Y of the opening
};

int16_t fieldT, groundY;
Pipe pipes[MAX_PIPES];
int16_t lastGapY;
float birdY, birdVy;
int16_t birdDrawnY;
bool birdDrawnWingUp;
uint32_t score, best, lastFrameMs, gameOverMs;
State state;
Tuning tuning;

void fillClamped(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
  if (w <= 0 || h <= 0) return;
  const int16_t x0 = max<int16_t>(0, x);
  const int16_t x1 = min<int16_t>(gfx->width(), x + w);
  if (x1 > x0) gfx->fillRect(x0, y, x1 - x0, h, color);
}

void slideRect(int16_t oldX, int16_t newX, int16_t y, int16_t w, int16_t h, uint16_t color) {
  if (oldX == newX || h <= 0) return;
  if (newX == NO_DRAW) {
    if (oldX != NO_DRAW) fillClamped(oldX, y, w, h, C_BLACK);
    return;
  }
  if (oldX == NO_DRAW || abs(newX - oldX) >= w) {
    if (oldX != NO_DRAW) fillClamped(oldX, y, w, h, C_BLACK);
    fillClamped(newX, y, w, h, color);
  } else if (newX < oldX) {
    const int16_t dx = oldX - newX;
    fillClamped(newX, y, dx, h, color);
    fillClamped(newX + w, y, dx, h, C_BLACK);
  } else {
    const int16_t dx = newX - oldX;
    fillClamped(oldX, y, dx, h, C_BLACK);
    fillClamped(oldX + w, y, dx, h, color);
  }
}

void drawPipe(Pipe &p, int16_t newX) {
  const int16_t oldX = p.drawnX;
  if (oldX == newX) return;

  const int16_t topCapY   = p.gapY - CAP_H;
  const int16_t topShaftH = topCapY - fieldT;
  const int16_t botCapY   = p.gapY + tuning.gapH;
  const int16_t botShaftY = botCapY + CAP_H;
  const int16_t botShaftH = groundY - botShaftY;

  const int16_t oldShaftX = oldX == NO_DRAW ? NO_DRAW : (int16_t)(oldX + CAP_PAD);
  const int16_t newShaftX = newX == NO_DRAW ? NO_DRAW : (int16_t)(newX + CAP_PAD);

  slideRect(oldShaftX, newShaftX, fieldT, PIPE_W, topShaftH, C_DKGREEN);
  slideRect(oldX, newX, topCapY, CAP_W, CAP_H, C_GREEN);
  slideRect(oldX, newX, botCapY, CAP_W, CAP_H, C_GREEN);
  slideRect(oldShaftX, newShaftX, botShaftY, PIPE_W, botShaftH, C_DKGREEN);
  p.drawnX = newX;
}

void eraseBird() {
  if (birdDrawnY == NO_DRAW) return;
  gfx->fillRect(BIRD_X, birdDrawnY, BIRD_W, BIRD_H, C_BLACK);
  birdDrawnY = NO_DRAW;
}

void drawBird() {
  const int16_t iy = constrain((int16_t)lroundf(birdY), fieldT, groundY - BIRD_H);
  const bool wingUp = birdVy > 0.6f;
  if (iy == birdDrawnY && wingUp == birdDrawnWingUp) return;

  eraseBird();
  // Body (11x10 with clipped corners)
  gfx->fillRect(BIRD_X + 1, iy, 9, BIRD_H, C_YELLOW);
  gfx->fillRect(BIRD_X, iy + 1, 11, BIRD_H - 2, C_YELLOW);
  // Beak
  gfx->fillRect(BIRD_X + 11, iy + 4, 3, 3, C_ORANGE);
  // Eye
  gfx->fillRect(BIRD_X + 7, iy + 2, 3, 3, C_WHITE);
  gfx->drawPixel(BIRD_X + 9, iy + 3, C_BLACK);
  // Wing
  gfx->fillRect(BIRD_X + 2, wingUp ? iy + 2 : iy + 5, 4, 3, C_ORANGE);

  birdDrawnY = iy;
  birdDrawnWingUp = wingUp;
}

void drawHud(const char *status = nullptr) {
  gfx->fillRect(0, 0, gfx->width(), HUD_H, C_BLACK);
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

void drawGround() {
  const int16_t w = gfx->width();
  gfx->fillRect(0, groundY, w, 3, C_GREEN);
  gfx->fillRect(0, groundY + 3, w, GROUND_H - 3, C_DKGREY);
}

void spawnPipe(Pipe &p, float startX) {
  const int16_t minGapY = fieldT + CAP_H + 14;
  const int16_t maxGapY = groundY - CAP_H - 14 - tuning.gapH;
  // Keep each opening reachable from the previous pipe.
  const int16_t lo = max<int16_t>(minGapY, lastGapY - 65);
  const int16_t hi = min<int16_t>(maxGapY, lastGapY + 65);
  p.active = true;
  p.scored = false;
  p.x = startX;
  p.drawnX = NO_DRAW;
  p.gapY = (lo < hi) ? random(lo, hi + 1) : (minGapY + maxGapY) / 2;
  lastGapY = p.gapY;
}

void flap() {
  birdVy = tuning.flapVy;
}

void gameOver(uint32_t now) {
  state = OVER;
  gameOverMs = now;
  const bool newBest = score > best;
  if (newBest) {
    best = score;
    Storage::putU32(bestKey(BEST_KEY), best);
  }
  Serial.printf("Flappy (%s): game over, score %lu\n", difficultyName(difficulty()), (unsigned long)score);
  char line[24];
  snprintf(line, sizeof(line), newBest ? "NEW BEST %lu" : "SCORE %lu", (unsigned long)score);
  Ui::dialog("GAME OVER", C_RED, line, "PRESS: AGAIN   HOLD: MENU");
}

bool hitPipe(const Pipe &p) {
  if (!p.active) return false;
  // Slightly inset bird hitbox (1 px) so grazing a corner feels fair.
  const int16_t bx0 = BIRD_X + 1, bx1 = BIRD_X + BIRD_W - 2;
  const int16_t by0 = (int16_t)lroundf(birdY) + 1, by1 = by0 + BIRD_H - 2;
  const int16_t px0 = (int16_t)lroundf(p.x) + CAP_PAD;
  const int16_t px1 = px0 + PIPE_W;
  if (bx1 <= px0 || bx0 >= px1) return false;
  return by0 < p.gapY || by1 > p.gapY + tuning.gapH;
}

void physicsFrame(uint32_t now) {
  birdVy = min(MAX_FALL_VY, birdVy + tuning.gravity);
  birdY += birdVy;

  if (birdY < fieldT) {
    birdY = fieldT;
    birdVy = 0.0f;
  }
  if (birdY + BIRD_H >= groundY) {
    birdY = groundY - BIRD_H;
    drawBird();
    gameOver(now);
    return;
  }

  float rightmostX = -1000.0f;
  for (Pipe &p : pipes) {
    if (!p.active) continue;
    p.x -= tuning.pipeSpeed;
    if (!p.scored && p.x + CAP_W < BIRD_X) {
      p.scored = true;
      score++;
      drawHud();
    }
    if (p.x + CAP_W < 0) {
      drawPipe(p, NO_DRAW);
      p.active = false;
      continue;
    }
    if (p.x > rightmostX) rightmostX = p.x;
  }

  // Keep a steady stream of pipes entering from the right edge.
  if (rightmostX <= gfx->width() - tuning.pipeSpacing) {
    for (Pipe &p : pipes) {
      if (!p.active) {
        spawnPipe(p, gfx->width() + 2);
        break;
      }
    }
  }

  for (Pipe &p : pipes) {
    if (p.active) drawPipe(p, (int16_t)lroundf(p.x));
  }
  drawBird();

  for (const Pipe &p : pipes) {
    if (hitPipe(p)) {
      gameOver(now);
      return;
    }
  }
}

void reset() {
  const int16_t w = gfx->width(), h = gfx->height();
  tuning = kTuning[difficulty()];
  fieldT = HUD_H + 1;
  groundY = h - GROUND_H;

  gfx->fillScreen(C_BLACK);
  gfx->drawFastHLine(0, HUD_H, w, C_DKGREY);
  drawGround();

  for (Pipe &p : pipes) {
    p.active = false;
    p.drawnX = NO_DRAW;
  }
  lastGapY = fieldT + (groundY - fieldT - tuning.gapH) / 2;
  spawnPipe(pipes[0], w + 24);

  score = 0;
  best = Storage::getU32(bestKey(BEST_KEY), 0);
  birdY = fieldT + (groundY - fieldT - BIRD_H) / 2;
  birdVy = 0.0f;
  birdDrawnY = NO_DRAW;
  birdDrawnWingUp = false;
  state = READY;

  drawBird();
  drawHud("PRESS TO FLAP");
  lastFrameMs = millis();
}
}  // namespace

void flappyBegin() { reset(); }

bool flappyUpdate(uint32_t now) {
  if (Input::actionLongPress()) return false;

  if (state == OVER) {
    if (now - gameOverMs >= OVER_LOCK_MS && (Input::actionClick() || Input::pressed(BTN_UP))) {
      reset();
    }
    return true;
  }

  const bool flapPressed = Input::pressed(BTN_ACTION) || Input::pressed(BTN_UP);

  if (state == READY) {
    if (flapPressed) {
      state = PLAYING;
      flap();
      lastFrameMs = now;
      drawHud();
    }
    return true;
  }

  if (Input::pressed(BTN_DOWN)) {
    state = state == PAUSED ? PLAYING : PAUSED;
    drawHud(state == PAUSED ? "PAUSED" : nullptr);
    lastFrameMs = now;
    return true;
  }
  if (state == PAUSED) return true;

  if (flapPressed) flap();

  int frames = 0;
  while (now - lastFrameMs >= FRAME_MS && frames < 3) {
    lastFrameMs += FRAME_MS;
    frames++;
    physicsFrame(now);
    if (state == OVER) return true;
  }
  if (now - lastFrameMs > 100) lastFrameMs = now;  // don't try to catch up after a long stall
  return true;
}
