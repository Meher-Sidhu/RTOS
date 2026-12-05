/* Breaker: keep the ball in play with the paddle and clear the wall.
 * Outlined bricks take two hits. Where the ball lands on the paddle sets
 * its angle. Left/right move, A launches. */

#include <string.h>
#include "arcade.h"

#define TOP       8     /* below the HUD rule */
#define BRICK_X0  4
#define BRICK_Y0  11
#define BRICK_PW  12    /* pitch */
#define BRICK_PH  5
#define PADDLE_Y  60
#define BALL      2
#define FP(px)    ((int32_t)(px) * 256)

#define NPATTERNS 4
static const uint16_t pattern[NPATTERNS][BRK_ROWS] = {
    { 0x3FF, 0x3FF, 0x3FF, 0x3FF, 0x3FF },
    { 0x3FF, 0x303, 0x3CF, 0x303, 0x3FF },
    { 0x1FE, 0x0FC, 0x078, 0x0FC, 0x1FE },
    { 0x2AA, 0x155, 0x2AA, 0x155, 0x2AA },
};
static const uint16_t pattern_hard[NPATTERNS][BRK_ROWS] = {
    { 0x3FF, 0, 0, 0, 0 },
    { 0x3FF, 0, 0x201, 0, 0 },
    { 0, 0, 0x078, 0, 0 },
    { 0x2AA, 0, 0, 0, 0x2AA },
};

/* Bounce angles across the paddle, left edge to right edge: sin and cos of
 * -60, -45, -30, -15, 15, 30, 45, 60 degrees, scaled by 256. */
static const int16_t zone_sin[8] = { -222, -181, -128, -66, 66, 128, 181, 222 };
static const int16_t zone_cos[8] = { 128, 181, 222, 247, 247, 222, 181, 128 };

static int paddle_w(const game_state_t *s)
{
    return s->level >= 3 ? 13 : 16;
}

static int32_t ball_speed(const game_state_t *s)
{
    int32_t base = 320 + 32 * s->level; /* 1.25 px/frame, +0.125 per level */
    if (base > 560) base = 560;
    return base * s->g.brk.speed / 100;
}

static void set_angle(game_state_t *s, int zone)
{
    breaker_t *k = &s->g.brk;
    int32_t v = ball_speed(s);
    k->vx = (int16_t)(zone_sin[zone] * v / 256);
    k->vy = (int16_t)(-zone_cos[zone] * v / 256);
}

static void load_level(game_state_t *s)
{
    breaker_t *k = &s->g.brk;
    memcpy(k->bricks, pattern[s->level % NPATTERNS], sizeof k->bricks);
    memcpy(k->hard, pattern_hard[s->level % NPATTERNS], sizeof k->hard);
    k->stuck = 1;
    k->speed = 100;
}

static void start(game_state_t *s)
{
    breaker_t *k = &s->g.brk;
    memset(k, 0, sizeof *k);
    k->paddle_x = (int16_t)((FB_W - paddle_w(s)) / 2);
    load_level(s);
}

/* Hits at most one brick under any corner of the ball. */
static bool hit_brick(game_state_t *s)
{
    breaker_t *k = &s->g.brk;
    int x = k->bx >> 8, y = k->by >> 8;
    for (int i = 0; i < 4; i++) {
        int px = x + (i & 1) * (BALL - 1) - BRICK_X0;
        int py = y + (i >> 1) * (BALL - 1) - BRICK_Y0;
        if (px < 0 || py < 0) {
            continue;
        }
        int col = px / BRICK_PW, row = py / BRICK_PH;
        if (col >= BRK_COLS || row >= BRK_ROWS) {
            continue;
        }
        uint16_t m = (uint16_t)(1u << col);
        if (!(k->bricks[row] & m)) {
            continue;
        }
        if (k->hard[row] & m) {
            k->hard[row] &= (uint16_t)~m;
            arcade_add_score(s, 5);
            audio_sfx(snd_hard);
        } else {
            k->bricks[row] &= (uint16_t)~m;
            arcade_add_score(s, 10);
            audio_sfx(snd_brick);
        }
        return true;
    }
    return false;
}

static bool cleared(const breaker_t *k)
{
    for (int r = 0; r < BRK_ROWS; r++) {
        if (k->bricks[r]) return false;
    }
    return true;
}

static void lose_ball(game_state_t *s)
{
    breaker_t *k = &s->g.brk;
    s->lives--;
    if (s->lives == 0) {
        k->by = FP(80); /* keep it off screen behind the dialog */
        arcade_game_over(s);
        return;
    }
    audio_sfx(snd_life);
    k->stuck = 1;
    k->speed = 100;
}

static void update(game_state_t *s, const input_t *in)
{
    breaker_t *k = &s->g.brk;
    int w = paddle_w(s);

    int dir = (in->held & BTN_LEFT) ? -1 : (in->held & BTN_RIGHT) ? 1 : 0;
    if (dir) {
        if (k->hold < 255) k->hold++;
        k->paddle_x = (int16_t)(k->paddle_x + dir * (k->hold > 10 ? 3 : 2));
    } else {
        k->hold = 0;
    }
    if (k->paddle_x < 0) k->paddle_x = 0;
    if (k->paddle_x > FB_W - w) k->paddle_x = (int16_t)(FB_W - w);

    if (k->stuck) {
        k->bx = FP(k->paddle_x + w / 2 - 1);
        k->by = FP(PADDLE_Y - BALL);
        if (in->pressed & BTN_A) {
            k->stuck = 0;
            set_angle(s, 2 + (int)arcade_rand_n(s, 4));
            audio_sfx(snd_hit);
        }
        return;
    }

    int ax = k->vx < 0 ? -k->vx : k->vx, ay = k->vy < 0 ? -k->vy : k->vy;
    int n = (ax > ay ? ax : ay) / 256 + 1; /* at most one pixel per substep */
    for (int i = 0; i < n; i++) {
        int16_t sx = (int16_t)(k->vx / n), sy = (int16_t)(k->vy / n);

        k->bx = (k->bx + sx);
        if (k->bx < 0) {
            k->bx = -k->bx;
            k->vx = (int16_t)ax;
            audio_sfx(snd_wall);
        } else if (k->bx > FP(FB_W - BALL)) {
            k->bx = (2 * FP(FB_W - BALL) - k->bx);
            k->vx = (int16_t)-ax;
            audio_sfx(snd_wall);
        } else if (hit_brick(s)) {
            k->bx = (k->bx - sx);
            k->vx = (int16_t)-k->vx;
        }

        k->by = (k->by + sy);
        if (k->by < FP(TOP)) {
            k->by = (2 * FP(TOP) - k->by);
            k->vy = (int16_t)ay;
            audio_sfx(snd_wall);
        } else if (hit_brick(s)) {
            k->by = (k->by - sy);
            k->vy = (int16_t)-k->vy;
        }

        int x = k->bx >> 8, y = k->by >> 8;
        if (k->vy > 0 && y + BALL >= PADDLE_Y && y < PADDLE_Y + 2 &&
            x + BALL > k->paddle_x && x < k->paddle_x + w) {
            int zone = (x + 1 - k->paddle_x) * 8 / w;
            zone = zone < 0 ? 0 : zone > 7 ? 7 : zone;
            if (k->speed < 140) k->speed += 2;
            set_angle(s, zone);
            k->by = FP(PADDLE_Y - BALL);
            audio_sfx(snd_hit);
        }
        if (y >= FB_H) {
            lose_ball(s);
            return;
        }
        if (cleared(k)) {
            s->level++;
            arcade_add_score(s, 100);
            audio_sfx(snd_level);
            load_level(s);
            return;
        }
    }
}

static void render(const game_state_t *s, fb_t *fb)
{
    const breaker_t *k = &s->g.brk;
    arcade_hud(s, fb, true);

    for (int r = 0; r < BRK_ROWS; r++) {
        for (int c = 0; c < BRK_COLS; c++) {
            uint16_t m = (uint16_t)(1u << c);
            if (!(k->bricks[r] & m)) {
                continue;
            }
            int x = BRICK_X0 + c * BRICK_PW, y = BRICK_Y0 + r * BRICK_PH;
            bool hard = k->hard[r] & m;
            fb_rect(fb, x, y, BRICK_PW - 1, BRICK_PH - 1, !hard);
        }
    }

    fb_rect(fb, k->paddle_x, PADDLE_Y, paddle_w(s), 2, true);
    fb_rect(fb, k->bx >> 8, k->by >> 8, BALL, BALL, true);
    if (k->stuck && s->mode == MODE_PLAY && (s->frame / 20) % 2) {
        fb_text_center(fb, 44, "A TO LAUNCH");
    }
}

const arcade_game_t game_breaker = { "BREAKER", start, update, render };
