#ifndef ARCADE_H
#define ARCADE_H

#include "game.h"

// update() runs every frame and ends with arcade_game_over(); render() only reads state.
// Classic games draw on a 128x64 view (FB_W x FB_H) framed in the middle of the screen;
// full-screen ones get SCREEN_W x SCREEN_H. Pen 1 is the default colour.
typedef struct {
    const char *name;
    void (*start)(game_state_t *s);
    void (*update)(game_state_t *s, const input_t *in);
    void (*render)(const game_state_t *s, fb_t *fb);
    uint16_t pal[4];      // colour 0 (background) .. 3
    bool full;
    const char *hint[2];  // control hints under a classic game's frame
} arcade_game_t;

#define COL_BLACK   RGB565(0, 0, 0)
#define COL_WHITE   RGB565(255, 255, 255)
#define COL_GREY    RGB565(90, 100, 120)
#define COL_RED     RGB565(255, 60, 60)
#define COL_ORANGE  RGB565(255, 150, 30)
#define COL_YELLOW  RGB565(255, 230, 40)
#define COL_GREEN   RGB565(60, 230, 90)
#define COL_CYAN    RGB565(40, 220, 255)
#define COL_BLUE    RGB565(70, 110, 255)
#define COL_MAGENTA RGB565(255, 70, 220)
#define COL_NAVY    RGB565(0, 0, 40)

extern const arcade_game_t game_snake;
extern const arcade_game_t game_maze;
extern const arcade_game_t game_blocks;
extern const arcade_game_t game_breaker;
extern const arcade_game_t game_duel;
extern const arcade_game_t game_runner;
extern const arcade_game_t game_cycles;
extern const arcade_game_t game_arena;

enum { DIR_RIGHT, DIR_DOWN, DIR_LEFT, DIR_UP, DIR_NONE };
extern const int8_t dir_dx[4];
extern const int8_t dir_dy[4];
#define DIR_REVERSE(d) ((uint8_t)(((d) + 2) & 3))

uint8_t arcade_dpad_pressed(const input_t *in);
uint8_t arcade_dpad_held(const input_t *in);
// Joystick 2
uint8_t arcade_dpad2_pressed(const input_t *in);
uint8_t arcade_dpad2_held(const input_t *in);

uint32_t arcade_rand(game_state_t *s);
uint32_t arcade_rand_n(game_state_t *s, uint32_t n);

void arcade_game_over(game_state_t *s);
void arcade_add_score(game_state_t *s, uint32_t points);

void arcade_hud(const game_state_t *s, fb_t *fb, bool show_lives);

// buf: at least 6 bytes
char *arcade_utoa(uint32_t v, char *buf);


#endif
