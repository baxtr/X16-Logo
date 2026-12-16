/* eval.h — the evaluator: an explicit-stack machine over call trees. */
#ifndef EVAL_H
#define EVAL_H

#include "core/obj.h"

void eval_init(void);
void eval_line(obj tokens);        /* run one top-level instruction line */
void eval_call(obj proc);          /* run a procedure of no inputs (WHEN at the prompt) */
bool eval_in_when(void);           /* is a WHEN handler running? */
void eval_reset(void);             /* after an error: restore bindings    */
obj  eval_current_proc(void);      /* procref running now, or NIL         */

/* CATCH "ERROR: after an error, unwind to the innermost CATCH "ERROR
   frame (true), or find none (false: report the error, eval_reset). */
bool eval_catch_error(void);
void eval_resume(void);            /* carry on after eval_catch_error     */

/* Frames that THROW and errors must unwind besides procedure frames -
   loops and CATCH - are chained through `xp`: the stack index of the
   innermost one's top entry, 0 if none (entry 0 is always K_DONE). The
   entry below the top holds mkfix(primitive index), saying which kind;
   the frame's lowest entry holds the previous xp (stack_enc). Loop
   frames (prims/loops.c) are LOOP_FRAME entries, CATCH frames
   ([prev_xp][tag][rp][prim][K_CATCH]) CATCH_FRAME; XP_LINK gives the
   index of a frame's link entry from its top x and kind. */
extern uint16_t xp;
#define LOOP_FRAME  11
#define CATCH_FRAME 5
#define XP_LINK(x, ctl) \
    ((uint16_t)((x) - ((ctl) == CTL_CATCH ? CATCH_FRAME - 1 : LOOP_FRAME - 1)))

/* services for primitives */
void eval_local(obj word);
obj  eval_repcount(void);

/* parsed trees of an instruction list, from the evaluator's cache (keyed
   by the list and defgen); for code in any bank */
obj eval_list_trees(obj list);

#endif
