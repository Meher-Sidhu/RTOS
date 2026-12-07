// Twin-stick arena: stick 1 moves, stick 2 aims and fires (or hold B1 to fire the way you
// are moving). B3 is a bomb that clears the screen. Every 15 kills is a level: faster and
// tougher enemies, and a bomb back.

#include <string.h>
#include "arcade.h"

#define U        64                 // position units per pixel
#define TOP      9                  // first playfield row, under the HUD
#define P_HALF   3
#define B_SPEED  (3 * U)
#define FIRE_GAP 7
#define AIM_MIN  50

enum { AR_NONE, AR_DRONE, AR_DART, AR_BRUTE };

static const uint8_t e_half[4] = { 0, 2, 1, 3 };
static const uint8_t e_hp[4] = { 0, 1, 1, 4 };
static const uint8_t e_points[4] = { 0, 10, 20, 50 };

static int iabs(int v)
{
    return v < 0 ? -v : v;
}

// Within ~6% of the true length; never 0
static int approx_len(int x, int y)
{
    int a = iabs(x), b = iabs(y);
    if (a < b) {
        int t = a;
        a = b;
        b = t;
    }
    int l = a + b * 3 / 8;
    return l ? l : 1;
}

static int e_speed(const game_state_t *s, uint8_t kind)
{
    switch (kind) {
    case AR_DART:  return 70 + 5 * s->level;
    case AR_BRUTE: return 22 + 2 * s->level;
    default:       return 38 + 4 * s->level;
    }
}

static void start(game_state_t *s)
{
    arena_t *a = &s->g.ar;
    memset(a, 0, sizeof *a);
    a->px = (int16_t)(SCREEN_W / 2 * U);
    a->py = (int16_t)((TOP + (SCREEN_H - TOP) / 2) * U);
    a->fx = 127;
    a->bombs = 2;
    a->spawn = 60;
    a->inv = 60;
}

static void boom(arena_t *a, int x, int y)
{
    ar_boom_t *slot = &a->boom[0];
    for (int i = 0; i < AR_BOOMS; i++) {
        if (a->boom[i].t == 0) {
            slot = &a->boom[i];
            break;
        }
        if (a->boom[i].t > slot->t) {
            slot = &a->boom[i];  // reuse the oldest
        }
    }
    slot->x = (uint8_t)(x / U);
    slot->y = (uint8_t)(y / U);
    slot->t = 1;
}

static void kill(game_state_t *s, ar_enemy_t *e, bool half_points)
{
    arena_t *a = &s->g.ar;
    boom(a, e->x, e->y);
    uint32_t pts = (uint32_t)e_points[e->kind] * (s->level + 1u);
    arcade_add_score(s, half_points ? pts / 2 : pts);
    e->kind = AR_NONE;
    a->kills++;
    uint8_t level = (uint8_t)(a->kills / 15 > 9 ? 9 : a->kills / 15);
    if (level != s->level) {
        s->level = level;
        if (a->bombs < 3) {
            a->bombs++;
        }
    }
}

static void spawn_enemy(game_state_t *s)
{
    arena_t *a = &s->g.ar;
    ar_enemy_t *e = NULL;
    for (int i = 0; i < AR_ENEMIES; i++) {
        if (a->e[i].kind == AR_NONE) {
            e = &a->e[i];
            break;
        }
    }
    if (!e) {
        return;
    }
    uint32_t r = arcade_rand_n(s, 10);
    uint8_t kind = AR_DRONE;
    if (s->level >= 1 && r >= 7) kind = AR_DART;
    if (s->level >= 2 && r >= 8) kind = r == 9 ? AR_BRUTE : AR_DART;

    int h = e_half[kind];
    int x, y;
    uint32_t edge = arcade_rand_n(s, 4);
    for (int tries = 0; tries < 2; tries++, edge ^= 1) {
        if (edge < 2) {
            x = edge == 0 ? h : SCREEN_W - 1 - h;
            y = TOP + h + (int)arcade_rand_n(s, (uint32_t)(SCREEN_H - TOP - 2 * h));
        } else {
            y = edge == 2 ? TOP + h : SCREEN_H - 1 - h;
            x = h + (int)arcade_rand_n(s, (uint32_t)(SCREEN_W - 2 * h));
        }
        if (iabs(x - a->px / U) + iabs(y - a->py / U) > 50) {
            break;
        }
    }
    e->x = (int16_t)(x * U);
    e->y = (int16_t)(y * U);
    e->kind = kind;
    e->hp = e_hp[kind];
}

static void fire(arena_t *a, int dx, int dy)
{
    for (int i = 0; i < AR_BULLETS; i++) {
        ar_bullet_t *b = &a->b[i];
        if (b->vx || b->vy) {
            continue;
        }
        int len = approx_len(dx, dy);
        b->x = a->px;
        b->y = a->py;
        b->vx = (int16_t)(dx * B_SPEED / len);
        b->vy = (int16_t)(dy * B_SPEED / len);
        if (!b->vx && !b->vy) {
            b->vx = 1;
        }
        a->cool = FIRE_GAP;
        return;
    }
}

static void hurt(game_state_t *s)
{
    arena_t *a = &s->g.ar;
    boom(a, a->px, a->py);
    if (s->lives) {
        s->lives--;
    }
    if (!s->lives) {
        a->dying = 60;
        return;
    }
    a->inv = 120;
    for (int i = 0; i < AR_ENEMIES; i++) {
        ar_enemy_t *e = &a->e[i];
        if (e->kind && iabs(e->x - a->px) + iabs(e->y - a->py) < 40 * U) {
            boom(a, e->x, e->y);
            e->kind = AR_NONE;
        }
    }
}

static void update(game_state_t *s, const input_t *in)
{
    arena_t *a = &s->g.ar;

    for (int i = 0; i < AR_BOOMS; i++) {
        if (a->boom[i].t && ++a->boom[i].t > 14) {
            a->boom[i].t = 0;
        }
    }
    if (a->flash) {
        a->flash--;
    }
    if (a->dying) {
        if (--a->dying == 0) {
            arcade_game_over(s);
        }
        return;
    }

    // Move: 1.25 px per frame, a little slower on diagonals
    int mx = in->x1, my = in->y1;
    if (mx || my) {
        int sp = (mx && my) ? 57 : 80;
        int len = approx_len(mx, my);
        int nx = a->px + mx * sp / (len > 127 ? len : 127);
        int ny = a->py + my * sp / (len > 127 ? len : 127);
        if (nx < P_HALF * U) nx = P_HALF * U;
        if (nx > (SCREEN_W - 1 - P_HALF) * U) nx = (SCREEN_W - 1 - P_HALF) * U;
        if (ny < (TOP + P_HALF) * U) ny = (TOP + P_HALF) * U;
        if (ny > (SCREEN_H - 1 - P_HALF) * U) ny = (SCREEN_H - 1 - P_HALF) * U;
        a->px = (int16_t)nx;
        a->py = (int16_t)ny;
        a->fx = (int8_t)mx;
        a->fy = (int8_t)my;
    }
    if (a->inv) {
        a->inv--;
    }

    // Aim and fire
    a->ax = a->ay = 0;
    if (iabs(in->x2) + iabs(in->y2) >= AIM_MIN) {
        a->ax = in->x2;
        a->ay = in->y2;
    } else if (in->held & BTN_A) {
        a->ax = a->fx;
        a->ay = a->fy;
    }
    if (a->cool) {
        a->cool--;
    } else if (a->ax || a->ay) {
        fire(a, a->ax, a->ay);
    }

    if ((in->pressed & BTN_C) && a->bombs) {
        a->bombs--;
        a->flash = 8;
        for (int i = 0; i < AR_ENEMIES; i++) {
            if (a->e[i].kind) {
                kill(s, &a->e[i], true);
            }
        }
    }

    // Bullets
    for (int i = 0; i < AR_BULLETS; i++) {
        ar_bullet_t *b = &a->b[i];
        if (!b->vx && !b->vy) {
            continue;
        }
        b->x = (int16_t)(b->x + b->vx);
        b->y = (int16_t)(b->y + b->vy);
        if (b->x < 0 || b->x >= SCREEN_W * U || b->y < TOP * U || b->y >= SCREEN_H * U) {
            b->vx = b->vy = 0;
            continue;
        }
        for (int j = 0; j < AR_ENEMIES; j++) {
            ar_enemy_t *e = &a->e[j];
            int r = (e_half[e->kind] + 1) * U;
            if (e->kind && iabs(b->x - e->x) <= r && iabs(b->y - e->y) <= r) {
                b->vx = b->vy = 0;
                if (--e->hp == 0) {
                    kill(s, e, false);
                }
                break;
            }
        }
    }

    // Enemies home in on the player
    for (int i = 0; i < AR_ENEMIES; i++) {
        ar_enemy_t *e = &a->e[i];
        if (!e->kind) {
            continue;
        }
        int dx = a->px - e->x, dy = a->py - e->y;
        int len = approx_len(dx, dy);
        int sp = e_speed(s, e->kind);
        if (len > sp) {
            e->x = (int16_t)(e->x + dx * sp / len);
            e->y = (int16_t)(e->y + dy * sp / len);
        }
        int r = (e_half[e->kind] + P_HALF) * U;
        if (!a->inv && iabs(dx) <= r && iabs(dy) <= r) {
            hurt(s);
            if (a->dying) {
                return;
            }
        }
    }

    if (a->spawn) {
        a->spawn--;
    } else {
        spawn_enemy(s);
        int gap = 60 - 5 * s->level;
        a->spawn = (uint8_t)(gap < 16 ? 16 : gap);
    }
}

static void draw_enemy(fb_t *fb, const ar_enemy_t *e)
{
    int x = e->x / U, y = e->y / U;
    switch (e->kind) {
    case AR_DRONE:
        fb_rect(fb, x - 1, y - 2, 3, 5, true);
        fb_rect(fb, x - 2, y - 1, 5, 3, true);
        fb_pixel(fb, x, y, false);
        break;
    case AR_DART:
        fb_rect(fb, x - 1, y - 1, 3, 3, true);
        break;
    case AR_BRUTE:
        fb_rect(fb, x - 3, y - 3, 7, 7, false);
        fb_rect(fb, x - 1, y - 1, 3, 3, true);
        if (e->hp >= 3) fb_pixel(fb, x - 2, y - 2, true);
        if (e->hp >= 2) fb_pixel(fb, x + 2, y - 2, true);
        if (e->hp >= 4) fb_pixel(fb, x - 2, y + 2, true);
        break;
    }
}

static void render(const game_state_t *s, fb_t *fb)
{
    const arena_t *a = &s->g.ar;

    fb_pen(fb, 1);
    arcade_hud(s, fb, true);
    fb_pen(fb, 3);
    int x = fb_text(fb, 80, 1, "BOMB ");
    for (int i = 0; i < a->bombs; i++) {
        fb_rect(fb, x + i * 5, 1, 3, 4, true);
    }
    if (a->flash) {
        fb_rect(fb, 0, TOP, SCREEN_W, SCREEN_H - TOP, false);
        fb_rect(fb, 1, TOP + 1, SCREEN_W - 2, SCREEN_H - TOP - 2, false);
    }

    fb_pen(fb, 2);
    for (int i = 0; i < AR_ENEMIES; i++) {
        if (a->e[i].kind) {
            draw_enemy(fb, &a->e[i]);
        }
    }

    fb_pen(fb, 3);
    for (int i = 0; i < AR_BULLETS; i++) {
        const ar_bullet_t *b = &a->b[i];
        if (b->vx || b->vy) {
            fb_rect(fb, b->x / U, b->y / U, 2, 2, true);
        }
    }
    for (int i = 0; i < AR_BOOMS; i++) {
        const ar_boom_t *bm = &a->boom[i];
        if (!bm->t) {
            continue;
        }
        int r = bm->t / 2 + 1, d = r * 7 / 10;
        static const int8_t ox[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
        static const int8_t oy[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
        for (int k = 0; k < 8; k++) {
            int rr = k < 4 ? r : d;
            fb_pixel(fb, bm->x + ox[k] * rr, bm->y + oy[k] * rr, true);
        }
    }

    if (a->dying) {
        return;
    }
    int px = a->px / U, py = a->py / U;
    if (a->ax || a->ay) {
        int len = approx_len(a->ax, a->ay);
        for (int k = 9; k <= 13; k += 2) {
            fb_pixel(fb, px + a->ax * k / len, py + a->ay * k / len, true);
        }
    }
    if (!a->inv || (s->frame / 4) % 2) {
        fb_pen(fb, 1);
        fb_rect(fb, px - P_HALF, py - P_HALF, 2 * P_HALF + 1, 2 * P_HALF + 1, false);
        fb_rect(fb, px - 1, py - 1, 3, 3, true);
    }
}

const arcade_game_t game_arena = { "ARENA", start, update, render,
    { COL_BLACK, COL_CYAN, COL_RED, COL_YELLOW }, true, { NULL, NULL } };
