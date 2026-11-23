/*
  tiny-console — a pocket game console on the ESP32-C3 Super Mini.

  Board : ESP32-C3 Super Mini, Arduino-ESP32 core 3.x
  Build : FQBN esp32:esp32:esp32c3:CDCOnBoot=cdc,FlashMode=dio
          (Arduino IDE: "ESP32C3 Dev Module", USB CDC On Boot: Enabled, Flash Mode: DIO)
  Libs  : "GFX Library for Arduino" (Arduino_GFX) >= 1.5

  Controls
    Menu     : turn knob or UP/DOWN to select, click knob or RIGHT to play,
               hold knob + turn to change brightness
    In game  : click knob = pause (Breakout: launch ball), hold knob = back to menu
    Snake    : D-pad steers
    Breakout : knob moves the paddle
*/

#include "hal.h"
#include "games.h"

const Game kGames[] = {
  {"SNAKE", "best_snake", snakeBegin, snakeUpdate},
  {"BREAKOUT", "best_brk", breakoutBegin, breakoutUpdate},
};
const int kGameCount = sizeof(kGames) / sizeof(kGames[0]);

static int activeGame = -1;  // -1 = menu

void setup() {
  Serial.setTxBufferSize(2048);
  Serial.begin(115200);
  randomSeed(esp_random());
  Hal::begin();
  Serial.println("tiny-console ready");
  menuBegin();
}

void loop() {
  uint32_t now = millis();
  Input::update(now);

  if (activeGame < 0) {
    int pick = menuUpdate(now);
    if (pick >= 0) {
      activeGame = pick;
      Serial.printf("Starting %s\n", kGames[pick].name);
      Input::clear();
      kGames[pick].begin();
    }
  } else if (!kGames[activeGame].update(now)) {
    Serial.printf("Leaving %s\n", kGames[activeGame].name);
    activeGame = -1;
    Input::clear();
    menuBegin();
  }
  delay(1);
}
