#include "hal.h"
#include "games.h"

namespace {
constexpr int     COLS       = 4;
constexpr int     ROWS       = 2;
constexpr int     PER_PAGE   = COLS * ROWS;  // 8 game icons per page
constexpr int16_t CARD_W     = 58;
constexpr int16_t CARD_H     = 82;
constexpr int16_t GAP_X      = 6;
constexpr int16_t GAP_Y      = 8;
constexpr int16_t TOP_X0     = 15;   // 4 cards: 4*58 + 3*6 = 250 px (x = 15..265)
constexpr int16_t GRID_Y0    = 24;
constexpr int16_t CARD_RAD   = 7;
constexpr int16_t PILL_X     = TOP_X0;
constexpr int16_t PILL_Y     = 204;
constexpr int16_t PILL_W     = COLS * CARD_W + (COLS - 1) * GAP_X;  // 250 px
constexpr int16_t PILL_H     = 26;

constexpr uint32_t BL_REPEAT_DELAY_MS = 300;
constexpr uint32_t BL_REPEAT_RATE_MS  = 100;

const char *const kDifficultyNames[DIFFICULTY_COUNT] = {"EASY", "NORMAL", "HARD"};
const uint16_t kDifficultyColors[DIFFICULTY_COUNT] = {C_GREEN, C_YELLOW, C_RED};

Difficulty currentDifficulty = NORMAL;
bool difficultyLoaded = false;
int selected = 0;         // 0..kGameCount-1 = game cards, kGameCount = difficulty pill
int curPage = 0;          // 0-based page currently displayed
int lastGameSel = 0;      // remembered when moving down to difficulty pill
int shownBacklight = -1;
bool backlightChanged = false;
int8_t blHoldDir = 0;
uint32_t blNextRepeatMs = 0;

int pageCount() { return (kGameCount + PER_PAGE - 1) / PER_PAGE; }
int pageStart(int p) { return p * PER_PAGE; }
int pageEnd(int p) { return min(kGameCount, (p + 1) * PER_PAGE); }

void cardPos(int localIdx, int16_t &x, int16_t &y) {
  const int col = localIdx % COLS;
  const int row = localIdx / COLS;
  x = TOP_X0 + col * (CARD_W + GAP_X);
  y = GRID_Y0 + row * (CARD_H + GAP_Y);
}

void drawSnakeIcon(int16_t cx, int16_t cy) {
  const int16_t s = 7;
  const int16_t segs[][2] = {
    {-21, 9}, {-14, 9}, {-7, 9}, {-7, 2}, {-7, -5}, {0, -5},
  };
  for (const auto &p : segs) {
    gfx->fillRoundRect(cx + p[0], cy + p[1], s, s, 2, C_DKGREEN);
  }
  const int16_t hx = cx + 2, hy = cy - 6;
  gfx->fillRoundRect(hx, hy, 9, 9, 2, C_GREEN);
  gfx->fillRect(hx + 5, hy + 2, 2, 2, C_WHITE);
  gfx->fillRect(hx + 5, hy + 5, 2, 2, C_WHITE);
  gfx->drawFastHLine(hx + 9, hy + 4, 2, C_RED);
  const int16_t ax = cx + 17, ay = cy - 1;
  gfx->fillCircle(ax, ay, 5, C_RED);
  gfx->fillRect(ax - 1, ay - 7, 2, 2, C_GREEN);
  gfx->drawPixel(ax - 2, ay - 2, C_WHITE);
}

void drawBreakoutIcon(int16_t cx, int16_t cy) {
  const uint16_t rowCols[3] = {C_RED, C_ORANGE, C_YELLOW};
  const int16_t bw = 10, bh = 5, g = 2;
  const int16_t x0 = cx - (4 * bw + 3 * g) / 2;
  const int16_t y0 = cy - 20;
  for (int r = 0; r < 3; r++) {
    for (int c = 0; c < 4; c++) {
      if (r == 2 && c == 2) continue;
      gfx->fillRect(x0 + c * (bw + g), y0 + r * (bh + g), bw, bh, rowCols[r]);
    }
  }
  gfx->fillRect(cx + 5, cy + 4, 5, 5, C_WHITE);
  gfx->fillRect(cx + 1, cy + 10, 3, 3, C_GREY);
  gfx->fillRoundRect(cx - 13, cy + 16, 26, 5, 2, C_CYAN);
}

void drawFlappyIcon(int16_t cx, int16_t cy) {
  const int16_t px = cx + 8;
  gfx->fillRect(px + 2, cy - 21, 9, 10, C_DKGREEN);
  gfx->fillRect(px,     cy - 11, 13, 5, C_GREEN);
  gfx->fillRect(px,     cy + 8,  13, 5, C_GREEN);
  gfx->fillRect(px + 2, cy + 13, 9, 10, C_DKGREEN);

  const int16_t bx = cx - 21, by = cy - 6;
  gfx->fillRoundRect(bx, by, 15, 13, 3, C_YELLOW);
  gfx->fillRect(bx + 14, by + 4, 5, 4, C_ORANGE);
  gfx->fillRect(bx + 9, by + 2, 4, 4, C_WHITE);
  gfx->fillRect(bx + 11, by + 3, 2, 2, C_BLACK);
  gfx->fillRoundRect(bx + 2, by + 6, 6, 4, 2, C_ORANGE);
}

void draw2048Icon(int16_t cx, int16_t cy) {
  const int16_t t = 18, g = 3;
  const int16_t f = 2 * t + 3 * g;
  const int16_t x0 = cx - f / 2, y0 = cy - f / 2 + 1;
  gfx->fillRoundRect(x0, y0, f, f, 4, 0x4208);

  struct MiniTile { uint16_t bg; uint16_t fg; const char *txt; uint8_t sz; };
  const MiniTile tiles[4] = {
    {0xEF5D,   C_BLACK, "2",  2},
    {0xFFE8,   C_BLACK, "4",  2},
    {C_ORANGE, C_WHITE, "8",  2},
    {C_RED,    C_WHITE, "16", 1},
  };
  for (int i = 0; i < 4; i++) {
    const int16_t tx = x0 + g + (i % 2) * (t + g);
    const int16_t ty = y0 + g + (i / 2) * (t + g);
    const MiniTile &m = tiles[i];
    gfx->fillRoundRect(tx, ty, t, t, 3, m.bg);
    const int len = strlen(m.txt);
    const int16_t visW = (len * 6 - 1) * m.sz;
    const int16_t visH = 7 * m.sz;
    Ui::text(tx + (t - visW) / 2, ty + (t - visH) / 2, m.sz, m.fg, m.bg, m.txt);
  }
}

void drawFroggerIcon(int16_t cx, int16_t cy) {
  const int16_t x0 = cx - 22, w = 44;
  gfx->fillRect(x0, cy - 21, w, 11, 0x0017);
  gfx->fillRoundRect(x0 + 4, cy - 19, 22, 7, 2, 0x8200);
  gfx->fillRect(x0 + 7, cy - 17, 16, 2, 0xA320);

  gfx->fillRect(x0, cy - 10, w, 14, 0x2104);
  for (int16_t dx = 3; dx < w - 3; dx += 10) gfx->drawFastHLine(x0 + dx, cy - 10, 5, C_GREY);
  gfx->fillRoundRect(x0 + 22, cy - 8, 17, 10, 2, C_RED);
  gfx->fillRect(x0 + 25, cy - 6, 4, 6, C_NAVY);
  gfx->fillRect(x0 + 22, cy - 6, 2, 2, C_WHITE);
  gfx->fillRect(x0 + 22, cy - 2, 2, 2, C_WHITE);

  gfx->fillRect(x0, cy + 4, w, 18, 0x0320);
  const int16_t fx = cx - 8, fy = cy + 6;
  gfx->fillRect(fx,      fy + 3, 2, 4, C_DKGREEN);
  gfx->fillRect(fx + 14, fy + 3, 2, 4, C_DKGREEN);
  gfx->fillRect(fx,      fy + 9, 2, 4, C_DKGREEN);
  gfx->fillRect(fx + 14, fy + 9, 2, 4, C_DKGREEN);
  gfx->fillRoundRect(fx + 2, fy + 2, 12, 12, 3, C_GREEN);
  gfx->fillRect(fx + 3,  fy + 1, 4, 4, C_WHITE);
  gfx->fillRect(fx + 9,  fy + 1, 4, 4, C_WHITE);
  gfx->fillRect(fx + 4,  fy + 2, 2, 2, C_BLACK);
  gfx->fillRect(fx + 10, fy + 2, 2, 2, C_BLACK);
}

void drawTetrisIcon(int16_t cx, int16_t cy) {
  auto blk = [](int16_t x, int16_t y, uint16_t col) {
    gfx->fillRect(x, y, 9, 9, C_BLACK);
    gfx->fillRect(x + 1, y + 1, 7, 7, col);
    gfx->drawFastHLine(x + 1, y + 1, 6, C_WHITE);
  };
  const int16_t x0 = cx - 22, y0 = cy - 21;
  blk(x0 + 18, y0,      0xF81F);
  blk(x0 + 9,  y0 + 9,  0xF81F);
  blk(x0 + 18, y0 + 9,  0xF81F);
  blk(x0 + 27, y0 + 9,  0xF81F);

  blk(x0,      y0 + 32, C_CYAN);
  blk(x0 + 9,  y0 + 32, C_CYAN);
  blk(x0 + 18, y0 + 32, C_CYAN);
  blk(x0 + 27, y0 + 32, C_CYAN);
  blk(x0 + 36, y0 + 32, C_ORANGE);
  blk(x0 + 36, y0 + 23, C_ORANGE);
  blk(x0,      y0 + 23, C_YELLOW);
  blk(x0 + 9,  y0 + 23, C_YELLOW);
}

void drawPacmanIcon(int16_t cx, int16_t cy, uint16_t bg) {
  gfx->drawFastHLine(cx - 22, cy - 18, 44, 0x02BF);
  gfx->drawFastHLine(cx - 22, cy - 17, 44, 0x02BF);
  gfx->drawFastHLine(cx - 22, cy + 18, 44, 0x02BF);
  gfx->drawFastHLine(cx - 22, cy + 19, 44, 0x02BF);

  const int16_t px = cx - 10, py = cy;
  gfx->fillCircle(px, py, 11, C_YELLOW);
  gfx->fillTriangle(px, py, px + 12, py - 8, px + 12, py + 8, bg);
  gfx->fillRect(px - 1, py - 7, 2, 2, C_BLACK);
  gfx->fillCircle(cx + 4, py, 2, 0xFFE8);

  const int16_t gx = cx + 16, gy = cy;
  gfx->fillCircle(gx, gy - 2, 6, C_RED);
  gfx->fillRect(gx - 6, gy - 2, 13, 9, C_RED);
  gfx->fillRect(gx - 4, gy + 5, 2, 2, bg);
  gfx->fillRect(gx + 2, gy + 5, 2, 2, bg);
  gfx->fillRect(gx - 4, gy - 4, 3, 3, C_WHITE);
  gfx->fillRect(gx + 1, gy - 4, 3, 3, C_WHITE);
  gfx->drawPixel(gx - 4, gy - 3, C_BLACK);
  gfx->drawPixel(gx + 1, gy - 3, C_BLACK);
}

void drawInvadersIcon(int16_t cx, int16_t cy) {
  static const uint8_t kCrab[5] = {0x24, 0x7E, 0x5A, 0x7E, 0x42};
  const int16_t ax = cx - 10, ay = cy - 20;
  for (int r = 0; r < 5; r++) {
    for (int c = 0; c < 7; c++) {
      if (kCrab[r] & (0x40u >> c)) gfx->fillRect(ax + c * 3, ay + r * 3, 3, 3, 0xF81F);
    }
  }
  gfx->fillRect(cx - 1, cy - 1, 2, 10, C_YELLOW);
  gfx->fillRect(cx - 11, cy + 16, 22, 5, C_GREEN);
  gfx->fillRect(cx - 7,  cy + 14, 14, 3, C_GREEN);
  gfx->fillRect(cx - 1,  cy + 11, 2,  4, C_CYAN);
}

void drawRacerIcon(int16_t cx, int16_t cy) {
  // Mini Pole Position scene: sky, green grass, perspective road, red F1 car.
  const int16_t x0 = cx - 22, w = 44;
  gfx->fillRect(x0, cy - 21, w, 14, 0x34DF);
  gfx->fillCircle(cx + 13, cy - 15, 4, C_YELLOW);
  gfx->fillRect(x0, cy - 7, w, 29, 0x0520);
  // Perspective asphalt + curbs
  gfx->fillTriangle(cx - 6, cy - 7, cx + 6, cy - 7, cx - 21, cy + 22, 0x3186);
  gfx->fillTriangle(cx + 6, cy - 7, cx - 21, cy + 22, cx + 21, cy + 22, 0x3186);
  gfx->drawLine(cx - 6, cy - 7, cx - 21, cy + 22, C_RED);
  gfx->drawLine(cx + 6, cy - 7, cx + 21, cy + 22, C_WHITE);
  gfx->drawFastVLine(cx, cy - 4, 4, C_WHITE);
  gfx->drawFastVLine(cx, cy + 3, 5, C_WHITE);
  // Red F1 car at bottom
  gfx->fillRect(cx - 13, cy + 11, 5, 9, C_BLACK);
  gfx->fillRect(cx + 8,  cy + 11, 5, 9, C_BLACK);
  gfx->fillRect(cx - 8,  cy + 9,  16, 10, C_RED);
  gfx->fillRect(cx - 2,  cy + 9,  4,  10, C_WHITE);
  gfx->fillRect(cx - 11, cy + 10, 22, 3,  C_WHITE);
  gfx->fillRect(cx - 2,  cy + 6,  4,  4,  C_YELLOW);
}

void drawTopBar() {
  gfx->fillRect(0, 0, gfx->width(), GRID_Y0 - 2, C_BLACK);

  char left[24];
  if (selected < kGameCount) {
    snprintf(left, sizeof(left), "BEST %lu",
             (unsigned long)Storage::getU32(bestKey(kGames[selected].bestKey), 0));
  } else {
    snprintf(left, sizeof(left), "DIFFICULTY");
  }
  Ui::text(PILL_X, 8, 1, C_GREY, C_BLACK, left);

  // Visual page dots centred in the top bar whenever there are multiple pages.
  const int pages = pageCount();
  if (pages > 1) {
    const int16_t step = 12;
    const int16_t x0 = gfx->width() / 2 - (pages - 1) * step / 2;
    for (int p = 0; p < pages; p++) {
      if (p == curPage) gfx->fillCircle(x0 + p * step, 11, 3, C_YELLOW);
      else gfx->drawCircle(x0 + p * step, 11, 3, C_DKGREY);
    }
  }

  char right[20];
  snprintf(right, sizeof(right), "LIGHT %3d%%", Hal::backlight() * 100 / BL_MAX);
  Ui::text(PILL_X + PILL_W - Ui::textWidth(right, 1), 8, 1, C_GREY, C_BLACK, right);
  shownBacklight = Hal::backlight();
}

void drawPageArrows() {
  const int16_t ay = GRID_Y0 + CARD_H + GAP_Y / 2;
  gfx->fillRect(0, ay - 8, TOP_X0 - 1, 16, C_BLACK);
  gfx->fillRect(TOP_X0 + PILL_W + 1, ay - 8, gfx->width() - (TOP_X0 + PILL_W + 1), 16, C_BLACK);
  if (curPage > 0) {
    gfx->fillTriangle(4, ay, 11, ay - 6, 11, ay + 6, C_GREY);
  }
  if (curPage + 1 < pageCount()) {
    gfx->fillTriangle(gfx->width() - 5, ay, gfx->width() - 12, ay - 6, gfx->width() - 12, ay + 6, C_GREY);
  }
}

void drawGameCard(int i) {
  if (i < pageStart(curPage) || i >= pageEnd(curPage)) return;
  int16_t x, y;
  cardPos(i - pageStart(curPage), x, y);
  const bool sel = (i == selected);
  const uint16_t bg = sel ? C_NAVY : C_BLACK;

  gfx->fillRoundRect(x, y, CARD_W, CARD_H, CARD_RAD, bg);
  if (sel) {
    gfx->drawRoundRect(x, y, CARD_W, CARD_H, CARD_RAD, C_YELLOW);
    gfx->drawRoundRect(x + 1, y + 1, CARD_W - 2, CARD_H - 2, CARD_RAD - 1, C_YELLOW);
    gfx->drawRoundRect(x + 2, y + 2, CARD_W - 4, CARD_H - 4, CARD_RAD - 2, C_YELLOW);
  } else {
    gfx->drawRoundRect(x, y, CARD_W, CARD_H, CARD_RAD, C_DKGREY);
  }

  const int16_t cx = x + CARD_W / 2;
  const int16_t cy = y + 34;
  switch (i) {
    case 0: drawSnakeIcon(cx, cy); break;
    case 1: drawBreakoutIcon(cx, cy); break;
    case 2: drawFlappyIcon(cx, cy); break;
    case 3: draw2048Icon(cx, cy); break;
    case 4: drawFroggerIcon(cx, cy); break;
    case 5: drawTetrisIcon(cx, cy); break;
    case 6: drawPacmanIcon(cx, cy, bg); break;
    case 7: drawInvadersIcon(cx, cy); break;
    case 8: drawRacerIcon(cx, cy); break;
  }

  const char *name = kGames[i].name;
  Ui::text(x + (CARD_W - Ui::textWidth(name, 1)) / 2, y + CARD_H - 13, 1, sel ? C_YELLOW : C_GREY, bg, name);
}

void drawGridPage() {
  gfx->fillRect(0, GRID_Y0, gfx->width(), PILL_Y - GRID_Y0, C_BLACK);
  for (int i = pageStart(curPage); i < pageEnd(curPage); i++) {
    drawGameCard(i);
  }
  drawPageArrows();
}

void drawDifficultyPill() {
  const bool sel = (selected == kGameCount);
  const uint16_t bg = sel ? C_NAVY : C_BLACK;
  const uint16_t col = kDifficultyColors[currentDifficulty];

  gfx->fillRoundRect(PILL_X, PILL_Y, PILL_W, PILL_H, 7, bg);
  if (sel) {
    gfx->drawRoundRect(PILL_X, PILL_Y, PILL_W, PILL_H, 7, C_YELLOW);
    gfx->drawRoundRect(PILL_X + 1, PILL_Y + 1, PILL_W - 2, PILL_H - 2, 6, C_YELLOW);
  } else {
    gfx->drawRoundRect(PILL_X, PILL_Y, PILL_W, PILL_H, 7, C_DKGREY);
  }

  for (int i = 0; i < DIFFICULTY_COUNT; i++) {
    const int16_t dx = PILL_X + 20 + i * 20;
    const int16_t dy = PILL_Y + PILL_H / 2;
    if (i <= (int)currentDifficulty) {
      gfx->fillCircle(dx, dy, 6, col);
    } else {
      gfx->drawCircle(dx, dy, 6, C_DKGREY);
    }
  }

  char buf[16];
  snprintf(buf, sizeof(buf), sel ? "< %s >" : "%s", kDifficultyNames[currentDifficulty]);
  Ui::text(PILL_X + PILL_W - 14 - Ui::textWidth(buf, 2), PILL_Y + 5, 2, col, bg, buf);
}

void select(int next) {
  if (next == selected) return;
  const int old = selected;
  const int oldPage = curPage;
  selected = next;
  if (selected < kGameCount) {
    curPage = selected / PER_PAGE;
    lastGameSel = selected;
  }

  if (curPage != oldPage) {
    drawGridPage();
    if (old == kGameCount || selected == kGameCount) drawDifficultyPill();
  } else {
    if (old < kGameCount) drawGameCard(old);
    else drawDifficultyPill();
    if (selected < kGameCount) drawGameCard(selected);
    else drawDifficultyPill();
  }
  drawTopBar();
}

void changeDifficulty(int step) {
  currentDifficulty = (Difficulty)((currentDifficulty + step + DIFFICULTY_COUNT) % DIFFICULTY_COUNT);
  Storage::putU32("difficulty", currentDifficulty);
  Serial.printf("Difficulty: %s\n", kDifficultyNames[currentDifficulty]);
  drawDifficultyPill();
  drawTopBar();
}
}  // namespace

Difficulty difficulty() {
  if (!difficultyLoaded) {
    currentDifficulty = (Difficulty)min<uint32_t>(Storage::getU32("difficulty", NORMAL), HARD);
    difficultyLoaded = true;
  }
  return currentDifficulty;
}

const char *difficultyName(Difficulty d) { return kDifficultyNames[d]; }

const char *bestKey(const char *base) {
  static char key[16];  // NVS keys are limited to 15 characters
  static const char *const kSuffix[DIFFICULTY_COUNT] = {"_e", "", "_h"};
  snprintf(key, sizeof(key), "%s%s", base, kSuffix[difficulty()]);
  return key;
}

void menuBegin() {
  difficulty();
  backlightChanged = false;
  blHoldDir = 0;
  if (selected < kGameCount) curPage = selected / PER_PAGE;
  gfx->fillScreen(C_BLACK);
  drawTopBar();
  drawGridPage();
  drawDifficultyPill();
}

int menuUpdate(uint32_t now) {
  if (Input::held(BTN_ACTION)) {
    int8_t step = 0;
    if (Input::pressed(BTN_UP)) {
      step = +1;
      blHoldDir = +1;
      blNextRepeatMs = now + BL_REPEAT_DELAY_MS;
    } else if (Input::pressed(BTN_DOWN)) {
      step = -1;
      blHoldDir = -1;
      blNextRepeatMs = now + BL_REPEAT_DELAY_MS;
    } else if (blHoldDir != 0) {
      bool stillHeld = blHoldDir > 0 ? Input::held(BTN_UP) : Input::held(BTN_DOWN);
      if (!stillHeld) {
        blHoldDir = 0;
      } else if ((int32_t)(now - blNextRepeatMs) >= 0) {
        step = blHoldDir;
        blNextRepeatMs = now + BL_REPEAT_RATE_MS;
      }
    }
    if (step != 0) {
      Hal::setBacklight(Hal::backlight() + step * BL_STEP);
      backlightChanged = true;
      Input::consumeAction();
    }
    if (shownBacklight != Hal::backlight()) drawTopBar();
    return -1;
  }

  blHoldDir = 0;
  if (backlightChanged) {
    Storage::putU32("backlight", Hal::backlight());  // save once on release
    backlightChanged = false;
  }
  if (shownBacklight != Hal::backlight()) drawTopBar();

  if (selected < kGameCount) {
    const int start = pageStart(curPage);
    const int end = pageEnd(curPage);
    const int local = selected - start;
    const int row = local / COLS;
    const int col = local % COLS;
    const int pages = pageCount();

    if (Input::pressed(BTN_RIGHT)) {
      if (col + 1 < COLS && selected + 1 < end) {
        select(selected + 1);
      } else if (pages > 1) {
        const int nextPage = (curPage + 1) % pages;
        const int target = pageStart(nextPage) + row * COLS;
        select(target < pageEnd(nextPage) ? target : pageStart(nextPage));
      } else {
        select(start + row * COLS);
      }
    } else if (Input::pressed(BTN_LEFT)) {
      if (col > 0) {
        select(selected - 1);
      } else if (pages > 1) {
        const int prevPage = (curPage + pages - 1) % pages;
        const int target = pageStart(prevPage) + row * COLS + (COLS - 1);
        select(min(target, pageEnd(prevPage) - 1));
      } else {
        select(min(start + row * COLS + (COLS - 1), end - 1));
      }
    } else if (Input::pressed(BTN_DOWN)) {
      if (row == 0 && selected + COLS < end) {
        select(selected + COLS);
      } else {
        lastGameSel = selected;
        select(kGameCount);
      }
    } else if (Input::pressed(BTN_UP)) {
      if (row == 1) {
        select(selected - COLS);
      } else {
        lastGameSel = selected;
        select(kGameCount);
      }
    }
    if (Input::actionClick()) return selected;
    return -1;
  }

  // On the difficulty pill
  if (Input::pressed(BTN_LEFT)) changeDifficulty(-1);
  if (Input::pressed(BTN_RIGHT) || Input::actionClick()) changeDifficulty(+1);
  if (Input::pressed(BTN_UP) || Input::pressed(BTN_DOWN)) select(lastGameSel);
  return -1;
}
