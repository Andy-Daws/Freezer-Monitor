// Freezer monitor: DS18B20 probe, CYD screen, alerts through healthchecks.io.
#include <Arduino.h>
#include <DallasTemperature.h>
#include <HTTPClient.h>
#include <OneWire.h>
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

static const bool configured = !strstr(PING_URL, "your-uuid") && strcmp(WIFI_SSID, "your-wifi-name") != 0;

static String tempText() {
    if (!readingValid) return "--.-";
    return String(SHOW_FAHRENHEIT ? tempC * 1.8f + 32 : tempC, 1);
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
    String temp = tempText() + (SHOW_FAHRENHEIT ? " F" : " C");
#ifdef TEST_BUTTON
    temp += " (bench test, not a real reading)";
#endif
    switch (logic.state()) {
        case State::ProbeFault:
            return "ALARM: temperature probe not responding";
        case State::TooWarm:
            return "ALARM: freezer too warm, " + temp;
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
    }
    if (!logic.alarm()) {
        cydTone(0);
        return;
    }
    if (cydTapped()) {
        silenced   = true;
        silencedAt = millis();
    }
    if (silenced && millis() - silencedAt >= SILENCE_MS) silenced = false;

    uint32_t phase = millis() % 2000;
    bool     beep  = phase < 250 || (phase >= 400 && phase < 650);
    cydTone(!silenced && beep ? 2400 : 0);
}

// ---- Screen ----

static void drawLine(int y, const lgfx::IFont* font, const String& text, uint16_t color, String& shown) {
    String key = text + "|" + color;
    if (key == shown) return;
    shown = key;
    display.setFont(font);
    display.setTextSize(1);
    display.setTextDatum(middle_center);
    display.setTextColor(color, TFT_BLACK);
    display.setTextPadding(display.width());
    display.drawString(text, display.width() / 2, y);
}

static void drawScreen() {
    static uint32_t lastDraw = 0;
    static String   shownBanner, shownTemp, shownNet, shownPing;
    if (lastDraw && millis() - lastDraw < 250) return;
    lastDraw = millis();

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
        display.fillRect(0, 0, display.width(), 50, color);
        display.setFont(&fonts::FreeSansBold18pt7b);
        display.setTextSize(1);
        display.setTextDatum(middle_center);
        display.setTextPadding(0);
        display.setTextColor(color == TFT_ORANGE ? TFT_BLACK : TFT_WHITE);
        display.drawString(banner, display.width() / 2, 25);
    }

    String temp = tempText();
    if (temp != shownTemp) {
        shownTemp = temp;
        display.setFont(&fonts::Font7);
        display.setTextSize(1.6f);
        display.setTextDatum(middle_center);
        display.setTextPadding(270);
        display.setTextColor(TFT_WHITE, TFT_BLACK);
        display.drawString(temp, 140, 118);
        display.setFont(&fonts::FreeSansBold18pt7b);
        display.setTextSize(1);
        display.setTextPadding(0);
        display.drawString(SHOW_FAHRENHEIT ? "F" : "C", 297, 95);
#ifdef TEST_BUTTON
        display.setFont(&fonts::FreeSans9pt7b);
        display.setTextColor(TFT_YELLOW, TFT_BLACK);
        display.drawString("TEST", 293, 135);
#endif
    }

    bool   online = WiFi.status() == WL_CONNECTED;
    String net    = !configured ? "Fill in secrets.h" : online ? "WiFi connected" : "No WiFi - alerts are off";
    drawLine(188, &fonts::FreeSans9pt7b, net, configured && online ? TFT_LIGHTGREY : TFT_YELLOW, shownNet);

    uint32_t mins = (millis() - lastPingOk) / 60000;
    String   ping = badPingUrl    ? String("Wrong PING_URL - alerts are off")
                    : !everPinged ? String("No check-in yet")
                                  : "Last check-in " + String(mins) + " min ago";
    bool     good = everPinged && !badPingUrl && mins < 10;
    drawLine(216, &fonts::FreeSans9pt7b, ping, good ? TFT_LIGHTGREY : TFT_YELLOW, shownPing);
}

// ---- Main ----

void setup() {
    Serial.begin(115200);
    cydBegin();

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
    soundAlarm();
    drawScreen();
    checkIn();
    delay(20);
}
