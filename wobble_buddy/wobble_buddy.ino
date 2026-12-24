/*
  WOBBLE BUDDY - a soft pink desk blob that droops toward real gravity.

  Board:   Arduino Uno R3
  Screen:  1.44" 128x128 SPI colour TFT (ST7735-type driver)
  Sensor:  ADXL345 motion board, found automatically (works without it too)
  Button:  D2 to GND
             no motion board: each press turns gravity by 90 degrees
             motion board:    each press tries the next mounting direction
                              and remembers it (see README)

  No extra libraries to install: SPI, Wire and EEPROM come with the Arduino IDE.
  The body is a ring of 16 points held together by springs and air pressure.
  Each row of the screen is worked out just before it is sent, because a full
  128x128 colour picture (32 KB) is far bigger than the Uno's 2 KB of memory.
*/
#include <SPI.h>
#include <Wire.h>
#include <EEPROM.h>

// ---------- pins ----------
const uint8_t PIN_CS = 10, PIN_DC = 9, PIN_RST = 8, PIN_BUTTON = 2;

// ---------- screen fixes ----------
const bool    SWAP_RED_BLUE = true;   // buddy looks blue/purple? change to false
const uint8_t X_SHIFT = 2;            // coloured fuzz on an edge? try 0, 1, 2 or 3
const uint8_t Y_SHIFT = 3;

// ---------- colours (R, G, B) ----------
#define RGB(r, g, b) (uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))
enum { BG, RIM, BODY, SHINE, CHEEK, INK, WHITE, NCOL };
const uint16_t COLOURS[NCOL] = {
  RGB(45, 32, 72), RGB(226, 104, 160), RGB(255, 158, 200), RGB(255, 214, 232),
  RGB(255, 112, 150), RGB(70, 28, 62), RGB(255, 255, 255)
};

// ---------- body feel ----------
const uint8_t N = 16;                 // points around the body
const float RADIUS   = 33;            // size in pixels
const float GRAVITY  = 0.30;          // higher = flatter puddle
const float PRESSURE = 1.5;           // higher = bouncier
const float STRETCH  = 0.10;          // skin spring
const float SMOOTH   = 0.12;          // stops the skin folding
const float DRAG     = 0.975;         // closer to 1 = wobbles for longer
const float WALL_LO = 4, WALL_HI = 123;

float px[N], py[N], vx[N], vy[N];
float gx = 0, gy = 1;                 // gravity on the screen (+y is down)
float tgx = 0, tgy = 1;               // where gravity is heading
float ux = 0, uy = -1;                // "up" for the face
float cx = 64, cy = 64;               // middle of the body
float area0, edge0;

// ---------- drawing ----------
const uint8_t SUB = 3, M = N * SUB;   // smooth outline points
int16_t ox[M], oy[M], ix[M], iy[M];   // rim and body outlines, 1/16 pixel
struct Dot { int16_t x, y; uint8_t r, col; };
Dot dots[20];
uint8_t nDots;
uint8_t line[128];
uint8_t oldX0 = 0, oldX1 = 127, oldY0 = 0, oldY1 = 127;

// ---------- sensor and timing ----------
bool hasSensor = false;
uint8_t sensorAddr, mount;
volatile uint8_t presses = 0;
volatile uint32_t buttonAt = 0;
uint32_t frameAt, moveAt = 1200, blinkAt = 2500;

// ================= screen =================
void cmd(uint8_t c)  { digitalWrite(PIN_DC, LOW); SPI.transfer(c); digitalWrite(PIN_DC, HIGH); }
void dat(uint8_t d)  { SPI.transfer(d); }

void screenBegin() {
  pinMode(PIN_CS, OUTPUT); pinMode(PIN_DC, OUTPUT); pinMode(PIN_RST, OUTPUT);
  digitalWrite(PIN_CS, HIGH);
  digitalWrite(PIN_RST, HIGH); delay(10);
  digitalWrite(PIN_RST, LOW);  delay(20);
  digitalWrite(PIN_RST, HIGH); delay(150);
  SPI.begin();
  SPI.beginTransaction(SPISettings(8000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_CS, LOW);
  cmd(0x01); delay(150);                          // reset
  cmd(0x11); delay(255);                          // wake up
  cmd(0xB1); dat(0x01); dat(0x2C); dat(0x2D);     // refresh rate
  cmd(0xB4); dat(0x07);
  cmd(0xC0); dat(0xA2); dat(0x02); dat(0x84);     // power
  cmd(0xC1); dat(0xC5);
  cmd(0xC2); dat(0x0A); dat(0x00);
  cmd(0xC5); dat(0x0E);
  cmd(0x20);
  cmd(0x36); dat(SWAP_RED_BLUE ? 0xC8 : 0xC0);    // direction and colour order
  cmd(0x3A); dat(0x05);                           // 16-bit colour
  cmd(0x13); delay(10);
  cmd(0x29); delay(100);                          // on
}

void window(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1) {
  cmd(0x2A); dat(0); dat(x0 + X_SHIFT); dat(0); dat(x1 + X_SHIFT);
  cmd(0x2B); dat(0); dat(y0 + Y_SHIFT); dat(0); dat(y1 + Y_SHIFT);
  cmd(0x2C);
}

// ================= sensor =================
bool readRegs(uint8_t addr, uint8_t reg, uint8_t *buf, uint8_t n) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(addr, n) != n) return false;
  while (n--) *buf++ = Wire.read();
  return true;
}

bool writeReg(uint8_t addr, uint8_t reg, uint8_t v) {
  Wire.beginTransmission(addr); Wire.write(reg); Wire.write(v);
  return Wire.endTransmission() == 0;
}

void sensorBegin() {
  Wire.begin();
  Wire.setWireTimeout(3000, true);                // never freeze on a loose wire
  digitalWrite(SDA, LOW); digitalWrite(SCL, LOW);  // no 5V pull-ups: the sensor is a 3.3V part
  const uint8_t places[] = {0x53, 0x1D};
  for (uint8_t a : places) {
    uint8_t id;
    if (!hasSensor && readRegs(a, 0x00, &id, 1) && id == 0xE5 && writeReg(a, 0x2D, 8)) {
      hasSensor = true; sensorAddr = a;
    }
  }
  mount = EEPROM.read(0);
  if (mount > 7) mount = 0;                       // a new board's memory reads 255
}

void readGravity() {
  uint8_t b[4];
  if (!readRegs(sensorAddr, 0x32, b, 4)) return;
  float ax = (int16_t)(b[1] << 8 | b[0]) / 256.0;
  float ay = (int16_t)(b[3] << 8 | b[2]) / 256.0;
  if (mount & 4) ax = -ax;                        // 8 ways the board can be mounted
  for (uint8_t i = mount & 3; i; i--) { float t = ax; ax = -ay; ay = t; }
  tgx = constrain(ax, -1.2, 1.2);
  tgy = constrain(ay, -1.2, 1.2);
}

// Runs the instant the button changes, so a quick tap is never missed while drawing.
void buttonChanged() {
  uint32_t now = millis();
  if (digitalRead(PIN_BUTTON) == LOW && now - buttonAt > 50) presses++;
  buttonAt = now;                                 // contacts chatter: ignore changes close together
}

void checkButton() {
  while (presses) {
    presses--;
    if (!hasSensor) { float t = tgx; tgx = -tgy; tgy = t; }
    else { mount = (mount + 1) & 7; EEPROM.update(0, mount); }
  }
}

// ================= body =================
void bodyBegin() {
  for (uint8_t i = 0; i < N; i++) {
    float a = i * TWO_PI / N;
    px[i] = 64 + RADIUS * cos(a);
    py[i] = 64 + RADIUS * sin(a);
  }
  area0 = PI * RADIUS * RADIUS;
  edge0 = TWO_PI * RADIUS / N * 0.9;              // slightly tight, like a droplet
}

void nudge(float x, float y) { for (uint8_t i = 0; i < N; i++) { vx[i] += x; vy[i] += y; } }

void wander() {                                   // little hops and shuffles while idle
  if (millis() < moveAt) return;
  moveAt = millis() + random(900, 2400);
  float sx = -uy, sy = ux;                        // sideways along the floor
  float off = (cx - 64) * sx + (cy - 64) * sy;    // drift back when near a corner
  float side = random(100) < 50 + off * 2 ? -1 : 1;
  float hop = random(6, 24) * 0.1;
  if (abs(gx) + abs(gy) < 0.3) hop = 0;           // lying flat: just float and jiggle
  nudge(sx * side * 1.5 + ux * hop, sy * side * 1.5 + uy * hop);
}

void physics() {
  float area = 0;
  uint8_t j = N - 1;
  for (uint8_t i = 0; i < N; j = i++) area += px[j] * py[i] - px[i] * py[j];
  float push = constrain(PRESSURE * (area0 - area * 0.5) / area0, -0.6, 0.6);
  float ggx = gx * GRAVITY, ggy = gy * GRAVITY;
  if (abs(gx) + abs(gy) < 0.3) { ggx += (64 - cx) * 0.003; ggy += (64 - cy) * 0.003; }  // flat: drift to the middle

  j = N - 1;
  for (uint8_t i = 0; i < N; j = i++) {
    uint8_t k = i + 1 == N ? 0 : i + 1;
    vx[i] = vx[i] * DRAG + ggx + (py[k] - py[j]) * push + ((px[j] + px[k]) * 0.5 - px[i]) * SMOOTH;
    vy[i] = vy[i] * DRAG + ggy - (px[k] - px[j]) * push + ((py[j] + py[k]) * 0.5 - py[i]) * SMOOTH;
    float dx = px[k] - px[i], dy = py[k] - py[i];
    float len = sqrt(dx * dx + dy * dy) + 0.01;
    float f = STRETCH * (len - edge0) / len;
    vx[i] += dx * f; vy[i] += dy * f;
    vx[k] -= dx * f; vy[k] -= dy * f;
  }
  cx = cy = 0;
  for (uint8_t i = 0; i < N; i++) {
    px[i] += constrain(vx[i], -7, 7);
    py[i] += constrain(vy[i], -7, 7);
    if (px[i] < WALL_LO) { px[i] = WALL_LO; vx[i] *= -0.25; vy[i] *= 0.9; }
    if (px[i] > WALL_HI) { px[i] = WALL_HI; vx[i] *= -0.25; vy[i] *= 0.9; }
    if (py[i] < WALL_LO) { py[i] = WALL_LO; vy[i] *= -0.25; vx[i] *= 0.9; }
    if (py[i] > WALL_HI) { py[i] = WALL_HI; vy[i] *= -0.25; vx[i] *= 0.9; }
    cx += px[i]; cy += py[i];
  }
  cx /= N; cy /= N;
}

// ================= picture =================
void dot(float side, float up, uint8_t r, uint8_t col) {   // placed relative to the face
  Dot &d = dots[nDots++];
  d.x = cx + side * -uy + up * ux + 0.5;
  d.y = cy + side * ux + up * uy + 0.5;
  d.r = r; d.col = col;
}

void buildPicture() {
  // Smooth outline, with a slow ripple running around the skin.
  float phase = millis() * 0.004;
  float top = 0;
  float qx[N], qy[N];
  for (uint8_t i = 0; i < N; i++) {
    float grow = 1 + 0.035 * sin(phase + i * (TWO_PI * 3 / N));
    qx[i] = (px[i] - cx) * grow;
    qy[i] = (py[i] - cy) * grow;
    top = max(top, qx[i] * ux + qy[i] * uy);
  }
  // From here on whole numbers only (1/16 pixel): much faster on the Uno.
  int16_t mx = cx * 16, my = cy * 16, liftX = ux * 26, liftY = uy * 26;
  static const uint8_t W[SUB][3] = {{32, 32, 0}, {14, 47, 3}, {4, 46, 14}};   // blend weights, sum 64
  for (uint8_t i = 0; i < N; i++) {
    uint8_t j = (i + 1) % N, k = (i + 2) % N;
    int16_t ax = qx[i] * 16, bx = qx[j] * 16, kx = qx[k] * 16;
    int16_t ay = qy[i] * 16, by = qy[j] * 16, ky = qy[k] * 16;
    for (uint8_t s = 0; s < SUB; s++) {
      int16_t x = ((int32_t)ax * W[s][0] + (int32_t)bx * W[s][1] + (int32_t)kx * W[s][2]) >> 6;
      int16_t y = ((int32_t)ay * W[s][0] + (int32_t)by * W[s][1] + (int32_t)ky * W[s][2]) >> 6;
      x = constrain(x + mx, 16, 2016) - mx;
      y = constrain(y + my, 16, 2016) - my;
      uint8_t m = i * SUB + s;
      ox[m] = mx + x; oy[m] = my + y;
      ix[m] = mx + x - x / 10 + liftX;            // body sits above a darker rim
      iy[m] = my + y - y / 10 + liftY;
    }
  }

  // Face: always upright, looking the way it is sliding.
  float side = constrain((vx[0] + vx[8]) * -uy + (vy[0] + vy[8]) * ux, -3, 3);
  float f = top * 0.20;
  nDots = 0;
  dot(-15, top * 0.66, 3, SHINE); dot(-11, top * 0.72, 3, SHINE); dot(-19, top * 0.52, 2, SHINE);
  dot(side - 18, f - 7, 4, CHEEK); dot(side + 18, f - 7, 4, CHEEK);
  bool blink = millis() > blinkAt;
  if (millis() > blinkAt + 140) blinkAt = millis() + random(1800, 5000);
  for (int8_t s = -1; s <= 1; s += 2) {
    float e = side + s * 11;
    if (blink) { dot(e - 2, f, 1, INK); dot(e, f - 1, 1, INK); dot(e + 2, f, 1, INK); }
    else { dot(e, f + 2, 3, INK); dot(e, f - 1, 3, INK); dot(e - 1, f + 3, 1, WHITE); }
  }
  dot(side - 3, f - 6, 1, INK); dot(side - 1, f - 8, 1, INK);
  dot(side + 1, f - 8, 1, INK); dot(side + 3, f - 6, 1, INK);
}

void paint(int16_t a, int16_t b, uint8_t col) {
  if (a < 0) a = 0;
  if (b > 127) b = 127;
  if (a <= b) memset(line + a, col, b - a + 1);
}

// Fill the part of one outline that crosses this row.
void fillRow(const int16_t *X, const int16_t *Y, int16_t y, uint8_t col) {
  int16_t hit[8];
  uint8_t n = 0;
  int16_t lastY = Y[M - 1];
  const int16_t *p = Y;
  for (uint8_t i = 0; i < M; i++) {
    int16_t yi = *p++;
    if ((yi > y) != (lastY > y) && n < 8) {
      uint8_t j = i ? i - 1 : M - 1;
      int16_t part = (y - lastY) * 64 / (yi - lastY);      // how far along this edge, 0 to 64
      int16_t x = X[j] + (((X[i] - X[j]) * part) >> 6);
      uint8_t k = n++;
      while (k && hit[k - 1] > x) { hit[k] = hit[k - 1]; k--; }
      hit[k] = x;
    }
    lastY = yi;
  }
  for (uint8_t k = 0; k + 1 < n; k += 2) paint((hit[k] + 8) >> 4, (hit[k + 1] - 8) >> 4, col);
}

void draw() {
  int16_t x0 = 2047, x1 = 0, y0 = 2047, y1 = 0;
  for (uint8_t i = 0; i < M; i++) {
    x0 = min(x0, ox[i]); x1 = max(x1, ox[i]);
    y0 = min(y0, oy[i]); y1 = max(y1, oy[i]);
  }
  uint8_t nx0 = x0 >> 4, nx1 = min(127, (x1 >> 4) + 1), ny0 = y0 >> 4, ny1 = min(127, (y1 >> 4) + 1);
  // Only refresh the area covering the old and new body.
  uint8_t ax0 = min(nx0, oldX0), ax1 = max(nx1, oldX1), ay0 = min(ny0, oldY0), ay1 = max(ny1, oldY1);
  oldX0 = nx0; oldX1 = nx1; oldY0 = ny0; oldY1 = ny1;

  window(ax0, ay0, ax1, ay1);
  for (uint8_t y = ay0; y <= ay1; y++) {
    memset(line, BG, 128);
    if (y >= ny0 && y <= ny1) {
      fillRow(ox, oy, y * 16 + 8, RIM);
      fillRow(ix, iy, y * 16 + 8, BODY);
      for (uint8_t i = 0; i < nDots; i++) {
        const Dot &d = dots[i];
        int8_t dy = y - d.y;
        if (dy < 0) dy = -dy;
        if (dy > d.r) continue;
        uint8_t w = d.r;
        while (w * w + dy * dy > d.r * d.r + 1) w--;
        for (int16_t x = d.x - w; x <= d.x + w; x++)       // never paint outside the body
          if (x >= 0 && x < 128 && line[x] != BG) line[x] = d.col;
      }
    }
    const uint8_t *p = line + ax0;
    uint8_t left = ax1 - ax0 + 1;
    do {                                          // send the row, working while each byte goes out
      uint16_t c = COLOURS[*p++];
      SPDR = c >> 8;
      while (!(SPSR & _BV(SPIF)));
      SPDR = c;
      while (!(SPSR & _BV(SPIF)));
    } while (--left);
  }
}

// ================= main =================
void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PIN_BUTTON), buttonChanged, CHANGE);
  randomSeed(analogRead(A0));
  screenBegin();
  sensorBegin();
  Serial.println(hasSensor ? F("ADXL345 found: tilt me!")
                           : F("No ADXL345 found: press the button to turn gravity"));
  bodyBegin();
}

void loop() {
  checkButton();
  if (millis() - frameAt < 50) return;            // at most 20 pictures a second (the Uno manages about 15)
  frameAt = millis();

  if (hasSensor) readGravity();
  gx += (tgx - gx) * 0.3;
  gy += (tgy - gy) * 0.3;

  // Turn the face smoothly. Lying flat has no sideways gravity, so keep the last pose.
  float g = sqrt(gx * gx + gy * gy);
  if (g > 0.3) {
    ux += (-gx / g - ux) * 0.2 + gy / g * 0.01;   // tiny extra turn so an exact flip works
    uy += (-gy / g - uy) * 0.2 - gx / g * 0.01;
    float l = sqrt(ux * ux + uy * uy) + 0.001;
    ux /= l; uy /= l;
  }

  wander();
  physics();
  physics();
  buildPicture();
  draw();
}
