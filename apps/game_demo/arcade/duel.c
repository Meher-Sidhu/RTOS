/* Paddle Duel: you (left, up/down) against the CPU (right). First to 7
 * takes the match; win and the next CPU is quicker. Losing a match ends
 * the game. Score: 10 per point won, 100 per match won. */

#include <string.h>
#include "arcade.h"

#define TOP      8
#define PAD_H    12
#define PAD_W    2
#define PX       2
#define CX       (FB_W - 2 - PAD_W)
#define BALL     2
#define WIN      7
#define FP(px)   ((int32_t)(px) * 256)

/* Bounce angles from the paddle's top to bottom: -50..50 degrees. */
static const int16_t zone_sin[6] = { -196, -128, -66, 66, 128, 196 };
static const int16_t zone_cos[6] = { 165, 222, 247, 247, 222, 165 };

static int32_t base_speed(const game_state_t *s)
{
    return 330 + 32 * s->level;
}

static int32_t cpu_speed(const game_state_t *s)
{
    int32_t v = 230 + 48 * s->level; /* ~0.9 px/frame, quicker each match */
    return v > 560 ? 560 : v;
}

static void serve(game_state_t *s, int8_t toward)
{
    duel_t *d = &s->g.duel;
    d->bx = FP(FB_W / 2 - 1);
    d->by = FP(TOP + (FB_H - TOP) / 2 - 1);
    d->vx = d->vy = 0;
    d->serve_dir = toward;
    d->serve_wait = 50;
}

static void start(game_state_t *s)
{
    duel_t *d = &s->g.duel;
    memset(d, 0, sizeof *d);
    d->py = d->cy = FP(TOP + (FB_H - TOP - PAD_H) / 2);
    serve(s, 1);
}

static void launch(game_state_t *s, int zone, int8_t dir, int32_t speed)
{
    duel_t *d = &s->g.duel;
    d->vx = (int16_t)(dir * zone_cos[zone] * speed / 256);
    d->vy = (int16_t)(zone_sin[zone] * speed / 256);
}

static int32_t speed_now(const duel_t *d)
{
    int32_t ax = d->vx < 0 ? -d->vx : d->vx, ay = d->vy < 0 ? -d->vy : d->vy;
    return ax > ay ? ax + ay / 3 : ay + ax / 3; /* cheap length estimate */
}

static void bounce(game_state_t *s, int16_t pad_y, int8_t dir)
{
    duel_t *d = &s->g.duel;
    int rel = (d->by >> 8) + 1 - (pad_y >> 8);
    int zone = rel * 6 / PAD_H;
    zone = zone < 0 ? 0 : zone > 5 ? 5 : zone;
    int32_t v = speed_now(d) + 16;
    if (v > 768) v = 768;
    launch(s, zone, dir, v);
    audio_sfx(snd_hit);
}

static void point(game_state_t *s, bool player_scored)
{
    duel_t *d = &s->g.duel;
    if (player_scored) {
        d->ps++;
        arcade_add_score(s, 10);
        audio_sfx(snd_score);
    } else {
        d->cs++;
        audio_sfx(snd_wall);
    }
    if (d->cs >= WIN) {
        arcade_game_over(s);
        return;
    }
    if (d->ps >= WIN) {
        s->level++;
        arcade_add_score(s, 100);
        audio_sfx(snd_level);
        d->ps = d->cs = 0;
    }
    serve(s, player_scored ? 1 : -1);
}

static void move_paddle(int16_t *y, int32_t dy)
{
    int32_t v = *y + dy;
    if (v < FP(TOP)) v = FP(TOP);
    if (v > FP(FB_H - PAD_H)) v = FP(FB_H - PAD_H);
    *y = (int16_t)v;
}

static void update(game_state_t *s, const input_t *in)
{
    duel_t *d = &s->g.duel;

    if (in->held & BTN_UP)   move_paddle(&d->py, -512);
    if (in->held & BTN_DOWN) move_paddle(&d->py, 512);

    /* CPU: chase the ball (plus a per-rally aim error) while it approaches,
     * drift back to the middle otherwise. */
    int32_t target = d->vx > 0 ? d->by + FP(BALL / 2) - FP(PAD_H / 2) + FP(d->aim)
                               : FP(TOP + (FB_H - TOP - PAD_H) / 2);
    int32_t diff = target - d->cy, step = cpu_speed(s);
    move_paddle(&d->cy, diff > step ? step : diff < -step ? -step : diff);

    if (d->serve_wait) {
        if (--d->serve_wait == 0) {
            launch(s, 1 + (int)arcade_rand_n(s, 4), d->serve_dir, base_speed(s));
            d->aim = (int16_t)((int)arcade_rand_n(s, 11) - 5);
        }
        return;
    }

    int ax = d->vx < 0 ? -d->vx : d->vx, ay = d->vy < 0 ? -d->vy : d->vy;
    int n = (ax > ay ? ax : ay) / 256 + 1;
    for (int i = 0; i < n; i++) {
        d->bx = (d->bx + d->vx / n);
        d->by = (d->by + d->vy / n);
        if (d->by < FP(TOP)) {
            d->by = (2 * FP(TOP) - d->by);
            d->vy = (int16_t)ay;
        } else if (d->by > FP(FB_H - BALL)) {
            d->by = (2 * FP(FB_H - BALL) - d->by);
            d->vy = (int16_t)-ay;
        }

        int x = d->bx >> 8, y = d->by >> 8;
        if (d->vx < 0 && x <= PX + PAD_W && x + BALL > PX &&
            y + BALL > (d->py >> 8) && y < (d->py >> 8) + PAD_H) {
            d->bx = FP(PX + PAD_W);
            bounce(s, d->py, 1);
            d->aim = (int16_t)((int)arcade_rand_n(s, 11) - 5);
        } else if (d->vx > 0 && x + BALL >= CX && x < CX + PAD_W &&
                   y + BALL > (d->cy >> 8) && y < (d->cy >> 8) + PAD_H) {
            d->bx = FP(CX - BALL);
            bounce(s, d->cy, -1);
        }

        if (x < -BALL) {
            point(s, false);
            return;
        }
        if (x > FB_W) {
            point(s, true);
            return;
        }
    }
}

static void render(const game_state_t *s, fb_t *fb)
{
    const duel_t *d = &s->g.duel;
    char buf[12];
    arcade_hud(s, fb, false);

    for (int y = TOP + 1; y < FB_H; y += 4) {
        fb_vline(fb, FB_W / 2, y, 2);
    }
    fb_text(fb, FB_W / 2 - 8, 10, arcade_utoa(d->ps, buf));
    fb_text(fb, FB_W / 2 + 6, 10, arcade_utoa(d->cs, buf));

    fb_rect(fb, PX, d->py >> 8, PAD_W, PAD_H, true);
    fb_rect(fb, CX, d->cy >> 8, PAD_W, PAD_H, true);
    if (!d->serve_wait || (d->serve_wait / 6) % 2) {
        fb_rect(fb, d->bx >> 8, d->by >> 8, BALL, BALL, true);
    }
}

const arcade_game_t game_duel = { "PADDLE DUEL", start, update, render };
