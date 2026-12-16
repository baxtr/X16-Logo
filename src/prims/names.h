/* names.h — where each primitive's name sits in prim_names.
 *
 * The names live in code bank BANK_NAMES (names.c), out of resident
 * RAM; prims[] (table.c, resident) keeps only each name's offset in
 * prim_names. Both come from prims/prims.def, so they can't disagree:
 * struct prim_name_layout has one char array per entry, sized to fit
 * its name and called n_<line> after the entry's line in prims.def,
 * and offsetof() of that member is the offset, known at compile time
 * (so prims[] stays constant: no start-up fix-ups, and it could go in
 * ROM). Read a name with prim_name() (prims.h), which copies it out of
 * the bank.
 *
 * names_kinds.inc turns every entry of prims.def into PN_ITEM(name);
 * each include of prims.def here and in names.c says what that is.
 */
#ifndef NAMES_H
#define NAMES_H

#include <stddef.h>
#include <stdint.h>

#define PN_CAT2(a, b) a##b
#define PN_CAT(a, b)  PN_CAT2(a, b)
/* the member for the prims.def entry being expanded (its line number) */
#define PN_MEMBER     PN_CAT(n_, __LINE__)

#define PN_ITEM(n) char PN_MEMBER[sizeof n];
struct prim_name_layout {
#include "prims/names_kinds.inc"
#include "prims/prims.def"
#include "prims/names_kinds.inc"
};
#undef PN_ITEM

/* offset in prim_names of the entry being expanded (table.c) */
#define PN_OFFSET offsetof(struct prim_name_layout, PN_MEMBER)

/* the names, "sum\0difference\0..." in table order (names.c, bank
   BANK_NAMES on the X16: map that bank before reading) */
extern const struct prim_name_layout prim_names;

/* longest name, not counting its 0 (names.c checks every entry) */
#define PRIM_NAME_MAX 15

#endif
