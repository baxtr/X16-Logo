/* gfx.c — VERA bitmap drawing and the turtle sprite (X16).
 *
 * GFX_LORES: 320x240x8 bitmap on layer 0. Per-pixel writes and software
 * Bresenham (the same walk as the host build, so screen checksums match).
 * GFX_HIRES (640x480x2) is hal/hires.c, shared with the host; the
 * display set-up for both is x16/screen.c.
 */
#include "core/bank.h"
#include "hal/hal.h"
#include "services/motion.h"
#include "hal/hires.h"
#include "vera.h"

/* Plotting and lines, of both modes, run from code bank 15 with the
   640x480 mode (hal/hires.c); gfx_plot and gfx_line are resident stubs
   that map it, so anyone may call them (the turtle in bank 4 does most;
   the turtle's bank is full). Read, span, scan and FILL's helpers are
   in bank 13 with FILL, and look at the mode first (hal.h), going on to
   bank 15 through the stubs below in hi-res. Clearing stays resident
   (hal_init clears the screen before the code banks are loaded). */
#if defined(LOGO_SELFTEST)   /* SELFTEST.PRG has no code banks */
#define LINE_BANK
#define GRAPHICS2_BANK
#else
#define LINE_BANK __attribute__((section(".bank15.text"), noinline))
#define GRAPHICS2_BANK __attribute__((section(".bank13.text"), noinline))
#endif

uint8_t gfx_m;   /* GFX_LORES / GFX_HIRES */

static inline uint32_t pixel_addr(uint16_t x, uint8_t y)
{
    /* y*320 = y*256 + y*64 */
    return VRAM_BITMAP + ((uint32_t)y << 8) + ((uint16_t)y << 6) + x;
}

#if !defined(LOGO_SELFTEST)   /* SELFTEST.PRG: lo-res only */
/* The 640x480 mode's routines are called from banks 4 and 13, so these
   resident stubs map bank 15 and put the caller's bank back (core/bank.h
   rule 3). */
#define HIRES_BANK 15   /* BANK_HIRES (core/bank.h) */
#define HI_IN  bank_enter(HIRES_BANK)
#define HI_OUT bank_leave()
static __attribute__((noinline)) void hi_clear(uint8_t c) { HI_IN; hires_clear(c); HI_OUT; }
static __attribute__((noinline)) uint8_t hi_read(int16_t x, int16_t y)
{
    HI_IN; uint8_t r = hires_read(x, y); HI_OUT; return r;
}
static __attribute__((noinline)) void hi_span(int16_t x0, int16_t x1, int16_t y, uint8_t c)
{
    HI_IN; hires_span(x0, x1, y, c); HI_OUT;
}
static __attribute__((noinline)) uint16_t hi_scan(int16_t x, int16_t end, int16_t y, uint8_t c, bool want)
{
    HI_IN; uint16_t r = hires_scan(x, end, y, c, want); HI_OUT; return r;
}
static __attribute__((noinline)) bool hi_leaves(uint8_t c, uint8_t old)
{
    HI_IN; bool r = hires_leaves(c, old); HI_OUT; return r;
}
static __attribute__((noinline)) bool hi_solid(uint8_t c) { HI_IN; bool r = hires_solid(c); HI_OUT; return r; }

void gfx_set_mode_x16(uint8_t m);   /* screen.c, bank 15 */
__attribute__((noinline)) void gfx_set_mode(uint8_t m) { HI_IN; gfx_set_mode_x16(m); HI_OUT; }
__attribute__((noinline)) void gfx_hires_colors(const uint8_t c[4]) { HI_IN; hires_colors(c); HI_OUT; }
__attribute__((noinline)) void gfx_dither(bool on) { HI_IN; hires_dither(on); HI_OUT; }
#endif

void gfx_clear(uint8_t color)
{
#if !defined(LOGO_SELFTEST)
    if (gfx_m) {
        hi_clear(color);
        return;
    }
#endif
    vera_addr0(VRAM_BITMAP, VERA_INC_1);
    /* 320*240 = 76800 = 300 * 256 */
    for (uint16_t row = 0; row < 300; ++row) {
        uint8_t i = 0;
        do {
            VERA.data0 = color;
        } while (++i);
    }
}

/* a lo-res pixel (the mode already looked at); inline: it is the line
   loop's inner step */
static inline __attribute__((always_inline)) void lo_plot(int16_t x, int16_t y, uint8_t color)
{
    if ((uint16_t)x >= GFX_WIDTH || (uint16_t)y >= GFX_HEIGHT)
        return;
    vera_addr0(pixel_addr((uint16_t)x, (uint8_t)y), VERA_INC_0);
    VERA.data0 = color;
}

static LINE_BANK void any_plot(int16_t x, int16_t y, uint8_t color)
{
#if !defined(LOGO_SELFTEST)
    if (gfx_m) {
        hires_plot(x, y, color);
        return;
    }
#endif
    lo_plot(x, y, color);
}

static LINE_BANK void any_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t color)
{
#if !defined(LOGO_SELFTEST)
    if (gfx_m) {
        hires_line(x0, y0, x1, y1, color);
        return;
    }
#endif
    int16_t dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int16_t dy = y1 > y0 ? y0 - y1 : y1 - y0;   /* negative */
    int8_t sx = x0 < x1 ? 1 : -1;
    int8_t sy = y0 < y1 ? 1 : -1;
    int16_t err = dx + dy;

    for (;;) {
        lo_plot(x0, y0, color);
        if (x0 == x1 && y0 == y1)
            break;
        int16_t e2 = err * 2;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

#if defined(LOGO_SELFTEST)
void gfx_plot(int16_t x, int16_t y, uint8_t color) { any_plot(x, y, color); }
void gfx_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t color)
{
    any_line(x0, y0, x1, y1, color);
}
#else
__attribute__((noinline)) void gfx_plot(int16_t x, int16_t y, uint8_t color)
{
    HI_IN; any_plot(x, y, color); HI_OUT;
}
__attribute__((noinline)) void gfx_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t color)
{
    HI_IN; any_line(x0, y0, x1, y1, color); HI_OUT;
}
#endif

#if !defined(LOGO_SELFTEST)   /* FILL's: not in SELFTEST.PRG */
GRAPHICS2_BANK void gfx_span(int16_t x0, int16_t x1, int16_t y, uint8_t color)
{
    if (gfx_m) {
        hi_span(x0, x1, y, color);
        return;
    }
    if ((uint16_t)y >= GFX_HEIGHT || x1 < 0 || x0 >= GFX_WIDTH)
        return;
    if (x0 < 0)
        x0 = 0;
    if (x1 >= GFX_WIDTH)
        x1 = GFX_WIDTH - 1;
    vera_addr0(pixel_addr((uint16_t)x0, (uint8_t)y), VERA_INC_1);
    for (int16_t x = x0; x <= x1; ++x)
        VERA.data0 = color;
}

GRAPHICS2_BANK uint16_t gfx_scan(int16_t x, int16_t end, int16_t y, uint8_t color, bool want)
{
    if (gfx_m)
        return hi_scan(x, end, y, color, want);
    bool right = end >= x;
    uint16_t n = (uint16_t)(right ? end - x : x - end) + 1;   /* pixels to look at */
    vera_addr0(pixel_addr((uint16_t)x, (uint8_t)y), right ? VERA_INC_1 : VERA_DEC_1);
    uint16_t i = 0;
    while (i < n && (VERA.data0 == color) != want)   /* each read steps */
        ++i;
    return i;
}

/* only FILL (prims/fill.c, bank 13) and PIXEL (through far.c) read
   pixels, so this lives there */
GRAPHICS2_BANK uint8_t gfx_read(int16_t x, int16_t y)
{
    if (gfx_m)
        return hi_read(x, y);
    if ((uint16_t)x >= GFX_WIDTH || (uint16_t)y >= GFX_HEIGHT)
        return 0;
    vera_addr0(pixel_addr((uint16_t)x, (uint8_t)y), VERA_INC_0);
    return VERA.data0;
}

GRAPHICS2_BANK bool gfx_leaves(uint8_t color, uint8_t old)
{
    return gfx_m ? hi_leaves(color, old) : color == old;
}

GRAPHICS2_BANK bool gfx_solid(uint8_t color) { return gfx_m ? hi_solid(color) : true; }
#endif

uint32_t gfx_checksum(void)
{
    uint16_t s1 = 0, s2 = 0;
    vera_addr0(VRAM_BITMAP, VERA_INC_1);
    for (uint16_t row = 0; row < 300; ++row) {   /* 76800 = 300 * 256 */
        uint8_t i = 0;
        do {
            s1 += VERA.data0;
            s2 += s1;
        } while (++i);
    }
    return ((uint32_t)s2 << 16) | s1;
}

/* ---- turtle sprite --------------------------------------------------- */

#if defined(LOGO_SELFTEST)
/* SELFTEST.PRG's turtle, as it has no TURTLES.BIN (LOGO.PRG loads the
   real images, spr_load_images, before any sprite is shown, so it
   doesn't keep this): a 16x16 arrow pointing up; '#' = body colour,
   '+' = outline, '.' = clear */
static const char turtle_img[16][17] = {
    ".......++.......",
    "......+##+......",
    "......+##+......",
    ".....+####+.....",
    ".....+####+.....",
    "....+######+....",
    "....+######+....",
    "...+########+...",
    "...+########+...",
    "..+##########+..",
    "..+##########+..",
    ".+############+.",
    ".+#####++#####+.",
    "+#####+..+#####+",
    "+####+....+####+",
    "+++++......+++++",
};
#endif

static bool spr_4bpp;   /* the turtle images are loaded (else SELFTEST's arrow) */

/* Sprite images are 32-byte aligned and VERA takes their address / 32
   (12 bits), so image places are kept in those units: 16-bit sums,
   which keeps this resident code small. */
#define UNITS(a) ((uint16_t)((a) >> 5))

/* shape s's image (1..SPR_SHAPES, in two areas: vera.h), in units */
static __attribute__((noinline)) uint16_t shape_units(uint8_t s)
{
    --s;
    if (s < SHAPES_IN_A)
        return UNITS(VRAM_SHAPES_A) + s * 8u;   /* 256 bytes = 8 units */
    return UNITS(VRAM_SHAPES_B) + (uint8_t)(s - SHAPES_IN_A) * 8u;
}

/* data port 0 at row r of shape s. Shapes start on 256-byte
   boundaries, so adding the row (r * 16 < 256) never carries out of
   the low byte: the address is units << 5 in 17 bits, written as
   vera_addr0 would without 32-bit sums. */
static __attribute__((noinline)) void shape_row_addr(uint8_t s, uint8_t r)
{
    uint16_t u = shape_units(s);
    VERA.control = 0;   /* ADDRSEL = 0 */
    VERA.address = (uint16_t)(u << 5) | (uint8_t)(r << 4);
    VERA.address_hi = (uint8_t)(u >> 11) | VERA_INC_1;
}

void spr_set(uint8_t n, int16_t x, int16_t y, uint8_t k, bool visible)
{
    uint16_t img = UNITS(VRAM_TURTLE);   /* the arrow, until the images load */
    bool b8 = !spr_4bpp;
    if (k >= SPR_IMG_SHAPE) {
        img = shape_units((uint8_t)(k - SPR_IMG_SHAPE + 1));
        b8 = true;
    } else if (spr_4bpp) {
        if (k >= SPR_IMG_TRIANGLE)
            img = UNITS(VRAM_TRIANGLE) + (uint8_t)(k - SPR_IMG_TRIANGLE) * 4u;   /* 128 bytes */
        else
            img += k * 4u;
    }
    uint16_t sx = (uint16_t)(x - 8) & 0x3FF;
    uint16_t sy = (uint16_t)(y - 8) & 0x3FF;
    vera_addr0(VRAM_SPRATTR + (uint16_t)n * 8, VERA_INC_1);
    VERA.data0 = (uint8_t)img;                                 /* addr 12:5 */
    VERA.data0 = (b8 ? 0x80 : 0) | (uint8_t)(img >> 8);        /* 16:13, 8bpp flag */
    VERA.data0 = (uint8_t)sx;
    VERA.data0 = (uint8_t)(sx >> 8);
    VERA.data0 = (uint8_t)sy;
    VERA.data0 = (uint8_t)(sy >> 8);
    VERA.data0 = visible ? (2 << 2) : 0;   /* z-depth 2: between the layers */
    VERA.data0 = (1 << 6) | (1 << 4);      /* 16x16, palette offset 0 */
#if !defined(LOGO_SELFTEST)   /* (the hardware self-test has no Logo) */
    spr_note(n, x, y, visible);            /* for WHEN [touching ...] */
#endif
}

void spr_move(uint8_t n, int16_t x, int16_t y)
{
    uint16_t sx = (uint16_t)(x - 8) & 0x3FF;
    uint16_t sy = (uint16_t)(y - 8) & 0x3FF;
    vera_addr0(VRAM_SPRATTR + (uint16_t)n * 8 + 2, VERA_INC_1);
    VERA.data0 = (uint8_t)sx;
    VERA.data0 = (uint8_t)(sx >> 8);
    VERA.data0 = (uint8_t)sy;
    VERA.data0 = (uint8_t)(sy >> 8);
}

/* every turtle sprite hidden */
static void spr_hide_all(void)
{
    for (uint8_t n = 1; n <= SPR_TURTLES; ++n)
        spr_set(n, 0, 0, 0, false);
}

void spr_init_x16(void)
{
#if defined(LOGO_SELFTEST)
    vera_addr0(VRAM_TURTLE, VERA_INC_1);
    for (uint8_t r = 0; r < 16; ++r)
        for (uint8_t c = 0; c < 16; ++c) {
            char p = turtle_img[r][c];
            VERA.data0 = p == '#' ? 5 /* green */ : p == '+' ? 1 /* white */ : 0;
        }
#endif
    spr_4bpp = false;
    spr_hide_all();
    vera_sprites_enable(1);
}

/* on the way out: hidden, so they don't come back if BASIC turns the
   sprites on again (for the mouse pointer) */
void spr_shutdown_x16(void)
{
    spr_hide_all();
    vera_sprites_enable(0);
}

__attribute__((noinline))   /* switches banks: must stay resident (core/bank.h) */
void spr_load_images(uint8_t bank)
{
#if defined(LOGO_SELFTEST)
    (void)bank;
#else
    bank_enter(bank);
    /* the turtle's images, then (at i == the turtle's size) the
       triangle's, which go to their own place */
    const uint8_t *src = (const uint8_t *)0xA000;
    vera_addr0(VRAM_TURTLE, VERA_INC_1);
    for (uint16_t i = 0; i < (SPR_HEADINGS + SPR_TRI_HEADINGS) * 128u; ++i) {
        if (i == SPR_HEADINGS * 128u)
            vera_addr0(VRAM_TRIANGLE, VERA_INC_1);
        VERA.data0 = src[i];
    }
    bank_leave();
    spr_4bpp = true;
#endif
}

void spr_shape_put_row(uint8_t s, uint8_t r, const uint8_t *px)
{
    shape_row_addr(s, r);
    for (uint8_t i = 0; i < 16; ++i)
        VERA.data0 = px[i];
}

void spr_shape_get_row(uint8_t s, uint8_t r, uint8_t *px)
{
    shape_row_addr(s, r);
    for (uint8_t i = 0; i < 16; ++i)
        px[i] = VERA.data0;
}
