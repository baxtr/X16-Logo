/* float.c — small replacements for some of the compiler's soft-float
   helpers (X16 only; resident, as code in every bank calls them).

   llvm-mos's runtime library (compiler-rt, generic C) brings in about
   2.4 KB of resident code for int -> float conversion and for float
   comparisons: __floatsisf 914 bytes, __floatunsisf 852, __lesf2 (with
   __ltsf2 __eqsf2 __nesf2) 280, __gesf2 (and __gtsf2) 321, __unordsf2
   95. The linker takes a helper from the library only if nothing
   defines it, so these definitions replace them. They give exactly
   the same results (IEEE single, round to nearest, ties to even;
   tools/test_float.c checks them against the host's floats).

   Comparisons return a 32-bit int, as the compiler expects: negative,
   zero or positive for a < b, a == b, a > b. With a NaN (unordered),
   __lesf2 and its aliases give 1 and __gesf2 / __gtsf2 give -1, so
   every ordered test is false and only != is true. +0 and -0 are
   equal. */
#include <stdint.h>

/* the compiler calls these by name, after link-time optimisation has
   run: `used` keeps them from being dropped before then */
#define RTLIB __attribute__((used, noinline))

static uint32_t bits_of(float f)
{
    uint32_t u;
    __builtin_memcpy(&u, &f, 4);
    return u;
}

static float float_of(uint32_t u)
{
    float f;
    __builtin_memcpy(&f, &u, 4);
    return f;
}

RTLIB float __floatunsisf(uint32_t u)
{
    if (!u)
        return float_of(0);
    uint8_t e = 127 + 31;   /* the exponent if bit 31 is the top one */
    while (!(u & 0xFF000000u)) {   /* whole bytes first: cheap shifts */
        u <<= 8;
        e -= 8;
    }
    while (!(u & 0x80000000u)) {
        u <<= 1;
        --e;
    }
    /* 24 bits of mantissa (the top one hidden), 8 below to round by */
    uint32_t m = u >> 8;
    uint8_t rest = (uint8_t)u;
    if (rest > 0x80 || (rest == 0x80 && (m & 1))) {
        if (++m == 0x1000000u) {   /* rounded up to the next power of 2 */
            m >>= 1;
            ++e;
        }
    }
    return float_of((uint32_t)e << 23 | (m & 0x7FFFFFu));
}

RTLIB float __floatsisf(int32_t v)
{
    if (v >= 0)
        return __floatunsisf((uint32_t)v);
    /* -(uint32_t)v is right for INT32_MIN too */
    return float_of(bits_of(__floatunsisf(-(uint32_t)v)) | 0x80000000u);
}

/* -1, 0, 1 for a < b, a == b, a > b; 2 if either is a NaN */
static __attribute__((noinline)) int8_t compare(float a, float b)
{
    uint32_t x = bits_of(a), y = bits_of(b);
    if ((x & 0x7FFFFFFFu) > 0x7F800000u || (y & 0x7FFFFFFFu) > 0x7F800000u)
        return 2;
    /* sign and magnitude to an integer of the same order: a negative
       one becomes 0x80000000 - bits (as signed), so -0 is 0 like +0 */
    int32_t i = (int32_t)(x & 0x80000000u ? 0x80000000u - x : x);
    int32_t j = (int32_t)(y & 0x80000000u ? 0x80000000u - y : y);
    return i < j ? -1 : i > j;
}

RTLIB int32_t __lesf2(float a, float b)
{
    int8_t c = compare(a, b);
    return c == 2 ? 1 : c;
}

RTLIB int32_t __gesf2(float a, float b)
{
    int8_t c = compare(a, b);
    return c == 2 ? -1 : c;
}

RTLIB int32_t __unordsf2(float a, float b) { return compare(a, b) == 2; }

/* the same answers under the other names the compiler uses */
#if defined(FLOAT_TEST)   /* tools/test_float.c: the host can't alias */
int32_t __ltsf2(float a, float b) { return __lesf2(a, b); }
int32_t __eqsf2(float a, float b) { return __lesf2(a, b); }
int32_t __nesf2(float a, float b) { return __lesf2(a, b); }
int32_t __gtsf2(float a, float b) { return __gesf2(a, b); }
#else
int32_t __ltsf2(float a, float b) __attribute__((used, alias("__lesf2")));
int32_t __eqsf2(float a, float b) __attribute__((used, alias("__lesf2")));
int32_t __nesf2(float a, float b) __attribute__((used, alias("__lesf2")));
int32_t __gtsf2(float a, float b) __attribute__((used, alias("__gesf2")));
#endif
