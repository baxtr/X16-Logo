/*
 * bank.h — code banking on the X16.
 *
 * Most of the interpreter runs from banked RAM ($A000-$BFFF). Linker
 * section .bankN is loaded (from LOGO.BNK) into RAM bank N at startup.
 *
 * Rules that make this work:
 *  1. Banked code may call any resident function directly.
 *  2. Resident code calls into a bank only through a FAR wrapper
 *     (src/core/far.c), which selects the bank and restores it afterwards.
 *  3. Every resident routine that switches banks to reach data (heap,
 *     stack) puts the previous bank back before returning, so the
 *     banked caller's code is mapped in again when control returns.
 *  4. Code in one bank never calls code in another bank directly.
 *  6. An error handler in banked code that cleans up and passes the
 *     error on restores err_jmp and err_bank and calls err_rejump
 *     (error.c), which maps the outer handler's bank first: a plain
 *     longjmp would run the outer handler with this bank mapped.
 *  5. A function pointer handed to resident code that may switch banks
 *     (print_obj's output function, for one) must point to resident
 *     code: the callee's bank is mapped when it is called, not the
 *     caller's. tools/check_banks.py can't see these calls.
 *
 * A banked source file starts with
 *     #if defined(HAL_X16)
 *     #pragma clang section text = ".bankN.text" rodata = ".bankN.rodata"
 *     #endif
 * Its functions and constants go to bank N; its variables stay in
 * resident RAM. On the host build all of this compiles away.
 */
#ifndef BANK_H
#define BANK_H

#include <stdint.h>

#include "hal/hal.h"

#define BANK_FRONT 1    /* reader, parser               */
#define BANK_ARITH 2    /* arithmetic primitives        */
#define BANK_PRIMS 3    /* data, logic, I/O primitives  */
#define BANK_TURTLE 4   /* turtle engine and primitives */
#define BANK_SPRITES 5  /* data: turtle sprite images (TURTLES.BIN) */
#define BANK_DATA2 6    /* arrays, mutators, PRINT formatting */
#define BANK_REPL 7     /* REPL, LOAD (later: editor, streams) */
#define BANK_LOOPS 8    /* FOR FOREACH WHILE ..., APPLY templates */
#define BANK_CONTROL 9  /* CATCH THROW, unwinding; numbers to/from text */
#define BANK_DEFINE 9   /* defining procedures (core/procdef.c) */
#define BANK_MATHS 10   /* SIN COS ARCTAN EXP LN POWER (floats); streams */
#define BANK_SOUND 11   /* TONE BGTONE PLAY WAIT, the sound HAL, editor */
#define BANK_WORKSPACE 12 /* PO ERASE TEXT DEFINE ...; later SAVE LOAD */
#define BANK_GRAPHICS2 13 /* Step 8: FILL, LABEL */
#define BANK_SETUP 13   /* start-up after the banks load (core/setup.c) */
#define BANK_NAMES 14   /* the primitives' names (prims/names.c); and: */
#define BANK_TURTLES 14 /* several turtles: TELL WHO (8c), their state */
#define BANK_HIRES 15   /* the 640x480 mode (hal/hires.c, x16/screen.c); */
#define BANK_INPUT 15   /* the mouse and joysticks (prims/input.c, x16/input.c) */
#define BANK_FILES 15   /* the X16 file HAL and the cartridge library (x16/file.c) */
#define BANK_MOTION 16  /* Step 9: turtles that move by themselves (services/motion.c) */
#define BANK_LINES 16   /* the turtle's clipped and wrapped lines, FILLED's outline,
                           motion trails (services/lines.c) */
#define BANK_WHEN 17    /* Step 9: WHEN handlers, events (services/when.c) */
#define BANK_DIR 17     /* directory listings (x16/dir.c), from bank 7 in Step 9d */
#define CODE_BANKS 17   /* banks 1..CODE_BANKS come from LOGO.BNK */
/* Not a bank: in prims.def's table, a primitive run once per told
   turtle (TRT), from BANK_TURTLE; prim_call does that (far.c). Bank 0
   is the KERNAL's, so no primitive's function is there: in the table
   only the control primitives (CTRL) have it, and the evaluator runs
   those itself, never through prim_call. */
#define BANK_TURTLE_EACH 0
/* Not a bank either: a per-turtle primitive whose function is in
   BANK_MOTION (MOT in prims.def; services/motion.c). The table's bank
   field has 4 bits; bank 5 holds data (the sprite images, then the
   motion table), never a primitive's function, so 5 is free to mean
   this. */
#define BANK_MOTION_EACH BANK_SPRITES
/* Not a bank either: a primitive whose function is in BANK_WHEN (17),
   which the table's 4 bits can't hold (W17 in prims.def). No primitive
   is in bank 1 (the reader and parser), so 1 is free to mean this. */
#define BANK_PRIM_17 BANK_FRONT

/* BSTR("text"): a string constant in the calling file's code bank.
   String literals land in resident .rodata whatever the file's section
   pragma says (it moves only named constants), so banked code wraps the
   ones it uses in BSTR to keep them out of low RAM. Only for strings
   read while that bank is mapped: passed straight to err_str,
   err_simple, con_puts and the like, never kept and read later from
   another bank. */
#if defined(HAL_X16)
#define BSTR(s) ({ static const char bstr_[] = s; (const char *)bstr_; })
#else
#define BSTR(s) (s)
#endif

/* Entry points called through FAR wrappers must not be inlined into
   their (resident) wrapper, and the wrappers themselves must stay out
   of line (noinline) or LTO may copy a wrapper's direct call into a
   bank into its resident caller (tools/check_banks.py then fails, as it
   did once in the test build only). */
#define BANKED_ENTRY __attribute__((noinline))

#if defined(HAL_X16) && !defined(LOGO_SELFTEST)
extern uint8_t bank_cur;        /* active logical code bank (0 = resident) */
extern uint8_t bank_bsp;        /* depth of bank_stack[] */
void bank_cache_init(uint8_t extra_bank0, uint8_t extra_banks);

static inline void bank_enter(uint8_t b)
{
    uint8_t y = b;
    __asm__ volatile("jsr bank_enter_asm" : "+y"(y));
}

static inline void bank_leave(void)
{
    uint8_t y;
    __asm__ volatile("jsr bank_leave_asm" : "=y"(y));
}

static inline void bank_map(uint8_t b)
{
    uint8_t y = b;
    __asm__ volatile("jsr bank_map_asm" : "+y"(y));
}

static inline uint16_t bank_state_save(void)
{
    return (uint16_t)bank_cur | ((uint16_t)bank_bsp << 8);
}

static inline void bank_state_restore(uint16_t st)
{
    bank_bsp = (uint8_t)(st >> 8);
    bank_map((uint8_t)st);
}

#define BANK_STATE()          bank_state_save()
#define BANK_RESTORE_STATE(s) bank_state_restore(s)
#define BANK_SUSPEND()        bank_enter(0)
#define BANK_RESUME()         bank_leave()

#define FAR(bank, expr)                                                       \
    ({                                                                        \
        bank_enter(bank);                                                     \
        __auto_type far_result_ = (expr);                                     \
        bank_leave();                                                         \
        far_result_;                                                          \
    })
#define FARV(bank, stmt)                                                      \
    do {                                                                      \
        bank_enter(bank);                                                     \
        stmt;                                                                 \
        bank_leave();                                                         \
    } while (0)
#else
static inline void bank_cache_init(uint8_t extra_bank0, uint8_t extra_banks)
{
    (void)extra_bank0;
    (void)extra_banks;
}
#define BANK_STATE()          (0u)
#define BANK_RESTORE_STATE(s) ((void)(s))
#define BANK_SUSPEND()        ((void)0)
#define BANK_RESUME()         ((void)0)
#define FAR(bank, expr) (expr)
#define FARV(bank, stmt) stmt
#endif

#endif
