/*
 * unwind.c — THROW, CATCH "ERROR, and unwinding the evaluator's stack
 * after an error, and setting up a CATCH. Runs from code bank BANK_CONTROL,
 * entered through the resident wrappers in far.c; it is rare work, kept
 * out of low RAM.
 *
 * CATCH frames and loop frames are chained through xp (eval.h). To leave
 * frames, THROW and errors put back everything they changed, innermost
 * first: procedure frames (their inputs and locals, eval.c
 * restore_frame) and loop frames (FOR's variable, FOREACH's # and
 * ?REST). Each function here only moves the stack registers (sp, fp,
 * rp, xp); the evaluator then sets its value and mode (eval.c caught).
 *
 * Banked code must not leave the RAM bank changed, so this file uses the
 * bank-restoring stack and heap accessors, never eval.c's raw ones.
 */
#if defined(HAL_X16)
#pragma clang section text = ".bank9.text" rodata = ".bank9.rodata"
#endif

#include "core/bank.h"
#include "core/error.h"
#include "core/eval.h"
#include "core/evalint.h"
#include "core/heap.h"
#include "core/number.h"
#include "core/parse.h"
#include "core/printer.h"
#include "core/repl.h"
#include "core/stack.h"
#include "core/word.h"
#include "prims/prims.h"
#include "services/turtle.h"

/* kind of the loop or CATCH frame whose top entry is x (CTL_*) */
static uint8_t x_ctl(uint16_t x) { return prims[fixval(sget(x - 1))].ctl; }

/* the frame below x in the chain (frame sizes: eval.h; the same as
   eval.c's resident copy, used when procedures return) */
static uint16_t x_prev(uint16_t x)
{
    return stack_dec(sget(XP_LINK(x, x_ctl(x))));
}

static void put_back(uint16_t b, uint16_t v)
{
    obj bind = sget(b);
    if (bind != NIL)   /* NIL: the loop hadn't set it up yet */
        node_set_a(bind, sget(v));
}

/* Undo loop frame x as its end would (loops.c finish). Field positions
   are those of loops.c's FIELD(): F1 x-2, F2 x-3, F4 x-5, F5 x-6, F0
   x-8, F7 x-9. */
static void x_undo(uint16_t x)
{
    uint8_t ctl = x_ctl(x);
    if (ctl == CTL_FOR) {
        put_back(x - 2, x - 3);
    } else if (ctl == CTL_FOREACH) {
        put_back(x - 5, x - 6);
        put_back(x - 8, x - 9);
    } else if (ctl == CTL_ASK) {
        turtles_set(sget(x - 2), false);   /* ASK, EACH: told turtles back */
    }
}

/* Unwind every procedure and loop frame above stack index limit,
   innermost first (so the oldest values are put back last). fp and xp
   end at or below limit. */
BANKED_ENTRY void unwind_to_impl(uint16_t limit)
{
    for (;;) {
        uint16_t f = eval_fp == NONE ? 0 : eval_fp;
        if (f > limit && f > xp) {
            eval_restore_frame(f, K_NARGS(sget(f)));
            eval_fp = stack_dec(sget(f - F_PREV_FP));
        } else if (xp > limit) {
            x_undo(xp);
            xp = x_prev(xp);
        } else {
            break;
        }
    }
}

/* the CATCH frame for tag (a canonical word, or another object compared
   by identity: numbers that are fixnums), or 0 */
static uint16_t find_catch(obj tag)
{
    for (uint16_t x = xp; x; x = x_prev(x))
        if (x_ctl(x) == CTL_CATCH && sget(x - 3) == tag)
            return x;
    return 0;
}

/* End CATCH frame x ([prev_xp][tag][rp][prim][K_CATCH], x at the top)
   as if its list had finished. */
static void throw_to(uint16_t x)
{
    unwind_to_impl(x);
    eval_rp = stack_dec(sget(x - 2));
    xp = stack_dec(sget(XP_LINK(x, CTL_CATCH)));
    sp = XP_LINK(x, CTL_CATCH);   /* the frame's lowest entry */
}

static obj canon(const char *s) { return word_canon(intern_cstr(s)); }

/* CATCH tag list, on pargs: push its frame (on the xp chain), then parse
   the list inside it, so CATCH "ERROR catches the parse errors too.
   catch_trees is the list to run. */
obj catch_trees;
BANKED_ENTRY void catch_start_impl(void)
{
    obj tag = pargs[0];   /* compared as a canonical word (case ignored) */
    if (is_word(tag))
        tag = word_canon(tag);
    spush(stack_enc(xp));
    spush(tag);
    spush(stack_enc(eval_rp));
    spush(mkfix(cur_prim));
    spush(K_CATCH);
    xp = sp - 1;
    obj l = pargs[1];
    if (!is_list(l)) {
        if (!is_word(l) && !num_is_number_obj(l))
            err_bad_input(l);
        l = cons(l, NIL);
    }
    catch_trees = eval_list_trees(l);
}

/* THROW "ERROR: code 21, or 35 with the value as the message (printed
   as TYPE would), reported where the throwing procedure was called, so
   a procedure can give errors as a primitive does (UCBLogo). */
static NORETURN void thrown(obj value)
{
    err_begin();
    obj where = eval_current_proc();
    if (value == NOVALUE) {
        err_code = 21;
        err_str(BSTR("Throw \"Error"));
    } else {
        err_code = 35;
        print_obj(value, false, err_putc);
        where = NIL;   /* its caller */
        if (eval_fp != NONE) {
            uint16_t f = stack_dec(sget(eval_fp - F_PREV_FP));
            if (f != NONE)
                where = sget(f - F_PROC);
        }
    }
    err_throw_at(where);
}

/* THROW tag [value], on pargs. The tag ERROR always raises an error
   (which CATCH "ERROR may catch, see the REPL); TOPLEVEL and SYSTEM, if
   no CATCH has them, end everything or leave Logo. Returns only when a
   CATCH has the tag (always true). */
BANKED_ENTRY bool throw_find_impl(void)
{
    obj tag = pargs[0];
    if (is_word(tag))
        tag = word_canon(tag);
    if (tag == canon("error"))
        thrown(pargc == 2 ? pargs[1] : NOVALUE);
    uint16_t x = find_catch(tag);
    if (x) {
        throw_to(x);
        return true;
    }
    if (tag == canon("system"))
        logo_quit = true;
    err_begin();
    err_catchable = false;   /* CATCH "ERROR doesn't catch these */
    if (!logo_quit && tag != canon("toplevel")) {
        /* reported with no "in": UCBLogo has gone to top level */
        err_code = 14;
        err_str(BSTR("Can't find catch tag for "));
        print_obj(pargs[0], false, err_putc);
    }
    err_throw_at(NIL);   /* TOPLEVEL, SYSTEM: empty, nothing printed */
}

/* After an error: unwind to the innermost CATCH "ERROR, if any. */
BANKED_ENTRY bool catch_error_impl(void)
{
    uint16_t x = find_catch(canon("error"));
    if (x)
        throw_to(x);
    return x != 0;
}

/* OUTPUT inside a CATCH in the current procedure: a CATCH whose value is
   wanted (an input is being collected just below its frame) ends there,
   without a value (UCBLogo: "catch didn't output to ..."). True if so. */
BANKED_ENTRY bool catch_wanted_impl(void)
{
    for (uint16_t x = xp; x > eval_fp; x = x_prev(x)) {
        if (x_ctl(x) != CTL_CATCH)
            continue;
        obj below = sget(x - 5);
        if (below >= K_ARG0 && below <= K_ARGLAST) {
            throw_to(x);
            return true;
        }
    }
    return false;
}

/* The line of the innermost procedure that is running, for the error
   message (error.c err_line), or NIL. The procedure's body runs as an
   instruction list right above its frame ([rem][K_SEQ_*] at fp+1, fp+2,
   rem the instructions after the current one); the trees that start a
   line are marked TC_LINE (parse.c proc_cache_impl), so counting marks
   up to the current instruction gives the line. */
BANKED_ENTRY obj current_line_impl(void)
{
    uint16_t fp = eval_fp;
    if (fp == NONE || sp < fp + 3)
        return NIL;
    obj p = sget(fp - F_PROC);
    obj k = sget(fp + 2);
    if (!is_tag(p, T_PROC) || (k != K_SEQ_STMT && k != K_SEQ_RUN))
        return NIL;
    obj rem = sget(fp + 1);
    obj c = node_c(p);   /* (gen . (binds . trees)) */
    if (c == NIL)
        return NIL;
    obj line = NIL;   /* the cell of proc_lines(p) for the line so far */
    for (obj t = cdr(cdr(c)); t != NIL; t = cdr(t)) {
        obj x = car(t);
        if (is_node(x) && (node_extra(x) & TC_LINE))
            line = line == NIL ? proc_lines(p) : cdr(line);
        if (cdr(t) == rem)
            return line == NIL ? NIL : car(line);
    }
    return NIL;   /* the body changed (redefined while running) */
}

/* ---- error messages (error.c, through far.c) --------------------------
   The parts of building a message that aren't needed often enough to
   take low RAM. */

/* where an error is reported, and the line to show under it (err_line):
   the procedure and line being parsed if the error came from preparing
   a body (an unknown procedure), else `where` and its running line */
BANKED_ENTRY obj err_where_impl(obj where)
{
    err_line = NIL;
    if (parse_proc != NIL) {
        where = parse_proc;
        err_line = parse_line;
        parse_proc = parse_line = NIL;
    } else if (where != NIL) {
        err_line = current_line_impl();
    }
    return where;
}

/* a value in a message: the empty word shows as || (UCBLogo); its text
   is one chunk of 0 characters (word.c str_new) */
BANKED_ENTRY void err_obj_impl(obj o)
{
    if (is_word(o) && node_extra(node_a(o)) == 0 && node_c(node_a(o)) == NIL)
        err_str(BSTR("||"));
    else
        print_obj(o, true, err_putc);   /* err_putc: resident (bank.h 5) */
}

/* the operators' names, for a call written as one (eval.c cur_infix),
   in the order of the first primitives (prims.h) */
static const char *const op_names[P__FIRST_GENERAL] = {
    "+", "-", "*", "/", "-", "=", "<>", "<", ">", "<=", ">=",
};

BANKED_ENTRY void err_prim_name_impl(void)
{
    err_str(cur_infix && cur_prim < P__FIRST_GENERAL ? op_names[cur_prim]
                                                     : prim_name(cur_prim));
}
