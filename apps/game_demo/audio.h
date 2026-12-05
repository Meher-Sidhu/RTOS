#ifndef GAME_AUDIO_H
#define GAME_AUDIO_H

#include <stdbool.h>
#include <stdint.h>

/* One square-wave voice on a PWM pin. A sound is a list of notes; a sound
 * effect interrupts the music and the music resumes where it left off. */

typedef struct {
    uint16_t hz;    /* 0 = rest */
    uint16_t ms;    /* 0 terminates the list */
} note_t;

void audio_init(void);

/* Advances playback by elapsed_ms. Call from one periodic task; the note
 * timing resolution is that task's period. */
void audio_update(uint32_t elapsed_ms);

/* Queue a sound effect. Callable from any one task (single producer).
 * Returns false if the queue is full and the effect was dropped. */
bool audio_sfx(const note_t *notes);

/* Start looping background music, or stop it with NULL. Same single-producer
 * rule as audio_sfx(). */
void audio_music(const note_t *notes);

/* Play a raw tone (vol 0..8, 0 = off) for callers that synthesise their
 * own sound frame by frame, such as an emulator. Sound effects still take
 * priority; music is muted while a tone plays. */
void audio_tone(uint16_t hz, uint8_t vol);

/* 0..8; 8 is a 50% duty square wave. */
void audio_volume(uint8_t vol);

#endif
