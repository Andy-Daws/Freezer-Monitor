// The alarm decisions, with no hardware in them so they can be tested on a PC.
#pragma once
#include "config.h"

enum class State { Starting, Ok, Warm, TooWarm, ProbeFault };

class AlarmLogic {
public:
    float alarmAbove() const { return _alarmAbove; }
    float recoverBelow() const { return _alarmAbove - RECOVER_MARGIN_C; }

    // A new limit clears the alarm only if the last reading is within it.
    // Otherwise the alarm, or the time already spent warm, carries on.
    void setAlarmAbove(float limitC) {
        _alarmAbove = limitC;
        if (_haveReading && _lastTemp <= limitC) {
            _warm    = false;
            _tooWarm = false;
        }
    }

    // Call with every reading, good or bad. now is millis().
    void update(uint32_t now, bool valid, float tempC) {
        if (!_begun) {
            _begun    = true;
            _lastGood = now;
        }
        if (!valid) {
            // The warm timer keeps running: a flaky probe must not reset it.
            if (now - _lastGood >= PROBE_FAULT_MS) {
                _probeFault = true;
            }
            return;
        }
        _haveReading = true;
        _probeFault  = false;
        _lastGood    = now;
        _lastTemp    = tempC;

        if (tempC > _alarmAbove) {
            if (!_warm) {
                _warm      = true;
                _warmSince = now;
            }
            if (now - _warmSince >= ALARM_DELAY_MS) {
                _tooWarm = true;
            }
        } else {
            _warm = false;
        }
        if (tempC <= recoverBelow()) {
            _tooWarm = false;
        }
    }

    State state() const {
        if (_probeFault) return State::ProbeFault;
        if (_tooWarm) return State::TooWarm;
        if (!_haveReading) return State::Starting;
        return _warm ? State::Warm : State::Ok;
    }
    bool     alarm() const { return _probeFault || _tooWarm; }
    uint32_t warmFor(uint32_t now) const { return _warm ? now - _warmSince : 0; }

private:
    bool     _begun = false, _haveReading = false;
    bool     _warm = false, _tooWarm = false, _probeFault = false;
    uint32_t _lastGood = 0, _warmSince = 0;
    float    _alarmAbove = ALARM_DEFAULT_C, _lastTemp = 0;
};
