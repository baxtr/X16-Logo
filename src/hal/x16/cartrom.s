; cartrom.s — read cartridge ROM (file.c's cartridge library). Code
; bank 15 (BANK_FILES).
;
; Cartridge ROM banks (32-255) appear at $C000-$FFFF in place of the
; KERNAL when their number is in the ROM bank register ($01). While one
; is mapped, an interrupt would take its vector from the cartridge, not
; the KERNAL, so interrupts are kept off for the few cycles it is (the
; KERNAL's own ROM banks have handlers for this; cartridge banks don't).
; Our code runs from RAM ($A000-$BFFF), which the ROM bank doesn't affect.

ROM_BANK = $01

        .section .bank15.text.cartrom,"ax",@progbits

; uint8_t cart_get(struct cart_pos *p /*rc2-rc3*/): the byte at p (an
; address $C000-$FFFF, then a bank), and move p on by one: past $FFFF
; to $C000 in the next bank. Uses rc4-rc5 (caller-saved).
        .globl cart_get
cart_get:
        ldy #0                  ; the address, to rc4-rc5
        lda (__rc2),y
        sta __rc4
        iny
        lda (__rc2),y
        sta __rc5
        iny
        lda (__rc2),y           ; the bank
        php                     ; interrupts as they were, after
        sei
        ldx ROM_BANK
        sta ROM_BANK
        lda (__rc4)
        stx ROM_BANK
        plp
        tax                     ; the byte, kept in X
        inc __rc4               ; on by one
        bne 1f
        inc __rc5
        bne 1f
        lda #$C0                ; past $FFFF: $C000 in the next bank
        sta __rc5
        lda (__rc2),y           ; y = 2: the bank
        inc a
        sta (__rc2),y
1:      ldy #0
        lda __rc4
        sta (__rc2),y
        iny
        lda __rc5
        sta (__rc2),y
        txa
        rts
