/* names_kinds.inc — included in pairs around an include of prims.def:
   the first turns every kind of entry into PN_ITEM(name), the second
   takes those macros away again (names.h, names.c). */
#ifndef PN_KINDS_ON
#define PN_KINDS_ON
#define MATH(n, f, d, lo, hi) PN_ITEM(n)
#define PRIM(n, f, d, lo, hi) PN_ITEM(n)
#define CTRL(n, c, d, lo, hi) PN_ITEM(n)
#define TURT(n, f, d, lo, hi) PN_ITEM(n)
#define DAT2(n, f, d, lo, hi) PN_ITEM(n)
#define LOOP(n, f, d, lo, hi) PN_ITEM(n)
#define REPL(n, f, d, lo, hi) PN_ITEM(n)
#define CTL9(n, f, d, lo, hi) PN_ITEM(n)
#define FLT(n, f, d, lo, hi)  PN_ITEM(n)
#define SND(n, f, d, lo, hi)  PN_ITEM(n)
#define G2(n, f, d, lo, hi)   PN_ITEM(n)
#define B10(n, f, d, lo, hi)  PN_ITEM(n)
#define WSP(n, f, d, lo, hi)  PN_ITEM(n)
#define TRT(n, f, d, lo, hi)  PN_ITEM(n)
#define MOT(n, f, d, lo, hi)  PN_ITEM(n)
#define W17(n, f, d, lo, hi)  PN_ITEM(n)
#define B14(n, f, d, lo, hi)  PN_ITEM(n)
#define INP(n, f, d, lo, hi)  PN_ITEM(n)
#else
#undef PN_KINDS_ON
#undef MATH
#undef PRIM
#undef CTRL
#undef TURT
#undef DAT2
#undef LOOP
#undef REPL
#undef CTL9
#undef FLT
#undef SND
#undef G2
#undef B10
#undef WSP
#undef TRT
#undef MOT
#undef W17
#undef B14
#undef INP
#endif
