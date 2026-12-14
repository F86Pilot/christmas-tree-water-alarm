/*
 * Christmas Tree Water Alarm: offline buzzer version.
 * ESP32-C3 SuperMini (OLED optional) + float switch + active buzzer.
 * No WiFi, no phone, nothing to set up: plug into USB and it nags in the room.
 *
 * Wiring:
 *   float switch   GPIO 3  <-> GND
 *   active buzzer  GPIO 4 (+, red) -> buzzer -> GND (-, black)
 *                  (or a 3-pin buzzer module: VCC->3V3, GND->GND, I/O->GPIO 4)
 *
 * Behavior:
 *   water low (held 30 s)  -> 5 quick beeps right away, every 2 minutes for the
 *                             first 10 minutes, then every 10 minutes
 *   BOOT button            -> while low: mute for 1 hour | otherwise: test beep
 */
#include <Arduino.h>
#include <U8g2lib.h>

#define PIN_FLOAT  3
#define PIN_BUZZER 4
#define PIN_BTN    9      // BOOT button, LOW when pressed
#define PIN_LED    8      // blue LED, active LOW
#define PIN_SDA    5
#define PIN_SCL    6

#define CLOSED_MEANS_DRY  true    // flip if your float is mounted the other way
#define BUZZER_ACTIVE_LOW false   // true for "low level trigger" buzzer modules

const uint32_t DEBOUNCE_MS = 30UL * 1000;       // ignore sloshing while pouring
const uint32_t FAST_MS     = 2UL * 60 * 1000;   // repeat every 2 minutes...
const uint32_t FAST_FOR_MS = 10UL * 60 * 1000;  // ...for the first 10 minutes low
const uint32_t SLOW_MS     = 10UL * 60 * 1000;  // then every 10 minutes
const uint32_t MUTE_MS     = 60UL * 60 * 1000;  // BOOT button mute
const int      BEEPS       = 5;                 // quick beeps per series
const int      BEEP_ON_MS  = 80,  BEEP_OFF_MS = 120;

U8G2_SSD1306_72X40_ER_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE, PIN_SCL, PIN_SDA);

bool dry = false;
uint32_t changedAt = 0, lastSeries = 0, mutedUntil = 0, lowSince = 0;

// --- non-blocking beep series ---
int beepsLeft = 0;
uint32_t beepAt = 0;
bool buzzerOn = false;

void buzzer(bool on) {
  buzzerOn = on;
  digitalWrite(PIN_BUZZER, on != BUZZER_ACTIVE_LOW ? HIGH : LOW);
}
void startSeries(int n) { beepsLeft = n; beepAt = millis(); }
void runBeeps() {
  if (!beepsLeft && !buzzerOn) return;
  uint32_t now = millis();
  if (buzzerOn && now - beepAt >= BEEP_ON_MS) { buzzer(false); beepAt = now; beepsLeft--; }
  else if (!buzzerOn && beepsLeft && now - beepAt >= BEEP_OFF_MS) { buzzer(true); beepAt = now; }
}

bool muted() { return mutedUntil && (int32_t)(mutedUntil - millis()) > 0; }

bool readDry() {
  bool closed = digitalRead(PIN_FLOAT) == LOW;
  return closed == CLOSED_MEANS_DRY;
}

void draw() {
  char top[16];
  oled.clearBuffer();
  oled.setFont(u8g2_font_5x7_tr);
  oled.drawStr(0, 7, "tree water");
  if (changedAt) {
    snprintf(top, sizeof top, "%lus", (unsigned long)((DEBOUNCE_MS - (millis() - changedAt)) / 1000 + 1));
    oled.drawStr(72 - oled.getStrWidth(top), 7, top);
  } else if (dry && muted()) {
    snprintf(top, sizeof top, "mute%lu", (unsigned long)((mutedUntil - millis()) / 60000 + 1));
    oled.drawStr(72 - oled.getStrWidth(top), 7, top);
  }
  oled.drawHLine(0, 9, 72);
  oled.setFont(u8g2_font_logisoso16_tr);
  if (dry) {
    if ((millis() / 500) % 2) { oled.drawBox(0, 12, 72, 28); oled.setDrawColor(0); }
    oled.drawStr(12, 36, "LOW!");
    oled.setDrawColor(1);
  } else {
    oled.drawStr(24, 36, "OK");
  }
  oled.sendBuffer();
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_FLOAT, INPUT_PULLUP);
  pinMode(PIN_BTN, INPUT_PULLUP);
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_LED, OUTPUT);
  buzzer(false);
  digitalWrite(PIN_LED, HIGH);
  oled.begin();
  oled.setContrast(255);

  dry = readDry();
  startSeries(dry ? BEEPS : 1);          // one chirp = "I'm alive and the buzzer works"
  lastSeries = lowSince = millis();
}

void loop() {
  uint32_t now = millis();

  // float switch with debounce
  bool raw = readDry();
  if (raw != dry) {
    if (!changedAt) changedAt = now;
    if (now - changedAt > DEBOUNCE_MS) {
      dry = raw;
      changedAt = 0;
      Serial.println(dry ? "water LOW" : "water OK");
      if (dry) { mutedUntil = 0; startSeries(BEEPS); lastSeries = lowSince = now; }
      else     { beepsLeft = 0; buzzer(false); startSeries(3); }   // three chirps = thanks
    }
  } else {
    changedAt = 0;
  }

  // repeat while low: every 2 min for the first 10 min, then every 10 min
  uint32_t every = now - lowSince < FAST_FOR_MS ? FAST_MS : SLOW_MS;
  if (dry && !muted() && now - lastSeries >= every) { startSeries(BEEPS); lastSeries = now; }

  // BOOT button: mute while low, test beep otherwise
  static bool lastBtn = false;
  bool btn = digitalRead(PIN_BTN) == LOW;
  if (btn && !lastBtn) {
    if (dry) { mutedUntil = now + MUTE_MS; beepsLeft = 0; buzzer(false); }
    else     startSeries(3);
  }
  lastBtn = btn;

  runBeeps();
  digitalWrite(PIN_LED, dry && (now / 500) % 2 ? LOW : HIGH);

  static uint32_t lastDraw = 0;
  if (now - lastDraw >= 200) { draw(); lastDraw = now; }
  delay(5);
}
