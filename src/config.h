#pragma once
#include <stdint.h>

// ---- Alarm ----
// The alarm point is set on the screen (SETUP) and saved on the board.
constexpr float    ALARM_DEFAULT_C = -12.0f;             // until it is set: too warm above this...
#ifdef TEST_BUTTON
constexpr uint32_t ALARM_DELAY_MS  = 10UL * 1000;        // short, for the bench test
constexpr uint32_t WIFI_FAULT_MS   = 60UL * 1000;
#else
constexpr uint32_t ALARM_DELAY_MS  = 30UL * 60 * 1000;   // ...for this long without a break
constexpr uint32_t WIFI_FAULT_MS   = 5UL * 60 * 1000;    // no Wi-Fi or internet for this long = Wi-Fi alarm
#endif
constexpr float    RECOVER_MARGIN_C = 2.0f;              // alarm clears this far below the alarm point
constexpr float    ALARM_MIN_C     = -30.0f;             // range offered in setup
constexpr float    ALARM_MAX_C     = 0.0f;
constexpr uint32_t PROBE_FAULT_MS  = 2UL * 60 * 1000;    // no good reading for this long = alarm
constexpr uint32_t SILENCE_MS      = 60UL * 60 * 1000;   // a tap quiets the speaker for this long

// ---- Check-ins ----
// On healthchecks.io set the period to 5 minutes and the grace time to 10.
constexpr uint32_t PING_EVERY_MS = 5UL * 60 * 1000;
constexpr uint32_t PING_RETRY_MS = 30UL * 1000;

// ---- Display ----
constexpr bool SHOW_FAHRENHEIT = false;  // display and messages only; limits above stay in C
constexpr uint32_t SETUP_TIMEOUT_MS = 60UL * 1000;  // setup closes without saving when left alone
constexpr bool FLIP_SCREEN     = false;  // turn the picture upside down

// ---- Pins ----
constexpr int PIN_PROBE   = 22;  // DS18B20 data, on connector CN1
constexpr int PIN_SPEAKER = 26;  // CYD speaker connector
constexpr int PIN_BOOT    = 0;   // BOOT button, also silences
#ifdef TEST_BUTTON
constexpr int PIN_TEST    = 16;  // yellow button on the pendant
#endif
