#!/usr/bin/env python3
"""Run every check in one command.

    python tools/check_all.py

Steps, in order:
  1. tools/build_all.py      - every sketch compiled for both DEMO_MODE values
  2. WeatherMonitor/test_mute.py - mute button, expiry and green LED rules
  3. WeatherMonitor/test_rule.py - the combined build's two-rule alarm
  4. WeatherMonitor/test_run.py  - logger and plotter dry run
  5. WeatherMonitor/test_run.py --demo

Exit status is 0 only when every step passes. The compiles need arduino-cli;
the script finds it in ARDUINO_CLI, then on PATH, then in the folder the
Arduino IDE ships it in, and prints which one it used.
"""

import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WEATHER = os.path.join(ROOT, "WeatherMonitor")

STEPS = [
    ("compiles", [sys.executable, "tools/build_all.py"], ROOT),
    ("mute and green-LED tests", [sys.executable, "test_mute.py"], WEATHER),
    ("combined storm-rule tests", [sys.executable, "test_rule.py"], WEATHER),
    ("logger and plotter dry run", [sys.executable, "test_run.py"], WEATHER),
    ("logger and plotter demo run", [sys.executable, "test_run.py", "--demo"], WEATHER),
]

IDE_CLI = [
    r"C:/Program Files/Arduino IDE/resources/app/lib/backend/resources/arduino-cli.exe",
    os.path.expandvars(r"%LOCALAPPDATA%/Programs/Arduino IDE/resources/app/lib/backend/resources/arduino-cli.exe"),
    "/Applications/Arduino IDE.app/Contents/Resources/app/lib/backend/resources/arduino-cli",
]


def arduino_cli():
    found = os.environ.get("ARDUINO_CLI") or shutil.which("arduino-cli")
    if found:
        return found
    for guess in IDE_CLI:
        if os.path.exists(guess):
            return guess
    return None


def main():
    cli = arduino_cli()
    if cli is None:
        print("arduino-cli not found: set ARDUINO_CLI to its path")
        return 1

    env = dict(os.environ, ARDUINO_CLI=cli)
    print("arduino-cli: " + cli)
    print("")

    rows, failures = [], 0

    for label, args, cwd in STEPS:
        log = subprocess.run(args, cwd=cwd, env=env, capture_output=True, text=True)
        lines = ((log.stdout or "") + (log.stderr or "")).strip().splitlines()
        rows.append((label, log.returncode, lines[-1] if lines else "no output"))
        if log.returncode:
            failures += 1
            print("---- %s failed, last 15 lines ----" % label)
            for line in lines[-15:]:
                print("    " + line)
            print("")

    print("%-32s %-5s %s" % ("step", "exit", "last line"))
    print("-" * 78)
    for label, code, last in rows:
        print("%-32s %-5d %s" % (label, code, last[:70]))
    print("")

    if failures:
        print("%d of %d steps failed" % (failures, len(rows)))
        return 1

    print("all %d steps passed" % len(rows))
    return 0


if __name__ == "__main__":
    sys.exit(main())
