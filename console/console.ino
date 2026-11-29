/*
  tiny-console — a pocket game console on the ESP32-C3 Super Mini.

  Board : ESP32-C3 Super Mini, Arduino-ESP32 core 3.x
  Build : FQBN esp32:esp32:esp32c3:CDCOnBoot=cdc,FlashMode=dio
          (Arduino IDE: "ESP32C3 Dev Module", USB CDC On Boot: Enabled, Flash Mode: DIO)
  Libs  : "GFX Library for Arduino" (Arduino_GFX) >= 1.5

  Controls
    Menu     : D-pad UP/DOWN to select, Action button or RIGHT to play,
               hold Action + UP/DOWN to change brightness
    In game  : Action button = pause (Breakout: launch, Flappy: flap), hold Action = back to menu
    Snake    : D-pad steers
    Breakout : D-pad LEFT/RIGHT moves the paddle
    Flappy   : Action button or UP flaps, DOWN pauses
*/

#include "hal.h"
#include "games.h"

const Game kGames[] = {
  {"SNAKE", "best_snake", snakeBegin, snakeUpdate},
  {"BREAKOUT", "best_brk", breakoutBegin, breakoutUpdate},
  {"FLAPPY", "best_flappy", flappyBegin, flappyUpdate},
};
const int kGameCount = sizeof(kGames) / sizeof(kGames[0]);

static int activeGame = -1;  // -1 = menu

void setup() {
  Serial.setTxBufferSize(2048);
  Serial.setTxTimeoutMs(0);  // never block when no serial monitor is attached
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
