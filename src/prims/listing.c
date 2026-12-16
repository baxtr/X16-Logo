/*
 * listing.c — the workspace: what is defined, listing it, erasing it.
 * Code bank BANK_WORKSPACE (12).
 *
 *   PROCEDURES NAMES PLISTS CONTENTS   contents lists, sorted by name
 *   PRIMITIVES                         the built-in names, sorted
 *   PROCEDUREP PRIMITIVEP DEFINEDP     what a word names
 *   TEXT                               a procedure as data (DEFINE and
 *                                      COPYDEF: define.c, bank 6)
 *   PO POALL POPS PONS POPLS POT POTS  printing ("printout")
 *   ERASE ERALL ERPS ERNS ERPLS ERN ERPL
 *   SAVE                               POALL into a file (LOAD: repl.c)
 *   FILES DIRS DIR [pattern]           what is on the disk
 *
 * As in UCBLogo:
 * - A contents list is [[procedures] [names] [property lists]]; commands
 *   that take one also accept a word or a list of words (procedures).
 * - Listings leave out buried names (library procedures, BURY).
 * - PO prints a procedure as it was typed, comments and line breaks
 *   included (parse.h, proc_source); one made by DEFINE, COPYDEF or a
 *   multi-line TO title is rebuilt from its tokens. Variables print as
 *   `Make "name value`, properties as `Pprop "name "prop value`.
 * - Lists are sorted by name; property lists keep their own order.
 *
 * The X16 build keeps each bank's code separate (bank.h): everything
 * here reaches other banks only through resident functions.
 */
#if defined(HAL_X16)
#pragma clang section text = ".bank12.text" rodata = ".bank12.rodata"
#endif

#include <setjmp.h>
#include <string.h>

#include "core/bank.h"
#include "core/error.h"
#include "core/heap.h"
#include "core/number.h"
#include "core/parse.h"
#include "core/printer.h"
#include "core/word.h"
#include "hal/hal.h"
#include "prims/prims.h"

/* ---- names ----------------------------------------------------------- */

/* Primitives here that are library procedures in UCBLogo (or not in it
   at all): a program may define its own, as it could in UCBLogo (many
   from the books define QUOTED, REVERSE, ABS, ...). */
static const char redefinable_names[] =
    " abs do.until do.while for foreach gensym ignore invoke localmake mdarray"
    " mditem mdsetitem name quoted recycle reverse until while xcor ycor ";

static bool redefinable(const char *name)
{
    for (const char *p = redefinable_names; *p; ++p) {
        if (*p != ' ')
            continue;
        const char *a = p + 1, *b = name;
        while (*b && *a == *b)
            ++a, ++b;
        if (!*b && *a == ' ')
            return true;
    }
    return false;
}

/* bind (name's binding) holds a primitive a program may not replace? */
static bool fixed_primitive(obj bind)
{
    return bind != NIL && IS_FIX(node_b(bind)) &&
           !redefinable(prim_name((uint16_t)fixval(node_b(bind))));
}

static NORETURN void err_primitive(obj name)
{
    err_begin();
    err_code = 22;
    err_obj(name);
    err_str(BSTR(" is a primitive"));
    err_throw();
}

/* TO, DEFINE and COPYDEF may not replace most primitives (parse.c calls
   this through the resident wrapper in far.c) */
BANKED_ENTRY void check_redefine_impl(obj name, obj bind)
{
    if (fixed_primitive(bind))
        err_primitive(name);
}

/* name's user-defined procedure (T_PROC); errors for a primitive or an
   unknown name, as PO and TEXT give them */
static obj user_proc(obj name)
{
    if (!is_wordlike(name))
        err_bad_input(name);
    if (!is_word(name))
        err_dont_know(name);   /* a number */
    obj p = word_proc(name);
    if (p == NIL)
        err_dont_know(name);
    if (IS_FIX(p))
        err_primitive(name);
    return p;
}

/* ---- contents lists -------------------------------------------------- */

/* compare two words' names (T_STR chains), byte by byte */
static int8_t name_cmp(obj a, obj b)
{
    obj sa = node_a(a), sb = node_a(b);
    uint8_t ia = 0, ib = 0;
    for (;;) {
        while (sa != NIL && ia >= node_extra(sa))
            sa = node_c(sa), ia = 0;
        while (sb != NIL && ib >= node_extra(sb))
            sb = node_c(sb), ib = 0;
        if (sa == NIL || sb == NIL)
            return (int8_t)((sa != NIL) - (sb != NIL));
        uint8_t ca = node_byte(sa, (uint8_t)(2 + ia++));
        uint8_t cb = node_byte(sb, (uint8_t)(2 + ib++));
        if (ca != cb)
            return ca < cb ? -1 : 1;
    }
}

/* Sort a fresh list of words by name, in place (merge sort, bottom up:
   no recursion and no allocation). */
static obj sort_names(obj l)
{
    for (uint16_t run = 1;; run *= 2) {
        obj head = NIL, tail = NIL, p = l;
        uint16_t merges = 0;
        while (p != NIL) {
            ++merges;
            obj q = p;
            uint16_t psize = 0, qsize = run;
            while (psize < run && q != NIL)
                ++psize, q = cdr(q);
            while (psize > 0 || (qsize > 0 && q != NIL)) {
                obj e;
                if (psize == 0 || (qsize > 0 && q != NIL && name_cmp(car(q), car(p)) < 0)) {
                    e = q, q = cdr(q), --qsize;
                } else {
                    e = p, p = cdr(p), --psize;
                }
                if (tail == NIL)
                    head = e;
                else
                    node_set_b(tail, e);
                tail = e;
            }
            p = q;
        }
        if (tail != NIL)
            node_set_b(tail, NIL);
        l = head;
        if (merges <= 1)
            return l;
    }
}

enum { C_PROCS, C_NAMES, C_PLISTS };

/* the words with a procedure, a value or a property list: the unburied
   ones, or with buried the buried ones */
static obj collect(uint8_t kind, bool buried)
{
    lbuild lb;
    lb_init(&lb);
    PROTECT(lb.head);
    for (uint8_t i = 0; i < OBHASH; ++i)
        for (obj c = word_bucket(i); c != NIL; c = cdr(c)) {
            obj w = car(c);
            uint8_t f = node_extra(w);
            if ((f & (WF_CANON | WF_QUOTE | WF_COLON)) != WF_CANON || !(f & WF_BURIED) != !buried)
                continue;   /* bindings belong to canonical words */
            obj b = node_c(w);
            if (b == NIL)
                continue;
            bool has = kind == C_PROCS   ? is_tag(node_b(b), T_PROC)
                       : kind == C_NAMES ? node_a(b) != UNBOUND
                                         : node_c(b) != NIL;
            if (has)
                lb_add(&lb, w);
        }
    UNPROTECT(1);
    return sort_names(lb.head);
}

/* [procs names plists], leaving parts out (NIL) unless asked for; the
   unburied, or the buried with buried */
static obj contents(bool procs, bool names, bool plists, bool buried)
{
    obj r = cons(plists ? collect(C_PLISTS, buried) : NIL, NIL);
    PROTECT(r);
    obj x = names ? collect(C_NAMES, buried) : NIL;
    r = cons(x, r);
    x = procs ? collect(C_PROCS, buried) : NIL;
    r = cons(x, r);
    UNPROTECT(1);
    return r;
}

obj p_procedures(void) { return car(contents(true, false, false, false)); }

/* the infix operators: primitives to UCBLogo (PRIMITIVES lists them,
   PRIMITIVEP "+ is TRUE), though here the parser turns them into SUM
   and friends, so they have no entry in the table */
static obj *const operators[] = {
    &w_plus, &w_minus, &w_star, &w_slash, &w_eq, &w_lt, &w_gt, &w_le, &w_ge, &w_ne,
};
#define NOPERATORS (sizeof operators / sizeof operators[0])

static bool is_operator(obj w)
{
    for (uint8_t i = 0; i < NOPERATORS; ++i)
        if (*operators[i] == w)
            return true;
    return false;
}

/* PRIMITIVES: every primitive's name, sorted, as UCBLogo (its spellings
   too: BF and BUTFIRST, KEYP and KEY?) and the operators. Not "{", the
   parser's internal name for array literals, which can't be typed. The
   words already exist (prims_init and words_init interned them). */
obj p_primitives(void)
{
    lbuild lb;
    lb_init(&lb);
    PROTECT(lb.head);
    for (uint16_t i = 0; i < nprims; ++i) {
        const char *pn = prim_name(i);
        if (pn[0] != '{')
            lb_add(&lb, intern_cstr(pn));
    }
    for (uint8_t i = 0; i < NOPERATORS; ++i)
        lb_add(&lb, *operators[i]);
    UNPROTECT(1);
    return sort_names(lb.head);
}
obj p_contents(void) { return contents(true, true, true, false); }

/* BURIED: CONTENTS for the buried names (library procedures, and what
   BURY named). A buried name is buried for all three kinds here, so it
   shows in each part where it has something. */
obj p_buried(void) { return contents(true, true, true, true); }

/* NAMES is [[] [names]], PLISTS [[] [] [names]] (UCBLogo) */
obj p_names(void)
{
    obj r = cons(collect(C_NAMES, false), NIL);
    return cons(NIL, r);
}
obj p_plists(void) { return contents(false, false, true, false); }

/* Split a contents-list input: a word or a list of words is procedures;
   a list of lists is [procs names plists], parts optional. */
static void split(obj x, obj *procs, obj *names, obj *plists)
{
    *procs = *names = *plists = NIL;
    if (is_wordlike(x)) {   /* a number too: "I don't know how to 3" */
        *procs = cons(x, NIL);
    } else if (is_list(x)) {
        if (x != NIL && is_list(car(x))) {
            *procs = car(x);
            if ((x = cdr(x)) != NIL) {
                *names = car(x);
                if (cdr(x) != NIL)
                    *plists = car(cdr(x));
            }
        } else {
            *procs = x;
        }
    } else {
        err_bad_input(x);
    }
    if (!is_list(*procs) || !is_list(*names) || !is_list(*plists))
        err_bad_input(x);
}

/* ---- predicates ------------------------------------------------------ */

obj p_procedurep(void)
{
    obj w = pargs[0];
    if (!is_word(w))
        err_bad_input(w);
    return truth_obj(word_proc(w) != NIL);
}

obj p_primitivep(void)
{
    obj w = pargs[0];
    if (!is_word(w))
        err_bad_input(w);
    obj p = word_proc(w);
    return truth_obj((p != NIL && IS_FIX(p)) || is_operator(word_canon(w)));
}

obj p_definedp(void)
{
    obj w = pargs[0];
    if (!is_word(w))
        err_bad_input(w);
    return truth_obj(is_tag(word_proc(w), T_PROC));
}

/* ---- PREPARSE --------------------------------------------------------- */

/* PREPARSE name, or a list of names: parse those procedures now (Step 9).
   A procedure is otherwise parsed on its first call (parse.c
   proc_cache), which in a game is a pause mid-play; a parsed procedure
   stays parsed unless a definition changes how calls parse (procdef.c).
   Errors as PO's for a primitive or an unknown name; an error in a body
   is reported now. pargs[0] keeps the list from the collector. */
obj p_preparse(void)
{
    obj x = pargs[0];
    if (!is_list(x))
        proc_cache(user_proc(x));
    for (; is_cons(x); x = cdr(x))
        proc_cache(user_proc(car(x)));
    return NOVALUE;
}

/* ---- TEXT, DEFINE, COPYDEF ------------------------------------------- */

/* The inputs as TEXT shows them, [a [b 5] [c] 2]: names without colons,
   optional inputs with their defaults, the rest input, then the default
   count if it isn't the number of required inputs. */
static obj text_formals(obj p)
{
    obj fl = proc_formals(p);
    obj dflt = NIL;
    if (node_extra(p) & PF_VAR) {
        uint8_t v = (uint8_t)fixval(car(car(fl)));   /* nreq | dflt << 5 */
        if ((v >> 5) != (v & 0x1F))
            dflt = mkfix((int16_t)(v >> 5));
        fl = cdr(fl);
    }
    lbuild lb;
    lb_init(&lb);
    PROTECT(lb.head);
    for (; fl != NIL; fl = cdr(fl))
        lb_add(&lb, car(fl));
    if (dflt != NIL)
        lb_add(&lb, dflt);
    UNPROTECT(1);
    return lb.head;
}

obj p_text(void)
{
    obj p = user_proc(pargs[0]);
    obj r = cons(text_formals(p), proc_lines(p));
    return r;
}

/* ---- printing -------------------------------------------------------- */

/* print_obj maps the printer's bank in and calls its output function
   from there, so that must be resident (con_putc), never a function in
   this bank (bank.h rule 5) */
#define OUT ((putc_fn)con_putc)
static void put(char c) { con_putc(c); }
static void puts_(const char *s) { con_puts(s); }
static void put_obj(obj o) { print_obj(o, true, OUT); }

/* a T_STR chain (a source line), then a newline */
static void put_str_line(obj s)
{
    for (; s != NIL; s = node_c(s)) {
        uint8_t n = node_extra(s);
        for (uint8_t k = 0; k < n; ++k)
            put((char)node_byte(s, (uint8_t)(2 + k)));
    }
    put('\n');
}

/* a value as an input to MAKE or PPROP: words quoted, the empty word as
   "||, numbers and lists as SHOW prints them */
static void put_quoted(obj v)
{
    if (is_word(v)) {
        put('"');
        if (word_text(v, txt_a) == 0)
            puts_(BSTR("||"));
        else
            print_obj(v, false, OUT);
    } else {
        put_obj(v);
    }
}

/* "to name :a [:b 5] [:c] 2", rebuilt from the procedure's tokens */
static void put_title_rebuilt(obj name, obj p)
{
    puts_(BSTR("to "));
    print_obj(name, false, OUT);
    for (obj fl = text_formals(p); fl != NIL; fl = cdr(fl)) {
        obj f = car(fl);
        put(' ');
        if (is_word(f) && !num_is_number_obj(f)) {
            put(':');
            print_obj(f, false, OUT);
        } else if (is_cons(f)) {
            puts_(BSTR("[:"));
            print_obj(car(f), false, OUT);
            for (obj d = cdr(f); d != NIL; d = cdr(d)) {
                put(' ');
                put_obj(car(d));
            }
            put(']');
        } else {
            put_obj(f);
        }
    }
    put('\n');
}

static void put_title(obj name, obj p)
{
    obj src = proc_source(p);
    if (src != NIL && car(src) != NIL)
        put_str_line(car(src));
    else
        put_title_rebuilt(name, p);
}

/* PO of one procedure: as typed if the source was kept, else from its
   tokens, one instruction a line */
static void po_proc(obj name)
{
    obj p = user_proc(name);
    put_title(name, p);
    obj src = proc_source(p);
    if (src != NIL) {
        for (obj l = cdr(src); l != NIL; l = cdr(l))
            put_str_line(car(l));
    } else {
        for (obj l = proc_lines(p); l != NIL; l = cdr(l)) {
            for (obj t = car(l); t != NIL; t = cdr(t)) {
                put_obj(car(t));
                if (cdr(t) != NIL)
                    put(' ');
            }
            put('\n');
        }
    }
    puts_(BSTR("end\n\n"));
}

static void po_name(obj name)
{
    if (!is_word(name))
        err_bad_input(name);
    obj b = word_find_bind(name);
    if (b == NIL || node_a(b) == UNBOUND)
        err_no_value(name);
    puts_(BSTR("Make \""));
    print_obj(name, false, OUT);
    put(' ');
    put_quoted(node_a(b));
    put('\n');
}

static void po_plist(obj name)
{
    if (!is_word(name))
        err_bad_input(name);
    obj b = word_find_bind(name);
    if (b == NIL)
        return;
    for (obj l = node_c(b); l != NIL && cdr(l) != NIL; l = cdr(cdr(l))) {
        puts_(BSTR("Pprop "));
        put_quoted(name);
        put(' ');
        put_quoted(car(l));
        put(' ');
        put_quoted(car(cdr(l)));
        put('\n');
    }
}

/* PO / POT of a contents list (titles only for POT) */
static void printout(obj x, bool titles)
{
    obj procs, names, plists;
    PROTECT(x);   /* may be a fresh contents list */
    split(x, &procs, &names, &plists);
    PROTECT(procs);
    for (obj l = procs; l != NIL; l = cdr(l)) {
        if (titles)
            put_title(car(l), user_proc(car(l)));
        else
            po_proc(car(l));
    }
    if (!titles) {
        for (obj l = names; l != NIL; l = cdr(l))
            po_name(car(l));
        for (obj l = plists; l != NIL; l = cdr(l))
            po_plist(car(l));
    }
    UNPROTECT(2);
}

obj p_po(void) { printout(pargs[0], false); return NOVALUE; }
obj p_pot(void) { printout(pargs[0], true); return NOVALUE; }
obj p_poall(void) { printout(contents(true, true, true, false), false); return NOVALUE; }
obj p_pops(void) { printout(contents(true, false, false, false), false); return NOVALUE; }
obj p_pons(void) { printout(contents(false, true, false, false), false); return NOVALUE; }
obj p_popls(void) { printout(contents(false, false, true, false), false); return NOVALUE; }
obj p_pots(void) { printout(contents(true, false, false, false), true); return NOVALUE; }

/* ---- erasing --------------------------------------------------------- */

/* the primitive called name (its index as a fixnum), or NIL */
static obj primitive_named(obj name)
{
    uint8_t n = word_text(word_canon(name), txt_a);
    for (uint16_t i = 0; i < nprims; ++i) {
        const char *pn = prim_name(i);
        uint8_t k = 0;
        while (k < n && pn[k] == txt_a[k])
            ++k;
        if (k == n && pn[k] == 0)
            return mkfix(i);
    }
    return NIL;
}

/* ERASE a contents list. Unknown names are ignored, primitives are an
   error (UCBLogo); erasing a procedure invalidates compiled calls. A
   program's own version of a redefinable primitive (ABS, FOR, ...) is
   erased by bringing the primitive back. */
static void erase(obj x)
{
    obj procs, names, plists;
    PROTECT(x);
    split(x, &procs, &names, &plists);
    PROTECT(procs);
    for (obj l = procs; l != NIL; l = cdr(l)) {
        obj b = word_find_bind(car(l));
        if (b == NIL || node_b(b) == NIL)
            continue;
        if (IS_FIX(node_b(b))) {
            if (fixed_primitive(b))
                err_primitive(car(l));
            continue;   /* a redefinable primitive, not redefined */
        }
        node_set_b(b, primitive_named(car(l)));
        defgen = (uint16_t)((defgen + 1) & 0x3FFF);
    }
    for (obj l = names; l != NIL; l = cdr(l)) {
        obj b = word_find_bind(car(l));
        if (b != NIL)
            node_set_a(b, UNBOUND);
    }
    for (obj l = plists; l != NIL; l = cdr(l)) {
        obj b = word_find_bind(car(l));
        if (b != NIL)
            node_set_c(b, NIL);
    }
    UNPROTECT(2);
}

obj p_erase(void) { erase(pargs[0]); return NOVALUE; }
obj p_erall(void) { erase(contents(true, true, true, false)); return NOVALUE; }
obj p_erps(void) { erase(contents(true, false, false, false)); return NOVALUE; }
obj p_erns(void) { erase(contents(false, true, false, false)); return NOVALUE; }
obj p_erpls(void) { erase(contents(false, false, true, false)); return NOVALUE; }

/* ERN / ERPL take a name or a list of names */
static obj as_list(obj x)
{
    if (is_word(x))
        return cons(x, NIL);
    if (!is_list(x))
        err_bad_input(x);
    return x;
}

obj p_ern(void)
{
    obj l = as_list(pargs[0]);
    PROTECT(l);
    obj c = cons(l, NIL);
    erase(cons(NIL, c));
    UNPROTECT(1);
    return NOVALUE;
}

obj p_erpl(void)
{
    obj l = as_list(pargs[0]);
    PROTECT(l);
    obj c = cons(l, NIL);
    c = cons(NIL, c);
    erase(cons(NIL, c));
    UNPROTECT(1);
    return NOVALUE;
}

/* ---- EDIT ------------------------------------------------------------ */

/* The text EDIT starts with (repl.c p_dotedit; console output goes into
   the editor's buffer meanwhile): what PO prints, and for a procedure
   that doesn't exist yet "to name" and "end" (UCBLogo). Primitives are
   an error, as for PO. */
BANKED_ENTRY void edit_fill_impl(obj x)
{
    obj procs, names, plists;
    PROTECT(x);
    split(x, &procs, &names, &plists);
    PROTECT(procs);
    for (obj l = procs; l != NIL; l = cdr(l)) {
        obj w = car(l);
        if (is_word(w) && word_proc(w) == NIL) {
            puts_(BSTR("to "));
            print_obj(w, false, OUT);
            puts_(BSTR("\nend\n\n"));
        } else {
            po_proc(w);
        }
    }
    for (obj l = names; l != NIL; l = cdr(l))
        po_name(car(l));
    for (obj l = plists; l != NIL; l = cdr(l))
        po_plist(car(l));
    UNPROTECT(2);
}

/* ---- SAVE ------------------------------------------------------------ */

/* SAVE "name [QUIET]: write what POALL prints (unburied procedures as typed,
   variables, property lists) to the file, replacing it; LOAD reads it
   back, then say "x saved" for each procedure unless QUIET. An error on
   the way closes the file and puts the output back on the screen
   before it is reported. */
obj p_save(void)
{
    bool quiet = quiet_arg(1);   /* before the file is open */
    char *name = file_name_arg(0);
    int8_t h = hal_fopen(name, 'w');
    if (h < 0)
        err_cant_open(name);
    jmp_buf outer;
    uint8_t outer_bank = err_bank;
    memcpy(outer, err_jmp, sizeof outer);
    if (setjmp(err_jmp)) {
        con_output = -1;
        hal_fclose(h);
        memcpy(err_jmp, outer, sizeof outer);
        err_bank = outer_bank;
        err_rejump();   /* maps the outer handler's bank: not this one */
    }
    err_bank = mem_bank_get();
    obj c = contents(true, true, true, false);
    PROTECT(c);
    con_output = h;
    printout(c, false);
    con_output = -1;
    hal_fclose(h);
    memcpy(err_jmp, outer, sizeof outer);
    err_bank = outer_bank;
    if (!quiet)   /* "x saved", as LOAD says "x defined" */
        for (obj l = car(c); l != NIL; l = cdr(l)) {
            print_obj(car(l), false, OUT);
            puts_(BSTR(" saved\n"));
        }
    UNPROTECT(1);
    return NOVALUE;
}

/* ---- FILES, DIRS, DIR ---------------------------------------------------
   The disk's files or folders, sorted by name. The optional input is a
   pattern with * and ? (case ignored), and may start with a folder:
   (FILES "LOGOLIB/ARC?IN.LG). Not in UCBLogo (MSWLogo has DIR, FILES). */

/* files (want 1) or folders (2) matching input 0 (if any), sorted. The
   pattern (in txt_b) is split at its last / into folder and name; an
   empty folder or pattern is txt_a made "" (the strings must be in
   memory any bank can read: hal_dir_open reads them from bank 7, so not
   BSTR). Names come back in txt_a once the listing is open. */
static obj dir_list(uint8_t want)
{
    txt_a[0] = 0;
    char *path = txt_a, *pat = txt_a;
    if (pargc) {
        pat = file_name_arg(0);
        char *slash = 0;
        for (char *p = pat; *p; ++p)
            if (*p == '/')
                slash = p;
        if (slash) {
            *slash = 0;
            path = pat;
            pat = slash + 1;
        }
    }
    if (!hal_dir_open(path, pat, want == 2))
        err_cant_open(*path ? path : pat);
    lbuild lb;
    lb_init(&lb);
    PROTECT(lb.head);
    bool is_dir;
    while (hal_dir_next(txt_a, 255, &is_dir))
        if (is_dir == (want == 2))
            lb_add(&lb, intern(txt_a, (uint8_t)strlen(txt_a)));
    hal_dir_close();
    UNPROTECT(1);
    return sort_names(lb.head);
}

obj p_files(void) { return dir_list(1); }
obj p_dirs(void) { return dir_list(2); }

/* DIR: the folders (ending in /), then the files, one a line */
obj p_dir(void)
{
    obj d = dir_list(2);
    PROTECT(d);
    obj f = dir_list(1);
    PROTECT(f);
    for (obj l = d; l != NIL; l = cdr(l)) {
        print_obj(car(l), false, OUT);
        puts_(BSTR("/\n"));
    }
    for (obj l = f; l != NIL; l = cdr(l)) {
        print_obj(car(l), false, OUT);
        put('\n');
    }
    UNPROTECT(2);
    return NOVALUE;
}
