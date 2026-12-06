#include "input.h"

#include "board.h"
#include "hardware/gpio.h"
#include "os.h"
#include "sync.h"

static const uint8_t pins[] = {
    PIN_BTN_A, PIN_BTN_B, PIN_BTN_UP, PIN_BTN_DOWN, PIN_BTN_LEFT, PIN_BTN_RIGHT,
};
#define NBTN (sizeof pins / sizeof pins[0])

/* Owned by the polling task. */
static uint16_t raw_prev;
static uint8_t stable_count[NBTN];

/* Shared with the consumer; every access is under input_lock. */
static os_mutex_t input_lock = OS_MUTEX_INIT;
static uint16_t held;
static uint16_t pressed;
static uint16_t released;

void input_init(void)
{
    for (unsigned i = 0; i < NBTN; i++) {
        gpio_init(pins[i]);
        gpio_set_dir(pins[i], GPIO_IN);
        gpio_pull_up(pins[i]);
    }
}

void input_poll(void)
{
    uint32_t all = gpio_get_all();
    uint16_t raw = 0;
    for (unsigned i = 0; i < NBTN; i++) {
        if (!(all & (1u << pins[i]))) {
            raw |= (uint16_t)(1u << i);
        }
    }

    uint16_t now_held = held; /* only this task writes it */
    uint16_t down = 0, up = 0;
    for (unsigned i = 0; i < NBTN; i++) {
        uint16_t m = (uint16_t)(1u << i);
        if ((raw ^ raw_prev) & m) {
            stable_count[i] = 0;
        } else if (stable_count[i] < INPUT_STABLE_SAMPLES) {
            stable_count[i]++;
        }
        if (stable_count[i] >= INPUT_STABLE_SAMPLES - 1 && ((raw ^ now_held) & m)) {
            if (raw & m) {
                down |= m;
            } else {
                up |= m;
            }
        }
    }
    raw_prev = raw;

    if (down | up) {
        os_mutex_lock(&input_lock, OS_WAIT_FOREVER);
        held = (uint16_t)((held | down) & ~up);
        pressed |= down;
        released |= up;
        os_mutex_unlock(&input_lock);
    }
}

input_t input_take(void)
{
    os_mutex_lock(&input_lock, OS_WAIT_FOREVER);
    input_t in = { .held = held, .pressed = pressed, .released = released };
    pressed = 0;
    released = 0;
    os_mutex_unlock(&input_lock);
    return in;
}
