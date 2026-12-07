// Game menu, pause and game-over screens; hold B (button 2) ~1 s to pause

#include <stddef.h>
#include "arcade.h"

// 0 = menu, N = jump to game N (run.mjs --set arcade_cfg_autostart=N)
volatile const uint32_t arcade_cfg_autostart = 0;

#define PAUSE_HOLD_FRAMES 60   // ~1 s at 16 ms per frame
#define OVER_LOCKOUT      45   // ignore buttons briefly after losing

static const arcade_game_t *const games[] = {
    &game_snake, &game_maze, &game_blocks, &game_breaker, &game_duel, &game_runner,
    &game_cycles, &game_arena,
};
#define NGAMES ((uint8_t)(sizeof games / sizeof games[0]))
_Static_assert(sizeof games / sizeof games[0] <= ARCADE_MAX_GAMES, "raise ARCADE_MAX_GAMES");

const int8_t dir_dx[4] = { 1, 0, -1, 0 };
const int8_t dir_dy[4] = { 0, 1, 0, -1 };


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

uint8_t arcade_dpad2_pressed(const input_t *in)
{
    if (in->pressed & BTN_RIGHT2) return DIR_RIGHT;
    if (in->pressed & BTN_DOWN2)  return DIR_DOWN;
    if (in->pressed & BTN_LEFT2)  return DIR_LEFT;
    if (in->pressed & BTN_UP2)    return DIR_UP;
    return DIR_NONE;
}

uint8_t arcade_dpad2_held(const input_t *in)
{
    if (in->held & BTN_RIGHT2) return DIR_RIGHT;
    if (in->held & BTN_DOWN2)  return DIR_DOWN;
    if (in->held & BTN_LEFT2)  return DIR_LEFT;
    if (in->held & BTN_UP2)    return DIR_UP;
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
    int x = fb->w - 4 * 3 - fb_text_width(arcade_utoa(s->best[s->game], buf)) - 1;
    x = fb_text(fb, x, 1, "HI ");
    fb_text(fb, x, 1, buf);
    if (show_lives) {
        for (int i = 0; i < s->lives && i < 5; i++) {
            fb_rect(fb, 44 + i * 6, 1, 4, 4, true);
        }
    }
    fb_hline(fb, 0, 7, fb->w);
}

static void start_game(game_state_t *s, uint8_t which)
{
    s->game = which;
    s->score = 0;
    s->lives = 3;
    s->level = 0;
    s->b_hold = 0;
    s->new_best = 0;
    s->rng ^= s->frame * 2654435761u; // timing of the A press seeds play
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
        if (in->pressed & (BTN_UP | BTN_UP2)) {
            s->sel = (uint8_t)((s->sel + NGAMES - 1) % NGAMES);
        }
        if (in->pressed & (BTN_DOWN | BTN_DOWN2)) {
            s->sel = (uint8_t)((s->sel + 1) % NGAMES);
        }
        if (in->pressed & (BTN_A | BTN_D)) {
            start_game(s, s->sel);
        }
        break;

    case MODE_PLAY:
// 255 means "B still held from before"; wait for a release
        if (in->held & BTN_B) {
            if (s->b_hold < PAUSE_HOLD_FRAMES) {
                if (++s->b_hold == PAUSE_HOLD_FRAMES) {
                    s->mode = MODE_PAUSE;
                    s->pause_sel = 0;
                    s->mode_timer = 0;
                    break;
                }
            }
        } else {
            s->b_hold = 0;
        }
        games[s->game]->update(s, in);
        break;

    case MODE_PAUSE:
        if (in->pressed & (BTN_UP | BTN_DOWN | BTN_UP2 | BTN_DOWN2)) {
            s->pause_sel ^= 1;
        }
        if (in->pressed & BTN_A) {
            if (s->pause_sel == 0) {
                s->mode = MODE_PLAY;
                s->b_hold = 255;
            } else {
                s->mode = MODE_MENU;
            }
            s->mode_timer = 0;
        }
        break;

    case MODE_OVER:
        if (s->mode_timer < OVER_LOCKOUT) {
            break;
        }
        if (in->pressed & BTN_A) {
            start_game(s, s->game);
        } else if (in->pressed & BTN_B) {
            s->mode = MODE_MENU;
            s->mode_timer = 0;
        }
        break;
    }
}

static void render_menu(const game_state_t *s, fb_t *fb)
{
    char buf[12];
    fb_palette(fb, COL_NAVY, COL_WHITE, COL_YELLOW, COL_CYAN);
    fb_pen(fb, 2);
    fb_text_center_big(fb, 3, "ARCADE", 2);
    for (uint8_t i = 0; i < NGAMES; i++) {
        int y = 18 + i * 13;
        bool sel = i == s->sel;
        if (sel) {
            fb_pen(fb, 3);
            fb_rect(fb, 0, y - 2, SCREEN_W, 14, true);
        } else {
            fb_pen(fb, 1);
        }
        fb_text_big(fb, 6, y, games[i]->name, 2, !sel);
        if (s->best[i]) {
            arcade_utoa(s->best[i], buf);
            fb_text_ex(fb, SCREEN_W - 4 - fb_text_width(buf), y + 3, buf, !sel);
        }
    }
}

static void dialog(fb_t *fb, int w, int h)
{
    int x = (fb->w - w) / 2, y = (fb->h - h) / 2;
    fb_clear_rect(fb, x - 1, y - 1, w + 2, h + 2);
    fb_rect(fb, x, y, w, h, false);
}

static void render_pause(const game_state_t *s, fb_t *fb)
{
    int cy = fb->h / 2;
    dialog(fb, 60, 28);
    fb_text_center(fb, cy - 11, "PAUSED");
    static const char *const opt[2] = { "RESUME", "QUIT" };
    for (int i = 0; i < 2; i++) {
        int y = cy - 2 + i * 7;
        int x = (fb->w - fb_text_width(opt[i])) / 2;
        fb_text(fb, x, y, opt[i]);
        if (i == s->pause_sel) {
            fb_text(fb, x - 8, y, ">");
        }
    }
}

static void render_over(const game_state_t *s, fb_t *fb)
{
    char buf[12];
    int cy = fb->h / 2;
    dialog(fb, 84, 36);
    fb_text_center(fb, cy - 15, "GAME OVER");
    int x = (fb->w - fb_text_width("SCORE ") - fb_text_width(arcade_utoa(s->score, buf))) / 2;
    fb_text(fb, fb_text(fb, x, cy - 7, "SCORE "), cy - 7, buf);
    if (s->new_best && (s->frame / 15) % 2) {
        fb_text_center(fb, cy, "NEW BEST!");
    }
    if (s->mode_timer >= OVER_LOCKOUT) {
        fb_text_center(fb, cy + 8, "B1 AGAIN  B2 MENU");
    }
}

// Classic games sit in a frame with their name above and controls below
#define CLASSIC_X ((SCREEN_W - FB_W) / 2)
#define CLASSIC_Y 30

static void classic_frame(const arcade_game_t *g, fb_t *fb)
{
    fb_pen(fb, 2);
    fb_rect(fb, CLASSIC_X - 2, CLASSIC_Y - 2, FB_W + 4, FB_H + 4, false);
    fb_pen(fb, 3);
    fb_text_center_big(fb, 8, g->name, 2);
    fb_pen(fb, 2);
    for (int i = 0; i < 2; i++) {
        if (g->hint[i]) {
            fb_text_center(fb, CLASSIC_Y + FB_H + 8 + i * 9, g->hint[i]);
        }
    }
    fb_view(fb, CLASSIC_X, CLASSIC_Y, FB_W, FB_H);
    fb_pen(fb, 1);
}

void game_render(const game_state_t *s, fb_t *fb)
{
    fb_clear(fb);
    if (s->mode == MODE_MENU) {
        render_menu(s, fb);
        return;
    }
    const arcade_game_t *g = games[s->game];
    fb_palette(fb, g->pal[0], g->pal[1], g->pal[2], g->pal[3]);
    if (!g->full) {
        classic_frame(g, fb);
    }
    g->render(s, fb);
    fb_pen(fb, 1);
    switch (s->mode) {
    case MODE_PLAY:
        if (s->b_hold > 10 && s->b_hold < PAUSE_HOLD_FRAMES) {
            fb_hline(fb, 0, fb->h - 1, fb->w * s->b_hold / PAUSE_HOLD_FRAMES);
        }
        break;
    case MODE_PAUSE:
        render_pause(s, fb);
        break;
    case MODE_OVER:
        render_over(s, fb);
        break;
    }
}
