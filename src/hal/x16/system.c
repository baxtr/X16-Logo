/* system.c — X16 lifecycle, console, timing, banked RAM, platform info. */
#include <cbm.h>
#include <cx16.h>

#include "sound.h"
#include "hal/hal.h"
#include "vera.h"
#include "core/bank.h"
#include "core/memmap.h"
#include "services/motion.h"

void spr_init_x16(void);    /* gfx.c */
void spr_shutdown_x16(void);
void snd_shutdown_x16(void);

static uint8_t saved_bank;
void con_init_x16(void);    /* console.c */
#if defined(LOGO_TEST_FILE)
void con_test_open(void);
#endif

void hal_init(void)
{
    saved_bank = RAM_BANK;
    ms_on = 0;   /* golden RAM isn't cleared: the mouse is off until used */
    vs_on = 0;   /* ... and the dispatcher isn't installed yet (vsync.s) */
    mt_on = 0;   /* ... and no turtle moves yet (motion.s) */
    mt_any = 0;
    mt_inwait = 0;
    ev_on = ev_logo = ev_any = 0;   /* ... and no WHEN handlers (when.c) */
    ms_clicks = 0;
#if defined(LOGO_TEST_FILE) && !defined(LOGO_MOTION_LIVE)
    mt_waitonly = 1;   /* tests: turtles move only during WAIT (a
                          LOGO_MOTION_LIVE test build moves them always,
                          to watch real-time motion: tmp/ demos) */
#else
    mt_waitonly = 0;
#endif

    /* KERNAL screen mode $80: 320x240 @ 256-colour bitmap on layer 0
       (VRAM $00000) with a 40x30 text layer on top (layer 1). */
    cx16_k_screen_mode_set(0x80);

    cbm_k_chrout(0x0F);   /* ISO character set: real [ ] \ | ~ */

    con_init_x16();       /* our own console on layer 1 (console.c) */
    gfx_clear(0);
    spr_init_x16();
#if defined(LOGO_TEST_FILE)
    con_test_open();
#endif
}

void hal_shutdown(void)
{
    snd_shutdown_x16();
    spr_shutdown_x16();
    RAM_BANK = saved_bank;
    cx16_k_screen_mode_set(0x00);   /* back to 80x60 text */
    cbm_k_chrout(0x8F);             /* back to PETSCII for BASIC */
    cbm_k_chrout(0x93);
}

/* ---- timing ---------------------------------------------------------- */
/* One frame of waiting (WAIT, and the console waiting for a key): the
   next VSYNC, then the trails moving turtles left meanwhile, so they
   keep being drawn while nothing else runs (services/motion.h; between
   instructions eval.c draws them). */
void x16_frame(void)
{
    waitvsync();
#if !defined(LOGO_SELFTEST)   /* (the hardware self-test has no evaluator) */
    if (mt_any)
        motion_drain();
#endif
}

/* the KERNAL's jiffy clock (60ths; back to 0 after 24 hours). In test
   builds (mt_waitonly), count waited frames so WAIT/TIMER stay in exact
   1:1 sync with motion_task regardless of bank-load or handler duration,
   matching hal_host.c. */
#if defined(LOGO_TEST_FILE) && !defined(LOGO_MOTION_LIVE)
static uint32_t test_ticks;
uint32_t hal_ticks(void) { return test_ticks; }
#else
uint32_t hal_ticks(void) { return cx16_k_rdtim() & 0xFFFFFFUL; }
#endif

void hal_wait_ticks(uint16_t ticks)
{
    while (ticks--) {
        mt_inwait = 1;   /* the test build moves turtles only on this VSYNC */
        waitvsync();
        mt_inwait = 0;
#if defined(LOGO_TEST_FILE) && !defined(LOGO_MOTION_LIVE)
        ++test_ticks;
#endif
#if !defined(LOGO_SELFTEST)
        if (mt_any)
            motion_drain();
#endif
    }
}

/* turtle motion's start (services/motion.c): the dispatcher in, which
   runs the motion task (x16/motion.s in PINNED_BANK) */
void motion_irq_start(void) { vs_install(); }

/* ---- banked RAM ------------------------------------------------------ */
uint16_t mem_bank_count(void) { return get_numbanks(); }
void     mem_bank_set(uint8_t bank) { RAM_BANK = bank; }
uint8_t  mem_bank_get(void) { return RAM_BANK; }

#define BANK_SIG ((volatile uint8_t *)0xBFFC)   /* "LG", bank#, 0x5A */

/* 'D' in LOGO.PRG as built; tools/make_cart.py makes it 'C' in the
   cartridge's copy, whose boot code (cart/boot.s) has already loaded
   PINNED_BANK and keeps LOGO.BNK in cartridge ROM for demand paging. */
__attribute__((used)) volatile char hal_code_source = 'D';
bool hal_code_ready;
static uint8_t cart_bnk0;   /* starting cartridge ROM bank of LOGO.BNK */

uint8_t cart_hdr_bnk(void);                                    /* cartbank.s */
void    cart_copy_bank(uint16_t rom_and_hi, uint8_t ram_bank); /* cartbank.s */

static bool check_bank_sig(uint8_t b)
{
    return BANK_SIG[0] == 'L' && BANK_SIG[1] == 'G' &&
           BANK_SIG[2] == b && BANK_SIG[3] == 0x5A;
}

bool hal_load_bank(uint8_t b, uint8_t phys)
{
    uint8_t saved = RAM_BANK;
    RAM_BANK = phys;
    BANK_SIG[0] = 0;
    if (hal_code_source == 'C' && b > 0) {
        uint8_t idx = (uint8_t)(b - 1);
        uint8_t rbank = (uint8_t)(cart_bnk0 + (idx >> 1));
        uint8_t shi = (idx & 1) ? 0xE0 : 0xC0;
        cart_copy_bank((uint16_t)(rbank | ((uint16_t)shi << 8)), phys);
    } else {
        static char bname[10] = "BANKS/B00";
        if (b == 0) {
            cbm_k_setnam("BANKS/PIN");
        } else {
            bname[7] = (char)('0' + b / 10);
            bname[8] = (char)('0' + b % 10);
            cbm_k_setnam(bname);
        }
        cbm_k_setlfs(1, 8, 2);
        RAM_BANK = phys;
        cbm_k_load(0, (void *)0xA000);
    }
    RAM_BANK = phys;
    bool ok = check_bank_sig(b);
    RAM_BANK = saved;
    return ok;
}

bool hal_load_code(void)
{
    uint8_t saved = RAM_BANK;
    bool ok;
    if (hal_code_source == 'C') {
        cart_bnk0 = cart_hdr_bnk();
        RAM_BANK = PINNED_BANK;
        ok = check_bank_sig(0);
    } else {
        ok = hal_load_bank(0, PINNED_BANK);
    }
    RAM_BANK = saved;
    if (ok)
        hal_code_ready = true;
    return ok;
}

/* ---- platform info --------------------------------------------------- */
const char *hal_platform_name(void)
{
    return EMULATOR.detect[0] == '1' && EMULATOR.detect[1] == '6'
               ? "X16 EMULATOR"
               : "COMMANDER X16";
}

bool hal_vera_version(uint8_t *major, uint8_t *minor, uint8_t *patch)
{
    VERA.control = 63 << 1;  /* DCSEL = 63 exposes the version bytes */
    bool ok = VERA.display.dcver0 == 'V';
    *major = VERA.display.dcver1;
    *minor = VERA.display.dcver2;
    *patch = VERA.display.dcver3;
    VERA.control = 0;
    if (!ok) {
        *major = *minor = *patch = 0;
        return false;
    }
    /* FX (line helper, polygon fill, cache writes) arrived in 0.3.1 */
    return *major > 0 || *minor > 3 || (*minor == 3 && *patch >= 1);
}
