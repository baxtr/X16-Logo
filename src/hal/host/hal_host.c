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

static uint8_t *banks;
static uint16_t bank_count = 256;
static uint8_t cur_bank;
uint8_t *hal_host_window;

static uint8_t fb[GFX_HEIGHT][GFX_WIDTH];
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

/* VERA default palette, first 16 entries (12-bit RGB expanded). */
static const uint8_t pal16[16][3] = {
    {0x00,0x00,0x00},{0xFF,0xFF,0xFF},{0x88,0x00,0x00},{0xAA,0xFF,0xEE},
    {0xCC,0x44,0xCC},{0x00,0xCC,0x55},{0x00,0x00,0xAA},{0xEE,0xEE,0x77},
    {0xDD,0x88,0x55},{0x66,0x44,0x00},{0xFF,0x77,0x77},{0x33,0x33,0x33},
    {0x77,0x77,0x77},{0xAA,0xFF,0x66},{0x00,0x88,0xFF},{0xBB,0xBB,0xBB},
};

static void write_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) {
        perror(path);
        return;
    }
    fprintf(f, "P6\n%d %d\n255\n", GFX_WIDTH, GFX_HEIGHT);
    for (int y = 0; y < GFX_HEIGHT; ++y)
        for (int x = 0; x < GFX_WIDTH; ++x) {
            uint8_t c = fb[y][x];
            for (int n = 1; n <= SPR_TURTLES; ++n)
                if (spr[n].visible && x >= spr[n].x - 8 && x < spr[n].x + 8 &&
                    y >= spr[n].y - 8 && y < spr[n].y + 8 &&
                    (x == spr[n].x || y == spr[n].y))
                    c = 5; /* crude turtle marker: green cross */
            uint8_t rgb[3];
            if (c < 16)
                memcpy(rgb, pal16[c], 3);
            else
                rgb[0] = rgb[1] = rgb[2] = c; /* TODO: full VERA palette */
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
void con_putc(char c)
{
    if (!con_redirected(c) && con_more_pass(c))   /* not a file; MORE */
        putchar(c);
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
void hal_wait_ticks(uint16_t ticks)
{
    while (ticks--)
        snd_bg_tick();
}

/* ---- banked RAM ------------------------------------------------------ */
uint16_t mem_bank_count(void) { return bank_count; }

bool hal_load_code(uint8_t first, uint8_t n)
{
    (void)first;
    (void)n;
    return true;   /* host code is not banked */
}

void mem_bank_set(uint8_t bank)
{
    cur_bank = bank < bank_count ? bank : (uint8_t)(bank % bank_count); /* wraps like HW */
    hal_host_window = banks + (size_t)cur_bank * BANK_SIZE;
}

uint8_t mem_bank_get(void) { return cur_bank; }

/* ---- graphics -------------------------------------------------------- */
static void m0_clear(uint8_t color) { memset(fb, color, sizeof fb); }

static void m0_plot(int16_t x, int16_t y, uint8_t color)
{
    if ((uint16_t)x < GFX_WIDTH && (uint16_t)y < GFX_HEIGHT)
        fb[y][x] = color;
}

static void m0_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t color)
{
    int dx = abs(x1 - x0), dy = -abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        m0_plot(x0, y0, color);
        if (x0 == x1 && y0 == y1)
            break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static uint8_t m0_read(int16_t x, int16_t y)
{
    return (uint16_t)x < GFX_WIDTH && (uint16_t)y < GFX_HEIGHT ? fb[y][x] : 0;
}

static const struct gfx_mode mode0 = {GFX_WIDTH, GFX_HEIGHT, m0_clear, m0_plot, m0_line, m0_read};
const struct gfx_mode *gfx_mode = &mode0;

void gfx_span(int16_t x0, int16_t x1, int16_t y, uint8_t color)
{
    if (y < 0 || y >= GFX_HEIGHT)
        return;
    for (int16_t x = x0 < 0 ? 0 : x0; x <= x1 && x < GFX_WIDTH; ++x)
        fb[y][x] = color;
}

uint16_t gfx_scan(int16_t x, int16_t end, int16_t y, uint8_t color, bool want)
{
    int16_t step = end >= x ? 1 : -1;
    uint16_t n = 0;
    for (;; x += step) {
        if ((fb[y][x] == color) == want)
            return n;
        ++n;
        if (x == end)
            return n;
    }
}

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

uint32_t gfx_checksum(void)
{
    uint16_t s1 = 0, s2 = 0;
    for (int y = 0; y < GFX_HEIGHT; ++y)
        for (int x = 0; x < GFX_WIDTH; ++x) {
            s1 = (uint16_t)(s1 + fb[y][x]);
            s2 = (uint16_t)(s2 + s1);
        }
    return ((uint32_t)s2 << 16) | s1;
}

/* ---- screen layout (recorded only) ---------------------------------- */
static uint8_t screen_mode = SCREEN_TEXT;
void screen_set(uint8_t mode) { screen_mode = mode; }
uint8_t screen_get(void) { return screen_mode; }

/* ---- sprite ---------------------------------------------------------- */
/* shapes, so GETSH reads back what PUTSH wrote */
static uint8_t shapes[SPR_SHAPES][16][16];
void spr_load_images(uint8_t bank) { (void)bank; }
void spr_shape_put_row(uint8_t s, uint8_t r, const uint8_t *px) { memcpy(shapes[s - 1][r], px, 16); }
void spr_shape_get_row(uint8_t s, uint8_t r, uint8_t *px) { memcpy(px, shapes[s - 1][r], 16); }
void spr_set(uint8_t n, int16_t x, int16_t y, uint8_t k, bool visible)
{
    (void)k;
    if (n >= 1 && n <= SPR_TURTLES) {
        spr[n].visible = visible;
        spr[n].x = x;
        spr[n].y = y;
    }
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
