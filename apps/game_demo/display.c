#include "display.h"

#include <string.h>
#include "board.h"
#include "io.h"
#include "hardware/gpio.h"
#include "hardware/spi.h"
#include "pico/stdlib.h"

#define ROW_BYTES (SCREEN_W / 4)

// ---- ST7735 driver ----

static void lcd_write(bool data, const uint8_t *b, size_t n)
{
    gpio_put(PIN_LCD_DC, data);
    gpio_put(PIN_LCD_CS, 0);
    spi_write_blocking(LCD_SPI, b, n);
    gpio_put(PIN_LCD_CS, 1);
}

static void lcd_cmd(uint8_t cmd, const uint8_t *args, size_t n)
{
    lcd_write(false, &cmd, 1);
    if (n) {
        lcd_write(true, args, n);
    }
}

#define MADCTL_MY  0x80
#define MADCTL_MX  0x40
#define MADCTL_MV  0x20
#define MADCTL_BGR 0x08

void display_init(void)
{
    spi_init(LCD_SPI, LCD_SPI_HZ);
    gpio_set_function(PIN_LCD_SCK, GPIO_FUNC_SPI);
    gpio_set_function(PIN_LCD_MOSI, GPIO_FUNC_SPI);

    const uint8_t outs[] = { PIN_LCD_CS, PIN_LCD_DC, PIN_LCD_RST };
    for (unsigned i = 0; i < sizeof outs; i++) {
        gpio_init(outs[i]);
        gpio_set_dir(outs[i], GPIO_OUT);
        gpio_put(outs[i], 1);
    }

    // Runs before os_start(), so sleeping is fine
    gpio_put(PIN_LCD_RST, 0);
    sleep_ms(10);
    gpio_put(PIN_LCD_RST, 1);
    sleep_ms(120);

    lcd_cmd(0x01, NULL, 0);   // software reset
    sleep_ms(150);
    lcd_cmd(0x11, NULL, 0);   // sleep out
    sleep_ms(120);

    static const uint8_t frm[] = { 0x01, 0x2C, 0x2D, 0x01, 0x2C, 0x2D };
    lcd_cmd(0xB1, frm, 3);    // frame rate, normal mode
    lcd_cmd(0xB2, frm, 3);    // idle mode
    lcd_cmd(0xB3, frm, 6);    // partial mode
    static const uint8_t inv[] = { 0x07 };
    lcd_cmd(0xB4, inv, 1);    // no column inversion
    static const uint8_t p1[] = { 0xA2, 0x02, 0x84 }, p2[] = { 0xC5 }, p3[] = { 0x0A, 0x00 },
                         p4[] = { 0x8A, 0x2A }, p5[] = { 0x8A, 0xEE }, vm[] = { 0x0E };
    lcd_cmd(0xC0, p1, 3);
    lcd_cmd(0xC1, p2, 1);
    lcd_cmd(0xC2, p3, 2);
    lcd_cmd(0xC3, p4, 2);
    lcd_cmd(0xC4, p5, 2);
    lcd_cmd(0xC5, vm, 1);
    lcd_cmd(0x20, NULL, 0);   // inversion off

    uint8_t madctl = LCD_ROTATE_180 ? (MADCTL_MX | MADCTL_MV) : (MADCTL_MY | MADCTL_MV);
    if (LCD_BGR) {
        madctl |= MADCTL_BGR;
    }
    lcd_cmd(0x36, &madctl, 1);
    static const uint8_t colmod[] = { 0x05 };  // 16-bit colour
    lcd_cmd(0x3A, colmod, 1);

    static const uint8_t gp[] = { 0x02, 0x1c, 0x07, 0x12, 0x37, 0x32, 0x29, 0x2d,
                                  0x29, 0x25, 0x2B, 0x39, 0x00, 0x01, 0x03, 0x10 };
    static const uint8_t gn[] = { 0x03, 0x1d, 0x07, 0x06, 0x2E, 0x2C, 0x29, 0x2D,
                                  0x2E, 0x2E, 0x37, 0x3F, 0x00, 0x00, 0x02, 0x10 };
    lcd_cmd(0xE0, gp, sizeof gp);
    lcd_cmd(0xE1, gn, sizeof gn);
    lcd_cmd(0x13, NULL, 0);   // normal display on
    sleep_ms(10);
    lcd_cmd(0x29, NULL, 0);   // display on
    sleep_ms(100);
}

static void lcd_window(int y0, int y1)
{
    uint8_t ca[4] = { 0, LCD_X_OFFSET, 0, (uint8_t)(LCD_X_OFFSET + SCREEN_W - 1) };
    uint8_t ra[4] = { 0, (uint8_t)(LCD_Y_OFFSET + y0), 0, (uint8_t)(LCD_Y_OFFSET + y1) };
    lcd_cmd(0x2A, ca, 4);
    lcd_cmd(0x2B, ra, 4);
    lcd_cmd(0x2C, NULL, 0);
}

// What the panel shows; only the render task flushes
static uint8_t shown[SCREEN_W * SCREEN_H / 4];
static bool shown_valid;

static void send_rows(const fb_t *fb, int y0, int y1)
{
    static uint8_t line[SCREEN_W * 2];
    uint8_t lut[4][2];
    for (int c = 0; c < 4; c++) {
        lut[c][0] = (uint8_t)(fb->pal[c] >> 8);
        lut[c][1] = (uint8_t)fb->pal[c];
    }
    lcd_window(y0, y1);
    gpio_put(PIN_LCD_DC, 1);
    gpio_put(PIN_LCD_CS, 0);
    for (int y = y0; y <= y1; y++) {
        const uint8_t *src = &fb->px[y * ROW_BYTES];
        uint8_t *o = line;
        for (int i = 0; i < ROW_BYTES; i++) {
            uint8_t b = src[i];
            for (int k = 0; k < 4; k++, b >>= 2) {
                *o++ = lut[b & 3][0];
                *o++ = lut[b & 3][1];
            }
        }
        spi_write_blocking(LCD_SPI, line, sizeof line);
    }
    gpio_put(PIN_LCD_CS, 1);
}

void display_flush(const fb_t *fb)
{
    static uint16_t last_pal[4];
    if (memcmp(last_pal, fb->pal, sizeof last_pal) != 0) {
        memcpy(last_pal, fb->pal, sizeof last_pal);
        shown_valid = false;
    }
    int y = 0;
    while (y < SCREEN_H) {
        if (shown_valid && memcmp(&shown[y * ROW_BYTES], &fb->px[y * ROW_BYTES], ROW_BYTES) == 0) {
            y++;
            continue;
        }
        int y0 = y;
        while (y < SCREEN_H &&
               (!shown_valid || memcmp(&shown[y * ROW_BYTES], &fb->px[y * ROW_BYTES], ROW_BYTES) != 0)) {
            y++;
        }
        send_rows(fb, y0, y - 1);
    }
    memcpy(shown, fb->px, sizeof shown);
    shown_valid = true;
}

// ---- drawing ----

void fb_view(fb_t *fb, int x, int y, int w, int h)
{
    fb->ox = (int16_t)x;
    fb->oy = (int16_t)y;
    fb->w = (int16_t)w;
    fb->h = (int16_t)h;
}

void fb_view_full(fb_t *fb)
{
    fb_view(fb, 0, 0, SCREEN_W, SCREEN_H);
}

void fb_pen(fb_t *fb, uint8_t c)
{
    fb->pen = c & 3;
}

void fb_palette(fb_t *fb, uint16_t c0, uint16_t c1, uint16_t c2, uint16_t c3)
{
    fb->pal[0] = c0;
    fb->pal[1] = c1;
    fb->pal[2] = c2;
    fb->pal[3] = c3;
}

void fb_clear(fb_t *fb)
{
    memset(fb->px, 0, sizeof fb->px);
    fb_view_full(fb);
    fb->pen = 1;
}

static inline void put(fb_t *fb, int x, int y, uint8_t c)
{
    uint8_t *b = &fb->px[y * ROW_BYTES + (x >> 2)];
    unsigned sh = (unsigned)(x & 3) * 2;
    *b = (uint8_t)((*b & ~(3u << sh)) | ((unsigned)c << sh));
}

void fb_pixel(fb_t *fb, int x, int y, bool on)
{
    if ((unsigned)x >= (unsigned)fb->w || (unsigned)y >= (unsigned)fb->h) {
        return;
    }
    x += fb->ox;
    y += fb->oy;
    if ((unsigned)x >= SCREEN_W || (unsigned)y >= SCREEN_H) {
        return;
    }
    put(fb, x, y, on ? fb->pen : 0);
}

uint8_t fb_get_color(const fb_t *fb, int x, int y)
{
    if ((unsigned)x >= (unsigned)fb->w || (unsigned)y >= (unsigned)fb->h) {
        return 0;
    }
    x += fb->ox;
    y += fb->oy;
    if ((unsigned)x >= SCREEN_W || (unsigned)y >= SCREEN_H) {
        return 0;
    }
    return (fb->px[y * ROW_BYTES + (x >> 2)] >> ((x & 3) * 2)) & 3;
}

bool fb_get(const fb_t *fb, int x, int y)
{
    return fb_get_color(fb, x, y) != 0;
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

// Glyph: 5 rows of 3 bits, MSB first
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

int fb_text_big(fb_t *fb, int x, int y, const char *s, int scale, bool on)
{
    for (; *s; s++, x += 4 * scale) {
        uint16_t g = glyph(*s);
        for (int row = 0; row < 5; row++) {
            for (int col = 0; col < 3; col++) {
                if (!(g & (1u << (14 - row * 3 - col)))) {
                    continue;
                }
                for (int j = 0; j < scale; j++) {
                    for (int i = 0; i < scale; i++) {
                        fb_pixel(fb, x + col * scale + i, y + row * scale + j, on);
                    }
                }
            }
        }
    }
    return x;
}

int fb_text_ex(fb_t *fb, int x, int y, const char *s, bool on)
{
    return fb_text_big(fb, x, y, s, 1, on);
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
    fb_text(fb, (fb->w - fb_text_width(s)) / 2, y, s);
}

void fb_text_center_big(fb_t *fb, int y, const char *s, int scale)
{
    fb_text_big(fb, (fb->w - fb_text_width(s) * scale) / 2, y, s, scale, true);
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

// Whole screen at half resolution; colours 2 and 3 show as '#'
void fb_dump(const fb_t *fb)
{
    static const char shade[] = " .':";
    char line[SCREEN_W / 2 + 3];
    line[0] = '|';
    line[SCREEN_W / 2 + 1] = '|';
    line[SCREEN_W / 2 + 2] = '\0';
    for (int y = 0; y < SCREEN_H; y += 2) {
        for (int x = 0; x < SCREEN_W; x += 2) {
            uint8_t c[4];
            for (int k = 0; k < 4; k++) {
                int px = x + (k & 1), py = y + (k >> 1);
                c[k] = (fb->px[py * ROW_BYTES + (px >> 2)] >> ((px & 3) * 2)) & 3;
            }
            int top = c[0] || c[1], bot = c[2] || c[3];
            bool hi = c[0] > 1 || c[1] > 1 || c[2] > 1 || c[3] > 1;
            line[1 + x / 2] = hi ? '#' : shade[(top && bot) ? 3 : top ? 2 : bot ? 1 : 0];
        }
        os_printf("%s\n", line);
    }
}
