/*
 * control.c — control primitives that aren't evaluator states: TEST,
 * and the TEST state read by IFTRUE / IFFALSE. Code bank BANK_CONTROL
 * (with core/unwind.c); IFTRUE and IFFALSE themselves run in the
 * evaluator, as IF does (eval.c), and reach test_get through far.c.
 *
 * TEST's value is kept in a variable whose name (" test", with a
 * space) a program won't use by accident, made local to the procedure
 * that runs TEST (eval_local). That gives UCBLogo's rule: the result is
 * seen by that procedure and the procedures it calls, and is gone when
 * it returns; at top level it simply stays.
 */
#if defined(HAL_X16)
#pragma clang section text = ".bank9.text" rodata = ".bank9.rodata"
#endif

#include "core/bank.h"
#include "core/error.h"
#include "core/eval.h"
#include "core/heap.h"
#include "core/word.h"
#include "prims/prims.h"

static obj test_word(void) { return intern_cstr(" test"); }

/* TEST tf */
obj p_test(void)
{
    obj v = truth_obj(arg_truth(0));
    obj w = test_word();
    eval_local(w);
    node_set_a(word_bind(w), v);
    return NOVALUE;
}

/* Should IFTRUE / IFFALSE (the current primitive) run its list: does
   the last TEST agree? They share IF's evaluator code (prims/table.c);
   the third letter of the name tells them apart. Error 25 if there is
   no TEST. */
BANKED_ENTRY bool test_get_impl(void)
{
    obj b = word_bind(test_word());
    obj v = b == NIL ? UNBOUND : node_a(b);
    if (v == UNBOUND) {
        err_begin();
        err_code = 25;
        err_str(prim_name(cur_prim));
        err_str(BSTR(" without TEST"));
        err_throw();
    }
    return (v == w_true) != (prim_name(cur_prim)[2] == 'f');
}
