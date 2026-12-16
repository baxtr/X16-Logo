/* motion.c — turtles that move by themselves: SETSPEED, SPEED,
 * SETVELOCITY, VELOCITY, SETTRAIL, and drawing the trails the motion
 * task notes (see motion.h for the model and the table). Code bank
 * BANK_MOTION (16).
 *
 * Division of work:
 *  - the motion task (interrupt; motion_res.c on the host) moves;
 *  - the turtle engine (turtle.c, bank 4) reads a moving turtle's
 *    position before it uses it, writes it back after a move, and
 *    re-aims SETSPEED's motion when the turtle turns;
 *  - this file starts and stops motion and draws trails.
 * The current turtle's state (turtle_cur) is resident, so it is read
 * here directly; the primitives below run once per told turtle (MOT in
 * prims.def), each with its turtle current.
 */
#if defined(HAL_X16)
#pragma clang section text = ".bank16.text" rodata = ".bank16.rodata"
#endif

#include "core/bank.h"
#include "core/error.h"
#include "core/heap.h"
#include "core/number.h"
#include "core/word.h"
#include "hal/hal.h"
#include "prims/prims.h"
#include "services/motion.h"

static bool started;   /* the table is cleared and in use */

#define CUR ((uint8_t)(turtle_num - 1))   /* the current turtle's index */
#define BIT(i) ((uint32_t)1 << (i))

/* ---- the table ------------------------------------------------------- */

/* the screen as the task needs it (motion.h G_*): size, half size, edge
   mode. Called when motion starts and when either changes. */
BANKED_ENTRY void motion_screen_impl(void)
{
    if (!started)
        return;
    uint16_t w = gfx_width(), h = gfx_height();
    uint8_t g[9] = {(uint8_t)w, (uint8_t)(w >> 8), (uint8_t)h,        (uint8_t)(h >> 8),
                    (uint8_t)(w / 2), (uint8_t)(w / 2 >> 8), (uint8_t)(h / 2),
                    (uint8_t)(h / 2 >> 8), turtle_mode_now};
    mt_xfer(0xFF, MT_G + G_WL, 9, g, MT_WRITE);
}

/* The first time anything moves: clear the table (it lies over the
   turtle images bank 5 was loaded with, long since copied to VRAM). */
static void start(void)
{
    if (started)
        return;
    /* MT_ZERO, not a buffer of zeros: a constant here is in this code
       bank, which mt_xfer has unmapped (bank 5 mapped) when it reads */
    for (uint16_t at = 0; at < MT_SIZE; at += 128)
        mt_xfer(0xFF, at, (uint8_t)(MT_SIZE - at < 128 ? MT_SIZE - at : 128), 0, MT_ZERO);
    started = true;
    motion_screen_impl();
}

/* round a fix16 to whole steps */
static int16_t whole(fix16 v) { return (int16_t)((v + 32768) >> 16); }

/* fix16 steps a second -> steps a frame (/ 60), rounded, as the task
   keeps it: 8.16, so within +-127 steps a frame (7,620 a second) */
#define PF_MAX 0x7FFFFFL
static int32_t per_frame(fix16 v)
{
    int32_t f = (v >= 0 ? v + 30 : v - 30) / 60;
    return f > PF_MAX ? PF_MAX : f < -PF_MAX ? -PF_MAX : f;
}

/* Turtle i's velocity is (vx, vy) fix16 steps a second; follow: it came
   from SETSPEED (turning re-aims it). Zero stops it. Called with i the
   current turtle (the primitives here) or by the engine when a turtle
   turns (turtle.c motion_aim). */
BANKED_ENTRY void motion_set_impl(uint8_t i, fix16 vx, fix16 vy, bool follow)
{
    start();
    if (!(motion_mask & BIT(i)))
        turtle_motion_push(true);   /* it wasn't moving: the table's position is old */
    int32_t f[2] = {per_frame(vx), per_frame(vy)};   /* 3 bytes each, low first */
    mt_xfer(i, MT_VX0, 3, (uint8_t *)&f[0], MT_WRITE);
    mt_xfer(i, MT_VY0, 3, (uint8_t *)&f[1], MT_WRITE);
    fix16 v[2] = {vx, vy};
    mt_xfer(i, MT_SX0, 8, (uint8_t *)v, MT_WRITE);
    bool moving = f[0] || f[1];
    mt_flags(i, MF_MOVING | MF_FOLLOW | MF_STOPPED,
             (uint8_t)((moving ? MF_MOVING : 0) | (follow ? MF_FOLLOW : 0)));
    if (moving) {
        motion_mask |= BIT(i);
        mt_on = 1;
        motion_irq_start();
    } else if (motion_mask & BIT(i)) {
        /* stopping: where the task left it is where the turtle is (i is
           always the current turtle here) */
        mt_xfer(i, MT_X0, 8, (uint8_t *)&turtle_cur.x, MT_READ);
        motion_mask &= ~BIT(i);
    }
}

/* SETRES: everything stops (the screen changes size under it) */
BANKED_ENTRY void motion_stop_all_impl(void)
{
    if (!started)
        return;
    for (uint8_t i = 0; i < MT_N; ++i)
        mt_flags(i, MF_MOVING, 0);
    motion_mask = 0;
}

/* ---- trails ---------------------------------------------------------- */

/* Draw what the task has noted (mt_any): each moving turtle's line from
   where its trail was last drawn to where it is (unwrapped: across
   WRAP's edges the line goes on, as a turtle's line does), and the
   dots waiting in the ring. Between instructions (eval.c) and each
   frame of WAIT. */
BANKED_ENTRY void motion_drain_impl(void)
{
    mt_any = 0;
    int16_t hw = (int16_t)(gfx_width() / 2), hh = (int16_t)(gfx_height() / 2);
    for (uint8_t i = 0; i < MT_N; ++i) {
        if (!(motion_mask & BIT(i)))
            continue;
        struct {
            fix16 x, y;            /* where it is */
            int16_t ux, uy;        /* the wraps since the trail was drawn */
            uint8_t pend;          /* a line due */
        } m;   /* the table's MT_X0..MT_PEND; U and PEND taken (zeroed) */
        mt_xfer(i, MT_X0, 13, (uint8_t *)&m, MT_TAKE);
        if (!m.pend)
            continue;
        int16_t at[2] = {(int16_t)(hw + whole(m.x)), (int16_t)(hh - whole(m.y))}, from[2];
        mt_xfer(i, MT_LXL, 4, (uint8_t *)from, MT_READ);
        turtle_trail(from[0], from[1], (int16_t)(at[0] + m.ux), (int16_t)(at[1] + m.uy),
                     mt_get(MT_COLOR, i));
        mt_xfer(i, MT_LXL, 4, (uint8_t *)at, MT_WRITE);   /* drawn up to here */
    }
    /* the dots: from the ring's tail (ours) up to its head (the task's);
       entry t's five bytes read like "turtle" t's fields RB_N.. */
    uint8_t g[2];
    mt_xfer(0xFF, MT_G + G_HEAD, 2, g, MT_READ);
    for (uint8_t t = g[1]; t != g[0]; t = (uint8_t)((t + 1) & (MT_RN - 1))) {
        struct {
            uint8_t n;
            int16_t x, y;
        } __attribute__((packed)) d;
        mt_xfer(t, RB_N, 5, (uint8_t *)&d, MT_READ);
        if (d.x >= 0 && d.y >= 0 && d.x < (int16_t)gfx_width() && d.y < (int16_t)gfx_height())
            gfx_plot(d.x, d.y, mt_get(MT_COLOR, (uint8_t)(d.n - 1)));
        uint8_t nt = (uint8_t)((t + 1) & (MT_RN - 1));
        mt_xfer(0xFF, MT_G + G_TAIL, 1, &nt, MT_WRITE);
    }
}

/* ---- conversions (as prims/graphics.c's, which is in bank 4) ---------- */

static fix16 arg_fix16(obj x)
{
    num n;
    if (!num_of(x, &n))
        err_bad_input(x);
    float f = n.isf ? n.f : (float)n.i;
    if (!(f <= (float)TURTLE_LIMIT && f >= -(float)TURTLE_LIMIT))
        err_bad_input(x);
    float s = f * 65536.0f;
    return (fix16)(s < 0 ? s - 0.5f : s + 0.5f);
}

static obj fix16_obj(fix16 v)
{
    fix16 r = (v + 32768) & ~(fix16)0xFFFF;   /* nearest whole number */
    fix16 d = v - r;
    if (d < 64 && d > -64)
        return num_from_i32(r / 65536);
    return num_from_float((float)v / 65536.0f);
}

static fix16 get_fix16(uint8_t field)
{
    fix16 v;
    mt_xfer(CUR, field, 4, (uint8_t *)&v, MT_READ);
    return v;
}

/* is the current turtle moving? (the task may have stopped it at a
   FENCE: then it isn't, from now on) */
static bool moving(void)
{
    uint8_t i = CUR;
    if (!(motion_mask & BIT(i)))
        return false;
    if (mt_get(MT_FLAGS, i) & MF_MOVING)
        return true;
    motion_mask &= ~BIT(i);
    return false;
}

/* ---- primitives (MOT: once per told turtle, it current) --------------- */

/* SETSPEED n: n steps a second along the heading (negative: backwards);
   turning re-aims it. 0 stops. */
obj p_setspeed(void)
{
    fix16 s = arg_fix16(pargs[0]);
    start();
    mt_xfer(CUR, MT_SPD0, 4, (uint8_t *)&s, MT_WRITE);
    fix16 vx, vy;
    turtle_aim(s, &vx, &vy);   /* s along the heading (bank 4: sin, cos) */
    motion_set_impl(CUR, vx, vy, true);
    return NOVALUE;
}

/* SPEED: SETSPEED's n while it moves that way; after SETVELOCITY, the
   velocity's size; 0 when not moving */
obj p_speed(void)
{
    if (!moving())
        return mkfix(0);
    if (mt_get(MT_FLAGS, CUR) & MF_FOLLOW)
        return fix16_obj(get_fix16(MT_SPD0));
    float x = (float)get_fix16(MT_SX0) / 65536.0f, y = (float)get_fix16(MT_SY0) / 65536.0f;
    /* its length, by Newton's method from above (sqrtf would bring the
       maths library's square root into resident RAM) */
    float s = x * x + y * y, r = (x < 0 ? -x : x) + (y < 0 ? -y : y);
    for (uint8_t k = 0; k < 8 && r > 0; ++k)
        r = (r + s / r) * 0.5f;
    return fix16_obj((fix16)(r * 65536.0f + 0.5f));
}

/* SETVELOCITY [x y]: x steps a second to the right, y up, whatever the
   heading (turning doesn't change it). [0 0] stops. */
obj p_setvelocity(void)
{
    obj l = pargs[0];
    if (!is_list(l) || l == NIL || cdr(l) == NIL || cdr(cdr(l)) != NIL)
        err_bad_input(l);
    fix16 vx = arg_fix16(car(l)), vy = arg_fix16(car(cdr(l)));
    motion_set_impl(CUR, vx, vy, false);
    return NOVALUE;
}

/* VELOCITY: [x y] steps a second; [0 0] when not moving */
obj p_velocity(void)
{
    if (!moving())
        return cons(mkfix(0), cons(mkfix(0), NIL));
    obj y = fix16_obj(get_fix16(MT_SY0));
    PROTECT(y);
    obj l = cons(y, NIL);
    PROTECT(l);
    obj x = fix16_obj(get_fix16(MT_SX0));
    UNPROTECT(2);
    return cons(x, l);
}

/* SETTRAIL "lines, or [dots n]: what a moving turtle leaves with its pen
   down (motion.h). A dot every n frames, n 1..255. */
obj p_settrail(void)
{
    obj x = pargs[0];
    uint8_t dots = 0, n = 0;
    if (is_word(x) && word_canon(x) == word_canon(intern_cstr("lines"))) {
        dots = 0;
    } else if (is_list(x) && x != NIL && cdr(x) != NIL && cdr(cdr(x)) == NIL &&
               is_word(car(x)) && word_canon(car(x)) == word_canon(intern_cstr("dots"))) {
        num v;
        int32_t k;
        if (!num_of(car(cdr(x)), &v) || !num_to_int(&v, &k) || k < 1 || k > 255)
            err_bad_input(x);
        dots = MF_DOTS;
        n = (uint8_t)k;
    } else {
        err_bad_input(x);
    }
    start();
    uint8_t d[2] = {n, 0};
    mt_xfer(CUR, MT_DOTN, 2, d, MT_WRITE);
    mt_flags(CUR, MF_DOTS, dots);
    return NOVALUE;
}
