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
const uint32_t RESTART_MS   = 10UL * 60 * 1000;       // reboot if WiFi is down this long
const uint32_t RETRY_MS     = 30UL * 1000;            // retry a failed alert / reconnect
// 8.5 dBm was too weak at the tree; 15 dBm is a middle ground (max is 19.5).
const wifi_power_t TX_POWER = WIFI_POWER_15dBm;

U8G2_SSD1306_72X40_ER_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE, PIN_SCL, PIN_SDA);

bool dry = false;
uint32_t changedAt = 0, lastNag = 0, lastBeat = 0, offlineSince = 0, lastRetry = 0;

// The latest alert that didn't go through; sent once WiFi is back.
struct Alert { const char *title, *msg, *prio, *tags; };
Alert pending = {nullptr};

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

// Alerts about the water must not be lost: if one fails, keep it and retry.
void alert(const char* title, const char* msg, const char* prio, const char* tags) {
  pending = {title, msg, prio, tags};
  if (notify(title, msg, prio, tags)) pending.title = nullptr;
}

void draw() {
  oled.clearBuffer();
  oled.setFont(u8g2_font_5x7_tr);
  oled.drawStr(0, 7, "tree water");
  if (WiFi.status() != WL_CONNECTED) oled.drawStr(52, 7, "!wifi");
  else if (!changedAt) {                     // WiFi signal as 0-4 bars, like a phone
    int rssi = WiFi.RSSI();
    int bars = rssi >= -60 ? 4 : rssi >= -67 ? 3 : rssi >= -75 ? 2 : rssi >= -82 ? 1 : 0;
    for (int i = 0; i < 4; i++) {
      int h = 2 + i * 2, x = 61 + i * 3;       // heights 2,4,6,8 px
      if (i < bars) oled.drawBox(x, 8 - h, 2, h);
      else          oled.drawHLine(x, 7, 2);   // empty bar: just a dot on the baseline
    }
  } else {                      // switch changed, waiting out debounce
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
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  WiFi.setTxPower(TX_POWER);               // after begin(), or the core resets it
  for (int i = 0; i < 60 && WiFi.status() != WL_CONNECTED; i++) delay(500);
  Serial.printf("wifi %s, rssi %d dBm\n",
                WiFi.status() == WL_CONNECTED ? "connected" : "NOT connected", (int)WiFi.RSSI());

  dry = readDry();
  notify("Tree monitor online", dry ? "Water is LOW right now" : "Water level OK",
         "low", "christmas_tree");
  if (dry) {
    alert("Tree needs water", "Water level is low", "high", "christmas_tree,droplet");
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
        alert("Tree needs water", "Water level is low", "high", "christmas_tree,droplet");
        lastNag = millis();
      } else {
        alert("Tree watered", "Water level OK again. Thanks!", "low", "christmas_tree,white_check_mark");
      }
    }
  } else {
    changedAt = 0;
  }

  if (dry && millis() - lastNag > NAG_MS) {
    alert("Tree STILL needs water", "Water has been low for a while", "high", "christmas_tree,warning");
    lastNag = millis();
  }
  if (millis() - lastBeat > HEARTBEAT_MS) {
    notify("Tree monitor heartbeat", dry ? "Alive. Water LOW" : "Alive. Water OK", "min", "christmas_tree");
    lastBeat = millis();
  }

  // WiFi recovery: retry every 30 s; if it's been down 10 minutes, reboot.
  // After the reboot it re-reads the float and sends anything still due.
  if (WiFi.status() != WL_CONNECTED) {
    if (!offlineSince) { offlineSince = millis(); Serial.println("wifi lost"); }
    if (millis() - offlineSince > RESTART_MS) { Serial.println("wifi down 10 min, rebooting"); delay(100); ESP.restart(); }
    if (millis() - lastRetry > RETRY_MS) {
      WiFi.reconnect();
      WiFi.setTxPower(TX_POWER);
      lastRetry = millis();
    }
  } else {
    if (offlineSince) { Serial.printf("wifi back, rssi %d dBm\n", (int)WiFi.RSSI()); offlineSince = 0; }
    if (pending.title && millis() - lastRetry > RETRY_MS) {   // send the alert we missed
      lastRetry = millis();
      if (notify(pending.title, pending.msg, pending.prio, pending.tags)) pending.title = nullptr;
    }
  }

  digitalWrite(PIN_LED, dry && (millis() / 500) % 2 ? LOW : HIGH);
  draw();
  delay(100);
}
