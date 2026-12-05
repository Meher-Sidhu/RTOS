#include "audio.h"

#include <stddef.h>
#include "board.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"

#define SFX_QUEUE_LEN 8 /* power of two */
#define PWM_CLKDIV    64

typedef struct {
    const note_t *start;
    const note_t *cur;
    uint32_t left_ms;
} track_t;

static uint slice;
static uint chan;

/* Single-producer/single-consumer ring: the game task writes head, the audio
 * task writes tail. Word-sized stores are atomic on the M0+. */
static const note_t *volatile sfx_q[SFX_QUEUE_LEN];
static volatile uint32_t sfx_head;
static volatile uint32_t sfx_tail;

static const note_t *volatile music_req;
static volatile bool music_changed;
static volatile uint8_t volume = 4;
/* Direct tone: hz in the low 16 bits, volume above. One word, so the audio
 * task never sees a half-updated pair. */
static volatile uint32_t direct_tone;

/* Audio-task-private playback state. */
static track_t sfx;
static track_t music;
static uint16_t playing_hz = UINT16_MAX;
static uint8_t playing_vol = UINT8_MAX;

static void set_tone(uint16_t hz, uint8_t vol)
{
    if (hz == playing_hz && vol == playing_vol) {
        return;
    }
    playing_hz = hz;
    playing_vol = vol;
    if (hz == 0 || vol == 0) {
        pwm_set_chan_level(slice, chan, 0);
        return;
    }
    uint32_t tick_hz = clock_get_hz(clk_sys) / PWM_CLKDIV;
    uint32_t wrap = tick_hz / hz;
    if (wrap > 65535) wrap = 65535;
    if (wrap < 2) wrap = 2;
    pwm_set_wrap(slice, (uint16_t)(wrap - 1));
    pwm_set_chan_level(slice, chan, (uint16_t)(wrap * vol / 16));
}

void audio_init(void)
{
    gpio_set_function(PIN_AUDIO, GPIO_FUNC_PWM);
    slice = pwm_gpio_to_slice_num(PIN_AUDIO);
    chan = pwm_gpio_to_channel(PIN_AUDIO);
    pwm_config cfg = pwm_get_default_config();
    pwm_config_set_clkdiv_int(&cfg, PWM_CLKDIV);
    pwm_init(slice, &cfg, true);
    set_tone(0, 0);
}

bool audio_sfx(const note_t *notes)
{
    uint32_t h = sfx_head;
    if (h - sfx_tail >= SFX_QUEUE_LEN) {
        return false;
    }
    sfx_q[h & (SFX_QUEUE_LEN - 1)] = notes;
    sfx_head = h + 1;
    return true;
}

void audio_music(const note_t *notes)
{
    music_req = notes;
    music_changed = true;
}

void audio_tone(uint16_t hz, uint8_t vol)
{
    direct_tone = vol ? ((uint32_t)(vol > 8 ? 8 : vol) << 16) | hz : 0;
}

void audio_volume(uint8_t vol)
{
    volume = vol > 8 ? 8 : vol;
}

static void track_start(track_t *t, const note_t *notes, bool loop)
{
    t->start = loop ? notes : NULL;
    t->cur = notes;
    t->left_ms = (notes && notes->ms) ? notes->ms : 0;
    if (notes && !notes->ms) {
        t->cur = NULL;
    }
}

/* Returns false once a non-looping track has finished. */
static bool track_advance(track_t *t, uint32_t ms)
{
    while (t->cur && ms) {
        if (ms < t->left_ms) {
            t->left_ms -= ms;
            return true;
        }
        ms -= t->left_ms;
        t->cur++;
        if (!t->cur->ms) {
            t->cur = t->start; /* loop, or NULL to end */
        }
        t->left_ms = t->cur ? t->cur->ms : 0;
    }
    return t->cur != NULL;
}

void audio_update(uint32_t elapsed_ms)
{
    if (music_changed) {
        music_changed = false;
        track_start(&music, music_req, true);
    } else {
        track_advance(&music, elapsed_ms);
    }

    if (sfx.cur && !track_advance(&sfx, elapsed_ms)) {
        sfx.cur = NULL;
    }
    /* A newer effect cuts the current one off: fresher feedback wins. */
    while (sfx_tail != sfx_head) {
        uint32_t t = sfx_tail;
        track_start(&sfx, sfx_q[t & (SFX_QUEUE_LEN - 1)], false);
        sfx_tail = t + 1;
    }

    uint32_t dt = direct_tone;
    if (!sfx.cur && dt) {
        set_tone((uint16_t)dt, (uint8_t)(dt >> 16));
        return;
    }
    const note_t *n = sfx.cur ? sfx.cur : music.cur;
    set_tone(n ? n->hz : 0, volume);
}
