/* draw.c — drawing without a turtle (Step 8): LINE SETPIXEL PIXEL
   FILLAT, in screen pixels: (0, 0) is the top left, x goes right to
   width - 1 and y down to height - 1 (319 and 239 in the 320x240
   mode). Not in UCBLogo. They don't move a turtle, take no notice of
   WRAP / WINDOW / FENCE and aren't recorded by FILLED; the colour
   defaults to the pen colour of the (first) told turtle. Code bank
   BANK_TURTLES (14); the line routine, pixel reader and flood fill are
   in banks 4 and 13, reached through far.c. */
#if defined(HAL_X16)
#pragma clang section text = ".bank14.text" rodata = ".bank14.rodata"
#endif

#include "core/bank.h"
#include "core/error.h"
#include "core/heap.h"
#include "core/number.h"
#include "prims/prims.h"
#include "services/turtle.h"

void gfx_line_far(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t c);   /* far.c */
uint8_t gfx_read_far(int16_t x, int16_t y);
void fill_at(int16_t x, int16_t y, uint8_t pen);

/* Input i as a pixel coordinate: rounded to a whole number (positions
   are often worked out, as :x / 2), within +-TURTLE_LIMIT (the line
   routine's sums then fit in 16 bits, and a line with an end off the
   screen just isn't drawn there). */
static int16_t pixel_arg(uint8_t i)
{
    obj x = pargs[i];
    if (IS_FIX(x) && fixval(x) >= -TURTLE_LIMIT && fixval(x) <= TURTLE_LIMIT)
        return (int16_t)fixval(x);   /* the usual case */
    num n;
    if (!num_of(x, &n))
        err_bad_input(x);
    if (n.isf) {
        if (!(n.f >= -(float)TURTLE_LIMIT && n.f <= (float)TURTLE_LIMIT))
            err_bad_input(x);
        return (int16_t)(n.f < 0 ? n.f - 0.5f : n.f + 0.5f);
    }
    if (n.i < -TURTLE_LIMIT || n.i > TURTLE_LIMIT)
        err_bad_input(x);
    return (int16_t)n.i;
}

/* the optional colour input i (0-255, as SETPC), else the pen colour */
static uint8_t colour_arg(uint8_t i)
{
    int16_t x, y;
    uint8_t pen;
    if (pargc <= i) {
        turtle_pixel(&x, &y, &pen);   /* the first told turtle's pen */
        return pen;
    }
    int32_t c = arg_int(i);
    if (c < 0 || c > 255)
        err_bad_input(pargs[i]);
    return (uint8_t)c;
}

/* drawing shows the graphics, as a turtle command does */
static void show_graphics(void)
{
    if (screen_get() == SCREEN_TEXT)
        screen_set(SCREEN_SPLIT);
}

static bool on_screen(int16_t x, int16_t y)
{
    return x >= 0 && y >= 0 && x < (int16_t)gfx_width() && y < (int16_t)gfx_height();
}

/* LINE x1 y1 x2 y2 (colour): the same pixels a turtle would draw */
obj p_line(void)
{
    int16_t x0 = pixel_arg(0), y0 = pixel_arg(1), x1 = pixel_arg(2), y1 = pixel_arg(3);
    uint8_t c = colour_arg(4);
    show_graphics();
    gfx_line_far(x0, y0, x1, y1, c);
    return NOVALUE;
}

/* SETPIXEL x y (colour); nothing off the screen */
obj p_setpixel(void)
{
    int16_t x = pixel_arg(0), y = pixel_arg(1);
    uint8_t c = colour_arg(2);
    show_graphics();
    gfx_line_far(x, y, x, y, c);
    return NOVALUE;
}

/* PIXEL x y: the colour there, -1 off the screen */
obj p_pixel(void)
{
    int16_t x = pixel_arg(0), y = pixel_arg(1);
    if (!on_screen(x, y))
        return mkfix(-1);
    return mkfix(gfx_read_far(x, y));
}

/* FILLAT x y (colour): FILL from that pixel; nothing off the screen */
obj p_fillat(void)
{
    int16_t x = pixel_arg(0), y = pixel_arg(1);
    uint8_t c = colour_arg(2);
    show_graphics();
    if (on_screen(x, y))
        fill_at(x, y, c);
    return NOVALUE;
}
