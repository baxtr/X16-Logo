/* hal_host.c — native build of the HAL for fast testing on macOS/Linux.
 *
 * Console  -> stdin/stdout
 * Graphics -> in-memory 320x240 framebuffer, written as a PPM image on
 *             shutdown if the LOGO_SCREEN environment variable names a file
 * Sound    -> logged to stdout as "[snd ...]" lines when LOGO_TRACE_SND is set
 * Banks    -> simulated; LOGO_BANKS sets the count (default 256 = 2 MB)
 */
#include <signal.h>
#include <dirent.h>
#include <fnmatch.h>
#include <stdio.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "hal/hal.h"
#include "hal/hires.h"
#include "core/bank.h"
#include "services/motion.h"

static uint8_t *banks;
static uint16_t bank_count = 256;
static uint8_t cur_bank;
uint8_t *hal_host_window;

/* stand-ins for VERA's VRAM bitmap and palette (hal/hires_io.h): the
   bitmap is GFX_BYTES in either mode, laid out as on the X16, so the
   screen checksums are the X16's */
uint8_t hal_host_vram[GFX_BYTES];
uint32_t hal_host_vr;
int8_t hal_host_vr_step;
#define fb(x, y) hal_host_vram[(uint32_t)(y) * GFX_WIDTH + (uint32_t)(x)]   /* lo-res */
/* VERA's default palette, 12-bit 0xRGB (from the x16-emulator's
   src/video.c, 2-clause BSD: docs/THIRD_PARTY.md); dithering in
   GFX_HIRES and the LOGO_SCREEN picture use it */
uint16_t hal_host_pal[256] = {
    0x000, 0xFFF, 0x800, 0xAFE, 0xC4C, 0x0C5, 0x00A, 0xEE7,
    0xD85, 0x640, 0xF77, 0x333, 0x777, 0xAF6, 0x08F, 0xBBB,
    0x000, 0x111, 0x222, 0x333, 0x444, 0x555, 0x666, 0x777,
    0x888, 0x999, 0xAAA, 0xBBB, 0xCCC, 0xDDD, 0xEEE, 0xFFF,
    0x211, 0x433, 0x644, 0x866, 0xA88, 0xC99, 0xFBB, 0x211,
    0x422, 0x633, 0x844, 0xA55, 0xC66, 0xF77, 0x200, 0x411,
    0x611, 0x822, 0xA22, 0xC33, 0xF33, 0x200, 0x400, 0x600,
    0x800, 0xA00, 0xC00, 0xF00, 0x221, 0x443, 0x664, 0x886,
    0xAA8, 0xCC9, 0xFEB, 0x211, 0x432, 0x653, 0x874, 0xA95,
    0xCB6, 0xFD7, 0x210, 0x431, 0x651, 0x862, 0xA82, 0xCA3,
    0xFC3, 0x210, 0x430, 0x640, 0x860, 0xA80, 0xC90, 0xFB0,
    0x121, 0x343, 0x564, 0x786, 0x9A8, 0xBC9, 0xDFB, 0x121,
    0x342, 0x463, 0x684, 0x8A5, 0x9C6, 0xBF7, 0x120, 0x241,
    0x461, 0x582, 0x6A2, 0x8C3, 0x9F3, 0x120, 0x240, 0x360,
    0x480, 0x5A0, 0x6C0, 0x7F0, 0x121, 0x343, 0x465, 0x686,
    0x8A8, 0x9CA, 0xBFC, 0x121, 0x242, 0x364, 0x485, 0x5A6,
    0x6C8, 0x7F9, 0x020, 0x141, 0x162, 0x283, 0x2A4, 0x3C5,
    0x3F6, 0x020, 0x041, 0x061, 0x082, 0x0A2, 0x0C3, 0x0F3,
    0x122, 0x344, 0x466, 0x688, 0x8AA, 0x9CC, 0xBFF, 0x122,
    0x244, 0x366, 0x488, 0x5AA, 0x6CC, 0x7FF, 0x022, 0x144,
    0x166, 0x288, 0x2AA, 0x3CC, 0x3FF, 0x022, 0x044, 0x066,
    0x088, 0x0AA, 0x0CC, 0x0FF, 0x112, 0x334, 0x456, 0x668,
    0x88A, 0x9AC, 0xBCF, 0x112, 0x224, 0x346, 0x458, 0x56A,
    0x68C, 0x79F, 0x002, 0x114, 0x126, 0x238, 0x24A, 0x35C,
    0x36F, 0x002, 0x014, 0x016, 0x028, 0x02A, 0x03C, 0x03F,
    0x112, 0x334, 0x546, 0x768, 0x98A, 0xB9C, 0xDBF, 0x112,
    0x324, 0x436, 0x648, 0x85A, 0x96C, 0xB7F, 0x102, 0x214,
    0x416, 0x528, 0x62A, 0x83C, 0x93F, 0x102, 0x204, 0x306,
    0x408, 0x50A, 0x60C, 0x70F, 0x212, 0x434, 0x646, 0x868,
    0xA8A, 0xC9C, 0xFBE, 0x211, 0x423, 0x635, 0x847, 0xA59,
    0xC6B, 0xF7D, 0x201, 0x413, 0x615, 0x826, 0xA28, 0xC3A,
    0xF3C, 0x201, 0x403, 0x604, 0x806, 0xA08, 0xC09, 0xF0B,
};
/* turtle sprites 1..SPR_TURTLES, for the PPM's markers */
static struct { bool visible; int16_t x, y; } spr[SPR_TURTLES + 1];
static bool trace_snd;

/* Ctrl+C (SIGINT) asks the running program to stop, as the STOP key
   does on the X16 (hal_stop_key) */
static volatile sig_atomic_t stop_requested;
static void on_sigint(int sig)
{
    (void)sig;
    stop_requested = 1;
}

bool hal_stop_key(void)
{
    if (con_more_stopped())   /* STOP at MORE's pause */
        return true;
    if (!stop_requested)
        return false;
    stop_requested = 0;
    return true;
}

void hal_init(void)
{
    signal(SIGINT, on_sigint);
    const char *nb = getenv("LOGO_BANKS");
    if (nb) {
        long n = strtol(nb, NULL, 10);
        if (n >= 2 && n <= 256)
            bank_count = (uint16_t)n;
    }
    banks = calloc(bank_count, BANK_SIZE);
    if (!banks) {
        fprintf(stderr, "out of memory\n");
        exit(2);
    }
    mem_bank_set(0);
    trace_snd = getenv("LOGO_TRACE_SND") != NULL;
    gfx_clear(0);
}


static void write_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) {
        perror(path);
        return;
    }
    int w = gfx_width(), h = gfx_height();
    bool hires = gfx_mode_get() == GFX_HIRES;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t c = hires ? (uint8_t)(240 + ((hal_host_vram[y * 160 + x / 4] >> (2 * (3 - (x & 3)))) & 3))
                              : fb(x, y);
            for (int n = 1; n <= SPR_TURTLES; ++n)
                if (spr[n].visible && x >= spr[n].x - 8 && x < spr[n].x + 8 &&
                    y >= spr[n].y - 8 && y < spr[n].y + 8 &&
                    (x == spr[n].x || y == spr[n].y))
                    c = 5; /* crude turtle marker: green cross */
            uint16_t v = hal_host_pal[c];   /* 4 bits each: 0xF -> 0xFF */
            uint8_t rgb[3] = {(uint8_t)((v >> 8 & 15) * 17), (uint8_t)((v >> 4 & 15) * 17),
                              (uint8_t)((v & 15) * 17)};
            fwrite(rgb, 1, 3, f);
        }
    fclose(f);
}

void hal_shutdown(void)
{
    const char *path = getenv("LOGO_SCREEN");
    if (path)
        write_ppm(path);
    free(banks);
    banks = NULL;
    fflush(stdout);
}

/* ---- console --------------------------------------------------------- */
static void cursor_step(char c);   /* the text window, below */
static void text_resize(void);
void con_putc(char c)
{
    if (!con_redirected(c) && con_more_pass(c)) {   /* not a file; MORE */
        putchar(c);
        cursor_step(c);
    }
}

int con_getc(void)
{
    fflush(stdout);
    int c = getchar();
    return c == EOF ? -1 : c;
}

int con_poll(void) { return -1; }   /* no async keyboard on host */

/* standard input is a file or a pipe: its next character, no waiting */
int con_getc_wait(uint16_t ticks)
{
    (void)ticks;
    return con_getc();
}

/* standard input is a file or a pipe: a character is "waiting" unless
   it has ended (UCBLogo's KEYP reading a file) */
bool con_keyp(void)
{
    int c = getchar();
    if (c == EOF)
        return false;
    ungetc(c, stdin);
    return true;
}

void con_cell(uint8_t x, uint8_t y, uint8_t ch, uint8_t attr)
{
    (void)x, (void)y, (void)ch, (void)attr;   /* tiles: the host has no text layer */
}
void con_glyph(uint8_t c, const uint8_t rows[8]) { (void)c, (void)rows; }

uint16_t con_resume;   /* (the host's prompt never returns CON_EVENT) */
uint8_t con_wake;

int con_readline(char *buf, uint16_t max)
{
    fflush(stdout);
    uint16_t n = 0;
    int c;
    int8_t back = -1;   /* Up/Down in the input: history (con_recall) */
    while ((c = getchar()) != EOF && c != '\n')
        if (c == CON_KEY_UP || c == CON_KEY_DOWN)
            n = con_recall(&back, (uint8_t)c, buf, max, n);
        else if (c != '\r' && n + 1 < max)
            buf[n++] = (char)c;
    buf[n] = 0;
    if (c == EOF && n == 0)
        return -1;
    return n;
}

bool con_interactive(void) { return isatty(0); }

/* ---- files ----------------------------------------------------------- */

static FILE *files[HAL_FILES];

int8_t hal_fopen(const char *name, char mode)
{
    int8_t h = 0;
    while (h < HAL_FILES && files[h])
        ++h;
    if (h == HAL_FILES)
        return -1;
    const char *root = getenv("LOGO_FSROOT");
    char path[512];
    snprintf(path, sizeof path, "%s/%s", root ? root : "lib", name);
    files[h] = fopen(path, mode == 'w' ? "w" : mode == 'a' ? "a" : "r");
    return files[h] ? h : -1;
}

int hal_freadline(int8_t h, char *buf, uint16_t max)
{
    uint16_t n = 0;
    int c;
    while ((c = fgetc(files[h])) != EOF && c != '\n')
        if (c != '\r' && n + 1 < max)
            buf[n++] = (char)c;
    buf[n] = 0;
    if (c == EOF && n == 0)
        return -1;
    return n;
}

int hal_fgetc(int8_t h)
{
    int c = fgetc(files[h]);
    return c == EOF ? -1 : c == '\r' ? '\n' : c;
}

bool hal_feof(int8_t h)
{
    int c = fgetc(files[h]);
    if (c == EOF)
        return true;
    ungetc(c, files[h]);
    return false;
}

/* directory listings: opendir under $LOGO_FSROOT, names matched with
   fnmatch, case ignored (FAT and CMDR-DOS ignore case); dot files left
   out */
static DIR *dir;
static char dir_path[512], dir_pattern[64];
static bool dir_only;

bool hal_dir_open(const char *path, const char *pattern, bool dirs_only)
{
    const char *root = getenv("LOGO_FSROOT");
    snprintf(dir_path, sizeof dir_path, "%s/%s", root ? root : "lib", path);
    snprintf(dir_pattern, sizeof dir_pattern, "%s", *pattern ? pattern : "*");
    dir_only = dirs_only;
    dir = opendir(dir_path);
    return dir != NULL;
}

bool hal_dir_next(char *name, uint8_t max, bool *is_dir)
{
    struct dirent *e;
    while (dir && (e = readdir(dir)) != NULL) {
        if (e->d_name[0] == '.' || fnmatch(dir_pattern, e->d_name, FNM_CASEFOLD) != 0)
            continue;
        char full[1024];
        struct stat st;
        snprintf(full, sizeof full, "%s/%s", dir_path, e->d_name);
        bool d = stat(full, &st) == 0 && S_ISDIR(st.st_mode);
        if (dir_only && !d)
            continue;
        snprintf(name, max, "%s", e->d_name);
        *is_dir = d;
        return true;
    }
    return false;
}

void hal_dir_close(void)
{
    if (dir)
        closedir(dir);
    dir = NULL;
}

bool hal_fputc(int8_t h, char c) { return fputc(c, files[h]) != EOF; }

void hal_fclose(int8_t h)
{
    if (h < 0 || h >= HAL_FILES || !files[h])
        return;
    fclose(files[h]);
    files[h] = NULL;
}

/* ---- timing ---------------------------------------------------------- */
/* tests run at full speed: no real waiting, but the background sound
   queue advances by the ticks waited (snd_bg_tick) */
static char fm_buf[FM_TEXT_MAX + 256];
char *fm_text(void) { return fm_buf; }

void fm_play(uint8_t len)
{
    if (trace_snd)
        printf("[fm play \"%.*s\"]\n", len, fm_buf);
}

void fm_patch_load(uint8_t patch)
{
    if (trace_snd)
        printf("[fm patch %u]\n", patch);
}

void fm_stop(void)
{
    if (trace_snd)
        printf("[fm release]\n");
}

static void snd_bg_tick(void);
static uint32_t host_ticks;   /* the ticks WAIT has waited */
uint32_t hal_ticks(void) { return host_ticks; }

void hal_wait_ticks(uint16_t ticks)
{
    while (ticks--) {
        ++host_ticks;
        snd_bg_tick();
        motion_tick();   /* the X16's interrupt moves turtles each frame */
        if (mt_any)
            motion_drain();
    }
}

void motion_irq_start(void) {}   /* the host moves turtles in WAIT */

/* ---- banked RAM ------------------------------------------------------ */
uint16_t mem_bank_count(void) { return bank_count; }

bool hal_load_code(void) { return true; /* host code is not banked */ }

bool hal_load_bank(uint8_t bank, uint8_t phys)
{
    (void)bank;
    (void)phys;
    return true;
}

void mem_bank_set(uint8_t bank)
{
    cur_bank = bank < bank_count ? bank : (uint8_t)(bank % bank_count); /* wraps like HW */
    hal_host_window = banks + (size_t)cur_bank * BANK_SIZE;
}

uint8_t mem_bank_get(void) { return cur_bank; }

/* ---- graphics -------------------------------------------------------- */
/* Each routine looks at the mode (hal.h); hi-res is hal/hires.c. */
uint8_t gfx_m;

void gfx_clear(uint8_t color)
{
    if (gfx_m)
        hires_clear(color);
    else
        memset(hal_host_vram, color, GFX_BYTES);
}

static void lo_plot(int16_t x, int16_t y, uint8_t color)
{
    if ((uint16_t)x < GFX_WIDTH && (uint16_t)y < GFX_HEIGHT)
        fb(x, y) = color;
}

void gfx_plot(int16_t x, int16_t y, uint8_t color)
{
    if (gfx_m)
        hires_plot(x, y, color);
    else
        lo_plot(x, y, color);
}

void gfx_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t color)
{
    if (gfx_m) {
        hires_line(x0, y0, x1, y1, color);
        return;
    }
    int dx = abs(x1 - x0), dy = -abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        lo_plot(x0, y0, color);
        if (x0 == x1 && y0 == y1)
            break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

uint8_t gfx_read(int16_t x, int16_t y)
{
    if (gfx_m)
        return hires_read(x, y);
    return (uint16_t)x < GFX_WIDTH && (uint16_t)y < GFX_HEIGHT ? fb(x, y) : 0;
}

void gfx_span(int16_t x0, int16_t x1, int16_t y, uint8_t color)
{
    if (gfx_m) {
        hires_span(x0, x1, y, color);
        return;
    }
    if (y < 0 || y >= GFX_HEIGHT)
        return;
    for (int16_t x = x0 < 0 ? 0 : x0; x <= x1 && x < GFX_WIDTH; ++x)
        fb(x, y) = color;
}

uint16_t gfx_scan(int16_t x, int16_t end, int16_t y, uint8_t color, bool want)
{
    if (gfx_m)
        return hires_scan(x, end, y, color, want);
    int16_t step = end >= x ? 1 : -1;
    uint16_t n = 0;
    for (;; x += step) {
        if ((fb(x, y) == color) == want)
            return n;
        ++n;
        if (x == end)
            return n;
    }
}

bool gfx_leaves(uint8_t color, uint8_t old) { return gfx_m ? hires_leaves(color, old) : color == old; }
bool gfx_solid(uint8_t color) { return gfx_m ? hires_solid(color) : true; }

void gfx_set_mode(uint8_t m)
{
    hires_begin(m == GFX_HIRES);
    gfx_m = m;
    gfx_clear(0);
    con_more_cols = m == GFX_HIRES ? 80 : 40;   /* as the X16's text screen */
    con_more_rows = m == GFX_HIRES ? 59 : 29;
    text_resize();
}

void gfx_hires_colors(const uint8_t c[4]) { hires_colors(c); }
void gfx_dither(bool on) { hires_dither(on); }

void mouse_get(struct hal_mouse *m, bool take_click)
{
    static bool started;
    static struct hal_mouse ms = {GFX_WIDTH / 2 - 1, GFX_HEIGHT / 2 - 1, 0, 0, 0, 0};
    if (!started) {   /* where the X16's pointer starts, unless LOGO_MOUSE */
        started = true;
        const char *e = getenv("LOGO_MOUSE");
        int x, y, b = 0;
        if (e && sscanf(e, "%d %d %d", &x, &y, &b) >= 2) {
            ms.x = (int16_t)x;
            ms.y = (int16_t)y;
            ms.buttons = (uint8_t)(b & 7);
        }
        ms.cx = ms.x;
        ms.cy = ms.y;
        ms.click = ms.buttons & 1 ? 1 : ms.buttons & 2 ? 2 : ms.buttons & 4 ? 3 : 0;
    }
    *m = ms;
    if (take_click)
        ms.click = 0;
}

bool joy_get(uint8_t n, uint16_t *held)
{
    const char *e = getenv("LOGO_JOY");   /* "n held": one joystick */
    int jn, h;
    if (!e || sscanf(e, "%d %d", &jn, &h) != 2 || jn != n)
        return false;
    *held = (uint16_t)(h & 0xFFF);
    return true;
}

/* the same sum as the X16's, over the same bytes */
uint32_t gfx_checksum(void)
{
    uint16_t s1 = 0, s2 = 0;
    for (uint32_t i = 0; i < GFX_BYTES; ++i) {
        s1 = (uint16_t)(s1 + hal_host_vram[i]);
        s2 = (uint16_t)(s2 + s1);
    }
    return ((uint32_t)s2 << 16) | s1;
}

/* ---- screen layout and the text window ------------------------------
   Nothing is shown, but the cursor is kept as the X16's console keeps
   it (x16/console.c), so CURSOR gives the same answers: the text
   screen is 40x30 (80x60 in GFX_HIRES), the window its rows top..rows-1,
   and SPLITSCREEN moves the cursor to the bottom row. */
static uint8_t screen_mode = SCREEN_TEXT;
static uint8_t win_top, cur_x, cur_y;   /* cur_y counts from the screen's top */
static uint8_t text_cols(void) { return gfx_m ? 80 : 40; }
static uint8_t text_rows(void) { return gfx_m ? 60 : 30; }

void screen_set(uint8_t mode)
{
    if (mode == SCREEN_TEXT)
        win_top = 0;
    else if (mode == SCREEN_SPLIT) {
        win_top = (uint8_t)(text_rows() - (gfx_m ? 10 : 5));
        cur_y = (uint8_t)(text_rows() - 1);
    }
    screen_mode = mode;
}
uint8_t screen_get(void) { return screen_mode; }

/* a character printed on the screen: move the cursor as the X16 does */
static void cursor_step(char c)
{
    if (c == '\r')
        return;
    if (c != '\n' && ++cur_x < text_cols())
        return;
    cur_x = 0;
    if (cur_y + 1 < text_rows())
        ++cur_y;   /* else the window scrolls */
}

/* the 640x480 mode starts or ends: as x16/console.c con_resize */
static void text_resize(void)
{
    cur_x = cur_y = 0;
    if (screen_mode != SCREEN_TEXT)
        win_top = (uint8_t)(text_rows() - (gfx_m ? 10 : 5));
    if (screen_mode == SCREEN_SPLIT)
        screen_set(SCREEN_SPLIT);
}

void con_clear_text(void)
{
    cur_x = 0;
    cur_y = win_top;
}

void con_cursor(uint8_t *x, uint8_t *y)
{
    *x = cur_x;
    *y = (uint8_t)(cur_y - win_top);
}

bool con_set_cursor(uint16_t x, uint16_t y)
{
    if (x >= text_cols() || y >= (uint16_t)(text_rows() - win_top))
        return false;
    cur_x = (uint8_t)x;
    cur_y = (uint8_t)(win_top + y);
    return true;
}

/* ---- sprite ---------------------------------------------------------- */
/* shapes, so GETSH reads back what PUTSH wrote */
static uint8_t shapes[SPR_SHAPES][16][16];
void spr_load_images(uint8_t bank) { (void)bank; }
void spr_shape_put_row(uint8_t s, uint8_t r, const uint8_t *px) { memcpy(shapes[s - 1][r], px, 16); }
void spr_shape_get_row(uint8_t s, uint8_t r, uint8_t *px) { memcpy(px, shapes[s - 1][r], 16); }
void spr_move(uint8_t n, int16_t x, int16_t y)
{
    if (n >= 1 && n <= SPR_TURTLES) {
        spr[n].x = x;
        spr[n].y = y;
    }
}

void spr_set(uint8_t n, int16_t x, int16_t y, uint8_t k, bool visible)
{
    (void)k;
    if (n >= 1 && n <= SPR_TURTLES) {
        spr[n].visible = visible;
        spr[n].x = x;
        spr[n].y = y;
    }
    spr_note(n, x, y, visible);   /* for WHEN [touching ...] */
}

/* ---- sound ----------------------------------------------------------- */
/* the same sum as the X16 test build, over the bytes the X16 writes to
   the PSG registers (src/hal/x16/sound.c) */
static uint16_t snd_sum1, snd_sum2;
static void snd_sum(uint8_t b)
{
    snd_sum1 = (uint16_t)(snd_sum1 + b);
    snd_sum2 = (uint16_t)(snd_sum2 + snd_sum1);
}

void snd_tone(uint8_t voice, uint16_t hz, uint8_t volume)
{
    if (voice >= SND_VOICES)
        return;
    if (trace_snd)
        printf("[snd voice=%u hz=%u vol=%u]\n", voice, hz, volume);
    uint16_t fw = SND_FREQ_WORD(hz);
    snd_sum(voice);
    snd_sum((uint8_t)fw);
    snd_sum((uint8_t)(fw >> 8));
    snd_sum((uint8_t)(0xC0 | (volume & 0x3F)));   /* both speakers */
    snd_sum(0x3F);                                /* square, 50% */
}

void snd_off(uint8_t voice)
{
    if (voice >= SND_VOICES)
        return;
    if (trace_snd)
        printf("[snd voice=%u off]\n", voice);
    snd_sum(voice);
    snd_sum(0);
}

uint32_t snd_checksum(void) { return ((uint32_t)snd_sum2 << 16) | snd_sum1; }

/* the background queue, as src/hal/x16/sndirq.s plays it each VSYNC; the
   interrupt's register writes are not in the checksum on either build */
#define BGQ_SIZE 16
static uint16_t bgq_hz[BGQ_SIZE], bgq_ticks[BGQ_SIZE];
static uint8_t bgq_head, bgq_tail;
static uint16_t bg_ticks;
static bool bg_busy;

bool snd_bg_add(uint16_t hz, uint16_t ticks)
{
    uint8_t next = (uint8_t)((bgq_tail + 1) % BGQ_SIZE);
    if (next == bgq_head)
        return false;
    bgq_hz[bgq_tail] = hz;
    bgq_ticks[bgq_tail] = ticks;
    bgq_tail = next;
    return true;
}

bool snd_bg_busy(void) { return bgq_head != bgq_tail || bg_busy; }

void snd_quiet(void)
{
    bgq_head = bgq_tail;
    bg_ticks = 0;
    bg_busy = false;
    snd_off(SND_BG_VOICE);
}

static void snd_bg_tick(void)
{
    if (bg_ticks && --bg_ticks)
        return;
    if (bgq_head != bgq_tail) {
        if (trace_snd)
            printf("[bg hz=%u ticks=%u]\n", bgq_hz[bgq_head], bgq_ticks[bgq_head]);
        bg_ticks = bgq_ticks[bgq_head];
        bg_busy = true;
        bgq_head = (uint8_t)((bgq_head + 1) % BGQ_SIZE);
    } else if (bg_busy) {
        if (trace_snd)
            printf("[bg off]\n");
        bg_busy = false;
    }
}

/* ---- the editor's screen ---------------------------------------------- */
/* kept in memory only; LOGO_EDSCREEN=1 prints it when the editor closes
   (to stderr, for looking at by hand; the tests check what EDIT did) */
static char ed_cells[ED_ROWS][ED_COLS];

void ed_screen(bool on)
{
    if (on || !getenv("LOGO_EDSCREEN"))
        return;
    for (int y = 0; y < ED_ROWS; ++y) {
        int n = ED_COLS;
        while (n > 0 && ed_cells[y][n - 1] == ' ')
            --n;
        fprintf(stderr, "|%.*s\n", n, ed_cells[y]);
    }
}

void ed_row(uint8_t y, const char *s, uint8_t n, bool reverse)
{
    (void)reverse;
    for (uint8_t x = 0; x < ED_COLS; ++x)
        ed_cells[y][x] = x < n ? s[x] : ' ';
}

void ed_cursor(uint8_t x, uint8_t y, bool on) { (void)x, (void)y, (void)on; }

/* ---- platform info --------------------------------------------------- */
const char *hal_platform_name(void) { return "HOST"; }

bool hal_vera_version(uint8_t *major, uint8_t *minor, uint8_t *patch)
{
    *major = *minor = *patch = 0;
    return false;
}
