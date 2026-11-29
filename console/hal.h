#pragma once
#include <Arduino_GFX_Library.h>
#include "config.h"

extern Arduino_GFX *gfx;

enum Btn : uint8_t { BTN_UP, BTN_RIGHT, BTN_DOWN, BTN_LEFT, BTN_ACTION, BTN_COUNT };

namespace Hal {
void begin();                 // pins, backlight, display, storage
void setBacklight(int level); // clamped to BL_MIN..BL_MAX
int backlight();
}

namespace Input {
void update(uint32_t now);    // call once per loop; events below are valid until the next call
bool held(Btn b);
bool pressed(Btn b);          // went down during the last update
bool released(Btn b);         // went up during the last update
bool anyDpadPressed();
bool actionClick();           // action button released before LONG_PRESS_MS, without being consumed
bool actionLongPress();       // fires once when the action button has been held for LONG_PRESS_MS
void consumeAction();         // suppress click/long-press for the current hold (e.g. brightness modifier)
void clear();                 // drop pending edges and the current button press (use when changing screens)
}

namespace Storage {
uint32_t getU32(const char *key, uint32_t def);
void putU32(const char *key, uint32_t value);
}

namespace Ui {
int16_t textWidth(const char *text, uint8_t size);
void text(int16_t x, int16_t y, uint8_t size, uint16_t fg, uint16_t bg, const char *text);
void textCentered(int16_t y, uint8_t size, uint16_t fg, uint16_t bg, const char *text);
// Bordered box in the middle of the screen with up to three centred lines.
void dialog(const char *title, uint16_t titleColor, const char *line1, const char *line2);
}
