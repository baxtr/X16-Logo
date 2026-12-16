/* main.c — X16 Logo entry point.
 *
 *   X16:   LOGO.PRG runs the Logo REPL; SELFTEST.PRG (built with
 *          -DLOGO_SELFTEST) runs the hardware smoke test.
 *   host:  ./logo runs the REPL on stdin/stdout; ./logo --selftest runs
 *          the smoke test.
 */
#include <string.h>

#include "core/bank.h"
#include "core/repl.h"
#include "hal/hal.h"

/* The test build's end-of-run reports run once, after the program, and
   call only resident code: on the X16 they sit in code bank 9 (called
   through FARV) to keep the test build's low RAM close to the real
   one's. */
#if defined(HAL_X16) && defined(LOGO_TEST_FILE)
#define REPORT_CODE __attribute__((section(".bank9.text"), noinline))
#else
#define REPORT_CODE
#endif
#if defined(HAL_HOST)
#include <stdlib.h>
#endif
#include "selftest.h"

[[maybe_unused]] static int run_selftest(void)
{
    uint8_t failures = selftest_run();
#if defined(HAL_X16)
    con_puts("PRESS ANY KEY\n");
    /* wait up to 10 s so unattended emulator runs still finish */
    for (uint16_t t = 0; t < 10 * HAL_TICKS_PER_SEC; ++t) {
        if (con_poll() >= 0)
            break;
        hal_wait_ticks(1);
    }
#endif
    return failures ? 1 : 0;
}

/* "screen XXXXXXXX" after a test run if anything was drawn, so golden
   tests check pictures too (same checksum on the host and the X16) */
[[maybe_unused]] static REPORT_CODE void print_sum(const char *what, uint32_t sum)
{
    if (!sum)
        return;
    con_puts(what);
    for (int8_t sh = 28; sh >= 0; sh -= 4)
        con_putc("0123456789abcdef"[(sum >> sh) & 15]);
    con_putc('\n');
}

/* ... and "sound XXXXXXXX" if anything was played (snd_checksum) */
[[maybe_unused]] static REPORT_CODE void print_screen_sum(void)
{
    print_sum("screen ", gfx_checksum());
    print_sum("sound ", snd_checksum());
}

#if defined(LOGO_TEST_FILE) && defined(HAL_X16)
/* Stack high-water marks for the emulator tests. The C soft stack grows
   down from __stack ($9F00) towards __heap_start (end of variables;
   nothing uses the C heap); the 6502 hardware stack (return addresses,
   saved registers) grows down through page 1 from the S register. Fill
   the unused parts with a pattern at start-up and find the lowest byte
   that changed at the end. */
extern char __heap_start[], __stack[], __rc0[];
#define CSTACK_FILL 0xA5

#define HWSTACK ((volatile uint8_t *)0x0100)

static void cstack_fill(void)
{
    char *sp = (char *)*(volatile uint16_t *)__rc0;   /* soft stack pointer */
    for (char *p = __heap_start; p < sp - 32; ++p)
        *p = (char)CSTACK_FILL;
    uint8_t s;
    __asm__ volatile("tsx" : "=x"(s));   /* hardware stack pointer */
    for (uint8_t i = 0; i < (uint8_t)(s - 16); ++i)
        HWSTACK[i] = CSTACK_FILL;
}

static REPORT_CODE void cstack_report(void)
{
    char *p = __heap_start;
    while (p < __stack && *p == (char)CSTACK_FILL)
        ++p;
    con_puts("@@CSTACK ");
    con_putu((uint16_t)(__stack - p));
    con_puts(" OF ");
    con_putu((uint16_t)(__stack - __heap_start));
    uint8_t i = 0;   /* hardware stack: bytes used of page 1 */
    while (HWSTACK[i] == CSTACK_FILL)
        ++i;
    con_puts(" HW ");
    con_putu((uint16_t)(256 - i));
    con_puts("@@\n");
}
#else
[[maybe_unused]] static inline void cstack_fill(void) {}
[[maybe_unused]] static inline void cstack_report(void) {}
#endif

#if defined(LOGO_TEST_FILE)
/* the FAR wrapper for the reports (bank.h rule 2; tools/check_banks.py
   allows it by name, so it must stay out of line) */
static __attribute__((noinline)) void test_reports(void)
{
    FARV(BANK_CONTROL, cstack_report());
    FARV(BANK_CONTROL, print_screen_sum());
}
#endif

[[maybe_unused]] static int run_logo(void)
{
    cstack_fill();
    switch (logo_init()) {
    case LOGO_INIT_NO_MEMORY:
        con_puts("X16 Logo needs at least 256 KB of banked RAM\n");
        return 1;
    case LOGO_INIT_NO_CODE:
        con_puts("Can't load LOGO.BNK - keep it next to LOGO.PRG\n");
        return 1;
    }
#if defined(LOGO_TEST_FILE)
    con_puts("@@BEGIN@@\n");
#endif
    repl_run();
#if defined(LOGO_TEST_FILE)
    con_puts("@@RAN@@\n");   /* end of the timed part (tools/emu_bench.sh) */
    test_reports();   /* @@CSTACK used OF room@@, screen and sound sums */
#if defined(HAL_X16)
    /* x16emu: capture one frame into the -gif file if one is being
       recorded (tools/emu_screenshot.sh); harmless otherwise. After
       @@RAN@@, so benchmarks don't include the wait. */
    *(volatile uint8_t *)0x9FB5 = 1;
    hal_wait_ticks(60);
#endif
    con_puts("@@END@@\n");
#if defined(HAL_X16)
    /* x16emu prints "User debug 1: $EE" on a line of its own: an end
       marker that is easy to find even in an instruction trace */
    *(volatile uint8_t *)0x9FB9 = 0xEE;
#endif
#elif defined(HAL_HOST)
    if (getenv("LOGO_SCREENSUM"))
        print_screen_sum();
#endif
    return 0;
}

#if defined(HAL_HOST)
#include <stdio.h>
#include <stdlib.h>

#include "core/heap.h"

int main(int argc, char **argv)
{
    hal_init();
    int rc = (argc > 1 && strcmp(argv[1], "--selftest") == 0) ? run_selftest() : run_logo();
    if (getenv("LOGO_PROFILE"))
        fprintf(stderr,
                "node reads %lu  writes %lu  allocs %lu  stack %lu  prims %lu  "
                "user calls %lu  treeify %lu  gc %u\n",
                prof.node_rd, prof.node_wr, prof.alloc, prof.stack, prof.prim,
                prof.user_call, prof.treeify, gc_count());
    hal_shutdown();
    return rc;
}
#else
int main(void)
{
    hal_init();
#if defined(LOGO_SELFTEST)
    int rc = run_selftest();
#else
    int rc = run_logo();
#endif
    hal_shutdown();
    return rc;
}
#endif
