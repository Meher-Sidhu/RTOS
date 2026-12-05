/* Runner: endless side-scroller. A or up jumps (tap for a short hop, hold
 * for full height), down ducks under flying bars or drops faster in the
 * air. It speeds up the further you go; score is distance. */

#include <string.h>
#include "arcade.h"

#define GROUND   57     /* y of the ground line */
#define PLAYER_X 16
#define FP(px)   ((int32_t)(px) * 256)

#define JUMP_V   845    /* 3.3 px/frame */
#define GRAVITY  56     /* 0.22 px/frame^2 */
#define SPEED0   384    /* 1.5 px/frame */
#define SPEED_MAX 1024  /* 4 px/frame */

enum { RUN_NONE, RUN_LOW, RUN_TALL, RUN_PAIR, RUN_BAR };

typedef struct { int8_t w, h, lift; } shape_t;
static const shape_t shapes[] = {
    [RUN_LOW]  = { 6, 6, 0 },
    [RUN_TALL] = { 4, 11, 0 },
    [RUN_PAIR] = { 14, 6, 0 },
    [RUN_BAR]  = { 10, 3, 6 },   /* floats 6 px up: duck under it */
};

static void start(game_state_t *s)
{
    runner_t *r = &s->g.run;
    memset(r, 0, sizeof *r);
    r->speed = SPEED0;
    r->gap = 80;
}

static void player_box(const runner_t *r, int *x, int *y, int *w, int *h)
{
    bool ducking = r->duck && r->y == 0;
    *w = ducking ? 8 : 6;
    *h = ducking ? 4 : 8;
    *x = PLAYER_X;
    *y = GROUND - (r->y >> 8) - *h;
}

static void spawn(game_state_t *s)
{
    runner_t *r = &s->g.run;
    for (int i = 0; i < RUN_OBS; i++) {
        if (r->obs[i].kind != RUN_NONE) {
            continue;
        }
        uint8_t kinds = r->dist > FP(600) ? 4 : 3; /* bars once warmed up */
        r->obs[i].kind = (uint8_t)(1 + arcade_rand_n(s, kinds));
        r->obs[i].x = FB_W;
        break;
    }
    /* Leave at least ~22 frames of travel between obstacles. */
    int min_gap = 30 + (r->speed * 22) / 256;
    r->gap = (int16_t)(min_gap + (int)arcade_rand_n(s, 70));
}

static void update(game_state_t *s, const input_t *in)
{
    runner_t *r = &s->g.run;
    if (r->dying) {
        if (--r->dying == 0) {
            arcade_game_over(s);
        }
        return;
    }

    bool on_ground = r->y == 0 && r->vy == 0;
    r->duck = (in->held & BTN_DOWN) != 0;
    if (on_ground && (in->pressed & (BTN_A | BTN_UP))) {
        r->vy = JUMP_V;
        r->jumping = 1;
        audio_sfx(snd_jump);
    }
    if (!on_ground) {
        if (r->jumping && !(in->held & (BTN_A | BTN_UP)) && r->vy > 256) {
            r->vy = 256; /* released early: short hop */
        }
        r->vy = (int16_t)(r->vy - GRAVITY - (r->duck ? GRAVITY : 0));
        int32_t y = r->y + r->vy;
        if (y <= 0) {
            y = 0;
            r->vy = 0;
            r->jumping = 0;
        }
        r->y = (int16_t)y;
    }

    r->dist += r->speed;
    if ((s->frame % 6) == 0 && r->speed < SPEED_MAX) {
        r->speed++;
    }
    uint32_t sc = r->dist >> 11;
    if (sc / 100 > s->score / 100) {
        audio_sfx(snd_move); /* every 100 points */
    }
    s->score = sc > 65535 ? 65535 : (uint16_t)sc;

    /* Scroll obstacles. Their x is in whole pixels; carry the fraction via
     * the distance counter so speed changes stay smooth. */
    int px_now = (int)((r->dist >> 8) - ((r->dist - r->speed) >> 8));
    r->gap = (int16_t)(r->gap - px_now);
    if (r->gap <= 0) {
        spawn(s);
    }

    int bx, by, bw, bh;
    player_box(r, &bx, &by, &bw, &bh);
    for (int i = 0; i < RUN_OBS; i++) {
        obstacle_t *o = &r->obs[i];
        if (o->kind == RUN_NONE) {
            continue;
        }
        o->x = (int16_t)(o->x - px_now);
        const shape_t *sh = &shapes[o->kind];
        if (o->x + sh->w < 0) {
            o->kind = RUN_NONE;
            continue;
        }
        int oy = GROUND - sh->lift - sh->h;
        /* One pixel of forgiveness on every side. */
        if (bx + 1 < o->x + sh->w && o->x < bx + bw - 1 &&
            by + 1 < oy + sh->h && oy < by + bh - 1) {
            r->dying = 45;
            audio_sfx(snd_life);
            return;
        }
    }
}

static void render(const game_state_t *s, fb_t *fb)
{
    const runner_t *r = &s->g.run;
    arcade_hud(s, fb, false);

    fb_hline(fb, 0, GROUND, FB_W);
    int scroll = (int)((r->dist >> 8) % 9);
    for (int x = -scroll; x < FB_W; x += 9) {
        fb_pixel(fb, x + 2, GROUND + 2, true);
        fb_pixel(fb, x + 6, GROUND + 4, true);
    }

    for (int i = 0; i < RUN_OBS; i++) {
        const obstacle_t *o = &r->obs[i];
        if (o->kind == RUN_NONE) {
            continue;
        }
        const shape_t *sh = &shapes[o->kind];
        int oy = GROUND - sh->lift - sh->h;
        if (o->kind == RUN_PAIR) {
            fb_rect(fb, o->x, oy, 6, sh->h, true);
            fb_rect(fb, o->x + 8, oy, 6, sh->h, true);
        } else if (o->kind == RUN_BAR) {
            fb_rect(fb, o->x, oy, sh->w, sh->h, false);
        } else {
            fb_rect(fb, o->x, oy, sh->w, sh->h, true);
        }
    }

    if (r->dying && (r->dying / 4) % 2) {
        return;
    }
    int x, y, w, h;
    player_box(r, &x, &y, &w, &h);
    fb_rect(fb, x, y, w, h, true);
    fb_pixel(fb, x + w - 2, y + 1, false); /* eye */
    if (r->y == 0 && h == 8) {
        /* Legs: alternate which foot is down while running. */
        bool phase = (r->dist >> 11) & 1;
        fb_pixel(fb, x + (phase ? 1 : 4), y + h - 1, false);
    }
}

const arcade_game_t game_runner = { "RUNNER", start, update, render };
