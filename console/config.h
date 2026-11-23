#pragma once
#include <Arduino.h>

// =====================================================================
//  DISPLAY — 1.69" 240x280 ST7789V2, confirmed with hwtest
// =====================================================================
constexpr int16_t  TFT_WIDTH        = 240;  // panel pixels at rotation 0
constexpr int16_t  TFT_HEIGHT       = 280;
constexpr uint8_t  TFT_ROTATION     = 1;    // 280x240 landscape
constexpr bool     TFT_IPS          = true;
constexpr uint8_t  TFT_COL_OFFSET1  = 0;    // 280 rows centred in the 320-row controller RAM
constexpr uint8_t  TFT_ROW_OFFSET1  = 20;
constexpr uint8_t  TFT_COL_OFFSET2  = 0;
constexpr uint8_t  TFT_ROW_OFFSET2  = 20;
constexpr uint32_t TFT_SPI_HZ       = 20000000;
constexpr int16_t  TFT_CORNER_INSET = 10;   // keep important pixels clear of the rounded glass corners

// =====================================================================
//  PIN MAP
// =====================================================================
constexpr uint8_t PIN_TFT_SCLK = 5;
constexpr uint8_t PIN_TFT_MOSI = 6;
constexpr uint8_t PIN_TFT_RST  = 7;
constexpr uint8_t PIN_TFT_DC   = 8;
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
//  INPUT / BACKLIGHT
// =====================================================================
constexpr uint32_t DEBOUNCE_MS   = 25;
constexpr uint32_t LONG_PRESS_MS = 2000;  // hold the encoder switch this long to leave a game (long, so kids don't quit by accident)
constexpr uint8_t  ENC_TRANSITIONS_PER_DETENT = 4;
constexpr bool     ENC_REVERSE   = false;

constexpr uint32_t BL_PWM_HZ   = 5000;
constexpr uint8_t  BL_PWM_BITS = 8;
constexpr int      BL_MIN      = 15;      // never fully dark, so the menu stays visible
constexpr int      BL_MAX      = 255;
constexpr int      BL_STEP     = 15;

// =====================================================================
//  COLOURS (RGB565)
// =====================================================================
constexpr uint16_t C_BLACK  = 0x0000;
constexpr uint16_t C_WHITE  = 0xFFFF;
constexpr uint16_t C_RED    = 0xF800;
constexpr uint16_t C_ORANGE = 0xFD20;
constexpr uint16_t C_YELLOW = 0xFFE0;
constexpr uint16_t C_GREEN  = 0x07E0;
constexpr uint16_t C_DKGREEN = 0x03E0;
constexpr uint16_t C_CYAN   = 0x07FF;
constexpr uint16_t C_BLUE   = 0x001F;
constexpr uint16_t C_NAVY   = 0x000F;
constexpr uint16_t C_GREY   = 0x8410;
constexpr uint16_t C_DKGREY = 0x2104;
