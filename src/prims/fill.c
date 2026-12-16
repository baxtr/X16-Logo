/*
 * fill.c — FILL and LABEL. Code bank BANK_GRAPHICS2 (13).
 *
 * FILL (UCBLogo): fills the region of the screen the turtle is in, in
 * the pen colour. The region is the turtle's pixel and every pixel of
 * the same colour joined to it across, up or down, so any line in
 * another colour bounds it. In 320x240 the fill is solid; in 640x480 a
 * pen colour that isn't one of the four fills with its dither pattern
 * (fill_at_impl). Bitmap and procedural fills are for later
 * (docs/NEXT.md).
 *
 * The fill works a row at a time: from a pixel, widen to the run of
 * that colour on its row, paint the run (gfx_span), then look along the
 * rows above and below it and remember where each run of the colour
 * starts. The remembered pixels wait on the evaluator stack (two
 * fixnums each), so no other memory is needed and no recursion.
 *
 * LABEL text (UCBLogo): the text, as PRINT shows it, drawn on the
 * graphics screen in the pen colour with the X16's own 8x8 ISO font
 * (font_iso.inc; docs/THIRD_PARTY.md), its bottom left corner at the
 * turtle. Always across the screen, whatever the turtle's heading; the
 * turtle doesn't move; characters off the screen are left out.
 *
 * .POLYEND colour (FILLED's end; lib/LOGOLIB/FILLED.LG runs the
 * instructions between .POLYSTART and this): fills the polygon through
 * the points the turtle visited, then outlines it in the pen colour, as
 * UCBLogo's FILLED. The fill is by rows, even-odd: on each row, where
 * the edges cross it, sorted, and the spans between pairs of crossings.
 * An edge counts from its top row to just above its bottom one, so a
 * corner where two edges meet counts once; the outline covers the rows
 * that leaves.
 *
 * Both need only the turtle's pixel and pen colour (through far.c
 * turtle_pixel) and the HAL's gfx_read, gfx_scan and gfx_span (in bank
 * 13 on the X16; in hi-res they go on to bank 15 through resident
 * stubs). FILLAT (prims/draw.c) uses the same flood.
 */
#if defined(HAL_X16)
#pragma clang section text = ".bank13.text" rodata = ".bank13.rodata"
#endif

#include "core/bank.h"
#include "core/error.h"
#include "core/heap.h"
#include "core/memmap.h"
#include "core/stack.h"
#include "hal/hal.h"
#include "prims/prims.h"
#include "services/turtle.h"

#include "prims/font_iso.inc"

/* remember pixel x, y for later (on the evaluator stack) */
static void later(int16_t x, int16_t y)
{
    spush(mkfix(x));
    spush(mkfix(y));
}

/* along row y from x0 to x1: remember the start of each run of colour
   `old` */
static void look(int16_t x0, int16_t x1, int16_t y, uint8_t old)
{
    if (y < 0 || y >= (int16_t)gfx_height())
        return;
    for (int16_t x = x0; x <= x1;) {
        x += gfx_scan(x, x1, y, old, true);   /* to the next run's start */
        if (x > x1)
            break;
        later(x, y);
        x += gfx_scan(x, x1, y, old, false);   /* past the run */
    }
}

/* The flood: from pixel x, y, every joined pixel of colour old painted
   in pen, which must leave none of them reading as old (or it would
   never end). With spans non-NULL, each run painted is also noted on
   that list (y l r, newest first; the caller protects it). */
static void flood(int16_t x, int16_t y, uint8_t old, uint8_t pen, obj *spans)
{
    uint16_t base = sp;
    int16_t w = (int16_t)gfx_width();
    later(x, y);
    while (sp > base) {
        y = (int16_t)fixval(spop());
        x = (int16_t)fixval(spop());
        if (gfx_read(x, y) != old)
            continue;   /* painted since it was remembered */
        /* widen to the whole run of the old colour on this row */
        int16_t l = x + 1 - gfx_scan(x, 0, y, old, false);
        int16_t r = x - 1 + gfx_scan(x, w - 1, y, old, false);
        gfx_span(l, r, y, pen);
        if (spans) {   /* one statement per allocation (GC: *spans is protected) */
            *spans = cons(mkfix(r), *spans);
            *spans = cons(mkfix(l), *spans);
            *spans = cons(mkfix(y), *spans);
        }
        look(l, r, y - 1, old);
        look(l, r, y + 1, old);
    }
}

/* Fill from pixel x, y (on the screen) in colour pen: FILL at the
   turtle, FILLAT (prims/draw.c, bank 14, through fill_at in far.c) at
   any pixel.

   In the 640x480 mode a dithered pen leaves some pixels in some of the
   four colours. If old is one of them (filling black with a dark red
   that mixes red and black, say), painting the pattern would leave
   pixels still reading as old and the flood would never end. Then:
   flood in a solid colour that isn't old, noting the runs, and paint
   the pattern over just those runs (a second flood over that colour
   could spread into pixels that already had it). Lo-res pens are
   always solid. */
BANKED_ENTRY void fill_at_impl(int16_t x, int16_t y, uint8_t pen)
{
    uint8_t old = gfx_read(x, y);
    if (!gfx_leaves(pen, old)) {
        flood(x, y, old, pen, 0);
        return;
    }
    if (gfx_solid(pen))
        return;   /* already that colour: nothing to do */
    uint8_t temp = 240;   /* hi-res: 240-243 are the four, solid */
    while (gfx_leaves(temp, old))
        ++temp;
    obj spans = NIL;
    PROTECT(spans);
    flood(x, y, old, temp, &spans);
    for (obj s = spans; s != NIL; s = cdr(cdr(cdr(s))))
        gfx_span((int16_t)fixval(car(cdr(s))), (int16_t)fixval(car(cdr(cdr(s)))),
                 (int16_t)fixval(car(s)), pen);
    UNPROTECT(1);
}

obj p_fill(void)
{
    int16_t x, y;
    uint8_t pen;
    if (turtle_pixel(&x, &y, &pen))   /* else the turtle is off the screen */
        fill_at_impl(x, y, pen);
    return NOVALUE;
}

/* the 8 rows of character c's glyph, or 0 if the font has none */
static const uint8_t *glyph(uint8_t c)
{
    if (c >= 32 && c < 127)
        return font_ascii[c - 32];
    if (c >= 160)
        return font_latin[c - 160];
    return 0;
}

obj p_label(void)
{
    int16_t x, y;
    uint8_t pen;
    turtle_pixel(&x, &y, &pen);   /* even off the screen: the text may show */
    uint8_t n = print_text(pargs[0], txt_a);
    for (uint8_t i = 0; i < n; ++i, x += 8) {
        const uint8_t *g = glyph((uint8_t)txt_a[i]);
        if (!g)
            continue;
        for (uint8_t row = 0; row < 8; ++row) {
            uint8_t bits = g[row];
            int16_t py = (int16_t)(y - 7 + row);   /* bottom row at the turtle */
            for (int8_t b = 7; b >= 0; --b) {
                if (!(bits & (1u << b)))
                    continue;
                int16_t s = (int16_t)(x + 7 - b), e = s;   /* a run of set bits */
                while (b > 0 && (bits & (1u << (b - 1)))) {
                    --b;
                    ++e;
                }
                gfx_span(s, e, py, pen);
            }
        }
    }
    return NOVALUE;
}

/* .POLYSTART: FILLED's start. Records from the turtle's pixel; then
   move_to (services/turtle.c) notes each move. Here, not in the full
   turtle bank, as it needs only the pixel. */
obj p_polystart(void)
{
    int16_t x, y;
    uint8_t pen;
    turtle_pixel(&x, &y, &pen);
    poly_pts = NIL;
    poly_n = 1;
    poly_over = false;
    poly_ox = poly_oy = 0;
    poly_pts = cons(mkfix(y), NIL);   /* the start; one cons at a time, */
    poly_pts = cons(mkfix(x), poly_pts);   /* each held by the root */
    poly_on = true;
    return NOVALUE;
}

/* the crossings of one row, sorted (txt_b), and the edges that cross
   the rows being filled (txt_a); both free once FILLED's instructions
   have run */
#define MAX_CROSS 128
static int16_t *const cross = (int16_t *)txt_b;
#define MAX_ACTIVE 128
static uint16_t *const active = (uint16_t *)txt_a;

/* The polygon on the evaluator stack: n points (x, y fixnums) from
   pbase. Edge e runs from point e - 1 (the last point, for edge 0) to
   point e. */
static uint16_t pbase, npts;

static int16_t pt(uint16_t i, uint8_t xy)
{
    return (int16_t)fixval(sget(pbase + 2 * i + xy));
}

static uint16_t edge_from(uint16_t e) { return e ? e - 1 : npts - 1; }

/* an edge's top row (its smaller y) */
static int16_t edge_top(uint16_t e)
{
    int16_t ya = pt(edge_from(e), 1), yb = pt(e, 1);
    return ya < yb ? ya : yb;
}

/* where edge e crosses row y, or -32768 if it doesn't: from its top row
   to just above its bottom one, so where two edges meet counts once */
static int16_t edge_x(uint16_t e, int16_t y)
{
    uint16_t a = edge_from(e);
    int16_t xa = pt(a, 0), ya = pt(a, 1), xb = pt(e, 0), yb = pt(e, 1);
    if (!((ya <= y && y < yb) || (yb <= y && y < ya)))
        return -32768;
    return (int16_t)(xa + (int32_t)(xb - xa) * (y - ya) / (yb - ya));
}

obj p_polyend(void)
{
    int32_t c = arg_int(0);
    if (c < 0 || c > 255)
        err_bad_input(pargs[0]);
    if (!poly_on)
        return NOVALUE;   /* no .POLYSTART: nothing recorded */
    poly_on = false;
    if (poly_over) {
        poly_pts = NIL;
        err_simple(7, BSTR("Too many turtle moves for FILLED"));
    }
    /* the points onto the evaluator stack, as an array (oldest last;
       the order round the polygon is all that matters) */
    uint16_t base = sp, n = poly_n;
    for (obj p = poly_pts; p != NIL; p = cdr(cdr(p))) {
        spush(car(p));
        spush(car(cdr(p)));
    }
    poly_pts = NIL;
    pbase = base;
    npts = n;

    /* the edges that aren't flat (a flat one crosses no row), sorted by
       top row (Shell sort, on the evaluator stack after the points) */
    uint16_t ebase = sp, m = 0;
    for (uint16_t e = 0; e < n; ++e)
        if (pt(edge_from(e), 1) != pt(e, 1)) {
            spush(mkfix(e));
            ++m;
        }
    static const uint16_t gaps[] = {701, 301, 132, 57, 23, 10, 4, 1};
    for (uint8_t g = 0; g < sizeof gaps / sizeof gaps[0]; ++g) {
        uint16_t gap = gaps[g];
        for (uint16_t i = gap; i < m; ++i) {
            obj v = sget(ebase + i);
            int16_t key = edge_top((uint16_t)fixval(v));
            uint16_t j = i;
            while (j >= gap && edge_top((uint16_t)fixval(sget(ebase + j - gap))) > key) {
                sset(ebase + j, sget(ebase + j - gap));
                j -= gap;
            }
            sset(ebase + j, v);
        }
    }

    /* row by row, top to bottom: take in the edges that start by this
       row, drop those that have ended, and fill between pairs of
       crossings, left to right (even-odd) */
    int16_t h = (int16_t)gfx_height();
    uint16_t next = 0;    /* the next edge to take in */
    uint8_t nact = 0;     /* edges in active[] */
    int16_t y0 = m ? edge_top((uint16_t)fixval(sget(ebase))) : h;
    if (y0 < 0)
        y0 = 0;   /* edges above the screen are taken in on row 0 */
    for (int16_t y = y0; y < h; ++y) {
        while (next < m) {
            uint16_t e = (uint16_t)fixval(sget(ebase + next));
            if (edge_top(e) > y)
                break;
            if (nact < MAX_ACTIVE)
                active[nact++] = e;
            ++next;
        }
        if (!nact && next == m)
            break;   /* no edges left */
        uint8_t k = 0;
        for (uint8_t i = 0; i < nact;) {
            int16_t x = edge_x(active[i], y);
            if (x == -32768) {   /* ended (it started by this row) */
                active[i] = active[--nact];
                continue;
            }
            if (k < MAX_CROSS) {
                uint8_t j = k++;   /* insert, keeping them sorted */
                while (j > 0 && cross[j - 1] > x) {
                    cross[j] = cross[j - 1];
                    --j;
                }
                cross[j] = x;
            }
            ++i;
        }
        for (uint8_t j = 0; j + 1 < k; j += 2)
            gfx_span(cross[j], cross[j + 1], y, (uint8_t)c);
    }
    if (n > 1)   /* no moves: no outline either (UCBLogo draws none) */
        turtle_outline(base, n);   /* (points only; the edge list is above them) */
    sp = base;
    return NOVALUE;
}
