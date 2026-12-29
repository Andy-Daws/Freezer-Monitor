#pragma once
#include <stdint.h>

// ---- Alarm ----
constexpr float    ALARM_ABOVE_C   = -12.0f;             // too warm above this...
#ifdef TEST_BUTTON
constexpr uint32_t ALARM_DELAY_MS  = 10UL * 1000;        // short, for the bench test
#else
constexpr uint32_t ALARM_DELAY_MS  = 30UL * 60 * 1000;   // ...for this long without a break
#endif
constexpr float    RECOVER_BELOW_C = -14.0f;             // alarm clears at or below this
constexpr uint32_t PROBE_FAULT_MS  = 2UL * 60 * 1000;    // no good reading for this long = alarm
constexpr uint32_t SILENCE_MS      = 60UL * 60 * 1000;   // a tap quiets the speaker for this long

// ---- Check-ins ----
// On healthchecks.io set the period to 5 minutes and the grace time to 10.
constexpr uint32_t PING_EVERY_MS = 5UL * 60 * 1000;
constexpr uint32_t PING_RETRY_MS = 30UL * 1000;

// ---- Display ----
constexpr bool SHOW_FAHRENHEIT = false;  // display and messages only; limits above stay in C
constexpr bool FLIP_SCREEN     = true;   // turn the picture upside down

// ---- Pins ----
constexpr int PIN_PROBE   = 22;  // DS18B20 data, on connector CN1
constexpr int PIN_SPEAKER = 26;  // CYD speaker connector
constexpr int PIN_BOOT    = 0;   // BOOT button, also silences
#ifdef TEST_BUTTON
constexpr int PIN_TEST    = 16;  // yellow button on the pendant
#endif
