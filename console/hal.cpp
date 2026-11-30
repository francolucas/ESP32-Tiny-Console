#include "hal.h"
#include <Preferences.h>

// =====================================================================
//  DISPLAY
// =====================================================================
static Arduino_DataBus *bus = new Arduino_ESP32SPI(PIN_TFT_DC, PIN_TFT_CS, PIN_TFT_SCLK, PIN_TFT_MOSI,
                                                   GFX_NOT_DEFINED, FSPI);
Arduino_GFX *gfx = new Arduino_ST7789(bus, PIN_TFT_RST, TFT_ROTATION, TFT_IPS, TFT_WIDTH, TFT_HEIGHT,
                                      TFT_COL_OFFSET1, TFT_ROW_OFFSET1, TFT_COL_OFFSET2, TFT_ROW_OFFSET2);

// =====================================================================
//  HAL
// =====================================================================
uint16_t Hal::scratchBuf[Hal::SCRATCH_PIXELS];
static Preferences prefs;
static int blLevel = BL_MAX;

namespace Input { void begin(); }

void Hal::begin() {
  prefs.begin("console", false);
  Input::begin();

  ledcAttach(PIN_TFT_BLK, BL_PWM_HZ, BL_PWM_BITS);
  setBacklight(Storage::getU32("backlight", BL_MAX));

  if (!gfx->begin(TFT_SPI_HZ)) Serial.println("ERROR: display init failed");
  gfx->fillScreen(C_BLACK);
}

void Hal::setBacklight(int level) {
  blLevel = constrain(level, BL_MIN, BL_MAX);
  ledcWrite(PIN_TFT_BLK, blLevel);
}

int Hal::backlight() { return blLevel; }

// =====================================================================
//  INPUT
// =====================================================================
namespace {
struct Button {
  uint8_t pin;
  bool pressed;          // debounced state
  bool rawPressed;
  uint32_t lastChangeMs;
};

Button buttons[BTN_COUNT] = {{PIN_BTN_UP}, {PIN_BTN_RIGHT}, {PIN_BTN_DOWN}, {PIN_BTN_LEFT}, {PIN_BTN_ACTION}};
uint8_t pressedEdges = 0;   // bit per Btn
uint8_t releasedEdges = 0;
uint32_t actionDownMs = 0;
bool actionConsumed = false; // current press already turned into a long press / modifier / screen change
bool clickEvent = false;
bool longEvent = false;
}  // namespace

void Input::begin() {
  uint32_t now = millis();
  for (Button &b : buttons) {
    pinMode(b.pin, INPUT_PULLUP);
  }
  delay(5);
  for (Button &b : buttons) {
    b.pressed = b.rawPressed = digitalRead(b.pin) == LOW;
    b.lastChangeMs = now;
  }
  actionConsumed = buttons[BTN_ACTION].pressed;  // ignore a button already held at boot
}

void Input::update(uint32_t now) {
  pressedEdges = releasedEdges = 0;
  clickEvent = longEvent = false;

  for (int i = 0; i < BTN_COUNT; i++) {
    Button &b = buttons[i];
    bool raw = digitalRead(b.pin) == LOW;
    if (raw != b.rawPressed) {
      b.rawPressed = raw;
      b.lastChangeMs = now;
    }
    if (raw == b.pressed || now - b.lastChangeMs < DEBOUNCE_MS) continue;
    b.pressed = raw;
    if (raw) pressedEdges |= 1 << i;
    else releasedEdges |= 1 << i;
  }

  Button &act = buttons[BTN_ACTION];
  if (pressedEdges & (1 << BTN_ACTION)) {
    actionDownMs = now;
    actionConsumed = false;
  }
  if (act.pressed && !actionConsumed && now - actionDownMs >= LONG_PRESS_MS) {
    longEvent = true;
    actionConsumed = true;
  }
  if ((releasedEdges & (1 << BTN_ACTION)) && !actionConsumed) clickEvent = true;
}

bool Input::held(Btn b) { return buttons[b].pressed; }
bool Input::pressed(Btn b) { return pressedEdges & (1 << b); }
bool Input::released(Btn b) { return releasedEdges & (1 << b); }
bool Input::anyDpadPressed() { return pressedEdges & 0x0F; }
bool Input::actionClick() { return clickEvent; }
bool Input::actionLongPress() { return longEvent; }
void Input::consumeAction() { actionConsumed = true; }

void Input::clear() {
  pressedEdges = releasedEdges = 0;
  clickEvent = longEvent = false;
  actionConsumed = true;  // a button press in progress must not click on the new screen
}

// =====================================================================
//  STORAGE (NVS, survives power-off)
// =====================================================================
uint32_t Storage::getU32(const char *key, uint32_t def) { return prefs.getUInt(key, def); }
void Storage::putU32(const char *key, uint32_t value) { prefs.putUInt(key, value); }

// =====================================================================
//  UI HELPERS (built-in 6x8 font, scaled)
// =====================================================================
int16_t Ui::textWidth(const char *text, uint8_t size) { return strlen(text) * 6 * size; }

void Ui::text(int16_t x, int16_t y, uint8_t size, uint16_t fg, uint16_t bg, const char *text) {
  gfx->setTextSize(size);
  gfx->setTextColor(fg, bg);
  gfx->setCursor(x, y);
  gfx->print(text);
}

void Ui::textCentered(int16_t y, uint8_t size, uint16_t fg, uint16_t bg, const char *text) {
  Ui::text((gfx->width() - textWidth(text, size)) / 2, y, size, fg, bg, text);
}

void Ui::dialog(const char *title, uint16_t titleColor, const char *line1, const char *line2) {
  const int16_t w = 220, h = 96;
  const int16_t x = (gfx->width() - w) / 2, y = (gfx->height() - h) / 2 + 10;
  gfx->fillRect(x, y, w, h, C_BLACK);
  gfx->drawRect(x, y, w, h, C_WHITE);
  gfx->drawRect(x + 2, y + 2, w - 4, h - 4, C_DKGREY);
  Ui::textCentered(y + 14, 3, titleColor, C_BLACK, title);
  if (line1) Ui::textCentered(y + 50, 2, C_WHITE, C_BLACK, line1);
  if (line2) Ui::textCentered(y + 76, 1, C_GREY, C_BLACK, line2);
}
