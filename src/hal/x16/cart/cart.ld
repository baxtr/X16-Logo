/* cart.ld — links boot.s as cartridge ROM bank 32 ($C000-$FFFF), a raw
 * 16 KB image (make cart; tools/make_cart.py adds the rest). The copier
 * runs from low RAM at $9E00 but is stored in the ROM after the boot
 * code; boot.s copies it out (__copier_load, __copier_size).
 */
MEMORY {
    rom (rx)  : ORIGIN = 0xC000, LENGTH = 0x4000
    low (rwx) : ORIGIN = 0x9E00, LENGTH = 0x100
}

SECTIONS {
    .boot : { KEEP(*(.boot)) } >rom
    .copier : { __copier_start = .; KEEP(*(.copier)) } >low AT>rom
    __copier_load = LOADADDR(.copier);
    __copier_size = SIZEOF(.copier);
    .vectors 0xFFFA : { KEEP(*(.vectors)) } >rom
}

ASSERT(__copier_size <= 0xFF, "the copier must fit boot.s's 8-bit loop")

OUTPUT_FORMAT { FULL(rom) }
