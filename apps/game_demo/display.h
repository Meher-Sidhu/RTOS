#ifndef GAME_DISPLAY_H
#define GAME_DISPLAY_H

#include <stdbool.h>
#include <stdint.h>

// Physical panel, landscape
#define SCREEN_W 160
#define SCREEN_H 128

// The classic 128x64 canvas the original games were drawn for
#define FB_W 128
#define FB_H 64

// 2 bits per pixel, row-major; each value picks one of four palette colours.
// Drawing goes through a view: coordinates are relative to (ox, oy) and clip to w x h.
typedef struct {
    uint8_t px[SCREEN_W * SCREEN_H / 4];
    uint16_t pal[4];   // RGB565
    int16_t ox, oy, w, h;
    uint8_t pen;       // colour used for "on" pixels, 1..3
} fb_t;

#define RGB565(r, g, b) (uint16_t)((((r) & 0xf8) << 8) | (((g) & 0xfc) << 3) | ((b) >> 3))

void display_init(void);
// Sends only the rows that changed since the last flush
void display_flush(const fb_t *fb);

// Clears the whole screen and resets the view to full screen, pen 1
void fb_clear(fb_t *fb);
void fb_view(fb_t *fb, int x, int y, int w, int h);
void fb_view_full(fb_t *fb);
void fb_pen(fb_t *fb, uint8_t c);
void fb_palette(fb_t *fb, uint16_t c0, uint16_t c1, uint16_t c2, uint16_t c3);

// on = current pen, off = colour 0
void fb_pixel(fb_t *fb, int x, int y, bool on);
bool fb_get(const fb_t *fb, int x, int y);
uint8_t fb_get_color(const fb_t *fb, int x, int y);
void fb_rect(fb_t *fb, int x, int y, int w, int h, bool fill);
void fb_hline(fb_t *fb, int x, int y, int w);
void fb_vline(fb_t *fb, int x, int y, int h);
// 3x5 font, 4 px advance; returns the x after the last glyph
int  fb_text(fb_t *fb, int x, int y, const char *s);
int  fb_text_ex(fb_t *fb, int x, int y, const char *s, bool on);
// Font scaled up by an integer factor
int  fb_text_big(fb_t *fb, int x, int y, const char *s, int scale, bool on);
int  fb_text_width(const char *s);
void fb_text_center(fb_t *fb, int y, const char *s);
void fb_text_center_big(fb_t *fb, int y, const char *s, int scale);
int  fb_uint(fb_t *fb, int x, int y, uint32_t v);
void fb_clear_rect(fb_t *fb, int x, int y, int w, int h);

void fb_dump(const fb_t *fb);

#endif
