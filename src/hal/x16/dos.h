/* dos.h — the drive's status, for file.c and dir.c: each includes this
   after defining BANKED (its code bank), so each bank has its own copy
   (banks can't call each other). */
#ifndef X16_DOS_H
#define X16_DOS_H

#include <cbm.h>
#include <stdint.h>

#define CMD_LFN 15   /* the drive's command channel */
#define DRIVE   8

/* the drive's status code (00 = OK, 62 = file not found, ...) */
static BANKED uint8_t dos_status(void)
{
    cbm_k_setnam("");
    cbm_k_setlfs(CMD_LFN, DRIVE, 15);
    if (cbm_k_open())
        return 99;
    cbm_k_chkin(CMD_LFN);
    uint8_t code = (uint8_t)((cbm_k_chrin() - '0') * 10);
    code = (uint8_t)(code + (cbm_k_chrin() - '0'));
    while (!(cbm_k_readst() & 0x40) && cbm_k_chrin() != 0x0D)
        ;   /* rest of the message */
    cbm_k_clrch();
    cbm_k_close(CMD_LFN);
    return code;
}

#endif
