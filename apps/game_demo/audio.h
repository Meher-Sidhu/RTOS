#ifndef GAME_AUDIO_H
#define GAME_AUDIO_H

#include <stdbool.h>
#include <stdint.h>

// Sound effects interrupt the music, which then resumes

typedef struct {
    uint16_t hz;    // 0 = rest
    uint16_t ms;    // 0 terminates the list
} note_t;

void audio_init(void);

// Call from one periodic task
void audio_update(uint32_t elapsed_ms);

// Single producer; false if the queue is full
bool audio_sfx(const note_t *notes);

// NULL stops; same single producer as audio_sfx()
void audio_music(const note_t *notes);

// vol 0..8; muted music, sound effects still win
void audio_tone(uint16_t hz, uint8_t vol);

void audio_volume(uint8_t vol);

#endif
