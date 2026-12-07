// Light cycles: each stick steers one cycle and walls are your own and your rival's trails.
// Player 2 is the CPU until stick 2 moves. First to 5 rounds takes the match; losing a
// match ends the game, winning one speeds things up.

#include <string.h>
#include "arcade.h"

#define CELL 3
#define OX   2
#define OY   12
#define WIN  5

static bool cell_get(const cycles_t *c, int p, int x, int y)
{
    int i = y * CYC_W + x;
    return c->trail[p][i >> 3] & (1u << (i & 7));
}

static void cell_set(cycles_t *c, int p, int x, int y)
{
    int i = y * CYC_W + x;
    c->trail[p][i >> 3] |= (uint8_t)(1u << (i & 7));
}

static bool blocked(const cycles_t *c, int x, int y)
{
    if (x < 0 || x >= CYC_W || y < 0 || y >= CYC_H) {
        return true;
    }
    return cell_get(c, 0, x, y) || cell_get(c, 1, x, y);
}

static uint8_t step_frames(const game_state_t *s)
{
    return (uint8_t)(s->level >= 3 ? 2 : 5 - s->level);
}

static void new_round(game_state_t *s)
{
    cycles_t *c = &s->g.cyc;
    memset(c->trail, 0, sizeof c->trail);
    c->x[0] = 8;
    c->x[1] = CYC_W - 9;
    c->y[0] = c->y[1] = CYC_H / 2;
    c->dir[0] = DIR_RIGHT;
    c->dir[1] = DIR_LEFT;
    c->want[0] = c->want[1] = DIR_NONE;
    for (int p = 0; p < 2; p++) {
        cell_set(c, p, c->x[p], c->y[p]);
    }
    c->ready = 90;
    c->crashed = 0;
    c->crash_timer = 0;
    c->wait = step_frames(s);
}

static void start(game_state_t *s)
{
    memset(&s->g.cyc, 0, sizeof s->g.cyc);
    new_round(s);
}

static int free_run(const cycles_t *c, int x, int y, uint8_t d, int depth)
{
    int n = 0;
    while (n < depth) {
        x += dir_dx[d];
        y += dir_dy[d];
        if (blocked(c, x, y)) {
            break;
        }
        n++;
    }
    return n;
}

static uint8_t cpu_turn(game_state_t *s)
{
    cycles_t *c = &s->g.cyc;
    int depth = 6 + 3 * s->level;
    if (depth > 24) depth = 24;
    uint8_t d = c->dir[1];
    int ahead = free_run(c, c->x[1], c->y[1], d, depth);
    if (ahead == depth && arcade_rand_n(s, 24) != 0) {
        return DIR_NONE;
    }
    uint8_t l = (uint8_t)((d + 3) & 3), r = (uint8_t)((d + 1) & 3);
    int rl = free_run(c, c->x[1], c->y[1], l, depth);
    int rr = free_run(c, c->x[1], c->y[1], r, depth);
    if (ahead >= rl && ahead >= rr && ahead > 0) {
        return DIR_NONE;
    }
    if (rl == rr) {
        return arcade_rand_n(s, 2) ? l : r;
    }
    return rl > rr ? l : r;
}

static void steer(cycles_t *c, int p, uint8_t d)
{
    if (d != DIR_NONE && d != c->dir[p] && d != DIR_REVERSE(c->dir[p])) {
        c->want[p] = d;
    }
}

static void resolve(game_state_t *s)
{
    cycles_t *c = &s->g.cyc;
    if (c->crashed == 2) {
        c->wins[0]++;
        arcade_add_score(s, 10u * (s->level + 1u));
    } else if (c->crashed == 1) {
        c->wins[1]++;
    }
    if (c->wins[1] >= WIN) {
        arcade_game_over(s);
        return;
    }
    if (c->wins[0] >= WIN) {
        s->level++;
        arcade_add_score(s, 50);
        c->wins[0] = c->wins[1] = 0;
    }
    new_round(s);
}

static void update(game_state_t *s, const input_t *in)
{
    cycles_t *c = &s->g.cyc;

    if (c->crash_timer) {
        if (--c->crash_timer == 0) {
            resolve(s);
        }
        return;
    }

    if (!c->p2 && (in->pressed & (BTN_DPAD2 | BTN_D))) {
        c->p2 = 1;
    }
    uint8_t d = arcade_dpad_pressed(in);
    steer(c, 0, d != DIR_NONE ? d : arcade_dpad_held(in));
    if (c->p2) {
        d = arcade_dpad2_pressed(in);
        steer(c, 1, d != DIR_NONE ? d : arcade_dpad2_held(in));
    }

    if (c->ready) {
        c->ready--;
        return;
    }
    if (--c->wait) {
        return;
    }
    c->wait = step_frames(s);
    if (!c->p2) {
        steer(c, 1, cpu_turn(s));
    }

    int nx[2], ny[2];
    for (int p = 0; p < 2; p++) {
        if (c->want[p] != DIR_NONE) {
            c->dir[p] = c->want[p];
            c->want[p] = DIR_NONE;
        }
        nx[p] = c->x[p] + dir_dx[c->dir[p]];
        ny[p] = c->y[p] + dir_dy[c->dir[p]];
        if (blocked(c, nx[p], ny[p])) {
            c->crashed |= (uint8_t)(1u << p);
        }
    }
    if (nx[0] == nx[1] && ny[0] == ny[1]) {
        c->crashed = 3;
    }
    for (int p = 0; p < 2; p++) {
        if (!(c->crashed & (1u << p))) {
            c->x[p] = (uint8_t)nx[p];
            c->y[p] = (uint8_t)ny[p];
            cell_set(c, p, nx[p], ny[p]);
        }
    }
    if (c->crashed) {
        c->crash_timer = 70;
    }
}

static void banner(fb_t *fb, const char *msg, int scale)
{
    int w = fb_text_width(msg) * scale + 8, h = 5 * scale + 8;
    int x = (SCREEN_W - w) / 2, y = OY + (CYC_H * CELL - h) / 2;
    fb_clear_rect(fb, x, y, w, h);
    fb_pen(fb, 3);
    fb_rect(fb, x, y, w, h, false);
    fb_text_center_big(fb, y + 4, msg, scale);
}

static void render(const game_state_t *s, fb_t *fb)
{
    const cycles_t *c = &s->g.cyc;
    char buf[12];

    fb_pen(fb, 1);
    fb_text(fb, fb_text(fb, 2, 2, "P1 "), 2, arcade_utoa(c->wins[0], buf));
    fb_pen(fb, 2);
    const char *who = c->p2 ? "P2 " : "CPU ";
    int w = fb_text_width(who) + 1 + fb_text_width(arcade_utoa(c->wins[1], buf));
    fb_text(fb, fb_text(fb, SCREEN_W - 2 - w, 2, who), 2, buf);
    fb_pen(fb, 3);
    fb_text_center(fb, 2, arcade_utoa(s->score, buf));
    fb_rect(fb, OX - 1, OY - 1, CYC_W * CELL + 2, CYC_H * CELL + 2, false);

    for (int y = 0; y < CYC_H; y++) {
        for (int x = 0; x < CYC_W; x++) {
            int p = cell_get(c, 0, x, y) ? 1 : cell_get(c, 1, x, y) ? 2 : 0;
            if (p) {
                fb_pen(fb, (uint8_t)p);
                fb_rect(fb, OX + x * CELL, OY + y * CELL, CELL, CELL, true);
            }
        }
    }
    bool blink = (s->frame / 6) % 2;
    for (int p = 0; p < 2; p++) {
        bool hit = c->crashed & (1u << p);
        fb_pen(fb, hit && blink ? (uint8_t)(p + 1) : 3);
        fb_rect(fb, OX + c->x[p] * CELL, OY + c->y[p] * CELL, CELL, CELL, true);
    }

    if (c->ready) {
        buf[0] = (char)('1' + (c->ready - 1) / 30);
        buf[1] = '\0';
        banner(fb, buf, 3);
        if (!c->p2) {
            fb_pen(fb, 2);
            fb_text_center(fb, OY + CYC_H * CELL - 10, "STICK 2: JOIN AS P2");
        }
    } else if (c->crashed) {
        banner(fb, c->crashed == 3 ? "DRAW" : c->crashed == 2 ? "P1 SCORES" : c->p2 ? "P2 SCORES" : "CPU SCORES", 1);
    }
}

const arcade_game_t game_cycles = { "CYCLES", start, update, render,
    { COL_BLACK, COL_CYAN, COL_ORANGE, COL_WHITE }, true, { NULL, NULL } };
