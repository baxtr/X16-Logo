/* error.h — Logo error reporting via longjmp back to the top level. */
#ifndef ERROR_H
#define ERROR_H

#include <setjmp.h>

#include "core/obj.h"

#define NORETURN __attribute__((noreturn))

extern jmp_buf err_jmp;
extern uint16_t err_bank;  /* logical bank + bank_stack depth to restore before longjmp */
extern char err_msg[];

/* About the error being raised, for CATCH "ERROR and ERROR (repl.c):
   its UCBLogo error number (7 unless set after err_begin), whether
   CATCH "ERROR may catch it, and the length of err_msg before the
   "  in <procedure>" that err_throw adds. */
extern uint8_t err_code;
extern bool err_catchable;
extern uint8_t err_base;
extern obj err_last;   /* ERROR's next output: the last caught error, or [] */
/* the procedure line where the last error happened, or NIL: the REPL
   prints it under the message, ERROR outputs it (a GC root, eval.c) */
extern obj err_line;
/* far.c wrappers for the parts in unwind.c (bank 9) */
obj  err_where(obj where);   /* where to report, setting err_line */
void err_prim_name(void);    /* the current primitive's name, as written */

/* Build a message piece by piece, then throw. */
void err_begin(void);
void err_str(const char *s);
void err_obj(obj o);          /* printed as SHOW would print it */
void err_procref(obj p);      /* name of a primitive or procedure */
NORETURN void err_throw(void);   /* "  in <current procedure>" */
NORETURN void err_throw_at(obj where);   /* where: procref or NIL */
void err_putc(char c);

NORETURN void err_simple(uint8_t code, const char *msg);
/* Pass an error on to the outer handler (err_jmp, err_bank, restored by
   the caller): maps that handler's bank first, which banked code may not
   do itself (bank.h). For handlers that clean up and rethrow (SAVE,
   LOAD's reader, EDIT). */
NORETURN void err_rejump(void);
NORETURN void err_no_value(obj word);
NORETURN void err_dont_know(obj word);
NORETURN void err_cant_open(const char *name);   /* "I can't open file X" */
NORETURN void err_not_enough(obj procref);
NORETURN void err_too_many(obj procref);
NORETURN void err_didnt_output(obj callee, obj caller);
NORETURN void err_dont_say(obj value);
NORETURN void err_bad_input(obj value);   /* "<current prim> doesn't like" */
NORETURN void err_bad_value(obj value);   /* the same, error code 4 */
NORETURN void err_stopped(void);          /* the STOP key            */


#endif
