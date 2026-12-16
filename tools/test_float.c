/* test_float.c — checks src/hal/x16/float.c (the X16's replacements for
   the compiler's int -> float and float comparison helpers) against the
   host's own floats, which follow IEEE 754 exactly.

     cc -O2 -o /tmp/test_float tools/test_float.c && /tmp/test_float

   The X16 file is compiled here under other names (the host has its own
   helpers with the real ones). Prints "float helpers: ok" or each
   mismatch. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FLOAT_TEST
#define __floatunsisf t_floatunsisf
#define __floatsisf   t_floatsisf
#define __lesf2       t_lesf2
#define __gesf2       t_gesf2
#define __unordsf2    t_unordsf2
#define __ltsf2       t_ltsf2
#define __eqsf2       t_eqsf2
#define __nesf2       t_nesf2
#define __gtsf2       t_gtsf2
#include "../src/hal/x16/float.c"

static unsigned bad;

static uint32_t rnd(void)   /* xorshift32 */
{
    static uint32_t s = 2463534242u;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}

static uint32_t fbits(float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    return u;
}

static float fval(uint32_t u)
{
    float f;
    memcpy(&f, &u, 4);
    return f;
}

static void conv(int32_t v)
{
    if (fbits(t_floatsisf(v)) != fbits((float)v) && bad++ < 20)
        printf("floatsisf %ld: %08x, want %08x\n", (long)v, fbits(t_floatsisf(v)), fbits((float)v));
    uint32_t u = (uint32_t)v;
    if (fbits(t_floatunsisf(u)) != fbits((float)u) && bad++ < 20)
        printf("floatunsisf %lu: %08x, want %08x\n", (unsigned long)u, fbits(t_floatunsisf(u)),
               fbits((float)u));
}

static void cmp(float a, float b)
{
    int ok = (t_lesf2(a, b) <= 0) == (a <= b) && (t_ltsf2(a, b) < 0) == (a < b) &&
             (t_eqsf2(a, b) == 0) == (a == b) && (t_nesf2(a, b) != 0) == (a != b) &&
             (t_gesf2(a, b) >= 0) == (a >= b) && (t_gtsf2(a, b) > 0) == (a > b) &&
             (t_unordsf2(a, b) != 0) == (isnan(a) || isnan(b));
    if (!ok && bad++ < 20)
        printf("compare %08x %08x (%g %g)\n", fbits(a), fbits(b), a, b);
}

int main(void)
{
    /* conversions: edges, every power of 2 and its neighbours, random */
    int32_t edge[] = {0, 1, -1, 2, 3, 16777215, 16777216, 16777217, 16777218, 16777219,
                      33554431, 33554433, 2147483647, -2147483647, (int32_t)0x80000000u,
                      0x7FFFFF80, 0x7FFFFFC0, -16777217};
    for (unsigned i = 0; i < sizeof edge / sizeof edge[0]; ++i)
        conv(edge[i]);
    for (int s = 0; s < 32; ++s)
        for (int d = -3; d <= 3; ++d) {
            conv((int32_t)((1u << s) + (uint32_t)d));
            conv(-(int32_t)((1u << s) + (uint32_t)d));
        }
    for (long i = 0; i < 4000000; ++i) {
        uint32_t r = rnd();
        conv((int32_t)r);
        conv((int32_t)(r >> (rnd() & 31)));   /* small ones too */
    }

    /* comparisons: special values against each other, then random
       bit patterns (NaNs, infinities, denormals included), and nearby
       pairs */
    float sp[] = {0.0f, -0.0f, 1.0f, -1.0f, INFINITY, -INFINITY, NAN, -NAN,
                  fval(1), fval(0x80000001u), fval(0x7F7FFFFFu), fval(0xFF7FFFFFu),
                  1.5f, -1.5f, 3.0e-39f, -3.0e-39f, fval(0x7FC00001u)};
    unsigned n = sizeof sp / sizeof sp[0];
    for (unsigned i = 0; i < n; ++i)
        for (unsigned j = 0; j < n; ++j)
            cmp(sp[i], sp[j]);
    for (long i = 0; i < 4000000; ++i) {
        uint32_t x = rnd(), y = rnd();
        cmp(fval(x), fval(y));
        cmp(fval(x), fval(x ^ (rnd() & 3)));   /* nearly equal */
        cmp(fval(x), fval(x ^ 0x80000000u));   /* opposite signs */
    }

    if (bad)
        printf("float helpers: %u mismatches\n", bad);
    else
        printf("float helpers: ok\n");
    return bad != 0;
}
