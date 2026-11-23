/*
  hwtest — breadboard bring-up test for the tiny-console prototype.

  Board : ESP32-C3 Super Mini, Arduino-ESP32 core 3.x
  Build : FQBN esp32:esp32:esp32c3:CDCOnBoot=cdc  (Arduino IDE: "ESP32C3 Dev Module", USB CDC On Boot: Enabled)
  Libs  : "GFX Library for Arduino" (Arduino_GFX) >= 1.5

  Boot: display self-test (colour fills, then edge border + corner markers),
  then a live status screen for the D-pad, rotary encoder and backlight.
  Every event is also logged to Serial (USB CDC, 115200) so the inputs can be
  checked even if the display isn't working.
*/

#include <Arduino.h>
#include <Arduino_GFX_Library.h>

// =====================================================================
//  DISPLAY CONFIG  —  NOT YET CONFIRMED. Adjust if the self-test looks wrong.
// =====================================================================
// Driver: uncomment exactly one.
#define TFT_DRIVER_ST7789
// #define TFT_DRIVER_ST7735
// #define TFT_DRIVER_GC9A01
// #define TFT_DRIVER_ILI9341

// Panel: 1.69" 240x280 ST7789V2 (rounded glass corners).
constexpr int16_t  TFT_WIDTH    = 240;  // panel pixels at rotation 0
constexpr int16_t  TFT_HEIGHT   = 280;
constexpr uint8_t  TFT_ROTATION = 1;    // 0..3, each step turns the image 90° clockwise (1 = 280x240 landscape)
constexpr bool     TFT_IPS      = true; // colour inversion; colours look negative (red shows cyan)? flip this
// Controller RAM offsets. The ST7789 has 240x320 RAM: a 240x280 panel is centred
// in it (row offset 20 for every rotation); a 240x240 panel uses 0,0 / 0,80.
// Border cut off on one side and noise on the opposite side means these are wrong.
constexpr uint8_t  TFT_COL_OFFSET1 = 0;
constexpr uint8_t  TFT_ROW_OFFSET1 = 20;
constexpr uint8_t  TFT_COL_OFFSET2 = 0;
constexpr uint8_t  TFT_ROW_OFFSET2 = 20;
constexpr int16_t  TFT_CORNER_INSET = 10;  // keeps corner markers / title clear of the rounded corners
constexpr uint32_t TFT_SPI_HZ   = 20000000;  // conservative for jumper wires; try 40 MHz once stable

// =====================================================================
//  PIN MAP
// =====================================================================
constexpr uint8_t PIN_TFT_SCLK = 5;
constexpr uint8_t PIN_TFT_MOSI = 6;
constexpr uint8_t PIN_TFT_RST  = 7;
constexpr uint8_t PIN_TFT_DC   = 8;   // also drives the Super Mini's onboard LED, so it flickers during SPI traffic
constexpr uint8_t PIN_TFT_CS   = 9;
constexpr uint8_t PIN_TFT_BLK  = 10;

constexpr uint8_t PIN_ENC_CLK  = 2;
constexpr uint8_t PIN_ENC_DT   = 1;
constexpr uint8_t PIN_ENC_SW   = 0;

constexpr uint8_t PIN_BTN_UP    = 21;
constexpr uint8_t PIN_BTN_RIGHT = 4;
constexpr uint8_t PIN_BTN_DOWN  = 3;
constexpr uint8_t PIN_BTN_LEFT  = 20;

// =====================================================================
//  INPUT / BACKLIGHT TUNING
// =====================================================================
constexpr uint32_t DEBOUNCE_MS = 25;

// Quadrature transitions per mechanical detent. KY-040 is normally 4 (one full
// cycle per click, resting at CLK=DT=HIGH). Set to 2 if one click counts as 2 steps.
constexpr uint8_t ENC_TRANSITIONS_PER_DETENT = 4;
constexpr bool    ENC_REVERSE = false;  // set true if clockwise counts down

constexpr uint32_t BL_PWM_HZ   = 5000;
constexpr uint8_t  BL_PWM_BITS = 8;
constexpr int      BL_STEP     = 15;    // per detent while the encoder switch is held
constexpr int      BL_MAX      = 255;

// RGB565 colours (defined locally so we don't depend on library colour macro names)
constexpr uint16_t C_BLACK  = 0x0000;
constexpr uint16_t C_WHITE  = 0xFFFF;
constexpr uint16_t C_RED    = 0xF800;
constexpr uint16_t C_GREEN  = 0x07E0;
constexpr uint16_t C_BLUE   = 0x001F;
constexpr uint16_t C_YELLOW = 0xFFE0;
constexpr uint16_t C_CYAN   = 0x07FF;
constexpr uint16_t C_GREY   = 0x8410;
constexpr uint16_t C_DKGREY = 0x2104;

// =====================================================================
//  DISPLAY OBJECTS
// =====================================================================
// SPI on custom pins via the GPIO matrix; MISO unused. If the backlight comes on
// but nothing is drawn, try the generic bus instead:
//   Arduino_DataBus *bus = new Arduino_HWSPI(PIN_TFT_DC, PIN_TFT_CS, PIN_TFT_SCLK, PIN_TFT_MOSI, GFX_NOT_DEFINED);
Arduino_DataBus *bus = new Arduino_ESP32SPI(PIN_TFT_DC, PIN_TFT_CS, PIN_TFT_SCLK, PIN_TFT_MOSI, GFX_NOT_DEFINED, FSPI);

#if defined(TFT_DRIVER_ST7789)
Arduino_GFX *gfx = new Arduino_ST7789(bus, PIN_TFT_RST, TFT_ROTATION, TFT_IPS, TFT_WIDTH, TFT_HEIGHT,
                                      TFT_COL_OFFSET1, TFT_ROW_OFFSET1, TFT_COL_OFFSET2, TFT_ROW_OFFSET2);
#elif defined(TFT_DRIVER_ST7735)
Arduino_GFX *gfx = new Arduino_ST7735(bus, PIN_TFT_RST, TFT_ROTATION, TFT_IPS, TFT_WIDTH, TFT_HEIGHT,
                                      TFT_COL_OFFSET1, TFT_ROW_OFFSET1, TFT_COL_OFFSET2, TFT_ROW_OFFSET2);
#elif defined(TFT_DRIVER_GC9A01)
Arduino_GFX *gfx = new Arduino_GC9A01(bus, PIN_TFT_RST, TFT_ROTATION, TFT_IPS, TFT_WIDTH, TFT_HEIGHT,
                                      TFT_COL_OFFSET1, TFT_ROW_OFFSET1, TFT_COL_OFFSET2, TFT_ROW_OFFSET2);
#elif defined(TFT_DRIVER_ILI9341)
Arduino_GFX *gfx = new Arduino_ILI9341(bus, PIN_TFT_RST, TFT_ROTATION, TFT_IPS);  // fixed 240x320
#else
#error "Select a TFT_DRIVER_* in the display config section"
#endif

// =====================================================================
//  BUTTONS (polled, software debounced, active LOW)
// =====================================================================
enum ButtonId { BTN_UP, BTN_RIGHT, BTN_DOWN, BTN_LEFT, BTN_ENC_SW, BTN_COUNT };

struct Button {
  const char *name;
  uint8_t pin;
  bool pressed;          // debounced state
  bool rawPressed;       // last raw reading
  uint32_t lastChangeMs; // when the raw reading last changed
};

Button buttons[BTN_COUNT] = {
  {"UP", PIN_BTN_UP},
  {"RIGHT", PIN_BTN_RIGHT},
  {"DOWN", PIN_BTN_DOWN},
  {"LEFT", PIN_BTN_LEFT},
  {"ENC SW", PIN_ENC_SW},
};

// Returns true when the debounced state changes.
bool updateButton(Button &b, uint32_t now) {
  bool raw = digitalRead(b.pin) == LOW;
  if (raw != b.rawPressed) {
    b.rawPressed = raw;
    b.lastChangeMs = now;
  }
  if (raw != b.pressed && now - b.lastChangeMs >= DEBOUNCE_MS) {
    b.pressed = raw;
    return true;
  }
  return false;
}

// =====================================================================
//  ROTARY ENCODER (interrupt-driven quadrature state machine)
// =====================================================================
// Indexed by (prev << 2) | curr, where state = (CLK << 1) | DT.
// Valid single-bit transitions give +1/-1; no change and invalid double jumps
// (missed edge or bounce) give 0, so contact bounce cancels itself out.
static const int8_t kQuadTable[16] = {
   0, -1, +1,  0,
  +1,  0,  0, -1,
  -1,  0,  0, +1,
   0, +1, -1,  0,
};

volatile int32_t encDetents = 0;  // written only by the ISR; 32-bit aligned reads are atomic
static uint8_t encPrev = 0b11;
static int8_t encAccum = 0;

void IRAM_ATTR onEncoderEdge() {
  uint8_t curr = (digitalRead(PIN_ENC_CLK) << 1) | digitalRead(PIN_ENC_DT);
  if (curr == encPrev) return;
  encAccum += kQuadTable[(encPrev << 2) | curr];
  encPrev = curr;

  // Commit a step only when the encoder is back at a detent rest position, and
  // only if it travelled at least half a detent in one direction.
  bool atRest = curr == 0b11 || (ENC_TRANSITIONS_PER_DETENT == 2 && curr == 0b00);
  if (atRest) {
    const int8_t half = ENC_TRANSITIONS_PER_DETENT / 2;
    if (encAccum >= half) encDetents = encDetents + 1;
    else if (encAccum <= -half) encDetents = encDetents - 1;
    encAccum = 0;
  }
}

// =====================================================================
//  APP STATE
// =====================================================================
int32_t encSeen = 0;        // encDetents value already processed
int32_t encPosition = 0;
int8_t encLastDir = 0;      // +1 CW, -1 CCW, 0 none yet
uint32_t encClicks = 0;
bool encSwUsedAsModifier = false;  // turned while held -> release isn't a click
int backlight = BL_MAX;

// What is currently on screen; -1 / sentinel values force the first draw.
struct Shown {
  int8_t btn[4] = {-1, -1, -1, -1};
  int32_t pos = INT32_MIN;
  int8_t dir = 99;
  int8_t sw = -1;
  int64_t clicks = -1;
  int bl = -1;
} shown;

// Layout, computed from the actual screen size in drawStaticLayout().
int16_t W, H;
int16_t padS, padCx, padCy;
int16_t colX;
uint8_t bigText;
int16_t barX, barY, barW, barH;

// =====================================================================
//  BACKLIGHT
// =====================================================================
void setBacklight(int level) {
  backlight = constrain(level, 0, BL_MAX);
  ledcWrite(PIN_TFT_BLK, backlight);
}

// =====================================================================
//  DISPLAY SELF-TEST
// =====================================================================
void runSelfTest() {
  struct Fill { uint16_t color; const char *name; };
  const Fill fills[] = {
    {C_RED, "RED"}, {C_GREEN, "GREEN"}, {C_BLUE, "BLUE"}, {C_WHITE, "WHITE"}, {C_BLACK, "BLACK"},
  };
  for (const Fill &f : fills) {
    Serial.printf("Self-test: fill %s\n", f.name);
    gfx->fillScreen(f.color);
    delay(500);
  }

  W = gfx->width();
  H = gfx->height();
  Serial.printf("Self-test: border at screen edges (%dx%d). All four edges should show a 1px white line.\n", W, H);
  Serial.println("  Corner markers: TL=red, TR=green, BL=blue, BR=yellow.");
  Serial.println("  Edge missing + noise on the opposite side -> fix TFT_*_OFFSET. Whole image mirrored -> rotation/driver.");
  gfx->fillScreen(C_BLACK);
  gfx->drawRect(0, 0, W, H, C_WHITE);
  const int16_t m = 12, in = TFT_CORNER_INSET;
  gfx->fillRect(in, in, m, m, C_RED);
  gfx->fillRect(W - in - m, in, m, m, C_GREEN);
  gfx->fillRect(in, H - in - m, m, m, C_BLUE);
  gfx->fillRect(W - in - m, H - in - m, m, m, C_YELLOW);

  gfx->setTextSize(2);
  gfx->setTextColor(C_WHITE);
  char buf[24];
  snprintf(buf, sizeof(buf), "%dx%d r%d", W, H, TFT_ROTATION);
  gfx->setCursor((W - (int16_t)strlen(buf) * 12) / 2, H / 2 - 20);
  gfx->print(buf);
  gfx->setTextSize(1);
  gfx->setTextColor(C_GREY);
  const char *hint = "check all 4 edges";
  gfx->setCursor((W - (int16_t)strlen(hint) * 6) / 2, H / 2 + 6);
  gfx->print(hint);
  delay(3000);
}

// =====================================================================
//  STATUS SCREEN
// =====================================================================
void padRect(int i, int16_t &x, int16_t &y) {
  switch (i) {
    case BTN_UP:    x = padCx - padS / 2;     y = padCy - padS * 3 / 2; break;
    case BTN_RIGHT: x = padCx + padS / 2;     y = padCy - padS / 2;     break;
    case BTN_DOWN:  x = padCx - padS / 2;     y = padCy + padS / 2;     break;
    default:        x = padCx - padS * 3 / 2; y = padCy - padS / 2;     break;  // LEFT
  }
}

void drawLabel(int16_t x, int16_t y, const char *text) {
  gfx->setTextSize(1);
  gfx->setTextColor(C_GREY, C_BLACK);
  gfx->setCursor(x, y);
  gfx->print(text);
}

void drawStaticLayout() {
  W = gfx->width();
  H = gfx->height();
  padS = min(W, H) / 8;
  padCx = W / 4;
  padCy = 30 + (H - 30 - 48) / 2;
  colX = W / 2 + 4;
  bigText = W >= 240 ? 3 : 2;
  barX = 8;
  barW = W - 16;
  barH = 20;
  barY = H - barH - 8;

  gfx->fillScreen(C_BLACK);
  gfx->setTextSize(2);
  gfx->setTextColor(C_WHITE, C_BLACK);
  gfx->setCursor(6 + TFT_CORNER_INSET, 6);
  gfx->print("HW TEST");
  gfx->drawFastHLine(0, 26, W, C_DKGREY);

  drawLabel(colX, 36, "ENC POS");
  drawLabel(colX, 80, "LAST TURN");
  drawLabel(colX, 114, "ENC SW / CLICKS");
  drawLabel(barX, barY - 12, "BACKLIGHT (SW + turn)");
  gfx->drawRect(barX, barY, barW, barH, C_WHITE);
}

void drawPadButton(int i, bool on) {
  static const char kLetters[] = {'U', 'R', 'D', 'L'};
  int16_t x, y;
  padRect(i, x, y);
  gfx->fillRect(x + 1, y + 1, padS - 2, padS - 2, on ? C_GREEN : C_DKGREY);
  gfx->drawRect(x, y, padS, padS, C_WHITE);
  gfx->setTextSize(2);
  gfx->setTextColor(on ? C_BLACK : C_WHITE);
  gfx->setCursor(x + padS / 2 - 5, y + padS / 2 - 7);
  gfx->print(kLetters[i]);
}

void drawPosition(int32_t pos) {
  char buf[12];
  snprintf(buf, sizeof(buf), "%-6ld", (long)pos);  // fixed width so old digits get overwritten
  gfx->setTextSize(bigText);
  gfx->setTextColor(C_WHITE, C_BLACK);
  gfx->setCursor(colX, 48);
  gfx->print(buf);
}

void drawDirection(int8_t dir) {
  const char *text = dir > 0 ? "CW  >" : dir < 0 ? "CCW <" : "--   ";
  gfx->setTextSize(2);
  gfx->setTextColor(dir == 0 ? C_GREY : C_CYAN, C_BLACK);
  gfx->setCursor(colX, 92);
  gfx->print(text);
}

void drawSwitch(bool on) {
  const int16_t r = 9;
  gfx->fillCircle(colX + r, 136, r - 1, on ? C_GREEN : C_DKGREY);
  gfx->drawCircle(colX + r, 136, r, C_WHITE);
}

void drawClicks(uint32_t clicks) {
  char buf[12];
  snprintf(buf, sizeof(buf), "%-5lu", (unsigned long)clicks);
  gfx->setTextSize(2);
  gfx->setTextColor(C_WHITE, C_BLACK);
  gfx->setCursor(colX + 28, 129);
  gfx->print(buf);
}

void drawBacklight(int level) {
  char buf[16];
  snprintf(buf, sizeof(buf), "%3d/255", level);
  gfx->setTextSize(1);
  gfx->setTextColor(C_WHITE, C_BLACK);
  gfx->setCursor(barX + barW - 7 * 6, barY - 12);
  gfx->print(buf);

  const int16_t innerX = barX + 2, innerW = barW - 4;
  const int16_t filled = (int32_t)innerW * level / BL_MAX;
  if (filled > 0) gfx->fillRect(innerX, barY + 2, filled, barH - 4, C_YELLOW);
  if (filled < innerW) gfx->fillRect(innerX + filled, barY + 2, innerW - filled, barH - 4, C_BLACK);
}

// Redraw only the elements whose value changed since the last frame.
void refreshStatus() {
  for (int i = 0; i < 4; i++) {
    int8_t on = buttons[i].pressed;
    if (shown.btn[i] != on) { drawPadButton(i, on); shown.btn[i] = on; }
  }
  if (shown.pos != encPosition) { drawPosition(encPosition); shown.pos = encPosition; }
  if (shown.dir != encLastDir) { drawDirection(encLastDir); shown.dir = encLastDir; }
  int8_t sw = buttons[BTN_ENC_SW].pressed;
  if (shown.sw != sw) { drawSwitch(sw); shown.sw = sw; }
  if (shown.clicks != encClicks) { drawClicks(encClicks); shown.clicks = encClicks; }
  if (shown.bl != backlight) { drawBacklight(backlight); shown.bl = backlight; }
}

// =====================================================================
//  EVENT HANDLING
// =====================================================================
void handleButtons(uint32_t now) {
  for (int i = 0; i < BTN_COUNT; i++) {
    Button &b = buttons[i];
    if (!updateButton(b, now)) continue;

    if (i != BTN_ENC_SW) {
      Serial.printf("%s %s\n", b.name, b.pressed ? "pressed" : "released");
    } else if (b.pressed) {
      encSwUsedAsModifier = false;
      Serial.println("ENC SW pressed");
    } else if (encSwUsedAsModifier) {
      Serial.println("ENC SW released (used for brightness, not counted as a click)");
    } else {
      encClicks++;
      Serial.printf("ENC SW released -> click #%lu\n", (unsigned long)encClicks);
    }
  }
}

void handleEncoder() {
  int32_t detents = encDetents;
  int32_t delta = detents - encSeen;
  encSeen = detents;
  if (ENC_REVERSE) delta = -delta;
  if (delta == 0) return;

  const int8_t step = delta > 0 ? 1 : -1;
  for (int32_t i = 0; i != delta; i += step) {
    if (buttons[BTN_ENC_SW].pressed) {
      encSwUsedAsModifier = true;
      setBacklight(backlight + step * BL_STEP);
      Serial.printf("BL %s -> %d/255\n", step > 0 ? "up" : "down", backlight);
    } else {
      encPosition += step;
      encLastDir = step;
      Serial.printf("ENC %+d (pos %ld)\n", step, (long)encPosition);
    }
  }
}

// =====================================================================
//  SETUP / LOOP
// =====================================================================
void printBootReport() {
  Serial.println();
  Serial.println("=== tiny-console hardware test ===");
#if defined(TFT_DRIVER_ST7789)
  const char *driver = "ST7789";
#elif defined(TFT_DRIVER_ST7735)
  const char *driver = "ST7735";
#elif defined(TFT_DRIVER_GC9A01)
  const char *driver = "GC9A01";
#else
  const char *driver = "ILI9341";
#endif
  Serial.printf("Display: %s %dx%d rot %d ips %d offsets %d,%d / %d,%d @ %lu Hz\n", driver, TFT_WIDTH,
                TFT_HEIGHT, TFT_ROTATION, TFT_IPS, TFT_COL_OFFSET1, TFT_ROW_OFFSET1, TFT_COL_OFFSET2,
                TFT_ROW_OFFSET2, (unsigned long)TFT_SPI_HZ);
  Serial.printf("TFT pins: SCLK=%d MOSI=%d RST=%d DC=%d CS=%d BLK=%d\n", PIN_TFT_SCLK, PIN_TFT_MOSI,
                PIN_TFT_RST, PIN_TFT_DC, PIN_TFT_CS, PIN_TFT_BLK);

  // Idle levels catch wiring faults: every input should read 1 with nothing pressed.
  Serial.println("Idle input levels (expect 1 with nothing pressed/turning):");
  for (const Button &b : buttons) {
    Serial.printf("  %-6s GPIO%-2d = %d%s\n", b.name, b.pin, digitalRead(b.pin),
                  digitalRead(b.pin) ? "" : "   <-- LOW at idle: check wiring / short to GND");
  }
  Serial.printf("  ENC CLK GPIO%-2d = %d\n", PIN_ENC_CLK, digitalRead(PIN_ENC_CLK));
  Serial.printf("  ENC DT  GPIO%-2d = %d\n", PIN_ENC_DT, digitalRead(PIN_ENC_DT));
}

void setup() {
  Serial.setTxBufferSize(2048);  // default USB CDC buffer is small and drops the boot report burst
  Serial.begin(115200);
  uint32_t start = millis();
  while (!Serial && millis() - start < 3000) delay(10);  // give the USB CDC host a moment to attach

  for (Button &b : buttons) pinMode(b.pin, INPUT_PULLUP);
  pinMode(PIN_ENC_CLK, INPUT_PULLUP);  // KY-040 has its own 10k pull-ups; these are harmless backup
  pinMode(PIN_ENC_DT, INPUT_PULLUP);
  delay(5);
  printBootReport();

  uint32_t now = millis();
  for (Button &b : buttons) {
    b.pressed = b.rawPressed = digitalRead(b.pin) == LOW;
    b.lastChangeMs = now;
  }

  encPrev = (digitalRead(PIN_ENC_CLK) << 1) | digitalRead(PIN_ENC_DT);
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_CLK), onEncoderEdge, CHANGE);
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_DT), onEncoderEdge, CHANGE);

  if (!ledcAttach(PIN_TFT_BLK, BL_PWM_HZ, BL_PWM_BITS)) {
    Serial.println("ERROR: ledcAttach failed for backlight pin");
  }
  setBacklight(BL_MAX);

  if (!gfx->begin(TFT_SPI_HZ)) {
    Serial.println("ERROR: gfx->begin() failed (check driver selection / SPI pins)");
  }
  runSelfTest();
  drawStaticLayout();
  refreshStatus();

  Serial.println("Ready. Press buttons / turn the encoder. Hold ENC SW + turn = backlight.");
}

void loop() {
  handleButtons(millis());
  handleEncoder();
  refreshStatus();
  delay(2);
}
