/*
  Trail and Campsite Weather Monitor - portable build
  ------------------------------------------------------------------
  The whole monitor in one hand-held box: Nano, I2C 1602, BMP180, two
  LEDs, the mute button, a 6 x AA pack and one switch. Adds a battery
  gauge on A0, a BATT LOW warning in place of the temperature, and a
  backlight that sleeps after a minute of calm to save the cells. The alarm
  rule, the mute button and the green LED are unchanged. The README lists the
  parts and the power notes.
  ------------------------------------------------------------------
  Hardware:
    Arduino Nano (ATmega328P), USB powered, 6 x AA pack
    BMP180 barometric pressure sensor   VCC 3.3V, GND GND, SDA A4, SCL A5
    LCD 16x2 with a PCF8574 I2C backpack (the usual blue module)
      backpack VCC -> 5V          backpack GND -> GND
      backpack SDA -> A4          backpack SCL -> A5
      Four wires instead of fourteen, and no contrast pot to wire: the
      backpack has its own trim pot on the back. It shares A4/A5 with the
      BMP180, which is fine, because I2C is a bus and the two addresses
      (0x27 and 0x77) cannot collide.
    Red LED    anode to a 220 ohm resistor, resistor to pin 13, cathode to GND
    Green LED  anode to a 220 ohm resistor, resistor to pin 6, cathode to GND
               steady green means the pressure is rising, the storm is leaving
    No buzzer  the red LED is the whole alarm; see the LCD for the words
    Mute button  pin 7 to GND, no resistor needed (INPUT_PULLUP)
               short press stops the red LED for 30 minutes
               long press, about a second, unmutes straight away
    Power switch  in series with the battery positive lead, before VIN
    Laptop     USB cable to the Arduino

  Libraries (Tools > Manage Libraries):
    LiquidCrystal I2C         by Frank de Brabander, for the backpack.
                              A command-line build needs it installed:
                              arduino-cli lib install "LiquidCrystal I2C"
    Adafruit BMP085 Unified   (also drives the BMP180)
    Adafruit Unified Sensor   (dependency, installs with the one above)

  If the screen stays blank, turn the trim pot on the back of the backpack,
  and check the address: 0x27 is usual, some modules answer at 0x3F.

  IDE settings:
    Board: Arduino Nano (most clones want the old bootloader)
    Serial Monitor: 115200 baud

  DEMO_MODE (below): set it to 1 to test the alarm without waiting for a
  storm. The sketch then ignores the sensor, uses fake pressure that falls
  quickly, and samples every 3 seconds, so the alarm comes on about 2 minutes
  in and turns off again later. Set it back to 0 when you are done.
*/

//LIBRARIES
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <Adafruit_BMP085_U.h>
#include <Adafruit_Sensor.h>

//SETTINGS
#define DEMO_MODE 0            // 0 = real sensor, 1 = fake pressure for testing

const uint8_t  LED_PIN     = 13;    // red LED through a 220 ohm resistor
const uint8_t  LED_GREEN   = 6;     // green LED, lit while the pressure rises
const uint8_t  MUTE_BTN    = 7;     // button to GND, internal pullup
const uint32_t SERIAL_BAUD = 115200;

// Battery gauge: 6 x AA through a 100k / 47k divider into A0. 9 V across the
// pair puts 9 * 47/147 = 2.9 V on the pin, well inside the 5 V limit, and the
// divider only drains about 60 uA, which matters on a pack this size.
const uint8_t BATT_PIN    = A0;
const float   BATT_RATIO  = (100.0 + 47.0) / 47.0;
const float   BATT_LOW_V  = 6.6;    // six cells at 1.1 V each

// The backlight is the biggest load on the pack, so it goes out after a
// minute of calm weather. Any press, or a storm, brings it straight back.
const unsigned long LCD_IDLE_MS = 60000UL;

// The LCD is a 1602 on a PCF8574 backpack: four wires, no signal pins.
// 0x27 is the usual address and 0x3F the common alternative; the boot scan
// prints whichever one answers, so change this line if yours is the other.
#define LCD_I2C_ADDR 0x27

const uint8_t  LCD_COLS = 16;
const uint8_t  LCD_ROWS = 2;

// Storm rule: a fall of this many hPa across the whole 3 hour window.
const float ALARM_DROP_HPA = 3.0;   // alarm turns on at this much fall
const float CLEAR_DROP_HPA = 1.5;   // alarm turns off once the fall is this small

// 37 readings 5 minutes apart covers 36 intervals, which is 3 hours.
const uint8_t WINDOW_SAMPLES   = 37;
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
LiquidCrystal_I2C lcd(LCD_I2C_ADDR, LCD_COLS, LCD_ROWS);
Adafruit_BMP085_Unified bmp;

float    history[WINDOW_SAMPLES];   // circular array of past pressures
uint8_t  historyHead  = 0;          // index of the oldest stored reading
uint8_t  historyCount = 0;          // how many readings are stored so far

bool          sensorOk    = true;
bool          sampledOnce = false;
bool          alarmActive = false;
unsigned long lastSampleMs = 0;

bool          stormMuted   = false;  // silences the storm running right now
unsigned long muteUntilMs  = 0;      // when that silence runs out
bool          btnWasDown   = false;
unsigned long btnDownMs    = 0;
bool          longPressFired = false;

bool          lcdOn          = true;  // backlight state, off when idle and calm
unsigned long lastActivityMs = 0;
bool          lastBattLow    = false;
uint16_t      sampleCount    = 0;

// Last values, so the 1 second mute countdown can redraw without a sample.
float lastPressureHpa = 0.0;
float lastDropHpa     = 0.0;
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

  lastActivityMs = millis();

  //Initialize the LCD. The backpack owns the backlight, so it is switched
  //on here rather than being hardwired like the parallel panel was.
  lcd.init();               // LiquidCrystal_I2C calls begin() init()
  lcd.backlight();
  lcdShow(0, "Weather Monitor");
  lcdShow(1, "Starting...");

  //Startup text:
  Serial.println(F("# trail weather monitor"));
  Serial.println(F("# Lines starting with # are notes, not data."));
  Serial.println(F("# time_ms,pressure_hpa,temp_c,drop_hpa,status"));

  //Two devices share the bus now, the LCD backpack and the BMP180, so
  //Wire.begin() has to run before either driver starts or anything scans.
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

  // detected positive drop means pressure is falling.
  float dropHpa = oldestPressure() - newestPressure();

  // Cached so the LCD countdown can redraw between samples.
  lastPressureHpa = pressureHpa;
  lastDropHpa = dropHpa;
  lastTempC = tempC;

  float battV = batteryVolts();
  lastBattLow = (battV < BATT_LOW_V);

  // One note every tenth sample. The logger skips lines starting with #, so
  // the CSV keeps exactly the five columns the plotter already understands.
  if (sampleCount % 10 == 0) {
    Serial.print(F("# battery "));
    Serial.print(battV, 2);
    Serial.println(F(" V"));
  }
  sampleCount++;

  //Alarm parameters
  //START IF: window is full and the fall is past the threshold
  if (!alarmActive && historyCount == WINDOW_SAMPLES && dropHpa >= ALARM_DROP_HPA) {
    alarmActive = true;
    // A fresh storm always gets a fresh alarm: any older mute is discarded.
    stormMuted = false;
    muteUntilMs = 0;
    Serial.println(F("# storm alarm ON: pressure fell past the threshold"));
  //STOP IF: alarm is currently active AND the drop is back below the clear level
  } else if (alarmActive && dropHpa < CLEAR_DROP_HPA) {
    alarmActive = false;
    // The storm this mute belonged to is over, so the next one alarms again.
    stormMuted = false;
    muteUntilMs = 0;
    Serial.println(F("# storm alarm OFF: pressure stopped falling"));
  }

  printCsvRow(pressureHpa, tempC, dropHpa); //one line per reading for the laptop
  updateLcd(pressureHpa, dropHpa, tempC, lastBattLow); // updates the lcd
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
    wakeDisplay();                      // a press brings the screen back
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
    wakeDisplay();                      // never hide a running alarm
    updateLcd(lastPressureHpa, lastDropHpa, lastTempC, lastBattLow);
  } else if (lcdOn && (now - lastActivityMs) >= LCD_IDLE_MS) {
    lcd.noBacklight();                  // calm, and nobody is looking
    lcdOn = false;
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

// Brings the backlight back and restarts the idle timer.
void wakeDisplay() {
  lastActivityMs = millis();

  if (!lcdOn) {
    lcd.backlight();
    lcdOn = true;
  }
}

// Pack voltage at the A0 divider, averaged so a single noisy read cannot
// trip the low warning.
float batteryVolts() {
  uint16_t total = 0;

  for (uint8_t i = 0; i < 8; i++) {
    total += analogRead(BATT_PIN);
    delay(2);
  }

  return (total / 8.0) * (5.0 / 1023.0) * BATT_RATIO;
}

//LCD
void updateLcd(float pressureHpa, float dropHpa, float tempC, bool battLow) {
  char number[10];
  char line[LCD_COLS + 1];

  // Row 1 carries pressure and temperature: 15 of the 16 characters. A low
  // pack takes the temperature's place, because on a trip that is the one
  // warning worth giving up a number for. 10 + 6 is exactly 16.
  dtostrf(pressureHpa, 1, 1, number);
  strcpy(line, number);
  strcat(line, "hPa ");
  if (battLow) {
    strcat(line, "BATLOW");
  } else if (isnan(tempC)) {
    strcat(line, "--C");
  } else {
    dtostrf(tempC, 1, 1, number);
    strcat(line, number);
    strcat(line, "C");
  }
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
    lcdShow(1, "STORM WARNING");
  } else if (historyCount < WINDOW_SAMPLES) {
    strcpy(line, "WARMUP ");
    itoa(historyCount, number, 10);
    strcat(line, number);
    strcat(line, "/");
    itoa(WINDOW_SAMPLES, number, 10);
    strcat(line, number);
    lcdShow(1, line);
  } else {
    strcpy(line, "OK fall ");
    dtostrf(dropHpa, 1, 1, number);
    strcat(line, number);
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
void printCsvRow(float pressureHpa, float tempC, float dropHpa) {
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

  if (alarmActive) {
    Serial.println(F("STORM"));
  } else if (historyCount < WINDOW_SAMPLES) {
    Serial.println(F("WARMUP"));
  } else {
    Serial.println(F("OK"));
  }
}

// Lists every device that answers on the I2C bus: the LCD backpack (0x27 or
// 0x3F) and the BMP180 (0x77). Two answers is a healthy board.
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
  } else if (found == 1) {
    Serial.println(F("# only one device answered: the LCD is 0x27 or 0x3F"));
  }
}
