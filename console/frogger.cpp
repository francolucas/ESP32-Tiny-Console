#include "hal.h"
#include "games.h"
#include <math.h>

namespace {
constexpr int16_t HUD_H      = 19;
constexpr int16_t FIELD_Y0   = 20;
constexpr int     LANES      = 10;    // visible rows: 0 = bottom, LANES-1 = top
constexpr int16_t LANE_H     = 22;    // 10 * 22 = 220 px (y = 20..239)
constexpr int16_t STEP_X     = 20;    // 14 columns across 280 px
constexpr int     COLS       = 14;
constexpr int16_t FROG_SZ    = 16;
constexpr int16_t OBJ_H      = 16;
constexpr int16_t OBJ_Y_OFF  = (LANE_H - OBJ_H) / 2;  // 3 px top/bottom margin inside 22 px lane
constexpr int     MAX_OBJS   = 4;
constexpr int     SCROLL_ROW = 3;     // hopping above this screen row scrolls the world
constexpr uint32_t FRAME_MS  = 16;    // ~60 fps
const char *const BEST_KEY   = "best_frog";

// RGB565 palette
constexpr uint16_t C_GRASS   = 0x0320;  // rich dark green
constexpr uint16_t C_TREE    = 0x0200;  // deep forest green
constexpr uint16_t C_TRUNK   = 0x6180;  // brown tree trunk
constexpr uint16_t C_ROAD    = 0x2104;  // asphalt
constexpr uint16_t C_WATER   = 0x0017;  // deep blue river
constexpr uint16_t C_LOG     = 0x8200;  // brown log
constexpr uint16_t C_LOG_HI  = 0xA320;  // lighter wood grain

enum LaneType : uint8_t { GRASS, ROAD, RIVER };
enum State : uint8_t { READY, PLAYING, PAUSED, OVER };

struct Tuning {
  float speedMin;
  float speedMax;
  int16_t logW;
  int16_t carGapMin;
  int16_t logGapMax;
  uint8_t maxRun;     // max consecutive hazard lanes before a grass rest
};
const Tuning kTuning[DIFFICULTY_COUNT] = {
  {0.65f, 1.15f, 70, 96, 62, 2},  // EASY
  {0.95f, 1.75f, 56, 76, 76, 3},  // NORMAL
  {1.35f, 2.40f, 46, 62, 86, 4},  // HARD
};

struct LaneObj {
  float x;
  int16_t drawnX;
  int16_t w;
  uint16_t color;
};

struct Lane {
  LaneType type;
  int8_t dir;           // +1 right, -1 left
  float speed;          // px per frame
  uint16_t treeMask;    // bit c = tree obstacle at column c (GRASS only)
  uint8_t objCount;
  LaneObj objs[MAX_OBJS];
};

Lane lanes[LANES];
int frogRow;            // 0..LANES-1 (0 = bottom)
float frogX;            // left X in pixels (0..W-FROG_SZ)
int16_t frogDrawnX;
int frogDrawnRow;
int8_t frogFace;        // 0=UP, 1=RIGHT, 2=DOWN, 3=LEFT
int worldRow;           // frog's current world row (0 at start)
int maxWorldRow;        // furthest world row reached (= score)
int hazardRun;          // consecutive non-grass lanes spawned
LaneType lastHazard;
int8_t lastRiverDir;
uint32_t score, best, lastFrameMs;
bool bestDirty;
State state;
Tuning tuning;

int16_t laneTop(int r) {
  return FIELD_Y0 + (LANES - 1 - r) * LANE_H;
}

void saveBest() {
  if (!bestDirty) return;
  Storage::putU32(bestKey(BEST_KEY), best);
  bestDirty = false;
}

void fillClampedTo(Arduino_GFX &dst, int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
  if (w <= 0 || h <= 0) return;
  const int16_t x0 = max<int16_t>(0, x);
  const int16_t x1 = min<int16_t>(dst.width(), x + w);
  if (x1 > x0) dst.fillRect(x0, y, x1 - x0, h, color);
}

void fillClamped(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
  fillClampedTo(*gfx, x, y, w, h, color);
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
  snprintf(buf, sizeof(buf), "BEST %lu", (unsigned long)best);
  Ui::text(gfx->width() - TFT_CORNER_INSET - 4 - Ui::textWidth(buf, 2), 2, 2, C_GREY, C_BLACK, buf);
}

void drawVehicle(int16_t x, int16_t y, int16_t w, int8_t dir, uint16_t color) {
  // Body
  fillClamped(x, y, w, OBJ_H, color);
  // Windshield near the front of the vehicle
  const int16_t winW = 5;
  const int16_t winX = dir > 0 ? (x + w - 8) : (x + 3);
  fillClamped(winX, y + 2, winW, OBJ_H - 4, C_NAVY);
  // Headlights on the front edge
  const int16_t hlX = dir > 0 ? (x + w - 2) : x;
  fillClamped(hlX, y + 2, 2, 3, C_WHITE);
  fillClamped(hlX, y + OBJ_H - 5, 2, 3, C_WHITE);
}

void drawLogTo(Arduino_GFX &dst, int16_t x, int16_t y, int16_t w) {
  fillClampedTo(dst, x, y, w, OBJ_H, C_LOG);
  fillClampedTo(dst, x + 2, y + 2, w - 4, 2, C_LOG_HI);
  fillClampedTo(dst, x + 4, y + OBJ_H - 4, w - 8, 2, C_LOG_HI);
}

void drawLog(int16_t x, int16_t y, int16_t w) {
  drawLogTo(*gfx, x, y, w);
}

void drawTree(int col, int16_t y) {
  const int16_t x = col * STEP_X;
  gfx->fillRect(x + 7, y + 14, 6, 6, C_TRUNK);
  gfx->fillRoundRect(x + 2, y + 2, 16, 13, 4, C_TREE);
  gfx->fillRect(x + 5, y + 4, 5, 4, C_DKGREEN);
}

void drawLaneBackground(int r) {
  const Lane &ln = lanes[r];
  const int16_t y = laneTop(r);
  const int16_t w = gfx->width();

  if (ln.type == GRASS) {
    gfx->fillRect(0, y, w, LANE_H, C_GRASS);
    for (int c = 0; c < COLS; c++) {
      if (ln.treeMask & (1u << c)) drawTree(c, y);
    }
  } else if (ln.type == ROAD) {
    gfx->fillRect(0, y, w, LANE_H, C_ROAD);
    // Dashed road marking along top edge only (keeps object band solid for clean incremental erases)
    for (int16_t x = 4; x < w; x += 20) {
      gfx->drawFastHLine(x, y, 10, C_GREY);
    }
  } else {
    gfx->fillRect(0, y, w, LANE_H, C_WATER);
  }
}

void drawLaneObject(const Lane &ln, const LaneObj &o, int16_t y) {
  if (ln.type == ROAD) drawVehicle(o.drawnX, y + OBJ_Y_OFF, o.w, ln.dir, o.color);
  else if (ln.type == RIVER) drawLog(o.drawnX, y + OBJ_Y_OFF, o.w);
}

void drawFrogTo(Arduino_GFX &dst, int16_t x, int16_t y) {
  // Tucked legs
  fillClampedTo(dst, x, y + 3, 3, 4, C_DKGREEN);
  fillClampedTo(dst, x + FROG_SZ - 3, y + 3, 3, 4, C_DKGREEN);
  fillClampedTo(dst, x, y + FROG_SZ - 6, 3, 5, C_DKGREEN);
  fillClampedTo(dst, x + FROG_SZ - 3, y + FROG_SZ - 6, 3, 5, C_DKGREEN);
  // Main green body
  fillClampedTo(dst, x + 2, y + 2, FROG_SZ - 4, FROG_SZ - 4, C_GREEN);
  // Eyes oriented toward last hop direction
  int16_t ex1 = x + 3, ey1 = y + 2, ex2 = x + FROG_SZ - 6, ey2 = y + 2;
  if (frogFace == 2) { ey1 = ey2 = y + FROG_SZ - 5; }
  else if (frogFace == 1) { ex1 = ex2 = x + FROG_SZ - 5; ey1 = y + 3; ey2 = y + FROG_SZ - 6; }
  else if (frogFace == 3) { ex1 = ex2 = x + 2; ey1 = y + 3; ey2 = y + FROG_SZ - 6; }
  fillClampedTo(dst, ex1, ey1, 3, 3, C_WHITE);
  fillClampedTo(dst, ex2, ey2, 3, 3, C_WHITE);
  fillClampedTo(dst, ex1 + 1, ey1 + 1, 1, 1, C_BLACK);
  fillClampedTo(dst, ex2 + 1, ey2 + 1, 1, 1, C_BLACK);
}

void drawFrogAt(int16_t x, int r) {
  drawFrogTo(*gfx, x, laneTop(r) + OBJ_Y_OFF);
}

// Atomically composites water + all logs + frog on a river lane into ScratchCanvas (zero blink).
void renderRiverFrogLane(int r) {
  const Lane &ln = lanes[r];
  ScratchCanvas sc(gfx->width(), OBJ_H);
  sc.fillRect(0, 0, sc.width(), OBJ_H, C_WATER);
  for (int i = 0; i < ln.objCount; i++) {
    drawLogTo(sc, ln.objs[i].drawnX, 0, ln.objs[i].w);
  }
  drawFrogTo(sc, frogDrawnX, 0);
  sc.push(0, laneTop(r) + OBJ_Y_OFF);
}

void eraseFrogOld() {
  if (frogDrawnRow < 0) return;
  const Lane &ln = lanes[frogDrawnRow];
  const int16_t y = laneTop(frogDrawnRow);
  const int16_t fy = y + (LANE_H - FROG_SZ) / 2;
  const uint16_t bg = (ln.type == GRASS) ? C_GRASS : (ln.type == ROAD) ? C_ROAD : C_WATER;
  fillClamped(frogDrawnX, fy, FROG_SZ, FROG_SZ, bg);

  // Restore any log or vehicle overlapping the frog's old spot.
  if (ln.type != GRASS) {
    for (int i = 0; i < ln.objCount; i++) {
      const LaneObj &o = ln.objs[i];
      if (o.drawnX < frogDrawnX + FROG_SZ && o.drawnX + o.w > frogDrawnX) {
        drawLaneObject(ln, o, y);
      }
    }
  }
  frogDrawnRow = -1;
}

void drawAllLanes() {
  for (int r = 0; r < LANES; r++) {
    drawLaneBackground(r);
    const int16_t y = laneTop(r);
    for (int i = 0; i < lanes[r].objCount; i++) {
      lanes[r].objs[i].drawnX = (int16_t)lroundf(lanes[r].objs[i].x);
      drawLaneObject(lanes[r], lanes[r].objs[i], y);
    }
  }
  frogDrawnX = (int16_t)lroundf(frogX);
  frogDrawnRow = frogRow;
  drawFrogAt(frogDrawnX, frogRow);
}

void initGrassLane(Lane &ln, bool openOnly) {
  ln.type = GRASS;
  ln.dir = 0;
  ln.speed = 0.0f;
  ln.objCount = 0;
  ln.treeMask = 0;
  if (openOnly) return;

  // Scatter a few decorative trees, always keeping the centre corridor and plenty of gaps open.
  const int count = random(2, 5);
  for (int i = 0; i < count; i++) {
    int c = random(COLS);
    if (c == 6 || c == 7) continue;  // guarantee clear paths near centre
    ln.treeMask |= (1u << c);
  }
}

void initRoadLane(Lane &ln, int difficultyBoost) {
  ln.type = ROAD;
  ln.treeMask = 0;
  ln.dir = random(2) ? 1 : -1;
  const float boost = min(0.7f, difficultyBoost * 0.015f);
  ln.speed = tuning.speedMin + (tuning.speedMax - tuning.speedMin) * (random(101) / 100.0f) + boost;

  const bool trucks = random(100) < 30;
  const int16_t objW = trucks ? 40 : 26;
  const uint16_t colors[] = {C_RED, C_YELLOW, C_CYAN, C_ORANGE};
  const uint16_t laneCol = trucks ? C_WHITE : colors[random(4)];

  const int16_t span = gfx->width() + 70;  // wrap span
  int count = min<int>(MAX_OBJS, span / (objW + tuning.carGapMin));
  if (count < 2) count = 2;
  const int16_t spacing = span / count;
  const int16_t phase = random(spacing);

  ln.objCount = count;
  for (int i = 0; i < count; i++) {
    ln.objs[i].w = objW;
    ln.objs[i].color = trucks ? C_ORANGE : laneCol;
    ln.objs[i].x = -35 + (phase + i * spacing) % span;
    ln.objs[i].drawnX = (int16_t)lroundf(ln.objs[i].x);
  }
}

void initRiverLane(Lane &ln, int difficultyBoost) {
  ln.type = RIVER;
  ln.treeMask = 0;
  lastRiverDir = -lastRiverDir;
  ln.dir = lastRiverDir;
  const float boost = min(0.45f, difficultyBoost * 0.01f);
  ln.speed = tuning.speedMin + (tuning.speedMax - tuning.speedMin) * (random(80) / 100.0f) + boost;

  const int16_t objW = tuning.logW;
  const int16_t span = gfx->width() + objW + 30;
  int count = min<int>(MAX_OBJS, max(2, span / (objW + tuning.logGapMax)));
  const int16_t spacing = span / count;
  const int16_t phase = random(spacing);

  ln.objCount = count;
  for (int i = 0; i < count; i++) {
    ln.objs[i].w = objW;
    ln.objs[i].color = C_LOG;
    ln.objs[i].x = -objW + (phase + i * spacing) % span;
    ln.objs[i].drawnX = (int16_t)lroundf(ln.objs[i].x);
  }
}

void generateNextLane(Lane &ln, int rowIndex) {
  if (hazardRun >= tuning.maxRun || (hazardRun > 0 && random(100) < 28)) {
    initGrassLane(ln, false);
    hazardRun = 0;
    return;
  }
  LaneType kind = (hazardRun > 0 && random(100) < 65) ? lastHazard : (random(100) < 60 ? ROAD : RIVER);
  if (kind == ROAD) initRoadLane(ln, rowIndex);
  else initRiverLane(ln, rowIndex);
  lastHazard = kind;
  hazardRun++;
}

void die(const char *reason) {
  state = OVER;
  const bool newBest = bestDirty;
  saveBest();
  Serial.printf("Frogger (%s): %s, score %lu\n", difficultyName(difficulty()), reason, (unsigned long)score);
  char line[24];
  snprintf(line, sizeof(line), newBest ? "NEW BEST %lu" : "SCORE %lu", (unsigned long)score);
  Ui::dialog("GAME OVER", C_RED, line, "PRESS: AGAIN   HOLD: MENU");
}

bool checkHazards() {
  const Lane &ln = lanes[frogRow];
  const float fx0 = frogX + 2;
  const float fx1 = frogX + FROG_SZ - 2;

  if (ln.type == ROAD) {
    for (int i = 0; i < ln.objCount; i++) {
      const LaneObj &o = ln.objs[i];
      if (fx1 > o.x + 1 && fx0 < o.x + o.w - 1) {
        die("hit by vehicle");
        return true;
      }
    }
  } else if (ln.type == RIVER) {
    bool onLog = false;
    for (int i = 0; i < ln.objCount; i++) {
      const LaneObj &o = ln.objs[i];
      // Forgiving log landing: frog centre inside log bounds.
      const float cx = frogX + FROG_SZ / 2.0f;
      if (cx >= o.x - 1 && cx <= o.x + o.w + 1) {
        onLog = true;
        break;
      }
    }
    if (!onLog) {
      die("fell in river");
      return true;
    }
  }
  return false;
}

void scrollWorldUp() {
  for (int r = 0; r < LANES - 1; r++) {
    lanes[r] = lanes[r + 1];
  }
  generateNextLane(lanes[LANES - 1], worldRow + LANES);
  drawAllLanes();
}

void tryHop(int dr, int dc) {
  const int nr = frogRow + dr;
  if (nr < 0) return;

  float nx = frogX + dc * STEP_X;
  // Snap gently toward column alignment when hopping vertically onto grass/road.
  if (dc == 0 && nr < LANES && lanes[nr].type != RIVER) {
    const int col = constrain((int)lroundf(nx / STEP_X), 0, COLS - 1);
    nx = col * STEP_X + (STEP_X - FROG_SZ) / 2;
  }
  if (nx < 0 || nx + FROG_SZ > gfx->width()) return;

  // Check tree collision on destination grass lane.
  const int checkRow = (dr > 0 && frogRow >= SCROLL_ROW) ? (frogRow + 1) : nr;
  if (checkRow < LANES && lanes[checkRow].type == GRASS) {
    const int col = constrain((int)lroundf((nx + FROG_SZ / 2.0f) / STEP_X - 0.5f), 0, COLS - 1);
    if (lanes[checkRow].treeMask & (1u << col)) return;
  }

  if (dr > 0) frogFace = 0;
  else if (dc > 0) frogFace = 1;
  else if (dr < 0) frogFace = 2;
  else if (dc < 0) frogFace = 3;

  worldRow += dr;
  if (worldRow > maxWorldRow) {
    maxWorldRow = worldRow;
    score = maxWorldRow;
    if (score > best) {
      best = score;
      bestDirty = true;
    }
    drawHud();
  }

  frogX = nx;
  if (dr > 0 && frogRow >= SCROLL_ROW) {
    scrollWorldUp();
  } else {
    eraseFrogOld();
    frogRow = nr;
    frogDrawnX = (int16_t)lroundf(frogX);
    frogDrawnRow = frogRow;
    drawFrogAt(frogDrawnX, frogRow);
  }
  checkHazards();
}

void physicsFrame() {
  const int16_t w = gfx->width();

  // Carry the frog if riding a river log.
  if (lanes[frogRow].type == RIVER) {
    frogX += lanes[frogRow].dir * lanes[frogRow].speed;
    if (frogX < -4 || frogX + FROG_SZ > w + 4) {
      die("carried off screen");
      return;
    }
  }

  const int16_t fx = (int16_t)lroundf(frogX);
  for (int r = 0; r < LANES; r++) {
    Lane &ln = lanes[r];
    if (ln.type == GRASS) continue;
    const int16_t y = laneTop(r);
    const uint16_t bg = (ln.type == ROAD) ? C_ROAD : C_WATER;
    const int16_t span = (ln.type == ROAD) ? (w + 70) : (w + ln.objs[0].w + 30);
    const int16_t leftBound = (ln.type == ROAD) ? -35 : -ln.objs[0].w;
    const bool compositeFrog = (r == frogRow && ln.type == RIVER);
    bool laneDirty = compositeFrog && (fx != frogDrawnX);

    for (int i = 0; i < ln.objCount; i++) {
      LaneObj &o = ln.objs[i];
      o.x += ln.dir * ln.speed;
      if (ln.dir > 0 && o.x > leftBound + span) o.x -= span;
      if (ln.dir < 0 && o.x < leftBound) o.x += span;

      const int16_t nx = (int16_t)lroundf(o.x);
      if (nx == o.drawnX) continue;
      laneDirty = true;

      if (compositeFrog) {
        o.drawnX = nx;
      } else {
        const int16_t dx = nx - o.drawnX;
        if (abs(dx) >= o.w) {
          fillClamped(o.drawnX, y + OBJ_Y_OFF, o.w, OBJ_H, bg);
        } else if (dx > 0) {
          fillClamped(o.drawnX, y + OBJ_Y_OFF, dx, OBJ_H, bg);
        } else {
          fillClamped(nx + o.w, y + OBJ_Y_OFF, -dx, OBJ_H, bg);
        }
        o.drawnX = nx;
        drawLaneObject(ln, o, y);
      }
    }

    if (compositeFrog && laneDirty) {
      frogDrawnX = fx;
      frogDrawnRow = frogRow;
      renderRiverFrogLane(r);
    }
  }

  // Non-river frog redraw only if its horizontal position changed.
  if (lanes[frogRow].type != RIVER && fx != frogDrawnX) {
    eraseFrogOld();
    frogDrawnX = fx;
    frogDrawnRow = frogRow;
    drawFrogAt(frogDrawnX, frogRow);
  }

  checkHazards();
}

void reset() {
  tuning = kTuning[difficulty()];
  hazardRun = 0;
  lastHazard = ROAD;
  lastRiverDir = 1;

  gfx->fillScreen(C_BLACK);
  gfx->drawFastHLine(0, HUD_H, gfx->width(), C_DKGREY);

  initGrassLane(lanes[0], true);
  initGrassLane(lanes[1], true);
  for (int r = 2; r < LANES; r++) {
    generateNextLane(lanes[r], r);
  }

  frogRow = 1;
  frogX = (COLS / 2) * STEP_X + (STEP_X - FROG_SZ) / 2;
  frogFace = 0;
  frogDrawnRow = -1;
  worldRow = 0;
  maxWorldRow = 0;
  score = 0;
  best = Storage::getU32(bestKey(BEST_KEY), 0);
  bestDirty = false;
  state = READY;

  drawAllLanes();
  drawHud("D-PAD TO HOP");
  lastFrameMs = millis();
}
}  // namespace

void froggerBegin() { reset(); }

bool froggerUpdate(uint32_t now) {
  if (Input::actionLongPress()) {
    saveBest();
    return false;
  }

  if (state == OVER) {
    if (Input::actionClick()) reset();
    return true;
  }

  if (state == READY) {
    if (Input::anyDpadPressed()) {
      state = PLAYING;
      lastFrameMs = now;
      drawHud();
      if (Input::pressed(BTN_UP)) tryHop(+1, 0);
      else if (Input::pressed(BTN_DOWN)) tryHop(-1, 0);
      else if (Input::pressed(BTN_LEFT)) tryHop(0, -1);
      else if (Input::pressed(BTN_RIGHT)) tryHop(0, +1);
    }
    return true;
  }

  if (Input::actionClick()) {
    state = state == PAUSED ? PLAYING : PAUSED;
    drawHud(state == PAUSED ? "PAUSED" : nullptr);
    lastFrameMs = now;
    return true;
  }
  if (state == PAUSED) return true;

  if (Input::pressed(BTN_UP)) tryHop(+1, 0);
  else if (Input::pressed(BTN_DOWN)) tryHop(-1, 0);
  else if (Input::pressed(BTN_LEFT)) tryHop(0, -1);
  else if (Input::pressed(BTN_RIGHT)) tryHop(0, +1);
  if (state == OVER) return true;

  int frames = 0;
  while (now - lastFrameMs >= FRAME_MS && frames < 3) {
    lastFrameMs += FRAME_MS;
    frames++;
    physicsFrame();
    if (state == OVER) return true;
  }
  if (now - lastFrameMs > 100) lastFrameMs = now;
  return true;
}
