/*
 * editor.c — the full-screen text editor behind EDIT. Code bank
 * BANK_SOUND (11), with the X16 editor screen (hal/x16/edscreen.c).
 *
 * The text is a gap buffer (edbuf.c); the cursor is always at the gap,
 * so typing and deleting cost nothing and moving the cursor moves the
 * characters it passes. The screen shows ED_ROWS - 1 lines of text from
 * `top`, scrolled sideways by `left` columns when the cursor's line is
 * long, and a status line at the bottom.
 *
 * Keys (X16 codes; the test builds read the same bytes from the input):
 *   printable    insert         Return     new line
 *   Backspace    delete left    Del        delete right
 *   arrows       move           Home/End   start/end of the line
 *                               (also Ctrl+A/Ctrl+E: not every keyboard
 *                               has Home and End, Tim)
 *   PgUp/PgDn    a screen up/down           Tab   spaces to a multiple of 4
 *   F4           cut the cursor's line into the clipboard; again at
 *                once: add the next line too (several lines at a time)
 *   F6           copy the line and go down one; again at once: add
 *                the next line too
 *   F8           paste the clipboard's lines above the cursor's line
 *                (whole lines, nano-style; a selection with Shift may
 *                come later, Tim 2026-12-11)
 *   F2           save: keep the changes and leave
 *   F10, Esc,    quit: throw the changes away and leave (Esc as in DOS
 *   STOP         programs; also the end of the input)
 *   F1 F3 F5 F7  help, find, load, format: not yet (Tim, 2026-12-11), so
 *                the status line says so until the next key; the other
 *                function keys say they have no use yet
 *
 * A message on the status line (a function key's, or a mistake found
 * reading the text back) goes after MSG_TICKS (3 seconds), and
 * the key list comes back (Tim).
 *
 * Only what changed is drawn again: the cursor's line after typing in
 * it, the whole screen after anything that moves lines or the view.
 */
#if defined(HAL_X16)
#pragma clang section text = ".bank11.text" rodata = ".bank11.rodata"
#endif

#include "core/bank.h"
#include "hal/hal.h"
#include "services/edbuf.h"
#include "services/editor.h"

#define TEXT_ROWS (ED_ROWS - 1)   /* the last row is the status line */
#define MSG_TICKS (3 * HAL_TICKS_PER_SEC)   /* how long a message stays */

#define K_STOP   0x03
#define K_CTRL_A 0x01   /* start of line, for keyboards without Home */
#define K_CTRL_E 0x05   /* end of line, for keyboards without End */
#define K_END    0x04
#define K_PGDN   0x02
#define K_PGUP   0x82
#define K_TAB    0x09
#define K_RETURN 0x0D
#define K_DOWN   0x11
#define K_UP     0x91
#define K_HOME   0x13
#define K_BACK   0x14
#define K_BS     0x08
#define K_DEL    0x19
#define K_ESC    0x1B
#define K_RIGHT  0x1D
#define K_LEFT   0x9D
#define K_F1     0x85
#define K_F2     0x89
#define K_F3     0x86
#define K_F4     0x8A
#define K_F5     0x87
#define K_F6     0x8B
#define K_F7     0x88
#define K_F8     0x8C
#define K_F9     0x10
#define K_F10    0x15
#define K_F11    0x16
#define K_F12    0x17

/* The status line's texts. Named arrays, not string literals: the
   compiler puts literals in resident memory whatever this file's
   section pragma says, while named constants follow it into bank 11. */
static const char st_keys[] =
    " F2 Save  F10 Quit  F4 Cut  F6 Copy  F8 Paste  F1 Help  F3 Find  F5 Load  F7 Fmt";
static const char st_clipfull[] = " The clipboard is full (4 KB)";
static const char st_noroom[] = " No room to paste";
static const char st_f1[] = " F1 Help: not implemented yet";
static const char st_f3[] = " F3 Find: not implemented yet";
static const char st_f5[] = " F5 Load: not implemented yet";
static const char st_f7[] = " F7 Format: not implemented yet";
static const char st_nouse[] = " That function key has no use yet";
static const char empty[] = "";

static uint16_t top;        /* text position of the first line shown */
static uint16_t left;       /* first column shown */
static uint16_t goal;       /* column to keep when moving up and down */
static uint8_t cur_row;     /* screen row of the cursor's line */

/* character p of the text (p < length) */
static uint8_t ch(uint16_t p) { return eb_get(p < ed_gs ? p : (uint16_t)(p + ed_ge - ed_gs)); }
static uint16_t length(void) { return (uint16_t)(ed_gs + ED_SIZE - ed_ge); }

/* move the cursor one character */
static void back1(void) { eb_set(--ed_ge, eb_get(--ed_gs)); }
static void fwd1(void) { eb_set(ed_gs++, eb_get(ed_ge++)); }

static void move_to(uint16_t p)
{
    while (ed_gs > p)
        back1();
    while (ed_gs < p && ed_ge < ED_SIZE)
        fwd1();
}

static uint16_t line_start(uint16_t p)
{
    while (p > 0 && ch(p - 1) != '\n')
        --p;
    return p;
}

static uint16_t line_end(uint16_t p)
{
    uint16_t n = length();
    while (p < n && ch(p) != '\n')
        ++p;
    return p;
}

/* draw the line starting at p on screen row y; the position after it
   (past its newline) */
static uint16_t draw_line(uint8_t y, uint16_t p)
{
    char row[ED_COLS];
    uint16_t n = length(), col = 0;
    uint8_t k = 0;
    for (; p < n && ch(p) != '\n'; ++p, ++col)
        if (col >= left && k < ED_COLS)
            row[k++] = (char)ch(p);
    ed_row(y, row, k, false);
    return p < n ? (uint16_t)(p + 1) : (uint16_t)(n + 1);
}

static void draw_all(void)
{
    uint16_t p = top, n = length();
    for (uint8_t y = 0; y < TEXT_ROWS; ++y)
        p = p <= n ? draw_line(y, p) : (ed_row(y, empty, 0, false), p);
}

/* the status line: a message, else the keys and the cursor's line */
static void draw_status(const char *msg)
{
    char s[ED_COLS];
    uint8_t k = 0;
    const char *t = msg ? msg : st_keys;
    while (*t && k < ED_COLS)
        s[k++] = *t++;
    ed_row(TEXT_ROWS, s, k, true);
}

/* The function keys: 0 if k isn't one; else its message for the status
   line (the saving and quitting keys are handled before this). */
static const char *fkey_message(int k)
{
    switch (k) {
    case K_F1: return st_f1;
    case K_F3: return st_f3;
    case K_F5: return st_f5;
    case K_F7: return st_f7;
    case K_F9:
    case K_F11:
    case K_F12: return st_nouse;
    }
    return 0;
}

/* ---- the clipboard (edbuf.h ED_CLIP): whole lines --------------------- */

static uint16_t clip_len;     /* bytes in the clipboard */
static bool clip_adding;      /* the last key cut or copied: add to it */

/* the cursor's line, with its newline (one added if it is the last line
   and has none), to the clipboard; false if it is full */
static bool clip_line(void)
{
    uint16_t ls = line_start(ed_gs), le = line_end(ls), n = length();
    if (!clip_adding)
        clip_len = 0;
    if (clip_len + (le - ls) + 1 > ED_CLIP_SIZE)
        return false;
    for (uint16_t p = ls; p < le; ++p)
        eb_set((uint16_t)(ED_CLIP + clip_len++), ch(p));
    eb_set((uint16_t)(ED_CLIP + clip_len++), '\n');
    (void)n;
    return true;
}

/* F4: cut the line (and its newline) */
static const char *cut_line(void)
{
    uint16_t ls = line_start(ed_gs), le = line_end(ls);
    if (ls == length())
        return 0;   /* past the last line: nothing to cut */
    if (!clip_line())
        return st_clipfull;
    move_to(ls);
    ed_ge = (uint16_t)(ed_ge + (le - ls) + (le < length() ? 1 : 0));
    if (ed_ge > ED_SIZE)
        ed_ge = ED_SIZE;
    return 0;
}

/* F6: copy the line, then go down one */
static const char *copy_line(void)
{
    if (line_start(ed_gs) == length())
        return 0;
    if (!clip_line())
        return st_clipfull;
    uint16_t le = line_end(ed_gs);
    move_to(le < length() ? (uint16_t)(le + 1) : le);
    return 0;
}

/* F8: the clipboard's lines above the cursor's line */
static const char *paste_lines(void)
{
    if (ed_ge - ed_gs <= clip_len)
        return st_noroom;
    uint16_t at = line_start(ed_gs), back = (uint16_t)(ed_gs - at);
    move_to(at);
    for (uint16_t i = 0; i < clip_len; ++i)
        eb_set(ed_gs++, eb_get((uint16_t)(ED_CLIP + i)));
    move_to((uint16_t)(ed_gs + back));   /* back where the cursor was */
    return 0;
}

/* keep the cursor on screen: scroll up or down a line at a time, or a
   screen at a time if it went far; sideways when its column is out of
   view. true if everything must be drawn again. */
static bool place(void)
{
    uint16_t ls = line_start(ed_gs), col = (uint16_t)(ed_gs - ls);
    bool all = false;
    if (ls < top) {
        top = ls;
        all = true;
    }
    /* count rows from top to the cursor's line */
    uint8_t y = 0;
    for (uint16_t p = top; p < ls; ++p)
        if (ch(p) == '\n' && ++y >= TEXT_ROWS) {
            /* below the screen: bring the line to the bottom row */
            uint16_t t = ls;
            for (uint8_t i = 0; i < TEXT_ROWS - 1 && t > 0; ++i)
                t = line_start(t - 1);
            top = t;
            y = TEXT_ROWS - 1;
            all = true;
            break;
        }
    cur_row = y;
    if (col < left) {
        left = col;
        all = true;
    } else if (col >= left + ED_COLS) {
        left = (uint16_t)(col - ED_COLS + 1);
        all = true;
    }
    return all;
}

/* move to column `goal` of the line starting at ls (or its end) */
static void to_column(uint16_t ls)
{
    uint16_t le = line_end(ls);
    move_to((uint16_t)(ls + goal < le ? ls + goal : le));
}

static void up_lines(uint8_t n)
{
    uint16_t ls = line_start(ed_gs);
    while (n-- && ls > 0)
        ls = line_start(ls - 1);
    to_column(ls);
}

static void down_lines(uint8_t n)
{
    uint16_t ls = line_start(ed_gs), len = length();
    while (n--) {
        uint16_t le = line_end(ls);
        if (le >= len)
            break;
        ls = (uint16_t)(le + 1);
    }
    to_column(ls);
}

BANKED_ENTRY bool ed_run(const char *msg)
{
    ed_screen(true);
    top = left = 0;
    place();
    draw_all();
    draw_status(msg);
    bool accepted = true, flash = false;
    for (;;) {
        ed_cursor((uint8_t)(ed_gs - line_start(ed_gs) - left), cur_row, true);
        int k = msg || flash ? con_getc_wait(MSG_TICKS) : con_getc();
        ed_cursor((uint8_t)(ed_gs - line_start(ed_gs) - left), cur_row, false);
        if (k == CON_TIMEOUT) {   /* the message has been up long enough */
            msg = 0;
            flash = false;
            draw_status(0);
            continue;
        }
        bool keep_goal = false, all = false;
        if (flash) {   /* a function key's message lasts one key */
            flash = false;
            msg = 0;
            draw_status(0);
        }
        if (k == K_F2)
            break;   /* save */
        if (k < 0 || k == K_ESC || k == K_F10 || k == K_STOP) {
            accepted = false;   /* quit */
            break;
        }
        const char *fk = fkey_message(k);
        if (fk) {   /* until the next key */
            draw_status(fk);
            flash = true;
            continue;
        }
        bool adding = false;   /* this key cut or copied */
        switch (k) {
        case K_F4:
        case K_F6:
        case K_F8: {
            const char *m = k == K_F4 ? cut_line() : k == K_F6 ? copy_line() : paste_lines();
            adding = k != K_F8;
            all = true;
            if (m) {
                draw_status(m);
                flash = true;
                adding = false;
            }
            break;
        }
        case K_LEFT:
            if (ed_gs > 0)
                back1();
            break;
        case K_RIGHT:
            if (ed_ge < ED_SIZE)
                fwd1();
            break;
        case K_UP:
            up_lines(1);
            keep_goal = true;
            break;
        case K_DOWN:
            down_lines(1);
            keep_goal = true;
            break;
        case K_PGUP:
            up_lines(TEXT_ROWS - 1);
            keep_goal = true;
            break;
        case K_PGDN:
            down_lines(TEXT_ROWS - 1);
            keep_goal = true;
            break;
        case K_HOME:
        case K_CTRL_A:
            move_to(line_start(ed_gs));
            break;
        case K_END:
        case K_CTRL_E:
            move_to(line_end(ed_gs));
            break;
        case K_BACK:
        case K_BS:
            if (ed_gs > 0) {
                all = ch(ed_gs - 1) == '\n';   /* joins two lines */
                --ed_gs;
            }
            break;
        case K_DEL:
            if (ed_ge < ED_SIZE) {
                all = eb_get(ed_ge) == '\n';
                ++ed_ge;
            }
            break;
        case K_RETURN:
        case '\n':   /* Return as the test builds' input gives it */
            if (ed_gs < ed_ge) {
                eb_set(ed_gs++, '\n');
                all = true;
            }
            break;
        case K_TAB:
            do {
                if (ed_gs < ed_ge)
                    eb_set(ed_gs++, ' ');
            } while ((ed_gs - line_start(ed_gs)) % 4 && ed_gs < ed_ge);
            break;
        default:
            if (((k >= 0x20 && k < 0x7F) || k >= 0xA0) && ed_gs < ed_ge)
                eb_set(ed_gs++, (uint8_t)k);
            break;
        }
        clip_adding = adding;
        if (!keep_goal)
            goal = (uint16_t)(ed_gs - line_start(ed_gs));
        if (place() || all) {
            draw_all();
        } else {
            draw_line(cur_row, line_start(ed_gs));
        }
        if (msg && !flash && k != K_UP && k != K_DOWN) {   /* the message goes */
            msg = 0;                              /* once you edit    */
            draw_status(0);
        }
    }
    ed_screen(false);
    return accepted;
}

/* ---- reading the text back (repl.c, through far.c) --------------------
   One line at a time from the start, as a file is read. */
static uint16_t rpos;

BANKED_ENTRY void ed_rewind(void) { rpos = 0; }

BANKED_ENTRY int ed_readline(char *buf, uint16_t max)
{
    uint16_t n = length(), k = 0;
    if (rpos >= n)
        return -1;
    while (rpos < n) {
        uint8_t c = ch(rpos++);
        if (c == '\n')
            break;
        if (k + 1 < max)
            buf[k++] = (char)c;
    }
    buf[k] = 0;
    return k;
}

/* the cursor to the start of the text (after EDIT has filled it) */
BANKED_ENTRY void ed_start(void)
{
    move_to(0);
    goal = 0;
    clip_len = 0;   /* the bank may have been used since the last EDIT */
    clip_adding = false;
}

/* room for more text: false when the buffer is (nearly) full */
BANKED_ENTRY bool ed_room(void) { return ed_ge - ed_gs > 256; }
