/*
 * repl.c — read-eval-print loop.
 *
 *   ?  prompt for an instruction line
 *   ~  continuation while a [ is open
 *   >  inside TO ... END
 *
 * Prompts and the banner appear only when the console is interactive, so
 * piped test input produces clean output.
 *
 * Also reading files with the same line reading and TO ... END handling:
 * the library (autoload_impl, "I don't know how to X") and LOAD
 * (p_dotload, .LOAD).
 *
 * Runs from code bank BANK_REPL; reader_parse and proc_define are in
 * BANK_FRONT and reached through their resident wrappers (far.c).
 */
#if defined(HAL_X16)
#pragma clang section text = ".bank7.text" rodata = ".bank7.rodata"
#endif

#include <string.h>

#include "core/repl.h"
#include "services/motion.h"
#include "core/bank.h"
#include "core/error.h"
#include "core/eval.h"
#include "core/heap.h"
#include "core/history.h"
#include "core/parse.h"
#include "core/printer.h"
#include "core/reader.h"
#include "core/word.h"
#include "services/edbuf.h"
#include "core/stack.h"
#include "core/memmap.h"
#include "hal/hal.h"
#include "prims/prims.h"
#include "services/turtle.h"

#define LINE_MAX 512   /* one physical line; instructions can span lines */

static char line[LINE_MAX];
static bool interactive;
/* the file being read (read_file), -1 for the console; and whether it
   is a LOAD (procedures keep their source, aren't buried, nothing is
   printed) rather than the library */
static int8_t in_file = -1;
static bool loading;
static bool load_verbose;   /* LOAD says "x defined" (not (LOAD "f "QUIET), EDIT) */
#define IN_EDITOR HAL_FILES   /* in_file: reading the editor's text back */

/* far.c wrappers for EDIT's other banks */
void edit_fill(obj x);
bool edit_run(const char *msg);
void edit_start(void);
bool edit_room(void);
void edit_rewind(void);
int  edit_readline(char *buf, uint16_t max);

/* Source capture for PO and SAVE (parse.h, proc_source): while src_lb is
   set, read_instruction adds the text of every physical line it reads,
   as typed, to that list. inst_lines and inst_len describe the last
   instruction read: how many physical lines, and the last one's length
   (its text is still in `line`), so a one-line TO title can be kept. */
static lbuild *src_lb;
/* the procedure whose TO ... END is being read (else NIL), for the
   message when an END line turns up inside an unfinished instruction:
   that is a mistake (UCBLogo), not more of the instruction */
static obj to_name;
static uint8_t inst_lines;
static uint16_t inst_len;

/* Read one instruction line (several physical lines while [ is open).
   Returns false at end of input. */
/* One line into `line` from the file being loaded or the console; -1 at
   the end. The only caller of con_readline, so the line editor (about
   700 bytes) is inlined here in this bank instead of in low RAM. */
static __attribute__((noinline)) int get_line(void)
{
    if (in_file == IN_EDITOR)
        return edit_readline(line, LINE_MAX - 1);
    return in_file >= 0 ? hal_freadline(in_file, line, LINE_MAX - 1)
                        : con_readline(line, LINE_MAX - 1);
}

/* ---- history (core/history.c) ------------------------------------------
   Remember a line typed at the prompt for the line editors' Up key:
   not an empty line, nor the same line again; the newest HISTORY_MAX. */
void history_add(const char *s, uint16_t n)
{
    if (n == 0)
        return;
    if (history != NIL) {   /* the same as the last? */
        uint16_t i = 0;
        obj c = car(history);
        bool same = true;
        for (; c != NIL && same; c = node_c(c)) {
            uint8_t k = node_extra(c);
            for (uint8_t j = 0; j < k; ++j, ++i)
                if (i >= n || node_byte(c, (uint8_t)(2 + j)) != (uint8_t)s[i]) {
                    same = false;
                    break;
                }
        }
        if (same && i == n)
            return;
    }
    history = cons(str_new(s, n), history);   /* cons protects its inputs */
    obj l = history;
    for (uint8_t k = 1; k < HISTORY_MAX && cdr(l) != NIL; ++k)
        l = cdr(l);
    node_set_b(l, NIL);   /* forget the oldest */
}

static bool read_instruction(const char *prompt, obj *out)
{
    bool more = false;   /* continuing an instruction from the last line */
    inst_lines = 0;
    for (;;) {
        if (interactive && in_file < 0) {   /* prompts: on the screen */
            int8_t w = con_output;
            con_output = -1;
            con_puts(more ? "~ " : prompt);
            con_output = w;
        }
        /* WHEN handlers may interrupt the typing only at the top level:
           with nothing running (an empty stack), not in READLIST */
        con_wake = sp == 0;
        int n = get_line();
        con_wake = 0;
        if (n == CON_EVENT) {
            /* a WHEN handler fired while a line was being typed: run it
               (a live system: they run at the prompt too), then prompt
               again; the line editor brings the text back. One at a
               time: keys typed get a look between them. */
            obj h = when_take();
            if (h != NIL)
                eval_call(h);
            continue;
        }
        if (n >= 0 && more) {
            /* "end" alone on a line while a ( [ or { is still open: the
               open one was a mistake (in a TO body or not, as UCBLogo) */
            const char *p = line, *q = line + n;
            while (p < q && (*p == ' ' || *p == '\t'))
                ++p;
            while (q > p && (q[-1] == ' ' || q[-1] == '\t'))
                --q;
            if (q - p == 3 && (p[0] | 0x20) == 'e' && (p[1] | 0x20) == 'n' &&
                (p[2] | 0x20) == 'd') {
                err_begin();
                err_code = 10;
                err_str(BSTR("END inside multi-line instruction"));
                if (to_name != NIL) {
                    err_str(BSTR(" in "));
                    err_obj(to_name);
                }
                err_throw_at(NIL);
            }
        }
        if (n >= 0) {
            if (inst_lines < 255)
                ++inst_lines;
            inst_len = (uint16_t)n;
            if (src_lb)   /* before the ~ below changes the line */
                lb_add(src_lb, str_new(line, (uint16_t)n));
            if (in_file < 0 && *prompt)   /* typed at a prompt (not READLIST) */
                history_add(line, (uint16_t)n);
        }
        if (n < 0) {   /* end of input */
            if (!more)
                return false;
            int8_t r = reader_parse(line, 0, true, out);
            if (r == 1)
                err_simple(7, BSTR("']' missing at end of input"));
            return true;   /* an open ( is the parser's to report */
        }
        /* a ~ at the end of a line continues the instruction (UCBLogo) */
        uint16_t e = (uint16_t)n;
        while (e > 0 && (line[e - 1] == ' ' || line[e - 1] == '\t'))
            --e;
        bool tilde = e > 0 && line[e - 1] == '~';
        if (tilde)
            line[e - 1] = ' ';
        if (reader_parse(line, (uint16_t)n, more, out) == 0 && !tilde)
            return true;
        more = true;
    }
}

static void define_procedure(obj toks)
{
    obj formals = NIL, lines = NIL;
    PROTECT(toks);

    /* the title as typed, if the TO instruction was one physical line
       (otherwise PO rebuilds it); library files keep no source */
    bool library = in_file >= 0 && !loading;
    obj title = NIL;
    if (!library && inst_lines == 1)
        title = str_new(line, inst_len);
    PROTECT(title);

    obj rest = cdr(toks);
    if (rest == NIL)
        err_simple(6, BSTR("not enough inputs to to"));
    obj name = car(rest);
    if (!is_word(name) || (node_extra(name) & (WF_QUOTE | WF_COLON))) {
        err_begin();
        err_str(BSTR("to doesn't like "));
        err_obj(name);
        err_str(BSTR(" as input"));
        err_throw();
    }

    lbuild fl, ll, sl;
    lb_init(&fl);
    lb_init(&ll);
    lb_init(&sl);
    PROTECT(fl.head);
    PROTECT(ll.head);
    PROTECT(sl.head);
    /* the inputs as written (:a [:b 2] [:c] 3): proc_define checks them */
    for (obj f = cdr(rest); f != NIL; f = cdr(f))
        lb_add(&fl, car(f));

    if (!library)
        src_lb = &sl;
    to_name = name;
    for (;;) {
        obj l;
        obj before = sl.tail;   /* the source so far, without this line */
        if (!read_instruction("> ", &l))
            break;   /* end of input acts as END */
        if (l != NIL && is_word(car(l)) && word_canon(car(l)) == w_end) {
            /* the END line isn't kept: PO prints its own */
            if (before == NIL)
                sl.head = sl.tail = NIL;
            else {
                node_set_b(before, NIL);
                sl.tail = before;
            }
            break;
        }
        if (l != NIL)
            lb_add(&ll, l);
    }
    src_lb = NULL;
    to_name = NIL;
    formals = fl.head;
    lines = ll.head;
    proc_define(name, formals, lines);
    if (library) {
        /* library procedures are buried: kept out of listings */
        obj c = word_canon(name);
        node_set_extra(c, (uint8_t)(node_extra(c) | WF_BURIED));
    } else {
        proc_set_source(word_proc(name), cons(title, sl.head));
        if (in_file < 0 || load_verbose) {   /* typed, or LOAD: say so */
            print_obj(name, false, (putc_fn)con_putc);
            con_puts(BSTR(" defined\n"));
        }
    }
    UNPROTECT(5);
}

/* ---- reading files: the library and LOAD ---------------------------- */

/* Read the open file h to its end. TO ... END defines procedures; any
   other instruction is an error in a library file (so loading one never
   runs Logo code: it happens in the middle of parsing a line) and is
   collected for LOAD, which runs them all once the file is read. Errors
   close the file and pass on. name is for messages. */
static obj read_file(int8_t h, bool load, const char *name)
{
    lbuild run;
    lb_init(&run);
    PROTECT(run.head);
    jmp_buf outer;
    uint8_t outer_bank = err_bank;
    memcpy(outer, err_jmp, sizeof outer);
    if (setjmp(err_jmp)) {
        hal_fclose(h);
        in_file = -1;
        memcpy(err_jmp, outer, sizeof outer);
        err_bank = outer_bank;
        err_rejump();   /* maps the outer handler's bank (bank.h) */
    }
    err_bank = mem_bank_get();
    in_file = h;
    loading = load;
    obj toks = NIL;
    PROTECT(toks);
    while (read_instruction("", &toks)) {
        if (toks == NIL)
            continue;
        obj first = car(toks);
        if (is_word(first) && word_canon(first) == w_to) {
            define_procedure(toks);
        } else if (load) {
            for (obj t = toks; t != NIL; t = cdr(t))
                lb_add(&run, car(t));   /* one list: RUN runs them in turn */
        } else {
            err_begin();
            err_str(name);
            err_str(BSTR(" may only define procedures"));
            err_throw();
        }
    }
    in_file = -1;
    hal_fclose(h);
    memcpy(err_jmp, outer, sizeof outer);
    err_bank = outer_bank;
    UNPROTECT(2);
    return run.head;
}

/* "I don't know how to X": look for LOGOLIB/X.LG (as UCBLogo does), load
   it and output X's procedure, or NIL. Its procedures are buried. */
BANKED_ENTRY obj autoload_impl(obj word)
{
    if (in_file >= 0 || !is_word(word))
        return NIL;   /* no loads inside loads */
    /* the file name: LOGOLIB/ + the name in upper case + .LG, for names
       of letters, digits and dots only */
    static char name[8 + 12 + 4];
    char *p = name;
    for (const char *d = "LOGOLIB/"; *d; ++d)
        *p++ = *d;
    uint8_t n = word_text(word, txt_a);   /* a shared buffer, not 256
                                             bytes of C stack */
    if (n == 0 || n > 12)
        return NIL;
    for (uint8_t i = 0; i < n; ++i) {
        char c = txt_a[i];
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 32);
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.'))
            return NIL;
        *p++ = c;
    }
    for (const char *d = ".LG"; *d; ++d)
        *p++ = *d;
    *p = 0;
    int8_t h = hal_fopen(name, 'r');
    if (h < 0)
        return NIL;
    PROTECT(word);
    read_file(h, false, name);
    UNPROTECT(1);
    return word_proc(word);
}

/* .LOAD "name [QUIET]: define the file's procedures (keeping their
   source; each says "x defined" unless QUIET) and output its other
   instructions as one list. LOAD (lib/LOGOLIB/LOAD.LG)
   runs that, then STARTUP. */
BANKED_ENTRY obj p_dotload(void)
{
    load_verbose = !quiet_arg(1);   /* (LOAD "f "QUIET): no "x defined" */
    char *name = file_name_arg(0);
    int8_t h = hal_fopen(name, 'r');
    if (h < 0)
        err_cant_open(name);
    return read_file(h, true, name);
}

/* ---- EDIT ------------------------------------------------------------
   .EDIT contents: edit the text PO gives for it (or "to name"/"end" for
   a new procedure) in the full-screen editor (services/editor.c), then,
   if the editing ended with Esc, read the text back as LOAD reads a file:
   procedures are defined (keeping the text as edited), and the other
   instructions are output for EDIT (lib/LOGOLIB/EDIT.LG) to run. An error
   in reading it back goes back into the editor with the message shown;
   STOP leaves everything as it was. [] edits the last contents again.

   The text is kept in the top banks of the evaluator stack
   (services/edbuf.c), free unless EDIT is used deep in a recursion. */
obj ed_last;   /* the last contents edited (a GC root, eval.c) */

BANKED_ENTRY obj p_dotedit(void)
{
    obj x = pargs[0];
    if (x == NIL)
        x = ed_last;
    else
        ed_last = x;
    if (sp >= (uint16_t)(STACK_BANKS - ED_BANKS) * 4096u)
        err_simple(2, BSTR("Not enough room to edit here"));
    edbuf_open();
    con_output = CON_TO_EDITOR;   /* the REPL puts it back after an error */
    edit_fill(x);
    con_output = -1;

    if (!edit_room())
        err_simple(2, BSTR("Too much to edit"));
    edit_start();

    const char *msg = NULL;
    for (;;) {
        if (!edit_run(msg)) {
            hal_stop_key();   /* forget the STOP that cancelled */
            return NIL;
        }
        edit_rewind();
        jmp_buf outer;
        uint8_t outer_bank = err_bank;
        uint8_t depth = gc_protect_depth();
        uint16_t sp0 = sp;   /* the reader keeps unfinished lists there */
        memcpy(outer, err_jmp, sizeof outer);
        if (setjmp(err_jmp)) {   /* a mistake in the text: show it there */
            memcpy(err_jmp, outer, sizeof outer);
            err_bank = outer_bank;
            gc_protect_restore(depth);
            sp = sp0;
            src_lb = NULL;   /* pointed into define_procedure's frame */
            to_name = NIL;
            msg = err_msg;
            continue;
        }
        err_bank = mem_bank_get();
        load_verbose = false;   /* the editor's text: nothing to report */
        obj run = read_file(IN_EDITOR, true, "");
        memcpy(err_jmp, outer, sizeof outer);
        err_bank = outer_bank;
        return run;
    }
}

/* ---- READLIST / READWORD ----------------------------------------------
   One line from the keyboard (or the test file): READLIST outputs it as
   a list (brackets make sublists, nothing is run), READWORD as a single
   word, spaces and all. At the end of input, READLIST outputs the empty
   word, as UCBLogo does. The REPL's line buffer is free while a program
   runs, so they share it. */
/* READLIST, READWORD, READCHAR(S) and KEYP read the file SETREAD chose
   (streams.c stream_reader), else what the REPL reads: the keyboard, or
   the test file. READLIST reads with the REPL's own line reading (a list
   can span lines), pointed at the file for the time being. */
static int read_input_line(void)
{
    return stream_reader >= 0 ? hal_freadline(stream_reader, line, LINE_MAX - 1)
                              : get_line();
}

static int read_input_char(void)
{
    return stream_reader >= 0 ? hal_fgetc(stream_reader) : con_getc();
}

BANKED_ENTRY obj p_readlist(void)
{
    obj out;
    int8_t outer = in_file;
    if (stream_reader >= 0)
        in_file = stream_reader;   /* the REPL resets it after an error */
    bool got = read_instruction("", &out);
    in_file = outer;
    if (!got)
        return word_from_text("", 0);
    return out;
}

BANKED_ENTRY obj p_readword(void)
{
    int n = read_input_line();
    if (n < 0)
        return NIL;   /* end of input: [] */
    if (n > WORD_MAX)
        n = WORD_MAX;
    return intern(line, (uint8_t)n);
}

/* ---- READCHAR / READCHARS / KEYP --------------------------------------
   Characters from the input stream (con_getc): the keyboard, without
   echo and without waiting for Return, so games can read single keys
   (the arrow keys come as their codes: ASCII READCHAR is 145 for up). As
   in UCBLogo, reading from a file reads its characters in order, so the
   rest of a line is then read as instructions; at the end of input
   READCHAR outputs []. */
BANKED_ENTRY obj p_readchar(void)
{
    int c = read_input_char();
    if (c < 0)
        return NIL;
    char ch = (char)c;
    return intern(&ch, 1);
}

/* READCHARS n: n characters as one word ([] if none are left) */
BANKED_ENTRY obj p_readchars(void)
{
    int32_t n = arg_int(0);
    if (n > WORD_MAX)
        n = WORD_MAX;
    uint8_t k = 0;
    while (k < n) {
        int c = read_input_char();
        if (c < 0)
            break;
        line[k++] = (char)c;   /* the REPL's line is free while running */
    }
    return k ? intern(line, k) : NIL;
}

BANKED_ENTRY obj p_keyp(void)
{
    return truth_obj(stream_reader >= 0 ? !hal_feof(stream_reader) : con_keyp());
}

/* ---- ERROR -----------------------------------------------------------
   The error just caught, as UCBLogo describes it: [code message
   procedure line]. The message is one word, spaces and all; the
   procedure is where the error happened ([] at top level), the line the
   one running in it (error.c err_line), as a list of its words. */
static obj error_list(void)
{
    uint8_t n = (uint8_t)strlen(err_msg);
    obj where = NIL;
    if (n > err_base + 5)   /* "  in <procedure>" */
        where = word_from_text(err_msg + err_base + 5, (uint8_t)(n - err_base - 5));
    PROTECT(where);
    obj msg = word_from_text(err_msg, err_base);
    PROTECT(msg);
    obj l = cons(err_line, NIL);
    PROTECT(l);
    l = cons(where, l);
    l = cons(msg, l);
    l = cons(mkfix(err_code), l);
    UNPROTECT(3);
    return l;
}

/* ERROR outputs the last caught error once, then [] */
BANKED_ENTRY obj p_error(void)
{
    obj e = err_last;
    err_last = NIL;
    return e;
}

static void banner(void)
{
    con_puts(BSTR("X16 Logo 0.3 - "));
    con_putu(heap_free());
    con_puts(BSTR(" nodes free\n"));
}

BANKED_ENTRY void repl_run_impl(void)
{
    interactive = con_interactive();
    logo_quit = false;
    if (interactive)
        banner();

    /* errors longjmp back here; this bank must be mapped when they do */
    err_bank = mem_bank_get();
    for (;;) {
        if (setjmp(err_jmp)) {
            /* error: message is in err_msg. Inside CATCH "ERROR the
               program carries on after the CATCH; otherwise unwind and
               report it. */
            gc_protect_restore(0);
            src_lb = NULL;   /* an error inside TO ... END */
            to_name = NIL;
            in_file = -1;    /* or inside READLIST from a file */
            con_more_end();               /* the message isn't paged */
            int8_t writer = con_output;   /* the message goes to the */
            con_output = -1;              /* screen; SETWRITE stays   */
            if (writer == CON_TO_EDITOR)  /* (not EDIT's filling)     */
                writer = -1;
            if (err_catchable && eval_catch_error()) {
                con_output = writer;   /* nothing to report */
                err_last = error_list();
                eval_resume();
            } else {
                eval_reset();
                err_last = NIL;   /* ERROR: only caught errors */
                if (err_msg[0]) {   /* THROW "TOPLEVEL: nothing */
                    con_puts(err_msg);
                    con_putc('\n');
                    if (err_line != NIL) {   /* the line, as UCBLogo */
                        print_obj(err_line, true, (putc_fn)con_putc);
                        con_putc('\n');
                    }
                }
                con_output = writer;
            }
        }
        if (logo_quit)
            break;
        obj toks;
        con_more_end();   /* MORE pages up to the next prompt */
        poly_on = false;  /* FILLED stopped by an error or STOP */
        poly_pts = NIL;
        if (!read_instruction("? ", &toks))
            break;
        if (toks == NIL)
            continue;
        obj first = car(toks);
        if (is_word(first) && word_canon(first) == w_to) {
            define_procedure(toks);
            continue;
        }
        eval_line(toks);
    }
}
