; sndirq.s — the background sound queue (BGTONE): a task of the 60 Hz
; dispatcher (vsync.s), playing queued notes on PSG voice 1.
;
; Why in the interrupt: BGTONE returns at once, so something outside the
; Logo program has to start each queued note when the previous one ends.
; vsync.s calls snd_task once a frame (on VSYNC), from code bank 11, with
; interrupts disabled; the rules for tasks are in vsync.s's header.
;
; The queue (written by sndbank.c snd_bg_add) is a ring of 16 notes in
; separate byte arrays in golden RAM: PSG frequency word (lo/hi), PSG
; register 2 (speakers + volume; 0 for a rest) and length in ticks
; (lo/hi, >= 1). C adds at bgq_tail, the task takes from bgq_head; each
; side writes only its own index, and C fills an entry before moving
; bgq_tail past it, so no locking is needed. bg_ticks counts down the
; note playing; bg_busy is 1 from a note's start until the queue runs
; dry.
;
; Uses A and X (as tasks may); VERA through vera_save / vera_restore.

VERA_ADDR_L = $9F20
VERA_ADDR_M = $9F21
VERA_ADDR_H = $9F22
VERA_DATA0  = $9F23
PSG_VOICE1  = $1F9C4            ; voice 1's 4 registers in VRAM
QMASK       = 15                ; 16 entries

; golden RAM (src/core/memmap.h: GOLDEN_SOUND)
        .globl bgq_lo, bgq_hi, bgq_vol, bgq_tl, bgq_th
        .globl bgq_head, bgq_tail, bg_ticks, bg_busy
bgq_lo    = $0400               ; [16] PSG frequency word, low byte
bgq_hi    = $0410               ; [16]   high byte
bgq_vol   = $0420               ; [16] PSG register 2 ($C0|volume, 0 = rest)
bgq_tl    = $0430               ; [16] length in ticks, low byte
bgq_th    = $0440               ; [16]   high byte
bgq_head  = $0450               ; next entry to play (the task's)
bgq_tail  = $0451               ; next free entry (C's)
bg_ticks  = $0452               ; [2] ticks left of the note playing
bg_busy   = $0454               ; 1 while a queued note is playing

        .section .bankpin.text.sndirq,"ax",@progbits

; snd_task_reset: an empty queue, nothing playing (vs_install, with
; interrupts off). Uses nothing but memory.
        .globl snd_task_reset
snd_task_reset:
        stz bgq_head
        stz bgq_tail
        stz bg_ticks
        stz bg_ticks+1
        stz bg_busy
        rts

; snd_task: one frame. Count down the note playing; when it ends, start
; the next queued note, or silence voice 1 if the queue is empty.
        .globl snd_task
snd_task:
        lda bg_ticks
        ora bg_ticks+1
        beq next                ; nothing playing: try the queue
        lda bg_ticks            ; bg_ticks -= 1 (16-bit)
        bne 1f
        dec bg_ticks+1
1:      dec bg_ticks
        lda bg_ticks
        ora bg_ticks+1
        bne done                ; the note goes on
next:   ldx bgq_head
        cpx bgq_tail
        beq idle                ; queue empty
        jsr vera_save
        lda #<PSG_VOICE1        ; port 0 at voice 1's registers,
        sta VERA_ADDR_L         ; incrementing
        lda #>PSG_VOICE1
        sta VERA_ADDR_M
        lda #$11                ; bit 16 of the address, increment 1
        sta VERA_ADDR_H
        lda bgq_lo,x            ; frequency word
        sta VERA_DATA0
        lda bgq_hi,x
        sta VERA_DATA0
        lda bgq_vol,x           ; speakers + volume (0: a rest)
        sta VERA_DATA0
        lda #$3F                ; square wave, 50% pulse
        sta VERA_DATA0
        jsr vera_restore
        lda bgq_tl,x            ; play for this many ticks
        sta bg_ticks
        lda bgq_th,x
        sta bg_ticks+1
        lda #1
        sta bg_busy
        inx                     ; entry used: hand it back to C
        txa
        and #QMASK
        sta bgq_head
done:   rts
idle:   lda bg_busy
        beq done                ; already silent
        jsr vera_save
        lda #<(PSG_VOICE1+2)    ; register 2: volume 0, speakers off
        sta VERA_ADDR_L
        lda #>(PSG_VOICE1+2)
        sta VERA_ADDR_M
        lda #$01                ; bit 16, no increment
        sta VERA_ADDR_H
        stz VERA_DATA0
        jsr vera_restore
        stz bg_busy
        rts
