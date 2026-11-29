#include "hal.h"
#include "games.h"

namespace {
constexpr int16_t ITEM_X = 30;
constexpr int16_t ITEM_Y0 = 62;
constexpr int16_t ITEM_H = 36;
constexpr int16_t ITEM_GAP = 8;
constexpr uint32_t BL_REPEAT_DELAY_MS = 300;
constexpr uint32_t BL_REPEAT_RATE_MS  = 100;

const char *const kDifficultyNames[DIFFICULTY_COUNT] = {"EASY", "NORMAL", "HARD"};
const uint16_t kDifficultyColors[DIFFICULTY_COUNT] = {C_GREEN, C_YELLOW, C_RED};

Difficulty currentDifficulty = NORMAL;
bool difficultyLoaded = false;
int selected = 0;             // 0..kGameCount-1 = games, kGameCount = difficulty row
int shownBacklight = -1;
bool backlightChanged = false;
int8_t blHoldDir = 0;         // +1 UP, -1 DOWN while holding Action
uint32_t blNextRepeatMs = 0;

int itemCount() { return kGameCount + 1; }

void drawItem(int i) {
  const int16_t w = gfx->width() - 2 * ITEM_X;
  const int16_t y = ITEM_Y0 + i * (ITEM_H + ITEM_GAP);
  const bool sel = i == selected;
  const uint16_t bg = sel ? C_NAVY : C_BLACK;

  gfx->fillRect(ITEM_X, y, w, ITEM_H, bg);
  gfx->drawRect(ITEM_X, y, w, ITEM_H, sel ? C_YELLOW : C_DKGREY);

  if (i == kGameCount) {  // difficulty row
    Ui::text(ITEM_X + 14, y + 11, 2, sel ? C_YELLOW : C_WHITE, bg, "LEVEL");
    const char *name = kDifficultyNames[currentDifficulty];
    char buf[16];
    snprintf(buf, sizeof(buf), sel ? "< %s >" : "%s", name);
    Ui::text(ITEM_X + w - 12 - Ui::textWidth(buf, 2), y + 11, 2, kDifficultyColors[currentDifficulty], bg, buf);
    return;
  }

  Ui::text(ITEM_X + 14, y + 11, 2, sel ? C_YELLOW : C_WHITE, bg, kGames[i].name);
  char best[20];
  snprintf(best, sizeof(best), "BEST %lu", (unsigned long)Storage::getU32(bestKey(kGames[i].bestKey), 0));
  Ui::text(ITEM_X + w - 12 - Ui::textWidth(best, 1), y + 15, 1, C_GREY, bg, best);
}

void drawBacklight() {
  char buf[28];
  snprintf(buf, sizeof(buf), "LIGHT %3d%% (HOLD + U/D)", Hal::backlight() * 100 / BL_MAX);
  Ui::textCentered(gfx->height() - 22, 1, C_GREY, C_BLACK, buf);
  shownBacklight = Hal::backlight();
}

void select(int i) {
  i = (i % itemCount() + itemCount()) % itemCount();  // wrap around
  if (i == selected) return;
  int old = selected;
  selected = i;
  drawItem(old);
  drawItem(selected);
}

void changeDifficulty(int step) {
  currentDifficulty = (Difficulty)((currentDifficulty + step + DIFFICULTY_COUNT) % DIFFICULTY_COUNT);
  Storage::putU32("difficulty", currentDifficulty);
  Serial.printf("Difficulty: %s\n", kDifficultyNames[currentDifficulty]);
  for (int i = 0; i < itemCount(); i++) drawItem(i);  // best scores change with the difficulty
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
  Ui::textCentered(18, 3, C_CYAN, C_BLACK, "TINY CONSOLE");
  gfx->drawFastHLine(40, 48, gfx->width() - 80, C_DKGREY);
  for (int i = 0; i < itemCount(); i++) drawItem(i);
  Ui::textCentered(gfx->height() - 40, 1, C_GREY, C_BLACK, "D-PAD: MOVE   BTN: PLAY");
  drawBacklight();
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
  } else {
    blHoldDir = 0;
    if (backlightChanged) {
      Storage::putU32("backlight", Hal::backlight());  // save once on release
      backlightChanged = false;
    }
    if (Input::pressed(BTN_UP)) select(selected - 1);
    if (Input::pressed(BTN_DOWN)) select(selected + 1);
  }
  if (shownBacklight != Hal::backlight()) drawBacklight();

  if (selected == kGameCount) {
    if (Input::actionClick() || Input::pressed(BTN_RIGHT)) changeDifficulty(+1);
    if (Input::pressed(BTN_LEFT)) changeDifficulty(-1);
    return -1;
  }
  if (Input::actionClick() || Input::pressed(BTN_RIGHT)) return selected;
  return -1;
}
