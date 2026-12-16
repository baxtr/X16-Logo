/* screen.c — the graphics modes (Step 8d): SETRES 320 / SETRES 640 (and
   LORES / HIRES), SETHIRESCOLORS, SETDITHER. Not in UCBLogo. Code bank
   BANK_TURTLES (14). The modes themselves are the HAL's (hal.h
   gfx_set_mode; hal/hires.c). */
#if defined(HAL_X16)
#pragma clang section text = ".bank14.text" rodata = ".bank14.rodata"
#endif

#include "core/bank.h"
#include "core/error.h"
#include "core/heap.h"
#include "prims/prims.h"
#include "services/turtle.h"

/* Mode m: the screen cleared, every turtle home at heading 0 (the
   turtle field is the new screen's size: one step is one pixel, so
   +-320 x +-240 in 640x480), and the graphics shown. Pens, shapes and
   which turtles are shown stay. */
static obj set_res(uint8_t m)
{
    gfx_set_mode(m);
    turtle_resize();
    turtles_home_all();
    if (screen_get() == SCREEN_TEXT)
        screen_set(SCREEN_SPLIT);
    return NOVALUE;
}

/* SETRES width: 320 (320x240, 256 colours) or 640 (640x480, 4) */
obj p_setres(void)
{
    obj x = pargs[0];
    if (x == mkfix(320))
        return set_res(GFX_LORES);
    if (x == mkfix(640))
        return set_res(GFX_HIRES);
    err_bad_input(x);
}

obj p_hires(void) { return set_res(GFX_HIRES); }
obj p_lores(void) { return set_res(GFX_LORES); }

/* SETHIRESCOLORS [c1 c2 c3 c4]: the 640x480 mode's four colours, as
   pen colours 0-255 (they become palette entries 240-243) */
obj p_sethirescolors(void)
{
    obj l = pargs[0];
    uint8_t c[4];
    uint8_t n = 0;
    if (!is_list(l))
        err_bad_input(l);
    for (obj p = l; p != NIL; p = cdr(p)) {
        obj x = car(p);
        if (n == 4 || !IS_FIX(x) || fixval(x) < 0 || fixval(x) > 255)
            err_bad_input(n == 4 ? l : x);
        c[n++] = (uint8_t)fixval(x);
    }
    if (n != 4)
        err_bad_input(l);
    gfx_hires_colors(c);
    return NOVALUE;
}

/* SETDITHER "true / "false: other colours as patterns of the four, or
   as the nearest one */
obj p_setdither(void)
{
    gfx_dither(arg_truth(0));
    return NOVALUE;
}
