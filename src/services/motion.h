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

#include "services/turtle.h"

#define MOTION_BANK 5          /* BANK_SPRITES (core/bank.h), after start-up */
#define MT_N        32         /* turtles (TURTLES) */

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

/* resident (services/motion_res.c): */
extern uint32_t motion_mask;   /* bit i: turtle i + 1 may be moving */
extern volatile uint8_t mt_on, mt_any, mt_waitonly, mt_inwait;   /* golden RAM on the X16 */
/* copy fields first..first+n-1 of turtle i (or, with i = 0xFF, the n
   bytes from table offset first, for the ring and globals) to buf
   (MT_READ), from buf (MT_WRITE), or to buf and then zero them
   (MT_TAKE), with interrupts off */
/* TAKE zeroes all but the first 8 bytes (from MT_X0: the position
   stays); ZERO writes zeros (buf unused). buf must be in resident RAM
   (a C local is): bank 5 is mapped while it is read. */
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
