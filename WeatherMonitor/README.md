# Laptop side

Reads the serial output of the board's sketch, writes a CSV, and draws the
pressure graph. Python 3.

## Setup

```
pip install pyserial matplotlib
```

`pyserial` is only needed to talk to the board. `test_run.py` works without it.

## Log readings

```
python log_weather.py --port COM3
```

One row per reading goes into `weather_log.csv`, flushed as it arrives.
Ctrl+C stops it. Leave `--port` off to list the serial ports. Close the Arduino
Serial Monitor first, because only one program can hold the port.

Opening the port resets the board, so the 3 hour warmup starts again.

## Plot the log

```
python plot_weather.py
```

Reads `weather_log.csv`, writes `pressure_graph.png`: pressure over time, a
dashed line at the 3 hPa fall from the first reading, and STORM rows marked in
red. Options: `--file`, `--out`, `--threshold`, `--show`.

The dashed line is the 3 hour rule only. `combined/` can also alarm on the rate,
and a rate cannot be drawn as a level, so the red dots are what show when the
alarm was really on.

## Tests, no hardware

The tests for these scripts live in the `Tests/` folder at the top of the
repo. They import the scripts from here, so run them from anywhere:

```
python Tests/test_run.py          # full dry run of the logger and plotter
python Tests/test_run.py --demo   # same, with DEMO_MODE 1 sample timing
python Tests/test_mute.py         # mute button, expiry and green LED rules
python Tests/test_rule.py         # combined build's two-rule alarm
```

The dry run writes `test_weather_log.csv` and `test_pressure_graph.png` into
`Tests/`, which are ignored by git.

## Files

| File | What it is |
|---|---|
| `log_weather.py` | serial to CSV logger |
| `plot_weather.py` | CSV to graph |
| `../Tests/` | mute and alarm tests, plus the logger and plotter dry run |
