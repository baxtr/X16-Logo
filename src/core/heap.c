/*
 * heap.c — nodes in banked RAM, addressed by 16-bit handles.
 *
 * Storage is planar (see heapraw.h): 1024 nodes per 8 KB bank, one 1 KB
 * plane per node byte, so a field lives at  plane + (handle & $3FF)  in
 * bank  heap_bank0 + (handle >> 10).
 *
 * Mark-and-sweep collector. Mark bit = bit 7 of the tag byte. Marking uses
 * a small explicit stack; if it overflows, the heap is rescanned for marked
 * nodes with unmarked children until nothing changes (no C recursion).
 *
 * The public accessors restore the RAM bank they found, so banked code may
 * call them; they are kept out of line so the optimiser can never copy a
 * bank switch into banked code (see core/bank.h).
 */
#include "core/heap.h"
#include "core/error.h"
#include "core/heapraw.h"
#include "hal/hal.h"

#define BANKSAFE __attribute__((noinline))

ZEROPAGE uint8_t heap_bank0;   /* used by core/raw_x16.s */
/* number of handle slots, incl. reserved 0-2 (a whole number of 1024-node
   banks). In zero page, and not static: core/raw_x16.s's mark reads it */
ZEROPAGE uint16_t heap_n;
static obj      freelist;
static uint16_t nfree;
static uint16_t ngc;

#if defined(HAL_HOST)
struct prof_counts prof;

/* LOGO_GC_STRESS=1 (host only, an audit tool): collect before every
   allocation, and stop at once if code reads or writes a node that has
   been freed. A C local holding a handle across an allocation without
   PROTECT then fails on the first test that reaches it, instead of
   rarely and silently. Slow: run with a small heap (LOGO_BANKS=8). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int gc_stress = -1;   /* -1: not read from the environment yet */
static bool stress_on(void)
{
    if (gc_stress < 0)
        gc_stress = getenv("LOGO_GC_STRESS") != NULL;
    return gc_stress;
}
static void check_live(obj h, const char *what)
{
    if (stress_on() && (HPL(hraw_map(h), P_TAG) & 0x7F) == T_FREE) {
        fprintf(stderr, "LOGO_GC_STRESS: %s of freed node %u\n", what, h);
        abort();
    }
}
#define CHECK_LIVE(h, what) check_live(h, what)
#else
#define CHECK_LIVE(h, what) ((void)0)
#endif

/* which of a/b/c (bits 0/1/2) hold handles, per tag. volatile: without
   it the compiler turns push_mark's "!gc_trace_mask[t]" into a bit test,
   (1 << t) & mask, and on the 6502 that variable shift is a call to the
   16-bit shift helper for every node marked (Step 9b profile); a table
   read is one indexed load. Not static: core/raw_x16.s's mark reads it
   too (gc_trace_mask). */
const volatile uint8_t gc_trace_mask[T__COUNT] = {
    [T_FREE] = 0, [T_SPECIAL] = 0, [T_CONS] = 3, [T_WORD] = 7, [T_STR] = 4,
    [T_BIND] = 7, [T_INT] = 0, [T_FLOAT] = 0, [T_PROC] = 7, [T_TCONST] = 1,
    [T_TVAR] = 3, [T_TCALL] = 7, [T_ARRAY] = 4, [T_AVEC] = 7,
};

static void init_node(volatile uint8_t *p, uint8_t tag, obj a, obj b, obj c)
{
    HPL(p, P_TAG) = tag;
    HPL(p, P_EXTRA) = 0;
    hraw_set16(p, P_ALO, a);
    hraw_set16(p, P_BLO, b);
    hraw_set16(p, P_CLO, c);
}

void heap_init(uint8_t first_bank, uint8_t nbanks)
{
    heap_bank0 = first_bank;
    uint32_t n = (uint32_t)nbanks * 1024u;
    heap_n = n > 32768u ? 32768u : (uint16_t)n;

    uint8_t saved = mem_bank_get();
    init_node(hraw_map(UNBOUND), T_SPECIAL, NIL, NIL, NIL);
    init_node(hraw_map(NOVALUE), T_SPECIAL, NIL, NIL, NIL);

    freelist = NIL;
    nfree = 0;
    for (uint16_t h = heap_n - 1; h >= FIRST_NODE; --h) {
        init_node(hraw_map(h), T_FREE, freelist, NIL, NIL);
        freelist = h;
        ++nfree;
    }
    mem_bank_set(saved);
}

uint16_t heap_size(void) { return heap_n - FIRST_NODE; }
uint16_t heap_free(void) { return nfree; }
uint16_t gc_count(void) { return ngc; }

/* ---- allocation ------------------------------------------------------ */

#define RESERVE 64   /* keep some nodes back so error recovery can run */

static obj nn_roots[3];

/* leaves a heap bank mapped; callers restore */
static obj alloc_raw(void)
{
    PROF(alloc);
#if defined(HAL_HOST)
    if (stress_on())
        gc_collect();
#endif
    if (nfree <= RESERVE) {
        gc_collect();
        if (nfree <= RESERVE) {
            if (!freelist)
                err_simple(1, "Out of space");
            /* let this allocation through, but stop the program */
            if (nfree <= RESERVE / 2)
                err_simple(1, "Out of space");
        }
    }
    obj h = freelist;
    freelist = hraw_a(h);
    --nfree;
    return h;
}

BANKSAFE obj node_new(uint8_t tag, obj a, obj b, obj c)
{
    uint8_t saved = mem_bank_get();
    nn_roots[0] = a;
    nn_roots[1] = b;
    nn_roots[2] = c;
    obj h = alloc_raw();
    nn_roots[0] = nn_roots[1] = nn_roots[2] = NIL;
    init_node(hraw_map(h), tag, a, b, c);
    mem_bank_set(saved);
    return h;
}

BANKSAFE obj node_new_data(uint8_t tag, uint16_t a, uint16_t b)
{
    uint8_t saved = mem_bank_get();
    obj h = alloc_raw();
    init_node(hraw_map(h), tag, a, b, NIL);
    mem_bank_set(saved);
    return h;
}

/* ---- accessors ------------------------------------------------------- */

BANKSAFE uint8_t node_byte(obj h, uint8_t plane)
{
    PROF(node_rd);
    uint8_t saved = mem_bank_get();
    CHECK_LIVE(h, "read");
    uint8_t v = HPL(hraw_map(h), plane);
    mem_bank_set(saved);
    return v;
}

BANKSAFE void node_set_byte(obj h, uint8_t plane, uint8_t v)
{
    PROF(node_wr);
    uint8_t saved = mem_bank_get();
    CHECK_LIVE(h, "write");
    HPL(hraw_map(h), plane) = v;
    mem_bank_set(saved);
}

#if !defined(HAL_X16)
/* on the X16 node_tag/extra/a/b/c are in core/raw_x16.s */
static BANKSAFE obj rd_field(obj h, uint8_t lo)
{
    PROF(node_rd);
    uint8_t saved = mem_bank_get();
    CHECK_LIVE(h, "read");
    obj v = hraw_16(hraw_map(h), lo);
    mem_bank_set(saved);
    return v;
}

#endif

static BANKSAFE void wr_field(obj h, uint8_t lo, obj v)
{
    PROF(node_wr);
    uint8_t saved = mem_bank_get();
    CHECK_LIVE(h, "write");
    hraw_set16(hraw_map(h), lo, v);
    mem_bank_set(saved);
}

#if !defined(HAL_X16)
uint8_t node_tag(obj h) { return node_byte(h, P_TAG) & 0x7F; }
uint8_t node_extra(obj h) { return node_byte(h, P_EXTRA); }
obj node_a(obj h) { return rd_field(h, P_ALO); }
obj node_b(obj h) { return rd_field(h, P_BLO); }
obj node_c(obj h) { return rd_field(h, P_CLO); }
#endif
void node_set_extra(obj h, uint8_t v) { node_set_byte(h, P_EXTRA, v); }
void node_set_a(obj h, obj v) { wr_field(h, P_ALO, v); }
void node_set_b(obj h, obj v) { wr_field(h, P_BLO, v); }
void node_set_c(obj h, obj v) { wr_field(h, P_CLO, v); }

obj cons(obj a, obj d) { return node_new(T_CONS, a, d, NIL); }

uint16_t list_length(obj l)
{
    uint16_t n = 0;
    for (; l != NIL; l = cdr(l))
        ++n;
    return n;
}

void lb_init(lbuild *b) { b->head = b->tail = NIL; }

void lb_add(lbuild *b, obj x)
{
    obj c = cons(x, NIL);
    if (b->head == NIL)
        b->head = c;
    else
        node_set_b(b->tail, c);
    b->tail = c;
}

/* ---- protection stack ------------------------------------------------ */

#define PROT_MAX 96
static obj *prot[PROT_MAX];
static uint8_t nprot;

void gc_protect(obj *p)
{
    if (nprot >= PROT_MAX)
        err_simple(0, "Internal error: protect overflow");
    prot[nprot++] = p;
}
void gc_unprotect(uint8_t n) { nprot -= n; }
uint8_t gc_protect_depth(void) { return nprot; }
void gc_protect_restore(uint8_t depth) { nprot = depth; }

/* ---- marking (only during gc_collect, which restores the bank) -------- */

/*
 * Mark: a node reachable from a root gets bit 7 of its tag set. A node
 * whose tag has handle fields (gc_trace_mask) is pushed on a small mark
 * stack when it is marked, and drain() then marks what its fields point
 * at, and so on until the stack is empty: no C recursion (the 6502's
 * stack is 256 bytes). When the mark stack is full a node is marked but
 * not pushed and gc_movf is set; finish_overflow() then scans the whole
 * heap for marked nodes whose fields may not have been followed.
 *
 * On the X16 push_mark, trace_fields and drain are in assembly
 * (core/raw_x16.s heap_push_mark, heap_trace_fields, heap_drain): with
 * the sweep in assembly too, the mark is the larger part of a collection
 * once a program holds much data (Step 9b). The C versions below are the
 * host build's, and the specification: the X16 ones must mark exactly
 * the same nodes (the order may differ; only the set of marked nodes
 * matters). The mark stack's handles are kept as two byte arrays (low
 * and high bytes) so the assembly reaches an entry with one index.
 */
#define MSTK 64
ZEROPAGE uint8_t gc_msp;     /* entries on the mark stack */
uint8_t gc_mstk_lo[MSTK];    /* the mark stack: handles' low bytes ... */
uint8_t gc_mstk_hi[MSTK];    /* ... and high bytes */
uint8_t gc_movf;             /* 1: a node was marked but not pushed */

static inline bool is_heap_ptr(obj o) { return !IS_FIX(o) && o >= FIRST_NODE && o < heap_n; }

#if defined(HAL_X16)
void heap_push_mark(obj o);
void heap_trace_fields(obj o);
void heap_drain(void);
#define push_mark heap_push_mark
#define trace_fields heap_trace_fields
#define drain heap_drain
#else
/* mark o if it is an unmarked node; push it if it has handle fields */
static void push_mark(obj o)
{
    if (!is_heap_ptr(o))
        return;
    volatile uint8_t *p = hraw_map(o);
    uint8_t t = HPL(p, P_TAG);
    if (t & 0x80)
        return;   /* marked already: its fields are (or will be) followed */
    HPL(p, P_TAG) = t | 0x80;
    if (!gc_trace_mask[t])
        return;   /* no handle fields: nothing to follow */
    if (gc_msp < MSTK) {
        gc_mstk_lo[gc_msp] = (uint8_t)o;
        gc_mstk_hi[gc_msp++] = (uint8_t)(o >> 8);
    } else {
        gc_movf = 1;
    }
}

/* mark what o's handle fields point at. All three are read before any
   is marked: push_mark maps other banks. */
static void trace_fields(obj o)
{
    volatile uint8_t *p = hraw_map(o);
    uint8_t m = gc_trace_mask[HPL(p, P_TAG) & 0x7F];
    obj a = hraw_16(p, P_ALO), b = hraw_16(p, P_BLO), c = hraw_16(p, P_CLO);
    if (m & 1) push_mark(a);
    if (m & 2) push_mark(b);
    if (m & 4) push_mark(c);
}

/* follow the fields of everything on the mark stack, until it is empty */
static void drain(void)
{
    while (gc_msp) {
        --gc_msp;
        trace_fields((obj)(gc_mstk_lo[gc_msp] | gc_mstk_hi[gc_msp] << 8));
    }
}
#endif

void gc_mark(obj o)
{
    push_mark(o);
    drain();
}

void gc_mark_node_only(obj o)
{
    if (is_heap_ptr(o))
        HPL(hraw_map(o), P_TAG) |= 0x80;
}

bool gc_is_marked(obj o) { return is_heap_ptr(o) && (HPL(hraw_map(o), P_TAG) & 0x80); }

void gc_unmark(obj o)
{
    if (is_heap_ptr(o))
        HPL(hraw_map(o), P_TAG) &= 0x7F;
}

static void finish_overflow(void)
{
    while (gc_movf) {
        gc_movf = 0;
        for (uint16_t h = FIRST_NODE; h < heap_n; ++h) {
            uint8_t t = HPL(hraw_map(h), P_TAG);
            if ((t & 0x80) && gc_trace_mask[t & 0x7F]) {
                trace_fields(h);
                drain();
            }
        }
    }
}

/* ---- sweeping (only during gc_collect, which restores the bank) ------- */

/* Sweep heap bank k (nodes k*1024 .. k*1024+1023; bank 0 from
   FIRST_NODE): unmark the marked nodes and put the others on the free
   list, highest handle first, so the list comes out in handle order and
   allocation fills the heap from the bottom up. The bank is mapped once
   for its 1024 nodes and each node is reached by its index into the
   planes (heapraw.h): mapping each node through hraw_map made the sweep
   ~85% of a collection (Step 9b, x16emu profile). Each bank's sweep
   stands alone (its only state is freelist and nfree), so a sweep could
   later be spread over frames, a bank at a time. */
#if defined(HAL_X16)
/* in assembly (core/raw_x16.s), which keeps the free list and count in
   these while it runs */
obj sweep_fl;
uint16_t sweep_nf;
void heap_sweep_bank(uint8_t k);

static void sweep_bank(uint8_t k)
{
    sweep_fl = freelist;
    sweep_nf = nfree;
    heap_sweep_bank(k);
    freelist = sweep_fl;
    nfree = sweep_nf;
}
#else
static void sweep_bank(uint8_t k)
{
    mem_bank_set((uint8_t)(heap_bank0 + k));
    volatile uint8_t *tag = MEM_WINDOW + ((uint16_t)P_TAG << 10);
    volatile uint8_t *alo = MEM_WINDOW + ((uint16_t)P_ALO << 10);
    volatile uint8_t *ahi = MEM_WINDOW + ((uint16_t)P_AHI << 10);
    obj fl = freelist;
    uint16_t nf = nfree;
    uint16_t base = (uint16_t)k << 10;
    uint16_t lo = k ? 0 : FIRST_NODE;
    for (uint16_t i = 1024; i-- > lo;) {
        uint8_t t = tag[i];
        if (t & 0x80) {
            tag[i] = t & 0x7F;
        } else {
            tag[i] = T_FREE;
            alo[i] = (uint8_t)fl;
            ahi[i] = (uint8_t)(fl >> 8);
            fl = base | i;
            ++nf;
        }
    }
    freelist = fl;
    nfree = nf;
}
#endif

static void sweep_all(void)
{
    freelist = NIL;
    nfree = 0;
    for (uint8_t k = (uint8_t)(heap_n >> 10); k-- > 0;)
        sweep_bank(k);
}

#if defined(HAL_HOST)
/* LOGO_GC_CHECK=1 (host only, an audit tool): sweep each collection both
   ways, the bank-at-a-time sweep above and the simple node-at-a-time one
   it replaced, from copies of the same marked heap, and stop at once
   unless the heaps, free list and free count come out identical. */
static void sweep_simple(void)
{
    freelist = NIL;
    nfree = 0;
    for (uint16_t h = heap_n - 1; h >= FIRST_NODE; --h) {
        volatile uint8_t *p = hraw_map(h);
        uint8_t t = HPL(p, P_TAG);
        if (t & 0x80) {
            HPL(p, P_TAG) = t & 0x7F;
        } else {
            HPL(p, P_TAG) = T_FREE;
            hraw_set16(p, P_ALO, freelist);
            freelist = h;
            ++nfree;
        }
    }
}

static void heap_copy(uint8_t *buf, bool out)
{
    for (uint8_t k = 0; k < (uint8_t)(heap_n >> 10); ++k) {
        mem_bank_set((uint8_t)(heap_bank0 + k));
        uint8_t *w = (uint8_t *)MEM_WINDOW, *b = buf + (size_t)k * BANK_SIZE;
        if (out)
            memcpy(b, w, BANK_SIZE);
        else
            memcpy(w, b, BANK_SIZE);
    }
}

static void sweep(void)
{
    static int check = -1;
    if (check < 0)
        check = getenv("LOGO_GC_CHECK") != NULL;
    if (!check) {
        sweep_all();
        return;
    }
    size_t size = (size_t)(heap_n >> 10) * BANK_SIZE;
    uint8_t *marked = malloc(size), *simple = malloc(size), *now = malloc(size);
    if (!marked || !simple || !now)
        abort();
    heap_copy(marked, true);
    sweep_simple();
    obj fl = freelist;
    uint16_t nf = nfree;
    heap_copy(simple, true);
    heap_copy(marked, false);
    sweep_all();
    heap_copy(now, true);
    if (memcmp(simple, now, size) || fl != freelist || nf != nfree) {
        fprintf(stderr, "LOGO_GC_CHECK: the sweeps differ (free list %u/%u, free %u/%u)\n", fl,
                freelist, nf, nfree);
        abort();
    }
    free(marked);
    free(simple);
    free(now);
}
#else
#define sweep sweep_all
#endif

BANKSAFE void gc_collect(void)
{
    uint8_t saved = mem_bank_get();
    ++ngc;
    eval_gc_before();

    for (uint8_t i = 0; i < nprot; ++i)
        gc_mark(*prot[i]);
    for (uint8_t i = 0; i < 3; ++i)
        gc_mark(nn_roots[i]);
    words_gc_mark();
    eval_gc_mark();
    finish_overflow();
    words_gc_prune();
    finish_overflow();

    sweep();
    mem_bank_set(saved);
}
