; bankasm.s — fast register-preserving demand-paged code bank switching (resident).
;
; bank_enter_asm: input Y = logical bank (0 = resident/suspend, 1..CODE_BANKS).
;   Pushes bank_cur onto bank_stack[bank_bsp++], maps Y into $A000-$BFFF
;   (calling C bank_miss on a cache miss), and preserves A, X and all
;   llvm-mos imaginary registers __rc2..__rc19 so FAR wrappers need zero
;   register spills or soft-stack frames.
;
; bank_leave_asm: pops previous logical bank from bank_stack[--bank_bsp]
;   and maps it. Preserves A, X and __rc2..__rc19.
;
; bank_map_asm: input Y = logical bank. Sets bank_cur = Y and maps Y
;   without touching bank_stack (used by error.c before longjmp).

RAM_BANK    = $00
CACHE_BANK0 = 2                 ; must match src/core/memmap.h
CACHE_BANKS = 3                 ; must match src/core/memmap.h

        .section .text.bankasm,"ax",@progbits

        .globl bank_enter_asm
bank_enter_asm:
        pha
        phx
        ldx mos8(bank_bsp)
        lda mos8(bank_cur)
        sta bank_stack,x
        inc mos8(bank_bsp)
        bra map_y

        .globl bank_leave_asm
bank_leave_asm:
        pha
        phx
        dec mos8(bank_bsp)
        ldx mos8(bank_bsp)
        ldy bank_stack,x
        bra map_y

        .globl bank_map_asm
bank_map_asm:
        pha
        phx

; Common tail: map logical bank Y (0 = resident), update bank_cur & LRU,
; then restore X and A and return.
map_y:
        sty mos8(bank_cur)
        cpy #0
        beq done                ; 0 = resident: no code bank to map
        lda bank_slot,y         ; physical RAM bank (0 = cache miss)
        beq miss
        sta RAM_BANK
        sec
        sbc #CACHE_BANK0        ; A = slot index 0..CACHE_BANKS-1
        cmp bank_lru            ; already MRU (lru[0])?
        beq done
        ; Move slot A to front of bank_lru[0..CACHE_BANKS-1].
        ; Find position X of A in bank_lru[1..CACHE_BANKS-1].
        ldx #1
1:      cmp bank_lru,x
        beq 2f
        inx
        cpx #(CACHE_BANKS - 1)
        bne 1b
2:      tay                     ; save slot in Y
3:      lda bank_lru-1,x        ; shift lru[0..x-1] right by 1
        sta bank_lru,x
        dex
        bne 3b
        sty bank_lru
done:
        plx
        pla
        rts

; Cache miss: save __rc2..__rc19 into miss_rc (non-reentrant: bank_miss
; only performs resident I/O), call C bank_miss(Y), restore __rc2..__rc19.
miss:
        ldx #17
1:      lda mos8(__rc2),x
        sta miss_rc,x
        dex
        bpl 1b
        tya                     ; argument b in A
        jsr bank_miss           ; returns physical RAM bank in A
        sta RAM_BANK
        ldx #17
2:      lda miss_rc,x
        sta mos8(__rc2),x
        dex
        bpl 2b
        plx
        pla
        rts
