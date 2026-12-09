/*
 * Christmas Tree Water Alarm: M5StickC Plus / Plus2 version.
 *
 * No secrets to compile in:
 *   - First boot: the stick hosts a "TreeAlarm-XXXX" WiFi network. Join it on a
 *     phone (or scan the QR on screen) and pick your home WiFi on the page that
 *     pops up.
 *   - It makes its own random ntfy topic and shows a QR to subscribe.
 *   - The built-in buzzer chirps while the water is low, even with no WiFi.
 *
 * Float switch: top header G26 + GND, or Grove port G32 + GND (either works;
 * internal pull-ups, so no resistor).
 *
 * Buttons:
 *   Front (M5) click       water low: mute buzzer 1 h   |  otherwise: send test alert
 *   Front (M5) hold 1.5 s  show the ntfy subscribe QR
 *   Side hold 5 s          forget WiFi and go back to setup
 */
#include <M5Unified.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WiFiManager.h>
#include <Preferences.h>
#include <bootloader_random.h>

#define PIN_FLOAT      26   // top header
#define PIN_FLOAT_ALT  32   // Grove port
// Pin reads LOW when the switch is closed. true = float closes when the water is LOW.
#define CLOSED_MEANS_DRY true

const uint32_t DEBOUNCE_MS  = 30UL * 1000;          // ignore sloshing while pouring
const uint32_t NAG_MS       = 4UL * 3600 * 1000;    // repeat phone alert while low
const uint32_t HEARTBEAT_MS = 24UL * 3600 * 1000;   // daily silent "still alive"
const uint32_t CHIRP_MS     = 5UL * 60 * 1000;      // buzzer chirp interval while low
const uint32_t MUTE_MS      = 60UL * 60 * 1000;     // front button mute
const uint32_t QR_SHOW_MS   = 60UL * 1000;
const uint32_t UNPLUG_MS    = 15UL * 1000;          // USB gone this long -> alert
const uint32_t DIM_MS       = 60UL * 1000;          // dim backlight after this idle while OK
const uint8_t  BRIGHT       = 90, DIM = 25;

const uint16_t C_BG    = 0x0000;
const uint16_t C_GREEN = 0x07E0;
const uint16_t C_RED   = 0xF800;
const uint16_t C_GREY  = 0x8410;
const uint16_t C_AMBER = 0xFD20;

M5Canvas canvas(&M5.Display);
Preferences prefs;
WiFiManager wm;

String topic;
String apName;

bool dry = false;
uint32_t changedAt = 0, lastNag = 0, lastBeat = 0, lastChirp = 0;
uint32_t mutedUntil = 0, qrUntil = 0, unpluggedAt = 0;
bool unplugAlertSent = false;
uint32_t lastActivity = 0;

// ---------- helpers ----------

String ntfyUrl() { return "https://ntfy.sh/" + topic; }

bool muted() { return mutedUntil && (int32_t)(mutedUntil - millis()) > 0; }

bool readDry() {
  bool closed = digitalRead(PIN_FLOAT) == LOW || digitalRead(PIN_FLOAT_ALT) == LOW;
  return closed == CLOSED_MEANS_DRY;
}

int usbState() {                 // 1 = on USB, 0 = on battery, -1 = can't tell
  int mv = M5.Power.getVBUSVoltage();
  if (mv < 0) return -1;
  return mv > 4000 ? 1 : 0;
}

void beep(int n, int ms = 120, int freq = 4000) {
  for (int i = 0; i < n; i++) {
    M5.Speaker.tone(freq, ms);
    delay(ms + 90);
  }
}

bool notify(const char* title, const String& msg, const char* prio, const char* tags) {
  if (WiFi.status() != WL_CONNECTED) return false;
  WiFiClientSecure tls;
  tls.setInsecure();
  HTTPClient http;
  http.begin(tls, ntfyUrl());
  http.addHeader("Title", title);
  http.addHeader("Priority", prio);
  http.addHeader("Tags", tags);
  int code = http.POST(msg);
  http.end();
  Serial.printf("ntfy '%s' -> %d\n", title, code);
  return code == 200;
}

void makeTopicOnce() {
  prefs.begin("tree", false);
  topic = prefs.getString("topic", "");
  if (topic.isEmpty()) {
    const char* abc = "abcdefghijkmnpqrstuvwxyz23456789";   // no look-alikes
    topic = "tree-";
    bootloader_random_enable();                    // true hardware entropy, radio may be off
    for (int i = 0; i < 10; i++) topic += abc[esp_random() % 32];
    bootloader_random_disable();
    prefs.putString("topic", topic);
  }
  prefs.end();
}

// ---------- screens ----------

void centered(const char* s, int y, const lgfx::IFont* f, uint16_t col, uint16_t bg) {
  canvas.setFont(f);
  canvas.setTextColor(col, bg);
  canvas.setTextDatum(middle_center);
  canvas.drawString(s, canvas.width() / 2, y);
}

void drawSetup() {
  canvas.fillScreen(C_BG);
  String wifiQr = "WIFI:T:nopass;S:" + apName + ";;";
  canvas.qrcode(wifiQr.c_str(), 4, 4, 127);
  canvas.setFont(&fonts::Font2);
  canvas.setTextColor(TFT_WHITE, C_BG);
  canvas.setTextDatum(top_left);
  int x = 138;
  canvas.drawString("Setup:", x, 6);
  canvas.drawString("1. Scan QR or", x, 30);
  canvas.drawString("   join WiFi", x, 46);
  canvas.setTextColor(C_GREEN, C_BG);
  canvas.drawString(apName, x, 64);
  canvas.setTextColor(TFT_WHITE, C_BG);
  canvas.drawString("2. Pick your", x, 88);
  canvas.drawString("   home WiFi", x, 104);
  canvas.pushSprite(0, 0);
}

void drawMessage(const char* l1, const char* l2) {
  canvas.fillScreen(C_BG);
  centered(l1, 52, &fonts::FreeSansBold12pt7b, TFT_WHITE, C_BG);
  centered(l2, 90, &fonts::Font2, C_GREY, C_BG);
  canvas.pushSprite(0, 0);
}

void drawSubscribeQr() {
  canvas.fillScreen(C_BG);
  canvas.qrcode(ntfyUrl().c_str(), 4, 4, 127);
  canvas.setFont(&fonts::Font2);
  canvas.setTextColor(TFT_WHITE, C_BG);
  canvas.setTextDatum(top_left);
  int x = 138;
  canvas.drawString("Phone alerts:", x, 6);
  canvas.drawString("Install ntfy,", x, 30);
  canvas.drawString("subscribe to:", x, 46);
  canvas.setTextColor(C_GREEN, C_BG);
  canvas.drawString(topic.substring(0, 5), x, 70);
  canvas.drawString(topic.substring(5), x, 86);
  canvas.setTextColor(C_GREY, C_BG);
  canvas.drawString("or scan QR", x, 110);
  canvas.pushSprite(0, 0);
}

void drawStatus() {
  bool flash = dry && (millis() / 500) % 2;
  uint16_t bg = dry ? (flash ? C_RED : C_BG) : C_BG;
  canvas.fillScreen(bg);

  // top bar
  canvas.setFont(&fonts::Font2);
  canvas.setTextDatum(top_left);
  canvas.setTextColor(TFT_WHITE, bg);
  canvas.drawString("Tree water", 6, 4);
  canvas.setTextDatum(top_right);
  String right;
  if (changedAt) {
    right = String((DEBOUNCE_MS - (millis() - changedAt)) / 1000 + 1) + "s";
    canvas.setTextColor(C_AMBER, bg);
  } else if (WiFi.status() != WL_CONNECTED) {
    right = "no wifi";
    canvas.setTextColor(C_AMBER, bg);
  } else {
    right = "wifi ok";
    canvas.setTextColor(C_GREY, bg);
  }
  if (usbState() == 0) right = "BATTERY " + String(M5.Power.getBatteryLevel()) + "%  " + right;
  canvas.drawString(right, canvas.width() - 6, 4);

  // big state
  if (dry) {
    centered("LOW!", 64, &fonts::FreeSansBold24pt7b, TFT_WHITE, bg);
    centered("Add water", 100, &fonts::FreeSans9pt7b, TFT_WHITE, bg);
  } else {
    centered("OK", 66, &fonts::FreeSansBold24pt7b, C_GREEN, bg);
  }

  // bottom hint
  canvas.setFont(&fonts::Font2);
  canvas.setTextDatum(bottom_center);
  canvas.setTextColor(C_GREY, bg);
  String hint;
  if (dry && muted()) hint = "muted " + String((mutedUntil - millis()) / 60000 + 1) + " min";
  else if (dry)       hint = "press M5 to mute";
  else                hint = "M5: test   hold: phone setup";
  if (dry) canvas.setTextColor(TFT_WHITE, bg);
  canvas.drawString(hint, canvas.width() / 2, canvas.height() - 2);

  canvas.pushSprite(0, 0);
}

// ---------- WiFi ----------

void onPortalStart(WiFiManager*) {
  Serial.printf("setup portal up: %s\n", apName.c_str());
  drawSetup();
}

void startWifi() {
  WiFi.mode(WIFI_STA);
  makeTopicOnce();

  uint64_t mac = ESP.getEfuseMac();               // works before WiFi is up
  char buf[24];
  snprintf(buf, sizeof buf, "TreeAlarm-%02X%02X",
           (unsigned)((mac >> 32) & 0xFF), (unsigned)((mac >> 40) & 0xFF));
  apName = buf;

  static String html;
  html = "<p style='margin:1em 0'>Your tree alarm's phone alert channel is <b>" + topic +
         "</b>.<br>After saving: install the free <b>ntfy</b> app, tap <b>+</b>, and subscribe "
         "to that name. (Hold the front button on the alarm to show a QR code for it.)</p>";
  static WiFiManagerParameter info(html.c_str());
  wm.addParameter(&info);

  wm.setTitle("Tree Water Alarm");
  static std::vector<const char*> menu = {"wifi", "exit"};
  wm.setMenu(menu);
  wm.setAPCallback(onPortalStart);
  wm.setConnectTimeout(20);
  wm.setDarkMode(true);

  bool saved = wm.getWiFiIsSaved();
  // never set up: wait in setup forever. Set up but router down: give up after
  // 3 min and run offline (buzzer still works), retrying in the background.
  wm.setConfigPortalTimeout(saved ? 180 : 0);

  drawMessage("Connecting", saved ? "joining your WiFi" : "starting setup");
  if (!wm.autoConnect(apName.c_str())) {
    Serial.println("no wifi, running offline");
    WiFi.mode(WIFI_STA);
    WiFi.begin();
  }
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(true);                       // modem sleep between packets: big heat saver
}

// ---------- main ----------

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);
  setCpuFrequencyMhz(80);                    // plenty for this; 240 MHz just makes heat
  Serial.begin(115200);
  pinMode(PIN_FLOAT, INPUT_PULLUP);
  pinMode(PIN_FLOAT_ALT, INPUT_PULLUP);

  M5.Display.setRotation(1);
  M5.Display.setBrightness(BRIGHT);
  canvas.setColorDepth(16);
  canvas.createSprite(M5.Display.width(), M5.Display.height());
  M5.Speaker.setVolume(255);
  M5.BtnA.setHoldThresh(1500);

  beep(1, 60, 3000);
  startWifi();

  dry = readDry();
  notify("Tree monitor online", dry ? "Water is LOW right now" : "Water level OK", "low", "christmas_tree");
  if (dry) {
    notify("Tree needs water", "Water level is low", "high", "christmas_tree,droplet");
    beep(3);
    lastNag = lastChirp = millis();
  }
  lastBeat = millis();
}

void loop() {
  M5.update();
  uint32_t now = millis();
  if (M5.BtnA.isPressed() || M5.BtnB.isPressed()) lastActivity = now;

  // --- float switch with debounce ---
  bool raw = readDry();
  if (raw != dry) {
    if (!changedAt) changedAt = now;
    if (now - changedAt > DEBOUNCE_MS) {
      dry = raw;
      changedAt = 0;
      if (dry) {
        mutedUntil = 0;
        beep(3);
        lastChirp = now;
        notify("Tree needs water", "Water level is low", "high", "christmas_tree,droplet");
        lastNag = now;
      } else {
        beep(1, 80, 2500);
        notify("Tree watered", "Water level OK again. Thanks!", "low", "christmas_tree,white_check_mark");
      }
    }
  } else {
    changedAt = 0;
  }

  // --- reminders ---
  if (dry && !muted() && now - lastChirp > CHIRP_MS) { beep(2); lastChirp = now; }
  if (dry && now - lastNag > NAG_MS) {
    notify("Tree STILL needs water", "Water has been low for a while", "high", "christmas_tree,warning");
    lastNag = now;
  }
  if (now - lastBeat > HEARTBEAT_MS) {
    notify("Tree monitor heartbeat", dry ? "Alive. Water LOW" : "Alive. Water OK", "min", "christmas_tree");
    lastBeat = now;
  }

  // --- unplugged? ---
  int usb = usbState();
  if (usb == 0) {
    if (!unpluggedAt) unpluggedAt = now;
    if (!unplugAlertSent && now - unpluggedAt > UNPLUG_MS) {
      notify("Tree alarm unplugged", "Running on its small battery. Plug it back in.", "default", "christmas_tree,electric_plug");
      unplugAlertSent = true;
    }
  } else if (usb == 1) {
    unpluggedAt = 0;
    unplugAlertSent = false;
  }

  // --- buttons ---
  if (M5.BtnA.wasHold()) {
    qrUntil = now + QR_SHOW_MS;
    beep(1, 40, 3000);
  } else if (M5.BtnA.wasClicked()) {
    if (qrUntil) {
      qrUntil = 0;                                   // close the QR screen
    } else if (dry) {
      mutedUntil = now + MUTE_MS;
      beep(1, 40, 2000);
    } else {
      beep(1, 60, 3000);
      bool ok = notify("Test alert", "Your tree water alarm is working!", "default", "christmas_tree,bell");
      drawMessage(ok ? "Test sent" : "Not sent", ok ? "check your phone" : "no WiFi connection");
      delay(1500);
    }
  }
  if (M5.BtnB.pressedFor(1000) && !M5.BtnB.pressedFor(5000)) {
    drawMessage("Reset WiFi?", "keep holding...");
  }
  if (M5.BtnB.pressedFor(5000)) {
    drawMessage("WiFi cleared", "restarting into setup");
    beep(2, 60, 2000);
    wm.resetSettings();
    delay(1000);
    ESP.restart();
  }

  // --- WiFi retry while offline ---
  static uint32_t lastRetry = 0;
  if (WiFi.status() != WL_CONNECTED && now - lastRetry > 30000) {
    WiFi.reconnect();
    lastRetry = now;
  }

  // --- screen ---
  if (qrUntil && (int32_t)(qrUntil - now) > 0) {
    drawSubscribeQr();
  } else {
    qrUntil = 0;
    // redraw 4x/s (enough for the flash + countdown) instead of every loop
    static uint32_t lastDraw = 0;
    if (!M5.BtnB.isPressed() && now - lastDraw >= 250) { drawStatus(); lastDraw = now; }
  }

  // --- backlight: full while LOW / recently touched, dim otherwise ---
  static uint8_t level = 0;
  uint8_t want = (dry || changedAt || qrUntil || now - lastActivity < DIM_MS) ? BRIGHT : DIM;
  if (want != level) { M5.Display.setBrightness(want); level = want; }

  // --- power/heat log ---
  static uint32_t lastLog = 0;
  if (now - lastLog > 30000) {
    lastLog = now;
    Serial.printf("power: pmic %.1fC  usb %.0fmA  batt %d%% %ldmA  vbus %dmV  wifi %s  float %d/%d\n",
      M5.Power.Axp192.getInternalTemperature(), M5.Power.Axp192.getVBUSCurrent(), M5.Power.getBatteryLevel(),
      (long)M5.Power.getBatteryCurrent(), M5.Power.getVBUSVoltage(),
      WiFi.status() == WL_CONNECTED ? "up" : "down", digitalRead(PIN_FLOAT), digitalRead(PIN_FLOAT_ALT));
  }
  delay(50);
}
