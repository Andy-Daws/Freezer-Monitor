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
#include "secrets.h"

static OneWire           oneWire(PIN_PROBE);
static DallasTemperature probe(&oneWire);
static AlarmLogic        logic;

static bool  readingValid = false;
static float tempC        = 0;

static bool     everPinged   = false;
static uint32_t lastPingOk   = 0;
static bool     badPingUrl   = false;
static bool     silenced     = false;
static uint32_t silencedAt   = 0;

// Setup screen
static bool     setupOpen    = false;
static bool     fullRedraw   = false;
static float    editLimit    = 0;
static uint32_t setupTouched = 0;

static const bool configured = !strstr(PING_URL, "your-uuid") && strcmp(WIFI_SSID, "your-wifi-name") != 0;

static const char* const UNIT = SHOW_FAHRENHEIT ? "F" : "C";

static String inUnits(float c) {
    return String(SHOW_FAHRENHEIT ? c * 1.8f + 32 : c, 1);
}

static String tempText() {
    return readingValid ? inUnits(tempC) : String("--.-");
}

// ---- Saved alarm point ----

static void loadLimit() {
    Preferences prefs;
    if (!prefs.begin("freezer", true)) return;  // nothing saved yet
    float limit = prefs.getFloat("alarmC", ALARM_DEFAULT_C);
    prefs.end();
    if (limit >= ALARM_MIN_C && limit <= ALARM_MAX_C) logic.setAlarmAbove(limit);
}

static bool saveLimit(float limit) {
    Preferences prefs;
    if (!prefs.begin("freezer", false)) return false;
    bool ok = prefs.putFloat("alarmC", limit) == sizeof(float);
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
    if (WiFi.status() == WL_CONNECTED) {
        lastTry = millis();
    } else if (millis() - lastTry > 60000) {
        lastTry = millis();
        WiFi.disconnect();
        WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    }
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
    if (!http.begin(client, String(PING_URL) + (alarm ? "/fail" : ""))) return false;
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

    if (!configured || WiFi.status() != WL_CONNECTED || logic.state() == State::Starting) return;

    bool     alarm   = logic.alarm();
    bool     changed = tried && alarm != sentAlarm;
    // A check-in blocks the screen for a few seconds: hold routine ones until
    // setup closes, which it does by itself. Alarms never wait.
    if (setupOpen && !alarm) return;
    uint32_t wait    = lastOk ? PING_EVERY_MS : PING_RETRY_MS;
    if (tried && !changed && millis() - lastTry < wait) return;

    cydTone(0);  // the request can take a few seconds: don't leave a note hanging
    lastOk    = sendPing(alarm);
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
    static State lastState = State::Starting;
    State        state     = logic.state();
    if (state != lastState) {  // a new problem makes noise again
        silenced  = false;
        lastState = state;
        if (logic.alarm() && setupOpen) {  // and must be seen
            setupOpen  = false;
            fullRedraw = true;
        }
    }
    if (!logic.alarm()) {
        cydTone(0);
        return;
    }
    if (silenced && millis() - silencedAt >= SILENCE_MS) silenced = false;

    uint32_t phase = millis() % 2000;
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
static const Button minusButton  = { 6, 78, 70, 70, "-", TFT_NAVY };
static const Button plusButton   = { 244, 78, 70, 70, "+", TFT_NAVY };
static const Button cancelButton = { 6, 186, 148, 48, "CANCEL", TFT_MAROON };
static const Button saveButton   = { 166, 186, 148, 48, "SAVE", TFT_DARKGREEN };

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
    static float shownLimit = 0;
    if (redraw) {
        drawBanner("SETUP", TFT_DARKGREY);
        drawText(160, 64, 0, middle_center, &fonts::FreeSans9pt7b, String("Alarm above (") + UNIT + ")", TFT_LIGHTGREY);
        minusButton.draw();
        plusButton.draw();
        cancelButton.draw();
        saveButton.draw();
    }
    if (!redraw && editLimit == shownLimit) return;
    shownLimit = editLimit;
    drawText(160, 113, 160, middle_center, &fonts::Font7, inUnits(editLimit), TFT_WHITE);
    drawText(160, 168, 300, middle_center, &fonts::FreeSans9pt7b,
             "Clears at " + inUnits(editLimit - RECOVER_MARGIN_C) + " " + UNIT, TFT_LIGHTGREY);
}

static void drawMain(bool redraw) {
    static String shownBanner, shownTemp, shownLimit, shownNet, shownPing;
    if (redraw) {
        shownBanner = shownTemp = shownLimit = shownNet = shownPing = "";
        setupButton.draw();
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
    if (logic.alarm() && silenced) banner += " (quiet)";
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
    String net    = !configured ? "Fill in secrets.h" : online ? "WiFi connected" : "No WiFi, no alerts";
    drawLine(200, net, configured && online ? TFT_LIGHTGREY : TFT_YELLOW, shownNet);

    uint32_t mins = (millis() - lastPingOk) / 60000;
    String   ping = badPingUrl    ? String("Wrong PING_URL")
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
    editLimit    = logic.alarmAbove();
}

static void stepLimit(int direction) {
    constexpr float STEP_C = SHOW_FAHRENHEIT ? 1 / 1.8f : 0.5f;
    editLimit = constrain(editLimit + direction * STEP_C, ALARM_MIN_C, ALARM_MAX_C);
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
    if (pressed && logic.alarm() && !silenced) {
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
    if (cancelButton.contains(x, y)) {
        openSetup(false);
    } else if (saveButton.contains(x, y)) {
        if (saveLimit(editLimit)) {
            logic.setAlarmAbove(editLimit);
            openSetup(false);
        } else {
            drawBanner("SAVE FAILED", TFT_RED);
        }
    }
}

// ---- Main ----

void setup() {
    Serial.begin(115200);
    cydBegin();
    loadLimit();

    // Restart if anything hangs. healthchecks.io notices if that does not help.
    esp_task_wdt_init(90, true);
    enableLoopWDT();

    cydTone(2400);  // speaker test
    delay(150);
    cydTone(0);

#ifdef TEST_BUTTON
    pinMode(PIN_TEST, INPUT_PULLUP);
#else
    probe.begin();
    probe.setWaitForConversion(false);
    probe.requestTemperatures();
#endif

    if (configured) {
        WiFi.persistent(false);
        WiFi.mode(WIFI_STA);
        WiFi.setAutoReconnect(true);
        WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    }
}

void loop() {
    readProbe();
    if (configured) keepWifi();
    handleTouch();
    soundAlarm();
    drawScreen();
    checkIn();
    delay(20);
}
