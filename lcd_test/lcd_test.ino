/*
  lcd_test - minimal wiring check for the 16x2 HD44780 LCD
  ------------------------------------------------------------------
  This sketch does nothing but talk to the LCD. No sensor, no alarm, no
  timers. If weather_monitor.ino shows nothing but this one shows text, the app is
  not the problem. If both show nothing, it is the wiring, the contrast or
  the panel.

  Wiring - the same pins weather_monitor.ino uses:

    LCD pin 1  VSS -> GND
    LCD pin 2  VDD -> 5V
    LCD pin 3  V0  -> wiper of a 10k pot (ends to 5V and GND)
    LCD pin 4  RS  -> Arduino 12
    LCD pin 5  RW  -> GND
    LCD pin 6  E   -> Arduino 11
    LCD pin 11 D4  -> Arduino 5
    LCD pin 12 D5  -> Arduino 4
    LCD pin 13 D6  -> Arduino 3
    LCD pin 14 D7  -> Arduino 2
    LCD pin 15 A   -> 220 ohm -> 5V
    LCD pin 16 K   -> GND
    LCD pins 7-10 (D0-D3) stay unconnected.

  Watch for these two swaps, which give a lit but blank screen:
    LCD pin 6  (E)  is Arduino 11
    LCD pin 11 (D4) is Arduino 5

  What you should see:
    Row 1: LCD TEST          (printed once, in setup)
    Row 2: count 0, 1, 2...  (one step per second)

  If LCD TEST appears but the counter is garbled or missing, the control
  lines are fine and one or more of the four data lines is wrong. Which
  characters go wrong tells you which one - tell me and I will narrow it.
  If nothing appears at all, turn the contrast pot before changing wiring.
*/

#include <LiquidCrystal.h>

const uint8_t LCD_RS = 12;
const uint8_t LCD_EN = 11;
const uint8_t LCD_D4 = 5;
const uint8_t LCD_D5 = 4;
const uint8_t LCD_D6 = 3;
const uint8_t LCD_D7 = 2;

LiquidCrystal lcd(LCD_RS, LCD_EN, LCD_D4, LCD_D5, LCD_D6, LCD_D7);

unsigned long counter = 0;

void setup() {
  Serial.begin(115200);

  lcd.begin(16, 2);
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("LCD TEST");
  lcd.setCursor(0, 1);
  lcd.print("wiring check");

  Serial.println("lcd_test: lcd.begin() done, static text written");
  delay(2000);            // long enough to read the static message
}

void loop() {
  lcd.setCursor(0, 1);
  lcd.print("count ");
  lcd.print(counter);
  lcd.print("     ");     // blank padding clears leftover digits

  Serial.print("lcd_test: count ");
  Serial.println(counter);

  counter++;
  delay(1000);
}
