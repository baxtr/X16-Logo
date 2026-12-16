; cartbank.s — load an 8 KB code bank from cartridge ROM into RAM (resident).
;
; Used by x16/system.c when hal_code_source == 'C' (booted from cartridge).
; LOGO.BNK is stored in cartridge ROM aligned to a 16 KB ROM bank boundary
; ($C000), so each 8 KB logical bank sits entirely inside one ROM bank at
; either $C000 or $E000. Its starting ROM bank is stored at $C014 in ROM
; bank 32 (cart/boot.s hdr_pin, filled by tools/make_cart.py).
;
; cart_nmi_rti sits in low RAM ($0801-$9EFF) so make_cart.py can point
; $FFFA-$FFFB (the 6502 NMI vector) of every LOGO.BNK cartridge ROM bank
; at it, making physical NMI presses safe while a ROM bank is mapped.

RAM_BANK = $00
ROM_BANK = $01

        .section .text.cartbank,"ax",@progbits

; Resident RTI target for cartridge ROM banks' $FFFA-$FFFB NMI vector.
        .globl cart_nmi_rti
cart_nmi_rti:
        rti

; uint8_t cart_hdr_bnk(void): return the starting cartridge ROM bank of
; LOGO.BNK from header byte $C014 in ROM bank 32.
        .globl cart_hdr_bnk
cart_hdr_bnk:
        php
        sei
        ldx ROM_BANK
        lda #32
        sta ROM_BANK
        lda $C014
        stx ROM_BANK
        plp
        rts

; void cart_copy_bank(uint16_t rom_and_hi /*A=rom_bank, X=src_hi*/,
;                     uint8_t ram_bank /*__rc2*/);
; Copies 32 pages (8 KB) from cartridge ROM (rom_bank, src_hi*$100) into
; RAM bank ram_bank at $A000-$BFFF. Unrolled 2 pages per pass (~10.75
; cycles/byte, ~11 ms total at 8 MHz) with SEI/CLI toggled every 512 bytes
; (~0.7 ms) so 60 Hz VSYNC tasks keep running smoothly.
        .globl cart_copy_bank
cart_copy_bank:
        sta mos8(__rc8)         ; rom_bank
        lda mos8(__rc2)
        sta RAM_BANK
        stx s0+2                ; src page 0, 1
        inx
        stx s1+2
        lda #$A0                ; dst page 0, 1
        sta d0+2
        lda #$A1
        sta d1+2
        lda #16                 ; 16 * 2 pages = 32 pages (8 KB)
        sta mos8(__rc9)
1:      ldy #0
        php
        sei
        ldx ROM_BANK
        lda mos8(__rc8)
        sta ROM_BANK
s0:     lda $C000,y
d0:     sta $A000,y
s1:     lda $C100,y
d1:     sta $A100,y
        iny
        bne s0
        stx ROM_BANK
        plp
        dec mos8(__rc9)
        beq 2f
        inc s0+2
        inc s0+2
        inc s1+2
        inc s1+2
        inc d0+2
        inc d0+2
        inc d1+2
        inc d1+2
        bra 1b
2:      rts
