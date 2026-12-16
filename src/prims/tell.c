/* tell.c — TELL and WHO, choosing turtles (Step 8c, after Atari Logo;
   UCBLogo has one turtle). Code bank BANK_TURTLES (14), with the
   turtles' stored state (services/turtles.c). ASK and EACH are loops
   (prims/loops.c) that use turtles_set and turtles_who (far.c). */
#if defined(HAL_X16)
#pragma clang section text = ".bank14.text" rodata = ".bank14.rodata"
#endif

#include "core/bank.h"
#include "core/error.h"
#include "core/heap.h"
#include "prims/prims.h"
#include "services/turtle.h"

void turtles_tell(const uint8_t *n, uint8_t count, bool is_list, bool show);   /* turtles.c */

/* x as a turtle number 1..TURTLES, else an error naming x */
static uint8_t turtle_number(obj x)
{
    if (!IS_FIX(x) || fixval(x) < 1 || fixval(x) > TURTLES)
        err_bad_input(x);
    return (uint8_t)fixval(x);
}

/* Tell turtles x: a number, or a list of them (1-32; a list may name a
   turtle more than once, as Atari Logo: TELL [1 1] FD 10 moves turtle 1
   twice; at most TURTLES entries). show: TELL's rule that a turtle
   told for the first time appears; ASK, EACH and putting the list back
   (loops.c, through turtles_set in far.c) don't show anyone. Errors
   name the primitive running (TELL or ASK). */
BANKED_ENTRY void turtles_set_impl(obj x, bool show)
{
    uint8_t n[TURTLES];
    uint8_t count = 0;
    if (is_list(x)) {
        if (x == NIL)
            err_bad_input(x);
        for (obj l = x; l != NIL; l = cdr(l)) {
            if (count == TURTLES)
                err_bad_input(x);
            n[count++] = turtle_number(car(l));
        }
    } else {
        n[count++] = turtle_number(x);
    }
    turtles_tell(n, count, is_list(x), show);
}

/* TELL n, TELL [n ...]: the turtles that commands go to from now on */
obj p_tell(void)
{
    turtles_set_impl(pargs[0], true);
    return NOVALUE;
}

/* WHO: the told turtle, or a list of them if TELL was given a list.
   Also how ASK and EACH save the told turtles (turtles_who, far.c). */
BANKED_ENTRY obj p_who(void)
{
    if (!told_list)
        return mkfix(told[0]);
    obj l = NIL;
    PROTECT(l);   /* cons may collect garbage */
    for (uint8_t i = told_n; i-- > 0;)
        l = cons(mkfix(told[i]), l);
    UNPROTECT(1);
    return l;
}
