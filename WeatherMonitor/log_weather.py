#!/usr/bin/env python3
"""
CSV logger for the trail weather monitor.

Reads the lines the Arduino sketch prints over USB serial and appends each
reading to a CSV file. Lines that start with '#' are notes from the sketch
(banner, I2C scan, alarm messages), so they are skipped.

Both row widths go into the same file: five fields from the builds that report
the 3 hour fall, six from `combined/`, which adds the rate. The rate column is
left empty for the builds that do not send one.

Usage
    python log_weather.py --port COM3
    python log_weather.py --port /dev/ttyUSB0 --file weather.csv

Leave --port off and the script will list the serial ports it can see, which
helps you find the right name.

Stop it with Ctrl+C. Every row is flushed to disk as it arrives, so nothing
is lost if you unplug the board or close the window.

Requires pyserial:  pip install pyserial
"""

import argparse
import csv
import datetime
import sys

# pyserial is only needed to talk to the board, so the dry run (test_run.py)
# can import this file on a machine that does not have it yet.
try:
    import serial
    from serial.tools import list_ports
except ImportError:
    serial = None
    list_ports = None

BAUD = 115200
# The combined build sends the rate as a fifth data column; the older builds
# stop at the fall. parse_row accepts both, so one logger reads every sketch.
FIELDS = ["time_ms", "pressure_hpa", "temp_c", "fall_hpa",
          "slope_hpa_per_hr", "status"]


def parse_row(line):
    """Turn one serial line into a list of fields, or None if it is not data."""
    line = line.strip()

    # '#...' lines are comments from the sketch, not readings.
    if not line or line.startswith("#"):
        return None

    parts = [p.strip() for p in line.split(",")]

    # Five fields is a build without the rate (weather_monitor, slope_alarm, i2c_lcd,
    # portable); six is combined, which sends both numbers.
    if len(parts) not in (5, 6):
        return None

    try:
        time_ms = int(parts[0])
        pressure = float(parts[1])
        temp = float(parts[2])   # can be 'nan' if the sensor did not report one
        fall = float(parts[3])
        if len(parts) == 6:
            slope = float(parts[4])
            status = parts[5]
        else:
            slope = ""           # this build did not measure a rate
            status = parts[4]
    except ValueError:
        return None

    return [time_ms, pressure, temp, fall, slope, status]


def pick_port():
    """List the serial ports so the user can pick one."""
    ports = list(list_ports.comports())
    if not ports:
        sys.exit("No serial ports found. Is the Arduino plugged in?")

    print("Serial ports found:")
    for p in ports:
        print(f"  {p.device}  {p.description}")
    sys.exit("Pick one with --port, for example:  --port " + ports[0].device)


def main():
    if serial is None:
        sys.exit("pyserial is not installed. Run:  pip install pyserial")

    parser = argparse.ArgumentParser(description="Log weather monitor readings to CSV.")
    parser.add_argument("--port", help="serial port, e.g. COM3 or /dev/ttyUSB0")
    parser.add_argument("--baud", type=int, default=BAUD, help="baud rate (default 115200)")
    parser.add_argument("--file", default="weather_log.csv", help="CSV file to append to")
    args = parser.parse_args()

    if not args.port:
        pick_port()

    rows = 0

    try:
        # Opening the port usually resets the Uno, so the sketch starts over.
        # That is fine: the timer restarts and the alarm re-arms on its own.
        with serial.Serial(args.port, args.baud, timeout=1) as port, \
                open(args.file, "a", newline="") as csv_file:
            writer = csv.writer(csv_file)

            # Write the header only if the file is new or empty.
            if csv_file.tell() == 0:
                writer.writerow(FIELDS)
                csv_file.flush()

            print(f"Logging {args.port} at {args.baud} baud to {args.file}")
            print("Press Ctrl+C to stop.")

            while True:
                raw = port.readline()
                if not raw:
                    continue

                # The Uno only sends plain ASCII; ignore any bad bytes.
                line = raw.decode("utf-8", errors="replace")
                row = parse_row(line)
                if row is None:
                    continue

                writer.writerow(row)
                csv_file.flush()
                rows += 1

                stamp = datetime.datetime.now().strftime("%H:%M:%S")
                if row[4] == "":
                    print(f"{stamp}  {row[1]:.2f} hPa  {row[2]:.1f} C  "
                          f"fall {row[3]:+.2f}  {row[5]}")
                else:
                    print(f"{stamp}  {row[1]:.2f} hPa  {row[2]:.1f} C  "
                          f"fall {row[3]:+.2f}  rate {row[4]:+.2f}/h  {row[5]}")

    except serial.SerialException as error:
        sys.exit(f"Could not open {args.port}: {error}\n"
                 "Close the Arduino Serial Monitor first; only one program "
                 "can use the port at a time.")
    except KeyboardInterrupt:
        pass

    print(f"\nStopped. {rows} reading(s) written to {args.file}")


if __name__ == "__main__":
    main()
