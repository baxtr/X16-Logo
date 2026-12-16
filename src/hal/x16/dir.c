/* dir.c — directory listings (DIR, FILES, DIRS) through CMDR-DOS (SD
   card, or the host filesystem in x16emu); split from file.c, as the
   two don't fit one code bank. Code bank 17 (BANK_DIR; it was in bank 7
   until Step 9d needed bank 7 for the line editor), behind resident
   wrappers at the end. Strings passed in must be in low RAM. The
   cartridge's library isn't listed (file.c). */
#include <cbm.h>

#include "core/bank.h"
#include "hal/hal.h"

#if defined(LOGO_SELFTEST)   /* SELFTEST.PRG has no code banks */
#define BANKED
#else
#define BANKED __attribute__((section(".bank17.text"), noinline))
#pragma clang section rodata = ".bank17.rodata"
#endif

#include "dos.h"

#define DIR_LFN 11   /* the directory listing (secondary address 0) */

/* ---- directory listings ------------------------------------------------
   CMDR-DOS gives a listing as a BASIC program, as for DOS"$": a load
   address, then one line per entry: link (2 bytes, 0 at the end), size
   in blocks (2), then text up to a 0: "NAME"  TYPE. The first line is
   the disk's name, the last "BLOCKS FREE." (no quotes): both skipped.
   The command: $:pattern [=D for folders only]. A folder is listed by
   changing into it first (CD:path on the command channel) and back
   after (CD:.. once for each part of the path): x16emu's host
   filesystem doesn't take a path in the listing command (CMDR-DOS on an
   SD card would: $//path/:pattern). */
static bool dir_first;
uint8_t hal_dir_depth;      /* CD:.. to do when the listing ends (also system.c) */

/* a DOS command on the command channel ("CD:..."); true if it worked */
static BANKED bool dos_command(const char *cmd)
{
    cbm_k_setnam(cmd);
    cbm_k_setlfs(CMD_LFN, DRIVE, 15);
    if (cbm_k_open())
        return false;
    cbm_k_close(CMD_LFN);
    return dos_status() < 20;
}

static BANKED uint8_t dir_byte(bool *end)
{
    uint8_t c = cbm_k_chrin();
    if (cbm_k_readst())
        *end = true;
    return c;
}

/* back to the folder the listing started in */
static BANKED void dir_close_cd(void)
{
    static const char up[] = "CD:..";
    for (; hal_dir_depth > 0; --hal_dir_depth)
        dos_command(up);
}

static BANKED bool dir_open_b(const char *path, const char *pattern, bool dirs_only)
{
    char cmd[HAL_NAME_MAX + 12];   /* briefly, on the C stack */
    char *p = cmd;
    hal_dir_depth = 0;
    if (*path) {   /* CD:path */
        *p++ = 'C';
        *p++ = 'D';
        *p++ = ':';
        hal_dir_depth = 1;
        for (; *path && p < cmd + HAL_NAME_MAX + 3; ++path) {
            if (*path == '/')
                ++hal_dir_depth;
            *p++ = *path;
        }
        *p = 0;
        if (!dos_command(cmd))
            return false;   /* no such folder */
        p = cmd;
    }
    *p++ = '$';
    *p++ = ':';
    if (!*pattern)
        *p++ = '*';
    while (*pattern && p < cmd + HAL_NAME_MAX + 8)
        *p++ = *pattern++;
    if (dirs_only) {
        *p++ = '=';
        *p++ = 'D';
    }
    *p = 0;
    cbm_k_setnam(cmd);
    cbm_k_setlfs(DIR_LFN, DRIVE, 0);
    if (cbm_k_open() || dos_status() >= 20) {
        cbm_k_close(DIR_LFN);
        dir_close_cd();
        return false;
    }
    bool end = false;
    cbm_k_chkin(DIR_LFN);
    dir_byte(&end);   /* the load address */
    dir_byte(&end);
    cbm_k_clrch();
    dir_first = true;
    return !end;
}

static BANKED bool dir_next_b(char *name, uint8_t max, bool *is_dir)
{
    bool end = false, found = false;
    cbm_k_chkin(DIR_LFN);
    while (!found && !end) {
        uint8_t lo = dir_byte(&end), hi = dir_byte(&end);
        if (end || (lo == 0 && hi == 0))
            break;
        dir_byte(&end);   /* size in blocks */
        dir_byte(&end);
        uint8_t q = 0, n = 0, t = 0;
        char type[4] = {0, 0, 0, 0};
        uint8_t c;
        while (!end && (c = dir_byte(&end)) != 0) {
            if (c == '"') {
                ++q;
            } else if (q == 1) {
                if (n + 1 < max)
                    name[n++] = (char)c;
            } else if (q == 2 && c != ' ' && t < 3) {
                type[t++] = (char)c;
            }
        }
        name[n] = 0;
        if (dir_first) {   /* the disk's name */
            dir_first = false;
            continue;
        }
        if (q < 2)         /* BLOCKS FREE. */
            continue;
        *is_dir = type[0] == 'D' && type[1] == 'I' && type[2] == 'R';
        found = true;
    }
    cbm_k_clrch();
    return found;
}

static BANKED void dir_close_b(void)
{
    cbm_k_close(DIR_LFN);
    dir_close_cd();
}

/* ---- resident entry points (bank.h rule 2) --------------------------- */

__attribute__((noinline)) bool hal_dir_open(const char *path, const char *pattern, bool dirs_only)
{
    return FAR(BANK_DIR, dir_open_b(path, pattern, dirs_only));
}

__attribute__((noinline)) bool hal_dir_next(char *name, uint8_t max, bool *is_dir)
{
    return FAR(BANK_DIR, dir_next_b(name, max, is_dir));
}

__attribute__((noinline)) void hal_dir_close(void) { FARV(BANK_DIR, dir_close_b()); }
