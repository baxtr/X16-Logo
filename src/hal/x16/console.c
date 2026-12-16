/* console.c — the X16 text console, drawn directly on VERA layer 1.
 *
 * KERNAL screen mode $80 gives a 320x240 bitmap (layer 0) under a 40x30
 * text layer (layer 1). Instead of the KERNAL screen editor, Logo writes
 * the text map itself so it can keep text to a window of rows:
 *
 *   TEXTSCREEN   all 30 rows, opaque
 *   SPLITSCREEN  the bottom SPLIT_ROWS rows, opaque; graphics above
 *   FULLSCREEN   text layer hidden; back to SPLITSCREEN at the next prompt
 *
 * The turtle sprite sits between the layers (z-depth 2), so opaque text
 * covers it. Input is read with GETIN and edited here (con_readline):
 * typing, Backspace, Delete, Left/Right, Home/End (also Ctrl+A/Ctrl+E,
 * for keyboards without them), Up/Down for earlier lines
 * (hal/con.c con_recall, core/history.c).
 *
 * In the LOGO_TEST_FILE build, input comes from TEST.LG and every output
 * character is also sent through the KERNAL (to a dummy file), so
 * x16emu -echo still shows it to the test scripts.
 */
#include <cbm.h>
#include <cx16.h>
#include <string.h>

#include "hal/hal.h"
#include "services/motion.h"
#include "services/tiles.h"
#include "vera.h"

uint16_t con_resume;   /* hal.h: CON_EVENT */
uint8_t con_wake;

/* 40x30 with 5 rows of text under the graphics; 80x60 and 10 in the
   640x480 mode (con_resize) */
static uint8_t COLS = 40, ROWS = 30, SPLIT_ROWS = 5;
/* Whole-row work (clearing, colouring, copying) always does 80 cells:
   constants keep that code small, and in 40 columns the other 40 are
   off the screen in the KERNAL's 128-cell-wide map, so harmless. */
#define ROW_CELLS 80
#define ATTR_TEXT  0x61   /* white on blue (opaque) */
#define ATTR_CLEAR 0x01   /* white on colour 0 (transparent) */
#define VERA_INC_2 (2 << 4)

static uint32_t map;      /* VRAM address of the text map */
static uint16_t stride;   /* bytes per map row */
static uint8_t top;       /* first row of the text window */
static uint8_t cx, cy;    /* cursor column, row (absolute) */
static uint8_t mode = SCREEN_TEXT;

static uint32_t cell(uint8_t x, uint8_t y) { return map + (uint32_t)y * stride + 2u * x; }

/* the text window's colours: white on blue, or in FULLSCREEN invisible
   (colour 0 both: the text is kept for the strip's return, and the
   layer stays on for tiles above it) */
static uint8_t text_attr(void) { return mode == SCREEN_FULL ? 0x00 : ATTR_TEXT; }

static void put_at(uint8_t x, uint8_t y, uint8_t ch)
{
    vera_addr0(cell(x, y), VERA_INC_1);
    VERA.data0 = ch;
    VERA.data0 = mode == SCREEN_TEXT || y >= top ? text_attr() : ATTR_CLEAR;
}

/* fill rows [from, to) with spaces in the given attribute */
static void clear_rows(uint8_t from, uint8_t to, uint8_t attr)
{
    for (uint8_t y = from; y < to; ++y) {
        vera_addr0(cell(0, y), VERA_INC_1);
        for (uint8_t x = 0; x < ROW_CELLS; ++x) {
            VERA.data0 = ' ';
            VERA.data0 = attr;
        }
    }
}

/* set the attribute bytes of rows [from, to), keeping the characters */
static void recolor_rows(uint8_t from, uint8_t to, uint8_t attr)
{
    for (uint8_t y = from; y < to; ++y) {
        vera_addr0(cell(0, y) + 1, VERA_INC_2);
        for (uint8_t x = 0; x < ROW_CELLS; ++x)
            VERA.data0 = attr;
    }
}

/* copy row `from` onto row `to` (data port 0 reads, port 1 writes) */
static void copy_row(uint8_t from, uint8_t to)
{
    uint32_t src = cell(0, from), dst = cell(0, to);
    VERA.control = 1;   /* ADDRSEL = 1: set up port 1 */
    VERA.address = (uint16_t)dst;
    VERA.address_hi = (uint8_t)((dst >> 16) & 1) | VERA_INC_1;
    VERA.control = 0;
    VERA.address = (uint16_t)src;
    VERA.address_hi = (uint8_t)((src >> 16) & 1) | VERA_INC_1;
    for (uint8_t i = 0; i < 2 * ROW_CELLS; ++i)
        VERA.data1 = VERA.data0;
}

/* scroll the text window up one row */
static void scroll(void)
{
    for (uint8_t y = top; y + 1 < ROWS; ++y)
        copy_row((uint8_t)(y + 1), y);
    clear_rows(ROWS - 1, ROWS, text_attr());
}

static void newline(void)
{
    cx = 0;
    if (cy + 1 < ROWS)
        ++cy;
    else
        scroll();
}

/* PETSCII-style control codes from Logo text become plain characters;
   everything printable is its own screen code in ISO mode */
static void put_char(char c)
{
    if (c == '\n') {
        newline();
        return;
    }
    if (c == '\r')
        return;
    put_at(cx, cy, (uint8_t)c);
    if (++cx == COLS)
        newline();
}

/* ---- screen modes ------------------------------------------------------ */

uint8_t screen_get(void) { return mode; }

void screen_set(uint8_t m)
{
    if (m == SCREEN_FULL) {
        /* the strip's text invisible (colours 0: kept for its return);
           the layer stays on for the tiles above it (Step 9e) */
        if (mode != SCREEN_SPLIT)
            screen_set(SCREEN_SPLIT);
        mode = m;
        recolor_rows(top, ROWS, 0x00);
        return;
    }
    vera_layer_enable(3);
    if (mode == SCREEN_FULL && m == SCREEN_SPLIT) {   /* the strip back */
        mode = m;
        recolor_rows(top, ROWS, ATTR_TEXT);
        return;
    }
    if (m == SCREEN_TEXT) {
        mode = m;
        top = 0;
        recolor_rows(0, ROWS, ATTR_TEXT);
        return;
    }
    /* SPLIT: move the text so the cursor row is the bottom row, then make
       everything above the strip transparent */
    uint8_t d = (uint8_t)(ROWS - 1 - cy);
    if (d) {
        for (int8_t y = ROWS - 1; y >= d; --y)
            copy_row((uint8_t)(y - d), (uint8_t)y);
        cy = ROWS - 1;
    }
    mode = m;
    top = ROWS - SPLIT_ROWS;
    clear_rows(0, top, ATTR_CLEAR);
    recolor_rows(top, ROWS, ATTR_TEXT);
    tiles_redraw();   /* the graphics part is back: its tiles (tiles.c) */
}

/* the 640x480 mode starts or ends (screen.c): the text screen's size
   changes; its text is cleared, MORE's page follows, the layout (TEXT,
   SPLIT, FULL) stays */
void con_resize(bool hires)
{
    COLS = hires ? 80 : 40;
    ROWS = hires ? 60 : 30;
    SPLIT_ROWS = hires ? 10 : 5;
    con_more_cols = COLS;
    con_more_rows = (uint8_t)(ROWS - 1);
    clear_rows(0, ROWS, ATTR_CLEAR);
    cx = cy = 0;
    if (mode != SCREEN_TEXT)   /* FULLSCREEN too: its strip comes back */
        top = (uint8_t)(ROWS - SPLIT_ROWS);
    if (mode == SCREEN_SPLIT)
        screen_set(SCREEN_SPLIT);   /* the strip at the new bottom */
    else if (mode == SCREEN_TEXT)
        recolor_rows(0, ROWS, ATTR_TEXT);
    else
        tiles_redraw();   /* FULLSCREEN: its tiles (none in 640x480) */
}

/* ---- the text window: rows top..ROWS-1 (hal.h) ------------------------ */

void con_cell(uint8_t x, uint8_t y, uint8_t ch, uint8_t attr)
{
    vera_addr0(cell(x, y), VERA_INC_1);
    VERA.data0 = ch;
    VERA.data0 = attr;
}

/* the font is at the text layer's tile base: 8 bytes a character */
void con_glyph(uint8_t c, const uint8_t rows[8])
{
    vera_addr0(((uint32_t)(VERA.layer1.tilebase & 0xFC) << 9) + (uint16_t)c * 8u, VERA_INC_1);
    for (uint8_t i = 0; i < 8; ++i)
        VERA.data0 = rows[i];
}

void con_clear_text(void)
{
    clear_rows(top, ROWS, text_attr());
    cx = 0;
    cy = top;
}

void con_cursor(uint8_t *x, uint8_t *y)
{
    *x = cx;
    *y = (uint8_t)(cy - top);
}

bool con_set_cursor(uint16_t x, uint16_t y)
{
    if (x >= COLS || y >= (uint16_t)(ROWS - top))
        return false;
    cx = (uint8_t)x;
    cy = (uint8_t)(top + y);
    return true;
}

void con_init_x16(void)
{
    map = (uint32_t)VERA.layer1.mapbase << 9;
    stride = (uint16_t)(32u << ((VERA.layer1.config >> 4) & 3)) * 2u;
    mode = SCREEN_TEXT;
    top = 0;
    cx = cy = 0;
    vera_layer_enable(3);
    clear_rows(0, ROWS, ATTR_TEXT);
}

/* ---- output ------------------------------------------------------------ */

#if defined(LOGO_TEST_FILE)
#define TEST_IN  2
#define TEST_OUT 3
#endif

void con_putc(char c)
{
#if defined(LOGO_SELFTEST)
    /* the hardware self-test reports through the KERNAL, so x16emu -echo
       (tools/emu_smoke.sh) sees it */
    cbm_k_chrout(c == '\n' ? 0x0D : (uint8_t)c);
    return;
#endif
    if (con_redirected(c))   /* SAVE, SETWRITE, EDIT: not the screen */
        return;
    if (!con_more_pass(c))   /* MORE: paused, or stopped */
        return;
    put_char(c);
#if defined(LOGO_TEST_FILE)
    cbm_k_chkout(TEST_OUT);
    cbm_k_chrout(c == '\n' ? 0x0D : (uint8_t)c);
    cbm_k_clrch();
#endif
}

/* ---- input ------------------------------------------------------------- */

int con_poll(void)
{
    uint8_t c = cbm_k_getin();
    if (!c)
        return -1;
    return c == 0x0D ? '\n' : c;
}

bool kernal_stop(void);   /* stop.s */

bool hal_stop_key(void)
{
    if (con_more_stopped())   /* STOP at MORE's pause */
        return true;
    if (!kernal_stop())
        return false;
    while (cbm_k_getin())   /* drop the Ctrl+C and anything typed */
        ;
    return true;
}

/* a frame of waiting: the next VSYNC, and any turtle trails drawn
   (system.c) */
void x16_frame(void);

#if !defined(LOGO_TEST_FILE)
int con_getc_wait(uint16_t ticks)
{
    int c;
    while ((c = con_poll()) < 0) {
        if (!ticks--)
            return CON_TIMEOUT;
        x16_frame();
    }
    return c;
}

int con_getc(void)
{
    int c;
    while ((c = con_poll()) < 0)
        x16_frame();
    return c;
}

/* a key waiting in the KERNAL's keyboard queue (not taken from it) */
bool con_keyp(void) { return cx16_k_kbdbuf_peek(0) >= 0; }
#endif

#if defined(LOGO_TEST_FILE)
/* Test build: input comes from the file TEST.LG instead of the keyboard,
   so the golden tests can run unattended in the emulator. */
static bool test_eof;

/* READCHAR reads the test file a character at a time, as UCBLogo reads
   its input stream: what follows on the line is read as instructions */
/* the next character of TEST.LG comes at once: no waiting */
int con_getc_wait(uint16_t ticks)
{
    (void)ticks;
    return con_getc();
}

int con_getc(void)
{
    if (test_eof)
        return -1;
    cbm_k_chkin(TEST_IN);
    uint8_t c = cbm_k_chrin();
    uint8_t st = cbm_k_readst();
    cbm_k_clrch();
    if (st & ~0x40) {   /* error: no byte */
        test_eof = true;
        return -1;
    }
    if (st & 0x40)      /* that was the last byte */
        test_eof = true;
    return c == '\r' ? '\n' : c;
}

bool con_keyp(void) { return !test_eof; }

void con_test_open(void)
{
    cbm_k_setnam("TEST.LG");
    cbm_k_setlfs(TEST_IN, 8, 2);
    if (cbm_k_open())
        test_eof = true;
    cbm_k_setnam("@:OUT.TXT,S,W");   /* only so the KERNAL sees the output */
    cbm_k_setlfs(TEST_OUT, 8, 3);
    cbm_k_open();
}

int con_readline(char *buf, uint16_t max)
{
    if (test_eof)
        return -1;
    uint16_t n = 0;
    bool got_line = false;
    int8_t back = -1;
    cbm_k_chkin(TEST_IN);
    for (;;) {
        uint8_t c = cbm_k_chrin();
        uint8_t st = cbm_k_readst();
        if (st & ~0x40) {             /* error: no byte */
            test_eof = true;
            break;
        }
        if (c == '\n' || c == '\r') {
            got_line = true;
        } else if (c == CON_KEY_UP || c == CON_KEY_DOWN) {
            n = con_recall(&back, c, buf, max, n);   /* history */
        } else if (n + 1 < max) {
            buf[n++] = (char)c;
        }
        if (st & 0x40) {              /* that was the last byte */
            test_eof = true;
            break;
        }
        if (got_line)
            break;
    }
    cbm_k_clrch();
    buf[n] = 0;
    if (test_eof && n == 0 && !got_line)
        return -1;
    return n;   /* not echoed, like the host build reading a file */
}

bool con_interactive(void) { return false; }

#else

/* ---- line editor ----------------------------------------------------- */

#define K_RETURN 0x0D
#define K_BACK   0x14
#define K_BS     0x08
#define K_LEFT   0x9D
#define K_RIGHT  0x1D
#define K_HOME   0x13
#define K_END    0x04
#define K_CTRL_A 0x01   /* start of line, as many command lines */
#define K_CTRL_E 0x05   /* end of line */
#define K_DEL    0x19   /* PS/2 Delete: the character under the cursor */
#define K_STOP   0x03

static uint8_t ex, ey;   /* screen position where the line starts */

/* screen cell of character i of the line; false if it has scrolled away */
/* The line editor's helpers, and con_readline itself, run only from
   the REPL's get_line (code bank 7, BANK_REPL), which LTO inlines
   con_readline into: they live in bank 7 too, out of low RAM (Step 9d:
   ~700 bytes of C stack room back). */
#define LINE_EDIT __attribute__((section(".bank7.text")))

LINE_EDIT static bool line_cell(uint16_t i, uint8_t *x, uint8_t *y)
{
    uint16_t off = ex + i;
    int16_t row = (int16_t)(ey + off / COLS);
    if (row < (int16_t)top || row >= ROWS)
        return false;
    *x = (uint8_t)(off % COLS);
    *y = (uint8_t)row;
    return true;
}

/* make room for a line of len characters (plus the cursor after it) */
LINE_EDIT static void fit_line(uint16_t len)
{
    while (ey + (ex + len) / COLS >= ROWS) {
        scroll();
        --ey;
    }
}

LINE_EDIT static void show_cursor(uint16_t pos, bool on)
{
    uint8_t x, y;
    if (!line_cell(pos, &x, &y))
        return;
    uint8_t attr = mode == SCREEN_TEXT || y >= top ? ATTR_TEXT : ATTR_CLEAR;
    vera_addr0(cell(x, y) + 1, VERA_INC_0);
    VERA.data0 = on ? (uint8_t)((attr << 4) | (attr >> 4)) : attr;
}

LINE_EDIT static void redraw(const char *buf, uint16_t from, uint16_t len)
{
    uint8_t x, y;
    for (uint16_t i = from; i <= len; ++i)
        if (line_cell(i, &x, &y))
            put_at(x, y, i < len ? (uint8_t)buf[i] : ' ');
}


LINE_EDIT int con_readline(char *buf, uint16_t max)
{
    if (mode == SCREEN_FULL)
        screen_set(SCREEN_SPLIT);
    ex = cx;
    ey = cy;
    uint16_t len = con_resume, pos = len;   /* a line WHEN interrupted: its text */
    con_resume = 0;
    int8_t back = -1;   /* Up/Down: which line of the history (con_recall) */
    fit_line(len);
    redraw(buf, 0, len);
    show_cursor(pos, true);
    for (;;) {
        uint8_t k;
        while (!(k = cbm_k_getin())) {
            x16_frame();   /* moving turtles' trails go on being drawn */
            if (con_wake && ev_any && when_poll(true)) {
                /* a WHEN handler fired: keep the text, start a new line
                   for the handler's output (repl.c runs it, then calls
                   again) */
                show_cursor(pos, false);
                uint16_t end = ex + len;
                cy = (uint8_t)(ey + end / COLS);
                cx = (uint8_t)(end % COLS);
                newline();
                con_resume = len;
                return CON_EVENT;
            }
        }
        show_cursor(pos, false);
        if (k == K_RETURN) {
            break;
        } else if (k == K_BACK || k == K_BS) {
            if (pos) {
                memmove(buf + pos - 1, buf + pos, len - pos);
                --pos;
                --len;
                redraw(buf, pos, len);
            }
        } else if (k == K_LEFT) {
            if (pos)
                --pos;
        } else if (k == K_RIGHT) {
            if (pos < len)
                ++pos;
        } else if (k == K_HOME || k == K_CTRL_A) {
            pos = 0;
        } else if (k == K_END || k == K_CTRL_E) {
            pos = len;
        } else if (k == K_DEL) {
            if (pos < len) {
                memmove(buf + pos, buf + pos + 1, len - pos - 1);
                --len;
                redraw(buf, pos, len);
            }
        } else if (k == CON_KEY_UP || k == CON_KEY_DOWN) {
            uint16_t old = len;
            len = con_recall(&back, k, buf, max, len);
            pos = len;
            fit_line(len);
            redraw(buf, 0, len);
            uint8_t x, y;
            for (uint16_t i = len + 1; i <= old; ++i)   /* the longer line's rest */
                if (line_cell(i, &x, &y))
                    put_at(x, y, ' ');
        } else if (k == K_STOP) {
            len = pos = 0;   /* abandon the line */
            break;
        } else if ((k >= 0x20 && k < 0x7F) || k >= 0xA0) {
            if (len + 1 < max) {
                memmove(buf + pos + 1, buf + pos, len - pos);
                buf[pos] = (char)k;
                ++len;
                fit_line(len);
                redraw(buf, pos, len);
                ++pos;
            }
        }
        show_cursor(pos, true);
    }
    /* leave the cursor on the line after the input */
    uint16_t end = ex + len;
    cy = (uint8_t)(ey + end / COLS);
    cx = (uint8_t)(end % COLS);
    newline();
    buf[len] = 0;
    return len;
}

bool con_interactive(void) { return true; }
#endif
