# Tests

These tests need no Arduino and no extra Python package. They run on Python 3
alone. Run them from inside this folder, because `test_rule.py` and
`test_run.py` find `WeatherMonitor/` from the folder above.

| File | What it checks |
|---|---|
| `test_mute.py` | The mute button and the green LED. A short press silences the storm for 30 minutes. A second short press does not restart that time. A long press unmutes at once. The mute expires, and it dies when the storm clears. A new storm still alarms. The green LED is lit only when pressure rises and no alarm runs. |
| `test_rule.py` | The two rules in `combined/`. The fast rate rule, the slow 3 hour fall rule, and both at the same time. A fast storm does not clear while the 3 hour total is still low. One steep reading cannot alarm alone. Nothing alarms before 7 readings. Also checks that the logger reads the 6 column and the older 5 column CSV rows. |
| `test_run.py` | The whole logging chain, with fake serial lines in place of a board. It writes a CSV, plots it, and highlights the storm rows. Add `--demo` to copy `DEMO_MODE 1`: 3 second samples and a fast fake pressure fall. |

## Run one test

```
cd Tests
python test_mute.py
python test_rule.py
python test_run.py
python test_run.py --demo
```

Each script prints one line per test and ends with `all N ... tests passed`,
or with `N of M failed` and exit status 1.

`test_run.py` writes `test_weather_log.csv` and `test_pressure_graph.png` into
this folder. Git ignores both files.

## Run all the checks

From the repo root:

```
python tools/check_all.py
```

That compiles every sketch at both `DEMO_MODE` values, then runs the three
scripts above. It needs `arduino-cli`.
