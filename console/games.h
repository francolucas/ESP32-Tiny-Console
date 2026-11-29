#pragma once
#include <Arduino.h>

// Every screen follows the same pattern: begin() draws it from scratch,
// update() runs once per loop and returns false when the player wants to leave.
struct Game {
  const char *name;
  const char *bestKey;  // Storage key of the high score
  void (*begin)();
  bool (*update)(uint32_t now);
};

void snakeBegin();
bool snakeUpdate(uint32_t now);

void breakoutBegin();
bool breakoutUpdate(uint32_t now);

void flappyBegin();
bool flappyUpdate(uint32_t now);

void game2048Begin();
bool game2048Update(uint32_t now);

void froggerBegin();
bool froggerUpdate(uint32_t now);

void tetrisBegin();
bool tetrisUpdate(uint32_t now);

void pacmanBegin();
bool pacmanUpdate(uint32_t now);

void invadersBegin();
bool invadersUpdate(uint32_t now);

void racerBegin();
bool racerUpdate(uint32_t now);

void menuBegin();
int menuUpdate(uint32_t now);  // index into kGames to launch, or -1

// Difficulty is chosen in the menu, stored in NVS and read by each game in begin().
enum Difficulty : uint8_t { EASY, NORMAL, HARD, DIFFICULTY_COUNT };
Difficulty difficulty();
const char *difficultyName(Difficulty d);
// Storage key for a game's high score at the current difficulty (NORMAL keeps the base key).
const char *bestKey(const char *base);

extern const Game kGames[];
extern const int kGameCount;
