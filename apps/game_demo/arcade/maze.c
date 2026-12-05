/* Maze Run: clear every dot while three hunters chase you. A sets off a
 * flash (three per level) that freezes the hunters for a few seconds;
 * tagging a frozen hunter sends it home for bonus points. Every 20 s the
 * hunters back off to their corners for 5 s. */

#include <string.h>
#include "arcade.h"

#define TILE     4
#define OY       8
#define SPEED_PLAYER 6      /* eighths of a pixel per frame */
#define FLASH_FRAMES 190
#define READY_FRAMES 70
#define CYCLE_FRAMES (25 * 62)
#define SCATTER_FRAMES (5 * 62)

/* Verified fully connected (224 open tiles). */
static const char map[MAZE_H][MAZE_W + 1] = {
    "################################",
    "#..............................#",
    "#.###.#####.##.##.##.#####.###.#",
    "#.###.#####.##....##.#####.###.#",
    "#..............................#",
    "#.###.#.#####.####.#####.#.###.#",
    "#.....#.......#..#.......#.....#",
    "###.#.###.###.#..#.###.###.#.###",
    "#...#.........#..#.........#...#",
    "#.#####.#.###.#..#.###.#.#####.#",
    "#.......#...#......#...#.......#",
    "#.####.###.#.##..##.#.###.####.#",
    "#..............................#",
    "################################",
};

static const uint8_t player_home[2] = { 1, 12 };
static const uint8_t chaser_home[MAZE_CHASERS][2] = { { 15, 7 }, { 16, 7 }, { 16, 9 } };
static const uint8_t chaser_corner[MAZE_CHASERS][2] = { { 1, 1 }, { 30, 1 }, { 30, 12 } };

static bool open_tile(int tx, int ty)
{
    return tx >= 0 && tx < MAZE_W && ty >= 0 && ty < MAZE_H && map[ty][tx] != '#';
}

static bool aligned(const mover_t *m)
{
    return !(m->x & 3) && !(m->y & 3);
}

static bool dot_get(const maze_t *m, int tx, int ty)
{
    int i = ty * MAZE_W + tx;
    return m->dots[i >> 3] & (1u << (i & 7));
}

static void dot_clear(maze_t *m, int tx, int ty)
{
    int i = ty * MAZE_W + tx;
    m->dots[i >> 3] &= (uint8_t)~(1u << (i & 7));
}

static void place(mover_t *m, const uint8_t at[2], uint8_t dir)
{
    *m = (mover_t){ .x = at[0] * TILE, .y = at[1] * TILE, .dir = dir, .want = DIR_NONE };
}

static void reset_positions(maze_t *m)
{
    place(&m->player, player_home, DIR_NONE);
    for (int i = 0; i < MAZE_CHASERS; i++) {
        place(&m->chaser[i], chaser_home[i], DIR_UP);
    }
    m->stun = 0;
    m->stun_mask = 0;
    m->ready = READY_FRAMES;
    m->clock = 0;
}

static void fill_dots(maze_t *m)
{
    memset(m->dots, 0, sizeof m->dots);
    m->dots_left = 0;
    for (int y = 0; y < MAZE_H; y++) {
        for (int x = 0; x < MAZE_W; x++) {
            if (map[y][x] == '.') {
                int i = y * MAZE_W + x;
                m->dots[i >> 3] |= (uint8_t)(1u << (i & 7));
                m->dots_left++;
            }
        }
    }
}

static void start(game_state_t *s)
{
    maze_t *m = &s->g.maze;
    memset(m, 0, sizeof *m);
    fill_dots(m);
    m->flashes = 3;
    reset_positions(m);
}

/* Moves one pixel along the current direction unless a wall is ahead. */
static void move_px(mover_t *m)
{
    if (m->dir == DIR_NONE) {
        return;
    }
    if (aligned(m) && !open_tile(m->x / TILE + dir_dx[m->dir], m->y / TILE + dir_dy[m->dir])) {
        return;
    }
    m->x += dir_dx[m->dir];
    m->y += dir_dy[m->dir];
}

static uint8_t chaser_speed(const game_state_t *s)
{
    int v = 4 + s->level / 2;
    return (uint8_t)(v > 6 ? 6 : v);
}

static uint8_t choose_dir(game_state_t *s, int i)
{
    maze_t *m = &s->g.maze;
    mover_t *c = &m->chaser[i];
    const mover_t *p = &m->player;
    int tx = c->x / TILE, ty = c->y / TILE;
    int gx = p->x / TILE, gy = p->y / TILE;
    bool wander = false;

    if (m->clock % CYCLE_FRAMES < SCATTER_FRAMES) {
        gx = chaser_corner[i][0];
        gy = chaser_corner[i][1];
    } else if (i == 1 && p->dir != DIR_NONE) {
        gx += 4 * dir_dx[p->dir]; /* cut the player off */
        gy += 4 * dir_dy[p->dir];
    } else if (i == 2) {
        int dx = gx - tx, dy = gy - ty;
        wander = dx * dx + dy * dy > 64 && arcade_rand_n(s, 2);
    }

    uint8_t best = DIR_NONE;
    uint32_t best_d = UINT32_MAX;
    for (uint8_t d = 0; d < 4; d++) {
        if (c->dir != DIR_NONE && d == DIR_REVERSE(c->dir)) {
            continue;
        }
        int nx = tx + dir_dx[d], ny = ty + dir_dy[d];
        if (!open_tile(nx, ny)) {
            continue;
        }
        uint32_t dist = wander ? arcade_rand(s)
                               : (uint32_t)((nx - gx) * (nx - gx) + (ny - gy) * (ny - gy));
        if (dist < best_d) {
            best_d = dist;
            best = d;
        }
    }
    return best != DIR_NONE ? best : DIR_REVERSE(c->dir); /* dead end */
}

static void update(game_state_t *s, const input_t *in)
{
    maze_t *m = &s->g.maze;

    if (m->dying) {
        if (--m->dying == 0) {
            if (s->lives == 0) {
                arcade_game_over(s);
            } else {
                reset_positions(m);
            }
        }
        return;
    }
    if (m->ready) {
        m->ready--;
        return;
    }
    m->clock++;

    /* Player. A held direction is remembered and taken at the next opening. */
    mover_t *p = &m->player;
    uint8_t d = arcade_dpad_pressed(in);
    if (d == DIR_NONE) {
        d = arcade_dpad_held(in);
    }
    if (d != DIR_NONE) {
        p->want = d;
    }
    p->acc += SPEED_PLAYER;
    while (p->acc >= 8) {
        p->acc -= 8;
        if (aligned(p)) {
            int tx = p->x / TILE, ty = p->y / TILE;
            if (dot_get(m, tx, ty)) {
                dot_clear(m, tx, ty);
                m->dots_left--;
                arcade_add_score(s, 1);
                if ((m->dots_left & 3) == 0) {
                    audio_sfx(snd_move);
                }
            }
            if (p->want != DIR_NONE && open_tile(tx + dir_dx[p->want], ty + dir_dy[p->want])) {
                p->dir = p->want;
            }
        } else if (p->dir != DIR_NONE && p->want == DIR_REVERSE(p->dir)) {
            p->dir = p->want;
        }
        move_px(p);
    }

    if (m->dots_left == 0) {
        s->level++;
        arcade_add_score(s, 100);
        audio_sfx(snd_level);
        fill_dots(m);
        m->flashes = 3;
        reset_positions(m);
        return;
    }

    /* Flash. */
    if ((in->pressed & BTN_A) && m->flashes && !m->stun) {
        m->flashes--;
        m->stun = FLASH_FRAMES;
        m->stun_mask = (1u << MAZE_CHASERS) - 1;
        m->combo = 0;
        audio_sfx(snd_flash);
    }
    if (m->stun && --m->stun == 0) {
        m->stun_mask = 0;
    }

    /* Hunters. */
    for (int i = 0; i < MAZE_CHASERS; i++) {
        mover_t *c = &m->chaser[i];
        if (m->stun_mask & (1u << i)) {
            continue;
        }
        c->acc += chaser_speed(s);
        while (c->acc >= 8) {
            c->acc -= 8;
            if (aligned(c)) {
                c->dir = choose_dir(s, i);
            }
            move_px(c);
        }
    }

    /* Contact. */
    for (int i = 0; i < MAZE_CHASERS; i++) {
        mover_t *c = &m->chaser[i];
        int dx = c->x - p->x, dy = c->y - p->y;
        if (dx <= -3 || dx >= 3 || dy <= -3 || dy >= 3) {
            continue;
        }
        if (m->stun_mask & (1u << i)) {
            m->stun_mask &= (uint8_t)~(1u << i);
            place(c, chaser_home[i], DIR_UP);
            arcade_add_score(s, 50u << m->combo);
            m->combo++;
            audio_sfx(snd_score);
        } else {
            s->lives--;
            m->dying = 60;
            audio_sfx(snd_life);
            return;
        }
    }
}

static void draw_walls(fb_t *fb)
{
    for (int ty = 0; ty < MAZE_H; ty++) {
        for (int tx = 0; tx < MAZE_W; tx++) {
            if (open_tile(tx, ty)) {
                continue;
            }
            int x = tx * TILE, y = OY + ty * TILE;
            /* Outline only the faces that touch a corridor. */
            if (open_tile(tx - 1, ty)) fb_vline(fb, x, y, TILE);
            if (open_tile(tx + 1, ty)) fb_vline(fb, x + TILE - 1, y, TILE);
            if (open_tile(tx, ty - 1)) fb_hline(fb, x, y, TILE);
            if (open_tile(tx, ty + 1)) fb_hline(fb, x, y + TILE - 1, TILE);
            if (open_tile(tx - 1, ty - 1)) fb_pixel(fb, x, y, true);
            if (open_tile(tx + 1, ty - 1)) fb_pixel(fb, x + TILE - 1, y, true);
            if (open_tile(tx - 1, ty + 1)) fb_pixel(fb, x, y + TILE - 1, true);
            if (open_tile(tx + 1, ty + 1)) fb_pixel(fb, x + TILE - 1, y + TILE - 1, true);
        }
    }
}

static void render(const game_state_t *s, fb_t *fb)
{
    const maze_t *m = &s->g.maze;
    arcade_hud(s, fb, true);
    for (int i = 0; i < m->flashes; i++) {
        int x = 66 + i * 6;
        fb_pixel(fb, x + 1, 1, true);
        fb_hline(fb, x, 2, 3);
        fb_pixel(fb, x + 1, 3, true);
    }
    draw_walls(fb);

    for (int ty = 0; ty < MAZE_H; ty++) {
        for (int tx = 0; tx < MAZE_W; tx++) {
            if (dot_get(m, tx, ty)) {
                fb_pixel(fb, tx * TILE + 1, OY + ty * TILE + 1, true);
            }
        }
    }

    for (int i = 0; i < MAZE_CHASERS; i++) {
        const mover_t *c = &m->chaser[i];
        bool frozen = m->stun_mask & (1u << i);
        int rate = m->stun < 60 ? 4 : 8;
        if (frozen && (s->frame / rate) % 2) {
            continue;
        }
        fb_rect(fb, c->x, OY + c->y, 3, 3, false);
        if (!frozen) {
            fb_pixel(fb, c->x + 1, OY + c->y + 1, true);
        }
    }

    const mover_t *p = &m->player;
    if (!m->dying || (m->dying / 5) % 2) {
        fb_rect(fb, p->x, OY + p->y, 3, 3, true);
        if (p->dir != DIR_NONE && (s->frame / 6) % 2) {
            /* Mouth: a notch on the leading edge. */
            fb_pixel(fb, p->x + 1 + dir_dx[p->dir], OY + p->y + 1 + dir_dy[p->dir], false);
        }
    }

    if (m->ready && !m->dying) {
        fb_clear_rect(fb, 46, 33, 37, 9);
        fb_text_center(fb, 35, "READY");
    }
}

const arcade_game_t game_maze = { "MAZE RUN", start, update, render };
