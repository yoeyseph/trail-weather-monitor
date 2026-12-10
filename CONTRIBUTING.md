# Contributing

Thanks for taking a look. Bug reports, wiring corrections and new board
variants are all welcome.

## Try it first

```
python tools/check_all.py
```

This compiles every sketch and runs the host tests. If it fails on a clean
checkout, tell me which step and paste the last lines.

## Adding a board

1. Copy the closest sketch folder, for example `weather_monitor/` for a plain
   16-pin LCD or `i2c_lcd/` for a backpack display.
2. Give the folder and the `.ino` inside it the same new name.
3. Change the pin constants at the top and the wiring comment above them.
   Leave the alarm, mute and CSV code alone unless the board needs it.
4. Add the sketch and its board ID to `MATRIX` in `tools/build_all.py`.
5. Run `python tools/check_all.py` and make sure your new build is in the
   table with exit 0.

The tests live in `Tests/`. If your change touches the alarm, the mute button
or the CSV rows, add a case there so the next person can check it too.

Keep the sketch's CSV output the same shape (five fields, or six with the
rate) so the laptop scripts keep working.

## Pull requests

- One change per pull request.
- Say what you tested: which board, which display, and whether you ran it on
  real hardware or only compiled it.
- Match the existing style: comments in plain English, constants at the top of
  the sketch, no new library unless the board really needs it.
