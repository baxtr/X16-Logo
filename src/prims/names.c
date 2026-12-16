/* names.c — the primitives' names, in code bank BANK_NAMES (14), out
   of resident RAM. Read them with prim_name() (table.c), which copies
   one out of the bank; names.h explains the layout. */
#if defined(HAL_X16)
#pragma clang section rodata = ".bank14.rodata"
#endif
#include "prims/names.h"

/* every name fits prim_name's buffer */
#define PN_ITEM(n) _Static_assert(sizeof n <= PRIM_NAME_MAX + 1, "primitive name too long");
#include "prims/names_kinds.inc"
#include "prims/prims.def"
#include "prims/names_kinds.inc"
#undef PN_ITEM

#define PN_ITEM(n) n,
const struct prim_name_layout prim_names = {
#include "prims/names_kinds.inc"
#include "prims/prims.def"
#include "prims/names_kinds.inc"
};
#undef PN_ITEM
