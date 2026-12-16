/* parse.h — turning token lists into call trees, and procedure storage. */
#ifndef PARSE_H
#define PARSE_H

#include "core/heap.h"
#include "core/obj.h"

/* bumped when a definition may change how calls parse (a different
   number of inputs, a primitive replaced, ERASE, COPYDEF, a new ? or #
   procedure; core/procdef.c): every parsed tree is then rebuilt */
/* Anything derived from a procedure's body (not just its inputs) must
   live in its field c or bump defgen: see the RULE in core/procdef.c. */
extern uint16_t defgen;
/* the procedure, and the line, whose body proc_cache is turning into
   trees (NIL otherwise): an error there is reported "in" it, with that
   line (error.c err_throw_at) */
extern obj parse_proc, parse_line;

/* runparse + treeify a list: returns a list of instruction trees */
obj treeify_list(obj list);

/* A procedure (T_PROC) keeps, in field b, (formals . (lines . source)):
   formals as proc_define stores them, lines the token list of each
   instruction, and source (title . body) the text as typed, for PO and
   SAVE: title and body lines are T_STR chains (word.c str_new), the
   title NIL when PO should rebuild it (DEFINE, COPYDEF), source NIL when
   there is no text (DEFINE, templates). The END line isn't kept. */
static inline obj proc_formals(obj p) { return car(node_b(p)); }
static inline obj proc_lines(obj p) { return car(cdr(node_b(p))); }
static inline obj proc_source(obj p) { return cdr(cdr(node_b(p))); }
static inline void proc_set_source(obj p, obj s) { node_set_b(cdr(node_b(p)), s); }

/* Procedure definition and its compiled form */
void proc_define(obj name, obj formals, obj lines);
obj  proc_cache(obj proc);   /* (binds . trees), rebuilt when defgen changes */

/* Error "X is a primitive" if bind (X's binding) holds a primitive a
   program may not replace (the list is in prims/listing.c, bank 12;
   resident wrapper in far.c) */
void check_redefine(obj name, obj bind);

/* "I don't know how to X": load LOGOLIB/X.LG if there is one; outputs
   X's procedure or NIL (repl.c, through far.c) */
obj proc_autoload(obj word);

/* PF_VAR procedures: arrange pargs for a call; outputs the default-value
   trees to run first, or NIL (prims/template.c, through far.c) */
obj vararg_setup(obj proc);

/* template slot words: ?, ?1 ?2 ..., ?REST, ?IN, ?OUT (any word that
   starts with ?) and #. The parser reads them as variables when no
   procedure has the name. Inline: used in banks 1 and 9. */
static inline bool is_slot_word(obj w)
{
    obj s = node_a(w);
    char c = (char)node_byte(s, 2);
    if (c == '?')
        return true;
    return c == '#' && node_extra(s) == 1 && node_c(s) == NIL;
}

/* arity of a procref (primitive fixnum or T_PROC; resident, table.c) */
void procref_arity(obj p, uint8_t *dflt, uint8_t *min, uint8_t *max);

#endif
