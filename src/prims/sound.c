/*
 * sound.c — TONE BGTONE QUIET SOUNDP PLAY INSTRUMENT WAIT. Code bank
 * BANK_SOUND.
 *
 * TONE pitch duration plays a square wave of pitch Hz on PSG voice 0 for
 * duration 60ths of a second and returns when it ends, as in UCBLogo
 * (where TONE is undocumented; its Mac version takes 60ths, and CSLS's
 * crypto program uses `tone 440 15`). Like UCBLogo it truncates
 * fractions and does nothing if either input is 0 or less. Pitches above
 * SND_MAX_HZ (inaudible) play as SND_MAX_HZ.
 *
 * BGTONE pitch duration queues the note and returns at once; the 60 Hz
 * interrupt plays queued notes one after another on PSG voice 1 (so
 * they never clash with TONE's voice 0) while the program runs on.
 * Pitch 0 is a rest. Up to 15 notes wait in the queue; when it is full,
 * BGTONE waits for room. QUIET empties the queue and silences it, as
 * does the STOP key; SOUNDP is TRUE until the last queued note ends.
 * These are ours: UCBLogo has only the blocking TONE.
 *
 * PLAY notes plays a tune on the YM2151 (FM channel 0) and returns when
 * it ends: notes is a word, or a list of words joined with spaces, in
 * X16 BASIC's FMPLAY notation (e.g. [t120 o4 l8 c d e f g2 r4 >c],
 * see the X16 Programmer's Reference Guide), played by the ROM's own
 * player. Letters are made capitals for it. Up to 255 characters.
 * INSTRUMENT n loads ROM instrument n (0-162, as BASIC's FMINST) for
 * PLAY. Both are ours (UCBLogo has no FM).
 *
 * TONE and WAIT wait a tick at a time and check the STOP key at each, so a long
 * WAIT or TONE can be stopped; TONE turns its voice off first.
 */
#if defined(HAL_X16)
#pragma clang section text = ".bank11.text" rodata = ".bank11.rodata"
#endif

#include "core/error.h"
#include "core/heap.h"
#include "core/number.h"
#include "core/printer.h"
#include "hal/hal.h"
#include "prims/prims.h"

#define TONE_VOICE  0

/* input i as a whole number, fractions dropped (UCBLogo's TONE) */
static int32_t arg_trunc(uint8_t i)
{
    num n;
    if (!num_of(pargs[i], &n))
        err_bad_input(pargs[i]);
    if (!n.isf)
        return n.i;
    if (n.f >= 2147483520.0f)   /* largest float below 2^31 */
        return INT32_MAX;
    if (n.f <= -2147483648.0f)
        return INT32_MIN;
    return (int32_t)n.f;
}

/* ticks since `from` (a hal_ticks value), across the clock's wrap */
static uint32_t ticks_since(uint32_t from)
{
    uint32_t now = hal_ticks();
    return now >= from ? now - from : now + HAL_TICKS_WRAP - from;
}

/* t ticks (1/60 s), checking the STOP key each tick; true if stopped.
   (TONE. WAIT is the machine's: core/eval.c K_WAIT.) */
static bool wait_ticks(int32_t t)
{
    while (t-- > 0) {
        hal_wait_ticks(1);
        if (hal_stop_key())
            return true;
    }
    return false;
}

obj p_tone(void)
{
    int32_t hz = arg_trunc(0);
    int32_t ticks = arg_trunc(1);
    if (hz <= 0 || ticks <= 0)
        return NOVALUE;
    if (hz > SND_MAX_HZ)
        hz = SND_MAX_HZ;
    snd_tone(TONE_VOICE, (uint16_t)hz, SND_VOLUME);
    bool stopped = wait_ticks(ticks);
    snd_off(TONE_VOICE);
    if (stopped)
        err_stopped();
    return NOVALUE;
}

/* TIMER: seconds since start-up or RESETTIMER, to 1/60 s (Scratch's
   and NetLogo's unit; MicroWorlds counts tenths). RESETTIMER / RESETT
   starts it again from 0. (Step 9) */
static uint32_t timer_base;

obj p_timer(void)
{
    uint32_t t = ticks_since(timer_base);
    if (t % 60 == 0)
        return num_from_i32((int32_t)(t / 60));
    return num_from_float((float)t / 60.0f);
}

obj p_resettimer(void)
{
    timer_base = hal_ticks();
    return NOVALUE;
}

obj p_bgtone(void)
{
    int32_t hz = arg_int(0);
    int32_t ticks = arg_int(1);
    if (hz < 0 || hz > SND_MAX_HZ)
        err_bad_input(pargs[0]);
    if (ticks < 0 || ticks > 65535)
        err_bad_input(pargs[1]);
    if (ticks == 0)
        return NOVALUE;
    while (!snd_bg_add((uint16_t)hz, (uint16_t)ticks))
        if (wait_ticks(1))   /* queue full: wait for room */
            err_stopped();
    return NOVALUE;
}

obj p_quiet(void)
{
    snd_quiet();
    return NOVALUE;
}

obj p_soundp(void) { return truth_obj(snd_bg_busy()); }

/* add word w's text to PLAY's string at len, in capitals; the new length */
static uint16_t play_add(char *buf, uint16_t len, obj w)
{
    if (!is_wordlike(w))
        err_bad_input(pargs[0]);
    uint8_t n = obj_text(w, buf + len);
    for (uint8_t i = 0; i < n; ++i) {
        char c = buf[len + i];
        if (c >= 'a' && c <= 'z')
            buf[len + i] = (char)(c - 'a' + 'A');
    }
    return len + n;
}

obj p_play(void)
{
    char *buf = fm_text();
    uint16_t len = 0;
    obj x = pargs[0];
    if (is_list(x)) {
        for (; x != NIL; x = cdr(x)) {
            if (len) {
                if (len >= FM_TEXT_MAX)   /* no room for a space and more */
                    err_bad_input(pargs[0]);
                buf[len++] = ' ';
            }
            /* len <= FM_TEXT_MAX here, so the word (up to 255 characters
               and a NUL) fits in fm_text's FM_TEXT_MAX + 256 bytes */
            len = play_add(buf, len, car(x));
            if (len > FM_TEXT_MAX)
                err_bad_input(pargs[0]);   /* too long */
        }
    } else {
        len = play_add(buf, 0, x);
    }
    if (len > FM_TEXT_MAX)
        err_bad_input(pargs[0]);
    if (len == 0)
        return NOVALUE;
    fm_play((uint8_t)len);
    if (hal_stop_key()) {   /* the ROM player stops early on STOP too */
        fm_stop();
        err_stopped();
    }
    return NOVALUE;
}

obj p_instrument(void)
{
    int32_t n = arg_int(0);
    if (n < 0 || n >= FM_PATCHES)
        err_bad_input(pargs[0]);
    fm_patch_load((uint8_t)n);
    return NOVALUE;
}
