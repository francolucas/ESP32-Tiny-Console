#include "hal.h"
#include "games.h"

namespace {
constexpr int16_t  HUD_H         = 19;
constexpr int16_t  FIELD_T       = 20;
constexpr int16_t  GROUND_Y      = 233;
constexpr int16_t  PLAYER_Y      = 216;
constexpr int16_t  PLAYER_W      = 18;
constexpr int16_t  PLAYER_H      = 10;
constexpr int16_t  PLAYER_SPEED  = 3;

constexpr int      ALIEN_ROWS    = 4;
constexpr int      ALIEN_COLS    = 8;
constexpr int16_t  ALIEN_W       = 14;
constexpr int16_t  ALIEN_H       = 10;
constexpr int16_t  ALIEN_STEP_X  = 24;
constexpr int16_t  ALIEN_STEP_Y  = 18;
constexpr int16_t  ALIEN_DROP    = 10;

constexpr int      SHIELD_COUNT  = 3;
constexpr int      SHIELD_COLS   = 6;
constexpr int      SHIELD_ROWS   = 3;
constexpr int16_t  SHIELD_CELL   = 4;
constexpr int16_t  SHIELD_Y      = 192;

constexpr int      MAX_SHOTS     = 2;
constexpr int      MAX_BOMBS     = 5;
constexpr int16_t  SHOT_W        = 2;
constexpr int16_t  SHOT_H        = 7;
constexpr int16_t  UFO_Y         = 25;
constexpr int16_t  UFO_W         = 22;
constexpr int16_t  UFO_H         = 9;

constexpr uint32_t FRAME_MS      = 16;   // ~60 fps
constexpr uint32_t FIRE_COOL_MS  = 220;
constexpr uint32_t OVER_LOCK_MS  = 450;
const char *const  BEST_KEY      = "best_inv";

constexpr uint16_t C_MAGENTA     = 0xF81F;

// 7x5 pixel bitmaps (rendered at 2x = 14x10 px) for 3 alien types x 2 march frames.
constexpr uint8_t kAlienSprites[3][2][5] = {
  // Type 0: Squid (top row, 30 pts)
  {
    {0x18, 0x3C, 0x7E, 0x5A, 0x24},
    {0x18, 0x3C, 0x7E, 0x5A, 0x42},
  },
  // Type 1: Crab (middle rows, 20 pts)
  {
    {0x24, 0x7E, 0x5A, 0x7E, 0x42},
    {0x42, 0x7E, 0x5A, 0x7E, 0x24},
  },
  // Type 2: Octopus (bottom row, 10 pts)
  {
    {0x3C, 0x7E, 0x5A, 0x3C, 0x5A},
    {0x3C, 0x7E, 0x5A, 0x3C, 0x24},
  },
};
constexpr uint16_t kRowColors[ALIEN_ROWS] = {C_MAGENTA, C_CYAN, C_CYAN, C_GREEN};
constexpr uint8_t  kRowTypes[ALIEN_ROWS]  = {0, 1, 1, 2};
constexpr uint16_t kRowPts[ALIEN_ROWS]    = {30, 20, 20, 10};

struct Tuning {
  uint32_t stepMsBase;
  uint32_t stepMsMin;
  uint32_t bombIntervalMs;
  float    bombSpeed;
  uint8_t  maxShots;
  uint8_t  lives;
};
const Tuning kTuning[DIFFICULTY_COUNT] = {
  {560, 110, 1150, 2.0f, 2, 5},  // EASY
  {430,  75,  780, 2.6f, 2, 3},  // NORMAL
  {320,  55,  520, 3.2f, 1, 3},  // HARD
};

enum State : uint8_t { PLAYING, PAUSED, OVER };

struct Bullet {
  bool active;
  float x, y;
  int16_t drawnX, drawnY;
};

bool alive[ALIEN_ROWS][ALIEN_COLS];
int aliensLeft;
int16_t formX, formY;
int8_t formDir;
uint8_t animFrame;
uint32_t lastStepMs;

bool shields[SHIELD_COUNT][SHIELD_ROWS][SHIELD_COLS];
int16_t shieldX[SHIELD_COUNT];

int16_t playerX, playerDrawnX;
Bullet shots[MAX_SHOTS];
Bullet bombs[MAX_BOMBS];
uint32_t lastFireMs, lastBombMs;

bool ufoActive;
float ufoX;
int16_t ufoDrawnX;
int8_t ufoDir;
uint32_t nextUfoMs;

uint32_t score, best, lastFrameMs, gameOverMs;
int lives, wave;
bool bestDirty;
State state;
Tuning tuning;

void saveBest() {
  if (!bestDirty) return;
  Storage::putU32(bestKey(BEST_KEY), best);
  bestDirty = false;
}

void addScore(uint32_t pts) {
  score += pts;
  if (score > best) {
    best = score;
    bestDirty = true;
  }
}

void drawHud(const char *status = nullptr) {
  gfx->fillRect(0, 0, gfx->width(), HUD_H, C_BLACK);
  if (status) {
    Ui::textCentered(2, 2, C_YELLOW, C_BLACK, status);
    return;
  }
  char buf[24];
  snprintf(buf, sizeof(buf), "SCORE %lu", (unsigned long)score);
  Ui::text(TFT_CORNER_INSET + 4, 2, 2, C_WHITE, C_BLACK, buf);

  snprintf(buf, sizeof(buf), "W%d", wave);
  const int16_t wW = Ui::textWidth(buf, 2);
  const int16_t rightX = gfx->width() - TFT_CORNER_INSET - 4;
  Ui::text(rightX - wW, 2, 2, C_GREY, C_BLACK, buf);
  for (int i = 0; i < min(lives, 5); i++) {
    const int16_t lx = rightX - wW - 14 - i * 13;
    gfx->fillRect(lx, 9, 10, 4, C_GREEN);
    gfx->fillRect(lx + 4, 6, 2, 3, C_GREEN);
  }
}

void drawAlien(int r, int c, uint16_t color) {
  const int16_t ax = formX + c * ALIEN_STEP_X;
  const int16_t ay = formY + r * ALIEN_STEP_Y;
  if (color == C_BLACK) {
    gfx->fillRect(ax, ay, ALIEN_W, ALIEN_H, C_BLACK);
    return;
  }
  const uint8_t *rows = kAlienSprites[kRowTypes[r]][animFrame & 1];
  for (int y = 0; y < 5; y++) {
    for (int x = 0; x < 7; x++) {
      const bool on = (rows[y] & (0x40u >> x)) != 0;
      gfx->fillRect(ax + x * 2, ay + y * 2, 2, 2, on ? color : C_BLACK);
    }
  }
}

void eraseAllAliens() {
  for (int r = 0; r < ALIEN_ROWS; r++) {
    for (int c = 0; c < ALIEN_COLS; c++) {
      if (alive[r][c]) drawAlien(r, c, C_BLACK);
    }
  }
}

void drawAllAliens() {
  for (int r = 0; r < ALIEN_ROWS; r++) {
    for (int c = 0; c < ALIEN_COLS; c++) {
      if (alive[r][c]) drawAlien(r, c, kRowColors[r]);
    }
  }
}

void drawShieldCell(int s, int r, int c) {
  const int16_t x = shieldX[s] + c * SHIELD_CELL;
  const int16_t y = SHIELD_Y + r * SHIELD_CELL;
  gfx->fillRect(x, y, SHIELD_CELL, SHIELD_CELL, shields[s][r][c] ? C_DKGREEN : C_BLACK);
}

void buildShields() {
  const int16_t sw = SHIELD_COLS * SHIELD_CELL;
  const int16_t spacing = gfx->width() / (SHIELD_COUNT + 1);
  for (int s = 0; s < SHIELD_COUNT; s++) {
    shieldX[s] = spacing * (s + 1) - sw / 2;
    for (int r = 0; r < SHIELD_ROWS; r++) {
      for (int c = 0; c < SHIELD_COLS; c++) {
        // Classic arch notch at bottom centre & bevelled top corners.
        bool solid = true;
        if (r == 0 && (c == 0 || c == SHIELD_COLS - 1)) solid = false;
        if (r == SHIELD_ROWS - 1 && (c == 2 || c == 3)) solid = false;
        shields[s][r][c] = solid;
        drawShieldCell(s, r, c);
      }
    }
  }
}

void drawPlayer() {
  if (playerDrawnX == playerX) return;
  if (playerDrawnX >= 0) {
    gfx->fillRect(playerDrawnX, PLAYER_Y, PLAYER_W, PLAYER_H, C_BLACK);
  }
  // Classic laser cannon silhouette
  gfx->fillRect(playerX, PLAYER_Y + 5, PLAYER_W, 5, C_GREEN);
  gfx->fillRect(playerX + 3, PLAYER_Y + 3, PLAYER_W - 6, 3, C_GREEN);
  gfx->fillRect(playerX + PLAYER_W / 2 - 1, PLAYER_Y, 2, 4, C_CYAN);
  playerDrawnX = playerX;
}

void drawUfo() {
  if (ufoDrawnX >= -UFO_W) {
    const int16_t x0 = max<int16_t>(0, ufoDrawnX);
    const int16_t x1 = min<int16_t>(gfx->width(), ufoDrawnX + UFO_W);
    if (x1 > x0) gfx->fillRect(x0, UFO_Y, x1 - x0, UFO_H, C_BLACK);
    ufoDrawnX = -999;
  }
  if (!ufoActive) return;
  const int16_t ux = (int16_t)ufoX;
  auto fillC = [](int16_t x, int16_t y, int16_t w, int16_t h, uint16_t col) {
    int16_t x0 = max<int16_t>(0, x), x1 = min<int16_t>(gfx->width(), x + w);
    if (x1 > x0) gfx->fillRect(x0, y, x1 - x0, h, col);
  };
  fillC(ux + 5, UFO_Y,     UFO_W - 10, 3, C_RED);
  fillC(ux,     UFO_Y + 3, UFO_W,      4, C_RED);
  fillC(ux + 4, UFO_Y + 4, 3,          2, C_YELLOW);
  fillC(ux + 10, UFO_Y + 4, 3,         2, C_YELLOW);
  fillC(ux + 16, UFO_Y + 4, 3,         2, C_YELLOW);
  fillC(ux + 3, UFO_Y + 7, 4,          2, C_ORANGE);
  fillC(ux + UFO_W - 7, UFO_Y + 7, 4,  2, C_ORANGE);
  ufoDrawnX = ux;
}

void eraseBullet(Bullet &b) {
  if (b.drawnX >= 0) {
    gfx->fillRect(b.drawnX, b.drawnY, SHOT_W, SHOT_H, C_BLACK);
    b.drawnX = -1;
  }
}

void drawBullet(Bullet &b, uint16_t color) {
  eraseBullet(b);
  if (!b.active) return;
  const int16_t ix = (int16_t)b.x, iy = (int16_t)b.y;
  gfx->fillRect(ix, iy, SHOT_W, SHOT_H, color);
  b.drawnX = ix;
  b.drawnY = iy;
}

bool hitShield(float bx, float by, int16_t bw, int16_t bh) {
  for (int s = 0; s < SHIELD_COUNT; s++) {
    const int16_t sx = shieldX[s];
    if (bx + bw <= sx || bx >= sx + SHIELD_COLS * SHIELD_CELL) continue;
    if (by + bh <= SHIELD_Y || by >= SHIELD_Y + SHIELD_ROWS * SHIELD_CELL) continue;
    for (int r = 0; r < SHIELD_ROWS; r++) {
      for (int c = 0; c < SHIELD_COLS; c++) {
        if (!shields[s][r][c]) continue;
        const int16_t cx = sx + c * SHIELD_CELL;
        const int16_t cy = SHIELD_Y + r * SHIELD_CELL;
        if (bx + bw > cx && bx < cx + SHIELD_CELL && by + bh > cy && by < cy + SHIELD_CELL) {
          shields[s][r][c] = false;
          drawShieldCell(s, r, c);
          return true;
        }
      }
    }
  }
  return false;
}

void spawnWave(uint32_t now) {
  for (int r = 0; r < ALIEN_ROWS; r++) {
    for (int c = 0; c < ALIEN_COLS; c++) alive[r][c] = true;
  }
  aliensLeft = ALIEN_ROWS * ALIEN_COLS;
  formX = (gfx->width() - (ALIEN_COLS - 1) * ALIEN_STEP_X - ALIEN_W) / 2;
  formY = 40 + min((wave - 1) * 6, 24);
  formDir = 1;
  animFrame = 0;
  lastStepMs = now;

  for (Bullet &s : shots) { eraseBullet(s); s.active = false; }
  for (Bullet &b : bombs) { eraseBullet(b); b.active = false; }
  ufoActive = false;
  drawUfo();
  nextUfoMs = now + random(9000, 16000);

  drawAllAliens();
  drawHud();
}

void gameOver(uint32_t now) {
  state = OVER;
  gameOverMs = now;
  const bool newBest = bestDirty;
  saveBest();
  drawHud();
  Serial.printf("Invaders (%s): game over, score %lu, wave %d\n", difficultyName(difficulty()),
                (unsigned long)score, wave);
  char line[24];
  snprintf(line, sizeof(line), newBest ? "NEW BEST %lu" : "SCORE %lu", (unsigned long)score);
  Ui::dialog("GAME OVER", C_RED, line, "PRESS: AGAIN   HOLD: MENU");
}

void stepAliens(uint32_t now) {
  int minC = ALIEN_COLS, maxC = -1, maxR = -1;
  for (int r = 0; r < ALIEN_ROWS; r++) {
    for (int c = 0; c < ALIEN_COLS; c++) {
      if (!alive[r][c]) continue;
      if (c < minC) minC = c;
      if (c > maxC) maxC = c;
      if (r > maxR) maxR = r;
    }
  }
  if (maxC < 0) return;

  eraseAllAliens();
  const int16_t leftEdge = formX + minC * ALIEN_STEP_X;
  const int16_t rightEdge = formX + maxC * ALIEN_STEP_X + ALIEN_W;
  const int16_t stepPx = 6;

  if ((formDir > 0 && rightEdge + stepPx >= gfx->width() - 6) ||
      (formDir < 0 && leftEdge - stepPx <= 6)) {
    formDir = -formDir;
    formY += ALIEN_DROP;
  } else {
    formX += formDir * stepPx;
  }
  animFrame ^= 1;

  // Clear shield cells if aliens march down into them.
  const int16_t botY = formY + maxR * ALIEN_STEP_Y + ALIEN_H;
  if (botY >= SHIELD_Y) {
    for (int s = 0; s < SHIELD_COUNT; s++) {
      for (int r = 0; r < SHIELD_ROWS; r++) {
        for (int c = 0; c < SHIELD_COLS; c++) {
          if (shields[s][r][c] && SHIELD_Y + r * SHIELD_CELL < botY) {
            shields[s][r][c] = false;
            drawShieldCell(s, r, c);
          }
        }
      }
    }
  }

  drawAllAliens();
  if (botY >= PLAYER_Y) {
    gameOver(now);
  }
}

void tryDropBomb(uint32_t now) {
  const uint32_t waveBoost = min<uint32_t>((wave - 1) * 60, tuning.bombIntervalMs / 2);
  if (now - lastBombMs < tuning.bombIntervalMs - waveBoost) return;
  lastBombMs = now;

  // Pick a random column that still has aliens, and fire from its bottom-most alien.
  int cols[ALIEN_COLS];
  int bottomRow[ALIEN_COLS];
  int count = 0;
  for (int c = 0; c < ALIEN_COLS; c++) {
    for (int r = ALIEN_ROWS - 1; r >= 0; r--) {
      if (alive[r][c]) {
        cols[count] = c;
        bottomRow[count] = r;
        count++;
        break;
      }
    }
  }
  if (count == 0) return;

  for (Bullet &b : bombs) {
    if (b.active) continue;
    const int pick = random(count);
    b.active = true;
    b.x = formX + cols[pick] * ALIEN_STEP_X + ALIEN_W / 2 - SHOT_W / 2;
    b.y = formY + bottomRow[pick] * ALIEN_STEP_Y + ALIEN_H + 1;
    b.drawnX = -1;
    return;
  }
}

void firePlayerShot(uint32_t now) {
  if (now - lastFireMs < FIRE_COOL_MS) return;
  for (int i = 0; i < tuning.maxShots; i++) {
    if (shots[i].active) continue;
    shots[i].active = true;
    shots[i].x = playerX + PLAYER_W / 2 - SHOT_W / 2;
    shots[i].y = PLAYER_Y - SHOT_H - 1;
    shots[i].drawnX = -1;
    lastFireMs = now;
    return;
  }
}

void physicsFrame(uint32_t now) {
  // Player movement
  const int8_t dir = (Input::held(BTN_RIGHT) ? 1 : 0) - (Input::held(BTN_LEFT) ? 1 : 0);
  playerX = constrain(playerX + dir * PLAYER_SPEED, 6, gfx->width() - 6 - PLAYER_W);
  drawPlayer();

  // Mystery UFO
  if (!ufoActive && now >= nextUfoMs) {
    ufoActive = true;
    ufoDir = random(2) ? 1 : -1;
    ufoX = ufoDir > 0 ? -UFO_W : gfx->width();
  }
  if (ufoActive) {
    ufoX += ufoDir * 1.8f;
    if ((ufoDir > 0 && ufoX > gfx->width() + 2) || (ufoDir < 0 && ufoX < -UFO_W - 2)) {
      ufoActive = false;
      nextUfoMs = now + random(12000, 20000);
    }
    drawUfo();
  }

  // Player laser shots
  for (int i = 0; i < tuning.maxShots; i++) {
    Bullet &s = shots[i];
    if (!s.active) continue;
    s.y -= 5.2f;
    if (s.y < FIELD_T) {
      eraseBullet(s);
      s.active = false;
      continue;
    }
    if (hitShield(s.x, s.y, SHOT_W, SHOT_H)) {
      eraseBullet(s);
      s.active = false;
      continue;
    }
    // Check UFO hit
    if (ufoActive && s.x + SHOT_W > ufoX && s.x < ufoX + UFO_W &&
        s.y < UFO_Y + UFO_H && s.y + SHOT_H > UFO_Y) {
      eraseBullet(s);
      s.active = false;
      ufoActive = false;
      drawUfo();
      nextUfoMs = now + random(12000, 20000);
      addScore(100);
      drawHud();
      continue;
    }
    // Check alien hit
    bool hit = false;
    for (int r = 0; r < ALIEN_ROWS && !hit; r++) {
      for (int c = 0; c < ALIEN_COLS && !hit; c++) {
        if (!alive[r][c]) continue;
        const int16_t ax = formX + c * ALIEN_STEP_X;
        const int16_t ay = formY + r * ALIEN_STEP_Y;
        if (s.x + SHOT_W > ax && s.x < ax + ALIEN_W && s.y < ay + ALIEN_H && s.y + SHOT_H > ay) {
          alive[r][c] = false;
          aliensLeft--;
          drawAlien(r, c, C_BLACK);
          eraseBullet(s);
          s.active = false;
          addScore(kRowPts[r]);
          drawHud();
          hit = true;
        }
      }
    }
    if (s.active) drawBullet(s, C_YELLOW);
  }

  if (aliensLeft <= 0) {
    wave++;
    saveBest();
    spawnWave(now);
    return;
  }

  // Alien march (accelerates as fewer aliens remain)
  const float frac = (float)aliensLeft / (ALIEN_ROWS * ALIEN_COLS);
  const uint32_t waveDec = min<uint32_t>((wave - 1) * 30, 120);
  const uint32_t base = tuning.stepMsBase > waveDec ? (tuning.stepMsBase - waveDec) : tuning.stepMsMin;
  const uint32_t stepMs = tuning.stepMsMin + (uint32_t)((base - tuning.stepMsMin) * frac);
  if (now - lastStepMs >= stepMs) {
    lastStepMs = now;
    stepAliens(now);
    if (state == OVER) return;
  }

  // Alien bombs
  tryDropBomb(now);
  for (Bullet &b : bombs) {
    if (!b.active) continue;
    b.y += tuning.bombSpeed;
    if (b.y + SHOT_H >= GROUND_Y) {
      eraseBullet(b);
      b.active = false;
      continue;
    }
    if (hitShield(b.x, b.y, SHOT_W, SHOT_H)) {
      eraseBullet(b);
      b.active = false;
      continue;
    }
    if (b.x + SHOT_W > playerX + 1 && b.x < playerX + PLAYER_W - 1 &&
        b.y + SHOT_H > PLAYER_Y + 2 && b.y < PLAYER_Y + PLAYER_H) {
      eraseBullet(b);
      b.active = false;
      lives--;
      if (lives <= 0) {
        gameOver(now);
        return;
      }
      // Brief flash + clear enemy bombs on hit
      for (Bullet &ob : bombs) { eraseBullet(ob); ob.active = false; }
      gfx->fillRect(playerX, PLAYER_Y, PLAYER_W, PLAYER_H, C_RED);
      delay(120);
      playerDrawnX = -1;
      drawPlayer();
      drawHud();
      return;
    }
    drawBullet(b, C_ORANGE);
  }
}

void reset() {
  tuning = kTuning[difficulty()];
  gfx->fillScreen(C_BLACK);
  gfx->drawFastHLine(0, HUD_H, gfx->width(), C_DKGREY);
  gfx->drawFastHLine(0, GROUND_Y, gfx->width(), C_DKGREEN);

  score = 0;
  best = Storage::getU32(bestKey(BEST_KEY), 0);
  bestDirty = false;
  lives = tuning.lives;
  wave = 1;
  playerX = (gfx->width() - PLAYER_W) / 2;
  playerDrawnX = -1;
  ufoDrawnX = -999;
  for (Bullet &s : shots) { s.active = false; s.drawnX = -1; }
  for (Bullet &b : bombs) { b.active = false; b.drawnX = -1; }

  const uint32_t now = millis();
  lastFireMs = 0;
  lastBombMs = now;
  state = PLAYING;

  buildShields();
  drawPlayer();
  spawnWave(now);
  lastFrameMs = now;
}
}  // namespace

void invadersBegin() { reset(); }

bool invadersUpdate(uint32_t now) {
  if (Input::actionLongPress()) {
    saveBest();
    return false;
  }

  if (state == OVER) {
    if (now - gameOverMs >= OVER_LOCK_MS && Input::actionClick()) reset();
    return true;
  }

  if (Input::pressed(BTN_DOWN)) {
    state = state == PAUSED ? PLAYING : PAUSED;
    drawHud(state == PAUSED ? "PAUSED" : nullptr);
    lastFrameMs = now;
    return true;
  }
  if (state == PAUSED) return true;

  if (Input::pressed(BTN_ACTION) || Input::pressed(BTN_UP) || Input::held(BTN_UP)) {
    firePlayerShot(now);
  }

  int frames = 0;
  while (now - lastFrameMs >= FRAME_MS && frames < 3) {
    lastFrameMs += FRAME_MS;
    frames++;
    physicsFrame(now);
    if (state == OVER) return true;
  }
  if (now - lastFrameMs > 100) lastFrameMs = now;
  return true;
}
