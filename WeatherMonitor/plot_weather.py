#!/usr/bin/env python3
"""
Graph for the trail weather monitor.

Reads the CSV written by log_weather.py and draws pressure over time, with
the fall threshold marked and every reading where the alarm was on (status
STORM) highlighted, so the figure can go straight into the write-up.

Usage
    python plot_weather.py
    python plot_weather.py --file weather_log.csv --out storm_graph.png

The dashed line is rule A of two, not the whole rule. It sits 3.0 hPa below
the first reading in the file, which is the 3 hour fall that weather_monitor/ and the
3 hour half of combined/ measure. combined/ also alarms on a 30 minute rate of
1.6 hPa per hour, and no line is drawn for that: a rate is a slope, not a
level, so it cannot be one horizontal line. The red dots are the record of
when the alarm was actually on, from whichever rule raised it, and the status
column is the same evidence in text. --threshold moves the dashed line only,
so check that a change still describes the rule you cite.

This script reads any of the builds' logs: five columns (fall only) from
weather_monitor, slope_alarm, i2c_lcd and portable, six from combined, which adds the
rate. The rate is not plotted here; the dots carry the alarm.

Requires matplotlib:  pip install matplotlib
"""

import argparse
import csv
import sys

STORM_HPA = 3.0
TIME_DIVISOR = 60000.0   # sketch timestamps are milliseconds -> minutes


def load_rows(path, threshold):
    """Return (minutes, pressures, statuses) from the logger's CSV file."""
    minutes, pressures, statuses = [], [], []

    try:
        with open(path, newline="") as csv_file:
            reader = csv.DictReader(csv_file)
            for row in reader:
                try:
                    time_ms = float(row["time_ms"])
                    pressure = float(row["pressure_hpa"])
                except (KeyError, TypeError, ValueError):
                    continue   # skip anything that is not a complete reading
                minutes.append(time_ms / TIME_DIVISOR)
                pressures.append(pressure)
                statuses.append((row.get("status") or "").strip().upper())
    except FileNotFoundError:
        sys.exit(f"{path} not found. Run log_weather.py first, or pass --file.")

    if not pressures:
        sys.exit(f"{path} has no readings yet. Let the logger run a bit longer.")

    # Shift the clock so the first reading sits at 0 minutes.
    start = minutes[0]
    minutes = [m - start for m in minutes]

    return minutes, pressures, statuses


def make_plot(minutes, pressures, statuses, threshold, out_path, title, show=False):
    import matplotlib

    # Pick the backend before pyplot is imported, otherwise it is too late.
    if not show:
        matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    fig, ax = plt.subplots(figsize=(9, 5))

    ax.plot(minutes, pressures, color="tab:blue", linewidth=1.6,
            marker="o", markersize=3, label="Pressure")

    # The storm rule: a 3 hPa fall measured from the start of the window.
    limit = pressures[0] - threshold
    ax.axhline(limit, color="tab:orange", linestyle="--", linewidth=1.4,
               label=f"{threshold:g} hPa fall from the first reading (rule A)")

    storm_minutes = [m for m, s in zip(minutes, statuses) if s == "STORM"]
    storm_pressures = [p for p, s in zip(pressures, statuses) if s == "STORM"]
    if storm_minutes:
        ax.scatter(storm_minutes, storm_pressures, s=70, color="tab:red",
                   edgecolor="black", linewidth=0.6, zorder=3,
                   label="Storm alarm on")

    ax.set_xlabel("Time (minutes)")
    ax.set_ylabel("Pressure (hPa)")
    ax.set_title(title)
    ax.grid(True, alpha=0.3)
    ax.legend(loc="best", fontsize=9)

    fig.tight_layout()
    fig.savefig(out_path, dpi=200)
    print(f"Saved {out_path}  ({len(pressures)} readings, "
          f"{len(storm_minutes)} with the alarm on)")
    print(f"  the dashed line is the {threshold:g} hPa fall only: a combined/ "
          "log can also alarm on the 30 minute rate, which is not drawn")

    if show:
        plt.show()


def main():
    parser = argparse.ArgumentParser(description="Plot pressure from the weather log.")
    parser.add_argument("--file", default="weather_log.csv", help="CSV from log_weather.py")
    parser.add_argument("--out", default="pressure_graph.png", help="image file to write")
    parser.add_argument("--threshold", type=float, default=STORM_HPA,
                        help="storm fall threshold in hPa (default 3.0)")
    parser.add_argument("--title", default="Trail and Campsite Weather Monitor - Pressure Over Time",
                        help="graph title")
    parser.add_argument("--show", action="store_true", help="also open a window with the graph")
    args = parser.parse_args()

    minutes, pressures, statuses = load_rows(args.file, args.threshold)
    make_plot(minutes, pressures, statuses, args.threshold, args.out, args.title,
              show=args.show)


if __name__ == "__main__":
    main()
