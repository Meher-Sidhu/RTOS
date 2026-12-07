#ifndef GAME_INPUT_H
#define GAME_INPUT_H

#include <stdint.h>

// Directions come from the joysticks: UP..RIGHT from joystick 1, *2 from joystick 2
enum {
    BTN_A      = 1u << 0,   // button 1 or joystick 1 click
    BTN_B      = 1u << 1,   // button 2
    BTN_UP     = 1u << 2,
    BTN_DOWN   = 1u << 3,
    BTN_LEFT   = 1u << 4,
    BTN_RIGHT  = 1u << 5,
    BTN_C      = 1u << 6,   // button 3
    BTN_D      = 1u << 7,   // button 4 or joystick 2 click
    BTN_UP2    = 1u << 8,
    BTN_DOWN2  = 1u << 9,
    BTN_LEFT2  = 1u << 10,
    BTN_RIGHT2 = 1u << 11,
};
#define BTN_DPAD1 (BTN_UP | BTN_DOWN | BTN_LEFT | BTN_RIGHT)
#define BTN_DPAD2 (BTN_UP2 | BTN_DOWN2 | BTN_LEFT2 | BTN_RIGHT2)

typedef struct {
    uint16_t held;
    uint16_t pressed;   // edges since the last input_take()
    uint16_t released;
    // Stick positions, -127..127, +x right, +y down; joystick 1 X is only -127, 0 or 127
    int8_t x1, y1, x2, y2;
} input_t;

// Privileged: sets up pins and the ADC, and centres the sticks (leave them alone at boot)
void input_init(void);

// Call at a fixed period
void input_poll(void);

// Clears the edges; safe from another task
input_t input_take(void);

#define INPUT_STABLE_SAMPLES 4

#endif
