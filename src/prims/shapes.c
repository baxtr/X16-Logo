/* shapes.c — turtle shapes (Step 8c, after Atari Logo): PUTSH, GETSH,
   and the input of SETSH and output of SHAPE (graphics.c, through
   shape_arg / shape_obj in far.c). Code bank BANK_TURTLES (14).

   A shape is 16 rows of 16 colour numbers (0-255, as the pen colours;
   0 is transparent), shown as a 16x16 8 bpp VERA sprite image. Shapes
   1-32 start blank and don't turn with the heading. Shape 0 is the
   turtle, and "triangle the classic Logo triangle; both turn (their
   images are made by tools/make_sprites.py). Atari Logo's shapes are
   8x16 bits: lib/LOGOLIB ATARI.SHAPE turns one into rows. */
#if defined(HAL_X16)
#pragma clang section text = ".bank14.text" rodata = ".bank14.rodata"
#endif

#include "core/bank.h"
#include "core/error.h"
#include "core/heap.h"
#include "core/word.h"
#include "prims/prims.h"
#include "services/turtle.h"

/* is x the word given (case doesn't matter)? */
static bool is_named(obj x, const char *name)
{
    return is_word(x) && word_canon(x) == word_canon(intern_cstr(name));
}

/* SETSH's input: 0-32, or the word turtle (0) or triangle */
BANKED_ENTRY uint8_t shape_arg_impl(obj x)
{
    if (IS_FIX(x) && fixval(x) >= 0 && fixval(x) <= SPR_SHAPES)
        return (uint8_t)fixval(x);
    if (is_named(x, BSTR("turtle")))
        return 0;
    if (is_named(x, BSTR("triangle")))
        return SHAPE_TRIANGLE;
    err_bad_input(x);
}

/* SHAPE's output: the number, or the word triangle */
BANKED_ENTRY obj shape_obj_impl(uint8_t s)
{
    if (s == SHAPE_TRIANGLE)
        return intern_cstr(BSTR("triangle"));
    return mkfix(s);
}

/* input i as a PUTSH / GETSH shape number, 1-32 */
static uint8_t shape_number(uint8_t i)
{
    obj x = pargs[i];
    if (!IS_FIX(x) || fixval(x) < 1 || fixval(x) > SPR_SHAPES)
        err_bad_input(x);
    return (uint8_t)fixval(x);
}

/* the 16 colours of row list r into px, or an error naming what's
   wrong: r itself if it isn't a list of 16, else the bad colour */
static void row_colours(obj r, uint8_t *px)
{
    if (!is_list(r))
        err_bad_input(r);
    uint8_t n = 0;
    for (obj l = r; l != NIL; l = cdr(l)) {
        obj c = car(l);
        if (n == 16)
            err_bad_input(r);
        if (!IS_FIX(c) || fixval(c) < 0 || fixval(c) > 255)
            err_bad_input(c);
        px[n++] = (uint8_t)fixval(c);
    }
    if (n != 16)
        err_bad_input(r);
}

/* PUTSH n rows: shape n (1-32) becomes rows, a list of 16 rows of 16
   colours. All of it is checked before any is written, so a mistake
   leaves the shape as it was. Turtles showing shape n change at once
   (the sprite reads the image from VRAM). */
obj p_putsh(void)
{
    uint8_t s = shape_number(0);
    obj rows = pargs[1];
    uint8_t px[16];
    if (!is_list(rows) || list_length(rows) != 16)
        err_bad_input(rows);
    for (obj l = rows; l != NIL; l = cdr(l))
        row_colours(car(l), px);
    uint8_t r = 0;
    for (obj l = rows; l != NIL; l = cdr(l)) {
        row_colours(car(l), px);
        spr_shape_put_row(s, r++, px);
    }
    return NOVALUE;
}

/* GETSH n: shape n as PUTSH takes it, 16 rows of 16 colours */
obj p_getsh(void)
{
    uint8_t s = shape_number(0);
    uint8_t px[16];
    lbuild rows;
    lb_init(&rows);
    PROTECT(rows.head);
    for (uint8_t r = 0; r < 16; ++r) {
        spr_shape_get_row(s, r, px);
        lbuild row;
        lb_init(&row);
        PROTECT(row.head);
        for (uint8_t i = 0; i < 16; ++i)
            lb_add(&row, mkfix(px[i]));
        lb_add(&rows, row.head);   /* may collect garbage: row.head still protected */
        UNPROTECT(1);
    }
    UNPROTECT(1);
    return rows.head;
}
