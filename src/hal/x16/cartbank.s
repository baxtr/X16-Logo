; cartbank.s — load an 8 KB code bank from cartridge ROM into RAM (resident).
;
; Used by x16/system.c when hal_code_source == 'C' (booted from cartridge).
; LOGO.BNK is stored in cartridge ROM aligned to a 16 KB ROM bank boundary
; ($C000), so each 8 KB logical bank sits entirely inside one ROM bank at
; either $C000 or $E000. Its starting ROM bank is stored at $C014 in ROM
; bank 32 (cart/boot.s hdr_bnk, filled by tools/make_cart.py).

RAM_BANK = $00
ROM_BANK = $01

        .section .text.cartbank,"ax",@progbits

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
; RAM bank ram_bank at $A000-$BFFF. Interrupts are disabled for one page
; (256 bytes, ~0.35 ms) at a time so VSYNC tasks keep running smoothly.
        .globl cart_copy_bank
cart_copy_bank:
        sta mos8(__rc8)         ; rom_bank
        stz mos8(__rc4)         ; src = src_hi << 8
        stx mos8(__rc5)
        stz mos8(__rc6)         ; dst = $A000
        lda #$A0
        sta mos8(__rc7)
        lda mos8(__rc2)
        sta RAM_BANK
        lda #32                 ; 32 pages = 8 KB
        sta mos8(__rc9)
1:      ldy #0
        php
        sei
        ldx ROM_BANK
        lda mos8(__rc8)
        sta ROM_BANK
2:      lda (mos8(__rc4)),y
        sta (mos8(__rc6)),y
        iny
        bne 2b
        stx ROM_BANK
        plp
        inc mos8(__rc5)
        inc mos8(__rc7)
        dec mos8(__rc9)
        bne 1b
        rts
