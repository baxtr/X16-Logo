; mouseirq.s — sampling the mouse: a task of the 60 Hz dispatcher
; (vsync.s), for MOUSEPOS, BUTTON, BUTTONP and CLICKPOS.
;
; Why in the interrupt: a Logo program looks at the mouse only now and
; then; a quick press between two looks would be lost. Sampled every
; frame, the last press (which button, and where) is kept until BUTTON
; reads it. vsync.s calls mouse_task once a frame (on VSYNC), from code
; bank 11, with interrupts disabled; it does nothing until the first
; mouse primitive sets ms_on (sndbank.c mouse_start_x16). The rules for
; tasks are in vsync.s's header.
;
; Uses A and X; saves Y and the zero page it borrows.

MOUSE_GET = $FF6B               ; KERNAL: X = zero-page address for x, y
R0        = $02                 ; KERNAL r0-r1, where MOUSE_GET puts them

; golden RAM (src/core/memmap.h; read by C through sound.h)
        .globl ms_on, ms_x, ms_y, ms_b, ms_click, ms_cx, ms_cy, ms_clicks
ms_on     = $0470               ; 1: sample the mouse each VSYNC
ms_x      = $0471               ; [2] position in pixels
ms_y      = $0473               ; [2]
ms_b      = $0475               ; buttons held
ms_prev   = $0476               ; buttons held at the last VSYNC
ms_click  = $0477               ; last press: 1 left, 2 right, 3 middle
ms_cx     = $0478               ; [2] where it was
ms_cy     = $047A               ; [2]
ms_clicks = $0490               ; presses so far, for WHEN [click]

        .section .bankpin.text.mouseirq,"ax",@progbits

; mouse_task_reset: no press remembered (vs_install, interrupts off).
        .globl mouse_task_reset
mouse_task_reset:
        stz ms_prev
        stz ms_click
        rts

; mouse_task: one frame. Position and buttons into ms_x/ms_y/ms_b, and a
; new press (a button down now that wasn't last time) into ms_click with
; its position. MOUSE_GET writes x and y to zero page r0-r1 ($02-$05),
; which the interrupted program may be using, so they are saved on the
; stack and put back. (The KERNAL's own interrupt code does the same
; around its MOUSE_GET. It sets the interrupt flag and maps RAM bank 0
; while it runs, then puts our bank back.)
        .globl mouse_task
mouse_task:
        lda ms_on
        bne 0f
        rts                     ; off until the first mouse primitive
0:      phy
        ldy #3
1:      lda R0,y                ; save r0-r1
        pha
        dey
        bpl 1b
        ldx #R0
        jsr MOUSE_GET           ; A = buttons (X = wheel, unused)
        and #7                  ; left, right, middle
        sta ms_b
        lda R0                  ; position
        sta ms_x
        lda R0+1
        sta ms_x+1
        lda R0+2
        sta ms_y
        lda R0+3
        sta ms_y+1
        ldy #0
2:      pla                     ; r0-r1 back
        sta R0,y
        iny
        cpy #4
        bne 2b
        lda ms_prev             ; pressed since last time?
        eor #$FF
        and ms_b
        beq 5f
        ldx #1                  ; which: left (bit 0) first, then right,
3:      lsr                     ; then middle
        bcs 4f
        inx
        bra 3b
4:      stx ms_click
        inc ms_clicks           ; one more press (WHEN [click], motion.h)
        lda ms_x                ; and where
        sta ms_cx
        lda ms_x+1
        sta ms_cx+1
        lda ms_y
        sta ms_cy
        lda ms_y+1
        sta ms_cy+1
5:      lda ms_b
        sta ms_prev
        ply
        rts
