# Freezer Monitor

Watches one freezer with a DS18B20 probe on a "Cheap Yellow Display" (ESP32-2432S028, resistive or capacitive touch).
Email alerts go through [healthchecks.io](https://healthchecks.io), which also emails when the monitor itself goes quiet: power cut, Wi-Fi down or a crash.

## Wiring

| DS18B20 wire | CYD connector CN1 |
|---|---|
| Red (3.3 V) | 3.3V |
| Black (ground) | GND |
| Yellow (data) | IO22 |

Fit a 4.7k resistor between data and 3.3 V. Wire colours vary, so check the probe's own listing.
Optional: a small 8 ohm speaker on the CYD's speaker connector for a local alarm.
Keep the CYD outside the freezer.

## Setup

1. On healthchecks.io, create a check with a period of 5 minutes and a grace time of 10 minutes. Copy its ping URL.
2. Copy `src/secrets.example.h` to `src/secrets.h` and fill in the Wi-Fi details (2.4 GHz only) and the ping URL. Git ignores this file.
3. Flash over USB: `pio run -t upload`

## Alarms

- **Too warm:** above the alarm point (-12 C until you change it) for 30 minutes. Clears 2 C below the alarm point.
- **Probe fault:** no good reading for 2 minutes.
- **No Wi-Fi:** no Wi-Fi, or check-ins failing, for 5 minutes. Screen and speaker only, one low beep every 5 seconds.
- **No check-in:** healthchecks.io sends this one about 15 minutes after the last check-in.

healthchecks.io emails when the check goes down and again when it recovers. For repeat emails while it is down, turn on reminders in its account settings.
Tap the screen or press BOOT to quiet the speaker for an hour. Emails are not affected.
To change the alarm point, tap SETUP, use - and + (hold to run), then SAVE. It is kept through a power cut.
Setup closes without saving after a minute, or if an alarm starts. Monitoring carries on while it is open.
SOUND turns all the beeps off, and the main screen then shows "Sound off". WIFI ALARM turns the No Wi-Fi alarm off. Neither affects emails.
The other limits and the pins are in `src/config.h`.

## Bench test on the FluidDial pendant (temporary)

`pio run -e pendant_test -t upload` builds a version that needs no probe. Unplug the pendant from the FluidNC controller first: they share the serial pins.
The yellow button switches a made-up temperature between -18 C and -5 C. The too-warm alarm follows after 10 seconds instead of 30 minutes.
Never leave this version on the real freezer. To put the pendant back, run `pio run -e cyddial -t upload` in the FluidDial project.

## Test it before relying on it

1. Unplug the probe: PROBE FAULT and an email after about 2 minutes.
2. Leave the probe at room temperature: TOO WARM and an email after 30 minutes.
3. Unplug the power: an email after about 15 minutes.

`test/alarm_test.cpp` checks the alarm logic on a PC with any C++ compiler.
