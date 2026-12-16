/* gfx.c — VERA bitmap drawing and the turtle sprite (X16).
 *
 * Mode 0: 320x240x8 bitmap on layer 0. Per-pixel writes and software
 * Bresenham (the same walk as the host build, so screen checksums match).
 */
#include "hal/hal.h"
#include "vera.h"

/* Plotting and lines run from the turtle's code bank 4: only the turtle
   (services/turtle.c, bank 4) calls them, through gfx_mode, so they
   needn't take low RAM. Clearing stays resident (hal_init clears the
   screen before the code banks are loaded). They only touch VERA. */
#if defined(LOGO_SELFTEST)   /* SELFTEST.PRG has no code banks */
#define TURTLE_BANK
#else
#define TURTLE_BANK __attribute__((section(".bank4.text"), noinline))
#endif

static inline uint32_t pixel_addr(uint16_t x, uint8_t y)
{
    /* y*320 = y*256 + y*64 */
    return VRAM_BITMAP + ((uint32_t)y << 8) + ((uint16_t)y << 6) + x;
}

static void m0_clear(uint8_t color)
{
    vera_addr0(VRAM_BITMAP, VERA_INC_1);
    /* 320*240 = 76800 = 300 * 256 */
    for (uint16_t row = 0; row < 300; ++row) {
        uint8_t i = 0;
        do {
            VERA.data0 = color;
        } while (++i);
    }
}

static TURTLE_BANK void m0_plot(int16_t x, int16_t y, uint8_t color)
{
    if ((uint16_t)x >= GFX_WIDTH || (uint16_t)y >= GFX_HEIGHT)
        return;
    vera_addr0(pixel_addr((uint16_t)x, (uint8_t)y), VERA_INC_0);
    VERA.data0 = color;
}

static TURTLE_BANK void m0_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t color)
{
    int16_t dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int16_t dy = y1 > y0 ? y0 - y1 : y1 - y0;   /* negative */
    int8_t sx = x0 < x1 ? 1 : -1;
    int8_t sy = y0 < y1 ? 1 : -1;
    int16_t err = dx + dy;

    for (;;) {
        m0_plot(x0, y0, color);
        if (x0 == x1 && y0 == y1)
            break;
        int16_t e2 = err * 2;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

#if defined(LOGO_SELFTEST)
#define GRAPHICS2_BANK
#else
#define GRAPHICS2_BANK __attribute__((section(".bank13.text"), noinline))
#endif

GRAPHICS2_BANK void gfx_span(int16_t x0, int16_t x1, int16_t y, uint8_t color)
{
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
    bool right = end >= x;
    uint16_t n = (uint16_t)(right ? end - x : x - end) + 1;   /* pixels to look at */
    vera_addr0(pixel_addr((uint16_t)x, (uint8_t)y), right ? VERA_INC_1 : VERA_DEC_1);
    uint16_t i = 0;
    while (i < n && (VERA.data0 == color) != want)   /* each read steps */
        ++i;
    return i;
}

/* only FILL (prims/fill.c, bank 13) reads pixels, so this lives there */
static GRAPHICS2_BANK uint8_t m0_read(int16_t x, int16_t y)
{
    if ((uint16_t)x >= GFX_WIDTH || (uint16_t)y >= GFX_HEIGHT)
        return 0;
    vera_addr0(pixel_addr((uint16_t)x, (uint8_t)y), VERA_INC_0);
    return VERA.data0;
}

static const struct gfx_mode mode0 = {GFX_WIDTH, GFX_HEIGHT, m0_clear, m0_plot, m0_line, m0_read};
const struct gfx_mode *gfx_mode = &mode0;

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

/* 16x16 arrow pointing up; '#' = body colour, '+' = outline, '.' = clear */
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

static bool spr_4bpp;   /* the 36 turtle images are loaded (else the arrow) */

void spr_set(uint8_t n, int16_t x, int16_t y, uint8_t k, bool visible)
{
    uint32_t img = VRAM_TURTLE;
    if (spr_4bpp && k < SPR_HEADINGS)
        img += (uint32_t)k * 128u;
    uint16_t sx = (uint16_t)(x - 8) & 0x3FF;
    uint16_t sy = (uint16_t)(y - 8) & 0x3FF;
    vera_addr0(VRAM_SPRATTR + (uint16_t)n * 8, VERA_INC_1);
    VERA.data0 = (uint8_t)(img >> 5);                                /* addr 12:5 */
    VERA.data0 = (spr_4bpp ? 0 : 0x80) | (uint8_t)((img >> 13) & 0x0F); /* 16:13, 8bpp flag */
    VERA.data0 = (uint8_t)sx;
    VERA.data0 = (uint8_t)(sx >> 8);
    VERA.data0 = (uint8_t)sy;
    VERA.data0 = (uint8_t)(sy >> 8);
    VERA.data0 = visible ? (2 << 2) : 0;   /* z-depth 2: between the layers */
    VERA.data0 = (1 << 6) | (1 << 4);      /* 16x16, palette offset 0 */
}

/* every turtle sprite hidden */
static void spr_hide_all(void)
{
    for (uint8_t n = 1; n <= SPR_TURTLES; ++n)
        spr_set(n, 0, 0, 0, false);
}

void spr_init_x16(void)
{
    vera_addr0(VRAM_TURTLE, VERA_INC_1);
    for (uint8_t r = 0; r < 16; ++r)
        for (uint8_t c = 0; c < 16; ++c) {
            char p = turtle_img[r][c];
            VERA.data0 = p == '#' ? 5 /* green */ : p == '+' ? 1 /* white */ : 0;
        }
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
    uint8_t saved = RAM_BANK;
    RAM_BANK = bank;
    const uint8_t *src = (const uint8_t *)0xA000;
    vera_addr0(VRAM_TURTLE, VERA_INC_1);
    for (uint16_t i = 0; i < SPR_HEADINGS * 128u; ++i)
        VERA.data0 = src[i];
    RAM_BANK = saved;
    spr_4bpp = true;
}
