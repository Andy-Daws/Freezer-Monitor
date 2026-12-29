// PC test of the alarm logic: g++ -std=c++11 -I../src alarm_test.cpp && ./a.out
#include <cstdio>
#include "AlarmLogic.h"

static int fails = 0;
#define CHECK(x) do { if (!(x)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
constexpr uint32_t MIN = 60000;

int main() {
    {   // door opening shorter than the delay: no alarm
        AlarmLogic a; a.update(0, true, -18); CHECK(a.state() == State::Ok);
        a.update(1 * MIN, true, -5); CHECK(a.state() == State::Warm);
        a.update(30 * MIN, true, -5); CHECK(!a.alarm());
        a.update(30 * MIN + 1, true, -13); CHECK(a.state() == State::Ok);
        a.update(40 * MIN, true, -5); a.update(69 * MIN, true, -5); CHECK(!a.alarm());
        a.update(70 * MIN, true, -5); CHECK(a.state() == State::TooWarm);
        a.update(71 * MIN, true, -13); CHECK(a.alarm());   // not cold enough to clear
        a.update(72 * MIN, true, -14); CHECK(a.state() == State::Ok);
    }
    {   // probe missing from the start, then back
        AlarmLogic a; a.update(5000, false, 0); CHECK(a.state() == State::Starting);
        a.update(5000 + 2 * MIN, false, 0); CHECK(a.state() == State::ProbeFault);
        a.update(5001 + 2 * MIN, true, -18); CHECK(a.state() == State::Ok);
    }
    {   // bad readings do not reset the warm timer
        AlarmLogic a; a.update(0, true, -5); a.update(10 * MIN, false, 0); CHECK(a.state() == State::ProbeFault);
        a.update(30 * MIN, true, -5); CHECK(a.state() == State::TooWarm);
    }
    {   // a new alarm point
        AlarmLogic a; a.update(0, true, -11); a.update(30 * MIN, true, -11); CHECK(a.alarm());
        a.setAlarmAbove(-11.5f); CHECK(a.alarm());              // still too warm for it
        a.setAlarmAbove(-10); CHECK(a.state() == State::Ok);   // now within it
        a.update(31 * MIN, true, -11); CHECK(a.state() == State::Ok);
        a.setAlarmAbove(-20); a.update(32 * MIN, true, -18); CHECK(a.state() == State::Warm);
        a.update(62 * MIN, true, -18); CHECK(a.alarm());
        a.update(63 * MIN, true, -21); CHECK(a.alarm());
        a.update(64 * MIN, true, -22); CHECK(!a.alarm());
    }
    {   // changing the alarm point does not restart the warm timer
        AlarmLogic a; a.update(0, true, -5); a.setAlarmAbove(-10);
        a.update(30 * MIN, true, -5); CHECK(a.alarm());
    }
    {   // Wi-Fi: short drops are ignored, a long one is reported until it is back
        LinkWatch w; w.update(0, false); CHECK(!w.lost());
        w.update(4 * MIN, false); CHECK(!w.lost());
        w.update(4 * MIN + 1, true); w.update(9 * MIN, false); CHECK(!w.lost());
        w.update(9 * MIN + 1, false); CHECK(w.lost());
        w.update(10 * MIN, true); CHECK(!w.lost());
    }
    {   // millis() rolls over after 49 days
        AlarmLogic a; uint32_t t = 0u - 10 * MIN; a.update(t, true, -5);
        a.update(t + 29 * MIN, true, -5); CHECK(!a.alarm());
        a.update(t + 30 * MIN, true, -5); CHECK(a.alarm());
    }
    printf(fails ? "%d failed\n" : "All passed\n", fails);
    return fails;
}
