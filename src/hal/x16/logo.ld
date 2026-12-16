/* logo.ld — X16 Logo linker script.
 *
 * Same as llvm-mos's cx16 link.ld (a PRG loaded at $0801 with a BASIC
 * SYS stub), plus banked code: sections .bankN.text / .bankN.rodata are
 * linked to run at $A000 and extracted by the Makefile into LOGO.BNK,
 * which the program loads into RAM bank N at startup (see core/bank.h).
 *
 * The last 4 bytes of each bank hold a signature written by
 * tools/pack_banks.py, so code may use at most $1FFC bytes per bank.
 */

__basic_zp_start = 0x0002;
__basic_zp_end = 0x0080;

MEMORY {
    ram (rw) : ORIGIN = 0x0801, LENGTH = 0x96ff
    bankwin  : ORIGIN = 0xA000, LENGTH = 0x1ffa
}

INCLUDE commodore.ld

SECTIONS {
    /* load addresses are arbitrary (just distinct); only run addresses
       matter, and each section is copied out separately */
    OVERLAY 0xA000 : AT (0x10000) {
        /* pinned RAM bank 1: $A000-$B3FF zeroed runtime tables,
           $B400-$BFFB VSYNC IRQ tasks (mouse, sound, motion, WHEN) */
        .bankpin { BYTE(0); . = 0xB400; *(.bankpin.text .bankpin.text.* .bankpin.rodata .bankpin.rodata.*) }
        .bank1 { *(.bank1.text .bank1.text.* .bank1.rodata .bank1.rodata.*) }
        .bank2 { *(.bank2.text .bank2.text.* .bank2.rodata .bank2.rodata.*) }
        .bank3 { *(.bank3.text .bank3.text.* .bank3.rodata .bank3.rodata.*) }
        .bank4 { *(.bank4.text .bank4.text.* .bank4.rodata .bank4.rodata.*) }
        /* bank 5: turtle sprite images only (read once at startup into VRAM) */
        .bank5 { KEEP(*(.bank5.images)) }
        .bank6 { *(.bank6.text .bank6.text.* .bank6.rodata .bank6.rodata.*) }
        .bank7 { *(.bank7.text .bank7.text.* .bank7.rodata .bank7.rodata.*) }
        .bank8 { *(.bank8.text .bank8.text.* .bank8.rodata .bank8.rodata.*) }
        .bank9 { *(.bank9.text .bank9.text.* .bank9.rodata .bank9.rodata.*) }
        .bank10 { *(.bank10.text .bank10.text.* .bank10.rodata .bank10.rodata.*) }
        .bank11 { *(.bank11.text .bank11.text.* .bank11.rodata .bank11.rodata.*) }
        .bank12 { *(.bank12.text .bank12.text.* .bank12.rodata .bank12.rodata.*) }
        .bank13 { *(.bank13.text .bank13.text.* .bank13.rodata .bank13.rodata.*) }
        .bank14 { *(.bank14.text .bank14.text.* .bank14.rodata .bank14.rodata.*) }
        .bank15 { *(.bank15.text .bank15.text.* .bank15.rodata .bank15.rodata.*) }
        .bank16 { *(.bank16.text .bank16.text.* .bank16.rodata .bank16.rodata.*) }
        .bank17 { *(.bank17.text .bank17.text.* .bank17.rodata .bank17.rodata.*) }
    } >bankwin
}

ASSERT(SIZEOF(.bankpin) <= 0x1ffa, "pinned IRQ bank is full")
ASSERT(SIZEOF(.bank1) <= 0x1ffa, "code bank 1 is full")
ASSERT(SIZEOF(.bank2) <= 0x1ffa, "code bank 2 is full")
ASSERT(SIZEOF(.bank3) <= 0x1ffa, "code bank 3 is full")
ASSERT(SIZEOF(.bank4) <= 0x1ffa, "code bank 4 is full")
ASSERT(SIZEOF(.bank5) <= 0x1ffa, "bank 5 (images and motion code) is full")
ASSERT(SIZEOF(.bank6) <= 0x1ffa, "code bank 6 is full")
ASSERT(SIZEOF(.bank7) <= 0x1ffa, "code bank 7 is full")
ASSERT(SIZEOF(.bank8) <= 0x1ffa, "code bank 8 is full")
ASSERT(SIZEOF(.bank9) <= 0x1ffa, "code bank 9 is full")
ASSERT(SIZEOF(.bank10) <= 0x1ffa, "code bank 10 is full")
ASSERT(SIZEOF(.bank11) <= 0x1ffa, "code bank 11 is full")
ASSERT(SIZEOF(.bank12) <= 0x1ffa, "code bank 12 is full")
ASSERT(SIZEOF(.bank13) <= 0x1ffa, "code bank 13 is full")
ASSERT(SIZEOF(.bank14) <= 0x1ffa, "code bank 14 is full")
ASSERT(SIZEOF(.bank15) <= 0x1ffa, "code bank 15 is full")
ASSERT(SIZEOF(.bank16) <= 0x1ffa, "code bank 16 is full")
ASSERT(SIZEOF(.bank17) <= 0x1ffa, "code bank 17 is full")

/* Initial soft stack address: top of the BASIC area (grows down). */
__stack = 0x9f00;

OUTPUT_FORMAT {
    SHORT(ORIGIN(ram))
    TRIM(ram)
}
