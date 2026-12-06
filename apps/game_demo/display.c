#include "display.h"

#include <stdio.h>
#include <string.h>
#include "board.h"
#include "io.h"
#include "hardware/gpio.h"
#include "hardware/spi.h"
#include "pico/stdlib.h"

/* ---- SSD1306 over SPI ---------------------------------------------------- */

static void lcd_cmd(const uint8_t *c, size_t n)
{
    gpio_put(PIN_LCD_DC, 0);
    gpio_put(PIN_LCD_CS, 0);
    spi_write_blocking(spi0, c, n);
    gpio_put(PIN_LCD_CS, 1);
}

void display_init(void)
{
    spi_init(spi0, LCD_SPI_HZ);
    gpio_set_function(PIN_LCD_SCK, GPIO_FUNC_SPI);
    gpio_set_function(PIN_LCD_MOSI, GPIO_FUNC_SPI);

    const uint8_t outs[] = { PIN_LCD_CS, PIN_LCD_DC, PIN_LCD_RST };
    for (unsigned i = 0; i < sizeof outs; i++) {
        gpio_init(outs[i]);
        gpio_set_dir(outs[i], GPIO_OUT);
        gpio_put(outs[i], 1);
    }

    /* Called before os_start(), so busy-waiting here is fine. */
    gpio_put(PIN_LCD_RST, 0);
    sleep_us(10);
    gpio_put(PIN_LCD_RST, 1);
    sleep_us(10);

    static const uint8_t init[] = {
        0xAE,             /* display off */
        0xD5, 0x80,       /* clock divide */
        0xA8, 0x3F,       /* multiplex 64 */
        0xD3, 0x00,       /* offset 0 */
        0x40,             /* start line 0 */
        0x8D, 0x14,       /* charge pump on */
        0x20, 0x00,       /* horizontal addressing */
        0xA1,             /* segment remap */
        0xC8,             /* COM scan descending */
        0xDA, 0x12,       /* COM pins */
        0x81, 0xCF,       /* contrast */
        0xD9, 0xF1,       /* precharge */
        0xDB, 0x40,       /* VCOMH */
        0xA4,             /* resume from RAM */
        0xA6,             /* normal (not inverted) */
        0xAF,             /* display on */
    };
    lcd_cmd(init, sizeof init);
}

void display_flush(const fb_t *fb)
{
    static const uint8_t window[] = { 0x21, 0, FB_W - 1, 0x22, 0, FB_H / 8 - 1 };
    lcd_cmd(window, sizeof window);
    gpio_put(PIN_LCD_DC, 1);
    gpio_put(PIN_LCD_CS, 0);
    spi_write_blocking(spi0, fb->px, sizeof fb->px);
    gpio_put(PIN_LCD_CS, 1);
}

/* ---- Framebuffer drawing ------------------------------------------------- */

void fb_clear(fb_t *fb)
{
    memset(fb->px, 0, sizeof fb->px);
}

void fb_pixel(fb_t *fb, int x, int y, bool on)
{
    if ((unsigned)x >= FB_W || (unsigned)y >= FB_H) {
        return;
    }
    uint8_t *b = &fb->px[(y >> 3) * FB_W + x];
    uint8_t m = (uint8_t)(1u << (y & 7));
    *b = on ? (uint8_t)(*b | m) : (uint8_t)(*b & ~m);
}

bool fb_get(const fb_t *fb, int x, int y)
{
    if ((unsigned)x >= FB_W || (unsigned)y >= FB_H) {
        return false;
    }
    return fb->px[(y >> 3) * FB_W + x] & (1u << (y & 7));
}

void fb_hline(fb_t *fb, int x, int y, int w)
{
    for (int i = 0; i < w; i++) {
        fb_pixel(fb, x + i, y, true);
    }
}

void fb_vline(fb_t *fb, int x, int y, int h)
{
    for (int i = 0; i < h; i++) {
        fb_pixel(fb, x, y + i, true);
    }
}

void fb_rect(fb_t *fb, int x, int y, int w, int h, bool fill)
{
    if (fill) {
        for (int j = 0; j < h; j++) {
            fb_hline(fb, x, y + j, w);
        }
        return;
    }
    fb_hline(fb, x, y, w);
    fb_hline(fb, x, y + h - 1, w);
    fb_vline(fb, x, y, h);
    fb_vline(fb, x + w - 1, y, h);
}

/* Each glyph is 5 rows of 3 bits, packed MSB-first into 15 bits. */
#define G(a, b, c, d, e) (uint16_t)((a << 12) | (b << 9) | (c << 6) | (d << 3) | (e))
static const uint16_t font_digits[10] = {
    G(7, 5, 5, 5, 7), G(2, 6, 2, 2, 7), G(7, 1, 7, 4, 7), G(7, 1, 3, 1, 7), G(5, 5, 7, 1, 1),
    G(7, 4, 7, 1, 7), G(7, 4, 7, 5, 7), G(7, 1, 1, 2, 2), G(7, 5, 7, 5, 7), G(7, 5, 7, 1, 7),
};
static const uint16_t font_alpha[26] = {
    G(2, 5, 7, 5, 5), G(6, 5, 6, 5, 6), G(3, 4, 4, 4, 3), G(6, 5, 5, 5, 6), G(7, 4, 6, 4, 7),
    G(7, 4, 6, 4, 4), G(3, 4, 5, 5, 3), G(5, 5, 7, 5, 5), G(7, 2, 2, 2, 7), G(1, 1, 1, 5, 2),
    G(5, 5, 6, 5, 5), G(4, 4, 4, 4, 7), G(5, 7, 7, 5, 5), G(6, 5, 5, 5, 5), G(2, 5, 5, 5, 2),
    G(6, 5, 6, 4, 4), G(2, 5, 5, 6, 3), G(6, 5, 6, 5, 5), G(3, 4, 2, 1, 6), G(7, 2, 2, 2, 2),
    G(5, 5, 5, 5, 7), G(5, 5, 5, 5, 2), G(5, 5, 7, 7, 5), G(5, 5, 2, 5, 5), G(5, 5, 2, 2, 2),
    G(7, 1, 2, 4, 7),
};
static uint16_t glyph(char c)
{
    if (c >= '0' && c <= '9') return font_digits[c - '0'];
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c >= 'A' && c <= 'Z') return font_alpha[c - 'A'];
    switch (c) {
    case ':': return G(0, 2, 0, 2, 0);
    case '-': return G(0, 0, 7, 0, 0);
    case '.': return G(0, 0, 0, 0, 2);
    case '!': return G(2, 2, 2, 0, 2);
    case '>': return G(4, 2, 1, 2, 4);
    case '<': return G(1, 2, 4, 2, 1);
    case '/': return G(1, 1, 2, 4, 4);
    case '+': return G(0, 2, 7, 2, 0);
    case '?': return G(7, 1, 3, 0, 2);
    default:  return 0;
    }
}
#undef G

int fb_text_ex(fb_t *fb, int x, int y, const char *s, bool on)
{
    for (; *s; s++, x += 4) {
        uint16_t g = glyph(*s);
        for (int row = 0; row < 5; row++) {
            for (int col = 0; col < 3; col++) {
                if (g & (1u << (14 - row * 3 - col))) {
                    fb_pixel(fb, x + col, y + row, on);
                }
            }
        }
    }
    return x;
}

int fb_text(fb_t *fb, int x, int y, const char *s)
{
    return fb_text_ex(fb, x, y, s, true);
}

int fb_text_width(const char *s)
{
    int n = (int)strlen(s);
    return n ? n * 4 - 1 : 0;
}

void fb_text_center(fb_t *fb, int y, const char *s)
{
    fb_text(fb, (FB_W - fb_text_width(s)) / 2, y, s);
}

void fb_clear_rect(fb_t *fb, int x, int y, int w, int h)
{
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            fb_pixel(fb, x + i, y + j, false);
        }
    }
}

int fb_uint(fb_t *fb, int x, int y, uint32_t v)
{
    char buf[11];
    int i = sizeof buf - 1;
    buf[i] = '\0';
    do {
        buf[--i] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    return fb_text(fb, x, y, &buf[i]);
}

void fb_dump(const fb_t *fb)
{
    static const char shade[] = " .':";
    char line[FB_W / 2 + 3];
    line[0] = '|';
    line[FB_W / 2 + 1] = '|';
    line[FB_W / 2 + 2] = '\0';
    for (int y = 0; y < FB_H; y += 2) {
        for (int x = 0; x < FB_W; x += 2) {
            int top = fb_get(fb, x, y) + fb_get(fb, x + 1, y);
            int bot = fb_get(fb, x, y + 1) + fb_get(fb, x + 1, y + 1);
            int idx = (top && bot) ? 3 : top ? 2 : bot ? 1 : 0;
            line[1 + x / 2] = shade[idx];
        }
        os_printf("%s\n", line);
    }
}
