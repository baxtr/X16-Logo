/*
 * bankcache.c — demand-paged LRU cache for banked code on the X16.
 *
 * The hot hit path lives in hal/x16/bankasm.s (bank_enter_asm /
 * bank_leave_asm / bank_map_asm) so FAR wrappers preserve A, X and
 * __rc2..__rc19 with zero register spills. This file holds the cache
 * tables, initialisation, and the cold miss handler bank_miss().
 */
#if defined(HAL_X16) && !defined(LOGO_SELFTEST)

#include "core/bank.h"
#include "core/memmap.h"
#include "hal/hal.h"

#define BANK_STACK_MAX 24

ZEROPAGE uint8_t bank_cur;
ZEROPAGE uint8_t bank_bsp;
uint8_t bank_stack[BANK_STACK_MAX];
uint8_t bank_slot[CODE_BANKS + 1];  /* physical RAM bank for logical b (0 = absent) */
uint8_t bank_lru[CACHE_BANKS];      /* slot order: MRU at [0], LRU at [CACHE_BANKS-1] */
uint8_t miss_rc[18];                /* __rc2..__rc19 saved across bank_miss */
static uint8_t slot_bank[CACHE_BANKS];

void bank_cache_init(void)
{
    bank_cur = 0;
    bank_bsp = 0;
    for (uint8_t b = 0; b <= CODE_BANKS; ++b)
        bank_slot[b] = 0;
    for (uint8_t s = 0; s < CACHE_BANKS; ++s) {
        slot_bank[s] = 0;
        bank_lru[s] = s;
    }
}

/* Cold cache miss handler, called from bankasm.s with __rc2..__rc19 saved. */
__attribute__((used, noinline)) uint8_t bank_miss(uint8_t b)
{
    uint8_t s = bank_lru[CACHE_BANKS - 1];
    uint8_t phys = (uint8_t)(CACHE_BANK0 + s);
    uint8_t old = slot_bank[s];
    if (old)
        bank_slot[old] = 0;
    if (!hal_load_bank(b, phys)) {
        con_puts("\nCan't load code bank\n");
        for (;;)
            ;
    }
    slot_bank[s] = b;
    bank_slot[b] = phys;
    for (uint8_t i = CACHE_BANKS - 1; i > 0; --i)
        bank_lru[i] = bank_lru[i - 1];
    bank_lru[0] = s;
    return phys;
}

#endif
