/* turtle.c — the turtle engine (see turtle.h). Runs from code bank
   BANK_TURTLE on the X16; calls only the resident HAL. */
#if defined(HAL_X16)
#pragma clang section text = ".bank4.text" rodata = ".bank4.rodata"
#endif

#include "services/turtle.h"
#include "hal/hal.h"
#include "core/bank.h"
#include "core/heap.h"
#include "core/stack.h"
#include "services/motion.h"
#include "services/tiles.h"

#define ONE    65536L
#define HALF   32768L

/* the current turtle (turtles.c swaps others in); resident, as every
   variable of a banked file is */
struct turtle_state turtle_cur = {0, 0, 0, true, true, 1, 0};
uint8_t turtle_mode_now = TURTLE_WRAP;   /* resident: motion.c reads it */
#define mode turtle_mode_now
/* short names for the current turtle's fields, so the engine reads as
   it did with one turtle (none of these names is used otherwise here) */
#define tx    turtle_cur.x
#define ty    turtle_cur.y
#define th    turtle_cur.h
#define pen   turtle_cur.pen
#define shown turtle_cur.shown
#define color turtle_cur.color

/* ---- fixed-point trigonometry ----------------------------------------- */

/* sin(d) * 65536 for whole degrees d = 0..89, in 16 bits (half the
   room of 32: bank 4 is full); sin 90 = 65536 doesn't fit, so sin_at
   gives it */
static const uint16_t sin_tab[90] = {
    0, 1144, 2287, 3430, 4572, 5712, 6850, 7987,
    9121, 10252, 11380, 12505, 13626, 14742, 15855, 16962,
    18064, 19161, 20252, 21336, 22415, 23486, 24550, 25607,
    26656, 27697, 28729, 29753, 30767, 31772, 32768, 33754,
    34729, 35693, 36647, 37590, 38521, 39441, 40348, 41243,
    42126, 42995, 43852, 44695, 45525, 46341, 47143, 47930,
    48703, 49461, 50203, 50931, 51643, 52339, 53020, 53684,
    54332, 54963, 55578, 56175, 56756, 57319, 57865, 58393,
    58903, 59396, 59870, 60326, 60764, 61183, 61584, 61966,
    62328, 62672, 62997, 63303, 63589, 63856, 64104, 64332,
    64540, 64729, 64898, 65048, 65177, 65287, 65376, 65446,
    65496, 65526,
};

static fix16 sin_at(uint8_t d) { return d == 90 ? 65536L : (fix16)sin_tab[d]; }

/* angle reduced to [0, 360) degrees */
static fix16 norm360(fix16 d)
{
    const fix16 full = FIX16(360);
    if (d >= full || d < 0) {
        d %= full;
        if (d < 0)
            d += full;
    }
    return d;
}

/* sin of r in [0, 90] degrees. Between whole degrees a, with f the
   fraction in radians: sin(a + f) ~ sin a + f cos a - f^2/2 sin a
   (error < 1e-6; cos a = sin(90 - a) from the same table). */
static fix16 sin_q1(fix16 r)
{
    uint8_t i = (uint8_t)(r >> 16);
    fix16 s = sin_at(i);
    uint16_t f = (uint16_t)r;
    if (!f)
        return s;
    fix16 c = sin_at((uint8_t)(90 - i));
    fix16 fr = ((fix16)f * 1144 + 32768) >> 16;   /* f degrees -> radians (pi/180 = 1144/65536) */
    return s + fix16_mul(fr, c) - fix16_mul((fr * fr) >> 17, s);
}

fix16 fix16_sin(fix16 deg)
{
    deg = norm360(deg);
    const fix16 q = FIX16(90);
    if (deg <= q)
        return sin_q1(deg);
    if (deg <= 2 * q)
        return sin_q1(2 * q - deg);
    if (deg <= 3 * q)
        return -sin_q1(deg - 2 * q);
    return -sin_q1(4 * q - deg);
}

fix16 fix16_cos(fix16 deg) { return fix16_sin(norm360(deg) + FIX16(90)); }

/* out of line: several callers, and inlining it has grown bank 4 past
   its 8 KB when other code changed */
__attribute__((noinline)) fix16 fix16_mul(fix16 a, fix16 b)
{
    bool neg = (a < 0) != (b < 0);
    uint32_t ua = a < 0 ? (uint32_t)-a : (uint32_t)a;
    uint32_t ub = b < 0 ? (uint32_t)-b : (uint32_t)b;   /* <= 65536 */
    uint32_t r = (ua >> 16) * ub + (((ua & 0xFFFF) * ub) >> 16);
    return neg ? -(fix16)r : (fix16)r;
}

/* ---- screen coordinates ------------------------------------------------ */

/* Positions stay within +-TURTLE_LIMIT, so pixel coordinates (even off
   screen, in WINDOW mode) and line-drawing terms fit in 16 bits. */

static int16_t scr_w, scr_h;   /* current mode size */

/* pixel column / row of a turtle coordinate (rounded) */
static __attribute__((noinline)) int16_t px(fix16 x) { return (int16_t)((x + HALF) >> 16) + scr_w / 2; }
static __attribute__((noinline)) int16_t py(fix16 y) { return scr_h / 2 - (int16_t)((y + HALF) >> 16); }

static bool on_screen(int16_t x, int16_t y)
{
    return x >= 0 && y >= 0 && x < scr_w && y < scr_h;
}

/* UCBLogo starts in TEXTSCREEN; using the turtle shows the graphics */
static void show_graphics(void)
{
    if (screen_get() == SCREEN_TEXT)
        screen_set(SCREEN_SPLIT);
}

/* ---- moving turtles (Step 9; services/motion.h) --------------------- */

#define MBIT ((uint32_t)1 << (turtle_num - 1))

/* motion_pull, motion_push and motion_note keep a moving turtle in step
   with the motion table: pull its position before tx, ty are used;
   push it after the engine moved it (and start its trail there); note
   its pen, colour and shown when they change. Each returns at once for
   a turtle that isn't moving (unless forced: services/motion.c starts
   one moving with turtle_motion_push(true), through far.c). */
static __attribute__((noinline)) void motion_note(bool force);

#define CUR ((uint8_t)(turtle_num - 1))

/* fix16 and the table's fields are both 4 bytes, low first, and x, y
   follow each other in both: one copy moves the pair */
static __attribute__((noinline)) void motion_pull(void)
{
    if (!(motion_mask & MBIT))
        return;
    mt_xfer(CUR, MT_X0, 8, (uint8_t *)&turtle_cur.x, MT_READ);
    if (!(mt_get(MT_FLAGS, CUR) & MF_MOVING))
        motion_mask &= ~MBIT;   /* the task stopped it at an edge */
}

BANKED_ENTRY void turtle_motion_push_impl(bool force)
{
    if (!force && !(motion_mask & MBIT))
        return;
    uint8_t i = CUR;
    mt_xfer(i, MT_X0, 8, (uint8_t *)&turtle_cur.x, MT_WRITE);
    mt_xfer(i, MT_UXL, 5, 0, MT_ZERO);   /* no wrap, no line due */
    int16_t l[2] = {(int16_t)(gfx_width() / 2 + ((turtle_cur.x + 32768) >> 16)),
                    (int16_t)(gfx_height() / 2 - ((turtle_cur.y + 32768) >> 16))};
    mt_xfer(i, MT_LXL, 4, (uint8_t *)l, MT_WRITE);   /* the trail starts here */
    motion_note(true);
}

static __attribute__((noinline)) void motion_note(bool force)
{
    if (!force && !(motion_mask & MBIT))
        return;
    uint8_t i = CUR;
    mt_set(MT_COLOR, i, color);
    mt_flags(i, MF_SHOWN | MF_PEN,
             (uint8_t)((shown ? MF_SHOWN : 0) | (pen ? MF_PEN : 0)));
}

#define motion_push turtle_motion_push_impl

/* s along the heading, as x and y parts (fix16) */
BANKED_ENTRY void turtle_aim_impl(fix16 s, fix16 *vx, fix16 *vy)
{
    *vx = fix16_mul(s, fix16_sin(th));
    *vy = fix16_mul(s, fix16_cos(th));
}

/* The heading changed: a turtle moving by SETSPEED turns its motion
   too (one moving by SETVELOCITY keeps its course). The trail so far is
   drawn first, so its line ends where the turn is. */
static __attribute__((noinline)) void motion_aim(void)
{
    if (!(motion_mask & MBIT))
        return;
    uint8_t i = (uint8_t)(turtle_num - 1);
    if (!(mt_get(MT_FLAGS, i) & MF_FOLLOW))
        return;
    motion_drain();
    fix16 s;
    mt_xfer(i, MT_SPD0, 4, (uint8_t *)&s, MT_READ);
    fix16 vx, vy;
    turtle_aim_impl(s, &vx, &vy);
    motion_set(i, vx, vy, true);
}

/* the current turtle's sprite: its place and image. The turtle has
   an image every 10 degrees, the triangle every 20, and a PUTSH shape
   one (it doesn't turn). Nothing for a hidden turtle (turtle_show
   hides the sprite): moves stay as fast as with one turtle. */
static void place_sprite(void)
{
    if (!shown)
        return;
    motion_pull();
    /* th is in [0, 360), so k is 0..36, and 36 is 0 again (a compare,
       not %, which would bring in a resident division helper) */
    uint8_t k = (uint8_t)((th + FIX16(5)) / FIX16(10));
    if (k == SPR_HEADINGS)
        k = 0;
    uint8_t s = turtle_cur.shape;
    if (s == SHAPE_TRIANGLE) {
        k = (uint8_t)((k + 1) >> 1);   /* nearest 20 degrees */
        if (k == SPR_TRI_HEADINGS)
            k = 0;
        k += SPR_IMG_TRIANGLE;
    } else if (s) {
        k = (uint8_t)(SPR_IMG_SHAPE - 1 + s);
    }
    spr_set(turtle_num, px(tx), py(ty), k, true);
}

/* SETSH: the current turtle's shape (0..SPR_SHAPES, SHAPE_TRIANGLE) */
void turtle_setshape(uint8_t s)
{
    turtle_cur.shape = s;
    place_sprite();
}

/* v moved by whole multiples of size * ONE so that its pixel p lands in
   [0, size); dir is +1 for x and -1 for y (rows count downwards) */
static fix16 wrap_coord(fix16 v, int16_t p, int16_t size, int8_t dir)
{
    if (p >= 0 && p < size)
        return v;
    int16_t k = p >= 0 ? p / size : -((size - 1 - p) / size);
    return v - (fix16)(k * dir) * size * ONE;
}

/* FILLED (lib/LOGOLIB/FILLED.LG): between .POLYSTART and .POLYEND the
   turtle notes the pixel of every place it moves to, pen up or down, as
   UCBLogo does; .POLYEND (prims/fill.c) fills that polygon. The pixels
   are before wrapping, so a shape that crosses the edge in WRAP mode
   stays one shape (drawn clipped). The REPL turns recording off at the
   prompt (an error or STOP inside FILLED leaves it on). */
bool poly_on;           /* recording */
bool poly_over;         /* more than POLY_MAX points: .POLYEND says so */
uint16_t poly_n;        /* points so far */
obj poly_pts = NIL;     /* x y x y ..., newest first (GC root, eval.c) */
int16_t poly_ox, poly_oy;   /* pixels WRAP has moved the turtle by since
                               .POLYSTART, to undo */

void poly_note(int16_t x, int16_t y)
{
    if (poly_n >= POLY_MAX) {
        poly_over = true;
        return;
    }
    ++poly_n;
    poly_pts = cons(mkfix(y), poly_pts);   /* poly_pts is a root: GC-safe */
    poly_pts = cons(mkfix(x), poly_pts);
}

/* Move to (nx, ny), drawing if the pen is down. |nx|, |ny| <= 2 * LIMIT. */
static __attribute__((noinline)) bool move_to(fix16 nx, fix16 ny)
{
    const fix16 lim = FIX16(TURTLE_LIMIT);
    if (nx > lim || nx < -lim || ny > lim || ny < -lim)
        return false;   /* keep positions within the limit */
    int16_t x0 = px(tx), y0 = py(ty), x1 = px(nx), y1 = py(ny);
    bool on = on_screen(x1, y1);
    show_graphics();
    if (mode == TURTLE_FENCE && !on)
        return false;

    if (pen) {
        /* a line on the screen is the HAL's; one past an edge is drawn
           wrapped or clipped by services/lines.c (bank 16) */
        if (mode == TURTLE_WRAP && !on)
            turtle_line(x0, y0, x1, y1, color, LINE_WRAPPED);
        else if (mode == TURTLE_WINDOW)
            turtle_line(x0, y0, x1, y1, color, LINE_CLIPPED);
        else
            gfx_line(x0, y0, x1, y1, color);
    }

    if (poly_on)
        poly_note(x1 + poly_ox, y1 + poly_oy);
    if (mode == TURTLE_WRAP) {
        nx = wrap_coord(nx, x1, scr_w, 1);
        ny = wrap_coord(ny, y1, scr_h, -1);
        poly_ox += x1 - px(nx);   /* the wrap, which FILLED's points undo */
        poly_oy += y1 - py(ny);
    }
    tx = nx;
    ty = ny;
    motion_push(false);
    place_sprite();
    return true;
}

/* ---- public interface ------------------------------------------------- */

void turtle_init(void)
{
    scr_w = (int16_t)gfx_width();
    scr_h = (int16_t)gfx_height();
    pen = true;
    shown = true;
    color = 1;
    mode = TURTLE_WRAP;
    spr_load_images(BANK_SPRITES);
    /* bank 5's images are in VRAM now: its RAM up to the motion code is
       the motion table's (services/motion.h). Clear all of it (motion
       table, sprite places, handlers) before the interrupt could read
       it: the image bytes left there would read as moving turtles. */
    for (uint16_t at = 0; at < TS_END; at += 128)   /* (tiles.h: the tiles' copy last) */
        mt_xfer(0xFF, at, 128, 0, MT_ZERO);
    mt_ready = true;
    /* like CLEARSCREEN, but stay in TEXTSCREEN until the turtle is used */
    turtle_clean();
    tx = ty = th = 0;
    place_sprite();
}

void turtle_clean(void) { gfx_clear(0); }

/* CLEARSCREEN runs once per told turtle (TRT): the screen is cleared
   for the first only */
void turtle_clearscreen(void)
{
    show_graphics();
    if (turtle_each_i == 0)
        turtle_clean();
    tx = ty = th = 0;
    motion_push(false);
    motion_aim();
    place_sprite();
}

bool turtle_home(void)
{
    th = 0;
    motion_aim();
    return move_to(0, 0);
}

bool turtle_forward(fix16 dist)
{
    motion_pull();
    return move_to(tx + fix16_mul(dist, fix16_sin(th)), ty + fix16_mul(dist, fix16_cos(th)));
}

bool turtle_setxy(fix16 x, fix16 y) { return move_to(x, y); }

void turtle_right(fix16 deg)
{
    th = norm360(th + norm360(deg));
    motion_aim();
    place_sprite();
}

void turtle_setheading(fix16 deg)
{
    th = norm360(deg);
    motion_aim();
    place_sprite();
}

fix16 turtle_x(void)
{
    motion_pull();
    return tx;
}

fix16 turtle_y(void)
{
    motion_pull();
    return ty;
}
fix16 turtle_heading(void) { return th; }

void turtle_pen(bool down)
{
    pen = down;
    motion_note(false);
}
bool turtle_pendown(void) { return pen; }
void turtle_setcolor(uint8_t c)
{
    color = c;
    motion_note(false);
}
uint8_t turtle_color(void) { return color; }

void turtle_show(bool s)
{
    shown = s;
    motion_note(false);
    if (s)
        place_sprite();
    else
        spr_set(turtle_num, 0, 0, 0, false);
}

bool turtle_shown(void) { return shown; }
bool turtle_on_screen(void)
{
    motion_pull();
    return on_screen(px(tx), py(ty));
}

/* the turtle's pixel and pen colour (FILL, LABEL: prims/fill.c, through
   far.c); false if the pixel is off the screen */
BANKED_ENTRY bool turtle_where_impl(int16_t *x, int16_t *y, uint8_t *pc)
{
    motion_pull();
    *x = px(tx);
    *y = py(ty);
    *pc = color;
    return on_screen(*x, *y);
}
void turtle_setmode(uint8_t m)
{
    mode = m;
    motion_screen();
}

/* SETRES: the screen's size changed (gfx_set_mode); from any bank
   through turtle_resize (far.c) */
BANKED_ENTRY void turtle_resize_impl(void)
{
    scr_w = (int16_t)gfx_width();
    scr_h = (int16_t)gfx_height();
    motion_screen();
}
uint8_t turtle_mode(void) { return mode; }
