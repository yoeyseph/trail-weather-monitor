# Trail and Campsite Weather Monitor

An Arduino barometer that watches the pressure while you are out, shows the
reading on an LCD, raises a visual storm alarm when the pressure falls fast,
and sends every reading to a laptop as CSV over USB.

[![build](https://github.com/yoeyseph/trail-weather-monitor/actions/workflows/ci.yml/badge.svg)](https://github.com/yoeyseph/trail-weather-monitor/actions/workflows/ci.yml)
![board](https://img.shields.io/badge/board-Arduino%20Uno%20%2F%20Nano-blue)
![license](https://img.shields.io/badge/license-MIT-green)

The alarm runs on the board, so it keeps working when the laptop is in your
pack. There is no buzzer: the red LED blinks and the LCD says `STORM WARNING`.

## What it does

- Samples a BMP180 barometer every 5 minutes.
- Keeps the last 3 hours (37 readings) in a ring buffer.
- Raises the alarm when pressure falls **3.0 hPa** across that window, and
  clears it once the fall is back under **1.5 hPa**, so it cannot chatter at
  the threshold.
- Blinks a red LED while the storm runs, and lights a green LED while the
  pressure climbs back.
- A short press on the button silences the current storm for 30 minutes; a
  long press unmutes at once. A mute never clears the alarm, and the LCD still
  shows `STORM MUTED` with the minutes left.
- Sends one CSV row per reading over USB at 115200 baud.

## The sketches

| Folder | What it is |
|---|---|
| `weather_monitor/` | the main build: BMP180, 16x2 LCD in 4-bit parallel mode, 3 hour fall rule, mute, CSV |
| `slope_alarm/` | same wiring, rate rule instead: 1.6 hPa/hour over the last 30 minutes, confirmed twice |
| `combined/` | both rules on one buffer: either one alarms, both have to clear |
| `i2c_lcd/` | the main build with an I2C backpack on the LCD, four wires instead of fourteen |
| `portable/` | the I2C build in a hand-held box: Nano, 6 x AA, battery gauge on A0, backlight timeout |
| `lcd_test/` | talks only to the LCD, to split a wiring fault from an application fault |
| `lcd_probe/` | drives the LCD lines one at a time and names the bad jumper over serial |
| `lcd_smoke/` | the smallest sketch that can put text on a 1602 |

All five monitor sketches use the same wiring unless their header says
otherwise.

## Parts

| Part | Notes |
|---|---|
| Arduino Uno R3 or Nano | USB powered, or 9 V into VIN |
| BMP180 pressure sensor | 3.3 V part: VCC goes to 3.3V, not 5V |
| LCD 16x2, HD44780 type | plain 16-pin part, or the same panel on a PCF8574 backpack |
| 10k potentiometer | sets LCD contrast on V0; without it the screen looks blank |
| Red LED + 220 ohm resistor | pin 13, the alarm |
| Green LED + 220 ohm resistor | pin 6, lit while pressure climbs back |
| Push button | pin 7 to GND, internal pullup, silences the running storm |

## Wiring

This is the wiring for `weather_monitor`, `slope_alarm` and `combined`. The
headers of the other sketches list what they change.

| Part pin | Arduino pin |
|---|---|
| BMP180 VCC | 3.3V |
| BMP180 GND | GND |
| BMP180 SDA | A4 |
| BMP180 SCL | A5 |
| LCD VSS (1) | GND |
| LCD VDD (2) | 5V |
| LCD V0 (3) | wiper of the 10k pot; pot ends to 5V and GND |
| LCD RS (4) | 12 |
| LCD RW (5) | GND |
| LCD E (6) | 11 |
| LCD D0-D3 (7-10) | not connected (4-bit mode) |
| LCD D4 (11) | 5 |
| LCD D5 (12) | 4 |
| LCD D6 (13) | 3 |
| LCD D7 (14) | 2 |
| LCD A (15) | 5V through 220 ohm (backlight anode) |
| LCD K (16) | GND (backlight cathode) |
| Red LED anode | 13 through 220 ohm, cathode to GND |
| Green LED anode | 6 through 220 ohm, cathode to GND |
| Mute button | leg 1 to pin 7, leg 2 to GND |

The BMP180 is the only device on the I2C bus, so the startup scan prints
`0x77` and nothing else. On the backpack builds the scan prints the display
too (`0x27`, or `0x3F`).

## Build and upload

Install the libraries with the Library Manager, or:

```
arduino-cli lib install LiquidCrystal
arduino-cli lib install "Adafruit BMP085 Unified"
arduino-cli lib install "LiquidCrystal I2C"
```

Then build the sketch you want:

```
arduino-cli compile --fqbn arduino:avr:uno weather_monitor
arduino-cli upload -p COM5 --fqbn arduino:avr:uno weather_monitor
```

For the portable build on most Nano clones:

```
arduino-cli compile --fqbn arduino:avr:nano:cpu=atmega328old portable
```

Open the Serial Monitor at **115200 baud**.

### Trying it without a storm

Set `DEMO_MODE` to `1` at the top of the sketch. It then ignores the sensor,
uses fake pressure that falls quickly, and samples every 3 seconds, so the
alarm comes on about 2 minutes in and clears later. Set it back to `0` when you
are done with the test.

## The laptop scripts

Python 3 with `pyserial` and `matplotlib`:

```
pip install pyserial matplotlib
```

Log readings to a CSV:

```
cd WeatherMonitor
python log_weather.py --port COM3
python plot_weather.py
```

`log_weather.py` skips the sketch's `#` note lines and reads both CSV widths
(five fields from the builds that send only the fall, six from `combined/`,
which adds the rate). `plot_weather.py` draws pressure over time, marks the
3 hPa fall, and highlights the readings where the alarm was on.

## Tests

```
python tools/check_all.py
```

That one command compiles every sketch at both `DEMO_MODE` values, runs the
mute and green-LED tests, runs the combined-rule tests, and does both logger
and plotter dry runs. It exits 0 only when all of them pass. It needs
`arduino-cli`; set `ARDUINO_CLI` if it is not on your PATH.

The tests live in `Tests/`. They need no board and no extra Python package,
and the dry runs write their CSV and PNG into that folder. See
[Tests/README.md](Tests/README.md) for what each test checks and how to run
one on its own.

You can also run one piece on its own:

```
python tools/build_all.py
cd Tests
python test_mute.py
python test_rule.py
python test_run.py --demo
```

`test_run.py` needs no board and no `pyserial`: it feeds fake serial lines
through the logger's parser and draws a graph.

## Fork it for another board

The alarm logic is plain Arduino C++ with no board-specific code. To add a
board:

1. Copy the sketch folder closest to your board, for example
   `weather_monitor/` for a plain LCD or `i2c_lcd/` for a backpack.
2. Rename the folder and the `.ino` inside it to the same name.
3. Change the pin constants at the top of the sketch and update the wiring
   comment. Everything below that point is the alarm logic.
4. Add your sketch and its FQBN to `MATRIX` in `tools/build_all.py`, so
   `python tools/check_all.py` compiles it too.
5. Send a pull request, or keep it in your own fork.

Good first variants: ESP32 and ESP8266 (3.3 V only), an ATtiny with an I2C
display, or an MKR/Nano 33 with a different pressure sensor.

## Notes

- The alarm thresholds are tuned by feel, not on a week of local readings.
  Change `ALARM_DROP_HPA` and `CLEAR_DROP_HPA` in the sketch if your local
  weather needs it.
- Opening the serial port resets the board, so the 3 hour warmup starts again.
- If the LCD is blank, turn the contrast pot first, then check that LCD pin 5
  (RW) is grounded and that LCD pins 11-14 reach Arduino 5, 4, 3, 2 in that
  order. `lcd_smoke/` and `lcd_probe/` are there to find the rest.

## License

MIT. See [LICENSE](LICENSE).
