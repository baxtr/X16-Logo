/* file.c — text files through the KERNAL and CMDR-DOS (SD card, or the
   host filesystem in x16emu): the Logo library (LOGOLIB/NAME.LG), LOAD,
   SAVE, OPENREAD/OPENWRITE. When X16 Logo runs from its cartridge, a
   file to read that isn't on the SD card (or with no SD card) is looked
   for in the cartridge's copy of the library (below).

   Up to HAL_FILES files are open at once. Handle h uses logical file
   and secondary address FIRST_LFN + h (4-9) on drive 8; the test build's
   TEST.LG input and output use 2 and 3, and the drive's command channel
   is 15. Every read or write selects its channel (CHKIN/CHKOUT ... CLRCHN),
   so open files never get in each other's way.

   Lines are read up to '\n' or '\r' (either ends a line); written lines
   end with '\n', so files can be edited on a PC.

   Low RAM: opening, reading and closing run from code bank BANK_FILES
   (15), behind small resident wrappers at the end of this file;
   hal_fputc and hal_feof stay resident, as console output (con_putc)
   can be sent to a file from any bank. File names and buffers passed in
   must be in low RAM (not another bank's rodata). */
#include <cbm.h>

#include "core/bank.h"
#include "hal/hal.h"

#if defined(LOGO_SELFTEST)   /* SELFTEST.PRG has no code banks */
#define BANKED
#define BANKED_DATA
#else
#define BANKED __attribute__((section(".bank15.text"), noinline))
#define BANKED_DATA __attribute__((section(".bank15.data")))
/* string constants too: only the banked code uses them */
#pragma clang section rodata = ".bank15.rodata"
#endif

#include "dos.h"

#define FIRST_LFN 4

/* in_use: 0 free, IN_DRIVE a file on the drive, IN_CART one in the
   cartridge */
enum { IN_DRIVE = 1, IN_CART };
static uint8_t in_use[HAL_FILES];
static bool at_eof[HAL_FILES];

/* ---- the cartridge's library -----------------------------------------
   The cartridge build (tools/make_cart.py, cart/boot.s) keeps the
   library in cartridge ROM: bank 32 starts "CX16" ... "LOGO", and its
   header gives the place of a directory of entries
     name, NUL-ended ("LOGOLIB/MAP.LG")   address (2)   bank   size (2)
   ending with an empty name. The bytes run on from $FFFF to $C000 in
   the next bank. Only reading: a file on the drive comes first, so a
   changed copy on the SD card wins. */
#define CART_HDR_LIB 0xC016   /* the directory's place (a cart_pos) */

/* a place in cartridge ROM; cart_get (cartrom.s) gives the byte there
   and moves on */
struct cart_pos {
    uint16_t addr;   /* $C000-$FFFF */
    uint8_t bank;    /* 32-255 */
};
uint8_t cart_get(struct cart_pos *p);

/* an open cartridge file: where it's up to, and how many bytes are left
   (the same layout as a directory entry after the name) */
static struct cart_file {
    struct cart_pos at;
    uint16_t left;
} cart[HAL_FILES] BANKED_DATA;

static BANKED uint8_t upper(uint8_t c) { return c >= 'a' && c <= 'z' ? (uint8_t)(c - 32) : c; }

/* read n bytes from p into to */
static BANKED void cart_read(struct cart_pos *p, void *to, uint8_t n)
{
    for (uint8_t *d = to; n; --n)
        *d++ = cart_get(p);
}

/* open file `name` from the cartridge as handle h; false if there's no
   X16 Logo cartridge, or no such file in it */
static BANKED bool cart_open(const char *name, int8_t h)
{
    /* "CX16", the jump to the boot code, "LOGO" (cart/boot.s) */
    const char *sig = "CX16...LOGO";
    struct cart_pos p = {0xC000, 32};
    for (uint8_t i = 0; sig[i]; ++i)
        if (cart_get(&p) != (uint8_t)sig[i] && sig[i] != '.')
            return false;
    p.addr = CART_HDR_LIB;
    struct cart_pos dir;
    cart_read(&p, &dir, sizeof dir);
    p = dir;
    for (;;) {
        uint8_t i = 0;
        bool same = true;
        uint8_t c;
        while ((c = cart_get(&p)) != 0) {
            if (upper(c) != upper((uint8_t)name[i]))
                same = false;
            if (same)
                ++i;
        }
        if (!same || name[i]) {
            if (i == 0 && same)
                return false;   /* the empty name: the end */
            p.addr += sizeof(struct cart_file);   /* stays in the bank: */
            if (p.addr < 0xC000) {                /* or past $FFFF */
                p.addr += 0xC000;
                ++p.bank;
            }
            continue;
        }
        cart_read(&p, &cart[h], sizeof(struct cart_file));
        return true;
    }
}

/* the next byte of file h: -1 if there's none (an error, or the end);
   at_eof[h] set once the last one has been read. For a file on the
   drive, its channel must be the input (CHKIN). */
static BANKED int next_byte(int8_t h)
{
    if (in_use[h] == IN_CART) {
        struct cart_file *f = &cart[h];
        if (!f->left) {
            at_eof[h] = true;
            return -1;
        }
        if (!--f->left)
            at_eof[h] = true;
        return cart_get(&f->at);
    }
    uint8_t c = cbm_k_chrin();
    uint8_t st = cbm_k_readst();
    if (st & ~0x40) {   /* error: no byte */
        at_eof[h] = true;
        return -1;
    }
    if (st & 0x40)      /* that was the last byte */
        at_eof[h] = true;
    return c;
}

/* select / unselect file h's channel, for a file on the drive */
static BANKED void chan_in(int8_t h)
{
    if (in_use[h] == IN_DRIVE)
        cbm_k_chkin((uint8_t)(FIRST_LFN + h));
}

static BANKED void chan_done(int8_t h)
{
    if (in_use[h] == IN_DRIVE)
        cbm_k_clrch();
}

static BANKED int8_t fopen_b(const char *name, char mode)
{
    int8_t h = 0;
    while (h < HAL_FILES && in_use[h])
        ++h;
    if (h == HAL_FILES)
        return -1;   /* all in use */
    /* writing: "@:" replaces an existing file, ",S,W" opens it to
       write; appending: ",S,A" */
    char wname[HAL_NAME_MAX + 7];   /* briefly, on the C stack */
    const char *dname = name;
    if (mode != 'r') {
        char *p = wname;
        if (mode == 'w') {
            *p++ = '@';
            *p++ = ':';
        }
        for (const char *s = name; *s && p < wname + 2 + HAL_NAME_MAX; ++s)
            *p++ = *s;
        *p++ = ',';
        *p++ = 'S';
        *p++ = ',';
        *p++ = mode == 'w' ? 'W' : 'A';
        *p = 0;
        dname = wname;
    }
    uint8_t lfn = (uint8_t)(FIRST_LFN + h);
    cbm_k_setnam(dname);
    cbm_k_setlfs(lfn, DRIVE, lfn);
    uint8_t where = IN_DRIVE;
    if (cbm_k_open())
        where = 0;
    else if (dos_status() >= 20) {   /* 00-19 are OK messages */
        cbm_k_close(lfn);
        where = 0;
    }
    if (!where && mode == 'r' && cart_open(name, h))
        where = IN_CART;
    if (!where)
        return -1;
    in_use[h] = where;
    at_eof[h] = false;
    return h;
}

static BANKED int freadline_b(int8_t h, char *buf, uint16_t max)
{
    if (at_eof[h])
        return -1;
    uint16_t n = 0;
    bool got_line = false;
    chan_in(h);
    while (!got_line && !at_eof[h]) {
        int c = next_byte(h);
        if (c < 0)
            break;
        if (c == '\n' || c == '\r')
            got_line = true;
        else if (n + 1 < max)
            buf[n++] = (char)c;
    }
    chan_done(h);
    buf[n] = 0;
    if (at_eof[h] && n == 0 && !got_line)
        return -1;
    return n;
}

static BANKED int fgetc_b(int8_t h)
{
    if (at_eof[h])
        return -1;
    chan_in(h);
    int c = next_byte(h);
    chan_done(h);
    return c == '\r' ? '\n' : c;
}

bool hal_feof(int8_t h) { return at_eof[h]; }

/* CHKOUT makes the drive listen on the file's channel; CIOUT then sends
   the byte, as CHROUT would, but without passing through CHROUT itself,
   which x16emu -echo copies to the test log (the file's contents would
   show up as console output in the emulator tests). */
bool hal_fputc(int8_t h, char c)
{
    cbm_k_chkout((uint8_t)(FIRST_LFN + h));
    cbm_k_ciout((uint8_t)c);
    uint8_t st = cbm_k_readst();
    cbm_k_clrch();
    return st == 0;
}

static BANKED void fclose_b(int8_t h)
{
    if (h < 0 || h >= HAL_FILES || !in_use[h])
        return;
    if (in_use[h] == IN_DRIVE)
        cbm_k_close((uint8_t)(FIRST_LFN + h));
    in_use[h] = 0;
}

/* ---- resident entry points (bank.h rule 2) --------------------------- */

__attribute__((noinline)) int8_t hal_fopen(const char *name, char mode)
{
    return FAR(BANK_FILES, fopen_b(name, mode));
}

__attribute__((noinline)) int hal_fgetc(int8_t h) { return FAR(BANK_FILES, fgetc_b(h)); }

__attribute__((noinline)) int hal_freadline(int8_t h, char *buf, uint16_t max)
{
    return FAR(BANK_FILES, freadline_b(h, buf, max));
}

__attribute__((noinline)) void hal_fclose(int8_t h) { FARV(BANK_FILES, fclose_b(h)); }
