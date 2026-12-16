/* sndbank.c — VERA PSG (X16), the part in code bank 11 (BANK_SOUND):
 * snd_tone, snd_off, adding to and emptying the background queue,
 * called from the sound primitives there (src/prims/sound.c) and,
 * through FARV, from err_stopped and snd_shutdown_x16. The rest is in sound.c.
 */
#if !defined(LOGO_SELFTEST)   /* SELFTEST.PRG has no code banks */
#pragma clang section text = ".bank11.text" rodata = ".bank11.rodata"
#endif

#include <cx16.h>

#include "core/memmap.h"
#include "hal/hal.h"
#include "sound.h"
#include "vera.h"

#if defined(LOGO_TEST_FILE)
/* Fletcher-style sum, as gfx_checksum: the voice, then the n register
   bytes read back from VRAM (so a write that went astray shows) */
void snd_sum_regs(uint8_t voice, uint8_t first, uint8_t n)
{
    snd_sum1 += voice;
    snd_sum2 += snd_sum1;
    vera_addr0(VRAM_PSG + voice * 4u + first, VERA_INC_1);
    while (n--) {
        snd_sum1 += VERA.data0;
        snd_sum2 += snd_sum1;
    }
}
#endif

void snd_tone(uint8_t voice, uint16_t hz, uint8_t volume)
{
    if (voice >= SND_VOICES)
        return;
    uint16_t fw = SND_FREQ_WORD(hz);
    vera_addr0(VRAM_PSG + voice * 4u, VERA_INC_1);
    VERA.data0 = (uint8_t)fw;
    VERA.data0 = (uint8_t)(fw >> 8);
    VERA.data0 = PSG_LR | (volume & 0x3F);
    VERA.data0 = PSG_PULSE | 0x3F;   /* 50% square wave */
    snd_sum_regs(voice, 0, 4);
}

void snd_off(uint8_t voice)
{
    if (voice >= SND_VOICES)
        return;
    vera_addr0(VRAM_PSG + voice * 4u + 2, VERA_INC_0);
    VERA.data0 = 0;   /* volume 0, L/R off */
    snd_sum_regs(voice, 2, 1);
}

/* noinline: reached through FARV from resident code (bank.h); inlined
   there, its calls into this bank would become direct ones */
__attribute__((noinline)) void snd_all_off(void)
{
    for (uint8_t v = 0; v < SND_VOICES; ++v)
        snd_off(v);
}

bool snd_bg_add(uint16_t hz, uint16_t ticks)
{
    if (!snd_irq_on) {
        snd_irq_install();
        snd_irq_on = true;
    }
    uint8_t t = bgq_tail;
    uint8_t next = (uint8_t)((t + 1) & BGQ_MASK);
    if (next == bgq_head)
        return false;
    uint16_t fw = hz ? SND_FREQ_WORD(hz) : 0;
    bgq_lo[t] = (uint8_t)fw;
    bgq_hi[t] = (uint8_t)(fw >> 8);
    bgq_vol[t] = hz ? (uint8_t)(PSG_LR | SND_VOLUME) : 0;
    bgq_tl[t] = (uint8_t)ticks;
    bgq_th[t] = (uint8_t)(ticks >> 8);
    bgq_tail = next;   /* last: the entry is complete */
    return true;
}

/* The mouse's start (the first mouse primitive; mouse.c through
   mouse_start in sound.c): the interrupt in (it samples the mouse), the
   KERNAL's pointer shown for the screen (its size in 8-pixel text cells,
   40x30 or 80x60; it starts in the middle), and one sample now so the first look has
   one. noinline: reached through FARV (bank.h). */
__attribute__((noinline)) void mouse_start_x16(void)
{
    if (!snd_irq_on) {
        snd_irq_install();
        snd_irq_on = true;
    }
    cx16_k_mouse_config(1, con_more_cols, (uint8_t)(con_more_rows + 1));   /* the text screen's cells */
    mouse_pos_t p;
    uint8_t b = cx16_k_mouse_get(&p) & 7;
    __asm__ volatile("sei");
    ms_x = ms_cx = (uint16_t)p.x;
    ms_y = ms_cy = (uint16_t)p.y;
    ms_b = b;
    ms_click = 0;
    ms_on = 1;
    __asm__ volatile("cli");
}

bool snd_bg_busy(void) { return snd_irq_on && (bgq_head != bgq_tail || bg_busy); }

__attribute__((noinline)) void snd_quiet(void)   /* FARV: err_stopped */
{
    __asm__ volatile("sei");
    bgq_head = bgq_tail;
    bg_ticks = 0;
    bg_busy = 0;
    __asm__ volatile("cli");
    snd_off(SND_BG_VOICE);
}

/* ---- FM (fm.s) ------------------------------------------------------- */

void fm_play_text(uint8_t channel, uint8_t len);
void fm_patch(uint8_t channel, uint8_t patch);
void fm_release(uint8_t channel);

char *fm_text(void) { return (char *)FM_TEXT; }
void fm_play(uint8_t len) { fm_play_text(FM_CHANNEL, len); }
void fm_patch_load(uint8_t patch) { fm_patch(FM_CHANNEL, patch); }
void fm_stop(void) { fm_release(FM_CHANNEL); }
