/*
  lcd_probe - find out which LCD jumper is bad
  ------------------------------------------------------------------
  Use this when the LCD has power but shows nothing and lcd_test showed
  nothing either. It does two things:

  1. writes text through LiquidCrystal, exactly like the real sketch, so a
     working panel proves the library and the timing are fine;
  2. then releases the LCD pins and drives them one at a time, half a second
     high and half a second low each, announcing each pin over serial.

  With a multimeter (or an LED and a resistor) you put the probe on the LCD
  end of each jumper during step 2. A pin that does not toggle there is a bad
  jumper, a wrong hole, or a pin you never actually connected.

  Serial Monitor: 115200 baud. Nothing needs to be connected except power and
  the six LCD lines, so it is safe to run with the sensor unplugged.

  Arduino pin -> LCD pin, the same map weather_monitor.ino uses:
    12 -> 4  (RS)      11 -> 6  (E)       5 -> 11 (D4)
     4 -> 12 (D5)       3 -> 13 (D6)      2 -> 14 (D7)
  LCD pin 5 (RW) goes straight to GND, so it never appears in the probe.
*/

#include <LiquidCrystal.h>

const uint8_t LCD_RS = 12;
const uint8_t LCD_EN = 11;
const uint8_t LCD_D4 = 5;
const uint8_t LCD_D5 = 4;
const uint8_t LCD_D6 = 3;
const uint8_t LCD_D7 = 2;

LiquidCrystal lcd(LCD_RS, LCD_EN, LCD_D4, LCD_D5, LCD_D6, LCD_D7);

// Index order matches PROBE_NAMES below.
const uint8_t PROBE_PINS[] = {12, 11, 5, 4, 3, 2};
const char *PROBE_NAMES[] = {
  "RS  -> LCD pin 4",
  "E   -> LCD pin 6",
  "D4  -> LCD pin 11",
  "D5  -> LCD pin 12",
  "D6  -> LCD pin 13",
  "D7  -> LCD pin 14"
};

const uint8_t PROBE_COUNT = 6;

void setup() {
  Serial.begin(115200);

  Serial.println(F("# lcd_probe starting"));
  Serial.println(F("# step 1: write text through LiquidCrystal"));

  lcd.begin(16, 2);
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("LCD TEST");
  lcd.setCursor(0, 1);
  lcd.print("wiring check");

  Serial.println(F("# if you cannot read LCD TEST, the panel, the contrast pot"));
  Serial.println(F("# or the RS/E lines are at fault, not the data lines."));

  delay(3000);
}

void loop() {
  probePins();
  Serial.println(F("# probe finished, sleeping 10 s then repeating"));
  delay(10000);
}

void probePins() {
  Serial.println(F("# step 2: driving one Arduino pin at a time, 0.5 s high, 0.5 s low"));

  // Hand the pins back to the LCD controller as inputs first, so the probe
  // is not fighting the library.
  for (uint8_t i = 0; i < PROBE_COUNT; i++) {
    pinMode(PROBE_PINS[i], INPUT);
  }

  for (uint8_t i = 0; i < PROBE_COUNT; i++) {
    pinMode(PROBE_PINS[i], OUTPUT);

    Serial.print(F("# Arduino pin "));
    Serial.print(PROBE_PINS[i]);
    Serial.print(F(" = "));
    Serial.println(PROBE_NAMES[i]);

    for (uint8_t n = 0; n < 4; n++) {
      digitalWrite(PROBE_PINS[i], HIGH);
      delay(500);
      digitalWrite(PROBE_PINS[i], LOW);
      delay(500);
    }

    pinMode(PROBE_PINS[i], INPUT);
  }
}
