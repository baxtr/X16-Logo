/* motion_res.c — the resident part of turtle motion (see motion.h):
 * the one routine through which C reads and writes the motion table in
 * bank 5, and, on the host, the motion task itself.
 *
 * Resident because the table is in a RAM bank of its own: code in a
 * code bank can't map bank 5 without unmapping itself. mt_xfer maps it,
 * copies, and maps the caller's bank back, with interrupts off so the
 * task (x16/motion.s, in the 60 Hz interrupt) never sees half a copy and
 * C never sees half a move.
 */
#include "services/motion.h"
#include "hal/hal.h"

uint32_t motion_mask;

#if defined(HAL_X16)
/* the I flag as it was, then interrupts off; and back */
#define IRQ_SAVE()    uint8_t irq_p; __asm__ volatile("php\n pla\n sei" : "=a"(irq_p))
#define IRQ_RESTORE() __asm__ volatile("pha\n plp" : : "a"(irq_p))
#else
#define IRQ_SAVE()    ((void)0)
#define IRQ_RESTORE() ((void)0)
/* the X16 keeps these in golden RAM (x16/motion.s) */
volatile uint8_t mt_on, mt_any, mt_waitonly, mt_inwait;
#endif

#define MT ((volatile uint8_t *)MEM_WINDOW)

void mt_xfer(uint8_t i, uint16_t first, uint8_t n, uint8_t *buf, uint8_t how)
{
    /* a field's stride is MT_N; the ring and globals are plain bytes */
    uint16_t at = i == 0xFF ? first : first * MT_N + i;
    uint8_t step = i == 0xFF ? 1 : MT_N;
    IRQ_SAVE();
    uint8_t saved = mem_bank_get();
    mem_bank_set(MOTION_BANK);
    for (uint8_t k = 0; k < n; ++k, at += step) {
        if (how == MT_ZERO) {
            MT[at] = 0;
        } else if (how == MT_WRITE) {
            MT[at] = buf[k];
        } else {
            buf[k] = MT[at];
            if (how == MT_TAKE && k >= 8)
                MT[at] = 0;
        }
    }
    mem_bank_set(saved);
    IRQ_RESTORE();
}

uint8_t mt_get(uint8_t field, uint8_t i)
{
    uint8_t v;
    mt_xfer(i, field, 1, &v, MT_READ);
    return v;
}

void mt_set(uint8_t field, uint8_t i, uint8_t v) { mt_xfer(i, field, 1, &v, MT_WRITE); }

void mt_flags(uint8_t i, uint8_t clr, uint8_t set)
{
    IRQ_SAVE();
    uint8_t saved = mem_bank_get();
    mem_bank_set(MOTION_BANK);
    volatile uint8_t *f = &MT[MT_FLAGS * MT_N + i];
    *f = (uint8_t)((*f & ~clr) | set);
    mem_bank_set(saved);
    IRQ_RESTORE();
}

#if defined(HAL_HOST)
/* The motion task, in C for the host: exactly what x16/motion.s does
   on the X16 each VSYNC (read that file for the why). The host calls it
   once per tick of WAIT (hal_host.c), so tests are deterministic; the
   X16 test build moves turtles only during WAIT too (mt_waitonly). */
#define F(f, i) MT[(f) * MT_N + (i)]
#define G(g)    MT[MT_G + (g)]

static int32_t get32(uint8_t f, uint8_t i)   /* fields f..f+3: a fix16 */
{
    return (int32_t)(F(f, i) | (uint32_t)F(f + 1, i) << 8 | (uint32_t)F(f + 2, i) << 16 |
                     (uint32_t)F(f + 3, i) << 24);
}

static void put32(uint8_t f, uint8_t i, int32_t v)
{
    for (uint8_t k = 0; k < 4; ++k)
        F(f + k, i) = (uint8_t)((uint32_t)v >> (8 * k));
}

static int32_t get24(uint8_t f, uint8_t i)   /* fields f..f+2: 8.16 */
{
    uint32_t v = F(f, i) | (uint32_t)F(f + 1, i) << 8 | (uint32_t)F(f + 2, i) << 16;
    return (int32_t)(v << 8) >> 8;   /* sign from bit 23 */
}

static int16_t get16(uint8_t f, uint8_t i) { return (int16_t)(F(f, i) | F(f + 1, i) << 8); }

static void put16(uint8_t f, uint8_t i, int16_t v)
{
    F(f, i) = (uint8_t)v;
    F(f + 1, i) = (uint8_t)((uint16_t)v >> 8);
}

static void move_one(uint8_t i)
{
    int16_t w = (int16_t)(G(G_WL) | G(G_WH) << 8), h = (int16_t)(G(G_HL) | G(G_HH) << 8);
    int16_t hw = (int16_t)(G(G_HWL) | G(G_HWH) << 8), hh = (int16_t)(G(G_HHL) | G(G_HHH) << 8);
    int32_t x = get32(MT_X0, i) + get24(MT_VX0, i), y = get32(MT_Y0, i) + get24(MT_VY0, i);
    /* the pixel, rounding the fraction (as turtle.c px, py) */
    int16_t p = (int16_t)(((x + 0x8000) >> 16) + hw);
    int16_t q = (int16_t)(hh - ((y + 0x8000) >> 16));
    uint8_t mode = G(G_MODE);
    if (mode == TURTLE_WRAP) {
        if (p < 0) {
            x += (int32_t)w << 16;
            p += w;
            put16(MT_UXL, i, (int16_t)(get16(MT_UXL, i) - w));
        } else if (p >= w) {
            x -= (int32_t)w << 16;
            p -= w;
            put16(MT_UXL, i, (int16_t)(get16(MT_UXL, i) + w));
        }
        if (q < 0) {               /* above the top: y too large */
            y -= (int32_t)h << 16;
            q += h;
            put16(MT_UYL, i, (int16_t)(get16(MT_UYL, i) - h));
        } else if (q >= h) {
            y += (int32_t)h << 16;
            q -= h;
            put16(MT_UYL, i, (int16_t)(get16(MT_UYL, i) + h));
        }
    } else {
        bool out = mode == TURTLE_FENCE ? p < 0 || p >= w || q < 0 || q >= h
                                        : (x >> 16) < -8192 || (x >> 16) > 8191 || (y >> 16) < -8192 ||
                                              (y >> 16) > 8191;
        if (out) {   /* stays where it was */
            F(MT_FLAGS, i) = (uint8_t)((F(MT_FLAGS, i) & ~MF_MOVING) | MF_STOPPED);
            return;
        }
    }
    put32(MT_X0, i, x);
    put32(MT_Y0, i, y);
    if (F(MT_FLAGS, i) & MF_SHOWN)
        spr_move((uint8_t)(i + 1), p, q);
    if (!(F(MT_FLAGS, i) & MF_PEN))
        return;
    if (!(F(MT_FLAGS, i) & MF_DOTS)) {
        F(MT_PEND, i) = 1;
        mt_any = 1;
        return;
    }
    if (++F(MT_DOTC, i) < F(MT_DOTN, i))
        return;
    F(MT_DOTC, i) = 0;
    uint8_t hd = G(G_HEAD), nx = (uint8_t)((hd + 1) & (MT_RN - 1));
    if (nx == G(G_TAIL))
        return;   /* full: this dot is dropped */
    F(RB_N, hd) = (uint8_t)(i + 1);
    F(RB_XL, hd) = (uint8_t)p;
    F(RB_XH, hd) = (uint8_t)((uint16_t)p >> 8);
    F(RB_YL, hd) = (uint8_t)q;
    F(RB_YH, hd) = (uint8_t)((uint16_t)q >> 8);
    G(G_HEAD) = nx;
    mt_any = 1;
}

void motion_tick(void)
{
    if (!mt_on)
        return;
    uint8_t saved = mem_bank_get();
    mem_bank_set(MOTION_BANK);
    for (int8_t i = MT_N - 1; i >= 0; --i)
        if (F(MT_FLAGS, i) & MF_MOVING)
            move_one((uint8_t)i);
    mem_bank_set(saved);
}
#endif
