#ifndef ARCADE_H
#define ARCADE_H

#include "game.h"

// update() runs every frame and ends with arcade_game_over(); render() only reads state
typedef struct {
    const char *name;
    void (*start)(game_state_t *s);
    void (*update)(game_state_t *s, const input_t *in);
    void (*render)(const game_state_t *s, fb_t *fb);
} arcade_game_t;

extern const arcade_game_t game_snake;
extern const arcade_game_t game_maze;
extern const arcade_game_t game_blocks;
extern const arcade_game_t game_breaker;
extern const arcade_game_t game_duel;
extern const arcade_game_t game_runner;

enum { DIR_RIGHT, DIR_DOWN, DIR_LEFT, DIR_UP, DIR_NONE };
extern const int8_t dir_dx[4];
extern const int8_t dir_dy[4];
#define DIR_REVERSE(d) ((uint8_t)(((d) + 2) & 3))

uint8_t arcade_dpad_pressed(const input_t *in);
uint8_t arcade_dpad_held(const input_t *in);

uint32_t arcade_rand(game_state_t *s);
uint32_t arcade_rand_n(game_state_t *s, uint32_t n);

void arcade_game_over(game_state_t *s);
void arcade_add_score(game_state_t *s, uint32_t points);

void arcade_hud(const game_state_t *s, fb_t *fb, bool show_lives);

// buf: at least 6 bytes
char *arcade_utoa(uint32_t v, char *buf);

extern const note_t snd_move[], snd_select[], snd_back[], snd_pause[];
extern const note_t snd_eat[], snd_hit[], snd_wall[], snd_brick[], snd_hard[];
extern const note_t snd_life[], snd_over[], snd_level[], snd_line[], snd_lines4[];
extern const note_t snd_rotate[], snd_drop[], snd_jump[], snd_score[], snd_flash[];

#endif
