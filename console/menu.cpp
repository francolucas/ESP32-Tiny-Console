#include "hal.h"
#include "games.h"

namespace {
constexpr int16_t CARD_W     = 76;
constexpr int16_t CARD_H     = 82;
constexpr int16_t GAP_X      = 8;
constexpr int16_t GAP_Y      = 8;
constexpr int16_t TOP_X0     = 18;   // 3 cards: 3*76 + 2*8 = 244 px (x = 18..262)
constexpr int16_t GRID_Y0    = 24;
constexpr int16_t CARD_RAD   = 8;
constexpr int16_t PILL_X     = TOP_X0;
constexpr int16_t PILL_Y     = 204;
constexpr int16_t PILL_W     = 3 * CARD_W + 2 * GAP_X;  // 244 px
constexpr int16_t PILL_H     = 26;

constexpr uint32_t BL_REPEAT_DELAY_MS = 300;
constexpr uint32_t BL_REPEAT_RATE_MS  = 100;

const char *const kDifficultyNames[DIFFICULTY_COUNT] = {"EASY", "NORMAL", "HARD"};
const uint16_t kDifficultyColors[DIFFICULTY_COUNT] = {C_GREEN, C_YELLOW, C_RED};

Difficulty currentDifficulty = NORMAL;
bool difficultyLoaded = false;
int selected = 0;         // 0..5 = 3x2 game cards, 6 (kGameCount) = difficulty pill
int lastCol = 0;          // 0..2 remembered when moving to difficulty pill
int shownBacklight = -1;
bool backlightChanged = false;
int8_t blHoldDir = 0;
uint32_t blNextRepeatMs = 0;

void cardPos(int i, int16_t &x, int16_t &y) {
  const int col = i % 3, row = i / 3;
  x = TOP_X0 + col * (CARD_W + GAP_X);
  y = GRID_Y0 + row * (CARD_H + GAP_Y);
}

void drawSnakeIcon(int16_t cx, int16_t cy) {
  // Winding green snake heading toward a bright red apple.
  const int16_t s = 8;
  const int16_t segs[][2] = {
    {-26, 10}, {-18, 10}, {-10, 10}, {-10, 2}, {-10, -6}, {-2, -6},
  };
  for (const auto &p : segs) {
    gfx->fillRoundRect(cx + p[0], cy + p[1], s, s, 2, C_DKGREEN);
  }
  const int16_t hx = cx + 4, hy = cy - 7;
  gfx->fillRoundRect(hx, hy, 10, 10, 3, C_GREEN);
  gfx->fillRect(hx + 5, hy + 2, 2, 2, C_WHITE);
  gfx->fillRect(hx + 5, hy + 6, 2, 2, C_WHITE);
  gfx->drawFastHLine(hx + 10, hy + 4, 3, C_RED);
  // Apple
  const int16_t ax = cx + 22, ay = cy - 2;
  gfx->fillCircle(ax, ay, 5, C_RED);
  gfx->fillRect(ax - 1, ay - 8, 2, 3, C_GREEN);
  gfx->fillRect(ax + 1, ay - 8, 2, 2, C_GREEN);
  gfx->drawPixel(ax - 2, ay - 2, C_WHITE);
}

void drawBreakoutIcon(int16_t cx, int16_t cy) {
  // Rainbow brick rows, bouncing ball and cyan paddle.
  const uint16_t rowCols[3] = {C_RED, C_ORANGE, C_YELLOW};
  const int16_t bw = 12, bh = 5, g = 2;
  const int16_t x0 = cx - (4 * bw + 3 * g) / 2;
  const int16_t y0 = cy - 20;
  for (int r = 0; r < 3; r++) {
    for (int c = 0; c < 4; c++) {
      if (r == 2 && c == 2) continue;  // broken brick
      gfx->fillRect(x0 + c * (bw + g), y0 + r * (bh + g), bw, bh, rowCols[r]);
    }
  }
  gfx->fillRect(cx + 6, cy + 4, 5, 5, C_WHITE);
  gfx->fillRect(cx + 1, cy + 10, 3, 3, C_GREY);
  gfx->fillRoundRect(cx - 15, cy + 17, 30, 5, 2, C_CYAN);
}

void drawFlappyIcon(int16_t cx, int16_t cy) {
  // Green pipes on the right
  const int16_t px = cx + 10;
  gfx->fillRect(px + 2, cy - 22, 11, 10, C_DKGREEN);
  gfx->fillRect(px,     cy - 12, 15, 5,  C_GREEN);
  gfx->fillRect(px,     cy + 9,  15, 5,  C_GREEN);
  gfx->fillRect(px + 2, cy + 14, 11, 10, C_DKGREEN);

  // Cute yellow pixel bird on the left
  const int16_t bx = cx - 24, by = cy - 7;
  gfx->fillRoundRect(bx, by, 17, 14, 4, C_YELLOW);
  gfx->fillRect(bx + 16, by + 5, 5, 4, C_ORANGE);
  gfx->fillRect(bx + 10, by + 2, 4, 4, C_WHITE);
  gfx->fillRect(bx + 12, by + 4, 2, 2, C_BLACK);
  gfx->fillRoundRect(bx + 2, by + 7, 7, 4, 2, C_ORANGE);
}

void draw2048Icon(int16_t cx, int16_t cy) {
  // Mini 2x2 colourful numbered tile board.
  const int16_t t = 20, g = 3;
  const int16_t f = 2 * t + 3 * g;  // 49 px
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
  // Mini Crossy Road scene: river + log at top, road + red car in middle, frog on grass below.
  const int16_t x0 = cx - 28, w = 56;
  // River + log
  gfx->fillRect(x0, cy - 22, w, 12, 0x0017);
  gfx->fillRoundRect(x0 + 6, cy - 20, 26, 8, 2, 0x8200);
  gfx->fillRect(x0 + 9, cy - 18, 20, 2, 0xA320);
  // Road + red car
  gfx->fillRect(x0, cy - 10, w, 15, 0x2104);
  for (int16_t dx = 4; dx < w - 4; dx += 12) gfx->drawFastHLine(x0 + dx, cy - 10, 6, C_GREY);
  gfx->fillRoundRect(x0 + 30, cy - 8, 20, 11, 2, C_RED);
  gfx->fillRect(x0 + 33, cy - 6, 4, 7, C_NAVY);
  gfx->fillRect(x0 + 30, cy - 6, 2, 2, C_WHITE);
  gfx->fillRect(x0 + 30, cy - 1, 2, 2, C_WHITE);
  // Grass + cute frog ready to hop
  gfx->fillRect(x0, cy + 5, w, 18, 0x0320);
  const int16_t fx = cx - 9, fy = cy + 6;
  gfx->fillRect(fx,      fy + 3, 3, 4, C_DKGREEN);
  gfx->fillRect(fx + 15, fy + 3, 3, 4, C_DKGREEN);
  gfx->fillRect(fx,      fy + 9, 3, 5, C_DKGREEN);
  gfx->fillRect(fx + 15, fy + 9, 3, 5, C_DKGREEN);
  gfx->fillRoundRect(fx + 2, fy + 2, 14, 13, 3, C_GREEN);
  gfx->fillRect(fx + 4,  fy + 1, 4, 4, C_WHITE);
  gfx->fillRect(fx + 10, fy + 1, 4, 4, C_WHITE);
  gfx->fillRect(fx + 5,  fy + 2, 2, 2, C_BLACK);
  gfx->fillRect(fx + 11, fy + 2, 2, 2, C_BLACK);
}

void drawTetrisIcon(int16_t cx, int16_t cy) {
  // Colourful stacked tetrominoes + falling purple T-piece.
  auto blk = [](int16_t x, int16_t y, uint16_t col) {
    gfx->fillRect(x, y, 10, 10, C_BLACK);
    gfx->fillRect(x + 1, y + 1, 8, 8, col);
    gfx->drawFastHLine(x + 1, y + 1, 7, C_WHITE);
  };
  const int16_t x0 = cx - 25, y0 = cy - 22;
  // Falling purple T-piece near top
  blk(x0 + 20, y0,      0xF81F);
  blk(x0 + 10, y0 + 10, 0xF81F);
  blk(x0 + 20, y0 + 10, 0xF81F);
  blk(x0 + 30, y0 + 10, 0xF81F);
  // Bottom stack: cyan I, yellow O, orange L, green S
  blk(x0,      y0 + 34, C_CYAN);
  blk(x0 + 10, y0 + 34, C_CYAN);
  blk(x0 + 20, y0 + 34, C_CYAN);
  blk(x0 + 30, y0 + 34, C_CYAN);
  blk(x0 + 40, y0 + 34, C_ORANGE);
  blk(x0 + 40, y0 + 24, C_ORANGE);
  blk(x0,      y0 + 24, C_YELLOW);
  blk(x0 + 10, y0 + 24, C_YELLOW);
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

  char right[20];
  snprintf(right, sizeof(right), "LIGHT %3d%%", Hal::backlight() * 100 / BL_MAX);
  Ui::text(PILL_X + PILL_W - Ui::textWidth(right, 1), 8, 1, C_GREY, C_BLACK, right);
  shownBacklight = Hal::backlight();
}

void drawGameCard(int i) {
  int16_t x, y;
  cardPos(i, x, y);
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
  }

  const char *name = kGames[i].name;
  Ui::text(x + (CARD_W - Ui::textWidth(name, 1)) / 2, y + CARD_H - 13, 1, sel ? C_YELLOW : C_GREY, bg, name);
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

  // 1, 2 or 3 visual coloured circles so difficulty is readable without words.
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

void drawSlot(int i) {
  if (i < kGameCount) drawGameCard(i);
  else drawDifficultyPill();
}

void select(int next) {
  if (next == selected) return;
  const int old = selected;
  selected = next;
  drawSlot(old);
  drawSlot(selected);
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
  gfx->fillScreen(C_BLACK);
  drawTopBar();
  for (int i = 0; i < kGameCount; i++) drawGameCard(i);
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

  if (selected < kGameCount) {  // 3x2 game grid
    const int row = selected / 3;
    const int col = selected % 3;
    if (Input::pressed(BTN_LEFT)) select(row * 3 + (col + 2) % 3);
    else if (Input::pressed(BTN_RIGHT)) select(row * 3 + (col + 1) % 3);
    else if (Input::pressed(BTN_DOWN)) {
      if (row == 0) {
        select(selected + 3);
      } else {
        lastCol = col;
        select(kGameCount);
      }
    } else if (Input::pressed(BTN_UP)) {
      if (row == 1) {
        select(selected - 3);
      } else {
        lastCol = col;
        select(kGameCount);
      }
    }
    if (Input::actionClick()) return selected;
    return -1;
  }

  // On the difficulty pill
  if (Input::pressed(BTN_LEFT)) changeDifficulty(-1);
  if (Input::pressed(BTN_RIGHT) || Input::actionClick()) changeDifficulty(+1);
  if (Input::pressed(BTN_UP)) select(3 + lastCol);
  if (Input::pressed(BTN_DOWN)) select(lastCol);
  return -1;
}
