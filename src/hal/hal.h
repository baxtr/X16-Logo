/*
 * hal.h — Hardware Abstraction Layer for X16 Logo.
 *
 * Everything the portable interpreter core needs from the machine goes
 * through this interface. Two implementations exist:
 *   src/hal/x16/   real Commander X16 (VERA, PSG, YM2151, KERNAL, banked RAM)
 *   src/hal/host/  native macOS/Linux build for fast testing; also the
 *                  simplest example of a port
 *
 * Exactly one of HAL_X16 / HAL_HOST is defined by the Makefile. A new
 * port implements every function declared here (docs/PORTING.md lists
 * what else it must provide, chiefly the banked-RAM window).
 */
#ifndef HAL_H
#define HAL_H

#include <stdbool.h>
#include <stdint.h>

/* ---- lifecycle ------------------------------------------------------- */
void hal_init(void);
void hal_shutdown(void);

/* ---- console (ASCII; '\n' is newline) -------------------------------- */
void con_putc(char c);
void con_puts(const char *s);
void con_putu(uint16_t v);        /* unsigned decimal */
void con_puthex8(uint8_t v);
/* The next character of the input stream - the keyboard, or the test
   file in test builds, standard input on the host - not echoed; waits
   for one. Return is '\n'. -1 at end of input. */
int  con_getc(void);
int  con_poll(void);              /* non-blocking; returns -1 if no key   */
/* con_getc, but giving up after `ticks` 60ths of a second: CON_TIMEOUT
   if no key came. Builds that read their input from a file (the host,
   the X16 test build) just read the next character. */
#define CON_TIMEOUT (-2)
int  con_getc_wait(uint16_t ticks);
bool con_keyp(void);              /* would con_getc have a character now? */
/* Has the user asked to stop the running program (STOP key: Ctrl+C or
   Pause/Break on the X16; Ctrl+C on the host)? Clears the request and
   any keys typed. */
bool hal_stop_key(void);
/* Read one line of input (without the newline) into buf, NUL-terminated.
   Returns its length, or -1 at end of input. Up and Down bring back the
   lines typed before (con_recall), also in the test builds, which read
   these key codes from their input. */
int  con_readline(char *buf, uint16_t max);
#define CON_KEY_UP   0x91
#define CON_KEY_DOWN 0x11
/* Command-line history: the line `back` lines ago (0: the last) into
   buf, NUL-ended (max must be at least 256; lines are kept up to 255
   characters); its length, or -1 if there aren't that many. Provided by
   the core (core/history.c). */
int  con_history(uint8_t back, char *buf, uint16_t max);
/* The line editors' Up and Down keys (hal/con.c): move *back (-1: the
   line being typed) through the history and put that line in buf; Down
   past the newest leaves an empty line. Returns buf's new length (len if
   nothing changed). */
uint16_t con_recall(int8_t *back, uint8_t key, char *buf, uint16_t max, uint16_t len);
bool con_interactive(void);       /* show prompts? */

/* Screen layout (UCBLogo TEXTSCREEN / SPLITSCREEN / FULLSCREEN): text
   only, graphics with a few text lines at the bottom, or graphics only.
   The host build only records the mode. */
enum { SCREEN_TEXT, SCREEN_SPLIT, SCREEN_FULL };
void    screen_set(uint8_t mode);
uint8_t screen_get(void);

/* ---- files ------------------------------------------------------------
 * Text files, up to HAL_FILES open at once, each reading or writing.
 * Names are relative to the program's directory, e.g. "LOGOLIB/MAP.LG"
 * (X16: next to LOGO.PRG, at most HAL_NAME_MAX characters; host: under
 * $LOGO_FSROOT, default "lib"). Mode 'r' reads, 'w' writes (replacing
 * the file), 'a' adds to its end. */
#define HAL_FILES    6   /* Tim, 2026-12-11; X16: logical files 4-9 */
#define HAL_NAME_MAX 40
int8_t hal_fopen(const char *name, char mode);   /* handle, or -1        */
int    hal_freadline(int8_t h, char *buf, uint16_t max); /* like con_readline */
int    hal_fgetc(int8_t h);           /* next character, -1 at the end    */
bool   hal_feof(int8_t h);            /* nothing more to read             */
bool   hal_fputc(int8_t h, char c);   /* '\n' ends a line; false: error   */
void   hal_fclose(int8_t h);          /* ignores -1 and closed handles    */

/* Directory listings (DIR, FILES, DIRS), one at a time: hal_dir_open
   lists folder `path` ("" for the program's folder) with names matching
   `pattern` (* and ? wildcards, case ignored; "" for all), only folders
   if dirs_only, false if the folder can't be read; hal_dir_next gives
   one entry (name NUL-ended, at most max-1 characters; *is_dir true for
   a folder), false at the end; hal_dir_close ends it. In any order. */
bool hal_dir_open(const char *path, const char *pattern, bool dirs_only);
bool hal_dir_next(char *name, uint8_t max, bool *is_dir);
void hal_dir_close(void);

/* MORE: page the screen's output until the next prompt. After
   CON_MORE_ROWS rows (a newline, or CON_MORE_COLS characters, ends a
   row) the console prints "-- more --" and waits for a key (con_getc):
   Space, a page more; Return, a line more; STOP, Esc, Q or the end of
   the input: drop the rest and stop the program (con_more_stopped makes
   hal_stop_key say so once). Output to a file or the editor isn't
   paged. Shared by both platforms (hal/con.c): their con_putc asks
   con_more_pass first, their hal_stop_key con_more_stopped. */
#define CON_MORE_COLS 40
#define CON_MORE_ROWS 29   /* the text screen's 30 rows, less the prompt */
void con_more_start(void);
void con_more_end(void);    /* the REPL: at each prompt, after an error */
bool con_more_pass(char c); /* false: drop c */
bool con_more_stopped(void);

/* Console output to a file: while con_output is a handle, con_putc (and
   so PRINT, PO, ...) writes there instead of the screen; -1 is the
   screen. SAVE and SETWRITE use it. CON_TO_EDITOR sends it into the
   editor's text instead (EDIT, services/edbuf.c ed_putc). (hal/con.c) */
extern int8_t con_output;
#define CON_TO_EDITOR (-2)
/* con_putc's first step on every platform: true if c went to a file or
   the editor (con_output), false if it belongs on the screen */
bool con_redirected(char c);

/* ---- the editor's screen (EDIT, services/editor.c) ---------------------
 * A full screen of ED_COLS x ED_ROWS text cells, separate from the
 * console: ed_screen(true) shows it, ed_screen(false) brings back the
 * console and the graphics as they were. ed_row draws row y: n characters
 * of s, then blanks to the end of the row (reverse colours for the status
 * line); ed_cursor shows or hides the cursor at a cell. Keys come from
 * con_getc. X16: code bank 11 (call from there). Host: an in-memory
 * screen, ed_screen_text gives row y of it (tests). */
#define ED_COLS 80
#define ED_ROWS 60
void ed_screen(bool on);
void ed_row(uint8_t y, const char *s, uint8_t n, bool reverse);
void ed_cursor(uint8_t x, uint8_t y, bool on);

/* ---- timing ---------------------------------------------------------- */
#define HAL_TICKS_PER_SEC 60
void hal_wait_ticks(uint16_t ticks);  /* 1 tick = 1/60 s (one VSYNC) */

/* ---- banked RAM -------------------------------------------------------
 * The X16 exposes banked RAM through an 8 KB window at $A000-$BFFF.
 * Bank 0 is reserved for the KERNAL. Use MEM_WINDOW[0..BANK_SIZE-1]
 * after selecting a bank with mem_bank_set().
 */
#define BANK_SIZE 0x2000u
uint16_t mem_bank_count(void);    /* total banks, incl. bank 0 (64..256) */
/* Load the banked code image (LOGO.BNK) into banks first..first+n-1 and
   check each bank's signature. Always true on the host. */
bool     hal_load_code(uint8_t first, uint8_t n);
void     mem_bank_set(uint8_t bank);
uint8_t  mem_bank_get(void);

/* ZEROPAGE: place a variable in zero page on the X16 (hand-written
   assembly addresses it with 2-byte zero-page instructions) */
#if defined(HAL_X16)
#define ZEROPAGE __attribute__((section(".zp.bss")))
#else
#define ZEROPAGE
#endif

#if defined(HAL_X16)
#define MEM_WINDOW ((volatile uint8_t *)0xA000)
#else
extern uint8_t *hal_host_window;
#define MEM_WINDOW (hal_host_window)
#endif

/* ---- graphics (origin top-left) --------------------------------------
 * Drawing goes through a table of per-mode routines (PLAN §5), so other
 * modes (640x480 at 2 bpp, with dithering) can be added without touching
 * callers. Mode 0 is 320x240 with 256 colours; GFX_WIDTH / GFX_HEIGHT are
 * its size. Routines clip to the screen. */
#define GFX_WIDTH  320
#define GFX_HEIGHT 240
struct gfx_mode {
    uint16_t width, height;
    void    (*clear)(uint8_t color);
    void    (*plot)(int16_t x, int16_t y, uint8_t color);
    void    (*line)(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t color);
    uint8_t (*read)(int16_t x, int16_t y);    /* 0 off screen. X16: in code bank
                                                 13 (FILL), so call it from there */
};
extern const struct gfx_mode *gfx_mode;       /* current mode */
static inline uint16_t gfx_width(void) { return gfx_mode->width; }
static inline uint16_t gfx_height(void) { return gfx_mode->height; }
static inline void gfx_clear(uint8_t color) { gfx_mode->clear(color); }
static inline void gfx_plot(int16_t x, int16_t y, uint8_t color) { gfx_mode->plot(x, y, color); }
static inline void gfx_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t color)
{
    gfx_mode->line(x0, y0, x1, y1, color);
}
static inline uint8_t gfx_read(int16_t x, int16_t y) { return gfx_mode->read(x, y); }
/* a horizontal run of pixels x0..x1 (inclusive) on row y, clipped: FILL
   and LABEL (prims/fill.c). X16: in code bank 13 with them (VERA's
   auto-increment), so call it from there. */
void gfx_span(int16_t x0, int16_t x1, int16_t y, uint8_t color);
/* FILL's row scan: from x towards end (either way, end included), how
   many pixels come before the first one that is colour (want true) or
   isn't (want false); all of them (|end - x| + 1) if none. A count, so
   it means the same whichever way it goes, even when x == end. x, end
   and y must be on the screen. X16: bank 13, one VRAM address set then
   the data port read with auto-increment or -decrement, far faster than
   gfx_read for each pixel. */
uint16_t gfx_scan(int16_t x, int16_t end, int16_t y, uint8_t color, bool want);
/* The mouse (MOUSEPOS BUTTONP BUTTON CLICKPOS: prims/input.c). The first
   call turns it on; until then nothing is shown. x, y: the pointer's
   pixel on the graphics screen (0..width-1, 0..height-1); buttons: held
   now (bit 0 left, 1 right, 2 middle); click: the button of the last
   press (1 left, 2 right, 3 middle; 0 none), taken (set back to 0) if
   take_click; cx, cy: where that press was (where the pointer started,
   before any). Presses are noticed between calls, however far apart.
   X16: the KERNAL's pointer (sprite 0, image at VRAM $13000), sampled
   60 times a second by our interrupt (sndirq.s); code bank 13.
   Host: a mouse that doesn't move, from LOGO_MOUSE="x y buttons"
   (default the centre, as the X16's pointer starts; buttons also make
   one click there). */
struct hal_mouse {
    int16_t x, y;
    uint8_t buttons, click;
    int16_t cx, cy;
};
void mouse_get(struct hal_mouse *m, bool take_click);

/* Joystick n (JOYSTICK: prims/input.c): 0 is the keyboard (the X16
   KERNAL's mapping), 1-4 SNES-style controllers. False if none is
   connected; else *held has a bit set for each button held:
   bit 0 right, 1 left, 2 down, 3 up, 4 start, 5 select, 6 Y, 7 B,
   8 R, 9 L, 10 X, 11 A (the KERNAL's order, made active-high).
   X16: the KERNAL's JOYSTICK_GET (its interrupt reads the controllers);
   code bank 13. Host: LOGO_JOY="n held" for one connected joystick. */
bool joy_get(uint8_t n, uint16_t *held);

/* Adler-style checksum of every pixel in row order (s1 = sum of pixels,
   s2 = sum of the running s1, both mod 2^16; result s2 << 16 | s1).
   0 for a blank (all colour 0) screen. Used by the tests. */
uint32_t gfx_checksum(void);

/* ---- turtle sprites -------------------------------------------------- */
/* Turtle n (1..SPR_TURTLES) is hardware sprite n; sprite 0 is the
   mouse pointer. The HAL keeps no state per sprite: spr_set gives all
   of it each time. */
#define SPR_TURTLES 32
/* sprite n centred on screen pixel (x, y), showing image k: the turtle
   at heading 10*k (k < SPR_HEADINGS), the triangle at heading 20*(k -
   SPR_IMG_TRIANGLE), or shape k - SPR_IMG_SHAPE + 1. Before
   spr_load_images every turtle or triangle image is a plain arrow. */
#define SPR_HEADINGS     36
#define SPR_TRI_HEADINGS 18
#define SPR_IMG_TRIANGLE 36
#define SPR_IMG_SHAPE    64
#define SPR_SHAPES       32   /* PUTSH shapes 1..32, 16x16, 8 bpp */
void spr_set(uint8_t n, int16_t x, int16_t y, uint8_t k, bool visible);
/* Copy the turtle's 36 images then the triangle's 18 (4 bpp, 128 bytes
   each; tools/make_sprites.py) from a banked-RAM data bank into VRAM
   and use them from then on. Restores the RAM bank. (Shapes are made
   blank by the caller: turtles_init, with spr_shape_put_row.) */
void spr_load_images(uint8_t bank);
/* row r (0..15) of shape s (1..SPR_SHAPES): 16 colours, 0 transparent */
void spr_shape_put_row(uint8_t s, uint8_t r, const uint8_t *px);
void spr_shape_get_row(uint8_t s, uint8_t r, uint8_t *px);

/* ---- sound (VERA PSG) ------------------------------------------------ */
#define SND_VOICES 16
#define SND_MAX_HZ 24411   /* the largest that gives a 16-bit PSG frequency */
/* PSG frequency word = Hz * 2^17 / 48828.125 = Hz * 2.68435, taken as
   Hz * 2749 / 1024 (0.008% sharp); the host uses it for the checksum */
#define SND_FREQ_WORD(hz) ((uint16_t)(((uint32_t)(hz) * 2749u) >> 10))
/* X16: snd_tone, snd_off and the snd_bg_* / snd_quiet calls below are
   in code bank 11 (BANK_SOUND): call them from there or through FARV */
void snd_tone(uint8_t voice, uint16_t hz, uint8_t volume /*0-63*/);
void snd_off(uint8_t voice);
/* Test builds: a running checksum of every PSG register write (on the
   X16 read back from VRAM), printed as "sound XXXXXXXX" after a run so
   golden tests check sound on both builds; 0 if nothing was played. */
uint32_t snd_checksum(void);

/* The background queue (BGTONE): notes played one after another on
   voice SND_BG_VOICE by the 60 Hz interrupt while the program runs on.
   snd_bg_add queues hz (0: a rest) for ticks (>= 1) 60ths, false if
   the queue is full; snd_bg_busy is true until the last note has ended;
   snd_quiet empties the queue and silences the voice. On the host the
   queue plays only while hal_wait_ticks waits, one tick at a time. */
#define SND_BG_VOICE 1
#define SND_VOLUME   63    /* PSG volume used by TONE and BGTONE (0-63) */
bool snd_bg_add(uint16_t hz, uint16_t ticks);
bool snd_bg_busy(void);
void snd_quiet(void);

/* ---- sound (YM2151 FM) ----------------------------------------------
 * X16: through the ROM's audio bank (src/hal/x16/fm.s). fm_text is the
 * buffer for PLAY's notes (X16 BASIC FMPLAY notation): FM_TEXT_MAX
 * characters, with room for 256 more bytes past any length up to that
 * (a word's text and its NUL, see obj_text). fm_play plays len of them
 * on FM_CHANNEL and returns when they have played or the STOP key was
 * pressed; fm_patch_load loads ROM instrument 0..FM_PATCHES-1 into it;
 * fm_stop releases its note. A port without FM can make these do
 * nothing. Host: logged (LOGO_TRACE_SND). */
#define FM_CHANNEL   0
#define FM_TEXT_MAX  255
#define FM_PATCHES   163
char *fm_text(void);
void fm_play(uint8_t len);
void fm_patch_load(uint8_t patch);
void fm_stop(void);

/* ---- platform info --------------------------------------------------- */
const char *hal_platform_name(void);
/* VERA firmware version, or 0.0.0 on host; returns true if FX available */
bool hal_vera_version(uint8_t *major, uint8_t *minor, uint8_t *patch);

#endif /* HAL_H */
