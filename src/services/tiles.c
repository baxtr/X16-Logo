/* tiles.c — DEFTILE, SETTILE, TILE, CLEARTILES (see tiles.h). Code bank
 * BANK_WHEN (17).
 *
 *   DEFTILE n [r1 ... r8]      tile n (1-32): eight rows, each a number
 *                              0-255 (bit 7 the left pixel) or a word of
 *                              8 characters, "." or space empty, any
 *                              other set: DEFTILE 1 [..XXXX.. .X....X. ...]
 *   SETTILE [col row] n        tile n in that cell (0 removes it), white
 *   (SETTILE [col row] n fg bg)   in colours fg and bg (0-15; 0 is
 *                              transparent); col 0-39, row 0-24 from the
 *                              top left
 *   TILE [col row]             the tile there (0 none)
 *   CLEARTILES                 every cell empty
 */
#if defined(HAL_X16)
#pragma clang section text = ".bank17.text" rodata = ".bank17.rodata"
#endif

#include "core/bank.h"
#include "core/error.h"
#include "core/heap.h"
#include "core/number.h"
#include "core/printer.h"
#include "core/word.h"
#include "hal/hal.h"
#include "prims/prims.h"
#include "services/motion.h"
#include "services/tiles.h"

/* is the grid on the screen: the 320x240 screen, not TEXTSCREEN (there
   the text layer is all text) */
static bool showing(void) { return gfx_width() == 320 && screen_get() != SCREEN_TEXT; }

static uint8_t tile_at_cell(uint16_t i);
BANKED_ENTRY void tiles_redraw_impl(void);

/* a number 0..max from x, else the error names `in` */
static uint8_t small(obj x, uint16_t max, obj in)
{
    num n;
    int32_t v;
    if (!num_of(x, &n) || !num_to_int(&n, &v) || v < 0 || v > max)
        err_bad_input(in);
    return (uint8_t)v;
}

/* [col row] as a cell index in the copy */
static uint16_t cell_of(obj p)
{
    if (!is_list(p) || p == NIL || cdr(p) == NIL || cdr(cdr(p)) != NIL)
        err_bad_input(p);
    uint8_t c = small(car(p), TILE_COLS - 1, p), r = small(car(cdr(p)), TILE_ROWS - 1, p);
    return (uint16_t)r * TILE_COLS + c;
}

/* cell i of the copy onto the text layer */
static void show(uint16_t i, uint8_t t, uint8_t color)
{
    uint8_t c = (uint8_t)(i % TILE_COLS), r = (uint8_t)(i / TILE_COLS);
    if (t)
        con_cell(c, r, (uint8_t)(TILE_CODE + t), color);
    else
        con_cell(c, r, ' ', 0x01);   /* empty: as the console clears */
}

obj p_deftile(void)
{
    uint8_t n = small(pargs[0], TILES, pargs[0]);
    if (!n)
        err_bad_input(pargs[0]);
    obj l = pargs[1];
    uint8_t rows[8], k = 0;
    for (; is_cons(l); l = cdr(l), ++k) {
        if (k == 8)
            err_bad_input(pargs[1]);
        obj x = car(l);
        num v;
        if (is_word(x) && !num_of(x, &v)) {   /* a picture: "..XXXX.." */
            if (obj_text(x, txt_a) != 8)   /* (txt_a: prims.h's buffer) */
                err_bad_input(pargs[1]);
            uint8_t b = 0;
            for (uint8_t j = 0; j < 8; ++j)
                b = (uint8_t)(b << 1 | (txt_a[j] != '.' && txt_a[j] != ' '));
            rows[k] = b;
        } else {
            rows[k] = small(x, 255, pargs[1]);
        }
    }
    if (k != 8 || l != NIL)
        err_bad_input(pargs[1]);
    con_glyph((uint8_t)(TILE_CODE + n), rows);
    return NOVALUE;
}

obj p_settile(void)
{
    uint16_t i = cell_of(pargs[0]);
    uint8_t t = small(pargs[1], TILES, pargs[1]);
    uint8_t fg = pargc > 2 ? small(pargs[2], 15, pargs[2]) : 1;
    uint8_t bg = pargc > 3 ? small(pargs[3], 15, pargs[3]) : 0;
    uint8_t color = (uint8_t)(bg << 4 | fg);
    if (!t)
        color = 0;
    mt_xfer(0xFF, TS_TILE + i, 1, &t, MT_WRITE);
    mt_xfer(0xFF, TS_COLOR + i, 1, &color, MT_WRITE);
    if (showing())
        show(i, t, color);
    return NOVALUE;
}

obj p_tile(void) { return mkfix(tile_at_cell(cell_of(pargs[0]))); }

static uint8_t tile_at_cell(uint16_t i)
{
    uint8_t t;
    mt_xfer(0xFF, TS_TILE + i, 1, &t, MT_READ);
    return t;
}

uint8_t tile_at(int16_t col, int16_t row)
{
    if (col < 0 || row < 0 || col >= TILE_COLS || row >= TILE_ROWS)
        return 0;
    return tile_at_cell((uint16_t)row * TILE_COLS + (uint16_t)col);
}

obj p_cleartiles(void)
{
    for (uint16_t at = TS_TILE; at < TS_END; at += 200)
        mt_xfer(0xFF, at, 200, 0, MT_ZERO);
    tiles_redraw_impl();
    return NOVALUE;
}

/* The grid from the copy onto the text layer: when it comes back (the
   console, after TEXTSCREEN or the 640x480 mode) or was cleared. Empty
   cells too, so leftovers go. Nothing while it isn't showing. */
BANKED_ENTRY void tiles_redraw_impl(void)
{
    if (!showing())
        return;
    for (uint16_t i = 0; i < TILE_COLS * TILE_ROWS; ++i) {
        uint8_t t, color;
        mt_xfer(0xFF, TS_TILE + i, 1, &t, MT_READ);
        mt_xfer(0xFF, TS_COLOR + i, 1, &color, MT_READ);
        show(i, t, color);
    }
}
