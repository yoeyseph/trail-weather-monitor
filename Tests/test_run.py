#!/usr/bin/env python3
"""
Dry run of the whole weather monitor logging chain, with no Arduino attached.

"""

import argparse
import csv
import os
import sys

# The logger and the plotter live with the scripts they belong to.
WEATHER = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                       "WeatherMonitor")
sys.path.insert(0, WEATHER)

import log_weather
import plot_weather

HERE = os.path.dirname(os.path.abspath(__file__))

READINGS = 80
SAMPLE_MS = 300000          # 5 minutes, the sketch's real interval
START_HPA = 1013.2
CSV_PATH = os.path.join(HERE, "test_weather_log.csv")
IMAGE_PATH = os.path.join(HERE, "test_pressure_graph.png")

# The sketch's DEMO_MODE 1 branch: 3 second samples, pressure falls 0.10 hPa
# per sample for 45 samples, then climbs 0.15 hPa per sample.
DEMO_READINGS = 80
DEMO_SAMPLE_MS = 3000
DEMO_START_HPA = 1013.0
DEMO_TURN_SAMPLE = 45
DEMO_FALL_HPA = 0.10
DEMO_RISE_HPA = 0.15

WINDOW_SAMPLES = 37         # the sketch's 3 hour window
ALARM_DROP_HPA = 3.0
CLEAR_DROP_HPA = 1.5
TIME_DIVISOR = plot_weather.TIME_DIVISOR


def demo_pressure(sample):
    """The pressure the sketch's DEMO_MODE 1 branch reports for one sample."""
    if sample <= DEMO_TURN_SAMPLE:
        return DEMO_START_HPA - DEMO_FALL_HPA * sample
    return (DEMO_START_HPA - DEMO_FALL_HPA * DEMO_TURN_SAMPLE
            + DEMO_RISE_HPA * (sample - DEMO_TURN_SAMPLE))


def fake_serial_lines(demo=False, readings=READINGS, sample_ms=SAMPLE_MS):
    """Yield the lines the sketch would send, in order."""
    yield "# trail weather monitor"
    yield "# Lines starting with # are notes, not data."
    yield "# time_ms,pressure_hpa,temp_c,drop_hpa,status"
    yield "# scanning I2C bus"
    yield "# device found at 0x77"
    if demo:
        yield "# DEMO MODE: fake pressure, sensor not used"

    pressure = DEMO_START_HPA if demo else START_HPA
    alarm = False
    history = []

    for i in range(readings):
        if demo:
            pressure = demo_pressure(i)
        # Warm and steady, then a sharp fall, then the pressure comes back up.
        elif i < 15:
            pressure -= 0.03
        elif i < 45:
            pressure -= 0.12
        else:
            pressure += 0.15

        history.append(pressure)

        # Same rule as the sketch: the fall across the last 37 readings.
        window_full = len(history) >= WINDOW_SAMPLES
        if window_full:
            drop = history[-WINDOW_SAMPLES] - history[-1]
        else:
            drop = history[0] - history[-1]

        if not alarm and window_full and drop >= ALARM_DROP_HPA:
            alarm = True
            yield "# storm alarm ON: pressure fell past the threshold"
        elif alarm and drop < CLEAR_DROP_HPA:
            alarm = False
            yield "# storm alarm OFF: pressure stopped falling"

        status = "STORM" if alarm else ("WARMUP" if not window_full else "OK")
        yield (f"{i * sample_ms},{pressure:.2f},21.5,{drop:.2f},{status}")


def main():
    parser = argparse.ArgumentParser(
        description="Dry run of the weather monitor logging chain.")
    parser.add_argument(
        "--demo", action="store_true",
        help="mirror DEMO_MODE 1: 3 second samples, fast fake pressure fall")
    args = parser.parse_args()

    readings = DEMO_READINGS if args.demo else READINGS
    sample_ms = DEMO_SAMPLE_MS if args.demo else SAMPLE_MS
    label = "DEMO MODE" if args.demo else "TEST RUN"

    if args.demo:
        print("DEMO MODE: 3 second samples and the sketch's fake pressure "
              "(DEMO_MODE 1 in weather_monitor.ino)")

    kept = 0
    skipped = 0

    with open(CSV_PATH, "w", newline="") as csv_file:
        writer = csv.writer(csv_file)
        writer.writerow(log_weather.FIELDS)

        for line in fake_serial_lines(demo=args.demo, readings=readings,
                                      sample_ms=sample_ms):
            row = log_weather.parse_row(line)
            if row is None:
                skipped += 1
                continue
            writer.writerow(row)
            kept += 1

    print(f"Simulated serial feed: {kept} readings kept, "
          f"{skipped} comment/other lines skipped -> {CSV_PATH}")

    minutes, pressures, statuses = plot_weather.load_rows(CSV_PATH, plot_weather.STORM_HPA)
    plot_weather.make_plot(minutes, pressures, statuses, plot_weather.STORM_HPA,
                           IMAGE_PATH,
                           f"{label} - Trail and Campsite Weather Monitor")

    storm_minutes = [m for m, s in zip(minutes, statuses) if s == "STORM"]
    if storm_minutes:
        print(f"Storm readings highlighted: {len(storm_minutes)} "
              f"(alarm on from {storm_minutes[0]:.1f} to {storm_minutes[-1]:.1f} min)")
    else:
        print("No STORM rows in this run; check the threshold in the sample data.")

    print(f"\nOpen {IMAGE_PATH} to check the graph, then delete the test files "
          "or leave them; your real log is weather_log.csv.")


if __name__ == "__main__":
    main()
