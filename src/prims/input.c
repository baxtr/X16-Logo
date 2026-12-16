/* input.c — the mouse and joysticks. Code bank BANK_INPUT (15).
 *
 * The mouse: MOUSEPOS, BUTTONP/BUTTON?, BUTTON, CLICKPOS (UCBLogo). The first one used turns the mouse on (the
 * X16 shows its pointer). Positions are in turtle coordinates: the
 * origin in the middle of the graphics screen, y upwards. The HAL's
 * mouse_get (hal.h) does the rest. UCBLogo's BUTTONACT (run a list on
 * each click) waits for Step 9's event handlers.
 *
 * Joysticks (ours; UCBLogo has none): JOYSTICK n outputs the buttons
 * held on joystick n as a list of words, in the order of joy_names,
 * e.g. [up a], so a program can ask MEMBERP "LEFT JOYSTICK 1; JOYSTICKP
 * n says whether one is connected. 0 is the keyboard (the X16 KERNAL's
 * mapping: arrows, X/left Ctrl A, Z/left Alt B, S X, A Y, D L, C R,
 * Return Start, left Shift Select), 1-4 the controller ports.
 */
#if defined(HAL_X16)
#pragma clang section text = ".bank15.text" rodata = ".bank15.rodata"
#endif

#include "core/error.h"
#include "core/heap.h"
#include "core/word.h"
#include "hal/hal.h"
#include "prims/prims.h"

/* [x y] in turtle coordinates for pixel (px, py) */
static obj turtle_xy(int16_t px, int16_t py)
{
    /* fixnums only, so no GC worry; still one cons at a time */
    obj l = cons(mkfix(gfx_height() / 2 - py), NIL);
    PROTECT(l);
    l = cons(mkfix(px - gfx_width() / 2), l);
    UNPROTECT(1);
    return l;
}

/* MOUSEPOS: where the pointer is */
obj p_mousepos(void)
{
    struct hal_mouse m;
    mouse_get(&m, false);
    return turtle_xy(m.x, m.y);
}

/* CLICKPOS: where the pointer was at the last press */
obj p_clickpos(void)
{
    struct hal_mouse m;
    mouse_get(&m, false);
    return turtle_xy(m.cx, m.cy);
}

/* BUTTONP, BUTTON?: is a button held down now? */
obj p_buttonp(void)
{
    struct hal_mouse m;
    mouse_get(&m, false);
    return truth_obj(m.buttons != 0);
}

/* BUTTON: the button of the last press since the last BUTTON (1 left,
   2 right, 3 middle), or 0 */
obj p_button(void)
{
    struct hal_mouse m;
    mouse_get(&m, true);
    return mkfix(m.click);
}

/* the buttons in JOYSTICK's order, with their bit in joy_get's held */
static const struct {
    char name[7];
    uint8_t bit;
} joy_names[] = {
    {"up", 3}, {"down", 2}, {"left", 1}, {"right", 0},
    {"a", 11}, {"b", 7}, {"x", 10}, {"y", 6},
    {"l", 9}, {"r", 8}, {"select", 5}, {"start", 4},
};
#define JOY_BUTTONS (sizeof joy_names / sizeof joy_names[0])

/* input 0, a joystick number 0-4 */
static uint8_t joy_arg(void)
{
    int32_t n = arg_int(0);
    if (n < 0 || n > 4)
        err_bad_input(pargs[0]);
    return (uint8_t)n;
}

/* JOYSTICK n: the buttons held, [] if none (or none connected) */
obj p_joystick(void)
{
    uint16_t held = 0;
    joy_get(joy_arg(), &held);
    obj l = NIL;
    PROTECT(l);
    for (uint8_t i = JOY_BUTTONS; i-- > 0;)   /* from the end: cons */
        if (held & (1u << joy_names[i].bit)) {
            /* copied out of this bank first: interning may map
               another bank while it reads (bank.h, BSTR) */
            char name[sizeof joy_names[0].name];
            for (uint8_t k = 0; k < sizeof name; ++k)
                name[k] = joy_names[i].name[k];
            obj w = intern_cstr(name);   /* may collect: l is protected */
            l = cons(w, l);
        }
    UNPROTECT(1);
    return l;
}

/* JOYSTICKP n, JOYSTICK? n: is joystick n connected? */
obj p_joystickp(void)
{
    uint16_t held;
    return truth_obj(joy_get(joy_arg(), &held));
}
