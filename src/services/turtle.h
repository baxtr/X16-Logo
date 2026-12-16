/*
 * turtle.h — the turtle engine (a language-neutral service, see PLAN §4).
 *
 * Plain integers only: no Logo objects, no evaluator calls, no heap. The
 * Logo primitives in prims/graphics.c are thin wrappers; a future Forth
 * could drive the same engine.
 *
 * Coordinates are 16.16 fixed point ("fix16"), origin at the centre of the
 * screen, y up. Headings are fix16 degrees clockwise from north, kept in
 * [0, 360). Screen pixel = (width/2 + round(x), height/2 - round(y)).
 */
#ifndef SERVICES_TURTLE_H
#define SERVICES_TURTLE_H

#include "core/obj.h"
#include "hal/hal.h"
#include <stdbool.h>
#include <stdint.h>

typedef int32_t fix16;
#define FIX16(n) ((fix16)(n) * 65536)
/* Coordinates and distances are limited to +-TURTLE_LIMIT (25 screen
   widths), so pixel coordinates and line terms fit in 16 bits. A move
   that would end beyond it fails like a FENCE move. */
#define TURTLE_LIMIT 8191

/* what happens at the screen edge (one mode for all the turtles) */
enum { TURTLE_WRAP, TURTLE_WINDOW, TURTLE_FENCE };

/* ---- several turtles (Step 8c; services/turtles.c, bank 14) ----------
   Turtles 1..TURTLES; turtle n shows as sprite n (hal.h). The engine
   below works on the current turtle, whose state is turtle_cur; the
   others' state waits in bank 14 (turtles.c), and turtle_select(n)
   swaps turtle n in. TELL sets the told list; a primitive marked "per
   turtle" in prims.def (TRT) runs once for each told turtle, selected
   in turn (turtle_each in far.c). Position, heading, pen (up or down,
   colour), shown and shape belong to each turtle; the edge mode,
   FILLED's recording and the screen are shared. */
#define TURTLES SPR_TURTLES
struct turtle_state {
    fix16 x, y, h;          /* position, heading */
    bool pen, shown;
    uint8_t color;          /* pen colour */
    uint8_t shape;          /* 0 the turtle, 1..SPR_SHAPES, SHAPE_TRIANGLE */
};
#define SHAPE_TRIANGLE (SPR_SHAPES + 1)   /* SETSH "triangle */
/* SETSH's input as a shape number, and a shape number as SHAPE outputs
   it (prims/shapes.c, bank 14; from any bank through far.c) */
uint8_t shape_arg(obj x);
obj shape_obj(uint8_t s);
extern struct turtle_state turtle_cur;   /* the current turtle (resident) */
extern uint8_t turtle_num;               /* its number, 1..TURTLES */
extern uint8_t told[TURTLES], told_n;    /* TELL's turtles, in order */
extern bool told_list;                   /* TELL was given a list (WHO) */
extern uint8_t turtle_each_i;            /* turtle_each: index in told */
void turtle_select(uint8_t n);           /* from any bank (far.c) */
/* tell turtles x (a number or list; errors name the running primitive),
   show: as TELL; and the told turtles as WHO gives them. From any bank
   (far.c), for ASK and EACH (loops.c). */
void turtles_set(obj x, bool show);
obj  turtles_who(void);
void turtles_init(void);                 /* turtles.c: after turtle_init */
void turtle_resize(void);                /* the screen's size changed (far.c) */
void turtles_home_all(void);             /* turtles.c: every turtle home, heading 0 */

void  turtle_init(void);                /* clear screen, home, pen down, shown */
void  turtle_clearscreen(void);         /* clean + home (no line drawn) */
void  turtle_clean(void);               /* erase drawing, turtle stays */
bool  turtle_home(void);                /* move to 0,0 and heading 0 */

/* Movement draws a line when the pen is down. These return false, without
   moving, if the move would leave the screen in FENCE mode. */
bool  turtle_forward(fix16 dist);       /* negative = back */
bool  turtle_setxy(fix16 x, fix16 y);
void  turtle_right(fix16 deg);          /* negative = left */
void  turtle_setheading(fix16 deg);

fix16 turtle_x(void);
fix16 turtle_y(void);
fix16 turtle_heading(void);

void  turtle_pen(bool down);
bool  turtle_pendown(void);
void  turtle_setcolor(uint8_t c);
uint8_t turtle_color(void);
void  turtle_show(bool shown);
void  turtle_setshape(uint8_t s);       /* 0..SPR_SHAPES, SHAPE_TRIANGLE */
bool  turtle_shown(void);
void  turtle_setmode(uint8_t mode);     /* TURTLE_WRAP / WINDOW / FENCE */
bool  turtle_on_screen(void);           /* is the turtle's pixel on the screen? */
/* the turtle's pixel and pen colour, false if the pixel is off the
   screen; from any bank (far.c) */
bool  turtle_pixel(int16_t *x, int16_t *y, uint8_t *pen);

/* FILLED: recording the turtle's points (turtle.c). .POLYSTART
   (prims/fill.c) starts it; .POLYEND (prims/fill.c) takes poly_pts and turns it off, as does
   the REPL at the prompt. turtle_outline draws the polygon from n points
   on the evaluator stack from base; from any bank (far.c). */
#define POLY_MAX 1000
extern bool poly_on, poly_over;
extern uint16_t poly_n;
extern obj poly_pts;
extern int16_t poly_ox, poly_oy;
void  turtle_outline(uint16_t base, uint16_t n);
uint8_t turtle_mode(void);
extern uint8_t turtle_mode_now;         /* the edge mode (resident; motion.c reads it) */
/* a line from pixel (x0, y0), on the screen, to (x1, y1) past an edge,
   in colour c, wrapped or clipped (services/lines.c, bank 16; far.c) */
enum { LINE_WRAPPED, LINE_CLIPPED };
void turtle_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t c, uint8_t how);

/* sin and cos of a fix16 angle in degrees, as fix16 in [-1, 1]; exact
   at whole degrees */
fix16 fix16_sin(fix16 deg);
fix16 fix16_cos(fix16 deg);
fix16 fix16_mul(fix16 a, fix16 b);      /* b must be in [-1, 1] */

#endif
