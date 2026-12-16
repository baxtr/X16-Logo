; motion.s — the motion task: moves turtles by themselves (SETSPEED,
; SETVELOCITY), once a frame, from the 60 Hz dispatcher (vsync.s).
;
; What it does, for each moving turtle (see src/services/motion.h for
; the model, the table and who writes what):
;   1. position += velocity (fix16 += 8.16, in the motion table);
;   2. the edge mode: WRAP moves it a screen width/height back (and
;      notes how far, so the trail can be drawn unwrapped); FENCE stops
;      it where it was; WINDOW stops it at the coordinate limit;
;   3. its sprite to the new pixel (sprite attribute bytes 2-5);
;   4. with the pen down, a trail: a line due (MT_PEND), or every DOTN
;      frames a dot's pixel into the ring. It never draws: the Logo side
;      does (services/motion.c motion_drain), between instructions.
; The C version of the same steps is services/motion_res.c motion_tick
; (the host's); the golden test tests/motion.lg (its screen checksum
; included) holds them to the same results.
;
; Why resident, not in code bank 11 with the other tasks: the table is
; in RAM bank 5 (MOTION_BANK), and code running from a bank can't map
; another. vs_irq calls motion_task after the bank-11 tasks; this maps
; bank 5 itself, and vs_irq puts the interrupted program's bank back.
;
; Cost: ~20 cycles a frame per turtle not moving, ~250 per moving one
; (32 moving turtles: ~8,000 cycles, 6% of a frame).
;
; Registers: A and X (the KERNAL saved them); Y is saved here. Zero page
; isn't touched: temporaries are in golden RAM.

VERA_ADDR_L = $9F20
VERA_ADDR_M = $9F21
VERA_ADDR_H = $9F22
VERA_DATA0  = $9F23
VERA_ISR    = $9F27
RAM_BANK    = $00
MOTION_BANK = 5                 ; services/motion.h

; golden RAM (src/core/memmap.h); C reads and writes these directly
        .globl mt_on, mt_any, mt_waitonly, mt_inwait
mt_on       = $047D             ; 1 once a turtle has moved: run the task
mt_any      = $047E             ; 1: a trail is due (C draws, clears it)
mt_waitonly = $047F             ; 1 (test builds): move only during WAIT
mt_inwait   = $0480             ; 1 while hal_wait_ticks waits
NX          = $0481             ; [4] the new x (fix16), before it is kept
NY          = $0485             ; [4] the new y
PX          = $0489             ; [2] its pixel column
PY          = $048B             ; [2] its pixel row

; the motion table (services/motion.h): field f of turtle i (X register)
; is at MT + f*32 + i
MT      = $A000
FLAGS   = MT + 0*32
X0      = MT + 1*32             ; x, fix16, low byte first
Y0      = MT + 5*32             ; y
UXL     = MT + 9*32             ; pixels wrapped since the trail was drawn
UXH     = MT + 10*32
UYL     = MT + 11*32
UYH     = MT + 12*32
PEND    = MT + 13*32            ; 1: a line trail is due
VX0     = MT + 14*32            ; velocity, 8.16 a frame
VY0     = MT + 17*32
DOTN    = MT + 20*32            ; dots every DOTN frames
DOTC    = MT + 21*32            ;   frames since the last
RING    = MT + 39*32            ; the dot ring: 5 arrays of 32
RB_N    = RING + 0*32           ;   turtle number
RB_XL   = RING + 1*32           ;   pixel x, y
RB_XH   = RING + 2*32
RB_YL   = RING + 3*32
RB_YH   = RING + 4*32
G       = RING + 5*32           ; single bytes:
G_HEAD  = G + 0                 ;   the ring's head (ours) and tail (C's)
G_TAIL  = G + 1
G_W     = G + 2                 ;   [2] screen width, height (pixels)
G_H     = G + 4
G_HW    = G + 6                 ;   [2] half of each
G_HH    = G + 8
G_MODE  = G + 10                ;   0 WRAP, 1 WINDOW, 2 FENCE (turtle.h)
MF_MOVING  = $01                ; FLAGS bits (motion.h)
MF_SHOWN   = $02
MF_PEN     = $04
MF_DOTS    = $08
MF_STOPPED = $20
RING_MASK  = 31

        .section .text.motion,"ax",@progbits

; void motion_task(void): one frame of motion, from vs_irq.
        .globl motion_task
motion_task:
        lda VERA_ISR            ; only on VSYNC (vs_tick decides the same
        and #1                  ; for the bank-11 tasks)
        beq 9f
        lda mt_on               ; nothing has moved yet
        beq 9f
        lda mt_waitonly         ; test builds: only while WAIT waits, so
        beq 1f                  ; results don't depend on timing
        lda mt_inwait
        beq 9f
1:      phy
        lda #MOTION_BANK        ; the table (vs_irq restores the bank)
        sta RAM_BANK
        jsr vera_save           ; sprites are written through VERA port 0
        ldx #31                 ; every turtle, 32 down to 1
2:      lda FLAGS,x
        lsr                     ; MF_MOVING into carry
        bcc 3f
        jsr move_one
3:      dex
        bpl 2b
        jsr vera_restore
        ply
9:      rts

; move_one: turtle X (0-31) one frame on. Keeps X; uses A and Y.
move_one:
        ; ---- 1. NX, NY = position + velocity (32-bit + 24-bit signed) ----
        clc
        lda X0,x
        adc VX0,x
        sta NX
        lda X0+32,x
        adc VX0+32,x
        sta NX+1
        lda X0+64,x
        adc VX0+64,x
        sta NX+2
        ldy #0                  ; the velocity's top byte, sign-extended
        lda VX0+64,x            ; (ldy, lda, dey, tya leave carry alone)
        bpl 1f
        dey
1:      tya
        adc X0+96,x
        sta NX+3
        clc
        lda Y0,x
        adc VY0,x
        sta NY
        lda Y0+32,x
        adc VY0+32,x
        sta NY+1
        lda Y0+64,x
        adc VY0+64,x
        sta NY+2
        ldy #0
        lda VY0+64,x
        bpl 1f
        dey
1:      tya
        adc Y0+96,x
        sta NY+3
        jsr pixels              ; PX, PY from NX, NY

        ; ---- 2. the edges ----
        lda G_MODE
        beq wrap                ; 0: WRAP
        cmp #2
        beq fence
        ; WINDOW: anywhere up to the coordinate limit (TURTLE_LIMIT,
        ; 8191): the whole part's top byte + $20 must be within $00-$3F
        lda NX+3
        clc
        adc #$20
        and #$C0
        bne stop
        lda NY+3
        clc
        adc #$20
        and #$C0
        bne stop
        jmp keep
fence:  ; FENCE: the pixel must stay on the screen, else it stops here
        lda PX+1
        bmi stop                ; left of the screen
        lda PX
        cmp G_W
        lda PX+1
        sbc G_W+1
        bcs stop                ; PX >= width
        lda PY+1
        bmi stop                ; above
        lda PY
        cmp G_H
        lda PY+1
        sbc G_H+1
        bcs stop                ; PY >= height
        jmp keep
stop:   ; stopped where it was: not moving any more, and C can tell why
        lda FLAGS,x
        and #$FF ^ MF_MOVING    ; not moving ...
        ora #MF_STOPPED         ; ... because an edge stopped it
        sta FLAGS,x
        rts
wrap:   ; WRAP: off one side, on at the other (one wrap a frame at most:
        ; 127 steps a frame is less than a screen). U notes the jump so
        ; the trail's line goes on past the edge (unwrapped = now + U).
        lda PX+1
        bpl 1f
        jsr x_plus_w            ; off the left: x += width
        bra 2f
1:      lda PX
        cmp G_W
        lda PX+1
        sbc G_W+1
        bcc 2f
        jsr x_minus_w           ; off the right: x -= width
2:      lda PY+1
        bpl 3f
        jsr y_minus_h           ; above the top (y too large): y -= height
        bra keep
3:      lda PY
        cmp G_H
        lda PY+1
        sbc G_H+1
        bcc keep
        jsr y_plus_h            ; below the bottom: y += height

keep:   ; ---- the new position stays ----
        lda NX
        sta X0,x
        lda NX+1
        sta X0+32,x
        lda NX+2
        sta X0+64,x
        lda NX+3
        sta X0+96,x
        lda NY
        sta Y0,x
        lda NY+1
        sta Y0+32,x
        lda NY+2
        sta Y0+64,x
        lda NY+3
        sta Y0+96,x

        ; ---- 3. the sprite: attribute bytes 2-5 of sprite i + 1, at
        ; VRAM $1FC00 + 8 * (i + 1) + 2 = $1FC0A + 8i ----
        lda FLAGS,x
        and #MF_SHOWN
        beq 4f
        txa
        asl
        asl
        asl
        clc
        adc #$0A
        sta VERA_ADDR_L
        lda #$FC
        adc #0
        sta VERA_ADDR_M
        lda #$11                ; VRAM bit 16; increment 1
        sta VERA_ADDR_H
        sec                     ; x - 8, y - 8: the sprite's top left
        lda PX                  ; (16x16, centred), 10 bits
        sbc #8
        sta VERA_DATA0
        lda PX+1
        sbc #0
        and #3
        sta VERA_DATA0
        sec
        lda PY
        sbc #8
        sta VERA_DATA0
        lda PY+1
        sbc #0
        and #3
        sta VERA_DATA0

4:      ; ---- 4. the trail ----
        lda FLAGS,x
        and #MF_PEN
        beq 9f                  ; pen up: none
        lda FLAGS,x
        and #MF_DOTS
        bne 5f
        lda #1                  ; a line: due from where it was last drawn
        sta PEND,x
        sta mt_any
9:      rts
5:      inc DOTC,x              ; a dot every DOTN frames
        lda DOTC,x
        cmp DOTN,x
        bcc 9b
        stz DOTC,x
        ldy G_HEAD              ; room in the ring? (head + 1 == tail: full;
        tya                     ; the dot is dropped, a gap)
        inc a
        and #RING_MASK
        cmp G_TAIL
        beq 9b
        pha                     ; the new head, kept until the entry is in
        txa
        inc a                   ; turtle number = i + 1
        sta RB_N,y
        lda PX
        sta RB_XL,y
        lda PX+1
        sta RB_XH,y
        lda PY
        sta RB_YL,y
        lda PY+1
        sta RB_YH,y
        pla
        sta G_HEAD              ; last: C reads up to the head
        lda #1
        sta mt_any
        rts

; PX = round(NX) + half width; PY = half height - round(NY). Rounding:
; the fraction's top bit, by carry (cmp #$80 sets it when >= $80).
pixels:
        lda NX+1
        cmp #$80
        lda NX+2
        adc G_HW
        sta PX
        lda NX+3
        adc G_HW+1
        sta PX+1
        lda NY+1                ; R = round(NY) into PY first ...
        cmp #$80
        lda NY+2
        adc #0
        sta PY
        lda NY+3
        adc #0
        sta PY+1
        sec                     ; ... then PY = half height - R
        lda G_HH
        sbc PY
        sta PY
        lda G_HH+1
        sbc PY+1
        sta PY+1
        rts

; The wraps: the whole part of NX or NY (bytes 2-3) and the pixel move
; by a screen width or height, and U by the opposite of the pixel's move
; (the pixel moves by +-k: U -= k, so now + U is where it would be).
x_plus_w:                       ; x += W; PX += W; U -= W
        clc
        lda NX+2
        adc G_W
        sta NX+2
        lda NX+3
        adc G_W+1
        sta NX+3
        clc
        lda PX
        adc G_W
        sta PX
        lda PX+1
        adc G_W+1
        sta PX+1
        sec
        lda UXL,x
        sbc G_W
        sta UXL,x
        lda UXH,x
        sbc G_W+1
        sta UXH,x
        rts
x_minus_w:                      ; x -= W; PX -= W; U += W
        sec
        lda NX+2
        sbc G_W
        sta NX+2
        lda NX+3
        sbc G_W+1
        sta NX+3
        sec
        lda PX
        sbc G_W
        sta PX
        lda PX+1
        sbc G_W+1
        sta PX+1
        clc
        lda UXL,x
        adc G_W
        sta UXL,x
        lda UXH,x
        adc G_W+1
        sta UXH,x
        rts
y_minus_h:                      ; above the top: y -= H; PY += H; U -= H
        sec
        lda NY+2
        sbc G_H
        sta NY+2
        lda NY+3
        sbc G_H+1
        sta NY+3
        clc
        lda PY
        adc G_H
        sta PY
        lda PY+1
        adc G_H+1
        sta PY+1
        sec
        lda UYL,x
        sbc G_H
        sta UYL,x
        lda UYH,x
        sbc G_H+1
        sta UYH,x
        rts
y_plus_h:                       ; below the bottom: y += H; PY -= H; U += H
        clc
        lda NY+2
        adc G_H
        sta NY+2
        lda NY+3
        adc G_H+1
        sta NY+3
        sec
        lda PY
        sbc G_H
        sta PY
        lda PY+1
        sbc G_H+1
        sta PY+1
        clc
        lda UYL,x
        adc G_H
        sta UYL,x
        lda UYH,x
        adc G_H+1
        sta UYH,x
        rts
