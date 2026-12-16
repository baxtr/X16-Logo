/*
 * bankcache.c — demand-paged LRU cache for banked code on the X16.
 *
 * The base cache uses CACHE_BANKS (3) physical RAM bank slots starting at
 * CACHE_BANK0 (memmap.h), keeping the minimum RAM footprint at 96 KB.
 * When spare banked RAM exists above the 32-bank max heap (e.g. 512 KB /
 * 2 MB systems), bank_cache_init() claims up to CODE_BANKS total slots so
 * every code bank is loaded at most once on demand and never evicted
 * (cache_evict == 0 skips LRU maintenance on the hot hit path).
 *
 * Tables live in unused golden RAM ($0491-$04F8, bankasm.s).
 */
#if defined(HAL_X16) && !defined(LOGO_SELFTEST)

#include "core/bank.h"
#include "core/memmap.h"
#include "hal/hal.h"

ZEROPAGE uint8_t bank_cur;
ZEROPAGE uint8_t bank_bsp;
ZEROPAGE uint8_t cache_evict;       /* 1 when cache_n < CODE_BANKS (LRU active) */
ZEROPAGE uint8_t cache_last;        /* cache_n - 1 (last index in bank_lru[]) */

extern uint8_t bank_slot[CODE_BANKS + 1];
extern uint8_t bank_sidx[CODE_BANKS + 1];
extern uint8_t bank_lru[CODE_BANKS];
extern uint8_t slot_bank[CODE_BANKS];

static uint8_t cache_extra0;        /* first spare RAM bank above heap */

void bank_cache_init(uint8_t extra_bank0, uint8_t extra_banks)
{
    cache_extra0 = extra_bank0;
    uint8_t n = extra_banks >= (CODE_BANKS - CACHE_BANKS)
                    ? CODE_BANKS
                    : (uint8_t)(CACHE_BANKS + extra_banks);
    /* Golden RAM isn't zeroed by crt0; clear bank_slot[0..17] and slot_bank[0..16] */
    for (uint8_t i = 0; i <= CODE_BANKS; ++i)
        bank_slot[i] = 0;
    for (uint8_t s = 0; s < n; ++s) {
        slot_bank[s] = 0;
        bank_lru[s] = s;
    }
    cache_last = (uint8_t)(n - 1);
    cache_evict = n < CODE_BANKS;
}

/* Cold cache miss handler, called from bankasm.s with __rc2..__rc19 saved.
 * bankasm.s rotates bank_lru[cache_last] to lru[0] on return. */
__attribute__((used, noinline)) uint8_t bank_miss(uint8_t b)
{
    uint8_t s = bank_lru[cache_last];
    uint8_t old = slot_bank[s];
    if (old)
        bank_slot[old] = 0;
    uint8_t phys = s < CACHE_BANKS ? (uint8_t)(CACHE_BANK0 + s)
                                   : (uint8_t)(cache_extra0 + s - CACHE_BANKS);
    if (!hal_load_bank(b, phys)) {
        con_puts("\nNo bank\n");
        for (;;)
            ;
    }
    slot_bank[s] = b;
    bank_slot[b] = phys;
    bank_sidx[b] = s;
    return phys;
}

#endif
