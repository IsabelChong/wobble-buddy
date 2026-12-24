/*
  SCREEN TEST for Wobble Buddy

  Finds out which UNO pin each screen wire really reaches, even if some are
  swapped. It tries every possible order of the five signal wires. When it hits
  the real one, the screen shows a list such as:

      CS  10        green line = correct
      SDA 13 > 11   red line   = wire is on 13, move it to 11

  If the wiring is right, the list is all green and appears at once.
  Otherwise watch the screen: a full search takes under 4 minutes, then repeats.
  Nothing at all after that means a loose wire or no power, not a swap.
*/
const uint8_t PINS[5] = {10, 8, 9, 11, 13};         // where CS, RST, A0, SDA, SCK should be
const char NAMES[5][4] = {"CS ", "RST", "A0 ", "SDA", "SCK"};
uint8_t at[5];                                      // the order being tried
uint8_t mCS, mRST, mDC, mSDA, mSCK;                 // the same, as port B bits (pins 8 to 13)

#define RGB(r, g, b) (uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))

const char GLYPHS[] PROGMEM = "0123456789ACDKRST>";
const uint16_t SHAPES[] PROGMEM = {                 // 3x5 dots each, top row first
  0b111101101101111, 0b010110010010111, 0b111001111100111, 0b111001111001111,
  0b101101111001001, 0b111100111001111, 0b111100111101111, 0b111001001001001,
  0b111101111101111, 0b111101111001111, 0b010101111101101, 0b111100100100111,
  0b110101101101110, 0b101101110101101, 0b110101110101101, 0b111100111001111,
  0b111010010010010, 0b100010001010100
};

void sendByte(uint8_t v) {
  for (uint8_t i = 0; i < 8; i++) {
    if (v & 0x80) PORTB |= mSDA; else PORTB &= ~mSDA;
    PORTB |= mSCK;
    PORTB &= ~mSCK;
    v <<= 1;
  }
}

void cmd(uint8_t c) { PORTB &= ~mDC; sendByte(c); PORTB |= mDC; }

void box(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t colour) {
  cmd(0x2A); sendByte(0); sendByte(x + 2); sendByte(0); sendByte(x + w + 1);
  cmd(0x2B); sendByte(0); sendByte(y + 3); sendByte(0); sendByte(y + h + 2);
  cmd(0x2C);
  for (uint16_t n = (uint16_t)w * h; n; n--) { sendByte(colour >> 8); sendByte(colour); }
}

void letter(uint8_t x, uint8_t y, char c, uint16_t colour) {
  for (uint8_t g = 0; g < sizeof(GLYPHS) - 1; g++) {
    if (pgm_read_byte(GLYPHS + g) != c) continue;
    uint16_t shape = pgm_read_word(SHAPES + g);
    for (uint8_t i = 0; i < 15; i++)
      if (shape & (0x4000 >> i)) box(x + i % 3 * 3, y + i / 3 * 3, 3, 3, colour);
  }
}

uint8_t number(uint8_t x, uint8_t y, uint8_t n, uint16_t colour) {
  if (n > 9) { letter(x, y, '1', colour); x += 12; }
  letter(x, y, '0' + n % 10, colour);
  return x + 12;
}

void tryOrder() {
  mCS = _BV(at[0] - 8); mRST = _BV(at[1] - 8); mDC = _BV(at[2] - 8);
  mSDA = _BV(at[3] - 8); mSCK = _BV(at[4] - 8);
  PORTB |= mCS | mRST | mDC;
  PORTB &= ~mSCK;
  delay(2);
  PORTB &= ~mRST; delay(5);
  PORTB |= mRST;  delay(130);
  PORTB &= ~mCS;
  cmd(0x11); delay(130);                            // wake up
  cmd(0x36); sendByte(0xC8);
  cmd(0x3A); sendByte(0x05);
  cmd(0x29);
  box(0, 0, 128, 128, RGB(45, 32, 72));
  for (uint8_t i = 0; i < 5; i++) {
    bool ok = at[i] == PINS[i];
    uint16_t colour = ok ? RGB(90, 230, 120) : RGB(255, 80, 90);
    uint8_t y = 10 + i * 23;
    for (uint8_t k = 0; k < 3; k++) letter(6 + k * 12, y, NAMES[i][k], colour);
    uint8_t x = number(50, y, at[i], colour);
    if (!ok) { letter(x + 4, y, '>', colour); number(x + 18, y, PINS[i], colour); }
  }
  PORTB |= mCS;
  delay(900);                                       // time to read it
}

// Try every order that keeps the first k wires as they are.
void search(uint8_t k) {
  if (k == 5) { tryOrder(); return; }
  for (uint8_t i = k; i < 5; i++) {
    uint8_t t = at[k]; at[k] = at[i]; at[i] = t;
    search(k + 1);
    t = at[k]; at[k] = at[i]; at[i] = t;
  }
}

void setup() {
  for (uint8_t i = 0; i < 5; i++) { at[i] = PINS[i]; pinMode(PINS[i], OUTPUT); }
}

void loop() {
  search(0);
}
