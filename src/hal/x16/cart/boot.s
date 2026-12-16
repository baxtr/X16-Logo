; boot.s — the cartridge's boot code: ROM bank 32, $C000-$FFFF.
;
; The cartridge build (make cart, tools/make_cart.py) puts X16 Logo in
; cartridge ROM: this bank, then from bank 33 on a stream of 256-byte
; pages: LOGO.PRG (without its load address), LOGO.BNK, and the Logo
; library (a directory, then the files; read by ../file.c). Code still
; runs from RAM exactly as when loaded from the SD card: this code
; copies the program into low RAM and the code banks into RAM banks
; 1-17, then starts the program as BASIC's SYS would. The cartridge's
; copy of LOGO.PRG has hal_code_source = 'C' (make_cart.py), so it
; doesn't load LOGO.BNK from the SD card (x16/system.c).
;
; How the X16 boots a cartridge (KERNAL r49, kernal/drivers/x16/x16.s
; boot_cartridge; Programmer's Reference Guide, "Booting from
; Cartridges"): after setting up the screen, sound and the drives, the
; KERNAL looks for "CX16" at $C000 in ROM bank 32 and, if Shift isn't
; held, calls $C004 there (through its jsrfar, which maps bank 32 in)
; with interrupts disabled. If the call returns, the KERNAL starts BASIC.
;
; While a cartridge bank is mapped, interrupts must stay disabled: the
; CPU would take the IRQ vector from the cartridge, not the KERNAL.
; Only this bank has vectors (to an RTI), for a BRK or the NMI button.
;
; The header below, at fixed places, is filled in by make_cart.py;
; ../file.c reads the library's place from it (CART_HDR_* there).

ROM_BANK  = $01
RAM_BANK  = $00
CODE_BANK0 = 1                  ; memmap.h: the code banks start at 1

; Zero page used while copying: BASIC's area ($22-$7F), unused at this
; point (BASIC hasn't started) and set up again by the program.
SRC       = $22                 ; [2] where in the cartridge bank
DST       = $24                 ; [2] where in RAM
SBANK     = $26                 ; the cartridge bank
PAGES     = $27                 ; [2] pages left to copy
BNK_BANK  = $29                 ; LOGO.BNK's place and size, copied
BNK_SRC   = $2A                 ; [2] from the header while bank 32
BNK_PAGES = $2C                 ; [2] is still mapped
ENTRY     = $2E                 ; [2] the program's start (_start)

        .section .boot,"ax",@progbits

; $C000: the signature the KERNAL looks for, and the entry point
        .ascii "CX16"
        jmp boot                ; $C004

; $C007: the header (make_cart.py; ../file.c)
        .ascii "LOGO"           ; $C007 what this cartridge is
        .byte 1                 ; $C00B header version
hdr_prg:                        ; $C00C LOGO.PRG: bank, address, pages
        .byte 0, 0, 0, 0, 0
hdr_bnk:                        ; $C011 LOGO.BNK: bank, address, pages
        .byte 0, 0, 0, 0, 0
hdr_lib:                        ; $C016 the library directory: address, bank
        .byte 0, 0, 0           ; (file.c's struct cart_pos)
hdr_entry:                      ; $C019 _start
        .byte 0, 0

; Copy the copier to RAM (it must keep running while other cartridge
; banks are mapped in), set it up from the header, and run it.
boot:
        ldx #0
1:      lda __copier_load,x
        sta __copier_start,x
        inx
        cpx #__copier_size
        bne 1b
        lda hdr_prg             ; the PRG's place and size ...
        sta SBANK
        lda hdr_prg+1
        sta SRC
        lda hdr_prg+2
        sta SRC+1
        lda hdr_prg+3
        sta PAGES
        lda hdr_prg+4
        sta PAGES+1
        ldx #4                  ; ... and the BNK's, for later
1:      lda hdr_bnk,x
        sta BNK_BANK,x
        dex
        bpl 1b
        lda hdr_entry
        sta ENTRY
        lda hdr_entry+1
        sta ENTRY+1
        lda #$01                ; LOGO.PRG goes to $0801
        sta DST
        lda #$08
        sta DST+1
        jmp copier

no_irq:
        rti

; ---- the copier, run from low RAM ($9E00, the top of where the C
; stack will be; make_cart.py checks LOGO.PRG ends below it) -----------

        .section .copier,"ax",@progbits
copier:
        jsr copy                ; LOGO.PRG
        lda BNK_BANK            ; LOGO.BNK into RAM banks 1-17
        sta SBANK
        lda BNK_SRC
        sta SRC
        lda BNK_SRC+1
        sta SRC+1
        lda BNK_PAGES
        sta PAGES
        lda BNK_PAGES+1
        sta PAGES+1
        stz DST
        lda #$A0
        sta DST+1
        lda #CODE_BANK0
        sta RAM_BANK
        jsr copy
        stz ROM_BANK            ; the KERNAL back, and its interrupts
        cli
        ; Start the program, as SYS would. The return address on the
        ; stack is the KERNAL's (jsrfar): when the program ends (BYE)
        ; it returns there and the KERNAL starts BASIC.
        jmp (ENTRY)

; Copy PAGES pages from cartridge bank SBANK at SRC to DST. A source
; past $FFFF goes on at $C000 in the next bank; a destination reaching
; $C000 goes on at $A000 in the next RAM bank.
copy:
        ldy #0
1:      lda SBANK
        sta ROM_BANK
2:      lda (SRC),y
        sta (DST),y
        iny
        bne 2b
        inc SRC+1
        bne 3f
        lda #$C0
        sta SRC+1
        inc SBANK
3:      inc DST+1
        lda DST+1
        cmp #$C0
        bne 4f
        lda #$A0
        sta DST+1
        inc RAM_BANK
4:      lda PAGES
        bne 5f
        dec PAGES+1
5:      dec PAGES
        lda PAGES
        ora PAGES+1
        bne 1b
        rts

; ---- vectors: a BRK, IRQ or NMI while bank 32 is mapped returns -------

        .section .vectors,"a",@progbits
        .word no_irq            ; $FFFA NMI
        .word boot              ; $FFFC RESET (the KERNAL's, in bank 0)
        .word no_irq            ; $FFFE IRQ, BRK
