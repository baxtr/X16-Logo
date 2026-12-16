/* stack.c — evaluator stack (see stack.h). The functions here restore the
   RAM bank they found and stay out of line (see core/bank.h). */
#include "core/stack.h"
#include "core/error.h"
#include "core/heap.h"
#include "services/edbuf.h"

#define BANKSAFE __attribute__((noinline))

ZEROPAGE uint16_t sp;          /* used by core/raw_x16.s */
ZEROPAGE uint8_t stack_bank0;
ZEROPAGE uint8_t stack_max_hi; /* high byte of STACK_MAX, used by raw_x16.s */
uint8_t stack_banks;

void stack_init(uint8_t first_bank, uint8_t nbanks)
{
    stack_bank0 = first_bank;
    stack_banks = nbanks;
    stack_max_hi = (uint8_t)((nbanks << 4) - 1);
    sp = 0;
    ed_banks = nbanks >= 6 ? 5 : 2;
}

void stack_overflow(void) { err_simple(2, "Stack overflow"); }

BANKSAFE obj sget(uint16_t i)
{
    PROF(stack);
    uint8_t saved = mem_bank_get();
    obj v = sraw_get(i);
    mem_bank_set(saved);
    return v;
}

BANKSAFE void sset(uint16_t i, obj v)
{
    PROF(stack);
    uint8_t saved = mem_bank_get();
    sraw_set(i, v);
    mem_bank_set(saved);
}

void spush(obj v)
{
    if (sp >= STACK_MAX)
        stack_overflow();
    sset(sp++, v);
}

obj spop(void) { return sget(--sp); }
