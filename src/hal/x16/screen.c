/* screen.c — switching between the 320x240 and 640x480 modes on the
   X16 (hal.h gfx_set_mode; Step 8d). Code bank 15 with hal/hires.c;
   reached through gfx_set_mode in gfx.c.

   320x240 is the KERNAL's screen mode $80 (system.c): layer 0 a
   320-wide 8 bpp bitmap at VRAM 0, layer 1 its text, both shown at
   twice their size (scale 64). 640x480 changes only layer 0 (a 640-wide
   2 bpp bitmap, same VRAM, palette offset 15: entries 240-243) and the
   scale (128: no doubling), so the text layer becomes 80x60 in the same
   map (the KERNAL's is 128 cells wide) and sprites show at their real
   size. Lo-res's layer 0 registers are saved the first time and put
   back exactly. */
#if !defined(LOGO_SELFTEST)   /* SELFTEST.PRG has lo-res only */
#pragma clang section text = ".bank15.text" rodata = ".bank15.rodata"

#include <cx16.h>

#include "hal/hal.h"
#include "hal/hires.h"
#include "sound.h"
#include "vera.h"

void con_resize(bool hires);   /* console.c */

static bool saved;
static uint8_t lo_config, lo_tilebase;
static uint16_t lo_hscroll;

__attribute__((noinline)) void gfx_set_mode_x16(uint8_t m)
{
    bool hi = m == GFX_HIRES;
    VERA.control = 0;   /* DCSEL 0: the scales */
    if (!saved) {
        lo_config = VERA.layer0.config;
        lo_tilebase = VERA.layer0.tilebase;
        lo_hscroll = VERA.layer0.hscroll;
        saved = true;
    }
    if (hi) {
        VERA.layer0.config = 0x05;     /* bitmap (bit 2), 2 bpp (1) */
        VERA.layer0.tilebase = 0x01;   /* bitmap at VRAM 0, 640 wide */
        VERA.layer0.hscroll = 15u << 8;   /* palette offset 15: 240-243 */
        VERA.display.hscale = 128;
        VERA.display.vscale = 128;
    } else {
        VERA.layer0.config = lo_config;
        VERA.layer0.tilebase = lo_tilebase;
        VERA.layer0.hscroll = lo_hscroll;
        VERA.display.hscale = 64;
        VERA.display.vscale = 64;
    }
    hires_begin(hi);
    gfx_m = m;
    gfx_clear(0);   /* resident; in hi-res it comes back here (hi_clear) */
    con_resize(hi);
    if (ms_on)   /* the pointer's range: the text screen's cells */
        cx16_k_mouse_config(1, con_more_cols, (uint8_t)(con_more_rows + 1));
}
#endif
