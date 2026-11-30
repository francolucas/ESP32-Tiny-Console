#include "hal.h"
#include "games.h"
#include <math.h>

namespace {
constexpr int16_t  SCREEN_W      = 280;
constexpr int16_t  HUD_H         = 19;
constexpr int16_t  SKY_Y         = 20;
constexpr int16_t  ROAD_Y        = 100;
constexpr int16_t  ROAD_H        = 140;   // y = 100..239
constexpr int16_t  STRIP_H       = 28;    // 5 strips of 28 px = 140 px (15.6 KB buffer)
constexpr int      MAX_OPPS      = 5;
constexpr float    CHECKPOINT_DIST = 420.0f;
constexpr uint32_t FRAME_MS      = 30;    // ~33 fps (matched cleanly to 20 MHz SPI strip push)
constexpr uint32_t OVER_LOCK_MS  = 500;
const char *const  BEST_KEY      = "best_race";

// RGB565 colours
constexpr uint16_t C_SKY_TOP     = 0x243F;
constexpr uint16_t C_SKY_LOW     = 0x6E3F;
constexpr uint16_t C_MTN_FAR     = 0x4272;
constexpr uint16_t C_MTN_NEAR    = 0x2348;
constexpr uint16_t C_GRASS_A     = 0x0520;
constexpr uint16_t C_GRASS_B     = 0x0380;
constexpr uint16_t C_ROAD_A      = 0x3186;
constexpr uint16_t C_ROAD_B      = 0x39E7;
constexpr uint16_t C_MAGENTA     = 0xF81F;

struct Tuning {
  float   cruiseSpeed;   // auto-accelerate speed (world units/sec)
  float   turboSpeed;    // holding UP
  float   curveScale;
  uint8_t oppCount;
  float   oppSpeed;
  float   startSec;
  float   bonusSec;
};
const Tuning kTuning[DIFFICULTY_COUNT] = {
  {52.0f, 70.0f, 0.70f, 3, 28.0f, 45.0f, 20.0f},  // EASY
  {62.0f, 84.0f, 1.00f, 4, 36.0f, 35.0f, 16.0f},  // NORMAL
  {72.0f, 96.0f, 1.25f, 5, 45.0f, 28.0f, 13.0f},  // HARD
};

enum State : uint8_t { PLAYING, PAUSED, OVER };

struct OppCar {
  float dist;
  float laneX;   // -0.68 .. +0.68 of road half-width
  float speed;
  uint16_t color;
  bool passed;
};

// Reuse the shared HAL scratch buffer (280 * 28 = 7,840 px <= SCRATCH_PIXELS).
static uint16_t *const stripBuf = Hal::scratchBuf;

float playerX;           // -1.5 .. +1.5 (road edges are at +/- 1.0)
float speed;             // world units / sec
float trackDist;
float nextCheckpoint;
float curCurve, targetCurve, segEndDist;
float timeLeft;
int lap;
uint32_t score, best, lastFrameMs, crashUntilMs, bannerUntilMs, gameOverMs;
int8_t steerVis;
bool bestDirty;
State state;
Tuning tuning;
OppCar opps[MAX_OPPS];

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

void drawSky() {
  // Gradient sky from SKY_Y to ROAD_Y
  for (int16_t y = SKY_Y; y < ROAD_Y; y++) {
    uint16_t col = (y < SKY_Y + 42) ? C_SKY_TOP : C_SKY_LOW;
    gfx->drawFastHLine(0, y, SCREEN_W, col);
  }
  // Sun
  gfx->fillCircle(232, 42, 12, C_YELLOW);
  // Fluffy clouds
  gfx->fillRoundRect(34, 34, 42, 10, 5, C_WHITE);
  gfx->fillCircle(48, 34, 8, C_WHITE);
  gfx->fillCircle(60, 35, 7, C_WHITE);
  gfx->fillRoundRect(132, 42, 34, 9, 4, C_WHITE);
  gfx->fillCircle(146, 42, 7, C_WHITE);

  // Distant mountain silhouettes along the horizon
  gfx->fillTriangle(-10, ROAD_Y, 48, 62, 108, ROAD_Y, C_MTN_FAR);
  gfx->fillTriangle(72, ROAD_Y, 146, 54, 218, ROAD_Y, C_MTN_FAR);
  gfx->fillTriangle(176, ROAD_Y, 240, 64, 300, ROAD_Y, C_MTN_FAR);
  // Closer foothills
  gfx->fillTriangle(10, ROAD_Y, 78, 76, 146, ROAD_Y, C_MTN_NEAR);
  gfx->fillTriangle(124, ROAD_Y, 196, 74, 268, ROAD_Y, C_MTN_NEAR);
}

void drawHud(const char *status = nullptr) {
  gfx->fillRect(0, 0, SCREEN_W, HUD_H, C_BLACK);
  if (status) {
    Ui::textCentered(2, 2, C_YELLOW, C_BLACK, status);
    return;
  }
  char buf[24];
  snprintf(buf, sizeof(buf), "%lu", (unsigned long)score);
  Ui::text(TFT_CORNER_INSET + 4, 2, 2, C_WHITE, C_BLACK, buf);

  const int sec = max(0, (int)ceilf(timeLeft));
  snprintf(buf, sizeof(buf), "T:%02d", sec);
  Ui::textCentered(2, 2, sec <= 8 ? C_RED : C_YELLOW, C_BLACK, buf);

  const int kmh = (int)(speed * 2.8f);
  snprintf(buf, sizeof(buf), "%3d", kmh);
  const int16_t rightX = SCREEN_W - TFT_CORNER_INSET - 4;
  Ui::text(rightX - Ui::textWidth(buf, 2) - 18, 2, 2, C_CYAN, C_BLACK, buf);
  Ui::text(rightX - 16, 9, 1, C_GREY, C_BLACK, "KM");
}

void pickNextSegment() {
  segEndDist = trackDist + random(130, 240);
  const int r = random(100);
  if (r < 34) targetCurve = 0.0f;
  else {
    const float mag = (random(45, 105) / 100.0f) * tuning.curveScale;
    targetCurve = (r < 67) ? mag : -mag;
  }
}

void spawnOpp(OppCar &o, float aheadDist) {
  static const uint16_t kColors[] = {C_BLUE, C_YELLOW, C_CYAN, C_MAGENTA, C_ORANGE};
  static const float kLanes[] = {-0.58f, 0.0f, 0.58f};
  o.dist = trackDist + aheadDist;
  o.laneX = kLanes[random(3)];
  o.speed = tuning.oppSpeed * (0.85f + random(35) / 100.0f);
  o.color = kColors[random(5)];
  o.passed = false;
}

// Helper to paint a clipped rectangle into the current strip buffer [stripY0 .. stripY0 + STRIP_H).
void stripFill(int16_t stripY0, int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
  const int16_t x0 = max<int16_t>(0, x);
  const int16_t x1 = min<int16_t>(SCREEN_W, x + w);
  const int16_t y0 = max<int16_t>(stripY0, y);
  const int16_t y1 = min<int16_t>(stripY0 + STRIP_H, y + h);
  if (x1 <= x0 || y1 <= y0) return;
  for (int16_t sy = y0; sy < y1; sy++) {
    uint16_t *row = &stripBuf[(sy - stripY0) * SCREEN_W + x0];
    for (int16_t sx = x0; sx < x1; sx++) *row++ = color;
  }
}

void drawOppInStrip(int16_t stripY0, const OppCar &o) {
  const float dz = o.dist - trackDist;
  if (dz <= 1.2f || dz > 140.0f) return;

  // Perspective projection matching road scanlines: z = dz / 18, r = 22 / z - 3
  const float z = dz / 18.0f;
  const float r = 22.0f / z - 3.0f;
  if (r < 1.0f || r >= ROAD_H + 14) return;

  const float p = (r + 1.0f) / ROAD_H;
  const float roadCx = SCREEN_W * 0.5f - playerX * (p * 112.0f) + curCurve * (1.0f - p) * (1.0f - p) * 115.0f;
  const float halfW = 14.0f + p * 104.0f;

  const int16_t cw = max<int16_t>(6, (int16_t)(44.0f * p));
  const int16_t ch = max<int16_t>(4, (int16_t)(24.0f * p));
  const int16_t cx = (int16_t)(roadCx + o.laneX * halfW);
  const int16_t botY = ROAD_Y + (int16_t)r;
  const int16_t topY = botY - ch;
  if (botY <= stripY0 || topY >= stripY0 + STRIP_H) return;

  const int16_t tireW = max<int16_t>(2, cw / 5);
  const int16_t tireH = max<int16_t>(2, ch / 2);
  // Tires
  stripFill(stripY0, cx - cw / 2, botY - tireH, tireW, tireH, C_BLACK);
  stripFill(stripY0, cx + cw / 2 - tireW, botY - tireH, tireW, tireH, C_BLACK);
  // Body + nose
  stripFill(stripY0, cx - cw / 2 + tireW / 2, topY + ch / 3, cw - tireW, ch * 2 / 3 - 1, o.color);
  // Rear spoiler
  stripFill(stripY0, cx - cw * 2 / 5, topY + 1, cw * 4 / 5, max<int16_t>(2, ch / 5), C_WHITE);
  // Helmet
  const int16_t hw = max<int16_t>(2, cw / 5);
  stripFill(stripY0, cx - hw / 2, topY + ch / 4, hw, max<int16_t>(2, ch / 4), C_WHITE);
}

void drawPlayerCarInStrip(int16_t stripY0, uint32_t now) {
  const int16_t cx = SCREEN_W / 2 + steerVis * 6;
  const int16_t botY = ROAD_Y + ROAD_H - 6;
  const int16_t topY = botY - 28;
  if (botY <= stripY0 || topY >= stripY0 + STRIP_H) return;

  const bool crashing = now < crashUntilMs;
  if (crashing && (((now / 70) & 1) == 0)) return;  // blink during crash recovery

  const uint16_t bodyCol = crashing ? C_ORANGE : C_RED;
  const bool tread = ((int)(trackDist * 2.0f) & 1) != 0;
  const uint16_t tireStripe = tread ? C_DKGREY : C_BLACK;

  // Wide rear slick tires
  stripFill(stripY0, cx - 24, botY - 14, 9, 14, C_BLACK);
  stripFill(stripY0, cx + 15, botY - 14, 9, 14, C_BLACK);
  stripFill(stripY0, cx - 23, botY - 11, 7, 3, tireStripe);
  stripFill(stripY0, cx + 16, botY - 11, 7, 3, tireStripe);
  stripFill(stripY0, cx - 23, botY - 5,  7, 3, tireStripe);
  stripFill(stripY0, cx + 16, botY - 5,  7, 3, tireStripe);

  // Front tires peeking out
  stripFill(stripY0, cx - 18 + steerVis * 2, topY + 6, 5, 8, C_BLACK);
  stripFill(stripY0, cx + 13 + steerVis * 2, topY + 6, 5, 8, C_BLACK);

  // F1 chassis & engine cover
  stripFill(stripY0, cx - 15, botY - 16, 30, 13, bodyCol);
  stripFill(stripY0, cx - 10 + steerVis, topY + 4, 20, 14, bodyCol);
  // White centre racing stripe
  stripFill(stripY0, cx - 2 + steerVis, topY + 4, 4, 18, C_WHITE);
  // Cockpit + driver helmet
  stripFill(stripY0, cx - 5 + steerVis, topY + 7, 10, 8, C_NAVY);
  stripFill(stripY0, cx - 3 + steerVis, topY + 5, 6, 6, C_YELLOW);
  // Rear wing
  stripFill(stripY0, cx - 21, topY + 13, 42, 4, C_WHITE);
  stripFill(stripY0, cx - 21, topY + 12, 3,  6, bodyCol);
  stripFill(stripY0, cx + 18, topY + 12, 3,  6, bodyCol);
  // Twin exhausts
  stripFill(stripY0, cx - 7, botY - 3, 4, 3, C_GREY);
  stripFill(stripY0, cx + 3, botY - 3, 4, 3, C_GREY);
}

void renderRoad(uint32_t now) {
  // Sort opponent indices far-to-near so nearer cars paint on top.
  int order[MAX_OPPS];
  for (int i = 0; i < tuning.oppCount; i++) order[i] = i;
  for (int i = 0; i < tuning.oppCount; i++) {
    for (int j = i + 1; j < tuning.oppCount; j++) {
      if (opps[order[j]].dist > opps[order[i]].dist) {
        int tmp = order[i];
        order[i] = order[j];
        order[j] = tmp;
      }
    }
  }

  for (int16_t r0 = 0; r0 < ROAD_H; r0 += STRIP_H) {
    const int16_t stripY0 = ROAD_Y + r0;

    for (int16_t sr = 0; sr < STRIP_H; sr++) {
      const int16_t r = r0 + sr;
      const float p = (r + 1.0f) / ROAD_H;
      const float z = 22.0f / (r + 3.0f);
      const float worldZ = trackDist + z * 18.0f;
      const int band = (int)floorf(worldZ * 0.45f);
      const bool alt = (band & 1) != 0;

      const uint16_t grassCol = alt ? C_GRASS_A : C_GRASS_B;
      const uint16_t curbCol  = alt ? C_RED : C_WHITE;
      const uint16_t roadCol  = alt ? C_ROAD_A : C_ROAD_B;

      const float roadCx = SCREEN_W * 0.5f - playerX * (p * 112.0f) + curCurve * (1.0f - p) * (1.0f - p) * 115.0f;
      const float halfW = 14.0f + p * 104.0f;
      const int16_t curbW = max<int16_t>(2, (int16_t)(halfW * 0.13f));

      const int16_t roadL = (int16_t)(roadCx - halfW);
      const int16_t roadR = (int16_t)(roadCx + halfW);
      const int16_t curbL = roadL - curbW;
      const int16_t curbR = roadR + curbW;

      uint16_t *row = &stripBuf[sr * SCREEN_W];
      for (int16_t x = 0; x < SCREEN_W; x++) {
        if (x < curbL || x >= curbR) row[x] = grassCol;
        else if (x < roadL || x >= roadR) row[x] = curbCol;
        else row[x] = roadCol;
      }

      // Checkered checkpoint strip right across the road
      const float cpDiff = fabsf(fmodf(worldZ, CHECKPOINT_DIST));
      if (cpDiff < 4.0f) {
        const int16_t sq = max<int16_t>(3, (int16_t)(halfW * 0.18f));
        const int16_t x0 = max<int16_t>(0, roadL);
        const int16_t x1 = min<int16_t>(SCREEN_W, roadR);
        const bool rowFlip = (cpDiff >= 2.0f);
        for (int16_t x = x0; x < x1; x++) {
          const bool chk = (((x - roadL) / sq) & 1) ^ rowFlip;
          row[x] = chk ? C_WHITE : C_BLACK;
        }
      } else if (alt) {
        // Dashed lane markings (2 dividers for 3-lane track)
        const int16_t dashW = max<int16_t>(1, (int16_t)(p * 3.5f));
        const int16_t l1 = (int16_t)(roadCx - halfW * 0.34f);
        const int16_t l2 = (int16_t)(roadCx + halfW * 0.34f);
        for (int16_t x = max<int16_t>(0, l1); x < min<int16_t>(SCREEN_W, l1 + dashW); x++) row[x] = C_WHITE;
        for (int16_t x = max<int16_t>(0, l2); x < min<int16_t>(SCREEN_W, l2 + dashW); x++) row[x] = C_WHITE;
      }

      // Roadside distance posts every 4th band
      if ((band & 3) == 0) {
        const int16_t pw = max<int16_t>(2, (int16_t)(p * 6.0f));
        const int16_t pl = curbL - (int16_t)(6 + p * 12.0f) - pw;
        const int16_t pr = curbR + (int16_t)(6 + p * 12.0f);
        for (int16_t x = max<int16_t>(0, pl); x < min<int16_t>(SCREEN_W, pl + pw); x++) row[x] = C_WHITE;
        for (int16_t x = max<int16_t>(0, pr); x < min<int16_t>(SCREEN_W, pr + pw); x++) row[x] = C_WHITE;
      }
    }

    // Composite opponent cars (back-to-front) and player car into this strip.
    for (int i = 0; i < tuning.oppCount; i++) {
      drawOppInStrip(stripY0, opps[order[i]]);
    }
    drawPlayerCarInStrip(stripY0, now);

    gfx->draw16bitRGBBitmap(0, stripY0, stripBuf, SCREEN_W, STRIP_H);
  }
}

void gameOver(uint32_t now) {
  state = OVER;
  gameOverMs = now;
  const bool newBest = bestDirty;
  saveBest();
  drawHud();
  Serial.printf("Racer (%s): time up, score %lu, lap %d\n", difficultyName(difficulty()),
                (unsigned long)score, lap);
  char line[24];
  snprintf(line, sizeof(line), newBest ? "NEW BEST %lu" : "SCORE %lu", (unsigned long)score);
  Ui::dialog("TIME UP!", C_RED, line, "PRESS: AGAIN   HOLD: MENU");
}

void physicsStep(uint32_t now, float dt) {
  timeLeft -= dt;
  if (timeLeft <= 0.0f) {
    timeLeft = 0.0f;
    gameOver(now);
    return;
  }

  // Smooth curve transitions
  if (trackDist >= segEndDist) pickNextSegment();
  curCurve += (targetCurve - curCurve) * min(1.0f, dt * 1.8f);

  // Acceleration: auto-cruise, UP = turbo boost, DOWN = brake, off-road grass slows down.
  const bool offRoad = fabsf(playerX) > 1.02f;
  float targetSpd = Input::held(BTN_UP) ? tuning.turboSpeed : tuning.cruiseSpeed;
  if (Input::held(BTN_DOWN)) targetSpd = 18.0f;
  if (offRoad) targetSpd = min(targetSpd, 26.0f);

  const float accel = (targetSpd > speed) ? 38.0f : 72.0f;
  if (speed < targetSpd) speed = min(targetSpd, speed + accel * dt);
  else speed = max(targetSpd, speed - accel * dt);

  // Steering + gentle centrifugal pull in corners
  steerVis = (Input::held(BTN_RIGHT) ? 1 : 0) - (Input::held(BTN_LEFT) ? 1 : 0);
  const float speedFrac = speed / tuning.turboSpeed;
  playerX += steerVis * (1.75f * (0.4f + 0.6f * speedFrac)) * dt;
  playerX -= curCurve * speedFrac * speedFrac * 0.85f * dt;
  playerX = constrain(playerX, -1.45f, 1.45f);

  // Advance distance & score
  const float dDist = speed * dt;
  trackDist += dDist;
  addScore((uint32_t)(dDist * 1.5f));

  // Checkpoint bonus time
  if (trackDist >= nextCheckpoint) {
    nextCheckpoint += CHECKPOINT_DIST;
    lap++;
    timeLeft = min(99.0f, timeLeft + tuning.bonusSec);
    addScore(250);
    bannerUntilMs = now + 1200;
  }

  // Update opponent cars & collisions
  for (int i = 0; i < tuning.oppCount; i++) {
    OppCar &o = opps[i];
    o.dist += o.speed * dt;
    const float dz = o.dist - trackDist;

    if (!o.passed && dz < -1.0f) {
      o.passed = true;
      addScore(50);
    }
    if (dz < -12.0f) {
      spawnOpp(o, random(115, 175));
      continue;
    }
    if (now >= crashUntilMs && dz > 1.8f && dz < 6.2f && fabsf(playerX - o.laneX) < 0.36f) {
      crashUntilMs = now + 700;
      speed *= 0.25f;
      timeLeft = max(0.0f, timeLeft - 2.0f);
      // Bounce slightly away from the other car
      playerX += (playerX >= o.laneX) ? 0.22f : -0.22f;
      playerX = constrain(playerX, -1.45f, 1.45f);
    }
  }
}

void reset() {
  tuning = kTuning[difficulty()];
  gfx->fillScreen(C_BLACK);
  gfx->drawFastHLine(0, HUD_H, SCREEN_W, C_DKGREY);
  drawSky();

  playerX = 0.0f;
  speed = 10.0f;
  trackDist = 0.0f;
  nextCheckpoint = CHECKPOINT_DIST;
  curCurve = 0.0f;
  targetCurve = 0.0f;
  segEndDist = 110.0f;
  timeLeft = tuning.startSec;
  lap = 1;
  score = 0;
  best = Storage::getU32(bestKey(BEST_KEY), 0);
  bestDirty = false;
  steerVis = 0;
  crashUntilMs = 0;
  bannerUntilMs = 0;
  state = PLAYING;

  for (int i = 0; i < tuning.oppCount; i++) {
    spawnOpp(opps[i], 45.0f + i * 32.0f);
  }

  const uint32_t now = millis();
  drawHud();
  renderRoad(now);
  lastFrameMs = now;
}
}  // namespace

void racerBegin() { reset(); }

bool racerUpdate(uint32_t now) {
  if (Input::actionLongPress()) {
    saveBest();
    return false;
  }

  if (state == OVER) {
    if (now - gameOverMs >= OVER_LOCK_MS && Input::actionClick()) reset();
    return true;
  }

  if (Input::actionClick()) {
    state = state == PAUSED ? PLAYING : PAUSED;
    drawHud(state == PAUSED ? "PAUSED" : nullptr);
    lastFrameMs = now;
    return true;
  }
  if (state == PAUSED) return true;

  if (now - lastFrameMs < FRAME_MS) return true;
  const float dt = min(0.08f, (now - lastFrameMs) / 1000.0f);
  lastFrameMs = now;

  physicsStep(now, dt);
  if (state != PLAYING) return true;

  renderRoad(now);
  if (now < bannerUntilMs) {
    char msg[24];
    snprintf(msg, sizeof(msg), "CHECKPOINT +%ds!", (int)tuning.bonusSec);
    drawHud(msg);
  } else {
    drawHud();
  }
  return true;
}
