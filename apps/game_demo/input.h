#ifndef GAME_INPUT_H
#define GAME_INPUT_H

#include <stdint.h>

enum {
    BTN_A     = 1u << 0,
    BTN_B     = 1u << 1,
    BTN_UP    = 1u << 2,
    BTN_DOWN  = 1u << 3,
    BTN_LEFT  = 1u << 4,
    BTN_RIGHT = 1u << 5,
};

typedef struct {
    uint16_t held;
    uint16_t pressed;   // edges since the last input_take()
    uint16_t released;
} input_t;

void input_init(void);

// Call at a fixed period
void input_poll(void);

// Clears the edges; safe from another task
input_t input_take(void);

#define INPUT_STABLE_SAMPLES 4

#endif
