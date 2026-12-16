/*
 * setup.c — the part of start-up that runs after the code banks are
 * loaded: the evaluator's registers, the permanent words, a binding for
 * each primitive, the turtle. Code bank BANK_SETUP: it runs once, so it
 * shouldn't take low RAM (init.c, resident, loads the banks and calls
 * this through far.c logo_setup). Everything it calls restores the RAM
 * bank, so it is safe to run from a bank.
 */
#if defined(HAL_X16)
#pragma clang section text = ".bank13.text" rodata = ".bank13.rodata"
#endif

#include "core/bank.h"
#include "core/eval.h"
#include "core/word.h"
#include "prims/prims.h"

void turtle_start(void);   /* far.c */

BANKED_ENTRY void logo_setup_impl(void)
{
    eval_init();
    words_init();
    prims_init();
    turtle_start();
}
