/* when.c — WHEN handlers (Step 9d): run a list when something happens.
 *
 *   WHEN [touching 1 2] [setspeed 0 print "crash]
 *   WHEN [touching 1 2] []      removes it;  CLEARWHENS removes all
 *   WHENS                       [[condition instructions] ...]
 *
 * Conditions (EVK_* in motion.h):
 *   [touching a b]  turtles a and b overlap (16x16 sprite boxes, shown)
 *   [touching a]    turtle a overlaps any other shown turtle
 *   [edge a]        an edge stopped moving turtle a (FENCE, or WINDOW's
 *                   limit)
 *   [every n]       every n frames (60 = a second)
 *   [click]         a mouse button was pressed
 *   [key]           a key is waiting (each time: the handler reads one
 *                   with READCHAR; not at the prompt, where the keys
 *                   are yours, so a key handler can't lock you out)
 *   [over a c]      the pixel under turtle a's centre is colour c
 *   [ontile a n]    turtle a's centre is in a cell holding tile n
 *                   (Step 9e; services/tiles.c)
 * The first five are checked by the 60 Hz interrupt (x16/motion.s
 * events; services/motion_res.c on the host), so nothing is missed
 * while Logo is busy; KEY, OVER and ONTILE by the Logo side, once a frame
 * (when_poll). A handler fires as its condition becomes true (EVERY,
 * CLICK and KEY each time); it runs once per firing.
 *
 * Running (eval.c): between instructions, in each frame of WAIT, and
 * at the prompt (repl.c), the lowest-numbered fired handler runs as a
 * call of a procedure of no inputs (when_proc[h]; its name, for errors,
 * is the list [WHEN condition]), one at a time. STOP ends it. Only
 * WHEN ... [] and CLEARWHENS remove handlers (Tim: a live system; an
 * error in a handler stops the program and the handler stays).
 *
 * The table of handlers is in bank 5 (motion.h EV_*), next to the
 * motion table, for the interrupt; the procedures are here, resident
 * (GC roots: eval.c). Code bank BANK_WHEN (17).
 */
#if defined(HAL_X16)
#pragma clang section text = ".bank17.text" rodata = ".bank17.rodata"
#endif

#include "core/bank.h"
#include "core/error.h"
#include "core/heap.h"
#include "core/number.h"
#include "core/parse.h"
#include "core/word.h"
#include "hal/hal.h"
#include "prims/prims.h"
#include "services/motion.h"
#include "services/tiles.h"

obj when_proc[WHEN_MAX];   /* resident: GC roots (eval.c eval_gc_mark) */
uint8_t gfx_read_far(int16_t x, int16_t y);   /* far.c */

/* a handler's table entry (fields EV_KIND..EV_FIRE, one copy) */
struct ev {
    uint8_t kind, a, b;
    uint16_t n, count;
    uint8_t st, fire;
} __attribute__((packed));

static void get_ev(uint8_t h, struct ev *e) { mt_xfer(h, EV_KIND, 9, (uint8_t *)e, MT_READ); }

/* is x the word w (case ignored)? */
static bool is_w(obj x, const char *w) { return is_word(x) && word_canon(x) == word_canon(intern_cstr(w)); }

/* a turtle number 1..TURTLES as an index 0..31; else the condition is bad */
static uint8_t turtle_of(obj x, obj cond)
{
    num n;
    int32_t v;
    if (!num_of(x, &n) || !num_to_int(&n, &v) || v < 1 || v > MT_N)
        err_bad_input(cond);
    return (uint8_t)(v - 1);
}

/* the condition list as a table entry (kind, a, b, n); errors name it */
static void parse(obj c, struct ev *e)
{
    *e = (struct ev){0};
    if (!is_list(c) || c == NIL)
        err_bad_input(c);
    obj w = car(c), r = cdr(c);
    uint8_t args = 0;
    for (obj l = r; l != NIL; l = cdr(l))
        ++args;
    if (is_w(w, BSTR("touching")) && (args == 1 || args == 2)) {
        e->kind = args == 2 ? EVK_TOUCH2 : EVK_TOUCH1;
        e->a = turtle_of(car(r), c);
        if (args == 2) {
            e->b = turtle_of(car(cdr(r)), c);
            if (e->b == e->a)
                err_bad_input(c);
        }
    } else if (is_w(w, BSTR("edge")) && args == 1) {
        e->kind = EVK_EDGE;
        e->a = turtle_of(car(r), c);
    } else if (is_w(w, BSTR("over")) && args == 2) {
        e->kind = EVK_OVER;
        e->a = turtle_of(car(r), c);
        num n;
        int32_t v;
        if (!num_of(car(cdr(r)), &n) || !num_to_int(&n, &v) || v < 0 || v > 255)
            err_bad_input(c);
        e->b = (uint8_t)v;
    } else if (is_w(w, BSTR("every")) && args == 1) {
        e->kind = EVK_EVERY;
        num n;
        int32_t v;
        if (!num_of(car(r), &n) || !num_to_int(&n, &v) || v < 1 || v > 65535)
            err_bad_input(c);
        e->n = (uint16_t)v;
    } else if (is_w(w, BSTR("click")) && !args) {
        e->kind = EVK_CLICK;
    } else if (is_w(w, BSTR("key")) && !args) {
        e->kind = EVK_KEY;
    } else if (is_w(w, BSTR("ontile")) && args == 2) {
        e->kind = EVK_ONTILE;   /* turtle a's centre in a cell with tile n */
        e->a = turtle_of(car(r), c);
        num n;
        int32_t v;
        if (!num_of(car(cdr(r)), &n) || !num_to_int(&n, &v) || v < 1 || v > TILES)
            err_bad_input(c);
        e->b = (uint8_t)v;
    } else {
        err_bad_input(c);
    }
}

/* ev_on / ev_logo: which checkers have work (motion.h) */
static void flags(void)
{
    uint8_t on = 0, logo = 0;
    for (uint8_t h = 0; h < WHEN_MAX; ++h) {
        uint8_t k = mt_get(EV_KIND, h);
        if (k >= EVK_KEY)
            logo = 1;
        else if (k)
            on = 1;
    }
    ev_on = on;
    ev_logo = logo;
    if (on || logo)
        motion_irq_start();   /* the dispatcher runs the checks */
}

static void drop(uint8_t h)
{
    mt_set(EV_KIND, h, EVK_NONE);
    when_proc[h] = NIL;
}

/* WHEN condition instructions */
obj p_when(void)
{
    obj c = pargs[0], l = pargs[1];
    if (!is_list(l))
        err_bad_input(l);
    struct ev e, t;
    parse(c, &e);
    int8_t h = -1, spare = -1;
    for (uint8_t i = 0; i < WHEN_MAX; ++i) {   /* the same condition again? */
        get_ev(i, &t);
        if (!t.kind) {
            if (spare < 0)
                spare = (int8_t)i;
        } else if (t.kind == e.kind && t.a == e.a && t.b == e.b && t.n == e.n) {
            h = (int8_t)i;
        }
    }
    if (l == NIL) {   /* WHEN condition []: remove it */
        if (h >= 0)
            drop((uint8_t)h);
        flags();
        return NOVALUE;
    }
    if (h < 0)
        h = spare;
    if (h < 0)
        err_simple(0, BSTR("Too many WHENs (16)"));
    /* its procedure: no inputs, one line (the instructions), named
       [WHEN condition] for error messages (error.c err_procref) */
    obj name = cons(c, NIL);
    PROTECT(name);
    name = cons(intern_cstr(BSTR("WHEN")), name);
    PROTECT(name);
    obj fb = cons(l, NIL);
    fb = cons(NIL, cons(fb, NIL));
    PROTECT(fb);
    obj p = node_new(T_PROC, name, fb, NIL);
    UNPROTECT(3);
    when_proc[h] = p;
    /* the table: kind last, so the checker never sees half an entry */
    e.st = 0;
    e.fire = 0;
    e.count = e.kind == EVK_CLICK ? ms_clicks : 0;   /* earlier presses don't count */
    uint8_t kind = e.kind;
    e.kind = EVK_NONE;
    mt_xfer((uint8_t)h, EV_KIND, 9, (uint8_t *)&e, MT_WRITE);
    mt_set(EV_KIND, (uint8_t)h, kind);
    flags();
    return NOVALUE;
}

/* CLEARWHENS: no handlers */
obj p_clearwhens(void)
{
    for (uint8_t h = 0; h < WHEN_MAX; ++h)
        drop(h);
    flags();
    return NOVALUE;
}

/* WHENS: [[condition instructions] ...] in table order */
obj p_whens(void)
{
    lbuild lb;
    lb_init(&lb);
    PROTECT(lb.head);
    for (uint8_t h = 0; h < WHEN_MAX; ++h) {
        obj p = when_proc[h];
        if (p == NIL)
            continue;
        obj pair = cons(car(proc_lines(p)), NIL);   /* the instructions */
        pair = cons(car(cdr(node_a(p))), pair);     /* the condition */
        lb_add(&lb, pair);
    }
    UNPROTECT(1);
    return lb.head;
}

/* ev_any is set: do the Logo side's checks (KEY unless at the prompt,
   OVER), and say whether any handler has fired */
BANKED_ENTRY bool when_poll_impl(bool at_prompt)
{
    if (!ev_any)
        return false;
    ev_any = 0;
    bool any = false;
    for (uint8_t h = 0; h < WHEN_MAX; ++h) {
        struct ev e;
        get_ev(h, &e);
        if (e.kind >= EVK_KEY) {
            uint8_t now = 0;
            if (e.kind == EVK_KEY) {
                now = !at_prompt && con_keyp();
            } else {
                struct {
                    int16_t x, y;
                    uint8_t vis;
                } __attribute__((packed)) s;
                mt_xfer(e.a, SP_XL, 5, (uint8_t *)&s, MT_READ);
                if (e.kind == EVK_OVER)
                    now = s.vis && gfx_read_far(s.x, s.y) == e.b;   /* (gfx_read is bank 13's) */
                else   /* ONTILE: the 8x8 cell its centre is in (shown or not) */
                    now = tile_at(s.x >> 3, s.y >> 3) == e.b;
            }
            /* KEY fires every time a key is waiting, not just as one
               arrives: keys typed ahead wait in the keyboard queue and
               the handler reads one each time (it must, or it runs
               again at once) */
            if (now && (!e.st || e.kind == EVK_KEY))
                mt_set(EV_FIRE, h, e.fire = 1);
            mt_set(EV_ST, h, now);
        }
        any |= e.kind && e.fire;
    }
    return any;
}

/* the next handler to run: the lowest-numbered one fired (its firing
   taken), or NIL */
BANKED_ENTRY obj when_take_impl(void)
{
    for (uint8_t h = 0; h < WHEN_MAX; ++h)
        if (when_proc[h] != NIL && mt_get(EV_FIRE, h)) {
            mt_set(EV_FIRE, h, 0);
            return when_proc[h];
        }
    return NIL;
}
