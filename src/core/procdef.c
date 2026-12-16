/*
 * procdef.c — defining procedures (TO, DEFINE, the editor, LOAD; through
 * proc_define in far.c). Code bank 9 (BANK_DEFINE).
 *
 * A call is parsed into a tree that points at the procedure's node
 * (parse.c, TCALL), and parsed trees are kept until defgen changes
 * (parse.h). So a redefinition must either keep the node, when the new
 * definition takes its inputs the same way (callers then reach the new
 * body as they are), or bump defgen, when calls may parse differently
 * or would still reach something that has gone. Keeping trees matters
 * for games: a procedure defined mid-game (an autoloaded library
 * procedure, an edit) no longer makes every procedure parse again.
 *
 * RULE for anything added later (macros, inlining, remembered macro
 * expansions ...): a redefinition with the same inputs only replaces
 * the node's body and clears its own parsed form (field c). So anything
 * derived from a procedure's BODY must either be kept in that
 * procedure's field c (cleared here) or bump defgen when made stale; a
 * copy kept anywhere else would silently go on using the old body. A
 * new kind of procedure (a macro) needs its own PF_* flag: same_inputs
 * compares the flags, so turning a procedure into a macro or back makes
 * every call parse again.
 */
#if defined(HAL_X16)
#pragma clang section text = ".bank9.text" rodata = ".bank9.rodata"
#endif

#include "core/bank.h"
#include "core/error.h"
#include "core/heap.h"
#include "core/number.h"
#include "core/parse.h"
#include "core/stack.h"
#include "core/word.h"
#include "prims/prims.h"   /* ARGS_MAX, REST */

static __attribute__((noinline)) NORETURN void bad_formal(obj x)
{
    err_begin();
    err_str(BSTR("to doesn't like "));
    err_obj(x);
    err_str(BSTR(" as input"));
    err_throw();
}

/* the name in :name, or NIL */
static __attribute__((noinline)) obj colon_name(obj x)
{
    return is_word(x) && (node_extra(x) & WF_COLON) ? node_c(x) : NIL;
}

/*
 * Inputs, as UCBLogo: required :a, then optional [:b default-expression],
 * then one rest [:c], then a default number of inputs. Plain procedures
 * (required inputs only) store formals as the list of names. Others get
 * PF_VAR and formals = (vinfo . items):
 *   items  name (required), (name . expression tokens) (optional),
 *          (name) (rest)
 *   vinfo  (min + 32*default  max . dcache); max REST if there is a rest
 *          input; dcache = (gen . trees of MAKE "name expression for each
 *          optional input), built by vararg_setup_impl
 */
/* Parsed calls to old (a procref, or NIL) are still right for a new
   definition with these PF_* flags and input names (extra) and this
   default, minimum and maximum number of inputs */
static bool same_inputs(obj old, uint8_t extra, uint8_t dflt, uint8_t min, uint8_t max)
{
    if (!is_tag(old, T_PROC) || node_extra(old) != extra)
        return false;
    uint8_t d, lo, hi;
    procref_arity(old, &d, &lo, &hi);
    return d == dflt && lo == min && hi == max;
}

BANKED_ENTRY void proc_define_impl(obj name, obj formals, obj lines)
{
    PROTECT(name);
    PROTECT(formals);
    PROTECT(lines);
    obj b = word_bind(name);
    if (b == NIL || !is_word(name))
        err_bad_input(name);
    check_redefine(name, b);   /* most primitives can't be replaced */
    PROTECT(b);

    lbuild items;
    lb_init(&items);
    PROTECT(items.head);
    uint8_t nreq = 0, nopt = 0, rest = 0, dflt = 255;
    for (obj f = formals; f != NIL; f = cdr(f)) {
        obj x = car(f), w;
        if (dflt != 255)
            bad_formal(x);   /* nothing after the default number */
        if ((w = colon_name(x)) != NIL) {
            if (nopt || rest)
                bad_formal(x);   /* required inputs come first */
            ++nreq;
            lb_add(&items, w);
        } else if (is_cons(x) && (w = colon_name(car(x))) != NIL) {
            if (rest)
                bad_formal(x);   /* the rest input comes last */
            if (cdr(x) == NIL)
                rest = 1;
            else
                ++nopt;
            lb_add(&items, cons(w, cdr(x)));
        } else {
            num n;
            int32_t v;
            if (!num_of(x, &n) || !num_to_int(&n, &v) || v < nreq ||
                (!rest && v > nreq + nopt) || v >= ARGS_MAX)
                bad_formal(x);
            dflt = (uint8_t)v;
        }
    }
    uint8_t names = (uint8_t)(nreq + nopt + rest);
    if (names > PF_NARGS)
        bad_formal(name);
    obj stored = items.head;
    uint8_t flags = 0;
    if (nopt || rest || dflt != 255) {
        if (dflt == 255)
            dflt = nreq;
        obj vinfo = cons(mkfix((int16_t)(nreq | dflt << 5)),
                         cons(mkfix(rest ? REST : (int16_t)(nreq + nopt)), NIL));
        stored = cons(vinfo, items.head);
        flags = PF_VAR;
    }
    PROTECT(stored);   /* a fresh cons when PF_VAR; cons below allocates */
    obj fb = cons(stored, cons(lines, NIL));
    PROTECT(fb);
    uint8_t extra = (uint8_t)(flags | names);
    obj old = node_b(b);
    /* (as table.c procref_arity gives them: a plain procedure's default
       and maximum are its number of inputs) */
    if (same_inputs(old, extra, dflt == 255 ? nreq : dflt, nreq,
                    rest ? (uint8_t)REST : (uint8_t)(nreq + nopt))) {
        /* Keep the node: parsed calls point at it (TCALL), so they reach
           the new body without being parsed again. Its own parsed form
           goes. A frame still running the old body has its own copy of
           the trees and variable list on the evaluator stack. */
        node_set_b(old, fb);
        node_set_c(old, NIL);
    } else {
        obj p = node_new(T_PROC, name, fb, NIL);
        node_set_extra(p, extra);
        node_set_b(b, p);
        /* Calls already parsed point at the old procedure or primitive,
           with its number of inputs: all must parse again. A new name
           can't appear in any parsed tree (parsing it failed with "I
           don't know how to"), except a ? or # word, which parsed as a
           variable. */
        if (old != NIL || is_slot_word(name))
            defgen = (uint16_t)((defgen + 1) & 0x3FFF);
    }
    UNPROTECT(7);
}
