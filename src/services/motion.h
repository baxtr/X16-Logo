/*
 * motion.h — turtles that move by themselves (Step 9: SETSPEED,
 * SETVELOCITY, SETTRAIL).
 *
 * The model. A moving turtle has a velocity: a step change in x and in
 * y per frame. Once a frame (60 Hz) the motion task adds it to the
 * turtle's position, applies the edge mode (WRAP moves it to the other
 * side, FENCE stops it, WINDOW lets it go up to TURTLE_LIMIT), moves its
 * sprite, and notes the trail it should leave. The task is the 60 Hz
 * interrupt on the X16 (x16/motion.s, run by vsync.s) and plain C on the
 * host (motion_tick in services/motion_res.c, run once per WAIT tick).
 * The interrupt never draws: it only notes what to draw, and the Logo
 * side draws it between instructions and while WAIT waits
 * (motion_drain, services/motion.c), the way Tim proposed (NEXT.md).
 *
 * Velocity is set two ways (services/motion.c):
 *   SETSPEED n         n steps a second along the heading (negative:
 *                      backwards); turning re-aims the motion (FOLLOW).
 *   SETVELOCITY [x y]  x and y steps a second, whatever the heading;
 *                      turning only turns the picture (space games).
 * Trails, with the pen down (SETTRAIL):
 *   "lines   a continuous line from where the trail was last drawn to
 *            where the turtle is now, drawn whenever the Logo side
 *            looks (the line is straight because the velocity is fixed
 *            between looks; a turn or SETVELOCITY ends a segment);
 *   [dots n] a dot every n frames, timed by the interrupt, so the gaps
 *            show speed (Kepler's second law on an orbit). Dots wait in
 *            a 32-entry ring; if the Logo side is busy for longer than
 *            that, later dots are dropped (a gap).
 *
 * The table. It lives in RAM bank MOTION_BANK (5) at $A000, OVER THE
 * TURTLE SPRITE IMAGES that bank holds when LOGO.BNK loads: those are
 * copied to VRAM once, by turtle_init (spr_load_images), before any
 * turtle can move, and never read from bank 5 again. motion_start
 * (services/motion.c) clears the table the first time it is needed.
 * Each field is an array of 32 bytes, one per turtle (index i = turtle
 * number - 1), so 6502 code reaches turtle i's field with one index
 * register: field f is at $A000 + f * 32 + i. Positions are fix16, as
 * the turtle engine keeps them (no precision is lost while a turtle
 * moves), velocities 8.16 steps per frame (a fix16 of 3 bytes).
 *
 * Who writes what (the interrupt runs between any two C instructions):
 *  - the task writes X0..PEND (position, unwrap offsets, line pending),
 *    FLAGS (clears MOVING, sets STOPPED at a FENCE), DOTC and the ring's
 *    head; C reads those only through mt_xfer, which disables
 *    interrupts while it copies, and changes them only there too;
 *  - C writes everything else, the task only reads it.
 */
#ifndef SERVICES_MOTION_H
#define SERVICES_MOTION_H

#include <stdbool.h>
#include <stdint.h>

#include "core/memmap.h"
#include "core/obj.h"
#include "services/turtle.h"

#define MOTION_BANK PINNED_BANK /* RAM bank 1: runtime tables + VSYNC IRQ code */
#define TS_SLOTS    0x1100u     /* 32 x sizeof(struct turtle_state) = 512 B (turtles.c) */
#define MT_N        32          /* turtles (TURTLES) */

/* fields: arrays of MT_N bytes at MT_N * field (see above). Ranges
   copied together (mt_xfer) are kept contiguous. */
enum {
    MT_FLAGS,                  /* MF_* below */
    MT_X0, MT_X1, MT_X2, MT_X3,   /* x: fix16, low byte first (task) */
    MT_Y0, MT_Y1, MT_Y2, MT_Y3,   /* y (task) */
    MT_UXL, MT_UXH,            /* pixels the task has wrapped x by since */
    MT_UYL, MT_UYH,            /*   the trail was drawn: unwrapped = now + U */
    MT_PEND,                   /* 1: a line trail is due (task) */
    MT_VX0, MT_VX1, MT_VX2,    /* velocity, 8.16 steps per frame (C) */
    MT_VY0, MT_VY1, MT_VY2,
    MT_DOTN, MT_DOTC,          /* dot trail: every DOTN frames; count (task) */
    MT_COLOR,                  /* pen colour, for the trail (C) */
    MT_LXL, MT_LXH,            /* pixel the trail was last drawn to (C) */
    MT_LYL, MT_LYH,
    MT_SPD0, MT_SPD1, MT_SPD2, MT_SPD3,   /* SETSPEED's n, fix16 (C) */
    MT_SX0, MT_SX1, MT_SX2, MT_SX3,       /* velocity as set, fix16 steps */
    MT_SY0, MT_SY1, MT_SY2, MT_SY3,       /*   a second (C; VELOCITY) */
    MT_FIELDS
};
/* MT_FLAGS bits */
#define MF_MOVING  0x01        /* the task moves it (C sets; task clears at FENCE) */
#define MF_SHOWN   0x02        /* the task moves its sprite */
#define MF_PEN     0x04        /* pen down: leave a trail */
#define MF_DOTS    0x08        /* the trail is dots, not lines */
#define MF_FOLLOW  0x10        /* SETSPEED: turning re-aims the velocity */
#define MF_STOPPED 0x20        /* the task stopped it at a FENCE / the limit */

/* the dot ring: MT_RN entries, written by the task at head, read by C
   at tail (each side moves only its own index) */
#define MT_RING (MT_FIELDS * MT_N)
#define MT_RN   32             /* = MT_N: entry t reads like "turtle" t's */
enum { RB_N = MT_FIELDS, RB_XL, RB_XH, RB_YL, RB_YH };   /* fields after the turtles' */
/* single bytes after the ring: indices, and the screen as the task
   needs it (C sets them: motion_screen) */
#define MT_G (MT_RING + 5 * MT_N)
enum { G_HEAD, G_TAIL, G_WL, G_WH, G_HL, G_HH, G_HWL, G_HWH, G_HHL, G_HHH, G_MODE, G_SIZE };
#define MT_SIZE (MT_G + G_SIZE)    /* 1,419 bytes */

/* Step 9d, WHEN (services/when.c): two more regions of bank 5, read
   with the same 32-byte stride (field f at f * 32).
   Where each turtle's sprite is, moving or not, for TOUCHING: written
   by spr_note (every spr_set, once mt_ready) and by the motion task. */
enum { SP_XL = 48, SP_XH, SP_YL, SP_YH, SP_VIS };   /* centre pixel; 1 shown */
/* The handlers, h = 0..WHEN_MAX-1 (only the first 16 of each 32): */
enum {
    EV_KIND = 56,              /* EVK_* (0: free) (C) */
    EV_A, EV_B,                /* turtle indexes, or OVER's colour in B (C) */
    EV_NL, EV_NH,              /* EVERY's n frames (C) */
    EV_CL, EV_CH,              /* EVERY's count; CLICK's last press count */
    EV_ST,                     /* the condition was true last time */
    EV_FIRE,                   /* 1: run it (set by the checker, cleared by C) */
};
#define WHEN_MAX 16
enum {
    EVK_NONE, EVK_TOUCH2, EVK_TOUCH1, EVK_EDGE, EVK_EVERY, EVK_CLICK,   /* the interrupt checks */
    EVK_KEY, EVK_OVER, EVK_ONTILE,                                     /* Logo checks, per frame */
};
extern volatile uint8_t ev_on, ev_logo, ev_any, ms_clicks;   /* golden RAM on the X16 */
extern bool mt_ready;          /* bank 5 is the table's (images in VRAM) */
extern obj when_proc[WHEN_MAX];   /* the handlers' procedures (when.c; GC roots) */
/* bank 17 (when.c), through far.c: ev_any is set: do the Logo side's
   checks (not KEY at the prompt) and say whether a handler fired; and
   take the next fired handler's procedure (NIL if none) */
bool when_poll(bool at_prompt);
obj when_take(void);
/* a sprite placed (hal spr_set): its pixel for TOUCHING (resident) */
void spr_note(uint8_t n, int16_t x, int16_t y, bool visible);

/* resident (services/motion_res.c): */
extern uint32_t motion_mask;   /* bit i: turtle i + 1 may be moving */
extern volatile uint8_t mt_on, mt_any, mt_waitonly, mt_inwait;   /* golden RAM on the X16 */
/* golden RAM map (X16): mt_on $047D, mt_any $047E, mt_waitonly $047F,
   mt_inwait $0480, the task's temporaries $0481-$048C, ev_on $048D,
   ev_logo $048E, ev_any $048F, ms_clicks $0490 */
/* copy fields first..first+n-1 of turtle i (or, with i = 0xFF, the n
   bytes from table offset first, for the ring and globals) to buf
   (MT_READ), from buf (MT_WRITE), or to buf and then zero them
   (MT_TAKE), with interrupts off */
/* TAKE zeroes all but the first 8 bytes (from MT_X0: the position
   stays); ZERO writes zeros (buf unused). buf MUST be in resident RAM (a
   C local, a resident variable): bank 5 is mapped while it is read or
   written, so a constant in a code bank reads as whatever bank 5 holds
   there (a bug in Step 9c, found in 9d: garbage turtles moving). */
enum { MT_READ, MT_WRITE, MT_TAKE, MT_ZERO };
void mt_xfer(uint8_t i, uint16_t first, uint8_t n, uint8_t *buf, uint8_t how);
uint8_t mt_get(uint8_t field, uint8_t i);
/* turtle i's flags: clear the bits in clr, then set those in set,
   with interrupts off (the task may clear MF_MOVING meanwhile) */
void mt_flags(uint8_t i, uint8_t clr, uint8_t set);
void mt_set(uint8_t field, uint8_t i, uint8_t v);
void motion_tick(void);        /* the task in C (host; the X16's is asm) */
/* turtle engine (bank 4), through far.c: the current turtle's position,
   pen, colour and shown into the table, its trail starting there (if
   moving, or forced: motion.c, as a turtle starts moving) */
void turtle_motion_push(bool force);
void motion_drain(void);       /* resident: FAR to motion_drain_impl */
void motion_irq_start(void);   /* resident: the X16's dispatcher in */

/* code bank BANK_MOTION (services/motion.c), through far.c: */
/* turtle i's velocity: vx, vy fix16 steps a second; follow: SETSPEED */
void motion_set(uint8_t i, fix16 vx, fix16 vy, bool follow);
void motion_screen(void);      /* the screen's size or the edge mode changed */
void motion_stop_all(void);    /* SETRES */
/* turtle engine (bank 4), through far.c: speed s along the current
   turtle's heading as x and y parts; and a trail line in colour c
   between pixels (WRAP, WINDOW and FENCE as a turtle's line) */
void turtle_aim(fix16 s, fix16 *vx, fix16 *vy);
void turtle_trail(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t c);

#endif
