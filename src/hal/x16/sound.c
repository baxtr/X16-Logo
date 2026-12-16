/* sound.c — VERA PSG (X16), the resident part: exit and the test
 * checksum. Everything else is only called from code bank 11 (the sound
 * primitives) or through FARV, so it lives there (sndbank.c); the
 * background queue is a task of the 60 Hz dispatcher (vsync.s,
 * sndirq.s).
 */
#include <cx16.h>

#include "core/bank.h"
#include "hal/hal.h"
#include "sound.h"

#if defined(LOGO_TEST_FILE)
uint16_t snd_sum1, snd_sum2;   /* snd_sum_regs (sndbank.c) */
uint32_t snd_checksum(void) { return ((uint32_t)snd_sum2 << 16) | snd_sum1; }
#else
uint32_t snd_checksum(void) { return 0; }
#endif

__attribute__((noinline)) void mouse_start(void)
{
    FARV(BANK_SOUND, mouse_start_x16());
}

extern bool hal_code_ready;

/* noinline: a FAR wrapper (bank.h rule 2), so it stays out of main */
__attribute__((noinline)) void snd_shutdown_x16(void)
{
    if (ms_on) {   /* hide the pointer, before the interrupt goes */
        ms_on = 0;
        cx16_k_mouse_config(0, 0, 0);
    }
    vs_remove();   /* the dispatcher, if installed */
#if defined(LOGO_SELFTEST)
    snd_all_off();
#else
    if (hal_code_ready)
        FARV(BANK_SOUND, snd_all_off());
#endif
}
