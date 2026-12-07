#include "input.h"

#include <stdbool.h>
#include "board.h"
#include "hardware/adc.h"
#include "hardware/gpio.h"
#include "os.h"
#include "sync.h"

// Buttons (debounced), in input bit order
static const struct {
    uint8_t pin;
    uint16_t bit;
} buttons[] = {
    { PIN_BTN_1, BTN_A },
    { PIN_BTN_2, BTN_B },
#ifndef RTOS_EMU
    // GP0/GP1 carry the emulator's UART
    { PIN_BTN_3, BTN_C },
    { PIN_BTN_4, BTN_D },
#endif
    { PIN_J1_SW, BTN_A },
    { PIN_J2_SW, BTN_D },
};
#define NBTN (sizeof buttons / sizeof buttons[0])

#define ADC_J1_Y (PIN_J1_Y - 26)
#define ADC_J2_X (PIN_J2_X - 26)
#define ADC_J2_Y (PIN_J2_Y - 26)

#define DEADZONE    14
#define DIR_PRESS   64
#define DIR_RELEASE 40

static uint16_t centre[3];   // indexed by ADC channel
static uint32_t raw_prev;
static uint8_t stable_count[NBTN];
static uint32_t stable;      // debounced button levels, bit i = buttons[i]
static uint16_t dirs;        // stick directions after hysteresis

// Guarded by input_lock
static os_mutex_t input_lock = OS_MUTEX_INIT;
static uint16_t held;
static uint16_t pressed;
static uint16_t released;
static int8_t axes[4];

static uint16_t adc_sample(unsigned ch)
{
    adc_select_input(ch);
    return adc_read();
}

void input_init(void)
{
    for (unsigned i = 0; i < NBTN; i++) {
        gpio_init(buttons[i].pin);
        gpio_set_dir(buttons[i].pin, GPIO_IN);
        gpio_pull_up(buttons[i].pin);
    }

    // Joystick 1 X: briefly driven, weakly, then read through the input's hysteresis
    gpio_init(PIN_J1_X);
    gpio_set_dir(PIN_J1_X, GPIO_IN);
    gpio_disable_pulls(PIN_J1_X);
    gpio_set_input_hysteresis_enabled(PIN_J1_X, true);
    gpio_set_drive_strength(PIN_J1_X, GPIO_DRIVE_STRENGTH_2MA);
    gpio_set_slew_rate(PIN_J1_X, GPIO_SLEW_RATE_SLOW);

    adc_init();
    adc_gpio_init(PIN_J1_Y);
    adc_gpio_init(PIN_J2_X);
    adc_gpio_init(PIN_J2_Y);
    const unsigned chans[3] = { ADC_J1_Y, ADC_J2_X, ADC_J2_Y };
    for (unsigned k = 0; k < 3; k++) {
        uint32_t sum = 0;
        for (int i = 0; i < 16; i++) {
            sum += adc_sample(chans[k]);
        }
        uint16_t c = (uint16_t)(sum / 16);
        // A stick that is held over at boot would skew everything; assume the middle instead
        if (c < 1200 || c > 2900) {
            c = 2048;
        }
        centre[chans[k]] = c;
    }
}

static void settle(void)
{
    for (volatile int i = 0; i < 60; i++) {
    }
}

// The pin's Schmitt trigger keeps its last level unless the stick pulls it past the
// opposite threshold: preset high and a low read means left; preset low and a high
// read means right; neither means centred.
static int8_t j1x_read(void)
{
    gpio_put(PIN_J1_X, 1);
    gpio_set_dir(PIN_J1_X, GPIO_OUT);
    gpio_set_dir(PIN_J1_X, GPIO_IN);
    settle();
    bool left = !gpio_get(PIN_J1_X);

    gpio_put(PIN_J1_X, 0);
    gpio_set_dir(PIN_J1_X, GPIO_OUT);
    gpio_set_dir(PIN_J1_X, GPIO_IN);
    settle();
    bool right = gpio_get(PIN_J1_X);

    if (left == right) {
        return 0;
    }
    return left ? -127 : 127;
}

static int8_t axis(unsigned ch, bool invert)
{
    int c = centre[ch];
    int d = (int)adc_sample(ch) - c;
    int v = d > 0 ? d * 127 / (4095 - c) : d * 127 / c;
    if (v > -DEADZONE && v < DEADZONE) {
        v = 0;
    }
    if (v > 127) v = 127;
    if (v < -127) v = -127;
    return (int8_t)(invert ? -v : v);
}

static void dir_bits(int v, uint16_t neg, uint16_t pos)
{
    if (v <= -DIR_PRESS) dirs |= neg;
    else if (v > -DIR_RELEASE) dirs &= (uint16_t)~neg;
    if (v >= DIR_PRESS) dirs |= pos;
    else if (v < DIR_RELEASE) dirs &= (uint16_t)~pos;
}

void input_poll(void)
{
    uint32_t all = gpio_get_all();
    uint32_t raw = 0;
    for (unsigned i = 0; i < NBTN; i++) {
        if (!(all & (1u << buttons[i].pin))) {
            raw |= 1u << i;
        }
    }
    for (unsigned i = 0; i < NBTN; i++) {
        uint32_t m = 1u << i;
        if ((raw ^ raw_prev) & m) {
            stable_count[i] = 0;
        } else if (stable_count[i] < INPUT_STABLE_SAMPLES) {
            stable_count[i]++;
        }
        if (stable_count[i] >= INPUT_STABLE_SAMPLES - 1) {
            stable = (stable & ~m) | (raw & m);
        }
    }
    raw_prev = raw;

    int8_t ax[4];
    ax[0] = J1_X_ENABLED ? j1x_read() : 0;
    if (J1_X_INVERT) ax[0] = (int8_t)-ax[0];
    ax[1] = axis(ADC_J1_Y, J1_Y_INVERT);
    ax[2] = axis(ADC_J2_X, J2_X_INVERT);
    ax[3] = axis(ADC_J2_Y, J2_Y_INVERT);
    dir_bits(ax[0], BTN_LEFT, BTN_RIGHT);
    dir_bits(ax[1], BTN_UP, BTN_DOWN);
    dir_bits(ax[2], BTN_LEFT2, BTN_RIGHT2);
    dir_bits(ax[3], BTN_UP2, BTN_DOWN2);

    uint16_t now = dirs;
    for (unsigned i = 0; i < NBTN; i++) {
        if (stable & (1u << i)) {
            now |= buttons[i].bit;
        }
    }

    os_mutex_lock(&input_lock, OS_WAIT_FOREVER);
    pressed |= (uint16_t)(now & ~held);
    released |= (uint16_t)(held & ~now);
    held = now;
    for (int i = 0; i < 4; i++) {
        axes[i] = ax[i];
    }
    os_mutex_unlock(&input_lock);
}

input_t input_take(void)
{
    os_mutex_lock(&input_lock, OS_WAIT_FOREVER);
    input_t in = { .held = held, .pressed = pressed, .released = released,
                   .x1 = axes[0], .y1 = axes[1], .x2 = axes[2], .y2 = axes[3] };
    pressed = 0;
    released = 0;
    os_mutex_unlock(&input_lock);
    return in;
}
