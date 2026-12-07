#ifndef GAME_BOARD_H
#define GAME_BOARD_H

// Raspberry Pi Pico wiring. GPn = GPIO number; "pin N" = physical header pin.

// Push buttons, active-low (other leg to GND, internal pull-ups)
#define PIN_BTN_1       4   // pin 6   -> A
#define PIN_BTN_2       3   // pin 5   -> B (hold to pause)
#define PIN_BTN_3       1   // pin 2   -> C
#define PIN_BTN_4       0   // pin 1   -> D

// Joystick 1 (player 1). Only GP26..28 can read analog, so X sits on a
// digital pin and is read as left / centre / right (see input.c).
#define PIN_J1_X        2   // pin 4   digital
#define PIN_J1_Y        26  // pin 31  ADC0
#define PIN_J1_SW       8   // pin 11  click, active-low

// Joystick 2 (player 2 / aim)
#define PIN_J2_X        27  // pin 32  ADC1
#define PIN_J2_Y        28  // pin 34  ADC2
#define PIN_J2_SW       21  // pin 27  click, active-low

// Flip an axis if the stick reads backwards for how it is mounted
#define J1_X_INVERT     0
#define J1_Y_INVERT     0
#define J2_X_INVERT     0
#define J2_Y_INVERT     0
// 0 ignores joystick 1's X pin (e.g. if it reads left/right on its own)
#define J1_X_ENABLED    1

// 1.8" ST7735 TFT, 160x128, on SPI1
#define LCD_SPI         spi1
#define PIN_LCD_SCK     10  // pin 14  SCK
#define PIN_LCD_MOSI    11  // pin 15  SDA
#define PIN_LCD_DC      16  // pin 21  A0
#define PIN_LCD_RST     17  // pin 22  RESET
#define PIN_LCD_CS      18  // pin 24  CS
#define LCD_SPI_HZ      24000000u
// Panel variants differ: swap red/blue, turn the picture 180 deg, or shift it
#define LCD_BGR         1
#define LCD_ROTATE_180  0
#define LCD_X_OFFSET    0
#define LCD_Y_OFFSET    0

#endif
