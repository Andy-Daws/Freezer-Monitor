// Freezer monitor: DS18B20 probe, CYD screen, alerts through healthchecks.io.
#include <Arduino.h>
#include <DallasTemperature.h>
#include <HTTPClient.h>
#include <OneWire.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_task_wdt.h>

#include "AlarmLogic.h"
#include "Cyd.h"
#include "SetupLine.h"
#if __has_include("secrets.h")
#include "secrets.h"  // optional: settings built in, used until others are saved
#endif

static OneWire           oneWire(PIN_PROBE);
static DallasTemperature probe(&oneWire);
static AlarmLogic        logic;
static LinkWatch         linkWatch;

// Set on the setup screen and saved on the board
struct Settings {
    float limitC    = ALARM_DEFAULT_C;
    bool  sound     = true;
    bool  wifiAlarm = true;
};
static Settings settings;

static bool  readingValid = false;
static float tempC        = 0;

static bool     everPinged   = false;
static uint32_t lastPingOk   = 0;
static bool     badPingUrl   = false;
static bool     pingFailing  = false;
static bool     silenced     = false;
static uint32_t silencedAt   = 0;

// Setup screen
static bool     setupOpen    = false;
static bool     fullRedraw   = false;
static Settings edit;
static uint32_t setupTouched = 0;

// Wi-Fi and ping URL, sent over USB by the web page and saved on the board
static NetSettings net;

static const char* const UNIT = SHOW_FAHRENHEIT ? "F" : "C";

static String inUnits(float c) {
    return String(SHOW_FAHRENHEIT ? c * 1.8f + 32 : c, 1);
}

static String tempText() {
    return readingValid ? inUnits(tempC) : String("--.-");
}

// What needs attention now. A freezer problem comes before a Wi-Fi one.
enum class Problem { None, Wifi, Probe, TooWarm };

static Problem problem() {
    if (logic.state() == State::ProbeFault) return Problem::Probe;
    if (logic.state() == State::TooWarm) return Problem::TooWarm;
    if (settings.wifiAlarm && linkWatch.lost()) return Problem::Wifi;
    return Problem::None;
}

// ---- Saved settings ----

static void loadNet() {
#ifdef PING_URL
    if (!strstr(PING_URL, "your-uuid") && strcmp(WIFI_SSID, "your-wifi-name") != 0) {
        net.ssid     = WIFI_SSID;
        net.password = WIFI_PASSWORD;
        net.pingUrl  = PING_URL;
    }
#endif
    Preferences prefs;
    if (!prefs.begin("net", true)) return;  // nothing saved yet
    NetSettings saved;
    saved.ssid     = prefs.getString("ssid").c_str();
    saved.password = prefs.getString("password").c_str();
    saved.pingUrl  = prefs.getString("pingUrl").c_str();
    prefs.end();
    if (saved.complete()) net = saved;
}

static bool saveNet(const NetSettings& n) {
    Preferences prefs;
    if (!prefs.begin("net", false)) return false;
    bool ok = prefs.putString("ssid", n.ssid.c_str()) == n.ssid.size();
    ok      = prefs.putString("password", n.password.c_str()) == n.password.size() && ok;
    ok      = prefs.putString("pingUrl", n.pingUrl.c_str()) == n.pingUrl.size() && ok;
    prefs.end();
    return ok;
}

// Lines from the web page. HELLO asks if this is a freezer monitor, SETUP brings
// new settings. The password is never sent back.
static void readUsb() {
    static std::string line;
    while (Serial.available()) {
        char c = Serial.read();
        if (c == '\r') continue;
        if (c != '\n') {
            if (line.size() < 400) line += c;
            continue;
        }
        if (line == "HELLO") {
            Serial.println("FREEZER MONITOR");
        } else if (line.compare(0, 5, "SETUP") == 0) {
            NetSettings n;
            const char* problem = parseSetupLine(line, n);
            if (!problem && !saveNet(n)) problem = "could not save";
            if (problem) {
                Serial.printf("SETUP ERROR: %s\n", problem);
            } else {
                Serial.println("SETUP SAVED");
                Serial.flush();
                ESP.restart();
            }
        }
        line.clear();
    }
}

static void loadSettings() {
    Preferences prefs;
    if (!prefs.begin("freezer", true)) return;  // nothing saved yet
    float limit        = prefs.getFloat("alarmC", ALARM_DEFAULT_C);
    settings.sound     = prefs.getBool("sound", true);
    settings.wifiAlarm = prefs.getBool("wifiAlarm", true);
    prefs.end();
    if (limit >= ALARM_MIN_C && limit <= ALARM_MAX_C) settings.limitC = limit;
    logic.setAlarmAbove(settings.limitC);
}

static bool saveSettings(const Settings& s) {
    Preferences prefs;
    if (!prefs.begin("freezer", false)) return false;
    bool ok = prefs.putFloat("alarmC", s.limitC) == sizeof(float);
    ok      = prefs.putBool("sound", s.sound) == 1 && ok;
    ok      = prefs.putBool("wifiAlarm", s.wifiAlarm) == 1 && ok;
    prefs.end();
    return ok;
}

// ---- Probe ----

#ifdef TEST_BUTTON
// No probe: the yellow button switches between a cold and a too-warm freezer.
// PIN_PROBE is left alone, because the pendant's hand wheel is on it.
static void readProbe() {
    static bool     warm = false, wasDown = false;
    static uint32_t lastRead = 0;

    bool down    = digitalRead(PIN_TEST) == LOW;
    bool pressed = down && !wasDown;
    wasDown      = down;
    if (pressed) warm = !warm;
    if (!pressed && lastRead && millis() - lastRead < 1000) return;

    lastRead     = millis();
    readingValid = true;
    tempC        = warm ? -5.0f : -18.0f;
    logic.update(millis(), true, tempC);
    if (pressed) delay(50);  // contact bounce
}
#else
static void readProbe() {
    static uint32_t requestedAt = 0;
    if (millis() - requestedAt < 2000) return;

    float t = probe.getTempCByIndex(0);
    // 85.0 is what the probe holds after a power glitch, before it has measured.
    readingValid = t > -55 && t < 60;
    if (readingValid) {
        tempC = t;
    } else {
        probe.begin();  // look for it again, in case it was unplugged
        probe.setWaitForConversion(false);
    }
    logic.update(millis(), readingValid, tempC);

    probe.requestTemperatures();
    requestedAt = millis();
}
#endif

// ---- Network ----

static void keepWifi() {
    static uint32_t lastTry = 0;
    static bool     wasUp   = false;
    bool            up      = WiFi.status() == WL_CONNECTED;
    if (up != wasUp) Serial.println(up ? "WIFI CONNECTED" : "WIFI LOST");
    wasUp = up;
    if (up) {
        lastTry = millis();
    } else if (millis() - lastTry > 60000) {
        lastTry = millis();
        WiFi.disconnect();
        WiFi.begin(net.ssid.c_str(), net.password.c_str());
    }
    // Connected to a router with no internet counts as lost too.
    linkWatch.update(millis(), WiFi.status() == WL_CONNECTED && !pingFailing);
}

static String pingMessage() {
    String temp = tempText() + " " + UNIT;
#ifdef TEST_BUTTON
    temp += " (bench test, not a real reading)";
#endif
    switch (logic.state()) {
        case State::ProbeFault:
            return "ALARM: temperature probe not responding";
        case State::TooWarm:
            return "ALARM: freezer too warm, " + temp + ", alarm point " + inUnits(logic.alarmAbove()) + " " + UNIT;
        case State::Warm:
            return "Warm for " + String(logic.warmFor(millis()) / 60000) + " min, " + temp;
        default:
            return "OK, " + temp;
    }
}

static bool sendPing(bool alarm) {
    WiFiClientSecure client;
    // Certificate not checked: nothing secret is sent, and an expired root
    // certificate would otherwise stop the alarms years from now.
    client.setInsecure();
    client.setHandshakeTimeout(15);
    HTTPClient http;
    http.setConnectTimeout(10000);
    http.setTimeout(10000);
    if (!http.begin(client, String(net.pingUrl.c_str()) + (alarm ? "/fail" : ""))) return false;
    int    code  = http.POST(pingMessage());
    String reply = code > 0 ? http.getString() : String();
    http.end();
    Serial.printf("Ping: %d %s\n", code, reply.c_str());
    badPingUrl = code == 404 || reply.indexOf("not found") >= 0;
    return code == 200 && !badPingUrl;
}

static void checkIn() {
    static bool     tried = false, lastOk = false, sentAlarm = false;
    static uint32_t lastTry = 0;

    if (!net.complete() || WiFi.status() != WL_CONNECTED || logic.state() == State::Starting) return;

    bool     alarm   = logic.alarm();
    bool     changed = tried && alarm != sentAlarm;
    // A check-in blocks the screen for a few seconds: hold routine ones until
    // setup closes, which it does by itself. Alarms never wait.
    if (setupOpen && !alarm) return;
    uint32_t wait    = lastOk ? PING_EVERY_MS : PING_RETRY_MS;
    if (tried && !changed && millis() - lastTry < wait) return;

    cydTone(0);  // the request can take a few seconds: don't leave a note hanging
    lastOk      = sendPing(alarm);
    pingFailing = !lastOk;
    tried     = true;
    sentAlarm = alarm;
    lastTry   = millis();
    if (lastOk) {
        everPinged = true;
        lastPingOk = millis();
    }
}

// ---- Speaker ----

static void soundAlarm() {
    static Problem last = Problem::None;
    Problem        now  = problem();
    if (now != last) {  // a new problem makes noise again
        silenced = false;
        last     = now;
        if (now != Problem::None && setupOpen) {  // and must be seen
            setupOpen  = false;
            fullRedraw = true;
        }
    }
    if (now == Problem::None || !settings.sound) {
        cydTone(0);
        return;
    }
    if (silenced && millis() - silencedAt >= SILENCE_MS) silenced = false;

    if (now == Problem::Wifi) {  // one low beep every 5 seconds
        cydTone(!silenced && millis() % 5000 < 250 ? 1200 : 0);
        return;
    }
    uint32_t phase = millis() % 2000;  // freezer: two high beeps every 2 seconds
    bool     beep  = phase < 250 || (phase >= 400 && phase < 650);
    cydTone(!silenced && beep ? 2400 : 0);
}

// ---- Screen ----

struct Button {
    int         x, y, w, h;
    const char* label;
    uint16_t    color;

    bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
    void draw() const {
        display.fillRoundRect(x, y, w, h, 8, color);
        display.setFont(&fonts::FreeSansBold12pt7b);
        display.setTextSize(1);
        display.setTextDatum(middle_center);
        display.setTextPadding(0);
        display.setTextColor(TFT_WHITE);
        display.drawString(label, x + w / 2, y + h / 2);
    }
};

static const Button setupButton  = { 232, 172, 84, 60, "SETUP", TFT_NAVY };
static const Button minusButton  = { 6, 56, 70, 54, "-", TFT_NAVY };
static const Button plusButton   = { 244, 56, 70, 54, "+", TFT_NAVY };
static const Button soundButton  = { 6, 134, 148, 46, "SOUND", 0 };
static const Button wifiButton   = { 166, 134, 148, 46, "WIFI ALARM", 0 };
static const Button cancelButton = { 6, 188, 148, 48, "CANCEL", TFT_MAROON };
static const Button saveButton   = { 166, 188, 148, 48, "SAVE", TFT_DARKGREEN };

// An on/off button: the name with its state underneath
static void drawToggle(const Button& b, bool on) {
    display.fillRoundRect(b.x, b.y, b.w, b.h, 8, on ? TFT_DARKGREEN : TFT_DARKGREY);
    display.setFont(&fonts::FreeSansBold9pt7b);
    display.setTextSize(1);
    display.setTextDatum(middle_center);
    display.setTextPadding(0);
    display.setTextColor(TFT_WHITE);
    display.drawString(b.label, b.x + b.w / 2, b.y + 14);
    display.drawString(on ? "ON" : "OFF", b.x + b.w / 2, b.y + 33);
}

// Text that replaces itself without flicker. width is cleared around x.
static void drawText(int x, int y, int width, textdatum_t datum, const lgfx::IFont* font, const String& text, uint16_t color) {
    display.setFont(font);
    display.setTextSize(1);
    display.setTextDatum(datum);
    display.setTextColor(color, TFT_BLACK);
    display.setTextPadding(width);
    display.drawString(text, x, y);
}

// One of the small lines at the bottom left, beside the SETUP button
static void drawLine(int y, const String& text, uint16_t color, String& shown) {
    String key = text + "|" + color;
    if (key == shown) return;
    shown = key;
    drawText(6, y, 222, middle_left, &fonts::FreeSans9pt7b, text, color);
}

static void drawBanner(const String& text, uint16_t color) {
    display.fillRect(0, 0, display.width(), 50, color);
    display.setTextSize(1);
    display.setFont(&fonts::FreeSansBold18pt7b);
    if (display.textWidth(text) > display.width() - 10) display.setFont(&fonts::FreeSansBold12pt7b);
    display.setTextDatum(middle_center);
    display.setTextPadding(0);
    display.setTextColor(color == TFT_ORANGE ? TFT_BLACK : TFT_WHITE);
    display.drawString(text, display.width() / 2, 25);
}

static void drawSetup(bool redraw) {
    static Settings shown;
    if (redraw) {
        drawBanner(String("ALARM ABOVE (") + UNIT + ")", TFT_DARKGREY);
        minusButton.draw();
        plusButton.draw();
        cancelButton.draw();
        saveButton.draw();
    }
    if (redraw || edit.sound != shown.sound) drawToggle(soundButton, edit.sound);
    if (redraw || edit.wifiAlarm != shown.wifiAlarm) drawToggle(wifiButton, edit.wifiAlarm);
    if (redraw || edit.limitC != shown.limitC) {
        drawText(160, 83, 160, middle_center, &fonts::Font7, inUnits(edit.limitC), TFT_WHITE);
        drawText(160, 121, 300, middle_center, &fonts::FreeSans9pt7b,
                 "Clears at " + inUnits(edit.limitC - RECOVER_MARGIN_C) + " " + UNIT, TFT_LIGHTGREY);
    }
    shown = edit;
}

static void drawMain(bool redraw) {
    static String shownBanner, shownTemp, shownLimit, shownNet, shownPing;
    if (redraw) {
        shownBanner = shownTemp = shownLimit = shownNet = shownPing = "";
        setupButton.draw();
        if (!settings.sound) drawText(274, 160, 0, middle_center, &fonts::FreeSans9pt7b, "Sound off", TFT_YELLOW);
    }

    String   banner;
    uint16_t color = TFT_RED;
    switch (logic.state()) {
        case State::Starting:
            banner = "STARTING";
            color  = TFT_DARKGREY;
            break;
        case State::Ok:
            banner = "FREEZER OK";
            color  = TFT_DARKGREEN;
            break;
        case State::Warm:
            banner = "WARM " + String(logic.warmFor(millis()) / 60000) + " MIN";
            color  = TFT_ORANGE;
            break;
        case State::TooWarm:
            banner = "TOO WARM";
            break;
        case State::ProbeFault:
            banner = "PROBE FAULT";
            break;
    }
    if (problem() == Problem::Wifi) {
        banner = WiFi.status() == WL_CONNECTED ? "CHECK-IN FAILED" : "NO WIFI";
        color  = TFT_ORANGE;
    }
    if (problem() != Problem::None && settings.sound && silenced) banner += " (quiet)";
    if (banner != shownBanner) {
        shownBanner = banner;
        drawBanner(banner, color);
    }

    String temp = tempText();
    if (temp != shownTemp) {
        shownTemp = temp;
        display.setFont(&fonts::Font7);
        display.setTextSize(1.6f);
        display.setTextDatum(middle_center);
        display.setTextPadding(270);
        display.setTextColor(TFT_WHITE, TFT_BLACK);
        display.drawString(temp, 140, 110);
        drawText(297, 87, 0, middle_center, &fonts::FreeSansBold18pt7b, UNIT, TFT_WHITE);
#ifdef TEST_BUTTON
        drawText(293, 127, 0, middle_center, &fonts::FreeSans9pt7b, "TEST", TFT_YELLOW);
#endif
    }

    drawLine(176, "Alarm above " + inUnits(logic.alarmAbove()) + " " + UNIT, TFT_LIGHTGREY, shownLimit);

    bool   online = WiFi.status() == WL_CONNECTED;
    String wifi   = !net.complete() ? "Set up WiFi over USB" : online ? "WiFi connected" : "No WiFi, no alerts";
    drawLine(200, wifi, online ? TFT_LIGHTGREY : TFT_YELLOW, shownNet);

    uint32_t mins = (millis() - lastPingOk) / 60000;
    String   ping = badPingUrl    ? String("Wrong ping URL")
                    : !everPinged ? String("No check-in yet")
                                  : "Last check-in " + String(mins) + " min ago";
    bool     good = everPinged && !badPingUrl && mins < 10;
    drawLine(224, ping, good ? TFT_LIGHTGREY : TFT_YELLOW, shownPing);
}

static void drawScreen() {
    static uint32_t lastDraw = 0;
    static bool     first    = true;
    bool            redraw   = first || fullRedraw;
    if (!redraw && !setupOpen && millis() - lastDraw < 250) return;
    lastDraw   = millis();
    first      = false;
    fullRedraw = false;
    if (redraw) display.fillScreen(TFT_BLACK);
    if (setupOpen) {
        drawSetup(redraw);
    } else {
        drawMain(redraw);
    }
}

// ---- Touch ----

static void openSetup(bool open) {
    setupOpen    = open;
    fullRedraw   = true;
    setupTouched = millis();
    edit         = settings;
}

static void stepLimit(int direction) {
    constexpr float STEP_C = SHOW_FAHRENHEIT ? 1 / 1.8f : 0.5f;
    edit.limitC = constrain(edit.limitC + direction * STEP_C, ALARM_MIN_C, ALARM_MAX_C);
}

static void handleTouch() {
    static bool     wasDown = false, ignore = false;
    static uint32_t nextRepeat = 0;

    int  x = -1, y = -1;
    bool down    = cydTouch(x, y) || cydBootPressed();
    bool pressed = down && !wasDown;
    wasDown      = down;

    if (setupOpen && millis() - setupTouched >= SETUP_TIMEOUT_MS) openSetup(false);
    if (!down) return;

    // While the alarm sounds, the first tap anywhere only quiets it.
    if (pressed) ignore = false;
    if (pressed && problem() != Problem::None && settings.sound && !silenced) {
        silenced   = true;
        silencedAt = millis();
        ignore     = true;
    }
    if (ignore) return;

    if (!setupOpen) {
        if (pressed && setupButton.contains(x, y)) {
            openSetup(true);
            ignore = true;  // the same touch must not work a setup button
        }
        return;
    }

    setupTouched = millis();
    int direction = plusButton.contains(x, y) ? 1 : minusButton.contains(x, y) ? -1 : 0;
    if (direction && (pressed || (int32_t)(millis() - nextRepeat) >= 0)) {
        stepLimit(direction);
        nextRepeat = millis() + (pressed ? 500 : 120);  // hold to run
    }
    if (!pressed) return;
    if (soundButton.contains(x, y)) {
        edit.sound = !edit.sound;
        if (edit.sound) {  // let it be heard
            cydTone(2400);
            delay(150);
            cydTone(0);
        }
    } else if (wifiButton.contains(x, y)) {
        edit.wifiAlarm = !edit.wifiAlarm;
    } else if (cancelButton.contains(x, y)) {
        openSetup(false);
    } else if (saveButton.contains(x, y)) {
        if (saveSettings(edit)) {
            settings = edit;
            logic.setAlarmAbove(settings.limitC);
            openSetup(false);
        } else {
            drawBanner("SAVE FAILED", TFT_RED);
        }
    }
}

// ---- Main ----

void setup() {
    Serial.setRxBufferSize(512);  // a whole settings line, while a check-in blocks the loop
    Serial.begin(115200);
    cydBegin();
    loadSettings();
    loadNet();

    // Restart if anything hangs. healthchecks.io notices if that does not help.
    esp_task_wdt_init(90, true);
    enableLoopWDT();

    if (settings.sound) {  // speaker test
        cydTone(2400);
        delay(150);
        cydTone(0);
    }

#ifdef TEST_BUTTON
    pinMode(PIN_TEST, INPUT_PULLUP);
#else
    probe.begin();
    probe.setWaitForConversion(false);
    probe.requestTemperatures();
#endif

    if (net.complete()) {
        WiFi.persistent(false);
        WiFi.mode(WIFI_STA);
        WiFi.setAutoReconnect(true);
        WiFi.begin(net.ssid.c_str(), net.password.c_str());
    }
}

void loop() {
    readProbe();
    readUsb();
    if (net.complete()) keepWifi();
    handleTouch();
    soundAlarm();
    drawScreen();
    checkIn();
    delay(20);
}
