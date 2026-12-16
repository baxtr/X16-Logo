/* error.c — error message construction. Messages follow UCBLogo wording. */
#include "core/bank.h"
#include "core/error.h"
#include "core/eval.h"
#include "core/heap.h"
#include "core/parse.h"
#include "core/printer.h"
#include "hal/hal.h"
#include "prims/prims.h"

jmp_buf err_jmp;
uint16_t err_bank;

#define ERR_MAX 120
char err_msg[ERR_MAX + 1];
static uint8_t err_len;
uint8_t err_code;
bool err_catchable;
uint8_t err_base;
obj err_last = NIL;
static NORETURN void err_bad(obj value, uint8_t code);

/* one character onto the message being built (err_msg, ERR_MAX
   characters at most: the rest is dropped) */
void err_putc(char c)
{
    if (err_len < ERR_MAX)
        err_msg[err_len++] = c;
    err_msg[err_len] = 0;
}

/* start a message: empty, code 7, catchable by CATCH "ERROR */
void err_begin(void)
{
    err_len = 0;
    err_msg[0] = 0;
    err_code = 7;   /* "... doesn't like ...", the commonest */
    err_catchable = true;
}

/* text onto the message (read at once: may be a BSTR in a bank) */
void err_str(const char *s)
{
    while (*s)
        err_putc(*s++);
}

/* err_obj: far.c, err_obj_impl in unwind.c (|| for the empty word) */

/* a procedure as messages name it: a primitive by its name, a template
   with its brackets, a procedure by its word */
void err_procref(obj p)
{
    if (IS_FIX(p))
        err_str(prim_name((uint16_t)fixval(p)));
    else if (is_tag(p, T_PROC))   /* a template shows with its brackets; a
                                     WHEN handler as WHEN [condition] */
        print_obj(node_a(p), (node_extra(p) & PF_RUN) != 0, err_putc);
    else
        print_obj(p, false, err_putc);
}

void err_throw(void) { err_throw_at(eval_current_proc()); }

void err_rejump(void)
{
    BANK_RESTORE_STATE(err_bank);
    longjmp(err_jmp, 1);
}

obj err_line;

#if defined(HAL_X16) && !defined(LOGO_SELFTEST)
extern uint8_t hal_dir_depth; /* x16/dir.c: unwind CD:.. if an error interrupts DIR */
#endif

void err_throw_at(obj where)
{
#if defined(HAL_X16) && !defined(LOGO_SELFTEST)
    if (hal_dir_depth)
        hal_dir_close();
#endif
    where = err_where(where);   /* also sets err_line (unwind.c) */
    err_base = err_len;
    if (where != NIL) {
        err_str("  in ");
        err_procref(where);
    }
    /* the handler is in banked code (the REPL): map it in first */
    BANK_RESTORE_STATE(err_bank);
    longjmp(err_jmp, 1);
}

/* an error with a fixed message; code 0 (an internal error) can't be
   caught */
void err_simple(uint8_t code, const char *msg)
{
    err_begin();
    err_code = code;
    err_catchable = code != 0;   /* 0: internal error, as UCBLogo's fatal */
    err_str(msg);
    err_throw();
}

/* The STOP key: error 16, as in UCBLogo, but CATCH "ERROR doesn't catch
   it (UCBLogo's manual: like THROW "TOPLEVEL), so a program that catches
   its errors can still be stopped. */
__attribute__((noinline)) void err_stopped(void)   /* a FAR wrapper too */
{
    FARV(BANK_SOUND, snd_quiet());   /* also stop BGTONE's queued notes */
    err_begin();
    err_code = 16;
    err_catchable = false;
    err_str("Stopping...");
    err_throw();
}

/* "x has no value" (11) */
void err_no_value(obj word)
{
    err_begin();
    err_code = 11;
    print_obj(word, false, err_putc);
    err_str(" has no value");
    err_throw();
}

/* "I can't open file x" (40): LOAD, SAVE, OPENREAD ... */
void err_cant_open(const char *name)
{
    err_begin();
    err_code = 40;
    err_str("I can't open file ");
    err_str(name);
    err_throw();
}

/* "I don't know how to x" (13): no such procedure */
void err_dont_know(obj word)
{
    err_begin();
    err_code = 13;
    err_str("I don't know how to ");
    print_obj(word, false, err_putc);
    err_throw();
}

/* "not enough inputs to x" (6) */
void err_not_enough(obj procref)
{
    err_begin();
    err_code = 6;
    err_str("not enough inputs to ");
    err_procref(procref);
    err_throw();
}

/* "too many inputs to x" (8) */
void err_too_many(obj procref)
{
    err_begin();
    err_code = 8;
    err_str("too many inputs to ");
    err_procref(procref);
    err_throw();
}

/* "x didn't output to y" (5): an input that gave no value */
void err_didnt_output(obj callee, obj caller)
{
    err_begin();
    err_code = 5;
    err_procref(callee);
    err_str(" didn't output to ");
    err_procref(caller);
    err_throw();
}

/* "You don't say what to do with x": a value nothing used */
void err_dont_say(obj value)
{
    err_begin();
    /* UCBLogo: 30 for a value left in a procedure, 9 at top level */
    err_code = eval_current_proc() != NIL ? 30 : 9;
    err_str("You don't say what to do with ");
    err_obj(value);
    err_throw();
}

/* code 7: UCBLogo's "recoverable" bad input (another value might do) */
void err_bad_input(obj value) { err_bad(value, 7); }

/* code 4: a value that can't work, e.g. dividing by zero, an item
   number past the end */
void err_bad_value(obj value) { err_bad(value, 4); }

/* "p doesn't like x as input", p the running primitive (or operator,
   written as one: unwind.c err_prim_name_impl) */
static void err_bad(obj value, uint8_t code)
{
    err_begin();
    err_code = code;
    err_prim_name();   /* "sum", or "+" if written so (unwind.c) */
    err_str(" doesn't like ");
    err_obj(value);
    err_str(" as input");
    err_throw();
}
