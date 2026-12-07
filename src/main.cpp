/*
 * Christmas tree water monitor: ESP32-C3 SuperMini + 0.42" OLED (72x40)
 * + 2-wire float switch. Sends push alerts through ntfy.sh.
 *
 * Wiring: float switch between GPIO3 and GND (internal pull-up).
 */
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <U8g2lib.h>
#include "secrets.h"

#define PIN_FLOAT 3
#define PIN_SDA   5
#define PIN_SCL   6
#define PIN_LED   8          // blue LED, active LOW

// Pin reads LOW when the switch is closed. Set to true if your float
// closes when the water is LOW; false if it closes when the water is OK.
// (Flip the float on its stem, or flip this constant.)
#define CLOSED_MEANS_DRY true

const uint32_t DEBOUNCE_MS  = 30UL * 1000;            // ignore sloshing while pouring
const uint32_t NAG_MS       = 4UL * 3600 * 1000;      // repeat alert while dry
const uint32_t HEARTBEAT_MS = 24UL * 3600 * 1000;     // daily "still alive"

U8G2_SSD1306_72X40_ER_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE, PIN_SCL, PIN_SDA);

bool dry = false;
uint32_t changedAt = 0, lastNag = 0, lastBeat = 0;

bool readDry() {
  bool closed = digitalRead(PIN_FLOAT) == LOW;
  return closed == CLOSED_MEANS_DRY;
}

bool notify(const char* title, const char* msg, const char* prio, const char* tags) {
  if (WiFi.status() != WL_CONNECTED) return false;
  WiFiClientSecure tls;
  tls.setInsecure();                       // no CA bundle; fine for a tree alert
  HTTPClient http;
  http.begin(tls, String("https://ntfy.sh/") + NTFY_TOPIC);
  http.addHeader("Title", title);
  http.addHeader("Priority", prio);
  http.addHeader("Tags", tags);
  int code = http.POST(msg);
  http.end();
  Serial.printf("ntfy '%s' -> %d\n", title, code);
  return code == 200;
}

void draw() {
  oled.clearBuffer();
  oled.setFont(u8g2_font_5x7_tr);
  oled.drawStr(0, 7, "tree water");
  if (WiFi.status() != WL_CONNECTED) oled.drawStr(52, 7, "!wifi");
  else if (changedAt) {                      // switch changed, waiting out debounce
    char t[6];
    snprintf(t, sizeof t, "%lus", (unsigned long)((DEBOUNCE_MS - (millis() - changedAt)) / 1000 + 1));
    oled.drawStr(72 - oled.getStrWidth(t), 7, t);
  }
  oled.drawHLine(0, 9, 72);
  oled.setFont(u8g2_font_logisoso16_tr);
  if (dry) {
    bool blink = (millis() / 500) % 2;     // flash inverted so it's noticeable
    if (blink) { oled.drawBox(0, 12, 72, 28); oled.setDrawColor(0); }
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
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, HIGH);

  oled.begin();
  oled.setContrast(255);
  oled.clearBuffer();
  oled.setFont(u8g2_font_5x7_tr);
  oled.drawStr(0, 7, "tree water");
  oled.drawStr(0, 24, "joining wifi");
  oled.sendBuffer();

  WiFi.mode(WIFI_STA);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);      // C3 SuperMinis are flaky at full power
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  for (int i = 0; i < 60 && WiFi.status() != WL_CONNECTED; i++) delay(500);

  dry = readDry();
  notify("Tree monitor online", dry ? "Water is LOW right now" : "Water level OK",
         "low", "christmas_tree");
  if (dry) {
    notify("Tree needs water", "Water level is low", "high", "christmas_tree,droplet");
    lastNag = millis();
  }
  lastBeat = millis();
}

void loop() {
  bool raw = readDry();
  static int lastRaw = -1;
  if (raw != lastRaw) {
    Serial.printf("float switch now reads %s (pin %s)\n", raw ? "DRY" : "OK",
                  digitalRead(PIN_FLOAT) ? "HIGH/open" : "LOW/closed");
    lastRaw = raw;
  }
  if (raw != dry) {
    if (!changedAt) changedAt = millis();
    if (millis() - changedAt > DEBOUNCE_MS) {
      dry = raw;
      changedAt = 0;
      if (dry) {
        notify("Tree needs water", "Water level is low", "high", "christmas_tree,droplet");
        lastNag = millis();
      } else {
        notify("Tree watered", "Water level OK again. Thanks!", "low", "christmas_tree,white_check_mark");
      }
    }
  } else {
    changedAt = 0;
  }

  if (dry && millis() - lastNag > NAG_MS) {
    notify("Tree STILL needs water", "Water has been low for a while", "high", "christmas_tree,warning");
    lastNag = millis();
  }
  if (millis() - lastBeat > HEARTBEAT_MS) {
    notify("Tree monitor heartbeat", dry ? "Alive. Water LOW" : "Alive. Water OK", "min", "christmas_tree");
    lastBeat = millis();
  }

  if (WiFi.status() != WL_CONNECTED) {
    static uint32_t lastRetry = 0;
    if (millis() - lastRetry > 30000) { WiFi.reconnect(); lastRetry = millis(); }
  }

  digitalWrite(PIN_LED, dry && (millis() / 500) % 2 ? LOW : HIGH);
  draw();
  delay(100);
}
