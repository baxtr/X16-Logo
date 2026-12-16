/* tell.c — TELL and WHO, choosing turtles (Step 8c, after Atari Logo;
   UCBLogo has one turtle). Code bank BANK_TURTLES (14), with the
   turtles' stored state (services/turtles.c). ASK and EACH: later. */
#if defined(HAL_X16)
#pragma clang section text = ".bank14.text" rodata = ".bank14.rodata"
#endif

#include "core/bank.h"
#include "core/error.h"
#include "core/heap.h"
#include "prims/prims.h"
#include "services/turtle.h"

void turtles_tell(const uint8_t *n, uint8_t count, bool is_list);   /* turtles.c */

/* x as a turtle number 1..TURTLES, else an error naming x */
static uint8_t turtle_number(obj x)
{
    if (!IS_FIX(x) || fixval(x) < 1 || fixval(x) > TURTLES)
        err_bad_input(x);
    return (uint8_t)fixval(x);
}

/* TELL n, TELL [n ...]: the turtles (1-32) that commands go to. A
   list may name a turtle more than once (TELL [1 1] FD 10 moves turtle
   1 twice, as Atari Logo); at most TURTLES entries. */
obj p_tell(void)
{
    obj x = pargs[0];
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
    turtles_tell(n, count, is_list(x));
    return NOVALUE;
}

/* WHO: the told turtle, or a list of them if TELL was given a list */
obj p_who(void)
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
