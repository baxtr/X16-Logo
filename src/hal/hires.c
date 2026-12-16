/* hires.c — the 640x480 4-colour mode, GFX_HIRES (Step 8d; hal.h).
 *
 * Shared by both platforms: it draws through hires_io.h (VRAM as a byte
 * stream, the palette), so the host and the X16 make the same bytes and
 * the tests' screen checksums compare them. X16: code bank BANK_HIRES
 * (15), reached through the resident stubs in x16/gfx.c (each gfx_*
 * routine there looks at the mode and calls these in GFX_HIRES).
 *
 * Pixels are 2 bits, four to a byte, the leftmost in bits 7-6; a row is
 * 160 bytes. The four colours are palette entries 240-243 (the layer's
 * palette offset 15): pixel value v shows entry 240 + v.
 *
 * Colour: a pen colour c becomes a 4x4 pattern, one byte per row (four
 * pixels: the pattern repeats every 4 pixels, so a row of it is exactly
 * one VRAM byte, and spans write whole bytes). 240-243 are solid. Any
 * other colour is matched against every mix of two of the four, in
 * sixteenths (t of colour j, 16 - t of colour i), and drawn as the best
 * mix with an ordered (Bayer) pattern: pixel (x, y) is j where
 * BAYER[y][x] < t. With dithering off only the plain four are tried.
 * The pattern is worked out when the pen colour changes (cached).
 */
#if defined(HAL_X16)
#pragma clang section text = ".bank15.text" rodata = ".bank15.rodata"
#endif

#include "hal/hal.h"
#include "hal/hires.h"
#include "hal/hires_io.h"

#define ROW_BYTES 160u   /* 640 pixels / 4 */

/* the chosen four (palette entries), dithering, and what 240-243 held
   before GFX_HIRES took them */
static uint8_t chosen[4] = {0, 1, 2, 3};
static bool dither_on = true;
static bool hires_on;
static uint16_t saved[4];

/* the pattern for pen colour `cached` (-1: none yet) */
static int16_t cached = -1;
static uint8_t pat[4];      /* one byte per row y & 3 */
static uint8_t pat_used;    /* bit v: the pattern has pixels of value v */

static const uint8_t BAYER[4][4] = {
    {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5},
};

/* palette entry c's colour as it was before GFX_HIRES (240-243 are the
   four while it's on) */
static uint16_t rgb_of(uint8_t c)
{
    if (hires_on && c >= 240 && c < 244)
        return saved[c - 240];
    return pal_get(c);
}

/* how far a mix (in sixteenths) is from the target (in sixteenths):
   squared, weighted for the eye (green most, blue least) */
static uint32_t dist(int16_t dr, int16_t dg, int16_t db)
{
    /* squares in 32 bits: up to 240 * 240, past a 16-bit int (the
       6502's int is 16 bits, the host's 32: they must agree) */
    return 3u * (uint32_t)((int32_t)dr * dr) + 4u * (uint32_t)((int32_t)dg * dg) +
           2u * (uint32_t)((int32_t)db * db);
}

static void make_pattern(uint8_t c)
{
    uint8_t lo = 0, hi = 0, t = 0;
    if (c >= 240 && c < 244) {
        lo = hi = (uint8_t)(c - 240);   /* one of the four: solid */
    } else {
        uint16_t want = rgb_of(c);
        int16_t wr = (int16_t)((want >> 8) & 15) * 16, wg = (int16_t)((want >> 4) & 15) * 16,
                wb = (int16_t)(want & 15) * 16;
        uint16_t four[4];
        for (uint8_t i = 0; i < 4; ++i)
            four[i] = pal_get((uint8_t)(240 + i));
        uint32_t best = 0xFFFFFFFFu;
        for (uint8_t i = 0; i < 4; ++i)
            for (uint8_t j = i; j < 4; ++j)
                for (uint8_t k = 0; k <= 16; ++k) {
                    if (!dither_on && (j != i || k))
                        break;
                    int16_t r = (int16_t)(((four[i] >> 8) & 15) * (16 - k) + ((four[j] >> 8) & 15) * k);
                    int16_t g = (int16_t)(((four[i] >> 4) & 15) * (16 - k) + ((four[j] >> 4) & 15) * k);
                    int16_t b = (int16_t)((four[i] & 15) * (16 - k) + (four[j] & 15) * k);
                    uint32_t d = dist((int16_t)(r - wr), (int16_t)(g - wg), (int16_t)(b - wb));
                    if (d < best) {
                        best = d;
                        lo = i;
                        hi = j;
                        t = k;
                    }
                }
    }
    pat_used = 0;
    for (uint8_t y = 0; y < 4; ++y) {
        uint8_t row = 0;
        for (uint8_t x = 0; x < 4; ++x) {
            uint8_t v = BAYER[y][x] < t ? hi : lo;
            pat_used |= (uint8_t)(1 << v);
            row = (uint8_t)(row << 2 | v);
        }
        pat[y] = row;
    }
    cached = c;
}

static void pattern(uint8_t c)
{
    if (cached != c)
        make_pattern(c);
}

static uint32_t byte_at(int16_t x, int16_t y)
{
    return (uint32_t)(uint16_t)y * ROW_BYTES + ((uint16_t)x >> 2);
}

static uint8_t shift_of(int16_t x) { return (uint8_t)((3 - (x & 3)) * 2); }

/* set pixel x, y (on the screen) to its value in pattern row byte p */
static void put_from(int16_t x, int16_t y, uint8_t p)
{
    uint8_t s = shift_of(x);
    vr_seek(byte_at(x, y), VR_STAY);
    uint8_t b = vr_get();
    vr_put((uint8_t)((b & ~(3u << s)) | (p & (3u << s))));
}

static bool on_screen(int16_t x, int16_t y)
{
    return (uint16_t)x < GFX_HIRES_WIDTH && (uint16_t)y < GFX_HIRES_HEIGHT;
}

/* ---- the drawing routines (hal.h gfx_*, in GFX_HIRES) ------------------ */

HIRES_ENTRY void hires_clear(uint8_t c)
{
    pattern(c);
    vr_seek(0, VR_NEXT);
    for (uint16_t y = 0; y < GFX_HIRES_HEIGHT; ++y) {
        uint8_t p = pat[y & 3];
        for (uint8_t i = 0; i < ROW_BYTES; ++i)
            vr_put(p);
    }
}

HIRES_ENTRY void hires_plot(int16_t x, int16_t y, uint8_t c)
{
    if (!on_screen(x, y))
        return;
    pattern(c);
    put_from(x, y, pat[y & 3]);
}

/* the same Bresenham walk as lo-res (gfx.c m0_line) */
HIRES_ENTRY void hires_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t c)
{
    int16_t dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int16_t dy = y1 > y0 ? y0 - y1 : y1 - y0;   /* negative */
    int8_t sx = x0 < x1 ? 1 : -1;
    int8_t sy = y0 < y1 ? 1 : -1;
    int16_t err = dx + dy;
    pattern(c);
    for (;;) {
        if (on_screen(x0, y0))
            put_from(x0, y0, pat[y0 & 3]);
        if (x0 == x1 && y0 == y1)
            break;
        int16_t e2 = err * 2;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

/* the pixel's colour: 240-243 (one of the four); 0 off the screen */
HIRES_ENTRY uint8_t hires_read(int16_t x, int16_t y)
{
    if (!on_screen(x, y))
        return 0;
    vr_seek(byte_at(x, y), VR_STAY);
    return (uint8_t)(240 + ((vr_get() >> shift_of(x)) & 3));
}

HIRES_ENTRY void hires_span(int16_t x0, int16_t x1, int16_t y, uint8_t c)
{
    if ((uint16_t)y >= GFX_HIRES_HEIGHT || x1 < 0 || x0 >= GFX_HIRES_WIDTH)
        return;
    if (x0 < 0)
        x0 = 0;
    if (x1 >= GFX_HIRES_WIDTH)
        x1 = GFX_HIRES_WIDTH - 1;
    pattern(c);
    uint8_t p = pat[y & 3];
    while (x0 <= x1 && (x0 & 3))   /* up to a byte boundary */
        put_from(x0++, y, p);
    if (x1 - x0 >= 3) {            /* whole bytes */
        uint16_t n = (uint16_t)(x1 - x0 + 1) >> 2;
        vr_seek(byte_at(x0, y), VR_NEXT);
        for (uint16_t i = 0; i < n; ++i)
            vr_put(p);
        x0 += (int16_t)(n * 4);
    }
    while (x0 <= x1)
        put_from(x0++, y, p);
}

/* as gfx_scan: c is a colour as hires_read gives it (240-243) */
HIRES_ENTRY uint16_t hires_scan(int16_t x, int16_t end, int16_t y, uint8_t c, bool want)
{
    int8_t step = end >= x ? 1 : -1;
    uint8_t v = (uint8_t)(c - 240);   /* anything else matches nothing */
    uint16_t n = 0;
    uint16_t at = 0xFFFF;             /* the byte read last */
    uint8_t b = 0;
    for (;;) {
        uint16_t i = (uint16_t)x >> 2;
        if (i != at) {
            vr_seek(byte_at(x, y), VR_STAY);
            b = vr_get();
            at = i;
        }
        if ((((b >> shift_of(x)) & 3) == v) == want)
            return n;
        ++n;
        if (x == end)
            return n;
        x += step;
    }
}

HIRES_ENTRY bool hires_leaves(uint8_t c, uint8_t old)
{
    pattern(c);
    return old >= 240 && old < 244 && (pat_used >> (old - 240)) & 1;
}

HIRES_ENTRY bool hires_solid(uint8_t c)
{
    pattern(c);
    return !(pat_used & (pat_used - 1));   /* one bit: one colour */
}

/* ---- colours ------------------------------------------------------------ */

/* 240-243 become the chosen colours */
static void load_four(void)
{
    for (uint8_t i = 0; i < 4; ++i)
        pal_set((uint8_t)(240 + i), rgb_of(chosen[i]));
    cached = -1;
}

/* GFX_HIRES starts (hires_on) or ends: take 240-243 / put them back */
HIRES_ENTRY void hires_begin(bool on)
{
    if (on == hires_on)
        return;
    if (on) {
        for (uint8_t i = 0; i < 4; ++i)
            saved[i] = pal_get((uint8_t)(240 + i));
        hires_on = true;
        load_four();
    } else {
        for (uint8_t i = 0; i < 4; ++i)
            pal_set((uint8_t)(240 + i), saved[i]);
        hires_on = false;
        cached = -1;
    }
}

HIRES_ENTRY void hires_colors(const uint8_t c[4])
{
    for (uint8_t i = 0; i < 4; ++i)
        chosen[i] = c[i];
    if (hires_on)
        load_four();
}

HIRES_ENTRY void hires_dither(bool on)
{
    dither_on = on;
    cached = -1;
}
