/* input.c — the mouse and joysticks (X16), in code bank 15 (BANK_INPUT) with their
 * primitives (src/prims/input.c).
 *
 * The mouse, for MOUSEPOS, BUTTONP, BUTTON, CLICKPOS: The KERNAL
 * moves its pointer (sprite 0) and our 60 Hz dispatcher (vsync.s, task mouse_task in mouseirq.s)
 * copies the position, the buttons and the last press into golden RAM
 * 60 times a second; this reads them. HAL contract: hal.h mouse_get.
 */
#if !defined(LOGO_SELFTEST)   /* SELFTEST.PRG has no code banks */
#pragma clang section text = ".bank15.text" rodata = ".bank15.rodata"
#endif

#include <cx16.h>

#include "hal/hal.h"
#include "sound.h"

void mouse_get(struct hal_mouse *m, bool take_click)
{
    if (!ms_on)
        mouse_start();   /* the first time: pointer on, sampling on */
    __asm__ volatile("sei");   /* a consistent copy: not mid-update */
    m->x = (int16_t)ms_x;
    m->y = (int16_t)ms_y;
    m->buttons = ms_b;
    m->click = ms_click;
    m->cx = (int16_t)ms_cx;
    m->cy = (int16_t)ms_cy;
    if (take_click)
        ms_click = 0;
    __asm__ volatile("cli");
}

/* Joysticks: the KERNAL reads them every interrupt; JOYSTICK_GET gives
   the latest, active low (cx16.h JoyState: data0 B Y Select Start Up
   Down Left Right, data1 A X L R in its top four bits). */
bool joy_get(uint8_t n, uint16_t *held)
{
    JoyState j = cx16_k_joystick_get(n);
    if (j.detached)
        return false;
    *held = (uint16_t)((uint8_t)~j.data0 | (uint16_t)((uint8_t)~j.data1 >> 4) << 8);
    return true;
}
