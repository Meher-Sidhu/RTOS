#ifndef GAME_DISPLAY_H
#define GAME_DISPLAY_H

#include <stdbool.h>
#include <stdint.h>

#define FB_W 128
#define FB_H 64

/* 1 bpp in SSD1306 page layout: byte [page * FB_W + x], bit (y & 7). */
typedef struct {
    uint8_t px[FB_W * FB_H / 8];
} fb_t;

void display_init(void);
void display_flush(const fb_t *fb);

void fb_clear(fb_t *fb);
void fb_pixel(fb_t *fb, int x, int y, bool on);
bool fb_get(const fb_t *fb, int x, int y);
void fb_rect(fb_t *fb, int x, int y, int w, int h, bool fill);
void fb_hline(fb_t *fb, int x, int y, int w);
void fb_vline(fb_t *fb, int x, int y, int h);
/* 3x5 font: digits, A-Z (lowercase is folded), space and a few symbols.
 * Returns the x after the last glyph. */
int  fb_text(fb_t *fb, int x, int y, const char *s);
int  fb_text_ex(fb_t *fb, int x, int y, const char *s, bool on);
int  fb_text_width(const char *s);
void fb_text_center(fb_t *fb, int y, const char *s);
int  fb_uint(fb_t *fb, int x, int y, uint32_t v);
void fb_clear_rect(fb_t *fb, int x, int y, int w, int h);

/* Prints the framebuffer as ASCII art (2x2 pixels per character). */
void fb_dump(const fb_t *fb);

#endif
