#!/usr/bin/env python3
"""
Unit tests for the alarm mute button and the green "storm is leaving" LED.

These mirror the rules in weather_monitor/weather_monitor.ino exactly, so the state machine can
be checked on the laptop instead of by waiting for weather:

    python test_mute.py

Rules under test
  * a short press stops the red LED for the storm running now
  * a second short press does NOT restart the 30 minutes
  * a press held past LONG_PRESS_MS unmutes immediately
  * the mute expires after 30 minutes even if the storm continues
  * when the storm clears, the mute is discarded
  * a new storm alarms normally, no matter how recently the last one was muted
  * the green LED is lit only when pressure is rising and no alarm is running
"""

import sys

MUTE_MS = 30 * 60 * 1000
LONG_PRESS_MS = 800
DEBOUNCE_MS = 30
WINDOW_SAMPLES = 37
ALARM_DROP_HPA = 3.0
CLEAR_DROP_HPA = 1.5
RECOVER_RISE_HPA = 0.2


class Monitor:
    """The alarm, mute and green LED state machine from the sketch."""

    def __init__(self):
        self.now = 0
        self.history = []
        self.alarm = False
        self.muted = False
        self.mute_until = 0
        self.last_drop = 0.0

    # --- the button ---------------------------------------------------
    def _short_press(self):
        if self.alarm and not self.muted:      # already muted: no restart
            self.muted = True
            self.mute_until = self.now + MUTE_MS

    def _long_press(self):
        if self.muted:
            self.muted = False
            self.mute_until = 0

    def press(self, hold_ms=120):
        down_at = self.now

        if hold_ms >= LONG_PRESS_MS:
            self.now = down_at + LONG_PRESS_MS
            self._long_press()
            self.now = down_at + hold_ms
            return

        self.now = down_at + hold_ms
        if hold_ms >= DEBOUNCE_MS:             # anything shorter is bounce
            self._short_press()

    # --- the 1 second tick -------------------------------------------
    def tick(self):
        if self.muted and self.now >= self.mute_until:
            self.muted = False
            self.mute_until = 0

    def advance(self, ms):
        self.now += ms

    # --- a pressure sample -------------------------------------------
    def sample(self, pressure):
        self.history.append(pressure)
        if len(self.history) > WINDOW_SAMPLES:
            self.history.pop(0)

        full = len(self.history) >= WINDOW_SAMPLES
        drop = self.history[0] - self.history[-1]
        self.last_drop = drop

        if not self.alarm and full and drop >= ALARM_DROP_HPA:
            self.alarm = True
            self.muted = False                 # new storm, new alarm
            self.mute_until = 0
        elif self.alarm and drop < CLEAR_DROP_HPA:
            self.alarm = False
            self.muted = False                 # that storm is over
            self.mute_until = 0

    # --- outputs ------------------------------------------------------
    def rising(self):
        if len(self.history) < WINDOW_SAMPLES:
            return False
        return (self.history[-1] - self.history[-4]) >= RECOVER_RISE_HPA

    def green(self):
        return (not self.alarm) and self.rising()

    def red_led(self):
        return self.alarm and not self.muted


def storming_monitor():
    """A monitor with a full window and a 4 hPa fall: alarm on."""
    m = Monitor()
    for i in range(WINDOW_SAMPLES):
        m.sample(1013.0 - 4.0 * i / (WINDOW_SAMPLES - 1))
    return m


def test_short_press_mutes():
    m = storming_monitor()
    assert m.alarm and not m.muted
    assert m.red_led()

    m.press(120)
    assert m.muted, "a short press should mute the running storm"
    assert not m.red_led(), "the red LED must be dark while muted"
    assert m.alarm, "muting must not touch the alarm state itself"


def test_second_press_does_not_restart():
    m = storming_monitor()
    m.press(120)
    first_deadline = m.mute_until

    m.advance(10 * 60 * 1000)      # ten minutes pass
    m.press(120)                   # press again while muted
    assert m.mute_until == first_deadline, "the 30 minutes must not restart"

    m.advance(20 * 60 * 1000)      # original 30 minutes are up
    m.tick()
    assert not m.muted, "the mute must expire on the original clock"
    assert m.red_led(), "the alarm must come back when the mute expires"


def test_long_press_unmutes():
    m = storming_monitor()
    m.press(120)
    assert m.muted

    m.press(LONG_PRESS_MS + 200)
    assert not m.muted, "a long press should unmute at once"
    assert m.red_led()


def test_expiry_rearms_alarm():
    m = storming_monitor()
    m.press(120)
    m.advance(MUTE_MS)
    m.tick()
    assert not m.muted
    assert m.red_led()


def test_storm_clear_discards_mute():
    m = storming_monitor()
    m.press(120)
    assert m.muted

    # Pressure recovers above the clear threshold: same storm shape as the
    # sketch, the drop is back under 1.5 hPa.
    for i in range(WINDOW_SAMPLES):
        m.sample(1009.0 + 3.0 * i / (WINDOW_SAMPLES - 1))

    assert not m.alarm, "the alarm should clear on recovery"
    assert not m.muted, "the mute dies with the storm it belonged to"


def test_new_storm_alarms_while_still_muted_earlier():
    m = storming_monitor()
    m.press(120)
    assert m.muted

    # Recovery, then a brand new fall inside the original 30 minutes.
    for i in range(WINDOW_SAMPLES):
        m.sample(1009.0 + 3.0 * i / (WINDOW_SAMPLES - 1))
    for i in range(WINDOW_SAMPLES):
        m.sample(1012.0 - 5.0 * i / (WINDOW_SAMPLES - 1))

    assert m.alarm, "the new storm should raise the alarm"
    assert not m.muted, "the old mute must not carry into a new storm"
    assert m.red_led(), "a new storm must light the red LED"


def test_green_only_when_rising_and_calm():
    m = storming_monitor()
    assert not m.green(), "green must be dark during an alarm"

    for i in range(WINDOW_SAMPLES):
        m.sample(1009.0 + 3.0 * i / (WINDOW_SAMPLES - 1))
    assert not m.alarm
    assert m.green(), "green should light while pressure climbs back"

    # A muted storm is still a storm: green stays dark.
    m2 = storming_monitor()
    m2.press(120)
    assert not m2.green(), "a muted storm has not gone anywhere"


def test_press_without_storm_does_nothing():
    m = Monitor()
    m.sample(1013.0)
    m.press(120)
    assert not m.muted, "there is nothing to mute with no storm running"


def test_green_dark_during_warmup():
    m = Monitor()
    for i in range(5):
        m.sample(1013.0 - i * 0.5)
    assert not m.green(), "no baseline yet, so no recovery signal"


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

    print("all " + str(len(tests)) + " mute/LED tests passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
