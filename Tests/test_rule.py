#!/usr/bin/env python3
"""
Unit tests for the combined storm rule in combined/combined.ino.

The sketch runs two rules at once and raises the alarm when either one fires,
clearing only when both have eased. This mirrors that union on the laptop, so
the behaviour can be checked without waiting for weather:

    python test_rule.py

Rules under test
  * rule B alone: a fast 30 minute fall alarms before the 3 hour window fills
  * rule A alone: a slow 3 hour fall alarms once the window is full
  * both at once are both named
  * a fast storm does not clear while the 3 hour total is still high
  * the two-reading confirmation stops a single steep sample
  * nothing alarms before seven readings, when the rate cannot be measured
  * a six-column CSV row goes through log_weather.parse_row, and so does the
    five-column row the older builds still send
"""

import os
import sys

# The logger lives with the scripts it belongs to, so point Python at it.
WEATHER = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                       "WeatherMonitor")
sys.path.insert(0, WEATHER)

import log_weather

SAMPLE_MIN = 5              # the real sample interval
WINDOW_SAMPLES = 37         # 3 hours
RATE_SAMPLES = 7            # 30 minutes, the newest slice of the same buffer

ALARM_DROP_HPA = 3.0        # rule A
CLEAR_DROP_HPA = 1.5
ALARM_SLOPE_HPA_HR = -1.6   # rule B
CLEAR_SLOPE_HPA_HR = -0.8
CONFIRM_SAMPLES = 2


class Monitor:
    """The rule half of the sketch: history, both rules, the alarm latch."""

    def __init__(self):
        self.history = []
        self.alarm = False
        self.falling = 0

    # --- the numbers the rules read -----------------------------------
    def fall(self):
        return self.history[0] - self.history[-1]

    def slope(self):
        if len(self.history) < RATE_SAMPLES:
            return 0.0
        hours = (RATE_SAMPLES - 1) * SAMPLE_MIN / 60.0
        return (self.history[-1] - self.history[-RATE_SAMPLES]) / hours

    # --- one sample ---------------------------------------------------
    def sample(self, pressure):
        self.history.append(pressure)
        if len(self.history) > WINDOW_SAMPLES:
            self.history.pop(0)

        fall, slope = self.fall(), self.slope()

        if len(self.history) >= RATE_SAMPLES and slope <= ALARM_SLOPE_HPA_HR:
            self.falling += 1
        else:
            self.falling = 0

        fall_on = len(self.history) == WINDOW_SAMPLES and fall >= ALARM_DROP_HPA
        rate_on = len(self.history) >= RATE_SAMPLES and self.falling >= CONFIRM_SAMPLES

        if not self.alarm and (fall_on or rate_on):
            self.alarm = True
        elif self.alarm and fall < CLEAR_DROP_HPA and slope > CLEAR_SLOPE_HPA_HR:
            self.alarm = False
            self.falling = 0

    # --- what row 2 would say -----------------------------------------
    def reason(self):
        fall_on = len(self.history) == WINDOW_SAMPLES and self.fall() >= ALARM_DROP_HPA
        rate_on = len(self.history) >= RATE_SAMPLES and self.falling >= CONFIRM_SAMPLES
        return (1 if fall_on else 0) | (2 if rate_on else 0)


def ramp(start, count, step):
    """`count` samples starting at `start`, each `step` hPa from the one before."""
    return [start + step * i for i in range(count)]


def test_rate_alone_alarms_before_the_window_fills():
    m = Monitor()
    # 0.15 hPa every 5 minutes is 1.8 hPa/h, faster than rule B's 1.6.
    for pressure in ramp(1013.0, 9, -0.15):
        m.sample(pressure)

    assert m.alarm, "the rate rule should alarm inside the first half hour"
    assert len(m.history) < WINDOW_SAMPLES, "rule A cannot be responsible yet"
    assert m.fall() < ALARM_DROP_HPA, "the total fall is still under 3 hPa"
    assert m.reason() == 2, "row 2 should name the rate, not the 3 hour fall"


def test_fall_alone_alarms_when_the_window_fills():
    m = Monitor()
    # 0.085 hPa every 5 minutes is about 1.0 hPa/h: under rule B, but 3.06 hPa
    # across the 3 hours, so rule A is the one.
    for pressure in ramp(1013.0, WINDOW_SAMPLES, -0.085):
        m.sample(pressure)

    assert m.alarm, "a slow 3 hour slide should still alarm"
    assert m.slope() > ALARM_SLOPE_HPA_HR, "rule B is not the one firing here"
    assert m.reason() == 1, "row 2 should name the 3 hour fall"


def test_both_rules_are_named_when_both_fire():
    m = Monitor()
    # 0.16 hPa every 5 minutes is 1.92 hPa/h and 5.76 hPa over 3 hours.
    for pressure in ramp(1013.0, WINDOW_SAMPLES, -0.16):
        m.sample(pressure)

    assert m.alarm
    assert m.reason() == 3, "row 2 should say BOTH"


def test_fast_storm_does_not_clear_while_the_total_still_falls():
    m = Monitor()
    for pressure in ramp(1013.0, 20, -0.2):
        m.sample(pressure)
    assert m.alarm and m.reason() == 2

    # The rate stops dead, but the 3.8 hPa already lost is still in the window:
    # rule A is not satisfied, yet the storm has not gone anywhere.
    for _ in range(5):
        m.sample(m.history[-1])

    assert m.slope() > CLEAR_SLOPE_HPA_HR, "the rate has eased"
    assert m.fall() >= CLEAR_DROP_HPA, "but the fall is still past the clear level"
    assert m.alarm, "clearing needs both rules to ease"


def test_three_hour_rule_alone_clears_when_pressure_holds():
    m = Monitor()
    for pressure in ramp(1013.0, WINDOW_SAMPLES, -0.085):
        m.sample(pressure)
    assert m.alarm

    # Hold steady for a whole window: the oldest reading is now the flat one,
    # so the fall and the rate are both clear.
    for _ in range(WINDOW_SAMPLES):
        m.sample(m.history[-1])

    assert not m.alarm, "with both rules clear the alarm should stop"
    assert m.reason() == 0


def test_one_steep_sample_does_not_alarm():
    m = Monitor()
    for pressure in ramp(1013.0, 10, -0.02):
        m.sample(pressure)

    m.sample(m.history[-1] - 0.6)     # one fast drop: -7 hPa/h
    assert not m.alarm, "the first reading past the limit must not alarm"

    m.sample(m.history[-1])           # and it is over: the count restarts
    assert not m.alarm
    assert m.falling == 0


def test_nothing_alarms_before_seven_readings():
    m = Monitor()
    for pressure in ramp(1013.0, RATE_SAMPLES - 1, -0.5):
        m.sample(pressure)

    assert list(m.history) == ramp(1013.0, RATE_SAMPLES - 1, -0.5)
    assert m.slope() == 0.0, "a rate needs two readings to exist"
    assert not m.alarm, "six readings cannot raise either rule"


def test_six_column_row_parses():
    row = log_weather.parse_row("5000,1010.50,21.5,1.20,-1.30,OK")

    assert row is not None, "the combined sketch's row must parse"
    assert len(row) == 6
    assert row[3] == 1.20, "column 4 is still the fall"
    assert row[4] == -1.30, "column 5 is the rate"
    assert row[5] == "OK"


def test_five_column_row_still_parses():
    row = log_weather.parse_row("5000,1010.50,21.5,1.20,STORM")

    assert row is not None, "the older builds' rows must keep working"
    assert row[3] == 1.20
    assert row[4] == "", "the rate the older builds do not send stays empty"
    assert row[5] == "STORM"


def main():
    tests = [v for k, v in sorted(globals().items()) if k.startswith("test_")]
    failed = 0

    for test in tests:
        try:
            test()
        except AssertionError as error:
            failed += 1
            print("FAIL " + test.__name__ + ": " + str(error))
        else:
            print("ok   " + test.__name__)

    print("")
    if failed:
        print(str(failed) + " of " + str(len(tests)) + " failed")
        return 1

    print("all " + str(len(tests)) + " combined-rule tests passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
