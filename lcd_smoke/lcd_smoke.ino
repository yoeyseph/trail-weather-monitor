/*
  lcd_smoke - is the panel alive, or is the sketch the problem?
  ------------------------------------------------------------------
  The smallest thing that can put text on a 1602. No sensor, no alarm, no
  mute, no timers: if this sketch cannot show two fixed lines, nothing in
  weather_monitor.ino was ever going to.

  What it does
    row 1:  LCD OK
    row 2:  if you see this
    pin 13 blinks once a second, so you can tell the sketch is running even
    with a panel that shows nothing, and the serial port says the same.

  Build it
    arduino-cli compile --fqbn arduino:avr:uno lcd_smoke
    arduino-cli upload  -p COM5 --fqbn arduino:avr:uno lcd_smoke

  Parallel panel (weather_monitor, slope_alarm): flash it as it is.
    LCD pin 1  VSS -> GND        pin 9  D2  unconnected
    LCD pin 2  VDD -> 5V         pin 10 D3  unconnected
    LCD pin 3  V0  -> pot wiper  pin 11 D4  -> Arduino 5
    LCD pin 4  RS  -> Arduino 12 pin 12 D5  -> Arduino 4
    LCD pin 5  RW  -> GND        pin 13 D6  -> Arduino 3
    LCD pin 6  E   -> Arduino 11 pin 14 D7  -> Arduino 2
    LCD pin 15 A   -> 220 ohm -> 5V
    LCD pin 16 K   -> GND
    Those pin numbers are weather_monitor.ino:66-71, unchanged here on purpose.

  Backpack (i2c_lcd, portable): change USE_I2C below to 1, or build with
    arduino-cli compile --fqbn arduino:avr:uno \
        --build-property "compiler.cpp.extra_flags=-DUSE_I2C=1" lcd_smoke
  and wire VCC, GND, SDA (A4), SCL (A5) to the labelled header on the module.
    If the screen stays dark, try #define LCD_I2C_ADDR 0x3F.

  Reading the result
    nothing at all, no backlight   -> power never reaches the panel
    backlight only                 -> contrast, or the control/data lines
    one row of solid blocks        -> contrast is too far the other way
    LCD OK on row 1                -> panel and wiring are fine; the problem
                                      is in the app sketch's configuration
    right text, wrong characters   -> one of the four data lines
*/

// 0 = 16-pin parallel panel (weather_monitor, slope_alarm), 1 = I2C backpack
#ifndef USE_I2C
#define USE_I2C 0
#endif

#if USE_I2C
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#define LCD_I2C_ADDR 0x27          // 0x3F on the other common batch
LiquidCrystal_I2C lcd(LCD_I2C_ADDR, 16, 2);
#else
#include <LiquidCrystal.h>
// The same six pins weather_monitor.ino uses: RS, E, D4, D5, D6, D7.
LiquidCrystal lcd(12, 11, 5, 4, 3, 2);
#endif

const uint8_t HEARTBEAT_PIN = 13;   // the onboard LED, nothing to wire

void setup() {
  Serial.begin(115200);
  pinMode(HEARTBEAT_PIN, OUTPUT);

  Serial.println(F("# lcd_smoke: two fixed lines, nothing else"));
#if USE_I2C
  Serial.println(F("# mode: I2C backpack"));
  Wire.begin();
  lcd.init();
  lcd.backlight();
#else
  Serial.println(F("# mode: 16 pin parallel"));
  lcd.begin(16, 2);
#endif

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("LCD OK");
  lcd.setCursor(0, 1);
  lcd.print("if you see this");

  Serial.println(F("# two lines written"));
  Serial.println(F("# pin 13 should blink once a second"));
}

void loop() {
  // A heartbeat that does not need the display: if this blinks, the sketch is
  // running and the board took the upload.
  digitalWrite(HEARTBEAT_PIN, HIGH);
  delay(500);
  digitalWrite(HEARTBEAT_PIN, LOW);
  delay(500);
}
