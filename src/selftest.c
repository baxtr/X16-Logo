/* selftest.c — Step 1 smoke test: exercises every HAL subsystem.
 *
 * Prints "SELFTEST PASS" or "SELFTEST FAIL" so it can be checked
 * automatically (host build via stdout, emulator via -echo).
 */
#include "selftest.h"
#include "hal/hal.h"

/* 16 compass directions, (cos, sin) * 100 */
static const int8_t dir16[16][2] = {
    {100, 0}, {92, 38}, {71, 71}, {38, 92}, {0, 100}, {-38, 92},
    {-71, 71}, {-92, 38}, {-100, 0}, {-92, -38}, {-71, -71}, {-38, -92},
    {0, -100}, {38, -92}, {71, -71}, {92, -38},
};

static uint8_t pattern(uint8_t bank, uint16_t off)
{
    return (uint8_t)(bank ^ (off >> 8) ^ 0xA5);
}

/* Write a signature into each usable bank, then verify all of them.
   This catches bank aliasing (e.g. a 512 KB machine wrapping). */
static uint8_t test_banks(void)
{
    static const uint16_t offs[3] = {0x0000, 0x1000, BANK_SIZE - 1};
    uint16_t n = mem_bank_count();
    uint8_t saved = mem_bank_get();
    uint8_t errors = 0;

    con_puts("RAM BANKS: ");
    con_putu(n);
    con_puts(" (");
    con_putu((uint16_t)(n * 8u));
    con_puts(" KB)\n");

    for (uint16_t b = 1; b < n; ++b) {
        mem_bank_set((uint8_t)b);
        for (uint8_t i = 0; i < 3; ++i)
            MEM_WINDOW[offs[i]] = pattern((uint8_t)b, offs[i]);
    }
    for (uint16_t b = 1; b < n; ++b) {
        mem_bank_set((uint8_t)b);
        for (uint8_t i = 0; i < 3; ++i)
            if (MEM_WINDOW[offs[i]] != pattern((uint8_t)b, offs[i])) {
                if (errors < 4) {
                    con_puts("  BANK $");
                    con_puthex8((uint8_t)b);
                    con_puts(" MISMATCH\n");
                }
                ++errors;
            }
    }
    mem_bank_set(saved);
    con_puts(errors ? "BANKED RAM: FAIL\n" : "BANKED RAM: OK\n");
    return errors ? 1 : 0;
}

static void draw_demo(void)
{
    const int16_t cx = GFX_WIDTH / 2, cy = 100;

    /* frame */
    gfx_line(0, 0, GFX_WIDTH - 1, 0, 1);
    gfx_line(GFX_WIDTH - 1, 0, GFX_WIDTH - 1, GFX_HEIGHT - 1, 1);
    gfx_line(GFX_WIDTH - 1, GFX_HEIGHT - 1, 0, GFX_HEIGHT - 1, 1);
    gfx_line(0, GFX_HEIGHT - 1, 0, 0, 1);

    /* starburst in the 16 default colours */
    for (uint8_t i = 0; i < 16; ++i)
        gfx_line(cx, cy, cx + dir16[i][0] * 8 / 10, cy + dir16[i][1] * 8 / 10,
                 (uint8_t)(i == 0 ? 1 : i));

    /* 256-colour palette strip */
    for (int16_t x = 0; x < 256; ++x)
        gfx_line(32 + x, 196, 32 + x, 206, (uint8_t)x);

    spr_set(1, cx, cy, 0, true);
}

static void beep(void)
{
    con_puts("SOUND: PSG 440/660 HZ\n");
    snd_tone(0, 440, 50);
    hal_wait_ticks(15);
    snd_tone(0, 660, 50);
    hal_wait_ticks(15);
    snd_off(0);
}

uint8_t selftest_run(void)
{
    uint8_t failures = 0;
    uint8_t ma, mi, pa;

    con_puts("X16 LOGO SELFTEST\n");
    con_puts("PLATFORM: ");
    con_puts(hal_platform_name());
    con_putc('\n');

    bool fx = hal_vera_version(&ma, &mi, &pa);
    con_puts("VERA: ");
    con_putu(ma);
    con_putc('.');
    con_putu(mi);
    con_putc('.');
    con_putu(pa);
    con_puts(fx ? " (FX)\n" : "\n");

    failures += test_banks();
    draw_demo();
    beep();

    con_puts(failures ? "SELFTEST FAIL\n" : "SELFTEST PASS\n");
    return failures;
}
