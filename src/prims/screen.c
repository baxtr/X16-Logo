/* screen.c — the graphics modes (Step 8d): SETRES 320 / SETRES 640 (and
   LORES / HIRES), SETHIRESCOLORS, SETDITHER (not in UCBLogo); and the
   text window, as UCBLogo: CLEARTEXT/CT, CURSOR, SETCURSOR. Code bank
   BANK_TURTLES (14). The modes and the window are the HAL's (hal.h
   gfx_set_mode, con_cursor; hal/hires.c). */
#if defined(HAL_X16)
#pragma clang section text = ".bank14.text" rodata = ".bank14.rodata"
#endif

#include "core/bank.h"
#include "core/error.h"
#include "core/heap.h"
#include "prims/prims.h"
#include "services/turtle.h"

void show_graphics(void);   /* prims/draw.c */

/* Mode m: the screen cleared, every turtle home at heading 0 (the
   turtle field is the new screen's size: one step is one pixel, so
   +-320 x +-240 in 640x480), and the graphics shown. Pens, shapes and
   which turtles are shown stay. */
static obj set_res(uint8_t m)
{
    gfx_set_mode(m);
    turtle_resize();
    turtles_home_all();
    show_graphics();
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

/* ---- the text window ------------------------------------------------- */

/* CLEARTEXT, CT: the text window blank, the cursor at its top left */
obj p_cleartext(void)
{
    con_clear_text();
    return NOVALUE;
}

/* CURSOR: [column row] in the text window, from its top left */
obj p_cursor(void)
{
    uint8_t x, y;
    con_cursor(&x, &y);
    obj l = cons(mkfix(y), NIL);   /* fixnums: nothing for GC to lose */
    PROTECT(l);
    l = cons(mkfix(x), l);
    UNPROTECT(1);
    return l;
}

/* SETCURSOR [column row]: two whole numbers inside the window; anything
   else is an error naming the list, as UCBLogo */
obj p_setcursor(void)
{
    obj l = pargs[0];
    if (!is_list(l) || l == NIL || cdr(l) == NIL || cdr(cdr(l)) != NIL)
        err_bad_input(l);
    obj x = car(l), y = car(cdr(l));
    if (!IS_FIX(x) || !IS_FIX(y) || fixval(x) < 0 || fixval(y) < 0 ||
        !con_set_cursor((uint16_t)fixval(x), (uint16_t)fixval(y)))
        err_bad_input(l);
    return NOVALUE;
}
