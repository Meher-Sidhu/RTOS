#ifndef GAME_H
#define GAME_H

/* The game plugs into the RTOS shell through these three functions.
 *
 *   game_init    once, before the scheduler starts
 *   game_update  every GAME_PERIOD_MS, in the game task
 *   game_render  every RENDER_PERIOD_MS, in the render task
 *
 * game_update owns the state. After each update the shell copies it into a
 * snapshot, and game_render draws from a private copy of that snapshot, so
 * game_render never sees a half-updated state and must not modify globals
 * that game_update uses. Keep game_state_t small (it is copied twice per
 * frame with interrupts off): a few hundred bytes at most, bitmaps for
 * boards, and constant data such as levels and sprites in const arrays.
 *
 * Sound: call audio_sfx()/audio_music() from game_update only.
 * Input: game_update receives the debounced buttons and the edges since the
 * previous update, so a tap shorter than one game frame is not lost. */

#include <stdint.h>
#include "audio.h"
#include "display.h"
#include "input.h"

/* The game defines game_state_t in its own game_state.h. */
#include "game_state.h"

void game_init(game_state_t *s);
void game_update(game_state_t *s, const input_t *in);
void game_render(const game_state_t *s, fb_t *fb);

#endif
