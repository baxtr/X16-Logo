/* init.c — interpreter startup and shutdown flag (resident). */
#include "core/bank.h"
#include "core/eval.h"
#include "core/heap.h"
#include "core/memmap.h"
#include "core/repl.h"
#include "core/stack.h"
#include "core/word.h"
#include "prims/prims.h"

void logo_setup(void);    /* far.c */

bool logo_quit;

void repl_quit(void) { logo_quit = true; }

int8_t logo_init(void)
{
    uint16_t banks16 = mem_bank_count();
    if (banks16 < MIN_BANKS)
        return LOGO_INIT_NO_MEMORY;
    uint8_t banks = banks16 > 255 ? 255 : (uint8_t)banks16;
    uint8_t sb = banks >= (STACK_BANK0 + STACK_BANKS_MAX + HEAP_BANKS_MIN)
                     ? STACK_BANKS_MAX
                     : STACK_BANKS_MIN;
    uint8_t hb0 = (uint8_t)(STACK_BANK0 + sb);
    uint8_t heap_banks = (uint8_t)(banks - hb0);
    if (heap_banks > HEAP_BANKS_MAX)
        heap_banks = HEAP_BANKS_MAX;
    uint8_t extra0 = (uint8_t)(hb0 + heap_banks);
    bank_cache_init(extra0, banks > extra0 ? (uint8_t)(banks - extra0) : 0);
    if (!hal_load_code())
        return LOGO_INIT_NO_CODE;
    heap_init(hb0, heap_banks);
    stack_init(STACK_BANK0, sb);
    logo_setup();   /* the rest, from a code bank (setup.c) */
    return LOGO_INIT_OK;
}
