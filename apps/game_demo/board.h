#ifndef GAME_BOARD_H
#define GAME_BOARD_H

/* Pin map. Buttons are active-low with internal pull-ups. GPIO 2 matches the
 * emulator's --button default, so `--button 2:...` presses BTN_A. */
#define PIN_BTN_A       2
#define PIN_BTN_B       3
#define PIN_BTN_UP      4
#define PIN_BTN_DOWN    5
#define PIN_BTN_LEFT    6
#define PIN_BTN_RIGHT   7

/* SSD1306 128x64 OLED on SPI0, 4-wire. */
#define PIN_LCD_SCK     18
#define PIN_LCD_MOSI    19
#define PIN_LCD_CS      17
#define PIN_LCD_DC      20
#define PIN_LCD_RST     21
#define LCD_SPI_HZ      8000000u

/* Piezo / small speaker via a transistor, driven by PWM. */
#define PIN_AUDIO       22

#endif
