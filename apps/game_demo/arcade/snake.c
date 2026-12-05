/* Snake: eat, grow, don't hit the walls or yourself. Speeds up as it grows.
 * Turns are buffered (two deep) so quick double-taps are not lost. */

#include <string.h>
#include "arcade.h"

#define OX 4   /* playfield origin, pixels */
#define OY 10
#define CELL 4

static bool occ_get(const snake_t *n, uint16_t c)
{
    return n->occ[c >> 3] & (1u << (c & 7));
}

static void occ_put(snake_t *n, uint16_t c, bool on)
{
    uint8_t m = (uint8_t)(1u << (c & 7));
    n->occ[c >> 3] = on ? (uint8_t)(n->occ[c >> 3] | m) : (uint8_t)(n->occ[c >> 3] & ~m);
}

static uint8_t dir_get(const snake_t *n, uint16_t c)
{
    return (n->dirs[c >> 2] >> ((c & 3) * 2)) & 3;
}

static void dir_put(snake_t *n, uint16_t c, uint8_t d)
{
    unsigned sh = (c & 3) * 2;
    n->dirs[c >> 2] = (uint8_t)((n->dirs[c >> 2] & ~(3u << sh)) | (d << sh));
}

static uint16_t step(uint16_t c, uint8_t d)
{
    return (uint16_t)(c + dir_dx[d] + dir_dy[d] * SNAKE_W);
}

static uint8_t interval(const snake_t *n)
{
    int faster = (n->len - 4) / 5;
    return (uint8_t)(8 - (faster > 4 ? 4 : faster)); /* 128 ms down to 64 ms */
}

static void place_food(game_state_t *s)
{
    snake_t *n = &s->g.snake;
    uint32_t k = arcade_rand_n(s, SNAKE_CELLS - n->len);
    for (uint16_t c = 0; c < SNAKE_CELLS; c++) {
        if (occ_get(n, c)) {
            continue;
        }
        if (k-- == 0) {
            n->food = c;
            return;
        }
    }
    n->food = UINT16_MAX; /* board full */
}

static void start(game_state_t *s)
{
    snake_t *n = &s->g.snake;
    memset(n, 0, sizeof *n);
    uint16_t c = 6 * SNAKE_W + 4;
    n->tail = c;
    for (int i = 0; i < 4; i++, c++) {
        occ_put(n, c, true);
        dir_put(n, c, DIR_RIGHT);
    }
    n->head = (uint16_t)(c - 1);
    n->len = 4;
    n->dir = DIR_RIGHT;
    n->wait = interval(n);
    place_food(s);
}

static void die(game_state_t *s)
{
    s->g.snake.dying = 50;
    audio_sfx(snd_life);
}

static void update(game_state_t *s, const input_t *in)
{
    snake_t *n = &s->g.snake;
    if (n->dying) {
        if (--n->dying == 0) {
            arcade_game_over(s);
        }
        return;
    }

    uint8_t d = arcade_dpad_pressed(in);
    if (d != DIR_NONE && n->nturns < 2) {
        uint8_t last = n->nturns ? n->turns[n->nturns - 1] : n->dir;
        if (d != last && d != DIR_REVERSE(last)) {
            n->turns[n->nturns++] = d;
        }
    }

    if (--n->wait) {
        return;
    }
    n->wait = interval(n);
    if (n->nturns) {
        n->dir = n->turns[0];
        n->turns[0] = n->turns[1];
        n->nturns--;
    }

    int hx = n->head % SNAKE_W + dir_dx[n->dir];
    int hy = n->head / SNAKE_W + dir_dy[n->dir];
    if (hx < 0 || hx >= SNAKE_W || hy < 0 || hy >= SNAKE_H) {
        die(s);
        return;
    }
    uint16_t nh = (uint16_t)(hy * SNAKE_W + hx);
    bool grow = nh == n->food;
    /* Moving into the tail is fine unless growing keeps the tail in place. */
    if (occ_get(n, nh) && (grow || nh != n->tail)) {
        die(s);
        return;
    }
    if (!grow) {
        uint16_t t = n->tail;
        occ_put(n, t, false);
        n->tail = step(t, dir_get(n, t));
    }
    dir_put(n, n->head, n->dir);
    occ_put(n, nh, true);
    n->head = nh;

    if (grow) {
        n->len++;
        arcade_add_score(s, 1 + n->len / 10);
        audio_sfx(snd_eat);
        place_food(s);
    }
}

static void render(const game_state_t *s, fb_t *fb)
{
    const snake_t *n = &s->g.snake;
    arcade_hud(s, fb, false);
    fb_rect(fb, OX - 2, OY - 2, SNAKE_W * CELL + 3, SNAKE_H * CELL + 3, false);

    if (n->food != UINT16_MAX) {
        int fx = OX + (n->food % SNAKE_W) * CELL, fy = OY + (n->food / SNAKE_W) * CELL;
        fb_pixel(fb, fx + 1, fy, true);
        fb_pixel(fb, fx, fy + 1, true);
        fb_pixel(fb, fx + 2, fy + 1, true);
        fb_pixel(fb, fx + 1, fy + 2, true);
    }

    if (n->dying && (n->dying / 5) % 2) {
        return; /* blink */
    }
    for (uint16_t c = 0; c < SNAKE_CELLS; c++) {
        if (!occ_get(n, c)) {
            continue;
        }
        int x = OX + (c % SNAKE_W) * CELL, y = OY + (c / SNAKE_W) * CELL;
        fb_rect(fb, x, y, 3, 3, true);
        if (c == n->head) {
            continue;
        }
        /* Bridge the gap toward the next segment so the body reads as one. */
        switch (dir_get(n, c)) {
        case DIR_RIGHT: fb_vline(fb, x + 3, y, 3); break;
        case DIR_LEFT:  fb_vline(fb, x - 1, y, 3); break;
        case DIR_DOWN:  fb_hline(fb, x, y + 3, 3); break;
        case DIR_UP:    fb_hline(fb, x, y - 1, 3); break;
        }
    }
    int hx = OX + (n->head % SNAKE_W) * CELL, hy = OY + (n->head / SNAKE_W) * CELL;
    fb_pixel(fb, hx + 1, hy + 1, false); /* eye */
}

const arcade_game_t game_snake = { "SNAKE", start, update, render };
