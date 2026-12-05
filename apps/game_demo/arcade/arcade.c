/* Arcade shell: game menu, pause and game-over screens, and helpers shared by
 * the games. Implements the game.h interface.
 *
 * Controls everywhere: D-pad + A. Hold B for about a second to pause; the
 * pause screen offers Resume and Quit to menu. */

#include <stddef.h>
#include "arcade.h"

/* 0 = start on the menu, N = jump straight into game N (1-based). For
 * unattended emulator runs: run.mjs --set arcade_cfg_autostart=N. */
volatile const uint32_t arcade_cfg_autostart = 0;

#define PAUSE_HOLD_FRAMES 60   /* ~1 s at 16 ms per frame */
#define OVER_LOCKOUT      45   /* ignore buttons briefly after losing */

static const arcade_game_t *const games[] = {
    &game_snake, &game_maze, &game_blocks, &game_breaker, &game_duel, &game_runner,
};
#define NGAMES ((uint8_t)(sizeof games / sizeof games[0]))
_Static_assert(sizeof games / sizeof games[0] <= ARCADE_MAX_GAMES, "raise ARCADE_MAX_GAMES");

const int8_t dir_dx[4] = { 1, 0, -1, 0 };
const int8_t dir_dy[4] = { 0, 1, 0, -1 };

/* ---- Sounds -------------------------------------------------------------- */

const note_t snd_move[]   = { { 1200, 8 }, { 0, 0 } };
const note_t snd_select[] = { { 660, 40 }, { 880, 40 }, { 1320, 60 }, { 0, 0 } };
const note_t snd_back[]   = { { 660, 40 }, { 440, 60 }, { 0, 0 } };
const note_t snd_pause[]  = { { 990, 30 }, { 0, 30 }, { 990, 30 }, { 0, 0 } };
const note_t snd_eat[]    = { { 880, 20 }, { 1175, 30 }, { 0, 0 } };
const note_t snd_hit[]    = { { 520, 16 }, { 0, 0 } };
const note_t snd_wall[]   = { { 260, 16 }, { 0, 0 } };
const note_t snd_brick[]  = { { 1046, 24 }, { 0, 0 } };
const note_t snd_hard[]   = { { 740, 24 }, { 0, 0 } };
const note_t snd_life[]   = { { 494, 80 }, { 392, 80 }, { 330, 120 }, { 0, 0 } };
const note_t snd_over[]   = { { 392, 120 }, { 330, 120 }, { 262, 120 }, { 196, 300 }, { 0, 0 } };
const note_t snd_level[]  = { { 523, 60 }, { 659, 60 }, { 784, 60 }, { 1046, 160 }, { 0, 0 } };
const note_t snd_line[]   = { { 784, 40 }, { 1046, 60 }, { 0, 0 } };
const note_t snd_lines4[] = { { 784, 40 }, { 988, 40 }, { 1175, 40 }, { 1568, 120 }, { 0, 0 } };
const note_t snd_rotate[] = { { 1400, 6 }, { 0, 0 } };
const note_t snd_drop[]   = { { 330, 20 }, { 0, 0 } };
const note_t snd_jump[]   = { { 600, 20 }, { 900, 30 }, { 0, 0 } };
const note_t snd_score[]  = { { 1320, 30 }, { 1760, 50 }, { 0, 0 } };
const note_t snd_flash[]  = { { 2000, 20 }, { 1500, 20 }, { 1000, 20 }, { 700, 40 }, { 0, 0 } };

/* ---- Helpers ------------------------------------------------------------- */

uint8_t arcade_dpad_pressed(const input_t *in)
{
    if (in->pressed & BTN_RIGHT) return DIR_RIGHT;
    if (in->pressed & BTN_DOWN)  return DIR_DOWN;
    if (in->pressed & BTN_LEFT)  return DIR_LEFT;
    if (in->pressed & BTN_UP)    return DIR_UP;
    return DIR_NONE;
}

uint8_t arcade_dpad_held(const input_t *in)
{
    if (in->held & BTN_RIGHT) return DIR_RIGHT;
    if (in->held & BTN_DOWN)  return DIR_DOWN;
    if (in->held & BTN_LEFT)  return DIR_LEFT;
    if (in->held & BTN_UP)    return DIR_UP;
    return DIR_NONE;
}

uint32_t arcade_rand(game_state_t *s)
{
    uint32_t x = s->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s->rng = x;
    return x;
}

uint32_t arcade_rand_n(game_state_t *s, uint32_t n)
{
    return (uint32_t)(((uint64_t)arcade_rand(s) * n) >> 32);
}

void arcade_add_score(game_state_t *s, uint32_t points)
{
    uint32_t v = s->score + points;
    s->score = v > 65535 ? 65535 : (uint16_t)v;
}

void arcade_game_over(game_state_t *s)
{
    s->new_best = s->score > s->best[s->game];
    if (s->new_best) {
        s->best[s->game] = s->score;
    }
    s->mode = MODE_OVER;
    s->mode_timer = 0;
    audio_sfx(snd_over);
}

char *arcade_utoa(uint32_t v, char *buf)
{
    char tmp[10];
    int n = 0;
    do {
        tmp[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v && n < 10);
    for (int i = 0; i < n; i++) {
        buf[i] = tmp[n - 1 - i];
    }
    buf[n] = '\0';
    return buf;
}

void arcade_hud(const game_state_t *s, fb_t *fb, bool show_lives)
{
    char buf[12];
    fb_text(fb, 0, 1, arcade_utoa(s->score, buf));
    int x = FB_W - 4 * 3 - fb_text_width(arcade_utoa(s->best[s->game], buf)) - 1;
    x = fb_text(fb, x, 1, "HI ");
    fb_text(fb, x, 1, buf);
    if (show_lives) {
        for (int i = 0; i < s->lives && i < 5; i++) {
            fb_rect(fb, 44 + i * 6, 1, 4, 4, true);
        }
    }
    fb_hline(fb, 0, 7, FB_W);
}

/* ---- Shell --------------------------------------------------------------- */

static void start_game(game_state_t *s, uint8_t which)
{
    s->game = which;
    s->score = 0;
    s->lives = 3;
    s->level = 0;
    s->b_hold = 0;
    s->new_best = 0;
    s->rng ^= s->frame * 2654435761u; /* timing of the A press seeds play */
    if (s->rng == 0) {
        s->rng = 1;
    }
    s->mode = MODE_PLAY;
    s->mode_timer = 0;
    games[which]->start(s);
}

void game_init(game_state_t *s)
{
    *s = (game_state_t){ .rng = 0x1234567u, .mode = MODE_MENU };
    if (arcade_cfg_autostart && arcade_cfg_autostart <= NGAMES) {
        s->sel = (uint8_t)(arcade_cfg_autostart - 1);
        start_game(s, s->sel);
    }
}

void game_update(game_state_t *s, const input_t *in)
{
    s->frame++;
    if (s->mode_timer < UINT16_MAX) {
        s->mode_timer++;
    }

    switch (s->mode) {
    case MODE_MENU:
        if (in->pressed & BTN_UP) {
            s->sel = (uint8_t)((s->sel + NGAMES - 1) % NGAMES);
            audio_sfx(snd_move);
        }
        if (in->pressed & BTN_DOWN) {
            s->sel = (uint8_t)((s->sel + 1) % NGAMES);
            audio_sfx(snd_move);
        }
        if (in->pressed & BTN_A) {
            audio_sfx(snd_select);
            start_game(s, s->sel);
        }
        break;

    case MODE_PLAY:
        /* 255 means "B still held from before"; wait for a release. */
        if (in->held & BTN_B) {
            if (s->b_hold < PAUSE_HOLD_FRAMES) {
                if (++s->b_hold == PAUSE_HOLD_FRAMES) {
                    s->mode = MODE_PAUSE;
                    s->pause_sel = 0;
                    s->mode_timer = 0;
                    audio_sfx(snd_pause);
                    break;
                }
            }
        } else {
            s->b_hold = 0;
        }
        games[s->game]->update(s, in);
        break;

    case MODE_PAUSE:
        if (in->pressed & (BTN_UP | BTN_DOWN)) {
            s->pause_sel ^= 1;
            audio_sfx(snd_move);
        }
        if (in->pressed & BTN_A) {
            if (s->pause_sel == 0) {
                s->mode = MODE_PLAY;
                s->b_hold = 255;
                audio_sfx(snd_select);
            } else {
                s->mode = MODE_MENU;
                audio_sfx(snd_back);
            }
            s->mode_timer = 0;
        }
        break;

    case MODE_OVER:
        if (s->mode_timer < OVER_LOCKOUT) {
            break;
        }
        if (in->pressed & BTN_A) {
            audio_sfx(snd_select);
            start_game(s, s->game);
        } else if (in->pressed & BTN_B) {
            s->mode = MODE_MENU;
            s->mode_timer = 0;
            audio_sfx(snd_back);
        }
        break;
    }
}

static void render_menu(const game_state_t *s, fb_t *fb)
{
    char buf[12];
    fb_text_center(fb, 1, "- ARCADE -");
    fb_hline(fb, 0, 7, FB_W);
    for (uint8_t i = 0; i < NGAMES; i++) {
        int y = 10 + i * 9;
        bool sel = i == s->sel;
        if (sel) {
            fb_rect(fb, 0, y - 2, FB_W, 9, true);
        }
        fb_text_ex(fb, 6, y, games[i]->name, !sel);
        if (s->best[i]) {
            arcade_utoa(s->best[i], buf);
            fb_text_ex(fb, FB_W - 4 - fb_text_width(buf), y, buf, !sel);
        }
    }
}

static void dialog(fb_t *fb, int w, int h)
{
    int x = (FB_W - w) / 2, y = (FB_H - h) / 2;
    fb_clear_rect(fb, x - 1, y - 1, w + 2, h + 2);
    fb_rect(fb, x, y, w, h, false);
}

static void render_pause(const game_state_t *s, fb_t *fb)
{
    dialog(fb, 60, 28);
    fb_text_center(fb, 21, "PAUSED");
    static const char *const opt[2] = { "RESUME", "QUIT" };
    for (int i = 0; i < 2; i++) {
        int y = 30 + i * 7;
        int x = (FB_W - fb_text_width(opt[i])) / 2;
        fb_text(fb, x, y, opt[i]);
        if (i == s->pause_sel) {
            fb_text(fb, x - 8, y, ">");
        }
    }
}

static void render_over(const game_state_t *s, fb_t *fb)
{
    char buf[12];
    dialog(fb, 84, 36);
    fb_text_center(fb, 17, "GAME OVER");
    int x = (FB_W - fb_text_width("SCORE ") - fb_text_width(arcade_utoa(s->score, buf))) / 2;
    fb_text(fb, fb_text(fb, x, 25, "SCORE "), 25, buf);
    if (s->new_best && (s->frame / 15) % 2) {
        fb_text_center(fb, 32, "NEW BEST!");
    }
    if (s->mode_timer >= OVER_LOCKOUT) {
        fb_text_center(fb, 40, "A AGAIN  B MENU");
    }
}

void game_render(const game_state_t *s, fb_t *fb)
{
    fb_clear(fb);
    switch (s->mode) {
    case MODE_MENU:
        render_menu(s, fb);
        break;
    case MODE_PLAY:
        games[s->game]->render(s, fb);
        if (s->b_hold > 10 && s->b_hold < PAUSE_HOLD_FRAMES) {
            /* Show the pause hold filling up along the bottom edge. */
            fb_hline(fb, 0, FB_H - 1, FB_W * s->b_hold / PAUSE_HOLD_FRAMES);
        }
        break;
    case MODE_PAUSE:
        games[s->game]->render(s, fb);
        render_pause(s, fb);
        break;
    case MODE_OVER:
        games[s->game]->render(s, fb);
        render_over(s, fb);
        break;
    }
}
