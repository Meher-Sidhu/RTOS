#ifndef GAME_H
#define GAME_H

// game_render draws from a snapshot copy and must not touch game_update's globals

#include <stdint.h>
#include "audio.h"
#include "display.h"
#include "input.h"

#include "game_state.h"

void game_init(game_state_t *s);
void game_update(game_state_t *s, const input_t *in);
void game_render(const game_state_t *s, fb_t *fb);

#endif
