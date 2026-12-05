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
    uint16_t held;      /* debounced level right now */
    uint16_t pressed;   /* went down since the last input_take() */
    uint16_t released;  /* went up since the last input_take() */
} input_t;

void input_init(void);

/* Samples the pins and debounces. Call at a fixed period; a change is
 * accepted once it has been stable for INPUT_STABLE_SAMPLES calls. */
void input_poll(void);

/* Returns the current state and the edges since the previous call, then
 * clears those edges. Safe to call from a different task than input_poll(). */
input_t input_take(void);

#define INPUT_STABLE_SAMPLES 4

#endif
