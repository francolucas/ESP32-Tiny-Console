#pragma once
#include <Arduino_GFX_Library.h>
#include "config.h"

extern Arduino_GFX *gfx;

enum Btn : uint8_t { BTN_UP, BTN_RIGHT, BTN_DOWN, BTN_LEFT, BTN_ACTION, BTN_COUNT };

namespace Hal {
constexpr int SCRATCH_PIXELS = 10500;  // 21 KB shared RGB565 scratch buffer (e.g. 280x28, 211x49, 280x16)
extern uint16_t scratchBuf[SCRATCH_PIXELS];

void begin();                 // pins, backlight, display, storage
void setBacklight(int level); // clamped to BL_MIN..BL_MAX
int backlight();
}

// Lightweight offscreen RGB565 canvas backed by Hal::scratchBuf for flicker-free compositing.
class ScratchCanvas : public Arduino_GFX {
public:
  ScratchCanvas(int16_t w, int16_t h) : Arduino_GFX(w, h), _buf(Hal::scratchBuf) {}
  bool begin(int32_t = GFX_NOT_DEFINED) override { return true; }
  void writePixelPreclipped(int16_t x, int16_t y, uint16_t color) override {
    _buf[y * _width + x] = color;
  }
  void writeFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color) override {
    if (x < 0 || x >= _width || h <= 0) return;
    int16_t y0 = max<int16_t>(0, y), y1 = min<int16_t>(_height, y + h);
    uint16_t *p = &_buf[y0 * _width + x];
    for (int16_t cy = y0; cy < y1; cy++, p += _width) *p = color;
  }
  void writeFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color) override {
    if (y < 0 || y >= _height || w <= 0) return;
    int16_t x0 = max<int16_t>(0, x), x1 = min<int16_t>(_width, x + w);
    uint16_t *p = &_buf[y * _width + x0];
    for (int16_t cx = x0; cx < x1; cx++) *p++ = color;
  }
  void writeFillRectPreclipped(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) override {
    for (int16_t cy = 0; cy < h; cy++) {
      uint16_t *p = &_buf[(y + cy) * _width + x];
      for (int16_t cx = 0; cx < w; cx++) *p++ = color;
    }
  }
  void push(int16_t dstX, int16_t dstY) {
    gfx->draw16bitRGBBitmap(dstX, dstY, _buf, _width, _height);
  }
private:
  uint16_t *_buf;
};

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
