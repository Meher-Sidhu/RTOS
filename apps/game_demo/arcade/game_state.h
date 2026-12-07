#ifndef GAME_STATE_H
#define GAME_STATE_H

// Copied twice per frame, so keep it compact

#include <stdbool.h>
#include <stdint.h>

#define ARCADE_MAX_GAMES 8

#define SNAKE_W     30
#define SNAKE_H     13
#define SNAKE_CELLS (SNAKE_W * SNAKE_H)
typedef struct {
    uint8_t occ[(SNAKE_CELLS + 7) / 8];  // body cells
    uint8_t dirs[(SNAKE_CELLS + 3) / 4]; // 2 bits per cell: way to the next segment
    uint16_t head, tail, food, len;
    uint8_t dir;                         // last move
    uint8_t turns[2];                    // buffered turns, oldest first
    uint8_t nturns;
    uint8_t wait;                        // frames until the next move
    uint8_t dying;
} snake_t;

#define MAZE_W        32
#define MAZE_H        14
#define MAZE_CHASERS  3
typedef struct {
    int16_t x, y;   // pixels within the maze; a multiple of 4 on a tile
    uint8_t dir;    // DIR_*
    uint8_t want;   // requested turn, taken at the next tile
    uint8_t acc;    // sub-pixel speed accumulator
} mover_t;
typedef struct {
    uint8_t dots[MAZE_W * MAZE_H / 8];
    uint16_t dots_left;
    mover_t player;
    mover_t chaser[MAZE_CHASERS];
    uint16_t stun;      // frames the chasers stay frozen
    uint8_t flashes;    // stun charges left this level
    uint8_t dying;
    uint8_t combo;      // stunned chasers caught during this flash
    uint8_t stun_mask;  // which chasers are frozen
    uint8_t ready;      // frames of "READY" before play resumes
    uint16_t clock;     // frames of play this life, drives scatter phases
} maze_t;

#define BLOCKS_W 8
#define BLOCKS_H 16
typedef struct {
    uint8_t rows[BLOCKS_H];  // bit x set = filled, row 0 at the top
    int8_t px, py;
    uint8_t piece, rot, next;
    uint8_t fall;            // frames until gravity
    uint8_t rep_lr, rep_down;
    uint16_t clearing;       // rows being cleared (bitmask)
    uint8_t clear_timer;
    uint16_t lines;
} blocks_t;

#define BRK_COLS 10
#define BRK_ROWS 5
typedef struct {
    uint16_t bricks[BRK_ROWS];  // bit c set = brick present
    uint16_t hard[BRK_ROWS];    // needs one more hit before it breaks
    int16_t paddle_x;
    int32_t bx, by;             // 8.8 fixed point
    int16_t vx, vy;
    uint8_t stuck;              // ball sits on the paddle until A
    uint8_t hold;               // frames a direction has been held
    uint16_t speed;             // percent
} breaker_t;

typedef struct {
    int16_t py, cy;             // paddle tops, 8.8
    int32_t bx, by;             // 8.8
    int16_t vx, vy;
    int16_t aim;                // CPU's offset from the ball, pixels
    uint8_t ps, cs;             // points this match
    uint8_t serve_wait;
    int8_t serve_dir;
    uint8_t p2;                 // right paddle is player 2, not the CPU
} duel_t;

#define RUN_OBS 4
typedef struct {
    int16_t x;
    uint8_t kind;               // 0 none, RUN_*
} obstacle_t;
typedef struct {
    int16_t y, vy;              // height above ground, 8.8
    uint8_t duck;
    uint8_t jumping;
    uint16_t speed;             // 8.8 px per frame
    uint32_t dist;              // 8.8 px
    int16_t gap;                // px until the next obstacle
    obstacle_t obs[RUN_OBS];
    uint8_t dying;
} runner_t;

// Light cycles: 3 px cells under a 10 px HUD
#define CYC_W     52
#define CYC_H     38
#define CYC_CELLS (CYC_W * CYC_H)
typedef struct {
    uint8_t trail[2][(CYC_CELLS + 7) / 8];
    uint8_t x[2], y[2], dir[2], want[2];
    uint8_t wins[2];
    uint8_t wait;               // frames until the next step
    uint8_t ready;              // countdown before a round
    uint8_t crashed;            // bit 0 = player 1, bit 1 = player 2
    uint8_t crash_timer;
    uint8_t p2;                 // player 2 is human
} cycles_t;

// Twin-stick arena; positions in 1/64 px
#define AR_BULLETS 10
#define AR_ENEMIES 14
#define AR_BOOMS   6
typedef struct {
    int16_t x, y, vx, vy;       // vx == vy == 0: unused
} ar_bullet_t;
typedef struct {
    int16_t x, y;               // centre
    uint8_t kind;               // 0 none, AR_*
    uint8_t hp;
} ar_enemy_t;
typedef struct {
    uint8_t x, y, t;            // t == 0: unused
} ar_boom_t;
typedef struct {
    int16_t px, py;
    int8_t fx, fy;              // last move direction, for firing without stick 2
    int8_t ax, ay;              // current aim, 0 = not aiming
    uint8_t cool;
    uint8_t inv;                // invulnerable frames
    uint8_t bombs;
    uint8_t spawn;              // frames until the next enemy
    uint8_t dying;
    uint8_t flash;              // screen flash after a bomb
    uint16_t kills;
    ar_bullet_t b[AR_BULLETS];
    ar_enemy_t e[AR_ENEMIES];
    ar_boom_t boom[AR_BOOMS];
} arena_t;

enum { MODE_MENU, MODE_PLAY, MODE_PAUSE, MODE_OVER };

typedef struct {
    uint32_t frame;
    uint32_t rng;
    uint8_t mode;
    uint8_t game;
    uint8_t sel;          // menu cursor
    uint8_t pause_sel;
    uint8_t b_hold;       // frames B has been held while playing
    uint8_t new_best;
    uint16_t mode_timer;  // frames since the mode changed
    uint16_t score;
    uint8_t lives;
    uint8_t level;
    uint16_t best[ARCADE_MAX_GAMES];
    union {
        snake_t snake;
        maze_t maze;
        blocks_t blocks;
        breaker_t brk;
        duel_t duel;
        runner_t run;
        cycles_t cyc;
        arena_t ar;
    } g;
} game_state_t;

#endif
