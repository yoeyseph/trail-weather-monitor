#!/usr/bin/env python3
"""Compile every sketch in this repository and print a result table.

    python tools/build_all.py

Needs arduino-cli with the AVR core and the libraries listed in the README.
Point the script at a cli with ARDUINO_CLI if it is not on PATH.

Each monitor sketch is built twice: once with the DEMO_MODE value in the file
and once with the other one. A command-line -D cannot do that, because the
sketch's own #define wins, so the script rewrites the line, compiles, then
restores the file byte for byte and compares it to be sure.
"""

import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CLI = os.environ.get("ARDUINO_CLI") or shutil.which("arduino-cli")
FLAGS = ["--warnings", "all"]

UNO = "arduino:avr:uno"
NANO = "arduino:avr:nano:cpu=atmega328old"

# (sketch, fqbn, [DEMO_MODE values]); None means "compile the file as it is".
MATRIX = [
    ("weather_monitor", UNO, [0, 1]),
    ("slope_alarm", UNO, [0, 1]),
    ("combined", UNO, [0, 1]),
    ("i2c_lcd", UNO, [0, 1]),
    ("portable", UNO, [0, 1]),
    ("portable", NANO, [0, 1]),
    ("lcd_probe", UNO, [None]),
    ("lcd_test", UNO, [None]),
]

USES = re.compile(r"Sketch uses (\d+) bytes")
RAM = re.compile(r"Global variables use (\d+) bytes")


def compile_sketch(sketch, fqbn, extra=None):
    """Returns (exit code, flash bytes, ram bytes, number of warnings)."""
    out = tempfile.mkdtemp(prefix="build_" + sketch + "_")
    cmd = [CLI, "compile", "--fqbn", fqbn, "--output-dir", out] + FLAGS + list(extra or []) + [sketch]
    log = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True)
    shutil.rmtree(out, ignore_errors=True)
    text = (log.stdout or "") + (log.stderr or "")
    size = USES.search(text)
    ram = RAM.search(text)
    warnings = [line for line in text.splitlines() if "warning:" in line]
    if log.returncode != 0:
        print(text[-3000:])
    return (log.returncode,
            int(size.group(1)) if size else 0,
            int(ram.group(1)) if ram else 0,
            len(warnings))


def with_demo_mode(sketch_dir, value):
    """Rewrite the DEMO_MODE define in place; returns (path, original bytes)."""
    path = os.path.join(ROOT, sketch_dir, sketch_dir + ".ino")
    with open(path, "rb") as handle:
        original = handle.read()
    pattern = re.compile(rb"#define DEMO_MODE [01]\b")
    if not pattern.search(original):
        raise SystemExit("could not find the DEMO_MODE define in " + path)
    patched = pattern.sub(b"#define DEMO_MODE " + str(value).encode(), original, count=1)
    with open(path, "wb") as handle:
        handle.write(patched)
    return path, original


def main():
    if not CLI:
        raise SystemExit("arduino-cli not found: set ARDUINO_CLI to its path")

    rows = []
    failures = 0

    for sketch, fqbn, modes in MATRIX:
        for mode in modes:
            label = "as-is" if mode is None else ("DEMO_MODE " + str(mode))
            restore = None
            path = None
            if mode is not None:
                path, restore = with_demo_mode(sketch, mode)
            try:
                code, size, ram, warnings = compile_sketch(sketch, fqbn)
            finally:
                if restore is not None:
                    with open(path, "wb") as handle:
                        handle.write(restore)
                    with open(path, "rb") as handle:
                        if handle.read() != restore:
                            raise SystemExit("FAILED to restore " + path)
            board = "nano328old" if fqbn == NANO else "uno"
            rows.append((sketch, board, label, code, size, ram, warnings))
            failures += 1 if code else 0

    # lcd_smoke: one file, two display types.
    for mode, extra in (("parallel", []),
                        ("i2c", ["--build-property", "compiler.cpp.extra_flags=-DUSE_I2C=1"])):
        code, size, ram, warnings = compile_sketch("lcd_smoke", UNO, extra)
        rows.append(("lcd_smoke", "uno", mode, code, size, ram, warnings))
        failures += 1 if code else 0

    print("%-16s %-11s %-12s %-5s %8s %7s %s" % ("sketch", "board", "mode", "exit", "flash", "RAM", "warnings"))
    print("-" * 76)
    for sketch, board, label, code, size, ram, warnings in rows:
        print("%-16s %-11s %-12s %-5s %8s %7s %d" % (sketch, board, label, code, size, ram, warnings))

    print("")
    print("%d compiles, %d failed" % (len(rows), failures))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
