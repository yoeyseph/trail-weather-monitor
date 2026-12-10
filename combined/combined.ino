/*
  Trail and Campsite Weather Monitor - combined alarm
  ------------------------------------------------------------------
  A copy of weather_monitor.ino with BOTH storm rules running at once: the
  original's 3 hour total and slope_alarm's 30 minute rate. Either one raises
  the alarm, and both have to ease before it stops. Same hardware, same mute
  button, same green LED, same CSV plus one column for the rate.
  See README.md for the sketch list.
  ------------------------------------------------------------------
  Hardware:
    Arduino Uno R3 (USB powered) maybe battery 9v
    BMP180 barometric pressure sensor   VCC 3.3V, GND GND, SDA A4, SCL A5
    LCD 16x2 (plain HD44780, 16 pins, no I2C backpack)
      pin 1 VSS  -> GND           pin 9  D2   -> leave unconnected
      pin 2 VDD  -> 5V            pin 10 D3   -> leave unconnected
      pin 3 V0   -> 10k pot wiper pin 11 D4   -> pin 5
                    pot ends to 5V and GND, this sets contrast
      pin 4 RS   -> pin 12        pin 12 D5   -> pin 4
      pin 5 RW   -> GND           pin 13 D6   -> pin 3
      pin 6 E    -> pin 11        pin 14 D7   -> pin 2
      pin 15 A   -> 220 ohm -> 5V (backlight anode)
      pin 16 K   -> GND (backlight cathode)
    Only D4-D7 are used, so the LCD runs in 4-bit mode and never
    touches the A4/A5 bus the BMP180 is on.
    Red LED    anode to a 220 ohm resistor, resistor to pin 13, cathode to GND
    Green LED  anode to a 220 ohm resistor, resistor to pin 6, cathode to GND
               steady green means the pressure is rising, the storm is leaving
    No buzzer  the red LED is the whole alarm; see the LCD for the words
    Mute button  pin 7 to GND, no resistor needed (INPUT_PULLUP)
               short press stops the red LED for 30 minutes
               long press, about a second, unmutes straight away
    Power switch  in series with the battery positive lead, before VIN
    Laptop     USB cable to the Arduino

  Storm rule: one buffer, two windows. The 37 readings cover three hours, so
  the oldest against the newest is the original's total fall. The newest 7 of
  those same readings cover 30 minutes, so the same buffer gives the rate that
  slope_alarm measures. Either rule raises the alarm; both must clear before
  it stops.

  Libraries (Tools > Manage Libraries):
    LiquidCrystal             by Arduino, normally already in the IDE.
                              A command-line build needs it installed:
                              arduino-cli lib install LiquidCrystal
    Adafruit BMP085 Unified   (also drives the BMP180)
    Adafruit Unified Sensor   (dependency, installs with the one above)

  If the backlight is on but the screen is blank, or shows a row of solid
  blocks, turn the 10k contrast pot on V0.

  IDE settings:
    Board: Arduino Uno
    Serial Monitor: 115200 baud

  DEMO_MODE (below): set it to 1 to test the alarm without waiting for a
  storm. The sketch then ignores the sensor, uses fake pressure that falls
  quickly, and samples every 3 seconds, so the rate rule alarms within about
  half a minute and both rules clear again later. Set it back to 0 when you
  are done.
*/

//LIBRARIES
#include <Wire.h>
#include <LiquidCrystal.h>
#include <Adafruit_BMP085_U.h>
#include <Adafruit_Sensor.h>

//SETTINGS
#define DEMO_MODE 0            // 0 = real sensor, 1 = fake pressure for testing

const uint8_t  LED_PIN     = 13;    // red LED through a 220 ohm resistor
const uint8_t  LED_GREEN   = 6;     // green LED, lit while the pressure rises
const uint8_t  MUTE_BTN    = 7;     // button to GND, internal pullup
const uint32_t SERIAL_BAUD = 115200;

// LCD pins. RW is tied to GND and only D4-D7 are wired, so this is
// 4-bit write-only mode; the LCD's D0-D3 pins stay unconnected.
const uint8_t  LCD_RS   = 12;
const uint8_t  LCD_EN   = 11;
const uint8_t  LCD_D4   = 5;
const uint8_t  LCD_D5   = 4;
const uint8_t  LCD_D6   = 3;
const uint8_t  LCD_D7   = 2;
const uint8_t  LCD_COLS = 16;
const uint8_t  LCD_ROWS = 2;

// Rule A, the original: a fall of this many hPa across the whole 3 hour
// window raises the alarm, and it clears once the fall is back under 1.5.
const float ALARM_DROP_HPA = 3.0;
const float CLEAR_DROP_HPA = 1.5;

// Rule B, the rate: a fall of 1.6 hPa per hour or faster over the last 30
// minutes, held for CONFIRM_SAMPLES readings, raises the alarm; it is clear
// again above 0.8 hPa per hour. One buffer, two windows: this is measured on
// the newest RATE_SAMPLES entries of the same 37, so no second array.
const float   ALARM_SLOPE_HPA_HR = -1.6;
const float   CLEAR_SLOPE_HPA_HR = -0.8;
const uint8_t CONFIRM_SAMPLES    = 2;

// 37 readings 5 minutes apart covers 36 intervals, which is 3 hours.
const uint8_t WINDOW_SAMPLES   = 37;
const uint8_t RATE_SAMPLES     = 7;   // 6 intervals, half an hour
const uint8_t AVERAGE_READINGS = 3;   // readings averaged per sample

#if DEMO_MODE
const unsigned long SAMPLE_INTERVAL_MS = 3000UL;     // 3 seconds (demo only)
#else
const unsigned long SAMPLE_INTERVAL_MS = 300000UL;   // 5 minutes
#endif

// Mute button timing. A short press stops the red LED for the storm that is
// running now; a long press unmutes at once. Pressing again while muted
// never restarts the clock.
const unsigned long MUTE_MS       = 30UL * 60UL * 1000UL;
const unsigned long LONG_PRESS_MS = 800UL;
const unsigned long DEBOUNCE_MS   = 30UL;

// Pressure has to climb this much across three samples to count as recovering.
const float RECOVER_RISE_HPA = 0.2;

//OBJECTS AND STATE
LiquidCrystal lcd(LCD_RS, LCD_EN, LCD_D4, LCD_D5, LCD_D6, LCD_D7);
Adafruit_BMP085_Unified bmp;

float    history[WINDOW_SAMPLES];   // circular array of past pressures
uint8_t  historyHead  = 0;          // index of the oldest stored reading
uint8_t  historyCount = 0;          // how many readings are stored so far

bool          sensorOk    = true;
bool          sampledOnce = false;
bool          alarmActive = false;
uint8_t       fallingSamples = 0;   // readings in a row past the rate limit
unsigned long lastSampleMs = 0;

bool          stormMuted   = false;  // silences the storm running right now
unsigned long muteUntilMs  = 0;      // when that silence runs out
bool          btnWasDown   = false;
unsigned long btnDownMs    = 0;
bool          longPressFired = false;

// Last values, so the 1 second mute countdown can redraw without a sample.
float lastPressureHpa = 0.0;
float lastDropHpa     = 0.0;
float lastSlopeHpaHr  = 0.0;
float lastTempC       = 0.0;

char lcdLine[LCD_ROWS][LCD_COLS + 1];   // what is currently on each LCD row

// Setup
void setup() {
  //initialize the LEDs
  pinMode(LED_PIN, OUTPUT);
  pinMode(LED_GREEN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  digitalWrite(LED_GREEN, LOW);
  pinMode(MUTE_BTN, INPUT_PULLUP);   // button pulls the pin to GND

  //start the serial link to the laptop
  Serial.begin(SERIAL_BAUD);

  //Initialize LCD (backlight is hardwired to 5V, so there is no
  //backlight() call to make)
  lcd.begin(LCD_COLS, LCD_ROWS);
  lcdShow(0, "Weather Monitor");
  lcdShow(1, "Starting...");

  //Startup text:
  Serial.println(F("# trail weather monitor - both storm rules"));
  Serial.println(F("# Lines starting with # are notes, not data."));
  Serial.println(F("# time_ms,pressure_hpa,temp_c,fall_hpa,slope_hpa_per_hr,status"));

  //The BMP180 is the only I2C device left, and bmp.begin() runs below,
  //so the bus has to be started here before anything can scan it.
  Wire.begin();

  //lists the devices on the I2C bus (the BMP180 at 0x77, nothing else)
  scanI2C();

#if DEMO_MODE
  Serial.println(F("# DEMO MODE: fake pressure, sensor not used"));
#else
  if (!bmp.begin()) {
    sensorOk = false;
    Serial.println(F("# BMP180 did not answer at 0x77."));
    Serial.println(F("# Check VCC to 3.3V, GND, SDA to A4, SCL to A5."));
    lcdShow(0, "Sensor error");
    lcdShow(1, "Check wiring");
  }
#endif

  lastSampleMs = millis();
}

//MAIN LOOP
void loop() {
  pollMuteButton();       // the button works even if the sensor failed
  refreshMuteDisplay();   // 1 second tick: expire the mute, redraw the countdown

  if (!sensorOk) {
    return;
  }

  unsigned long now = millis();
  if (!sampledOnce || (now - lastSampleMs) >= SAMPLE_INTERVAL_MS) {
    lastSampleMs = now;
    sampledOnce = true;
    takeReading();
  }

  driveAlarmOutputs();
}

//TAKE SAMPLE
void takeReading() {
  float pressureHpa = 0.0;
  float tempC = 0.0;

  //Failed read -> skip
  if (!readPressure(pressureHpa, tempC)) {
    Serial.println(F("# pressure read failed, sample skipped"));
    return;
  }

  //Abnormal pressure -> skip it
  if (pressureHpa < 300.0 || pressureHpa > 1100.0) {
    Serial.println(F("# pressure out of range, sample skipped"));
    return;
  }

  pushSample(pressureHpa); //pushes data

  // Rule A reads the ends of the whole window; rule B the ends of the newest
  // half hour inside it. Positive drop means the pressure is falling.
  float dropHpa    = oldestPressure() - newestPressure();
  float slopeHpaHr = rateHpaPerHour();

  // Cached so the LCD countdown can redraw between samples.
  lastPressureHpa = pressureHpa;
  lastDropHpa = dropHpa;
  lastSlopeHpaHr = slopeHpaHr;
  lastTempC = tempC;

  // Rule B needs the fall to hold for CONFIRM_SAMPLES readings, so one noisy
  // sample cannot raise an alarm on its own.
  if (historyCount >= RATE_SAMPLES && slopeHpaHr <= ALARM_SLOPE_HPA_HR) {
    if (fallingSamples < 255) {
      fallingSamples++;
    }
  } else {
    fallingSamples = 0;
  }

  bool fallOn = (historyCount == WINDOW_SAMPLES) && (dropHpa >= ALARM_DROP_HPA);
  bool rateOn = (historyCount >= RATE_SAMPLES) && (fallingSamples >= CONFIRM_SAMPLES);

  // Rule A needs the whole 3 hours, so it cannot warn early; rule B can, from
  // the seventh reading on. A slow slide still reaches A, a fast front hits B.
  if (!alarmActive && (fallOn || rateOn)) {
    alarmActive = true;
    // A fresh storm always gets a fresh alarm: any older mute is discarded.
    stormMuted = false;
    muteUntilMs = 0;
    if (fallOn && rateOn) {
      Serial.println(F("# storm alarm ON: falling far and fast"));
    } else if (fallOn) {
      Serial.println(F("# storm alarm ON: the 3 hour fall passed the threshold"));
    } else {
      Serial.println(F("# storm alarm ON: pressure is falling fast"));
    }
  //STOP IF: both rules have eased. Rule A alone would drop out of a fast
  //front the moment its 3 hour total cleared, so B has to clear as well.
  } else if (alarmActive && dropHpa < CLEAR_DROP_HPA && slopeHpaHr > CLEAR_SLOPE_HPA_HR) {
    alarmActive = false;
    fallingSamples = 0;
    // The storm this mute belonged to is over, so the next one alarms again.
    stormMuted = false;
    muteUntilMs = 0;
    Serial.println(F("# storm alarm OFF: both rules have eased"));
  }

  printCsvRow(pressureHpa, tempC, dropHpa, slopeHpaHr); //one line per reading for the laptop
  updateLcd(pressureHpa, dropHpa, slopeHpaHr, tempC);  // updates the lcd with the new data
}

//READ THE SENSOR
bool readPressure(float &pressureHpa, float &tempC) {
#if DEMO_MODE
  // Fake barometer: falls 0.10 hPa per sample for 45 samples, then climbs
  // again, so the alarm comes on and later clears.
  static uint16_t demoSample = 0;
  if (demoSample <= 45) {
    pressureHpa = 1013.0 - (0.10 * demoSample);
  } else {
    pressureHpa = 1013.0 - 4.5 + (0.15 * (demoSample - 45));
  }
  tempC = 21.5;
  demoSample++;
  return true;
#else
  float total = 0.0;
  uint8_t good = 0;

  for (uint8_t i = 0; i < AVERAGE_READINGS; i++) {
    sensors_event_t event;
    bmp.getEvent(&event);
    if (event.pressure > 0.0) {     // 0 means the read failed
      total += event.pressure;
      good++;
    }
    delay(30);                      // let the sensor settle between reads
  }

  if (good == 0) {
    return false;
  }

  pressureHpa = total / good;
  bmp.getTemperature(&tempC);
  return true;
#endif
}

//PUSH A READING INTO THE CIRCULAR ARRAY
void pushSample(float pressureHpa) {
  if (historyCount < WINDOW_SAMPLES) {
    history[(historyHead + historyCount) % WINDOW_SAMPLES] = pressureHpa;
    historyCount++;
  } else {
    // Buffer is full: overwrite the oldest reading and move the head forward.
    history[historyHead] = pressureHpa;
    historyHead = (historyHead + 1) % WINDOW_SAMPLES;
  }
}

float newestPressure() {
  return history[(historyHead + historyCount - 1) % WINDOW_SAMPLES];
}

float oldestPressure() {
  return history[historyHead];
}

// Slope across the newest RATE_SAMPLES readings, in hPa per hour. Negative
// means falling. 0.0 until there are enough readings to measure a rate.
float rateHpaPerHour() {
  if (historyCount < RATE_SAMPLES) {
    return 0.0;
  }

  uint8_t last = (historyHead + historyCount - 1) % WINDOW_SAMPLES;
  uint8_t back = (historyHead + historyCount - RATE_SAMPLES) % WINDOW_SAMPLES;
  float   hours = ((RATE_SAMPLES - 1) * SAMPLE_INTERVAL_MS) / 3600000.0;

  return (history[last] - history[back]) / hours;
}

//ALARM OUTPUTS
void driveAlarmOutputs() {
  // Green is steady while the pressure is climbing back AND no alarm is
  // running: the storm is leaving. It stays dark while a storm is muted,
  // because a silenced storm has not gone anywhere.
  digitalWrite(LED_GREEN, (!alarmActive && pressureRising()) ? HIGH : LOW);

  if (!alarmActive || stormMuted) {
    digitalWrite(LED_PIN, LOW);
    return;
  }

  // The red LED is the whole alarm now: it blinks about twice a second,
  // which is obvious in daylight and in the dark of a tent. No sound.
  digitalWrite(LED_PIN, ((millis() / 250UL) % 2) ? HIGH : LOW);
}

//MUTE BUTTON
// A short press stops the red LED for the storm running right now. It never
// restarts the 30 minutes: pressing again while muted does nothing at all.
// A press held for LONG_PRESS_MS unmutes immediately.
void pollMuteButton() {
  bool down = (digitalRead(MUTE_BTN) == LOW);

  if (down && !btnWasDown) {            // the press starts here
    btnDownMs = millis();
    longPressFired = false;
  }

  if (down && !longPressFired && (millis() - btnDownMs) >= LONG_PRESS_MS) {
    longPressFired = true;              // fire once, while still held

    if (stormMuted) {
      stormMuted = false;
      muteUntilMs = 0;
      Serial.println(F("# unmuted by long press"));
    }
  }

  if (!down && btnWasDown) {            // released
    // DEBOUNCE_MS of hold rules out contact bounce on a real press.
    if (!longPressFired && (millis() - btnDownMs) >= DEBOUNCE_MS) {
      if (alarmActive && !stormMuted) { // already muted: ignored, no restart
        stormMuted = true;
        muteUntilMs = millis() + MUTE_MS;
        Serial.println(F("# alarm muted for this storm"));
      }
    }
  }

  btnWasDown = down;
}

// Minutes left on the current mute, rounded up so it starts at 30.
uint8_t muteMinutesLeft() {
  if (!stormMuted) {
    return 0;
  }

  long left = (long)(muteUntilMs - millis());
  if (left <= 0) {
    return 0;
  }

  return (uint8_t)((left + 59999L) / 60000L);
}

// Runs every second so the countdown on the LCD actually counts down; the
// samples themselves are 5 minutes apart in sensor mode.
void refreshMuteDisplay() {
  static unsigned long lastTickMs = 0;
  unsigned long now = millis();

  if (stormMuted && (long)(now - muteUntilMs) >= 0) {
    stormMuted = false;
    muteUntilMs = 0;
    Serial.println(F("# mute expired, the alarm is live again"));
  }

  if (now - lastTickMs < 1000UL) {
    return;
  }
  lastTickMs = now;

  if (alarmActive) {
    updateLcd(lastPressureHpa, lastDropHpa, lastSlopeHpaHr, lastTempC);
  }
}

// Pressure has climbed RECOVER_RISE_HPA across the last three samples. Needs
// the full window, because "rising" means nothing without a 3 hour baseline.
bool pressureRising() {
  if (historyCount < WINDOW_SAMPLES) {
    return false;
  }

  uint8_t last = (historyHead + historyCount - 1) % WINDOW_SAMPLES;
  uint8_t back = (historyHead + historyCount - 4) % WINDOW_SAMPLES;

  return (history[last] - history[back]) >= RECOVER_RISE_HPA;
}

// Which rule is holding the alarm on right now: 1 is the 3 hour fall, 2 the
// rate, 3 both. 0 is possible for a reading between two rules, so row 2 falls
// back to plain STORM WARNING rather than naming a rule that is not running.
uint8_t alarmReason() {
  bool fallOn = (historyCount == WINDOW_SAMPLES) && (lastDropHpa >= ALARM_DROP_HPA);
  bool rateOn = (historyCount >= RATE_SAMPLES) && (fallingSamples >= CONFIRM_SAMPLES);

  return (fallOn ? 1 : 0) | (rateOn ? 2 : 0);
}

//LCD
void updateLcd(float pressureHpa, float dropHpa, float slopeHpaHr, float tempC) {
  char number[10];
  char line[LCD_COLS + 1];

  // Row 1 carries pressure and temperature: 15 of the 16 characters.
  dtostrf(pressureHpa, 1, 1, number);
  strcpy(line, number);
  strcat(line, "hPa ");
  if (isnan(tempC)) {
    strcat(line, "--");
  } else {
    dtostrf(tempC, 1, 1, number);
    strcat(line, number);
  }
  strcat(line, "C");
  lcdShow(0, line);

  if (alarmActive && stormMuted) {
    // Still says there is a storm, so a silenced alarm is never mistaken
    // for calm weather.
    strcpy(line, "STORM MUTED ");
    itoa(muteMinutesLeft(), number, 10);
    strcat(line, number);
    strcat(line, "m");
    lcdShow(1, line);
  } else if (alarmActive) {
    // Name the rule that is holding it on, so the demo can show which one
    // caught this storm.
    uint8_t reason = alarmReason();
    if (reason == 3) {
      lcdShow(1, "STORM BOTH");
    } else if (reason == 2) {
      lcdShow(1, "STORM RATE");
    } else if (reason == 1) {
      lcdShow(1, "STORM 3H");
    } else {
      lcdShow(1, "STORM WARNING");
    }
  } else if (historyCount < WINDOW_SAMPLES) {
    strcpy(line, "WARMUP ");
    itoa(historyCount, number, 10);
    strcat(line, number);
    strcat(line, "/");
    itoa(WINDOW_SAMPLES, number, 10);
    strcat(line, number);
    lcdShow(1, line);
  } else {
    // Both numbers, because both rules are watching: the fall so far, then
    // the rate. "OK 1.2 -1.2/h" is 13 characters.
    strcpy(line, "OK ");
    dtostrf(dropHpa, 1, 1, number);
    strcat(line, number);
    strcat(line, " ");
    dtostrf(slopeHpaHr, 1, 1, number);
    strcat(line, number);
    strcat(line, "/h");
    lcdShow(1, line);
  }
}

// Prints only when the text actually changed, so the LCD does not flicker.
void lcdShow(uint8_t row, const char *text) {
  char padded[LCD_COLS + 1];
  uint8_t i = 0;

  while (i < LCD_COLS && text[i] != '\0') {
    padded[i] = text[i];
    i++;
  }
  while (i < LCD_COLS) {
    padded[i] = ' ';
    i++;
  }
  padded[LCD_COLS] = '\0';

  if (strcmp(padded, lcdLine[row]) == 0) {
    return;
  }

  memcpy(lcdLine[row], padded, LCD_COLS + 1);
  lcd.setCursor(0, row);
  lcd.print(padded);
}

//SERIAL ROW FOR THE LAPTOP LOGGER
// Six fields: the fall the original reports, plus the rate this build adds.
void printCsvRow(float pressureHpa, float tempC, float dropHpa, float slopeHpaHr) {
  Serial.print(millis());
  Serial.print(',');
  Serial.print(pressureHpa, 2);
  Serial.print(',');
  if (isnan(tempC)) {
    Serial.print(F("nan"));
  } else {
    Serial.print(tempC, 1);
  }
  Serial.print(',');
  Serial.print(dropHpa, 2);
  Serial.print(',');
  Serial.print(slopeHpaHr, 2);
  Serial.print(',');

  if (alarmActive) {
    Serial.println(F("STORM"));
  } else if (historyCount < WINDOW_SAMPLES) {
    Serial.println(F("WARMUP"));
  } else {
    Serial.println(F("OK"));
  }
}

// Lists every device that answers on the I2C bus. The LCD is no longer on
// the bus, so the BMP180 at 0x77 should be the only device that answers.
void scanI2C() {
  uint8_t found = 0;
  Serial.println(F("# scanning I2C bus"));

  for (uint8_t address = 1; address < 127; address++) {
    Wire.beginTransmission(address);
    if (Wire.endTransmission() == 0) {
      Serial.print(F("# device found at 0x"));
      if (address < 16) {
        Serial.print('0');
      }
      Serial.println(address, HEX);
      found++;
    }
  }

  if (found == 0) {
    Serial.println(F("# no I2C devices answered, check SDA A4 and SCL A5"));
  }
}
