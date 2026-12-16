/*
 * loops.c — FOR FOREACH WHILE UNTIL DO.WHILE DO.UNTIL (Step 5d).
 * Runs from code bank BANK_LOOPS, entered through loop_start and
 * loop_step (far.c) from the evaluator.
 *
 * UCBLogo writes these in Logo; here they are control primitives, like
 * REPEAT, because loops in Logo itself are slow on an 8 MHz 6502. The
 * behaviour follows UCBLogo 6.2.5 (docs/UCBLOGO.md):
 *  - FOR, WHILE, ... run their instruction lists in the caller's
 *    context, so STOP and OUTPUT there act on the procedure;
 *  - FOREACH calls its template like APPLY: STOP in it ends that call
 *    (skips to the next item), OUTPUT outputs from the procedure;
 *  - a body or template that leaves a value is an error;
 *  - FOR's variable and FOREACH's # are local to the loop.
 *
 * Each loop is one frame on the evaluator stack, below a K_LOOP code
 * (eval.c). After each piece of work the evaluator calls loop_step,
 * which says what to do next (LA_* in prims.h): run the body (loop_arg
 * = instruction trees), evaluate an expression (loop_arg = its trees),
 * call a procedure on pargs (loop_arg = procref), or stop.
 *
 * Frame (top of stack on the right), FRAME entries:
 *   [prev_xp][f7][f0][f6][f5][f4][f3][f2][f1][prim][phase]
 * The frame is on the evaluator's chain of loop and CATCH frames (xp,
 * eval.h), so THROW and errors can put back what it changed (eval.c
 * x_undo reads FOR's f1/f2 and FOREACH's f4/f5, f0/f7 by position).
 *   FOR:     f1 variable binding, f2 its old value, f3 current value,
 *            f4 end, f5 step, f6 control members still to evaluate
 *            (as UCBLogo: [var start end step], each member run on its
 *            own, the step only if there are exactly four members),
 *            f0 body trees, f7 the body as given
 *   WHILE..: f1 condition trees, f2 body trees, f3 1 to stop when the
 *            condition is true (UNTIL), f4 the condition as given,
 *            f7 the body as given
 * Instruction lists are parsed when first run, as UCBLogo does (a body
 * that never runs can't give an error).
 *   FOREACH: f1 template, f2 data lists (a private list of lists),
 *            f3 count (#), f4 binding of #, f5 its old value, f6 n,
 *            f0 binding of ?REST (the rest of the first data list; a
 *            list of characters for a word), f7 its old value
 *   ASK, EACH (Step 8c; several turtles): f1 the told turtles before
 *            (as WHO gives them; put back at the end, and by x_undo in
 *            unwind.c and drop_x in eval.c on THROW, errors, STOP and
 *            OUTPUT), f2 the list's trees, f7 the list as given,
 *            f3 EACH: the turtles still to run it
 */
#if defined(HAL_X16)
#pragma clang section text = ".bank8.text" rodata = ".bank8.rodata"
#endif

#include "core/bank.h"
#include "core/error.h"
#include "core/eval.h"
#include "core/heap.h"
#include "core/number.h"
#include "core/parse.h"
#include "core/printer.h"
#include "core/stack.h"
#include "core/word.h"
#include "prims/prims.h"
#include "services/turtle.h"

obj template_prepare(obj t, uint8_t n);   /* template.c, same bank */

obj loop_arg;   /* trees or procref for the evaluator (see LA_*) */

#define FRAME LOOP_FRAME   /* eval.h: unwind.c walks these frames too */
/* field i of the frame (0 = phase, 1 = prim, 2.. = f1..; 8 = f0, 9 = f7,
   10 = the previous xp) */
#define FIELD(i) ((uint16_t)(sp - 1 - (i)))
#define PHASE  0
#define PRIM   1
#define F1 2
#define F2 3
#define F3 4
#define F4 5
#define F5 6
#define F6 7
#define F0 8
#define F7 9
#define XPREV 10

enum {
    PH_FOR_EXPR = 1,   /* evaluating start / end / step                */
    PH_FOR_BODY,       /* body done: advance                           */
    PH_COND,           /* WHILE..: condition evaluated                 */
    PH_BODY,           /* WHILE..: body done                           */
    PH_EACH,           /* FOREACH: template call done (or starting)    */
    PH_ASK,            /* ASK: the list has run                         */
    PH_TURTLE_EACH,    /* EACH: one turtle has run the list (or starting) */
};

static obj get(uint8_t i) { return sget(FIELD(i)); }
static void put(uint8_t i, obj v) { sset(FIELD(i), v); }

/* the trees in field i, parsed from field raw the first time */
static obj trees(uint8_t i, uint8_t raw)
{
    obj t = get(i);
    if (t == NIL && get(raw) != NIL) {
        t = eval_list_trees(get(raw));   /* cached across loop starts */
        put(i, t);
    }
    return t;
}

static obj as_list(obj x);
static uint8_t for_value(obj v);
static uint8_t finish(uint8_t ph);

/* The next FOR control member (start, end, step), run as UCBLogo does.
   A number or :variable is used as it is; a list is evaluated from the
   evaluator's parse cache (the member is part of the FOR line, so the
   same list each time the FOR runs); any other word is parsed afresh. */
static uint8_t next_expr(void)
{
    obj ms = get(F6);
    obj m = car(ms);
    put(F6, cdr(ms));
    if (IS_FIX(m) || is_tag(m, T_INT) || is_tag(m, T_FLOAT))
        return for_value(m);
    if (is_word(m) && (node_extra(m) & WF_COLON)) {
        obj b = word_find_bind(node_c(m));
        if (b == NIL || node_a(b) == UNBOUND)
            err_no_value(node_c(m));
        return for_value(node_a(b));
    }
    loop_arg = is_list(m) ? eval_list_trees(m) : treeify_list(as_list(m));
    return LA_EXPR;
}

static obj as_list(obj x)
{
    if (is_list(x))
        return x;
    if (is_wordlike(x))
        return cons(x, NIL);
    err_bad_input(x);
}

/* ---- FOR ------------------------------------------------------------- */

static bool for_more(void)
{
    num cur, end, step;
    num_of(get(F3), &cur);
    num_of(get(F4), &end);
    num_of(get(F5), &step);
    int8_t c = num_cmp(&cur, &end);
    num zero = {false, 0, 0};
    return num_cmp(&step, &zero) < 0 ? c >= 0 : c <= 0;
}

static uint8_t for_test(void)
{
    if (!for_more())
        return LA_DONE;
    node_set_a(get(F1), get(F3));
    put(PHASE, mkfix(PH_FOR_BODY));
    loop_arg = trees(F0, F7);
    return LA_BODY;
}

static void num_add(num *a, const num *b)
{
    if (!a->isf && !b->isf) {
        int32_t s = a->i + b->i;
        if ((b->i >= 0) == (s >= a->i)) {   /* no overflow */
            a->i = s;
            return;
        }
    }
    a->f = num_tof(a) + num_tof(b);
    a->isf = true;
}

/* the value v of a FOR control member: store start, end, step in turn
   (f3, f4, f5), then evaluate the next member or start the loop */
static uint8_t for_value(obj v)
{
    num n;
    if (v == NOVALUE || !num_of(v, &n))
        err_bad_input(v == NOVALUE ? pargs[0] : v);
    v = num_make(&n);
    uint8_t slot = get(F3) == NIL ? F3 : get(F4) == NIL ? F4 : F5;
    put(slot, v);
    if (get(F6) != NIL)
        return next_expr();
    if (slot == F4) {   /* no step: 1, or -1 counting down */
        num s, e;
        num_of(get(F3), &s);
        num_of(get(F4), &e);
        put(F5, mkfix(num_cmp(&s, &e) > 0 ? -1 : 1));
    }
    uint8_t a = for_test();
    return a == LA_DONE ? finish(PH_FOR_EXPR) : a;
}

/* ---- the loops ------------------------------------------------------- */

static bool cond_true(obj v)
{
    if (v != NOVALUE && is_word(v)) {
        obj c = word_canon(v);
        if (c == w_true)
            return true;
        if (c == w_false)
            return false;
    }
    err_bad_input(v == NOVALUE ? get(F4) : v);   /* the condition as given */
}

/* end of a loop: put back what it changed and drop its frame */
static uint8_t finish(uint8_t ph)
{
    if (ph == PH_FOR_EXPR || ph == PH_FOR_BODY)
        node_set_a(get(F1), get(F2));
    else if (ph == PH_EACH) {
        node_set_a(get(F4), get(F5));
        node_set_a(get(F0), get(F7));
    } else if (ph >= PH_ASK)
        turtles_set(get(F1), false);   /* the told turtles as before */
    xp = stack_dec(get(XPREV));
    sp -= FRAME;
    loop_arg = NOVALUE;   /* the loop's value (eval.c loop_do) */
    return LA_DONE;
}

/* What to do next, given the value v of the work just done (the K_LOOP
   code is already popped, so the frame is at the top). */
BANKED_ENTRY uint8_t loop_step_impl(obj v)
{
    uint8_t ph = (uint8_t)fixval(get(PHASE));
    cur_prim = (uint16_t)fixval(get(PRIM));   /* for error messages */
    uint8_t a;
    switch (ph) {
    case PH_FOR_EXPR:
        return for_value(v);
    case PH_FOR_BODY: {
        num cur, step;
        num_of(get(F3), &cur);
        num_of(get(F5), &step);
        num_add(&cur, &step);
        put(F3, num_make(&cur));
        a = for_test();
        break;
    }
    case PH_COND: {
        bool go = cond_true(v);
        if (get(F3) != NIL)   /* UNTIL, DO.UNTIL */
            go = !go;
        if (!go) {
            a = LA_DONE;
            break;
        }
        put(PHASE, mkfix(PH_BODY));
        loop_arg = trees(F2, F7);
        return LA_BODY;
    }
    case PH_BODY:
        put(PHASE, mkfix(PH_COND));
        loop_arg = trees(F1, F4);
        return LA_EXPR;
    case PH_ASK:
        /* the list's value (or none) is ASK's, as RUN's is RUN's */
        finish(ph);
        loop_arg = v;
        return LA_DONE;
    case PH_TURTLE_EACH: {
        obj rest = get(F3);
        if (rest == NIL) {
            a = LA_DONE;
            break;
        }
        put(F3, cdr(rest));
        turtles_set(car(rest), false);   /* WHO is this one, a number */
        loop_arg = trees(F2, F7);
        return LA_BODY;
    }
    default: {   /* PH_EACH */
        if (v != NOVALUE)
            err_dont_say(v);
        uint8_t n = (uint8_t)fixval(get(F6));
        obj lists = get(F2);
        if (car(lists) == NIL) {
            a = LA_DONE;
            goto done;
        }
        for (obj l = lists; l != NIL; l = cdr(l))
            if (car(l) == NIL)
                err_bad_input(NIL);   /* lists of different lengths */
        uint8_t i = 0;
        for (obj l = lists; l != NIL; l = cdr(l)) {
            obj d = car(l);
            pargs[i++] = car(d);
            node_set_a(l, cdr(d));   /* our own list: advance in place */
        }
        pargc = n;
        obj count = mkfix((int16_t)(fixval(get(F3)) + 1));
        put(F3, count);
        node_set_a(get(F4), count);              /* # */
        node_set_a(get(F0), car(get(F2)));       /* ?REST */
        loop_arg = template_prepare(get(F1), n);
        return LA_CALL;
    }
    }
done:
    if (a == LA_DONE)
        return finish(ph);
    return a;
}

/* Start loop `ctl` on pargs: push its frame and say what to do first. */
BANKED_ENTRY uint8_t loop_start_impl(uint8_t ctl)
{
    spush(stack_enc(xp));
    for (uint8_t i = 1; i < FRAME; ++i)
        spush(NIL);
    put(PRIM, mkfix(cur_prim));
    xp = sp - 1;   /* on the chain before anything can go wrong */
    switch (ctl) {
    case CTL_FOR: {
        obj c = pargs[0];
        if (!is_cons(c) || !is_word(car(c)))
            err_bad_input(c);
        obj b = word_bind(car(c));
        if (b == NIL)
            err_bad_input(c);
        put(F1, b);
        put(F2, node_a(b));
        /* local to the loop: also put back if the procedure ends inside
           it (STOP, OUTPUT); keeps its value until the first round */
        eval_local(car(c));
        node_set_a(b, get(F2));
        put(F7, as_list(pargs[1]));
        obj m = cdr(c);   /* start end [step] */
        uint16_t nm = list_length(m);
        if (nm < 2)
            err_bad_input(c);
        if (nm != 3)
            m = cons(car(m), cons(car(cdr(m)), NIL));   /* no step */
        put(F6, m);
        put(PHASE, mkfix(PH_FOR_EXPR));
        return next_expr();
    }
    case CTL_FOREACH: {
        uint8_t n = (uint8_t)(pargc - 1);
        lbuild lb;
        lb_init(&lb);
        PROTECT(lb.head);
        for (uint8_t i = 0; i < n; ++i) {
            obj d = pargs[i];
            if (is_wordlike(d)) {
                /* a word: a list of its characters */
                uint8_t len = obj_text(d, txt_a);
                lbuild cl;
                lb_init(&cl);
                PROTECT(cl.head);
                for (uint8_t k = 0; k < len; ++k)
                    lb_add(&cl, word_from_text(txt_a + k, 1));
                UNPROTECT(1);
                d = cl.head;
            } else if (!is_list(d)) {
                err_bad_input(d);
            }
            lb_add(&lb, d);
        }
        put(F2, lb.head);
        UNPROTECT(1);
        put(F1, pargs[n]);
        obj hash = word_bind(intern("#", 1));
        put(F4, hash);
        put(F5, node_a(hash));
        eval_local(intern("#", 1));   /* see FOR */
        node_set_a(hash, get(F5));
        obj rest = word_bind(intern("?rest", 5));
        put(F0, rest);
        put(F7, node_a(rest));
        eval_local(intern("?rest", 5));
        node_set_a(rest, get(F7));
        put(F3, mkfix(0));
        put(F6, mkfix(n));
        put(PHASE, mkfix(PH_EACH));
        return loop_step_impl(NOVALUE);
    }
    case CTL_ASK: {
        /* ASK turtles list: run the list with those turtles told, in
           step (each instruction for each, as prim_call runs turtle
           primitives); it may output. EACH list: each told turtle in
           turn runs the whole list. Both put the told turtles back. */
        put(F1, turtles_who());
        if (pargc == 2) {
            turtles_set(pargs[0], false);
            put(F7, as_list(pargs[1]));
            put(PHASE, mkfix(PH_ASK));
            loop_arg = trees(F2, F7);
            return LA_EXPR;
        }
        put(F7, as_list(pargs[0]));
        obj w = get(F1);
        put(F3, is_list(w) ? w : cons(w, NIL));   /* WHO's list is new: ours */
        put(PHASE, mkfix(PH_TURTLE_EACH));
        return loop_step_impl(NOVALUE);
    }
    default: {   /* WHILE UNTIL: condition, body; DO.WHILE DO.UNTIL: body, condition */
        /* the four share CTL_WHILE; the name says which: "do." first
           runs the body first, and "until" (after any "do.") loops
           until the condition is true */
        const char *name = prim_name(cur_prim);
        bool body_first = name[0] == 'd';
        bool until = name[body_first ? 3 : 0] == 'u';
        obj cond = pargs[body_first ? 1 : 0], body = pargs[body_first ? 0 : 1];
        put(F4, as_list(cond));
        put(F7, as_list(body));
        if (until)
            put(F3, mkfix(1));
        if (body_first) {
            put(PHASE, mkfix(PH_BODY));
            loop_arg = trees(F2, F7);
            return LA_BODY;
        }
        put(PHASE, mkfix(PH_COND));
        loop_arg = trees(F1, F4);
        return LA_EXPR;
    }
    }
}
