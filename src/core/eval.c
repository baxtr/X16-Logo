/*
 * eval.c — the evaluator.
 *
 * A loop with two modes and an explicit stack in banked RAM, so a Logo
 * program can recurse thousands of levels deep without touching the
 * 6502's 256-byte hardware stack:
 *
 *   EVAL  evaluate the tree in `expr`
 *   RET   pop a continuation code and hand it the value in `val`
 *
 * Stack frames (top of stack on the right):
 *
 *   argument collection  [tree][v_0..v_i-1][K_ARG+i]   (input i pending)
 *   instruction list     [rem][K_SEQ_STMT | K_SEQ_RUN]
 *   procedure call       [old_0..old_k-1][prev_fp][prev_rp][proc][saved][binds][K_PROCRET+k]  <- fp
 *                        (+ K_NOVALUE when the frame's value isn't wanted)
 *   repeat               [prev_rp][count][i][trees][K_REPEAT]        <- rp
 *   catch                [prev_xp][tag][rp][prim][K_CATCH]           <- xp
 *   loop (prims/loops.c) [prev_xp][9 fields][prim][phase]            <- xp
 *   top level            [K_DONE]
 *
 * Variables use shallow dynamic binding: a binding node holds the current
 * value, and each procedure frame remembers the old values to restore when
 * it returns. `binds` is the list of input bindings of the procedure that
 * created the frame, and old_i is the value binds[i] had before the call.
 * Bindings saved later in the same frame (LOCAL, or a tail call to a
 * procedure with other inputs) go on the `saved` alist of
 * (binding . old value), allocated on the heap. Calls in tail position
 * (last instruction of a body, or the input to OUTPUT) reuse the caller's
 * frame.
 *
 * Every stack entry is a handle or a fixnum, so the GC can scan it blindly.
 */
#include "core/eval.h"
#include "core/evalint.h"
#include "core/error.h"
#include "core/heap.h"
#include "core/history.h"
#include "core/heapraw.h"
#include "core/number.h"
#include "core/parse.h"
#include "core/reader.h"
#include "core/repl.h"
#include "core/stack.h"
#include "core/word.h"
#include "prims/prims.h"
#include "services/turtle.h"
#include "services/motion.h"

/* The evaluator is resident and hot, so it uses the fast accessors that
   don't restore the RAM bank. Every public entry point below saves the
   caller's bank and restores it on the way out (see core/bank.h). */
#define spush  sraw_push
#define spop   sraw_pop
#define sget   sraw_get
#define sset   sraw_set
#define node_a hraw_a
#define node_b hraw_b
#define node_c hraw_c
#define node_tag hraw_tag
#define node_extra hraw_extra
/* heap.h's type tests call the bank-restoring node_tag; use raw ones */
#define is_tag(o, t) (is_node(o) && hraw_tag(o) == (t))
#define is_list(o) ((o) == NIL || is_tag((o), T_CONS))
#define is_word(o) is_tag((o), T_WORD)
#define node_set_a hraw_set_a
#define BANKSAFE __attribute__((noinline))

/* continuation codes and frame layout: core/evalint.h */

static obj expr, val;
static uint8_t stop_count;   /* steps until the next STOP key check */
uint16_t eval_fp = NONE, eval_rp = NONE;   /* evalint.h */
#define fp eval_fp
#define rp eval_rp
static bool eval_mode;

obj pargs[ARGS_MAX];
uint8_t pargc;
uint16_t cur_prim;   /* the running primitive: more than 256 of them */
uint8_t cur_infix;   /* cur_prim (an operator) was written as one */

uint16_t xp;   /* innermost loop or CATCH frame, 0 if none (eval.h) */

#define enc stack_enc   /* stack indices as fixnums (stack.h) */
#define dec stack_dec

/* ---- list -> trees cache (for RUN, IF, REPEAT lists) ----------------- */

/* Two-way set-associative: each list hashes to a set of two entries, and
   a miss replaces the one not used last. A direct-mapped cache lost too
   many lists to collisions (the same IF / FOR lists re-parsed over and
   over in a search). LC_SETS * 2 entries, 6 bytes each, in low RAM. */
#define LC_SETS 16
#define LC_SIZE (2 * LC_SETS)
static obj lc_list[LC_SIZE], lc_trees[LC_SIZE];
static uint16_t lc_gen[LC_SIZE];
static uint8_t lc_last[LC_SETS];   /* entry of the set used last: 0 or 1 */

static obj list_trees(obj list)
{
    if (list == NIL)
        return NIL;
    uint8_t set = (uint8_t)((list ^ (list >> 5)) & (LC_SETS - 1));
    uint8_t e = (uint8_t)(2 * set);
    for (uint8_t w = 0; w < 2; ++w)
        if (lc_list[e + w] == list && lc_gen[e + w] == defgen) {
            lc_last[set] = w;
            return lc_trees[e + w];
        }
    obj t = treeify_list(list);
    uint8_t w = (uint8_t)(lc_last[set] ^ 1);   /* replace the other one */
    lc_list[e + w] = list;
    lc_trees[e + w] = t;
    lc_gen[e + w] = defgen;
    lc_last[set] = w;
    return t;
}

/* list_trees for code in other banks (loops.c): FOR / WHILE / ... bodies
   are parsed once and reused each time the loop statement runs */
BANKSAFE obj eval_list_trees(obj list)
{
    uint8_t saved = mem_bank_get();
    obj t = list_trees(list);
    mem_bank_set(saved);
    return t;
}

void eval_gc_before(void)
{
    /* handles may be reused after a collection, so forget the cache */
    for (uint8_t i = 0; i < LC_SIZE; ++i)
        lc_list[i] = lc_trees[i] = NIL;
}

/* WAIT's numbers on the stack, as two fixnums of 14 bits (high first) */
static void wait_split(uint32_t v)
{
    spush(mkfix((int16_t)(v >> 14)));
    spush(mkfix((int16_t)(v & 0x3FFF)));
}

static uint32_t wait_join(uint16_t i)
{
    return (uint32_t)fixval(sget(i)) << 14 | (uint32_t)fixval(sget(i + 1));
}

/* [start][ticks] (2 fixnums each) at sp-4 .. sp-1: have ticks passed
   since start, across the clock's wrap (hal.h HAL_TICKS_WRAP)? */
static bool wait_over(void)
{
    uint32_t now = hal_ticks(), s = wait_join(sp - 4);
    return (now >= s ? now - s : now + HAL_TICKS_WRAP - s) >= wait_join(sp - 2);
}

/* WHEN handlers (services/when.c): when_sp is where the K_WHEN under
   the running handler is (NONE: none running). One runs at a time. The
   mark is checked, not trusted: a THROW out of a handler to an outer
   CATCH drops the stack below it without passing K_WHEN. */
static uint16_t when_sp = NONE;
/* set as a handler returns: the program's next instruction runs before
   another handler may start, so a handler that keeps firing (slower
   than its own EVERY, say) slows the program but can't stop it */
static bool when_skip;

static bool in_when(void)
{
    if (when_sp != NONE && sp > when_sp && sget(when_sp) == K_WHEN)
        return true;
    when_sp = NONE;
    return false;
}

BANKSAFE bool eval_in_when(void) { return in_when(); }

/* between instructions, ev_any set: the WHEN handler to run now, or NIL
   (none fired, one is running, or one just returned: when_skip) */
static __attribute__((noinline)) obj when_due(void)
{
    if (when_skip) {
        when_skip = false;
        return NIL;
    }
    if (in_when() || !when_poll(false))
        return NIL;
    return when_take();
}

void eval_gc_mark(void)
{
    for (uint8_t i = 0; i < WHEN_MAX; ++i)
        gc_mark(when_proc[i]);   /* the WHEN handlers' procedures */
    gc_mark(expr);
    gc_mark(val);
    gc_mark(err_last);
    gc_mark(rd_head);   /* an instruction read over several lines */
    gc_mark(err_line);
    gc_mark(ed_last);   /* the last contents EDIT was given (repl.c) */
    gc_mark(history);   /* command-line history (history.c) */
    gc_mark(poly_pts);  /* FILLED's points (services/turtle.c) */
    for (uint8_t i = 0; i < HAL_FILES; ++i)
        gc_mark(stream_name[i]);   /* open files' names (streams.c) */
    for (uint8_t i = 0; i < pargc; ++i)
        gc_mark(pargs[i]);
    for (uint8_t i = 0; i < 2 * TMPL_CACHE; ++i)
        gc_mark(tmpl_cache[i]);
    for (uint16_t i = 0; i < sp; ++i)
        gc_mark(sget(i));
}

/* ---- helpers --------------------------------------------------------- */

static void start_seq(obj trees, obj code)
{
    if (trees == NIL) {
        val = NOVALUE;
        eval_mode = false;
        return;
    }
    spush(cdr(trees));
    spush(code);
    expr = car(trees);
    eval_mode = true;
}

static bool in_alist(obj key, obj alist)
{
    for (; alist != NIL; alist = cdr(alist))
        if (car(car(alist)) == key)
            return true;
    return false;
}

static bool in_list(obj x, obj l)
{
    for (; l != NIL; l = cdr(l))
        if (car(l) == x)
            return true;
    return false;
}

/* Remember b's current value in the frame at fp, unless the frame already
   restores b. The alist lives in the frame, so it stays rooted. */
static void save_binding(obj b)
{
    if (in_list(b, sget(fp - F_BINDS)))
        return;
    obj saved = sget(fp - F_SAVED);
    if (in_alist(b, saved))
        return;
    sset(fp - F_SAVED, cons(cons(b, node_a(b)), saved));
}

/* Put back every value the frame at f (with k old values) saved. */
static void restore_frame(uint16_t f, uint8_t k)
{
    for (obj s = sget(f - F_SAVED); s != NIL; s = cdr(s)) {
        obj pr = car(s);
        if (car(pr) != NIL)   /* (NIL . owner): see note_owner */
            node_set_a(car(pr), cdr(pr));
    }
    uint16_t j = (uint16_t)(f - F_FIXED - k);
    for (obj b = sget(f - F_BINDS); b != NIL; b = cdr(b))
        node_set_a(car(b), sget(j++));
}

/* A statement-position tail call is reusing the frame at fp, whose
   procedure wants no value from it (K_NOVALUE). Remember that procedure
   in the frame, as a (NIL . proc) entry on its saved alist, so the error
   if a value arrives can name it, as UCBLogo does. */
static void note_owner(void)
{
    obj owner = sget(fp - F_PROC);
    obj saved = sget(fp - F_SAVED);
    for (obj s = saved; s != NIL; s = cdr(s))
        if (car(car(s)) == NIL) {
            node_set_b(car(s), owner);   /* rare: bank-safe setter */
            return;
        }
    sset(fp - F_SAVED, cons(cons(NIL, owner), saved));
}

/* ---- loop and CATCH frames (the xp chain, eval.h) ------------------- */

static uint8_t x_ctl(uint16_t x) { return prims[fixval(sget(x - 1))].ctl; }

/* the frame below x in the chain (frame sizes: eval.h) */
static uint16_t x_prev(uint16_t x)
{
    return dec(sget(XP_LINK(x, x_ctl(x))));
}

/* A procedure is ending, or a tail call reusing its frame at f: loop and
   CATCH frames above f are gone. Their bindings need nothing here - the
   procedure frame's saved alist restores them (eval_local). ASK and EACH
   put the told turtles back (their f1, loops.c). */
static __attribute__((noinline)) void drop_x(uint16_t f)
{
    while (xp > f) {
        if (x_ctl(xp) == CTL_ASK)
            turtles_set(sget(xp - 2), false);
        xp = x_prev(xp);
    }
}

/* bank-safe restore_frame, for unwind.c */
BANKSAFE void eval_restore_frame(uint16_t f, uint8_t k)
{
    uint8_t saved = mem_bank_get();
    restore_frame(f, k);
    mem_bank_set(saved);
}

/* After unwind.c ended a CATCH frame: CATCH's value is v. */
static void caught(obj v)
{
    val = v;
    pargc = 0;
    eval_mode = false;
}

/* Leave the frame at fp (sp == fp, its code popped; nk old values):
   restore its bindings and the caller's fp, rp and sp. */
static void pop_frame(uint8_t nk)
{
    uint16_t f = fp;
    if (xp > f)
        drop_x(f);
    restore_frame(f, nk);
    rp = dec(sget(f - F_PREV_RP));
    fp = dec(sget(f - F_PREV_FP));
    sp = (uint16_t)(f - F_FIXED - nk);
}

static obj as_runlist(obj x)
{
    if (is_list(x))
        return x;
    if (is_word(x) || num_is_number_obj(x))
        return cons(x, NIL);
    err_bad_input(x);
}

static bool truth(obj x)
{
    if (x == w_true)   /* what comparisons and predicates output */
        return true;
    if (x == w_false)
        return false;
    if (is_word(x)) {
        obj c = word_canon(x);
        if (c == w_true)
            return true;
        if (c == w_false)
            return false;
    }
    err_bad_input(x);
}

/* input i of call tree t with n inputs (see T_TCALL in obj.h) */
static obj call_arg(obj t, uint8_t n, uint8_t i)
{
    if (n <= 2)
        return i == 0 ? node_b(t) : node_c(t);
    obj l = node_b(t);
    while (i--)
        l = cdr(l);
    return car(l);
}

static bool is_output_call(obj tree)
{
    obj p = node_a(tree);
    return IS_FIX(p) && prims[fixval(p)].ctl == CTL_OUTPUT;
}

/* ---- procedure call -------------------------------------------------- */

static void user_call(obj proc)
{
    PROF(user_call);
    /* (gen . (binds . trees)) in c; checked here so a call with an
       up-to-date cache doesn't switch to the front-end bank */
    obj c = node_c(proc), cache;
    if (c != NIL && car(c) == mkfix((int16_t)defgen))
        cache = cdr(c);
    else
        cache = proc_cache(proc);
    PROTECT(cache);
    obj binds = car(cache);

    /* tail: 0 none, 1 the input to OUTPUT, 2 the last instruction. A
       ? or lambda template (PF_RUN) always gets its own frame, so OUTPUT
       inside it can find the procedure that ran it (CTL_OUTPUT). */
    uint8_t tail = 0;
    if (fp != NONE && !(node_extra(proc) & PF_RUN)) {
        obj top = sget(sp - 1);
        if (top >= K_ARG0 && top <= K_ARGLAST) {
            /* the (last) input to OUTPUT: nothing else happens in this frame */
            uint8_t i = (uint8_t)(top - K_ARG0);
            obj t = sget((uint16_t)(sp - 2 - i));
            if (i + 1 == (node_extra(t) & TC_NARGS) && is_output_call(t))
                tail = 1;
        } else {
            /* last instruction of the body (possibly inside RUN/IF lists) */
            uint16_t j = sp;
            while (j >= 2 && (sget(j - 1) == K_SEQ_STMT || sget(j - 1) == K_SEQ_RUN) &&
                   sget(j - 2) == NIL)
                j -= 2;
            if (j == fp + 1)
                tail = 2;
        }
    }

    if (tail) {
        /* a statement's value isn't wanted, unless the frame is a
           template's, whose last value is its output */
        if (tail == 2) {
            obj cur = sget(fp - F_PROC);
            /* a self tail call on a marked frame (a tail loop) changes
               nothing: skip the alist search */
            if (!(cur == proc && (sget(fp) & K_NOVALUE)) && !(node_extra(cur) & PF_RUN)) {
                note_owner();
                sset(fp, sget(fp) | K_NOVALUE);
            }
        }
        sp = fp + 1;
        if (xp > fp)   /* loops or CATCH in the frame being reused */
            drop_x(fp);
        rp = dec(sget(fp - F_PREV_RP));
        sset(fp - F_PROC, proc);
        /* a self tail call has the same binds: nothing new to save */
        if (binds != sget(fp - F_BINDS))
            for (obj b = binds; b != NIL; b = cdr(b))
                save_binding(car(b));
    } else {
        /* all pushes before any binding changes, so a stack overflow
           part way leaves nothing to undo */
        uint8_t k = 0;
        for (obj b = binds; b != NIL; b = cdr(b), ++k)
            spush(node_a(car(b)));
        spush(enc(fp));
        spush(enc(rp));
        spush(proc);
        spush(NIL);
        spush(binds);
        spush(K_PROCRET0 + k);
        fp = sp - 1;
    }
    uint8_t i = 0;
    for (obj b = binds; b != NIL; b = cdr(b))
        node_set_a(car(b), pargs[i++]);
    pargc = 0;
    UNPROTECT(1);
    /* templates (PF_RUN) pass their last value out, like RUN */
    start_seq(cdr(cache), (node_extra(proc) & PF_RUN) ? K_SEQ_RUN : K_SEQ_STMT);
}

/* Just after user_call of a PF_VAR procedure with missing optional
   inputs: run their MAKE "name default trees before the body. The body's
   sequence entry gets its whole list back (user_call took the first tree
   into expr) and the defaults run as a sequence on top of it. */
static __attribute__((noinline)) void run_defaults(obj pre, obj proc)
{
    obj trees = cdr(cdr(node_c(proc)));   /* cache (gen . (binds . trees)) */
    if (trees != NIL)
        sset(sp - 2, trees);
    start_seq(pre, K_SEQ_STMT);
}

/* ---- control primitives ---------------------------------------------- */


static void run_list(obj list)
{
    obj t = list_trees(as_runlist(list));
    pargc = 0;
    start_seq(t, K_SEQ_RUN);
}

/* Carry out loop action a (prims/loops.c). Returns the procedure to
   run on pargs for LA_CALL, else NIL. Out of line: two callers. */
static __attribute__((noinline)) obj loop_do(uint8_t a)
{
    if (a == LA_DONE) {
        pargc = 0;
        val = loop_arg;   /* NOVALUE, or ASK's value */
        eval_mode = false;
        return NIL;
    }
    spush(K_LOOP);   /* come back to loop_step afterwards */
    if (a == LA_CALL)
        return loop_arg;
    pargc = 0;
    start_seq(loop_arg, a == LA_BODY ? K_SEQ_STMT : K_SEQ_RUN);
    return NIL;
}

/* Runs control primitive ctl on pargs. Returns NIL, or for APPLY and
   INVOKE the procedure to run next on pargs (apply() loops on it, so
   user_call keeps a single call site and stays inlined). */
static obj control(uint8_t ctl)
{
    switch (ctl) {
    case CTL_RUN:
        run_list(pargs[0]);
        return NIL;

    case CTL_IF:
    case CTL_IFELSE: {
        bool c;
        if (pargc == 1) {
            /* IFTRUE / IFFALSE (IF needs 2 inputs): run the list if the
               last TEST agrees (prims/control.c) */
            c = test_get();
            pargs[1] = pargs[0];
        } else {
            c = truth(pargs[0]);
        }
        if (c)
            run_list(pargs[1]);
        else if (pargc == 3)
            run_list(pargs[2]);
        else {
            pargc = 0;
            val = NOVALUE;
            eval_mode = false;
        }
        return NIL;
    }

    case CTL_WAIT: {
        /* WAIT ticks: [start][ticks][K_WAIT], then the machine waits a
           frame per step (K_WAIT), running WHEN handlers in between the
           same way as between instructions. A WAIT inside a handler
           runs the same way: the machine never calls itself (llvm-mos
           keeps a non-recursive function's locals in static memory,
           so nesting it would clobber them). */
        num n;
        int32_t t;
        if (!num_of(pargs[0], &n) || !num_to_int(&n, &t) || t < 0)
            err_bad_input(pargs[0]);
        pargc = 0;
        val = NOVALUE;
        eval_mode = false;
        if (t > 0) {
            /* start and ticks as two 14-bit fixnums each (wait_split):
               up to 2^28 ticks, 51 days */
            if (t > 0xFFFFFFF)
                t = 0xFFFFFFF;
            wait_split(hal_ticks());
            wait_split((uint32_t)t);
            spush(K_WAIT);
        }
        return NIL;
    }

    case CTL_REPEAT: {
        /* REPEAT count list; FOREVER list (one input) has count -1 */
        int32_t count = -1;
        obj body = pargs[pargc - 1];
        if (pargc == 2) {
            num n;
            if (!num_of(pargs[0], &n) || !num_to_int(&n, &count))
                err_bad_input(pargs[0]);
            if (!is_list(body))
                err_bad_input(body);
            if (count <= 0 || body == NIL) {
                pargc = 0;
                val = NOVALUE;
                eval_mode = false;
                return NIL;
            }
        } else {
            body = as_runlist(body);
        }
        spush(enc(rp));
        spush(num_from_i32(count));
        spush(mkfix(1));
        obj t = list_trees(body);
        spush(t);
        spush(K_REPEAT);
        rp = sp - 1;
        pargc = 0;
        start_seq(t, K_SEQ_STMT);
        return NIL;
    }

    case CTL_FOR:
    case CTL_FOREACH:
    case CTL_WHILE:
    case CTL_ASK:
        return loop_do(loop_start(ctl));

    case CTL_APPLY:
    case CTL_INVOKE: {
        /* template.c puts the inputs in pargs and finds the procedure,
           checking its inputs */
        return template_setup(ctl == CTL_APPLY);
    }

    case CTL_STOP:
    case CTL_OUTPUT:
        if (fp == NONE) {
        outside:
            err_begin();
            err_code = 31;
            err_str("Can only use ");
            err_str(prim_name(cur_prim));
            err_str(" inside a procedure");
            err_throw();
        }
        val = ctl == CTL_OUTPUT ? pargs[0] : NOVALUE;
        /* OUTPUT inside a ? or lambda template is OUTPUT from the
           procedure that ran it, as in UCBLogo: leave template frames.
           If a template's own value was wanted (its caller is collecting
           an input), it ends without one instead, and the caller reports
           "apply didn't output to ...". STOP ends just the template. */
        while (ctl == CTL_OUTPUT && (node_extra(sget(fp - F_PROC)) & PF_RUN)) {
            uint8_t nk = K_NARGS(sget(fp));
            obj below = sget((uint16_t)(fp - F_FIXED - nk - 1));
            if (below >= K_ARG0 && below <= K_ARGLAST) {
                val = NOVALUE;
                break;
            }
            sp = fp;
            pop_frame(nk);
            if (fp == NONE)
                goto outside;
        }
        /* Likewise a CATCH whose value is wanted ends without one
           (UCBLogo: "catch didn't output to ..."). */
        if (ctl == CTL_OUTPUT && xp > fp && catch_wanted()) {
            caught(NOVALUE);
            return NIL;
        }
        pargc = 0;
        sp = fp + 1;
        if (xp > fp)
            drop_x(fp);
        eval_mode = false;
        return NIL;

    case CTL_CATCH:
        /* THROW shares the control code (prims.h has room for 16): its
           default number of inputs is 1, CATCH's 2 */
        if (prims[cur_prim].dflt == 1) {
            obj v = pargc == 2 ? pargs[1] : NOVALUE;
            throw_find();   /* returns only if a CATCH has the tag */
            caught(v);
            return NIL;
        }
    {
        /* Used as a command (a statement with more after it), its list
           runs as statements, so a value left over is an error inside
           the CATCH, as in UCBLogo; otherwise the list's value is
           CATCH's output. */
        obj top = sget(sp - 1);
        bool cmd = top == K_SEQ_STMT || (top == K_SEQ_RUN && sget(sp - 2) != NIL);
        catch_start();   /* the frame, then the list parsed inside it */
        pargc = 0;
        start_seq(catch_trees, cmd ? K_SEQ_STMT : K_SEQ_RUN);
        return NIL;
    }
    }
    return NIL;
}

/* Arithmetic and comparison on two small integers (in pargs[0..1]), done
   here without a bank switch. Returns false if the general primitive is
   needed. */
static inline __attribute__((always_inline)) bool fast_arith(uint8_t idx)
{
    obj a = pargs[0], b = pargs[1];
    if (!IS_FIX(a) || !IS_FIX(b))
        return false;
    int16_t x = fixval(a), y = fixval(b);
    if (idx >= P_EQUALP) {
        /* bit 0: x < y, bit 1: x == y, bit 2: x > y; one mask per operator
           in prims.h order: = <> < > <= >= */
        static const uint8_t accept[] = {2, 5, 1, 4, 3, 6};
        uint8_t c = x < y ? 1 : x == y ? 2 : 4;
        val = accept[idx - P_EQUALP] & c ? w_true : w_false;
    } else if (idx == P_SUM || idx == P_DIFFERENCE) {
        int16_t r = idx == P_SUM ? x + y : x - y;   /* fixnums: no overflow */
        val = r >= FIX_MIN && r <= FIX_MAX ? mkfix(r) : num_from_i32(r);
    } else if (idx == P_PRODUCT) {
        val = num_from_i32((int32_t)x * y);
    } else {
        return false;
    }
    eval_mode = false;
    return true;
}

/* A call whose inputs (at most two) are simple - numbers, quoted words
   and lists, variables - needs nothing of the evaluator stack: their
   values go straight into pargs. leaf_inputs evaluates t's inputs into
   pargs, left to right as the machine's collect loop does (so a variable
   without a value is reported the same way), and stops at the first
   input that is itself a call: it outputs that input's index (n if
   there was none) and leaves the call in leaf_call. The machine then
   carries on exactly as collect would at that point, so no input is
   read twice. Step 9b: leaf calls like `first :head`, `:n - 1`,
   `fput :x :l` are most calls in a typical program; this saves their
   stack traffic (a push and a read per input, the call tree's push and
   pop, each mapping a stack bank). */
static obj leaf_call;

#if defined(HAL_X16)
/* pargs[0..n-1] = the top n stack entries (core/raw_x16.s) */
void stack_pargs(uint8_t n);
#endif
static inline __attribute__((always_inline)) uint8_t leaf_inputs(obj t, uint8_t n)
{
    for (uint8_t i = 0; i < n; ++i) {
        obj x = i == 0 ? node_b(t) : node_c(t), v = x;
        if (is_node(x)) {
            switch (node_tag(x)) {
            case T_TCONST:
                v = node_a(x);
                break;
            case T_TVAR:
                v = node_a(node_a(x));
                if (v == UNBOUND)
                    err_no_value(node_b(x));
                break;
            case T_TCALL:
                leaf_call = x;
                return i;
            default:
                break;   /* a number */
            }
        }
        pargs[i] = v;
    }
    return n;
}

/* Every 256 instructions (and REPEAT rounds), see whether the STOP key
   was pressed: at most a few times a second, so it costs nothing
   measurable. Instruction boundaries are safe places to stop. */
static __attribute__((noinline)) void stop_check(void)
{
    if (hal_stop_key())
        err_stopped();
}

/* Collecting inputs is part of machine() below (label `collect`), not a
   function: it runs several times per Logo call, and as a separate C
   function its register save/restore cost more than the work itself. */

/* ---- the machine ----------------------------------------------------- */

static void machine(void)
{
    obj ca_tree, ca_rem = NIL;   /* call being collected; n > 2: list cursor */
    obj proc;                    /* procedure being applied */
    uint8_t ca_n, ca_i;          /* its number of inputs; next input */
    for (;;) {
        if (eval_mode) {
            obj e = expr;
            if (!is_node(e)) {
                val = e;
                eval_mode = false;
                continue;
            }
            switch (node_tag(e)) {
            case T_TCONST:
                val = node_a(e);
                break;
            case T_TVAR:
                val = node_a(node_a(e));
                if (val == UNBOUND)
                    err_no_value(node_b(e));
                break;
            case T_TCALL:
                ca_tree = e;
                ca_n = node_extra(e) & TC_NARGS;
                if (ca_n > 2) {
                    spush(e);
                    ca_i = 0;
                    goto collect;
                }
                ca_i = leaf_inputs(e, ca_n);
                if (ca_i == ca_n)
                    goto apply;   /* all simple: no stack used */
                /* input ca_i is a call: from here on as collect does it,
                   with the tree and the inputs so far on the stack */
                spush(e);
                if (ca_i)
                    spush(pargs[0]);
                spush(K_ARG0 + ca_i);
                expr = leaf_call;
                continue;   /* eval_mode is still true: evaluate it */
            default:
                val = e;   /* number */
                break;
            }
            eval_mode = false;
            continue;
        }

        obj k = spop();
        if (k >= K_ARG0 && k <= K_ARGLAST) {
            ca_i = (uint8_t)(k - K_ARG0);
            ca_tree = sget((uint16_t)(sp - 1 - ca_i));
            ca_n = node_extra(ca_tree) & TC_NARGS;
            if (val == NOVALUE)
                err_didnt_output(node_a(call_arg(ca_tree, ca_n, ca_i)), node_a(ca_tree));
            spush(val);
            ++ca_i;
            goto collect;
        }
        if (k >= K_PROCRET0) {   /* K_PROCRET.. is the highest code */
            /* sp == fp now (the code popped) */
            uint8_t nk = K_NARGS(k);
            if ((k & K_NOVALUE) && val != NOVALUE) {
                /* report it in the procedure that dropped the value */
                for (obj s = sget(fp - F_SAVED); s != NIL; s = cdr(s))
                    if (car(car(s)) == NIL)
                        sset(fp - F_PROC, cdr(car(s)));
                ++sp;   /* frame intact for eval_reset */
                err_dont_say(val);
            }
            pop_frame(nk);
            continue;
        }
        switch (k) {
        case K_DONE:
            return;

        case K_SEQ_STMT:
        case K_SEQ_RUN: {
            if (!--stop_count)
                stop_check();
            if (mt_any)   /* moving turtles left trails to draw (motion.h) */
                motion_drain();
            /* [rem][k]: k is popped; update rem in place and, if there is
               more to do, re-push k (its entry above sp is unchanged) */
            obj rem = sget(sp - 1);
            if (val != NOVALUE && (rem != NIL || k == K_SEQ_STMT))
                err_dont_say(val);
            if (ev_any && val == NOVALUE) {
                obj h = when_due();
                if (h != NIL) {
                    /* a WHEN handler fired: run it now, as a call of a
                       procedure of no inputs, then this step again */
                    ++sp;   /* k back on (its entry above sp is unchanged) */
                    spush(K_WHEN);
                    when_sp = sp - 1;
                    proc = h;
                    pargc = 0;
                    cur_infix = 0;
                    goto dispatch;
                }
            }
            if (rem != NIL) {
                sset(sp - 1, cdr(rem));
                ++sp;
                expr = car(rem);
                eval_mode = true;
            } else {
                --sp;
            }
            break;
        }


        case K_LOOP: {
            /* [frame][K_LOOP]: a loop's body, condition or template call
               is done; loops.c says what next */
            obj lp = loop_do(loop_step(val));
            if (lp != NIL) {
                proc = lp;
                cur_infix = 0;   /* FOREACH "sum ...: not an operator */
                goto dispatch;
            }
            break;
        }

        case K_WAIT: {
            /* [start][ticks] at sp-4 .. sp-1 (K_WAIT popped): one frame,
               until ticks have passed since start (time in handlers
               counts) */
            if (wait_over()) {
                sp -= 4;
                val = NOVALUE;
                break;
            }
            hal_wait_ticks(1);   /* (draws trails too) */
            ++sp;                /* K_WAIT back on */
            if (hal_stop_key())
                err_stopped();
            if (ev_any) {
                obj h = when_due();
                if (h != NIL) {
                    spush(K_WHEN);
                    when_sp = sp - 1;
                    proc = h;
                    pargc = 0;
                    cur_infix = 0;
                    goto dispatch;
                }
            }
            break;
        }

        case K_WHEN:
            /* a handler has returned: the next fired one may run (ev_any
               makes the next step look) */
            when_sp = NONE;
            val = NOVALUE;
            ev_any = 1;
            when_skip = true;
            break;

        case K_CATCH:
            /* [prev_xp][tag][rp][prim]: the list ended; its value (in
               val) is CATCH's */
            xp = dec(sget(sp - 4));
            sp -= 4;
            break;

        case K_REPEAT: {
            /* [prev_rp][count][i][trees] at sp-4 .. sp-1 */
            if (!--stop_count)   /* FOREVER [] runs no instructions */
                stop_check();
            num n;
            int32_t i, count;
            num_of(sget(sp - 2), &n);
            num_to_int(&n, &i);
            num_of(sget(sp - 3), &n);
            num_to_int(&n, &count);
            i = (int32_t)((uint32_t)i + 1);   /* FOREVER may run past 2^31 */
            if (i > count && count >= 0) {   /* count -1: FOREVER */
                rp = dec(sget(sp - 4));
                sp -= 4;
                val = NOVALUE;
            } else {
                sset(sp - 2, num_from_i32(i));
                obj t = sget(sp - 1);
                spush(K_REPEAT);
                start_seq(t, K_SEQ_STMT);
            }
            break;
        }

        default:
            err_simple(0, "Internal error: bad continuation");
        }
        continue;

    collect:
        /* Push the values of inputs ca_i.. of ca_tree (the tree and inputs
           0..ca_i-1 are already on the stack). Simple inputs - numbers,
           literals, variables - are evaluated on the spot; at the first
           nested call K_ARG+i is pushed and the machine evaluates that
           call. When all are in, apply the call. */
        if (ca_n > 2) {
            ca_rem = node_b(ca_tree);
            for (uint8_t j = 0; j < ca_i; ++j)
                ca_rem = cdr(ca_rem);
        }
        for (; ca_i < ca_n; ++ca_i) {
            obj x, v;
            if (ca_n <= 2) {
                x = ca_i == 0 ? node_b(ca_tree) : node_c(ca_tree);
            } else {
                x = car(ca_rem);
                ca_rem = cdr(ca_rem);
            }
            if (!is_node(x)) {
                v = x;
            } else {
                switch (node_tag(x)) {
                case T_TCONST:
                    v = node_a(x);
                    break;
                case T_TVAR:
                    v = node_a(node_a(x));
                    if (v == UNBOUND)
                        err_no_value(node_b(x));
                    break;
                case T_TCALL:
                    spush(K_ARG0 + ca_i);
                    expr = x;
                    eval_mode = true;
                    goto next;
                default:
                    v = x;   /* number */
                    break;
                }
            }
            spush(v);
        }
        /* all inputs in: move them to pargs, pop them and the tree */
#if defined(HAL_X16)
        stack_pargs(ca_n);   /* core/raw_x16.s */
#else
        for (uint8_t i = 0; i < ca_n; ++i)
            pargs[i] = sget((uint16_t)(sp - ca_n + i));
#endif
        sp -= (uint16_t)(ca_n + 1);

    apply:
        /* the inputs of ca_tree (ca_n of them) are in pargs: apply it */
        proc = node_a(ca_tree);
        if (IS_FIX(proc) && fixval(proc) < P__FIRST_GENERAL) {
            /* an operator primitive (+ - * / = ...): try the fixnum fast
               path; else note whether it was written as an operator, so
               an error can name it that way (error.c) */
            if (ca_n == 2 && fast_arith((uint8_t)fixval(proc)))
                continue;
            cur_infix = node_extra(ca_tree) & TC_INFIX;
        }
        pargc = ca_n;

    dispatch:
        /* run proc on pargs. The only call of user_call, so it stays
           inlined; APPLY and loops come back here with a procedure. */
        for (;;) {
            if (!IS_FIX(proc)) {
                obj pre = NIL;   /* defaults of missing optional inputs */
                if (node_extra(proc) & PF_VAR)
                    pre = vararg_setup(proc);
                user_call(proc);
                if (pre != NIL)
                    run_defaults(pre, proc);
                break;
            }
            cur_prim = (uint16_t)fixval(proc);
            const struct prim *p = &prims[cur_prim];
            if (p->ctl == CTL_NONE) {
                val = prim_call(p);
                pargc = 0;
                eval_mode = false;
                break;
            }
            cur_infix = 0;   /* not from a call tree written as 1 + 2 */
            proc = control(p->ctl);   /* APPLY, INVOKE, FOREACH: run proc */
            if (proc == NIL)
                break;
        }
    next:;
    }
}

/* ---- public interface ------------------------------------------------ */

void eval_init(void)
{
    sp = 0;
    xp = 0;
    fp = rp = NONE;
    expr = val = NIL;
    pargc = 0;
    when_sp = NONE;
}

/* At the prompt (repl.c): run a fired WHEN handler's procedure, as the
   machine does between instructions. The machine evaluates a call of it
   with no inputs (a one-node call tree), so user_call keeps its single,
   inlined call site. */
BANKSAFE void eval_call(obj proc)
{
    uint8_t saved = mem_bank_get();
    spush(K_DONE);
    spush(K_WHEN);
    when_sp = sp - 1;
    expr = node_new(T_TCALL, proc, NIL, NIL);   /* 0 inputs (extra 0) */
    eval_mode = true;
    machine();
    mem_bank_set(saved);
}

BANKSAFE void eval_line(obj tokens)
{
    uint8_t saved = mem_bank_get();
    PROTECT(tokens);
    obj trees = treeify_list(tokens);
    UNPROTECT(1);
    spush(K_DONE);
    start_seq(trees, K_SEQ_STMT);
    machine();
    mem_bank_set(saved);
}

BANKSAFE void eval_reset(void)
{
    uint8_t saved = mem_bank_get();
    unwind_to(0);
    eval_init();
    mem_bank_set(saved);
}

BANKSAFE bool eval_catch_error(void)
{
    uint8_t saved = mem_bank_get();
    bool found = catch_error();
    if (found)
        caught(NOVALUE);   /* CATCH "ERROR doesn't output */
    mem_bank_set(saved);
    return found;
}

BANKSAFE void eval_resume(void)
{
    uint8_t saved = mem_bank_get();
    machine();
    mem_bank_set(saved);
}

BANKSAFE obj eval_current_proc(void)
{
    uint8_t saved = mem_bank_get();
    obj p = fp == NONE ? NIL : sget(fp - F_PROC);
    mem_bank_set(saved);
    return p;
}

BANKSAFE void eval_local(obj word)
{
    if (fp == NONE)
        return;   /* at top level LOCAL has no effect */
    uint8_t saved = mem_bank_get();
    obj b = word_bind(word);
    if (b == NIL)
        err_bad_input(word);
    save_binding(b);
    node_set_a(b, UNBOUND);
    mem_bank_set(saved);
}

BANKSAFE obj eval_repcount(void)
{
    uint8_t saved = mem_bank_get();
    obj r = rp == NONE ? mkfix(-1) : sget(rp - 2);
    mem_bank_set(saved);
    return r;
}
