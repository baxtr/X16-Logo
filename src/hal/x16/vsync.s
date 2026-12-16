; vsync.s — the 60 Hz interrupt dispatcher: one handler, chained in front
; of the KERNAL's, that runs X16 Logo's background tasks once a frame.
;
; Why one dispatcher: several things must happen outside the Logo
; program, on time, every frame - the background sound queue (BGTONE),
; sampling the mouse so presses aren't missed, and (Step 9) moving
; sprites and raising WHEN events. Each is a "task" in its own file; this
; file installs the handler, decides whether the interrupt is a VSYNC,
; and calls the tasks that are on. Adding a task means one more call in
; vs_tick below and a flag to turn it on; the tasks don't know about
; each other.
;
; The tasks (all in code bank 11, BANK_VSYNC in src/core/bank.h):
;   snd_task    sndirq.s    the BGTONE queue on PSG voice 1 (always run:
;                           it returns at once when nothing is queued)
;   mouse_task  mouseirq.s  position, buttons and the last click, when
;                           ms_on is set (the first mouse primitive)
; and one resident task, called by vs_irq after those:
;   motion_task motion.s    turtles moving by themselves (SETSPEED ...)
;                           and WHEN's checks; in RAM bank 5 with its
;                           table (see motion.s)
;
; How it is installed: vs_install (bank 11) by the first user - the first
; BGTONE (sndbank.c snd_bg_add) or mouse primitive (mouse_start_x16) - and
; removed at exit (sound.c snd_shutdown_x16). It stays installed once
; installed: with no task on, a frame costs ~40 cycles.
;
; Where things live, to keep low RAM for the C stack:
;  - vs_irq, the resident entry, only maps bank 11, calls vs_tick there,
;    and puts the interrupted program's bank back;
;  - everything else is in bank 11;
;  - variables are in golden RAM (src/core/memmap.h).
;
; Rules for a task (see also the tasks' own headers):
;  - It runs with interrupts disabled, in the middle of whatever the main
;    program was doing, so it must be short (a frame is 133,000 cycles at
;    8 MHz; aim for a few thousand at most).
;  - It may use A and X freely (the KERNAL saved them before jumping
;    through CINV); it must save and restore Y and any zero page it uses.
;  - A task that touches VERA calls vera_save first and vera_restore
;    after: the main program may be half-way through a VERA access.
;  - It talks to C only through golden-RAM variables, each written by one
;    side only (or with SEI around the C side's writes).

VERA_ADDR_L = $9F20
VERA_ADDR_M = $9F21
VERA_ADDR_H = $9F22
VERA_CTRL   = $9F25
VERA_ISR    = $9F27
RAM_BANK    = $00
CINV        = $0314             ; KERNAL IRQ vector
BANK_VSYNC  = 11                ; must match src/core/bank.h
MOTION_BANK = 5                 ; services/motion.h

; golden RAM (src/core/memmap.h)
        .globl vs_on
old_vec   = $0455               ; [2] the KERNAL's handler, to chain to
save_ctrl = $0457               ; VERA state while a task uses port 0
save_l    = $0458
save_m    = $0459
save_h    = $045A
vs_on     = $047C               ; 1 while vs_irq is installed

; ---- resident --------------------------------------------------------

        .section .text.vsync,"ax",@progbits

; void vs_remove(void): put the KERNAL's handler back (at exit). Safe to
; call when not installed.
        .globl vs_remove
vs_remove:
        lda vs_on
        beq 1f
        sei                     ; no interrupt while the vector is half-set
        lda old_vec
        sta CINV
        lda old_vec+1
        sta CINV+1
        stz vs_on
        cli
1:      rts

; The interrupt entry (CINV points here once installed): run vs_tick from
; code bank 11, whatever RAM bank the interrupted program had mapped,
; then go on to the KERNAL's handler, which ends the interrupt.
vs_irq:
        lda RAM_BANK            ; the interrupted program's bank
        pha
        lda #BANK_VSYNC
        sta RAM_BANK
        jsr vs_tick
        lda #MOTION_BANK        ; the motion task and its table: bank 5
        sta RAM_BANK
        jsr motion_task
        pla
        sta RAM_BANK
        jmp (old_vec)

; Save VERA's CTRL and data port 0's address, and select port 0, for a
; task that writes VERA (the main program may be in the middle of an
; access through either port). Uses A. Resident, so the motion task can
; call it with bank 5 mapped.
        .globl vera_save
vera_save:
        lda VERA_CTRL
        sta save_ctrl
        and #$7E                ; ADDRSEL = 0; never set bit 7 (reset)
        sta VERA_CTRL
        lda VERA_ADDR_L
        sta save_l
        lda VERA_ADDR_M
        sta save_m
        lda VERA_ADDR_H
        sta save_h
        rts

; Put back what vera_save saved. Uses A.
        .globl vera_restore
vera_restore:
        lda save_l              ; ADDRSEL is still 0: port 0's address
        sta VERA_ADDR_L
        lda save_m
        sta VERA_ADDR_M
        lda save_h
        sta VERA_ADDR_H
        lda save_ctrl
        and #$7F
        sta VERA_CTRL           ; the caller's ADDRSEL/DCSEL back
        rts

; ---- code bank 11 ------------------------------------------------------

        .section .bank11.text.vsync,"ax",@progbits

; void vs_install(void): chain vs_irq in front of the KERNAL's handler,
; once (later calls return at once). The tasks' own state is set up by
; their starters (snd_task's queue empty, mouse_task off until
; mouse_start_x16): see snd_task_reset.
        .globl vs_install
vs_install:
        lda vs_on
        bne 1f                  ; installed already
        sei                     ; no interrupt while the vector is half-set
        jsr snd_task_reset      ; an empty queue, nothing playing
        jsr mouse_task_reset    ; no press remembered
        lda CINV                ; remember the KERNAL's handler ...
        sta old_vec
        lda CINV+1
        sta old_vec+1
        lda #<vs_irq            ; ... and put ours in front of it
        sta CINV
        lda #>vs_irq
        sta CINV+1
        lda #1
        sta vs_on
        cli
1:      rts

; One interrupt. VERA raises several kinds (VSYNC, line, sprite
; collision, AFLOW); only VSYNC, once a frame, runs the tasks. The ISR
; bit isn't cleared here: the KERNAL's handler does that.
vs_tick:
        lda VERA_ISR
        and #1                  ; VSYNC?
        beq 1f                  ; another kind: nothing to do
        jsr mouse_task          ; first, so a click's position is this
                                ; frame's (it returns at once if off)
        jsr snd_task
1:      rts
