/* Block Drop: a falling-block puzzle on an 8-wide well with its own piece
 * set: three-cell pieces, the usual four-cell shapes, and two five-cell
 * pieces (plus and cup), but no four-long bar. Fill a row to clear it.
 *
 *   left/right  move (hold to repeat)     A  rotate clockwise
 *   down        soft drop                 B  rotate counter-clockwise
 *   up          hard drop                 hold B  pause */

#include <string.h>
#include "arcade.h"

#define BX 44   /* well origin, pixels */
#define BY 0
#define CELL 4

#define REPEAT_DELAY 10
#define REPEAT_EVERY 3
#define CLEAR_FRAMES 18

typedef struct {
    uint8_t n;          /* bounding box size, rotation is within it */
    uint8_t count;
    uint8_t c[5][2];
} piece_t;

static const piece_t pieces[] = {
    { 3, 3, { { 0, 1 }, { 1, 1 }, { 2, 1 } } },                     /* bar of 3 */
    { 2, 3, { { 0, 0 }, { 0, 1 }, { 1, 1 } } },                     /* corner */
    { 2, 4, { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 } } },           /* square */
    { 3, 4, { { 0, 1 }, { 1, 1 }, { 2, 1 }, { 1, 0 } } },           /* T */
    { 3, 4, { { 1, 0 }, { 2, 0 }, { 0, 1 }, { 1, 1 } } },           /* S */
    { 3, 4, { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 2, 1 } } },           /* Z */
    { 3, 4, { { 0, 1 }, { 1, 1 }, { 2, 1 }, { 2, 0 } } },           /* L */
    { 3, 4, { { 0, 0 }, { 0, 1 }, { 1, 1 }, { 2, 1 } } },           /* J */
    { 3, 5, { { 1, 0 }, { 0, 1 }, { 1, 1 }, { 2, 1 }, { 1, 2 } } }, /* plus */
    { 3, 5, { { 0, 0 }, { 2, 0 }, { 0, 1 }, { 1, 1 }, { 2, 1 } } }, /* cup */
};
#define NPIECES (sizeof pieces / sizeof pieces[0])

static const uint16_t clear_points[6] = { 0, 10, 30, 60, 100, 150 };

static void cell_xy(uint8_t piece, uint8_t rot, int i, int *x, int *y)
{
    const piece_t *p = &pieces[piece];
    int cx = p->c[i][0], cy = p->c[i][1];
    for (uint8_t r = 0; r < (rot & 3); r++) {
        int t = cx;
        cx = p->n - 1 - cy;
        cy = t;
    }
    *x = cx;
    *y = cy;
}

static bool fits(const blocks_t *b, uint8_t piece, uint8_t rot, int px, int py)
{
    for (int i = 0; i < pieces[piece].count; i++) {
        int x, y;
        cell_xy(piece, rot, i, &x, &y);
        x += px;
        y += py;
        if (x < 0 || x >= BLOCKS_W || y >= BLOCKS_H) {
            return false;
        }
        if (y >= 0 && (b->rows[y] & (1u << x))) {
            return false;
        }
    }
    return true;
}

static uint8_t gravity(const game_state_t *s)
{
    int f = 36 - s->level * 4;
    return (uint8_t)(f < 4 ? 4 : f);
}

static uint8_t random_piece(game_state_t *s, uint8_t avoid)
{
    uint8_t p = (uint8_t)arcade_rand_n(s, NPIECES);
    if (p == avoid) {
        p = (uint8_t)arcade_rand_n(s, NPIECES); /* make repeats rarer */
    }
    return p;
}

static void spawn(game_state_t *s)
{
    blocks_t *b = &s->g.blocks;
    b->piece = b->next;
    b->next = random_piece(s, b->piece);
    b->rot = 0;
    b->px = (int8_t)((BLOCKS_W - pieces[b->piece].n) / 2);
    b->py = 0;
    b->fall = gravity(s);
    if (!fits(b, b->piece, b->rot, b->px, b->py)) {
        arcade_game_over(s);
    }
}

static void start(game_state_t *s)
{
    blocks_t *b = &s->g.blocks;
    memset(b, 0, sizeof *b);
    b->next = random_piece(s, 0xFF);
    spawn(s);
}

static void lock_piece(game_state_t *s)
{
    blocks_t *b = &s->g.blocks;
    for (int i = 0; i < pieces[b->piece].count; i++) {
        int x, y;
        cell_xy(b->piece, b->rot, i, &x, &y);
        y += b->py;
        if (y < 0) {
            arcade_game_over(s);
            return;
        }
        b->rows[y] |= (uint8_t)(1u << (x + b->px));
    }

    uint16_t full = 0;
    int n = 0;
    for (int y = 0; y < BLOCKS_H; y++) {
        if (b->rows[y] == (1u << BLOCKS_W) - 1) {
            full |= (uint16_t)(1u << y);
            n++;
        }
    }
    if (!n) {
        audio_sfx(snd_drop);
        spawn(s);
        return;
    }
    b->clearing = full;
    b->clear_timer = CLEAR_FRAMES;
    b->lines += (uint16_t)n;
    arcade_add_score(s, (uint32_t)clear_points[n] * (s->level + 1u));
    uint8_t level = (uint8_t)(b->lines / 8 > 15 ? 15 : b->lines / 8);
    if (level != s->level) {
        s->level = level;
        audio_sfx(snd_level);
    } else {
        audio_sfx(n >= 3 ? snd_lines4 : snd_line);
    }
}

static void collapse(blocks_t *b)
{
    int dst = BLOCKS_H - 1;
    for (int src = BLOCKS_H - 1; src >= 0; src--) {
        if (!(b->clearing & (1u << src))) {
            b->rows[dst--] = b->rows[src];
        }
    }
    while (dst >= 0) {
        b->rows[dst--] = 0;
    }
    b->clearing = 0;
}

static void try_rotate(blocks_t *b, uint8_t by)
{
    static const int8_t kicks[] = { 0, -1, 1, -2, 2 };
    uint8_t rot = (uint8_t)((b->rot + by) & 3);
    for (unsigned i = 0; i < sizeof kicks; i++) {
        if (fits(b, b->piece, rot, b->px + kicks[i], b->py)) {
            b->rot = rot;
            b->px = (int8_t)(b->px + kicks[i]);
            audio_sfx(snd_rotate);
            return;
        }
    }
}

static void update(game_state_t *s, const input_t *in)
{
    blocks_t *b = &s->g.blocks;

    if (b->clear_timer) {
        if (--b->clear_timer == 0) {
            collapse(b);
            spawn(s);
        }
        return;
    }

    if (in->pressed & BTN_A) try_rotate(b, 1);
    if (in->pressed & BTN_B) try_rotate(b, 3);

    int dx = 0;
    if (in->pressed & BTN_LEFT) {
        dx = -1;
        b->rep_lr = 0;
    } else if (in->pressed & BTN_RIGHT) {
        dx = 1;
        b->rep_lr = 0;
    } else if (in->held & (BTN_LEFT | BTN_RIGHT)) {
        if (++b->rep_lr >= REPEAT_DELAY && (b->rep_lr - REPEAT_DELAY) % REPEAT_EVERY == 0) {
            dx = (in->held & BTN_LEFT) ? -1 : 1;
        }
        if (b->rep_lr > 200) {
            b->rep_lr = REPEAT_DELAY; /* keep the counter bounded */
        }
    } else {
        b->rep_lr = 0;
    }
    if (dx && fits(b, b->piece, b->rot, b->px + dx, b->py)) {
        b->px = (int8_t)(b->px + dx);
    }

    if (in->pressed & BTN_UP) {
        while (fits(b, b->piece, b->rot, b->px, b->py + 1)) {
            b->py++;
            arcade_add_score(s, 2);
        }
        lock_piece(s);
        return;
    }

    bool drop = false, soft = false;
    if (b->fall) {
        b->fall--;
    }
    if (b->fall == 0) {
        drop = true;
    }
    if (in->held & BTN_DOWN) {
        if (++b->rep_down >= 2) {
            b->rep_down = 0;
            drop = soft = true;
        }
    } else {
        b->rep_down = 0;
    }
    if (drop) {
        b->fall = gravity(s);
        if (fits(b, b->piece, b->rot, b->px, b->py + 1)) {
            b->py++;
            if (soft) {
                arcade_add_score(s, 1);
            }
        } else {
            lock_piece(s);
        }
    }
}

static void draw_piece(fb_t *fb, uint8_t piece, uint8_t rot, int ox, int oy, bool ghost)
{
    for (int i = 0; i < pieces[piece].count; i++) {
        int x, y;
        cell_xy(piece, rot, i, &x, &y);
        int px = ox + x * CELL, py = oy + y * CELL;
        if (ghost) {
            fb_pixel(fb, px + 1, py + 1, true);
        } else {
            fb_rect(fb, px, py, 3, 3, true);
        }
    }
}

static void render(const game_state_t *s, fb_t *fb)
{
    const blocks_t *b = &s->g.blocks;
    char buf[12];

    fb_vline(fb, BX - 2, 0, FB_H);
    fb_vline(fb, BX + BLOCKS_W * CELL, 0, FB_H);

    bool blink_on = (b->clear_timer / 3) % 2;
    for (int y = 0; y < BLOCKS_H; y++) {
        if (b->clearing & (1u << y)) {
            if (blink_on) {
                fb_rect(fb, BX, BY + y * CELL, BLOCKS_W * CELL - 1, 3, true);
            }
            continue;
        }
        for (int x = 0; x < BLOCKS_W; x++) {
            if (b->rows[y] & (1u << x)) {
                fb_rect(fb, BX + x * CELL, BY + y * CELL, 3, 3, true);
            }
        }
    }

    if (!b->clear_timer && s->mode != MODE_OVER) {
        int gy = b->py;
        while (fits(b, b->piece, b->rot, b->px, gy + 1)) {
            gy++;
        }
        if (gy != b->py) {
            draw_piece(fb, b->piece, b->rot, BX + b->px * CELL, BY + gy * CELL, true);
        }
        draw_piece(fb, b->piece, b->rot, BX + b->px * CELL, BY + b->py * CELL, false);
    }

    fb_text(fb, 1, 2, "SCORE");
    fb_text(fb, 1, 9, arcade_utoa(s->score, buf));
    fb_text(fb, 1, 20, "LINES");
    fb_text(fb, 1, 27, arcade_utoa(b->lines, buf));
    fb_text(fb, 1, 38, "LEVEL");
    fb_text(fb, 1, 45, arcade_utoa(s->level + 1u, buf));
    fb_text(fb, fb_text(fb, 1, 57, "HI "), 57, arcade_utoa(s->best[s->game], buf));

    fb_text(fb, 84, 2, "NEXT");
    draw_piece(fb, b->next, 0, 86, 11, false);
}

const arcade_game_t game_blocks = { "BLOCK DROP", start, update, render };
