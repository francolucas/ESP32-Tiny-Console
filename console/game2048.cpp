#include "hal.h"
#include "games.h"
#include <math.h>

namespace {
constexpr int      N           = 4;
constexpr int16_t  HUD_H       = 20;
constexpr int16_t  CELL        = 49;
constexpr int16_t  GAP         = 3;
constexpr int16_t  BOARD_SZ    = N * CELL + (N + 1) * GAP;  // 211 px (211 * 49 = 10,339 px <= SCRATCH_PIXELS)
constexpr int16_t  TILE_RAD    = 4;
constexpr uint32_t STEP_MS     = 18;   // min spacing between slide sub-frames (~75-95 ms total slide)
constexpr uint32_t POP_MS      = 160;  // spawn/merge pop highlight duration
constexpr float    kSlideFracs[] = {0.42f, 0.78f};
constexpr int      SLIDE_STEPS = sizeof(kSlideFracs) / sizeof(kSlideFracs[0]);
const char *const  BEST_KEY    = "best_2048";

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

enum State : uint8_t { PLAYING, ANIMATING, WON_DIALOG, OVER };

struct AnimTile {
  uint16_t val;
  int8_t lane;      // row (if horizontal) or col (if vertical)
  int16_t p0, p1;   // start & end coordinate along the lane (relative to boardX / boardY)
  int8_t dstSlot;   // 0..3 destination cell index along the lane
  bool moves;
};

int16_t boardX, boardY;
uint16_t grid[N][N];
uint16_t prevGrid[N][N];
uint32_t score, best, prevScore;
bool canUndo;
bool wonReached;
bool bestDirty;
bool mergedMask[N][N];
int8_t popRow, popCol;
uint32_t popUntilMs;
bool popActive;
bool popGrown;

// Slide animation state
AnimTile animTiles[N * N];
int animCount;
bool animHoriz;
bool laneMoved[N];
int16_t laneMinP[N], laneMaxP[N];  // tight pixel sub-span along each moved lane
int animStep;
uint32_t animLastMs;
uint16_t animAfter[N][N];
uint32_t animPoints;

State state;
Tuning tuning;

int16_t slotPos(int idx) { return GAP + idx * (CELL + GAP); }
int16_t cellX(int c) { return boardX + slotPos(c); }
int16_t cellY(int r) { return boardY + slotPos(r); }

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

void drawTileTo(Arduino_GFX &dst, int16_t x, int16_t y, uint16_t v, bool highlight = false, int16_t inset = 0) {
  uint16_t bg, fg;
  tileColors(v, bg, fg);

  const int16_t sz = CELL - 2 * inset;
  if (inset > 0) {
    dst.fillRoundRect(x, y, CELL, CELL, TILE_RAD, C_TILE_0);
  }
  dst.fillRoundRect(x + inset, y + inset, sz, sz, max<int16_t>(2, TILE_RAD - inset / 3), bg);
  if (highlight) {
    dst.drawRoundRect(x + inset, y + inset, sz, sz, TILE_RAD, C_WHITE);
    dst.drawRoundRect(x + inset + 1, y + inset + 1, sz - 2, sz - 2, TILE_RAD - 1, C_WHITE);
  }
  if (v == 0 || inset >= 10) return;

  char buf[8];
  snprintf(buf, sizeof(buf), "%u", v);
  const int len = strlen(buf);
  const uint8_t textSz = len <= 2 ? 3 : 2;
  const int16_t visW = (len * 6 - 1) * textSz;
  const int16_t visH = 7 * textSz;
  dst.setTextSize(textSz);
  dst.setTextColor(fg, bg);
  dst.setCursor(x + (CELL - visW) / 2, y + (CELL - visH) / 2);
  dst.print(buf);
}

// Atomically renders a single 49x49 cell via ScratchCanvas (zero text blink).
void drawCell(int r, int c, bool highlight = false, int16_t inset = 0) {
  ScratchCanvas sc(CELL, CELL);
  sc.fillRect(0, 0, CELL, CELL, C_BOARD);
  drawTileTo(sc, 0, 0, grid[r][c], highlight, inset);
  sc.push(cellX(c), cellY(r));
}

// Atomically renders one full settled row (211x49) or col (49x211) via ScratchCanvas.
void drawSettledLane(int lane, bool horiz) {
  ScratchCanvas sc(horiz ? BOARD_SZ : CELL, horiz ? CELL : BOARD_SZ);
  sc.fillRect(0, 0, sc.width(), sc.height(), C_BOARD);
  for (int i = 0; i < N; i++) {
    const int r = horiz ? lane : i;
    const int c = horiz ? i : lane;
    const bool isPop = popActive && r == popRow && c == popCol;
    const bool hi = popActive && (isPop || mergedMask[r][c]);
    const int16_t inset = (isPop && !popGrown) ? 7 : 0;
    const int16_t pos = slotPos(i);
    drawTileTo(sc, horiz ? pos : 0, horiz ? 0 : pos, grid[r][c], hi, inset);
  }
  sc.push(horiz ? boardX : cellX(lane), horiz ? cellY(lane) : boardY);
}

void drawBoard() {
  gfx->fillRoundRect(boardX, boardY, BOARD_SZ, BOARD_SZ, 6, C_BOARD);
  for (int r = 0; r < N; r++) drawSettledLane(r, true);
}

void clearHighlights() {
  if (!popActive) return;
  popActive = false;
  if (popRow >= 0) {
    drawCell(popRow, popCol, false);
    popRow = popCol = -1;
  }
  for (int r = 0; r < N; r++) {
    for (int c = 0; c < N; c++) {
      if (mergedMask[r][c]) {
        mergedMask[r][c] = false;
        drawCell(r, c, false);
      }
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
    popActive = true;
    popGrown = false;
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

// Slides a 4-cell line toward index 0, recording source -> destination index for animation.
bool planLine(const uint16_t in[N], uint16_t out[N], int8_t destIdx[N], bool mergedOut[N], uint32_t &points) {
  for (int i = 0; i < N; i++) {
    out[i] = 0;
    destIdx[i] = -1;
    mergedOut[i] = false;
  }
  int srcIdx[N];
  int cnt = 0;
  for (int i = 0; i < N; i++) {
    if (in[i]) srcIdx[cnt++] = i;
  }

  int w = 0;
  for (int i = 0; i < cnt; i++) {
    const int s0 = srcIdx[i];
    if (i + 1 < cnt && in[s0] == in[srcIdx[i + 1]]) {
      const int s1 = srcIdx[i + 1];
      out[w] = in[s0] * 2;
      points += out[w];
      destIdx[s0] = w;
      destIdx[s1] = w;
      mergedOut[w] = true;
      w++;
      i++;
    } else {
      out[w] = in[s0];
      destIdx[s0] = w;
      w++;
    }
  }

  for (int i = 0; i < N; i++) {
    if (in[i] != out[i]) return true;
  }
  return false;
}

void finishAnimation(uint32_t now) {
  memcpy(grid, animAfter, sizeof(grid));
  score += animPoints;
  if (score > best) {
    best = score;
    bestDirty = true;
  }

  spawnTile(now, true);
  for (int r = 0; r < N; r++) {
    for (int c = 0; c < N; c++) {
      if (mergedMask[r][c]) {
        popActive = true;
        popUntilMs = now + POP_MS;
      }
    }
  }

  drawHud();
  // Seamlessly repaint ONLY the moved lanes + spawned cell via ScratchCanvas (no full-board wipe!).
  bool popDrawn = false;
  for (int lane = 0; lane < N; lane++) {
    if (!laneMoved[lane]) continue;
    drawSettledLane(lane, animHoriz);
    if (popRow >= 0 && ((animHoriz && popRow == lane) || (!animHoriz && popCol == lane))) {
      popDrawn = true;
    }
  }
  if (popRow >= 0 && !popDrawn) {
    drawCell(popRow, popCol, true, 7);
  }
  state = PLAYING;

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
          return;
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
}

void stepAnimation(uint32_t now) {
  if (now - animLastMs < STEP_MS) return;
  animLastMs = now;

  if (animStep >= SLIDE_STEPS) {
    finishAnimation(now);
    return;
  }

  const float ease = kSlideFracs[animStep++];

  // Composite only the tight moved sub-span [minP..maxP) of each moved row/col in ScratchCanvas.
  for (int lane = 0; lane < N; lane++) {
    if (!laneMoved[lane]) continue;
    const int16_t minP = laneMinP[lane];
    const int16_t span = laneMaxP[lane] - minP;
    if (span <= 0) continue;

    ScratchCanvas sc(animHoriz ? span : CELL, animHoriz ? CELL : span);
    sc.fillRect(0, 0, sc.width(), sc.height(), C_BOARD);
    for (int i = 0; i < N; i++) {
      const int16_t sp = slotPos(i);
      if (sp + CELL <= minP || sp >= minP + span) continue;
      sc.fillRoundRect(animHoriz ? (sp - minP) : 0, animHoriz ? 0 : (sp - minP), CELL, CELL, TILE_RAD, C_TILE_0);
    }
    // Draw moving tiles first, then stationary merge targets on top.
    for (int pass = 0; pass < 2; pass++) {
      for (int i = 0; i < animCount; i++) {
        const AnimTile &t = animTiles[i];
        if (t.lane != lane) continue;
        if ((pass == 0) != t.moves) continue;
        const int16_t pos = t.p0 + (int16_t)lroundf((t.p1 - t.p0) * ease);
        if (pos + CELL <= minP || pos >= minP + span) continue;
        drawTileTo(sc, animHoriz ? (pos - minP) : 0, animHoriz ? 0 : (pos - minP), t.val, false);
      }
    }
    sc.push(animHoriz ? (boardX + minP) : cellX(lane), animHoriz ? cellY(lane) : (boardY + minP));
  }
}

bool startMove(int dr, int dc, uint32_t now) {
  clearHighlights();
  memset(animAfter, 0, sizeof(animAfter));
  memset(mergedMask, 0, sizeof(mergedMask));
  memset(laneMoved, 0, sizeof(laneMoved));
  animCount = 0;
  animPoints = 0;
  animHoriz = (dc != 0);
  bool moved = false;

  if (animHoriz) {  // LEFT (-1) or RIGHT (+1)
    for (int r = 0; r < N; r++) {
      uint16_t in[N], out[N];
      int8_t destIdx[N];
      bool mOut[N];
      for (int i = 0; i < N; i++) in[i] = dc < 0 ? grid[r][i] : grid[r][N - 1 - i];
      if (planLine(in, out, destIdx, mOut, animPoints)) {
        moved = true;
        laneMoved[r] = true;
      }
      for (int i = 0; i < N; i++) {
        const int cDst = dc < 0 ? i : (N - 1 - i);
        animAfter[r][cDst] = out[i];
        mergedMask[r][cDst] = mOut[i];
        if (in[i] && destIdx[i] >= 0) {
          const int cSrc = dc < 0 ? i : (N - 1 - i);
          const int cTarget = dc < 0 ? destIdx[i] : (N - 1 - destIdx[i]);
          AnimTile &t = animTiles[animCount++];
          t.val = in[i];
          t.lane = r;
          t.p0 = slotPos(cSrc);
          t.p1 = slotPos(cTarget);
          t.dstSlot = cTarget;
          t.moves = (cSrc != cTarget);
        }
      }
    }
  } else {  // UP (-1) or DOWN (+1)
    for (int c = 0; c < N; c++) {
      uint16_t in[N], out[N];
      int8_t destIdx[N];
      bool mOut[N];
      for (int i = 0; i < N; i++) in[i] = dr < 0 ? grid[i][c] : grid[N - 1 - i][c];
      if (planLine(in, out, destIdx, mOut, animPoints)) {
        moved = true;
        laneMoved[c] = true;
      }
      for (int i = 0; i < N; i++) {
        const int rDst = dr < 0 ? i : (N - 1 - i);
        animAfter[rDst][c] = out[i];
        mergedMask[rDst][c] = mOut[i];
        if (in[i] && destIdx[i] >= 0) {
          const int rSrc = dr < 0 ? i : (N - 1 - i);
          const int rTarget = dr < 0 ? destIdx[i] : (N - 1 - destIdx[i]);
          AnimTile &t = animTiles[animCount++];
          t.val = in[i];
          t.lane = c;
          t.p0 = slotPos(rSrc);
          t.p1 = slotPos(rTarget);
          t.dstSlot = rTarget;
          t.moves = (rSrc != rTarget);
        }
      }
    }
  }
  if (!moved) return false;

  // Compute tight sub-span [laneMinP..laneMaxP) for each moved lane to minimize SPI bytes.
  for (int lane = 0; lane < N; lane++) {
    laneMinP[lane] = BOARD_SZ;
    laneMaxP[lane] = 0;
  }
  for (int i = 0; i < animCount; i++) {
    const AnimTile &t = animTiles[i];
    if (!t.moves) continue;
    const int16_t lo = min(t.p0, t.p1);
    const int16_t hi = max(t.p0, t.p1) + CELL;
    if (lo < laneMinP[t.lane]) laneMinP[t.lane] = lo;
    if (hi > laneMaxP[t.lane]) laneMaxP[t.lane] = hi;
  }

  memcpy(prevGrid, grid, sizeof(grid));
  prevScore = score;
  canUndo = true;

  animStep = 0;
  animLastMs = now - STEP_MS;  // immediately draw first moved frame (no wasted u=0 frame!)
  state = ANIMATING;
  stepAnimation(now);
  return true;
}

void undo() {
  if (!canUndo) return;
  clearHighlights();
  uint16_t old[N][N];
  memcpy(old, grid, sizeof(grid));
  memcpy(grid, prevGrid, sizeof(grid));
  score = prevScore;
  canUndo = false;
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
  memset(mergedMask, 0, sizeof(mergedMask));
  score = 0;
  best = Storage::getU32(bestKey(BEST_KEY), 0);
  canUndo = false;
  wonReached = false;
  bestDirty = false;
  popRow = popCol = -1;
  popActive = false;
  popGrown = true;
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
    if (state == ANIMATING) finishAnimation(now);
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
      clearHighlights();
      drawBoard();
    }
    return true;
  }

  if (state == ANIMATING) {
    if (Input::anyDpadPressed() || Input::actionClick()) {
      finishAnimation(now);
      if (state != PLAYING) return true;
    } else {
      stepAnimation(now);
      return true;
    }
  }

  if (popActive) {
    if ((int32_t)(now - popUntilMs) >= 0) {
      clearHighlights();
    } else if (!popGrown && popRow >= 0 && (int32_t)(now - (popUntilMs - POP_MS + 55)) >= 0) {
      popGrown = true;
      drawCell(popRow, popCol, true, 0);
    }
  }

  if (Input::actionClick()) {
    undo();
    return true;
  }

  if (Input::pressed(BTN_LEFT))       startMove(0, -1, now);
  else if (Input::pressed(BTN_RIGHT)) startMove(0, +1, now);
  else if (Input::pressed(BTN_UP))    startMove(-1, 0, now);
  else if (Input::pressed(BTN_DOWN))  startMove(+1, 0, now);
  return true;
}
