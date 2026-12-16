/* table.c — names and input counts of all primitives (resident). */
#include "prims/prims.h"
#include "prims/names.h"
#include "core/bank.h"
#include "core/error.h"
#include "core/heap.h"
#include "core/parse.h"
#include "core/number.h"
#include "core/printer.h"
#include "core/word.h"

/* The entries are in prims.def. MATH: functions in arith.c
   (BANK_ARITH); PRIM: data/logic/misc (BANK_PRIMS); CTRL: handled by
   the evaluator itself. The name itself is in bank BANK_NAMES; the
   table holds its offset there (names.h). */
#define MATH(n, f, d, lo, hi) {PN_OFFSET, f, d, lo, hi, CTL_NONE, BANK_ARITH},
#define PRIM(n, f, d, lo, hi) {PN_OFFSET, f, d, lo, hi, CTL_NONE, BANK_PRIMS},
#define CTRL(n, c, d, lo, hi) {PN_OFFSET, 0, d, lo, hi, c, 0},
#define TURT(n, f, d, lo, hi) {PN_OFFSET, f, d, lo, hi, CTL_NONE, BANK_TURTLE},
#define DAT2(n, f, d, lo, hi) {PN_OFFSET, f, d, lo, hi, CTL_NONE, BANK_DATA2},
#define LOOP(n, f, d, lo, hi) {PN_OFFSET, f, d, lo, hi, CTL_NONE, BANK_LOOPS},
#define REPL(n, f, d, lo, hi) {PN_OFFSET, f, d, lo, hi, CTL_NONE, BANK_REPL},
#define CTL9(n, f, d, lo, hi) {PN_OFFSET, f, d, lo, hi, CTL_NONE, BANK_CONTROL},
#define FLT(n, f, d, lo, hi) {PN_OFFSET, f, d, lo, hi, CTL_NONE, BANK_MATHS},
#define SND(n, f, d, lo, hi) {PN_OFFSET, f, d, lo, hi, CTL_NONE, BANK_SOUND},
#define G2(n, f, d, lo, hi) {PN_OFFSET, f, d, lo, hi, CTL_NONE, BANK_GRAPHICS2},   /* fill.c */
#define B10(n, f, d, lo, hi) {PN_OFFSET, f, d, lo, hi, CTL_NONE, BANK_MATHS},   /* streams.c */
#define WSP(n, f, d, lo, hi) {PN_OFFSET, f, d, lo, hi, CTL_NONE, BANK_WORKSPACE},
/* TRT: a turtle primitive run once per told turtle (far.c turtle_each) */
#define TRT(n, f, d, lo, hi) {PN_OFFSET, f, d, lo, hi, CTL_NONE, BANK_TURTLE_EACH},
/* W17: a primitive in BANK_WHEN (services/when.c) */
#define W17(n, f, d, lo, hi) {PN_OFFSET, f, d, lo, hi, CTL_NONE, BANK_PRIM_17},
/* MOT: a per-turtle primitive in BANK_MOTION (services/motion.c) */
#define MOT(n, f, d, lo, hi) {PN_OFFSET, f, d, lo, hi, CTL_NONE, BANK_MOTION_EACH},
#define B14(n, f, d, lo, hi) {PN_OFFSET, f, d, lo, hi, CTL_NONE, BANK_TURTLES},   /* tell.c */
#define INP(n, f, d, lo, hi) {PN_OFFSET, f, d, lo, hi, CTL_NONE, BANK_INPUT},     /* input.c */

const struct prim prims[] = {
#include "prims/prims.def"
};

const uint16_t nprims = sizeof prims / sizeof prims[0];

void prims_init(void)
{
    for (uint16_t i = 0; i < nprims; ++i) {
        obj b = word_bind(intern_cstr(prim_name(i)));
        node_set_b(b, mkfix(i));
    }
}

/* prim_name(i): primitive i's name, copied out of bank BANK_NAMES into
   a resident buffer, so any code may read it (banked code too, while
   its own bank is mapped). The buffer is reused by the next call. */
const char *prim_name(uint16_t i)
{
    static char name[PRIM_NAME_MAX + 1];
#if defined(HAL_X16) && !defined(LOGO_SELFTEST)
    bank_enter(BANK_NAMES);
#endif
    const char *s = (const char *)&prim_names + prims[i].name;
    uint8_t k = 0;
    while ((name[k] = s[k]) != 0)
        ++k;
#if defined(HAL_X16) && !defined(LOGO_SELFTEST)
    bank_leave();
#endif
    return name;
}

/* ---- helpers --------------------------------------------------------- */

/* default, minimum and maximum inputs of a primitive or procedure (for
   PF_VAR procedures from vinfo, see proc_define_impl in parse.c) */
__attribute__((noinline)) void procref_arity(obj p, uint8_t *dflt, uint8_t *min, uint8_t *max)
{
    if (IS_FIX(p)) {
        const struct prim *pr = &prims[fixval(p)];
        *dflt = pr->dflt;
        *min = pr->min;
        *max = pr->max;
        return;
    }
    uint8_t e = node_extra(p);
    if (!(e & PF_VAR)) {
        *dflt = *min = *max = e & PF_NARGS;
        return;
    }
    obj vinfo = car(proc_formals(p));
    uint16_t a = (uint16_t)fixval(car(vinfo));
    *min = (uint8_t)(a & 31);
    *dflt = (uint8_t)(a >> 5);
    *max = (uint8_t)fixval(car(cdr(vinfo)));
}

obj truth_obj(bool b) { return b ? w_true : w_false; }

bool arg_truth(uint8_t i)
{
    obj x = pargs[i];
    if (is_word(x)) {
        obj c = word_canon(x);
        if (c == w_true)
            return true;
        if (c == w_false)
            return false;
    }
    err_bad_input(x);
}

int32_t arg_int(uint8_t i)
{
    num n;
    int32_t v;
    if (!num_of(pargs[i], &n) || !num_to_int(&n, &v))
        err_bad_input(pargs[i]);
    return v;
}

static char *pt_buf;
static uint8_t pt_len;
static void pt_putc(char c)   /* resident: print_obj calls it (bank.h 5) */
{
    if (pt_len < 255)
        pt_buf[pt_len++] = c;
}

uint8_t print_text(obj x, char *buf)
{
    pt_buf = buf;
    pt_len = 0;
    print_obj(x, false, pt_putc);
    buf[pt_len] = 0;
    return pt_len;
}

bool quiet_arg(uint8_t i)
{
    if (pargc <= i || pargs[i] == NIL)
        return false;
    if (!is_word(pargs[i]) || word_canon(pargs[i]) != word_canon(intern_cstr("quiet")))
        err_bad_input(pargs[i]);
    return true;
}

char *file_name_arg(uint8_t i)
{
    obj x = pargs[i];
    if (!is_word(x))
        err_bad_input(x);
    uint8_t n = word_text(x, txt_b);
    if (n == 0 || n > HAL_NAME_MAX)
        err_bad_input(x);
    return txt_b;
}

uint8_t arg_text(uint8_t i, char *buf)
{
    obj x = pargs[i];
    if (!is_wordlike(x))
        err_bad_input(x);
    return obj_text(x, buf);
}

obj arg_list(uint8_t i)
{
    if (!is_list(pargs[i]))
        err_bad_input(pargs[i]);
    return pargs[i];
}
