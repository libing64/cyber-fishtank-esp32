// 鱼缸，适配 ESP32-S3 + 1.3" ST7789 240x240（7 针，无 CS）。
// 方向沿用已调好的顺时针 90° 再上下对调（setRotation 3）。
// 鱼按身体、尾鳍、背鳍和眼睛绘制；按上一帧包围盒擦除再重画。

#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <esp_heap_caps.h>
#include <math.h>

// 7 针模块：没有 CS，BLK 已接 3.3V
static const int PIN_SCK = 12;
static const int PIN_MOSI = 11;
static const int PIN_DC = 14;
static const int PIN_RST = 9;

static const uint16_t TFT_PINK = 0xFE19;
static const uint16_t TFT_VIOLET = 0x915C;
static const uint16_t TFT_RED = 0xF800;
static const uint16_t TFT_ORANGE = 0xFDA0;
static const uint16_t TFT_YELLOW = 0xFFE0;
static const uint16_t TFT_CYAN = 0x07FF;
static const uint16_t TFT_MAGENTA = 0xF81F;
static const uint16_t TFT_WHITE = 0xFFFF;
static const uint16_t TFT_SKYBLUE = 0x867D;
static const uint16_t TFT_GOLD = 0xFEA0;
static const uint16_t TFT_DARKGREEN = 0x03E0;
static const uint16_t TFT_GREEN = 0x07E0;
static const uint16_t TFT_GREENYELLOW = 0xB7E0;

SPIClass panelSpi(FSPI);
Adafruit_ST7789 panel(&panelSpi, -1, PIN_DC, PIN_RST);
// 整帧画在内存里，再一次刷到屏上，避免擦除造成的闪烁。
class FrameCanvas : public GFXcanvas16 {
 public:
  FrameCanvas() : GFXcanvas16(240, 240, false) {}
  void attach(uint16_t* pixels) { buffer = pixels; }
};
static FrameCanvas canvas;
static uint16_t* frameBuf = nullptr;

static const int SCREEN_W = 240;
static const int SCREEN_H = 240;
static const int SAND_Y = 214;
static const uint16_t WATER = 0x0108;
static const uint16_t SAND = 0xC4A0;

static void drawGlyph(char c, int x, int y, uint16_t color, uint8_t size) {
  canvas.drawChar(x, y, (unsigned char)c, color, WATER, size);
}

static const int FISH_COUNT = 8;
static const int BUBBLE_COUNT = 14;
static const int FLAKE_COUNT = 6;
static const int BLADE_COUNT = 7;
static const int FONT1_H = 8;
static const int FONT1_W = 6;

struct Box {
  int16_t x, y, w, h;
  bool valid;
};

struct Fish {
  int type;
  float x, y, vx, vy, speed, phase, wander, scale;
  uint16_t color;
  Box prev;
};

struct Bubble {
  float x, baseX, y, vy, phase, amp;
  char ch;
  uint16_t color;
  Box prev;
};

struct Flake {
  bool active;
  float x, y, vy;
  Box prev;
};

struct Blade {
  float baseX, amp, height, phase;
  Box prev;
};

struct Visitor {
  bool active;
  bool octopus;
  bool faceRight;
  float x, y, vx, phase;
  unsigned long nextSpawnMs;
  Box prev;
};

// rx/ry 身体椭圆半径，tail 尾长，dorsal 背鳍高。kind：0 扇尾 1 燕尾 2 圆尾 3 圆盘。
// marks：0 无 1 小丑白带 2 侧线 3 斑点 4 竖纹。
struct Species {
  uint16_t color;
  uint8_t rx, ry, tail, dorsal, kind, marks;
};

static const Species kSpecies[] = {
    {TFT_ORANGE, 16, 9, 9, 5, 0, 1},    // 小丑鱼
    {0x049F, 20, 5, 8, 3, 1, 2},        // 灯鱼，细长侧线
    {0xFDC0, 14, 11, 13, 5, 2, 0},      // 金鱼，圆尾
    {TFT_VIOLET, 12, 15, 7, 4, 0, 4},   // 神仙鱼，高身竖纹
    {0xFCB9, 11, 7, 15, 6, 0, 3},       // 孔雀鱼，大尾
    {TFT_WHITE, 17, 8, 11, 4, 1, 3},    // 锦鲤，斑点
    {0x4813, 13, 8, 16, 9, 0, 0},       // 斗鱼，长鳍
    {TFT_YELLOW, 13, 12, 6, 3, 3, 0},   // 黄吊，圆盘
};
static const int kSpeciesCount = sizeof(kSpecies) / sizeof(kSpecies[0]);

static const char* kSeahorseLeft[] = {
    "  ^^  ",
    " / o) ",
    "[__-/ ",
    "  /|  ",
    " / |  ",
    " \\ |  ",
    "  ( ) ",
    "  \\_/ "
};
static const int kSeahorseRows = 8;
static const int kSeahorseCols = 6;

Fish fish[FISH_COUNT];
Bubble bubbles[BUBBLE_COUNT];
Flake flakes[FLAKE_COUNT];
Blade blades[BLADE_COUNT];
Visitor visitor;

float aquariumTime = 0.0f;
unsigned long lastMs = 0;
unsigned long lastFlakeMs = 0;

uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

uint16_t scale565(uint16_t c, uint8_t num, uint8_t den) {
  uint16_t r = ((c >> 11) & 0x1F) * num / den;
  uint16_t g = ((c >> 5) & 0x3F) * num / den;
  uint16_t b = (c & 0x1F) * num / den;
  return (r << 11) | (g << 5) | b;
}

uint16_t mix565(uint16_t a, uint16_t b, uint8_t t) {
  uint16_t ar = (a >> 11) & 0x1F, ag = (a >> 5) & 0x3F, ab = a & 0x1F;
  uint16_t br = (b >> 11) & 0x1F, bg = (b >> 5) & 0x3F, bb = b & 0x1F;
  uint16_t r = (ar * (16 - t) + br * t) / 16;
  uint16_t g = (ag * (16 - t) + bg * t) / 16;
  uint16_t bl = (ab * (16 - t) + bb * t) / 16;
  return (r << 11) | (g << 5) | bl;
}

struct FishGeom {
  int cx, cy, rx, ry, tail, dorsal, dir, halfW, halfH;
};

void fishGeom(const Fish& f, FishGeom& g) {
  const Species& sp = kSpecies[f.type];
  float s = f.scale;
  g.rx = (int)(sp.rx * s);
  g.ry = (int)(sp.ry * s);
  g.tail = (int)(sp.tail * s);
  g.dorsal = (int)(sp.dorsal * s);
  if (g.rx < 6) g.rx = 6;
  if (g.ry < 4) g.ry = 4;
  if (g.tail < 4) g.tail = 4;
  g.dir = (f.vx >= 0.0f) ? 1 : -1;
  g.cx = (int)f.x;
  g.cy = (int)f.y;
  int wag = g.ry / 2 + 4;
  g.halfW = g.rx + g.tail + 4;
  g.halfH = g.ry + g.dorsal + wag;
}

char mirrorBracket(char c) {
  switch (c) {
    case '>': return '<';
    case '<': return '>';
    case '(': return ')';
    case ')': return '(';
    case '{': return '}';
    case '}': return '{';
    case '[': return ']';
    case ']': return '[';
    case '/': return '\\';
    case '\\': return '/';
    default: return c;
  }
}

void fillWater(int x, int y, int w, int h) {
  if (w <= 0 || h <= 0) return;
  if (x < 0) {
    w += x;
    x = 0;
  }
  if (y < 0) {
    h += y;
    y = 0;
  }
  if (x >= SCREEN_W || y >= SAND_Y) return;
  if (x + w > SCREEN_W) w = SCREEN_W - x;
  if (y + h > SAND_Y) h = SAND_Y - y;
  if (w > 0 && h > 0) canvas.fillRect(x, y, w, h, WATER);
}

void eraseBox(const Box& b) {
  if (!b.valid) return;
  fillWater(b.x - 2, b.y - 2, b.w + 4, b.h + 4);
}

Box makeBox(int x, int y, int w, int h) {
  Box b;
  b.x = (int16_t)x;
  b.y = (int16_t)y;
  b.w = (int16_t)w;
  b.h = (int16_t)h;
  b.valid = true;
  return b;
}

void spawnFish(Fish& f, int index) {
  f.type = index % kSpeciesCount;
  f.color = kSpecies[f.type].color;
  f.scale = 0.92f + (index % 3) * 0.12f;
  f.speed = 14.0f + random(16);
  f.phase = random(628) / 100.0f;
  f.wander = 0.6f + random(40) / 100.0f;
  f.vx = (random(2) == 0) ? 1.0f : -1.0f;
  f.vy = 0.0f;
  f.x = random(SCREEN_W);
  f.y = 28 + random(SAND_Y - 70);
  f.prev.valid = false;
}

void spawnBubble(Bubble& b, bool fromBottom) {
  b.baseX = 8 + random(SCREEN_W - 16);
  b.x = b.baseX;
  b.y = fromBottom ? (SAND_Y - 4 - random(30)) : random(SAND_Y - 10);
  b.vy = 10.0f + random(16);
  b.phase = random(628) / 100.0f;
  b.amp = 2.0f + random(5);
  int kind = random(5);
  b.ch = (kind == 0) ? 'O' : ((kind == 1) ? '.' : 'o');
  b.color = (kind == 4) ? TFT_PINK : TFT_CYAN;
  b.prev.valid = false;
}

void spawnBlade(Blade& b, int index) {
  b.baseX = 12.0f + index * (SCREEN_W - 24.0f) / (BLADE_COUNT - 1);
  b.amp = 5.0f + (index % 4) * 2.2f;
  b.height = 36.0f + (index % 5) * 8.0f;
  b.phase = index * 0.7f;
  b.prev.valid = false;
}

void scheduleVisitor(unsigned long now, unsigned long delayMs) {
  visitor.active = false;
  visitor.prev.valid = false;
  visitor.nextSpawnMs = now + delayMs;
}

void activateVisitor(unsigned long now) {
  visitor.active = true;
  visitor.octopus = random(2) == 0;
  visitor.faceRight = random(2) == 0;
  visitor.vx = visitor.faceRight ? (14.0f + random(8)) : -(14.0f + random(8));
  visitor.phase = random(628) / 100.0f;
  visitor.y = visitor.octopus ? (30 + random(90)) : (18 + random(70));
  visitor.x = visitor.faceRight ? -40.0f : (SCREEN_W + 10.0f);
  visitor.prev.valid = false;
  visitor.nextSpawnMs = now + 35000UL + random(25000);
}

void dropFlakes() {
  int dropped = 0;
  for (int i = 0; i < FLAKE_COUNT && dropped < 4; ++i) {
    if (flakes[i].active) continue;
    flakes[i].active = true;
    flakes[i].x = 12 + random(SCREEN_W - 24);
    flakes[i].y = 2 + random(10);
    flakes[i].vy = 12.0f + random(10);
    flakes[i].prev.valid = false;
    dropped++;
  }
}

void setupTank() {
  for (int i = 0; i < FISH_COUNT; ++i) spawnFish(fish[i], i);
  for (int i = 0; i < BUBBLE_COUNT; ++i) spawnBubble(bubbles[i], false);
  for (int i = 0; i < FLAKE_COUNT; ++i) flakes[i].active = false;
  for (int i = 0; i < BLADE_COUNT; ++i) spawnBlade(blades[i], i);
  scheduleVisitor(millis(), 6000UL + random(4000));
  lastFlakeMs = millis();
}

void updateFish(float dt, float t) {
  for (int i = 0; i < FISH_COUNT; ++i) {
    Fish& f = fish[i];
    f.vx += cosf(f.phase + t * 0.9f) * 0.55f * f.wander * dt;
    f.vy += sinf(f.phase * 1.7f + t * 0.7f) * 0.35f * dt;

    float repelX = 0.0f;
    float repelY = 0.0f;
    for (int j = 0; j < FISH_COUNT; ++j) {
      if (i == j) continue;
      float dx = fish[j].x - f.x;
      float dy = fish[j].y - f.y;
      float d2 = dx * dx + dy * dy;
      if (d2 > 1.0f && d2 < 900.0f) {
        float d = sqrtf(d2);
        float push = (30.0f - d) / 30.0f;
        if (push > 0.0f) {
          repelX -= (dx / d) * push;
          repelY -= (dy / d) * push;
        }
      }
    }
    f.vx += repelX * 1.4f * dt;
    f.vy += repelY * 1.4f * dt;

    for (int k = 0; k < FLAKE_COUNT; ++k) {
      if (!flakes[k].active) continue;
      float dx = flakes[k].x - f.x;
      float dy = flakes[k].y - f.y;
      float d = sqrtf(dx * dx + dy * dy);
      if (d < 110.0f && d > 0.5f) {
        f.vx += (dx / d) * 1.3f * dt;
        f.vy += (dy / d) * 1.3f * dt;
        if (d < 12.0f) flakes[k].active = false;
      }
    }

    if (f.y < 12.0f) f.vy += 1.1f * dt;
    if (f.y > SAND_Y - 28.0f) f.vy -= 1.1f * dt;

    float mag = sqrtf(f.vx * f.vx + f.vy * f.vy);
    if (mag < 0.001f) {
      f.vx = 1.0f;
      mag = 1.0f;
    }
    f.vx /= mag;
    f.vy /= mag;
    float spd = f.speed + sinf(t * 3.0f + f.phase) * 4.0f;
    f.x += f.vx * spd * dt;
    f.y += f.vy * spd * dt;

    FishGeom g;
    fishGeom(f, g);
    if (f.x > SCREEN_W + g.halfW) f.x = (float)(-g.halfW);
    if (f.x < -g.halfW) f.x = (float)(SCREEN_W + g.halfW);
    if (f.y < g.halfH) f.y = (float)g.halfH;
    if (f.y > SAND_Y - g.halfH - 2) f.y = (float)(SAND_Y - g.halfH - 2);
  }
}

void updateBubbles(float dt, float t) {
  for (int i = 0; i < BUBBLE_COUNT; ++i) {
    Bubble& b = bubbles[i];
    b.y -= b.vy * dt;
    b.x = b.baseX + sinf(t * 1.6f + b.phase) * b.amp;
    if (b.y < -10.0f) spawnBubble(b, true);
  }
}

void updateFlakes(float dt) {
  for (int i = 0; i < FLAKE_COUNT; ++i) {
    if (!flakes[i].active) continue;
    flakes[i].y += flakes[i].vy * dt;
    if (flakes[i].y >= SAND_Y - 2) flakes[i].active = false;
  }
}

void updateVisitor(float dt, unsigned long now) {
  if (!visitor.active) {
    if ((long)(now - visitor.nextSpawnMs) >= 0) activateVisitor(now);
    return;
  }
  float bob = sinf(aquariumTime * 1.3f + visitor.phase) * 8.0f * dt;
  visitor.x += visitor.vx * dt;
  visitor.y += bob;
  if (visitor.y < 8.0f) visitor.y = 8.0f;
  if (visitor.y > SAND_Y - 70.0f) visitor.y = (float)(SAND_Y - 70);
  bool gone = visitor.faceRight ? (visitor.x > SCREEN_W + 8) : (visitor.x < -50);
  if (gone) scheduleVisitor(now, 28000UL + random(30000));
}

void erasePrevious() {
  for (int i = 0; i < BLADE_COUNT; ++i) eraseBox(blades[i].prev);
  for (int i = 0; i < BUBBLE_COUNT; ++i) eraseBox(bubbles[i].prev);
  for (int i = 0; i < FLAKE_COUNT; ++i) eraseBox(flakes[i].prev);
  eraseBox(visitor.prev);
  for (int i = 0; i < FISH_COUNT; ++i) eraseBox(fish[i].prev);
}

void drawSeaweed(float t) {
  for (int i = 0; i < BLADE_COUNT; ++i) {
    Blade& b = blades[i];
    float prevX = b.baseX;
    float prevY = (float)SAND_Y;
    int minX = (int)prevX;
    int maxX = (int)prevX;
    int minY = SAND_Y;
    const int segments = 7;
    for (int seg = 1; seg <= segments; ++seg) {
      float u = (float)seg / (float)segments;
      float sway = sinf(t * (0.9f + 0.07f * i) + b.phase + u * 2.0f) * b.amp * u;
      float x = b.baseX + sway;
      float y = SAND_Y - b.height * u;
      uint16_t color = (u < 0.4f) ? TFT_DARKGREEN : ((u < 0.75f) ? TFT_GREEN : TFT_GREENYELLOW);
      canvas.drawLine((int)prevX, (int)prevY, (int)x, (int)y, color);
      canvas.drawLine((int)prevX + 1, (int)prevY, (int)x + 1, (int)y, TFT_DARKGREEN);
      if ((int)x < minX) minX = (int)x;
      if ((int)x + 1 > maxX) maxX = (int)x + 1;
      if ((int)y < minY) minY = (int)y;
      if (u < 0.8f && (seg % 2) == 0) {
        float side = ((i + seg) & 1) ? 1.0f : -1.0f;
        int ex = (int)(x + side * 7.0f);
        int ey = (int)(y - 6.0f);
        canvas.drawLine((int)x, (int)y, ex, ey, (seg & 1) ? TFT_GREEN : TFT_DARKGREEN);
        if (ex < minX) minX = ex;
        if (ex > maxX) maxX = ex;
        if (ey < minY) minY = ey;
      }
      prevX = x;
      prevY = y;
    }
    b.prev = makeBox(minX, minY, maxX - minX + 2, SAND_Y - minY + 1);
  }
}

void drawBubbles() {
  for (int i = 0; i < BUBBLE_COUNT; ++i) {
    Bubble& b = bubbles[i];
    int x = (int)b.x;
    int y = (int)b.y;
    if (y > -FONT1_H && y < SAND_Y) {
      drawGlyph(b.ch, x, y, b.color, 1);
      b.prev = makeBox(x, y, FONT1_W, FONT1_H);
    } else {
      b.prev.valid = false;
    }
  }
}

void drawFlakes() {
  for (int i = 0; i < FLAKE_COUNT; ++i) {
    if (!flakes[i].active) {
      flakes[i].prev.valid = false;
      continue;
    }
    int x = (int)flakes[i].x;
    int y = (int)flakes[i].y;
    drawGlyph('*', x, y, TFT_GOLD, 1);
    flakes[i].prev = makeBox(x, y, FONT1_W, FONT1_H);
  }
}

void drawSeahorse() {
  int r = 230 + (int)(12 * sinf(aquariumTime * 0.7f));
  int g = 140 + (int)(16 * sinf(aquariumTime * 0.5f + 1.0f));
  uint16_t color = rgb565(r, g, 48);
  int x0 = (int)visitor.x;
  int y0 = (int)visitor.y;
  int sway = (int)(sinf(aquariumTime * 1.2f + visitor.phase) * 1.5f);
  for (int row = 0; row < kSeahorseRows; ++row) {
    int rowSway = (row >= 1 && row <= 3) ? sway : 0;
    for (int col = 0; col < kSeahorseCols; ++col) {
      char glyph = kSeahorseLeft[row][col];
      if (glyph == ' ') continue;
      int drawCol = col;
      if (visitor.faceRight) {
        drawCol = kSeahorseCols - 1 - col;
        glyph = mirrorBracket(glyph);
      }
      drawGlyph(glyph, x0 + drawCol * FONT1_W + rowSway, y0 + row * FONT1_H, color, 1);
    }
  }
  visitor.prev = makeBox(x0 - 2, y0, kSeahorseCols * FONT1_W + 6, kSeahorseRows * FONT1_H);
}

void drawOctopus() {
  float t = aquariumTime;
  int cx = (int)visitor.x;
  int cy = (int)visitor.y;
  int r = 40 + (int)(18 * sinf(t * 0.4f + visitor.phase));
  int g = 90 + (int)(20 * sinf(t * 0.3f + 1.2f));
  uint16_t color = rgb565(r, g, 40);

  int top = (int)(sinf(t * 1.25f + visitor.phase) * 1.4f);
  drawGlyph('(', cx - 12, cy + top, color, 1);
  drawGlyph('.', cx - 2, cy - 5, color, 1);
  drawGlyph('.', cx + 8, cy - 5, color, 1);
  drawGlyph(')', cx + 16, cy - top, color, 1);

  static const char tentacles[] = {'(', '(', '(', ')', ')', ')'};
  static const int tentacleX[] = {-22, -14, -6, 2, 10, 18};
  for (int i = 0; i < 6; ++i) {
    float wave = sinf(t * 1.8f + visitor.phase + i * 0.7f);
    int x = cx + tentacleX[i] + (int)(wave * 1.5f);
    int y = cy + 12 + (int)(wave * 2.0f);
    drawGlyph(tentacles[i], x, y, color, 1);
  }
  visitor.prev = makeBox(cx - 28, cy - 8, 58, 32);
}

void drawVisitor() {
  if (!visitor.active) {
    visitor.prev.valid = false;
    return;
  }
  if (visitor.octopus) drawOctopus();
  else drawSeahorse();
}

void paintFish(const Fish& f, const FishGeom& g, uint16_t body) {
  const Species& sp = kSpecies[f.type];
  uint16_t fin = scale565(body, 11, 16);
  uint16_t finEdge = mix565(body, TFT_WHITE, 7);
  uint16_t dark = scale565(body, 7, 16);
  uint16_t belly = mix565(body, TFT_WHITE, 8);
  int dir = g.dir;
  int cx = g.cx;
  int cy = g.cy;
  float wag = sinf(aquariumTime * 7.5f + f.phase) * (g.ry * 0.5f);
  wag -= f.vy * g.ry;

  int baseX = cx - dir * (g.rx - 2);
  int tipX = cx - dir * (g.rx + g.tail);
  int tipY = cy + (int)wag;

  if (sp.kind == 2) {
    int midX = (baseX + tipX) / 2;
    canvas.fillEllipse(midX, (cy + tipY) / 2, g.tail / 2 + 2, g.ry, fin);
    canvas.fillEllipse(midX, (cy + tipY) / 2, g.tail / 3, (g.ry * 2) / 3, finEdge);
  } else if (sp.kind == 1) {
    canvas.fillTriangle(baseX, cy, baseX, cy - (g.ry * 3) / 4, tipX, tipY - g.ry / 3, fin);
    canvas.fillTriangle(baseX, cy, baseX, cy + (g.ry * 3) / 4, tipX, tipY + g.ry / 3, fin);
    canvas.fillTriangle(baseX, cy - 1, tipX, tipY - g.ry / 5, baseX - dir * (g.tail / 3), cy - g.ry / 3, finEdge);
  } else if (sp.kind == 3) {
    canvas.fillTriangle(baseX, cy - g.ry / 4, baseX, cy + g.ry / 4, tipX, tipY, fin);
  } else {
    canvas.fillTriangle(baseX, cy - (g.ry * 2) / 3, baseX, cy + (g.ry * 2) / 3, tipX, tipY, fin);
    canvas.fillTriangle(baseX, cy - g.ry / 3, baseX, cy + g.ry / 3, tipX, tipY, finEdge);
  }

  int dorsalX = cx - dir * (g.rx / 5);
  canvas.fillTriangle(dorsalX - dir * (g.rx / 3), cy - g.ry + 2, dorsalX + dir * (g.rx / 4), cy - g.ry + 1,
                   dorsalX, cy - g.ry - g.dorsal, fin);
  canvas.fillTriangle(cx - dir * (g.rx / 2), cy + g.ry / 3, cx - dir * (g.rx / 5), cy + g.ry - 1,
                   cx - dir * (g.rx / 6), cy + g.ry + g.dorsal / 2, fin);

  int pecX = cx + dir * (g.rx / 3);
  canvas.fillTriangle(pecX, cy, pecX - dir * 2, cy + g.ry / 2 + 3, pecX + dir * (g.rx / 4), cy + 2, finEdge);

  canvas.fillEllipse(cx, cy, g.rx, g.ry, body);
  canvas.fillEllipse(cx - dir * (g.rx / 8), cy + g.ry / 3, (g.rx * 2) / 3, g.ry / 2, belly);
  canvas.drawEllipse(cx, cy, g.rx, g.ry, dark);

  int gill = cx + dir * (g.rx / 2);
  canvas.drawLine(gill, cy - g.ry / 2, gill - dir * 2, cy + g.ry / 2, dark);

  if (sp.marks == 1) {
    int bands[2] = {cx - g.rx / 4, cx + g.rx / 5};
    for (int i = 0; i < 2; ++i) {
      canvas.fillEllipse(bands[i], cy, 3, g.ry - 1, dark);
      canvas.fillEllipse(bands[i], cy, 2, g.ry - 3, TFT_WHITE);
    }
  } else if (sp.marks == 2) {
    canvas.fillEllipse(cx, cy, g.rx - 3, 1, mix565(TFT_CYAN, TFT_WHITE, 8));
  } else if (sp.marks == 3) {
    uint16_t spot = (sp.color == TFT_WHITE) ? TFT_ORANGE : mix565(body, TFT_WHITE, 10);
    canvas.fillCircle(cx - g.rx / 3, cy - g.ry / 4, 2, spot);
    canvas.fillCircle(cx + g.rx / 6, cy + g.ry / 5, 3, spot);
    canvas.fillCircle(cx - 1, cy + g.ry / 3, 2, spot);
  } else if (sp.marks == 4) {
    for (int i = -1; i <= 1; ++i) canvas.fillEllipse(cx + i * (g.rx / 2), cy, 1, g.ry - 2, dark);
  }

  int ex = cx + dir * (g.rx - 4);
  int ey = cy - g.ry / 4;
  if (g.ry < 7) ey = cy - 1;
  canvas.fillCircle(ex, ey, 2, TFT_WHITE);
  canvas.fillCircle(ex + dir, ey, 1, 0x0000);
  canvas.drawPixel(ex + dir, cy + 1, dark);
}

void drawFish() {
  for (int i = 0; i < FISH_COUNT; ++i) {
    Fish& f = fish[i];
    FishGeom g;
    fishGeom(f, g);
    float depth = 0.72f + 0.28f * (f.y / (float)SAND_Y);
    uint8_t shade = (uint8_t)(depth * 16.0f);
    if (shade < 10) shade = 10;
    paintFish(f, g, scale565(f.color, shade, 16));
    f.prev = makeBox(g.cx - g.halfW, g.cy - g.halfH, g.halfW * 2, g.halfH * 2);
  }
}

void setup() {
  Serial.begin(115200);
  delay(50);

  panelSpi.begin(PIN_SCK, -1, PIN_MOSI, -1);
  Serial.println("init tft");
  panel.setSPISpeed(40000000);
  panel.init(240, 240, SPI_MODE3);
  panel.invertDisplay(true);
  panel.setRotation(3);
  Serial.println("tft ok");

  frameBuf = (uint16_t*)heap_caps_malloc((size_t)SCREEN_W * SCREEN_H * sizeof(uint16_t),
                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!frameBuf) frameBuf = (uint16_t*)malloc((size_t)SCREEN_W * SCREEN_H * sizeof(uint16_t));
  canvas.attach(frameBuf);

  randomSeed(ESP.getCycleCount());
  setupTank();
  lastMs = millis();

  Serial.println();
  Serial.println("Aquarium ESP32-S3 240x240 ST7789");
  Serial.println("SCK=12 MOSI=11 DC=14 RST=9 BL=3V3 no CS");
  Serial.printf("heap=%u fb=%p\n", ESP.getFreeHeap(), frameBuf);
}

void loop() {
  unsigned long now = millis();
  float dt = (now - lastMs) / 1000.0f;
  if (dt < 0.0f) dt = 0.0f;
  if (dt > 0.1f) dt = 0.1f;
  lastMs = now;
  aquariumTime += dt;

  updateFish(dt, aquariumTime);
  updateBubbles(dt, aquariumTime);
  updateFlakes(dt);
  updateVisitor(dt, now);
  if ((long)(now - lastFlakeMs) > 20000L) {
    dropFlakes();
    lastFlakeMs = now;
  }

  if (frameBuf) {
    canvas.fillScreen(WATER);
    canvas.fillRect(0, SAND_Y, SCREEN_W, SCREEN_H - SAND_Y, SAND);
    drawSeaweed(aquariumTime);
    drawBubbles();
    drawFlakes();
    drawVisitor();
    drawFish();
    panel.drawRGBBitmap(0, 0, frameBuf, SCREEN_W, SCREEN_H);
  }

  if ((now / 2000) != ((now - (unsigned long)(dt * 1000.0f)) / 2000)) {
    Serial.printf("t=%.0f heap=%u\n", aquariumTime, ESP.getFreeHeap());
  }
}
