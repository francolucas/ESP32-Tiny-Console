#include "hal.h"
#include "games.h"
#include <math.h>

namespace {
constexpr int      COLS         = 19;
constexpr int      ROWS         = 16;
constexpr int16_t  CELL         = 13;   // 247 x 208 px maze (clear of rounded glass corners)
constexpr int16_t  HUD_H        = 19;
constexpr int16_t  ORIGIN_X     = 16;   // (280 - 247) / 2
constexpr int16_t  ORIGIN_Y     = 24;
constexpr int16_t  SPRITE_R     = 5;    // 11x11 px sprites
constexpr int      MAX_GHOSTS   = 4;
constexpr uint32_t FRAME_MS     = 16;   // ~60 fps
constexpr uint32_t OVER_LOCK_MS = 450;
const char *const  BEST_KEY     = "best_pac";

constexpr uint16_t C_WALL       = 0x02BF;  // bright neon arcade blue
constexpr uint16_t C_PINK       = 0xF81F;
constexpr uint16_t C_PELLET     = 0xFFE8;

// 19x16 symmetric Pac-Man maze with warp tunnel on row 7 and ghost house on rows 6..8.
// # = wall, . = pellet, o = power pellet, - = ghost gate, ' ' = empty
const char *const kMaze[ROWS] = {
  "###################",
  "#o.......#.......o#",
  "#.##.###.#.###.##.#",
  "#.................#",
  "#.##.#.#####.#.##.#",
  "#....#.......#....#",
  "####.#.##-##.#.####",
  "    ...#   #...    ",
  "####.#.#####.#.####",
  "#....#.......#....#",
  "#.##.###.#.###.##.#",
  "#o.#..... .....#.o#",
  "##.#.#.#####.#.#.##",
  "#..#.#.......#.#..#",
  "#....###...###....#",
  "###################",
};

// Directions: 0=RIGHT, 1=DOWN, 2=LEFT, 3=UP, -1=NONE
constexpr int8_t kDx[4] = {1, 0, -1, 0};
constexpr int8_t kDy[4] = {0, 1, 0, -1};

struct Tuning {
  uint8_t  ghostCount;
  float    pacSpeed;      // px per frame
  float    ghostSpeed;
  uint32_t frightMs;
  uint8_t  lives;
};
const Tuning kTuning[DIFFICULTY_COUNT] = {
  {3, 1.35f, 0.90f, 9000, 5},  // EASY
  {4, 1.45f, 1.15f, 6500, 3},  // NORMAL
  {4, 1.50f, 1.35f, 4000, 3},  // HARD
};

enum State : uint8_t { READY, PLAYING, PAUSED, OVER };
enum GhostMode : uint8_t { IN_HOUSE, EXITING, ACTIVE };

struct Ghost {
  float x, y;         // centre in maze pixel coordinates
  int16_t drawnX, drawnY;
  int8_t dir;
  uint16_t color;
  GhostMode mode;
  uint32_t releaseAtMs;
  bool frightened;
};

char maze[ROWS][COLS];
int pelletsLeft;

float pacX, pacY;
int16_t pacDrawnX, pacDrawnY;
int8_t pacDir, pacNextDir;

Ghost ghosts[MAX_GHOSTS];
uint8_t ghostCount;
uint32_t frightUntilMs;
uint8_t eatenCombo;

uint32_t score, best, lastFrameMs, animTick, gameOverMs;
int lives, level;
bool bestDirty;
State state;
Tuning tuning;

float tileCenterX(int c) { return c * CELL + CELL / 2.0f; }
float tileCenterY(int r) { return r * CELL + CELL / 2.0f; }

void saveBest() {
  if (!bestDirty) return;
  Storage::putU32(bestKey(BEST_KEY), best);
  bestDirty = false;
}

void addScore(uint32_t pts) {
  score += pts;
  if (score > best) {
    best = score;
    bestDirty = true;
  }
}

bool isWallForPac(int r, int c) {
  if (r < 0 || r >= ROWS) return true;
  if (c < 0 || c >= COLS) return r != 7;  // row 7 wraps horizontally
  const char ch = maze[r][c];
  return ch == '#' || ch == '-';
}

bool isWallForGhost(int r, int c, bool allowGate) {
  if (r < 0 || r >= ROWS) return true;
  if (c < 0 || c >= COLS) return r != 7;
  const char ch = maze[r][c];
  if (ch == '#') return true;
  if (ch == '-') return !allowGate;
  return false;
}

void drawHud(const char *status = nullptr) {
  gfx->fillRect(0, 0, gfx->width(), HUD_H, C_BLACK);
  if (status) {
    Ui::textCentered(2, 2, C_YELLOW, C_BLACK, status);
    return;
  }
  char buf[24];
  snprintf(buf, sizeof(buf), "SCORE %lu", (unsigned long)score);
  Ui::text(TFT_CORNER_INSET + 4, 2, 2, C_WHITE, C_BLACK, buf);

  // Lives + level on right
  snprintf(buf, sizeof(buf), "LV%d", level);
  const int16_t lvW = Ui::textWidth(buf, 2);
  const int16_t rightX = gfx->width() - TFT_CORNER_INSET - 4;
  Ui::text(rightX - lvW, 2, 2, C_GREY, C_BLACK, buf);
  for (int i = 0; i < min(lives, 5); i++) {
    const int16_t lx = rightX - lvW - 12 - i * 12;
    gfx->fillCircle(lx, 9, 4, C_YELLOW);
    gfx->fillTriangle(lx, 9, lx + 5, 6, lx + 5, 12, C_BLACK);
  }
}

void drawTileTo(Arduino_GFX &dst, int r, int c, int16_t offX, int16_t offY) {
  if (r < 0 || r >= ROWS || c < 0 || c >= COLS) return;
  const int16_t x = offX + c * CELL;
  const int16_t y = offY + r * CELL;
  const char ch = maze[r][c];
  dst.fillRect(x, y, CELL, CELL, C_BLACK);

  if (ch == '#') {
    dst.fillRoundRect(x + 1, y + 1, CELL - 2, CELL - 2, 3, C_WALL);
    dst.fillRect(x + 3, y + 3, CELL - 6, CELL - 6, C_NAVY);
  } else if (ch == '-') {
    dst.fillRect(x, y + CELL / 2 - 1, CELL, 3, C_PINK);
  } else if (ch == '.') {
    dst.fillRect(x + CELL / 2 - 1, y + CELL / 2 - 1, 2, 2, C_PELLET);
  } else if (ch == 'o') {
    const bool big = ((animTick / 12) & 1) == 0;
    dst.fillCircle(x + CELL / 2, y + CELL / 2, big ? 3 : 2, C_PELLET);
  }
}

void drawTile(int r, int c) {
  drawTileTo(*gfx, r, c, ORIGIN_X, ORIGIN_Y);
}

void drawAllTiles() {
  for (int r = 0; r < ROWS; r++) {
    for (int c = 0; c < COLS; c++) drawTile(r, c);
  }
}

void drawPacManTo(Arduino_GFX &dst, int16_t sx, int16_t sy) {
  dst.fillCircle(sx, sy, SPRITE_R, C_YELLOW);
  const bool mouthOpen = ((animTick / 5) & 1) == 0;
  if (!mouthOpen) return;

  const int16_t r = SPRITE_R + 1;
  switch (pacDir) {
    case 0: dst.fillTriangle(sx, sy, sx + r, sy - 4, sx + r, sy + 4, C_BLACK); break;  // RIGHT
    case 1: dst.fillTriangle(sx, sy, sx - 4, sy + r, sx + 4, sy + r, C_BLACK); break;  // DOWN
    case 2: dst.fillTriangle(sx, sy, sx - r, sy - 4, sx - r, sy + 4, C_BLACK); break;  // LEFT
    case 3: dst.fillTriangle(sx, sy, sx - 4, sy - r, sx + 4, sy - r, C_BLACK); break;  // UP
  }
}

void drawGhostTo(Arduino_GFX &dst, const Ghost &g, int16_t sx, int16_t sy, uint32_t now) {
  uint16_t col = g.color;
  bool scared = false;
  if (g.frightened && now < frightUntilMs) {
    scared = true;
    const bool flash = (frightUntilMs - now < 2000) && (((animTick / 6) & 1) == 0);
    col = flash ? C_WHITE : C_BLUE;
  }

  // Rounded dome + skirt
  dst.fillCircle(sx, sy - 1, SPRITE_R - 1, col);
  dst.fillRect(sx - SPRITE_R + 1, sy - 1, (SPRITE_R - 1) * 2 + 1, SPRITE_R + 1, col);
  dst.drawPixel(sx - 2, sy + SPRITE_R - 1, C_BLACK);
  dst.drawPixel(sx + 2, sy + SPRITE_R - 1, C_BLACK);

  if (scared) {
    const uint16_t face = (col == C_WHITE) ? C_RED : C_WHITE;
    dst.fillRect(sx - 3, sy - 2, 2, 2, face);
    dst.fillRect(sx + 1, sy - 2, 2, 2, face);
    dst.drawFastHLine(sx - 2, sy + 2, 5, face);
  } else {
    dst.fillRect(sx - 3, sy - 3, 3, 3, C_WHITE);
    dst.fillRect(sx + 1, sy - 3, 3, 3, C_WHITE);
    const int8_t ex = kDx[g.dir], ey = kDy[g.dir];
    dst.drawPixel(sx - 2 + ex, sy - 2 + ey, C_BLACK);
    dst.drawPixel(sx + 2 + ex, sy - 2 + ey, C_BLACK);
  }
}

// Atomically composites tiles + overlapping sprites into ScratchCanvas and pushes in one SPI burst.
void renderPatch(int16_t bx0, int16_t by0, int16_t bx1, int16_t by1, uint32_t now) {
  const int16_t mazeW = COLS * CELL;
  const int16_t mazeH = ROWS * CELL;
  bx0 = max<int16_t>(0, bx0);
  by0 = max<int16_t>(0, by0);
  bx1 = min<int16_t>(mazeW, bx1);
  by1 = min<int16_t>(mazeH, by1);
  const int16_t bw = bx1 - bx0;
  const int16_t bh = by1 - by0;
  if (bw <= 0 || bh <= 0 || (int)bw * bh > Hal::SCRATCH_PIXELS) return;

  ScratchCanvas sc(bw, bh);
  const int c0 = max(0, bx0 / CELL);
  const int c1 = min(COLS - 1, (bx1 - 1) / CELL);
  const int r0 = max(0, by0 / CELL);
  const int r1 = min(ROWS - 1, (by1 - 1) / CELL);
  for (int r = r0; r <= r1; r++) {
    for (int c = c0; c <= c1; c++) {
      drawTileTo(sc, r, c, -bx0, -by0);
    }
  }

  const int16_t px = (int16_t)lroundf(pacX);
  const int16_t py = (int16_t)lroundf(pacY);
  if (px + SPRITE_R + 1 >= bx0 && px - SPRITE_R - 1 < bx1 &&
      py + SPRITE_R + 1 >= by0 && py - SPRITE_R - 1 < by1) {
    drawPacManTo(sc, px - bx0, py - by0);
  }
  for (int i = 0; i < ghostCount; i++) {
    const int16_t gx = (int16_t)lroundf(ghosts[i].x);
    const int16_t gy = (int16_t)lroundf(ghosts[i].y);
    if (gx + SPRITE_R + 1 >= bx0 && gx - SPRITE_R - 1 < bx1 &&
        gy + SPRITE_R + 1 >= by0 && gy - SPRITE_R - 1 < by1) {
      drawGhostTo(sc, ghosts[i], gx - bx0, gy - by0, now);
    }
  }
  sc.push(ORIGIN_X + bx0, ORIGIN_Y + by0);
}

void restoreTilesUnder(int16_t mx, int16_t my) {
  if (mx < -100) return;
  const int c0 = max(0, (mx - SPRITE_R - 1) / CELL);
  const int c1 = min(COLS - 1, (mx + SPRITE_R + 1) / CELL);
  const int r0 = max(0, (my - SPRITE_R - 1) / CELL);
  const int r1 = min(ROWS - 1, (my + SPRITE_R + 1) / CELL);
  for (int r = r0; r <= r1; r++) {
    for (int c = c0; c <= c1; c++) drawTile(r, c);
  }
}

void flushActorPatch(int16_t oldX, int16_t oldY, int16_t newX, int16_t newY, uint32_t now) {
  const int16_t pad = SPRITE_R + 2;
  if (oldX < -100) {
    renderPatch(newX - pad, newY - pad, newX + pad + 1, newY + pad + 1, now);
    return;
  }
  if (abs(newX - oldX) <= 24 && abs(newY - oldY) <= 24) {
    renderPatch(min(oldX, newX) - pad, min(oldY, newY) - pad,
                max(oldX, newX) + pad + 1, max(oldY, newY) + pad + 1, now);
  } else {
    renderPatch(oldX - pad, oldY - pad, oldX + pad + 1, oldY + pad + 1, now);
    renderPatch(newX - pad, newY - pad, newX + pad + 1, newY + pad + 1, now);
  }
}

void resetActors(uint32_t now) {
  pacX = tileCenterX(9);
  pacY = tileCenterY(11);
  pacDrawnX = -999;
  pacDrawnY = -999;
  pacDir = 2;       // LEFT
  pacNextDir = 2;
  frightUntilMs = 0;
  eatenCombo = 0;

  static const uint16_t kGhostColors[MAX_GHOSTS] = {C_RED, C_PINK, C_CYAN, C_ORANGE};
  static const int8_t kStartCol[MAX_GHOSTS]      = {9, 9, 8, 10};
  static const int8_t kStartRow[MAX_GHOSTS]      = {5, 7, 7, 7};
  static const uint32_t kReleaseMs[MAX_GHOSTS]   = {0, 1800, 3800, 5800};

  ghostCount = tuning.ghostCount;
  for (int i = 0; i < ghostCount; i++) {
    Ghost &g = ghosts[i];
    g.x = tileCenterX(kStartCol[i]);
    g.y = tileCenterY(kStartRow[i]);
    g.drawnX = -999;
    g.drawnY = -999;
    g.dir = (i % 2 == 0) ? 2 : 0;
    g.color = kGhostColors[i];
    g.mode = (i == 0) ? ACTIVE : IN_HOUSE;
    g.releaseAtMs = now + kReleaseMs[i];
    g.frightened = false;
  }
}

void loadMaze() {
  pelletsLeft = 0;
  for (int r = 0; r < ROWS; r++) {
    for (int c = 0; c < COLS; c++) {
      maze[r][c] = kMaze[r][c];
      if (maze[r][c] == '.' || maze[r][c] == 'o') pelletsLeft++;
    }
  }
}

void drawSprites(uint32_t now) {
  // Keep blinking power pellets animated (using renderPatch so overlapping sprites never blink).
  if ((animTick % 12) == 0) {
    for (int r = 0; r < ROWS; r++) {
      for (int c = 0; c < COLS; c++) {
        if (maze[r][c] == 'o') {
          renderPatch(c * CELL, r * CELL, (c + 1) * CELL, (r + 1) * CELL, now);
        }
      }
    }
  }

  const int16_t px = (int16_t)lroundf(pacX);
  const int16_t py = (int16_t)lroundf(pacY);
  flushActorPatch(pacDrawnX, pacDrawnY, px, py, now);
  pacDrawnX = px;
  pacDrawnY = py;

  for (int i = 0; i < ghostCount; i++) {
    const int16_t gx = (int16_t)lroundf(ghosts[i].x);
    const int16_t gy = (int16_t)lroundf(ghosts[i].y);
    flushActorPatch(ghosts[i].drawnX, ghosts[i].drawnY, gx, gy, now);
    ghosts[i].drawnX = gx;
    ghosts[i].drawnY = gy;
  }
}

void movePacMan(uint32_t now) {
  const float spd = tuning.pacSpeed;
  const int c = constrain((int)(pacX / CELL), 0, COLS - 1);
  const int r = constrain((int)(pacY / CELL), 0, ROWS - 1);
  const float cx = tileCenterX(c);
  const float cy = tileCenterY(r);

  // Immediate 180-degree reversal is always allowed.
  if (pacNextDir == ((pacDir + 2) & 3)) {
    pacDir = pacNextDir;
  }

  // Turn onto buffered direction when near tile centre.
  if (pacNextDir != pacDir && fabsf(pacX - cx) <= spd && fabsf(pacY - cy) <= spd) {
    if (!isWallForPac(r + kDy[pacNextDir], c + kDx[pacNextDir])) {
      pacX = cx;
      pacY = cy;
      pacDir = pacNextDir;
    }
  }

  // Advance along current direction, clamping at walls.
  float nx = pacX + kDx[pacDir] * spd;
  float ny = pacY + kDy[pacDir] * spd;
  const int nc = (int)floorf(nx / CELL);
  const int nr = (int)floorf(ny / CELL);

  if (kDx[pacDir] != 0) {
    ny = cy;  // stay centred in lane
    const int aheadC = c + kDx[pacDir];
    if (isWallForPac(r, aheadC) && ((kDx[pacDir] > 0 && nx > cx) || (kDx[pacDir] < 0 && nx < cx))) {
      nx = cx;
    }
  } else {
    nx = cx;
    const int aheadR = r + kDy[pacDir];
    if (isWallForPac(aheadR, c) && ((kDy[pacDir] > 0 && ny > cy) || (kDy[pacDir] < 0 && ny < cy))) {
      ny = cy;
    }
  }

  // Warp tunnel wrap on row 7
  const float mazeW = COLS * CELL;
  if (nx < 0) nx += mazeW;
  else if (nx >= mazeW) nx -= mazeW;

  pacX = nx;
  pacY = ny;

  // Eat pellet in current tile
  const int ec = constrain((int)(pacX / CELL), 0, COLS - 1);
  const int er = constrain((int)(pacY / CELL), 0, ROWS - 1);
  const char ch = maze[er][ec];
  if (ch == '.' || ch == 'o') {
    maze[er][ec] = ' ';
    pelletsLeft--;
    if (ch == 'o') {
      addScore(50);
      frightUntilMs = now + tuning.frightMs;
      eatenCombo = 0;
      for (int i = 0; i < ghostCount; i++) {
        if (ghosts[i].mode == ACTIVE) {
          ghosts[i].frightened = true;
          ghosts[i].dir = (ghosts[i].dir + 2) & 3;  // classic immediate reversal
        }
      }
    } else {
      addScore(10);
    }
    drawHud();
  }
}

void chooseGhostDir(Ghost &g, int index, int r, int c, uint32_t now) {
  const int rev = (g.dir + 2) & 3;
  int8_t opts[4];
  int optCount = 0;
  for (int8_t d = 0; d < 4; d++) {
    if (d == rev) continue;
    if (!isWallForGhost(r + kDy[d], c + kDx[d], false)) opts[optCount++] = d;
  }
  if (optCount == 0) {
    g.dir = rev;
    return;
  }
  if (optCount == 1) {
    g.dir = opts[0];
    return;
  }

  // Frightened ghosts pick randomly at intersections.
  if (g.frightened && now < frightUntilMs) {
    g.dir = opts[random(optCount)];
    return;
  }

  // Target tile per ghost personality.
  int tr = (int)(pacY / CELL);
  int tc = (int)(pacX / CELL);
  if (index == 1) {  // Pinky: 3 tiles ahead of Pac-Man
    tr += kDy[pacDir] * 3;
    tc += kDx[pacDir] * 3;
  } else if (index == 2 && random(100) < 35) {  // Inky: occasional ambush wander
    g.dir = opts[random(optCount)];
    return;
  } else if (index == 3) {  // Clyde: shy when close
    const int d2 = (r - tr) * (r - tr) + (c - tc) * (c - tc);
    if (d2 < 25) { tr = ROWS - 2; tc = 1; }
  }

  int bestDist = 100000;
  int8_t bestDir = opts[0];
  for (int i = 0; i < optCount; i++) {
    const int8_t d = opts[i];
    const int nr = r + kDy[d], nc = c + kDx[d];
    const int dist = (nr - tr) * (nr - tr) + (nc - tc) * (nc - tc);
    if (dist < bestDist) {
      bestDist = dist;
      bestDir = d;
    }
  }
  g.dir = bestDir;
}

void moveGhost(Ghost &g, int index, uint32_t now) {
  if (g.frightened && now >= frightUntilMs) g.frightened = false;

  const float levelBoost = min(0.35f, (level - 1) * 0.06f);
  const float spd = g.frightened ? (tuning.ghostSpeed * 0.62f) : (tuning.ghostSpeed + levelBoost);

  if (g.mode == IN_HOUSE) {
    if (now >= g.releaseAtMs) g.mode = EXITING;
    return;
  }

  if (g.mode == EXITING) {
    const float gateX = tileCenterX(9);
    const float exitY = tileCenterY(5);
    if (fabsf(g.x - gateX) > spd) {
      g.x += (g.x < gateX) ? spd : -spd;
      g.dir = (g.x < gateX) ? 0 : 2;
    } else {
      g.x = gateX;
      g.dir = 3;  // UP
      g.y -= spd;
      if (g.y <= exitY) {
        g.y = exitY;
        g.mode = ACTIVE;
        g.dir = random(2) ? 0 : 2;
      }
    }
    return;
  }

  const int c = constrain((int)(g.x / CELL), 0, COLS - 1);
  const int r = constrain((int)(g.y / CELL), 0, ROWS - 1);
  const float cx = tileCenterX(c);
  const float cy = tileCenterY(r);

  const float prevX = g.x, prevY = g.y;
  g.x += kDx[g.dir] * spd;
  g.y += kDy[g.dir] * spd;

  // Trigger a turn decision only when strictly crossing into the tile centre (not when leaving it).
  const bool crossedX = (kDx[g.dir] > 0 && prevX < cx && g.x >= cx) ||
                        (kDx[g.dir] < 0 && prevX > cx && g.x <= cx);
  const bool crossedY = (kDy[g.dir] > 0 && prevY < cy && g.y >= cy) ||
                        (kDy[g.dir] < 0 && prevY > cy && g.y <= cy);
  if (crossedX || crossedY) {
    const float rem = crossedX ? fabsf(g.x - cx) : fabsf(g.y - cy);
    g.x = cx;
    g.y = cy;
    chooseGhostDir(g, index, r, c, now);
    if (!isWallForGhost(r + kDy[g.dir], c + kDx[g.dir], false)) {
      g.x += kDx[g.dir] * rem;
      g.y += kDy[g.dir] * rem;
    }
  } else if (isWallForGhost(r + kDy[g.dir], c + kDx[g.dir], false) &&
             ((kDx[g.dir] > 0 && g.x > cx) || (kDx[g.dir] < 0 && g.x < cx) ||
              (kDy[g.dir] > 0 && g.y > cy) || (kDy[g.dir] < 0 && g.y < cy))) {
    g.x = cx;
    g.y = cy;
    chooseGhostDir(g, index, r, c, now);
  }

  const float mazeW = COLS * CELL;
  if (g.x < 0) g.x += mazeW;
  else if (g.x >= mazeW) g.x -= mazeW;
}

void loseLife(uint32_t now) {
  lives--;
  if (lives <= 0) {
    state = OVER;
    gameOverMs = now;
    const bool newBest = bestDirty;
    saveBest();
    drawHud();
    Serial.printf("Pac-Man (%s): game over, score %lu, level %d\n", difficultyName(difficulty()),
                  (unsigned long)score, level);
    char line[24];
    snprintf(line, sizeof(line), newBest ? "NEW BEST %lu" : "SCORE %lu", (unsigned long)score);
    Ui::dialog("GAME OVER", C_RED, line, "PRESS: AGAIN   HOLD: MENU");
    return;
  }
  restoreTilesUnder(pacDrawnX, pacDrawnY);
  for (int i = 0; i < ghostCount; i++) restoreTilesUnder(ghosts[i].drawnX, ghosts[i].drawnY);
  resetActors(now);
  drawSprites(now);
  state = READY;
  drawHud("D-PAD TO GO");
}

void nextLevel(uint32_t now) {
  level++;
  saveBest();
  loadMaze();
  drawAllTiles();
  resetActors(now);
  drawSprites(now);
  state = READY;
  char msg[20];
  snprintf(msg, sizeof(msg), "LEVEL %d!", level);
  drawHud(msg);
}

void physicsFrame(uint32_t now) {
  animTick++;
  movePacMan(now);
  if (pelletsLeft <= 0) {
    nextLevel(now);
    return;
  }

  for (int i = 0; i < ghostCount; i++) {
    moveGhost(ghosts[i], i, now);
    if (ghosts[i].mode != ACTIVE) continue;
    const float dx = ghosts[i].x - pacX;
    const float dy = ghosts[i].y - pacY;
    if (dx * dx + dy * dy < 64.0f) {  // within 8 px
      if (ghosts[i].frightened && now < frightUntilMs) {
        addScore(200u << min<uint8_t>(eatenCombo, 3));
        eatenCombo++;
        restoreTilesUnder(ghosts[i].drawnX, ghosts[i].drawnY);
        ghosts[i].x = tileCenterX(9);
        ghosts[i].y = tileCenterY(7);
        ghosts[i].drawnX = -999;
        ghosts[i].mode = IN_HOUSE;
        ghosts[i].frightened = false;
        ghosts[i].releaseAtMs = now + 2500;
        drawHud();
      } else {
        loseLife(now);
        return;
      }
    }
  }
  drawSprites(now);
}

void reset() {
  tuning = kTuning[difficulty()];
  gfx->fillScreen(C_BLACK);
  gfx->drawFastHLine(0, HUD_H, gfx->width(), C_DKGREY);

  score = 0;
  best = Storage::getU32(bestKey(BEST_KEY), 0);
  bestDirty = false;
  lives = tuning.lives;
  level = 1;
  animTick = 0;

  loadMaze();
  drawAllTiles();
  const uint32_t now = millis();
  resetActors(now);
  drawSprites(now);
  state = READY;
  drawHud("D-PAD TO PLAY");
  lastFrameMs = now;
}
}  // namespace

void pacmanBegin() { reset(); }

bool pacmanUpdate(uint32_t now) {
  if (Input::actionLongPress()) {
    saveBest();
    return false;
  }

  if (state == OVER) {
    if (now - gameOverMs >= OVER_LOCK_MS && Input::actionClick()) reset();
    return true;
  }

  // Buffer desired direction on any D-pad press or hold.
  if (Input::pressed(BTN_RIGHT) || Input::held(BTN_RIGHT)) pacNextDir = 0;
  else if (Input::pressed(BTN_DOWN) || Input::held(BTN_DOWN)) pacNextDir = 1;
  else if (Input::pressed(BTN_LEFT) || Input::held(BTN_LEFT)) pacNextDir = 2;
  else if (Input::pressed(BTN_UP) || Input::held(BTN_UP)) pacNextDir = 3;

  if (state == READY) {
    if (Input::anyDpadPressed()) {
      pacDir = pacNextDir;
      state = PLAYING;
      lastFrameMs = now;
      // Offset ghost release timers from actual start moment.
      static const uint32_t kRel[MAX_GHOSTS] = {0, 1800, 3800, 5800};
      for (int i = 1; i < ghostCount; i++) ghosts[i].releaseAtMs = now + kRel[i];
      drawHud();
    }
    return true;
  }

  if (Input::actionClick()) {
    state = state == PAUSED ? PLAYING : PAUSED;
    drawHud(state == PAUSED ? "PAUSED" : nullptr);
    lastFrameMs = now;
    return true;
  }
  if (state == PAUSED) return true;

  int frames = 0;
  while (now - lastFrameMs >= FRAME_MS && frames < 3) {
    lastFrameMs += FRAME_MS;
    frames++;
    physicsFrame(now);
    if (state != PLAYING) return true;
  }
  if (now - lastFrameMs > 100) lastFrameMs = now;
  return true;
}
