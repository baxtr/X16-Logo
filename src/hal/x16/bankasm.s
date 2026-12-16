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
;
; Cache tables live in unused golden RAM ($0491-$04F8, memmap.h) to keep
; resident low RAM free for the C soft stack.

RAM_BANK = $00

        .globl bank_stack, bank_slot, bank_sidx, bank_lru, slot_bank, miss_rc
bank_stack = $0491              ; [16] saved logical banks ($0491-$04A0)
bank_slot  = $04A1              ; [18] physical RAM bank per logical b ($04A1-$04B2)
bank_sidx  = $04B3              ; [18] cache slot index per logical b ($04B3-$04C4)
bank_lru   = $04C5              ; [17] MRU-ordered slot indices ($04C5-$04D5)
slot_bank  = $04D6              ; [17] logical bank per cache slot ($04D6-$04E6)
miss_rc    = $04E7              ; [18] __rc2..__rc19 saved across miss ($04E7-$04F8)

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

; Common tail: map logical bank Y (0 = resident), update bank_cur & LRU
; (skipped completely when cache_evict == 0 on 512 KB+ systems), then
; restore X and A and return.
map_y:
        sty mos8(bank_cur)
        cpy #0
        beq done                ; 0 = resident: no code bank to map
        lda bank_slot,y         ; physical RAM bank (0 = cache miss)
        beq miss
        sta RAM_BANK
        lda mos8(cache_evict)   ; 0 when all code banks fit: skip LRU
        beq done
        lda bank_sidx,y         ; A = slot index 0..cache_last
        cmp bank_lru            ; already MRU (lru[0])?
        beq done
        ; Move slot A to front of bank_lru[0..cache_last].
        ldx #1
1:      cmp bank_lru,x
        beq 2f
        inx
        cpx mos8(cache_last)
        bne 1b
2:      tay                     ; save slot in Y
lru_front:
        lda bank_lru-1,x        ; shift lru[0..x-1] right by 1
        sta bank_lru,x
        dex
        bne lru_front
        sty bank_lru
done:
        plx
        pla
        rts

; Cache miss: save __rc2..__rc19 into miss_rc (non-reentrant: bank_miss
; only performs resident I/O), call C bank_miss(Y), restore __rc2..__rc19,
; and rotate the victim slot (at cache_last) to lru[0].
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
        ldx mos8(cache_last)    ; move victim slot bank_lru[cache_last] -> lru[0]
        ldy bank_lru,x
        bra lru_front
