/* graphics.c — turtle primitives: thin wrappers around services/turtle.
   Runs from code bank BANK_TURTLE. */
#if defined(HAL_X16)
#pragma clang section text = ".bank4.text" rodata = ".bank4.rodata"
#endif

#include "core/bank.h"
#include "core/error.h"
#include "core/heap.h"
#include "core/number.h"
#include "core/word.h"
#include "prims/prims.h"
#include "services/turtle.h"
#include "hal/hal.h"

/* ---- conversions ------------------------------------------------------ */

/* input i as a fix16; numbers beyond +-TURTLE_LIMIT are an error */
static fix16 arg_fix16(uint8_t i)
{
    obj x = pargs[i];
    if (IS_FIX(x)) {   /* the usual case: a small integer */
        int16_t v = fixval(x);
        if (v > TURTLE_LIMIT || v < -TURTLE_LIMIT)
            err_bad_input(x);
        return (fix16)v * 65536;
    }
    num n;
    if (!num_of(pargs[i], &n))
        err_bad_input(pargs[i]);
    if (!n.isf) {
        if (n.i > TURTLE_LIMIT || n.i < -TURTLE_LIMIT)
            err_bad_input(pargs[i]);
        return (fix16)n.i * 65536;
    }
    float f = n.f;
    if (!(f <= (float)TURTLE_LIMIT && f >= -(float)TURTLE_LIMIT))
        err_bad_input(pargs[i]);
    float s = f * 65536.0f;
    return (fix16)(s < 0 ? s - 0.5f : s + 0.5f);
}

/* a fix16 as a Logo number; values within 1/1024 of a whole number are
   shown as that number, so a square of side 100 really ends at 0 0 */
static obj fix16_obj(fix16 v)
{
    fix16 r = (v + 32768) & ~(fix16)0xFFFF;   /* nearest whole number */
    fix16 d = v - r;
    if (d < 64 && d > -64)
        return num_from_i32(r / 65536);
    return num_from_float((float)v / 65536.0f);
}

static obj moved(bool ok)
{
    if (!ok)
        err_simple(3, BSTR("Turtle out of bounds"));
    return NOVALUE;
}

/* [x y] input */
static void arg_xy(uint8_t i, fix16 *x, fix16 *y)
{
    obj l = pargs[i];
    if (!is_list(l) || l == NIL || cdr(l) == NIL || cdr(cdr(l)) != NIL)
        err_bad_input(l);
    obj save0 = pargs[0];
    pargs[0] = car(l);
    *x = arg_fix16(0);
    pargs[0] = car(cdr(l));
    *y = arg_fix16(0);
    pargs[0] = save0;
}

/* ---- motion ------------------------------------------------------------ */

obj p_forward(void) { return moved(turtle_forward(arg_fix16(0))); }
obj p_back(void) { return moved(turtle_forward(-arg_fix16(0))); }
obj p_left(void) { turtle_right(-arg_fix16(0)); return NOVALUE; }
obj p_right(void) { turtle_right(arg_fix16(0)); return NOVALUE; }
obj p_home(void) { return moved(turtle_home()); }

obj p_setxy(void)
{
    fix16 x = arg_fix16(0), y = arg_fix16(1);
    return moved(turtle_setxy(x, y));
}

obj p_setx(void) { return moved(turtle_setxy(arg_fix16(0), turtle_y())); }
obj p_sety(void) { return moved(turtle_setxy(turtle_x(), arg_fix16(0))); }

obj p_setpos(void)
{
    fix16 x, y;
    arg_xy(0, &x, &y);
    return moved(turtle_setxy(x, y));
}

obj p_setheading(void) { turtle_setheading(arg_fix16(0)); return NOVALUE; }

obj p_xcor(void) { return fix16_obj(turtle_x()); }
obj p_ycor(void) { return fix16_obj(turtle_y()); }
obj p_heading(void) { return fix16_obj(turtle_heading()); }

obj p_pos(void)
{
    /* one allocation per statement: C may evaluate a call's arguments in
       any order, so cons(fix16_obj(x), cons(y, NIL)) could make the inner
       cons first and lose it to a GC inside fix16_obj (a float node) */
    obj l = cons(fix16_obj(turtle_y()), NIL);
    PROTECT(l);
    obj x = fix16_obj(turtle_x());
    l = cons(x, l);
    UNPROTECT(1);
    return l;
}

/* ---- screen and pen ----------------------------------------------------- */

obj p_clearscreen(void) { turtle_clearscreen(); return NOVALUE; }
obj p_clean(void) { turtle_clean(); return NOVALUE; }
obj p_penup(void) { turtle_pen(false); return NOVALUE; }
obj p_pendown(void) { turtle_pen(true); return NOVALUE; }
obj p_pendownp(void) { return truth_obj(turtle_pendown()); }

obj p_setpencolor(void)
{
    int32_t c = arg_int(0);
    if (c < 0 || c > 255)
        err_bad_input(pargs[0]);
    turtle_setcolor((uint8_t)c);
    return NOVALUE;
}

obj p_pencolor(void) { return num_from_i32(turtle_color()); }

obj p_showturtle(void) { turtle_show(true); return NOVALUE; }
/* SETSH n / SETSH "turtle / SETSH "triangle; SHAPE (prims/shapes.c
   reads and writes the input and output, in bank 14) */
obj p_setsh(void) { turtle_setshape(shape_arg(pargs[0])); return NOVALUE; }
obj p_shape(void) { return shape_obj(turtle_cur.shape); }
obj p_hideturtle(void) { turtle_show(false); return NOVALUE; }
obj p_shownp(void) { return truth_obj(turtle_shown()); }

obj p_wrap(void) { turtle_setmode(TURTLE_WRAP); return NOVALUE; }
obj p_window(void) { turtle_setmode(TURTLE_WINDOW); return NOVALUE; }

obj p_fence(void)
{
    /* like UCBLogo: refuse if the turtle is already off screen */
    if (!turtle_on_screen())
        err_simple(3, BSTR("Turtle out of bounds"));
    turtle_setmode(TURTLE_FENCE);
    return NOVALUE;
}

obj p_textscreen(void) { screen_set(SCREEN_TEXT); return NOVALUE; }
obj p_splitscreen(void) { screen_set(SCREEN_SPLIT); return NOVALUE; }
obj p_fullscreen(void) { screen_set(SCREEN_FULL); return NOVALUE; }

/* start-up: called through turtle_start() in far.c */
BANKED_ENTRY void turtle_start_impl(void) { turtle_init(); }
