# X16 Logo — Action Plan

An educational implementation of the Logo language for the Commander X16
(65C02 @ 8 MHz, 512 KB–2 MB banked RAM, VERA graphics, VERA PSG + YM2151 audio),
running on real hardware and in the official emulator (`x16emu`).

## 1. Toolchain decision

| Option | Verdict |
|---|---|
| Pure 65C02 assembly | Fastest/smallest, but a full Logo (reader, evaluator, GC, ~200 primitives, editor) is too much to write and debug by hand. |
| cc65 C | Works, good X16 headers, but code is ~2–4× slower and larger than llvm-mos. Code size is critical here. |
| **llvm-mos C (C11) + asm hot paths** ✅ | Real optimizer, LTO, zero-page imaginary registers, `mos-cx16-clang` target. Same C core also builds natively on macOS for fast testing. |

Assembly is reserved for: VERA line drawing, GC mark loop, bank-switch trampolines, IRQ handler.

## 2. Memory architecture

Low RAM is ~38 KB (`$0801–$9EFF`); everything else lives in 8 KB windows at
`$A000–$BFFF` selected by writing the bank number to `$00`.

```
$0000-$00FF  zero page: llvm-mos imaginary registers + VM hot state
$0100-$01FF  6502 hardware stack (256 bytes — no deep C recursion!)
$0801-$9EFF  RESIDENT: crt0, evaluator, node access, GC, FAR wrappers,
             VERA driver, number code, C soft stack
$A000-$BFFF  BANKED WINDOW                                      [as built]
   bank 0      KERNAL reserved
   banks 1-10  code and data banks from LOGO.BNK: 1 front end (reader,
               parser), 2 arithmetic, 3 data/logic/misc primitives,
               4 turtle engine + turtle primitives, 5 turtle sprite
               images (data), 6 arrays, mutators, PRINT formatting,
               7 REPL and number text (later the editor), 8 loops and
               APPLY templates, 9 CATCH/THROW and more control,
               10 maths (SIN COS ARCTAN EXP LN POWER)
   banks 11-18 evaluator stack (32,512 16-bit entries)
   banks 19-50 node heap: up to 32 banks → 32,768 handles × 8 bytes
   next        flood-fill stack, sound queue, edit buffer
```

Handles are 15 bits (the top bit marks an immediate small integer), so the
heap tops out at 32,768 nodes = 256 KB. A 512 KB machine (64 banks) gets the
full heap; the minimum is 27 banks (216 KB) with an 8-bank heap. More
code banks go before the stack (2026-12-09: banks 9-10 added this way,
moving stack and heap up; free on any machine of 512 KB or more). See
`src/core/memmap.h`.

Rules:

- **Nodes are 16-bit handles**, not pointers: `bank = HEAP_BASE + (h >> 10)`,
  `addr = $A000 + (h & $3FF) * 8`. Node = tag byte + two 16-bit fields.
  All heap access goes through a tiny accessor layer.
- **Design for 512 KB, scale up with 2 MB.** Detect RAM size at boot
  (`MEMTOP` reports the bank count) and size heap/strings accordingly.
- **Banked code runs in place at `$A000`** (Step 3 replaced the planned
  copy-to-low-RAM overlays). At boot the loader reads `LOGO.BNK` into banks
  1–5 and checks a 4-byte signature at the end of each bank. The rules,
  from `src/core/bank.h`:
  banked code may call resident code directly; resident code reaches a bank
  only through a `FAR` wrapper (`src/core/far.c`, plus `prim_call` for
  primitives); every resident routine that switches banks to reach the heap
  or stack restores the caller's bank before returning; banks never call
  each other directly. `tools/check_banks.py` checks these rules on every
  X16 build.
- **No C recursion for Logo recursion.** Explicit eval stack in banked RAM;
  proper tail calls so recursive spirals run forever.
- **GC**: mark-and-sweep over fixed-size nodes with a free list; mark bits in a
  separate bitmap bank; non-recursive marking.
- ROM cartridge build (Step 8e): cartridge banks 32 on hold a boot bank,
  then LOGO.PRG, LOGO.BNK and the library; the boot code copies the
  program into RAM, where it runs as when loaded from the SD card, and
  library files missing from the SD card are read from the cartridge
  (`src/hal/x16/cart/boot.s`, `tools/make_cart.py`, `src/hal/x16/file.c`).

## 3. Language semantics (reference: UCBLogo)

- Data types: words (interned, case-insensitive), numbers, lists, arrays,
  property lists.
- Numbers: one "number" concept for the user; the representation is
  internal. As built (Step 2): 15-bit immediate integers, exact boxed
  int32, and IEEE single floats (≈7 digits, llvm-mos soft float, ≈13 KB
  of code with the int32 helpers).
- **Precision tiers (to decide by measurement):**
  - *Default float:* IEEE single, or the ROM math library's 5-byte floats
    (≈9 digits; FADD, FMULT, SIN, COS, ATN, SQR, FOUT via `JSRFAR`), which
    would cost almost no code. Benchmark both for speed and size (`+ * /
    SQRT SIN`, number printing) and keep the winner.
  - *Precise mode* for Python-style numeric work: `SETPRECISION "double`
    (name TBD) makes new float results 64-bit IEEE doubles (≈16 digits,
    same results as Python). Code lives in its own bank, so it costs no
    low RAM; slower. Doubles are boxed (payload > one node). Mixed
    arithmetic promotes to the more precise kind.
  - *Fast path:* integers stay exact and fastest; the turtle uses 16.16
    fixed point internally. Not exposed as a separate user type.
  - Possible later: bignum integers (Python-style exact `FACTORIAL 30`).
- Dynamic scope; `TO…END`, `MAKE`, `LOCAL`, `THING`, `OUTPUT`, `STOP`, `RUN`,
  `IF`/`IFELSE`, `REPEAT`/`REPCOUNT`, `CATCH`/`THROW`.
- Words/lists: `FIRST BUTFIRST LAST BUTLAST FPUT LPUT SENTENCE LIST WORD ITEM
  COUNT MEMBER? EMPTY? EQUAL?` …
- Higher-level procedures (`MAP`, `FILTER`, `REDUCE`, `FOREACH`, `FOR`) written
  in Logo in `lib/logolib.lg`, loaded from SD.
- Procedure bodies pre-parsed once ("treeify") with cached primitive arity.

## 4. Source layout & HAL

```
x16-logo/
  Makefile                 # targets: x16, host, run, test, clean
  docs/                    # this plan, design notes, user manual
  src/core/                # portable C: node, gc, symbol, number, reader, printer, eval, error
  src/prims/               # primitive groups (banked code on X16)
  src/services/            # language-neutral native services: turtle engine,
                           # line/fill/dither, sound queue, sprite motion,
                           # events, tiles (Step 4 on)
  src/hal/hal.h            # hardware abstraction interface
  src/hal/x16/             # VERA, audio, KERNAL, banking (C + .s)
  src/hal/host/            # macOS: stdio console, turtle drawing → image file
  src/platform/x16/        # X16-specific startup, linker script tweaks
  lib/logolib.lg           # Logo-defined library procedures
  tests/                   # *.lg + *.expected golden tests (run on host build)
  tools/                   # build helpers (SD image packing, test runner)
```

The host build lets the reader/evaluator/GC be tested in milliseconds with a
native debugger and sanitizers; the emulator is only needed for hardware work.

**Layering rule: the HAL and `src/services/` know nothing about Logo.** They
take and return plain integers, fixed-point values and byte buffers, never
node handles (`obj`), and never call the evaluator or allocate heap nodes.
Logo primitives in `src/prims/` are thin wrappers that convert arguments and
call them. This keeps the services testable on their own, reusable by
another language (see §11, Forth), and free of GC interactions.

## 5. Graphics (VERA)

- Layer 0: 320×240 @ 8 bpp bitmap (76,800 bytes VRAM). Layer 1: text, transparent
  over the drawing, opaque command strip at bottom (split screen).
  `FULLSCREEN` / `TEXTSCREEN` / `SPLITSCREEN` toggle layer config.
- **High-resolution mode (planned, Step 8): 640×480 @ 2 bpp** (4 colours
  chosen with the palette offset; 76,800 bytes, same VRAM budget as the
  default mode), with 640×480 @ 1 bpp as a 2-colour variant. 16 colours
  would need 150 KB, more than VRAM holds. Selected with
  `SETSCREENMODE`/`SETRES`; text layer goes to 80 columns. Pixels share
  bytes, so plotting is read-modify-write and lines are drawn in software
  rather than with the FX line helper (check FX's 2/4 bpp support first).
- **Dithering by default in the 4- and 2-colour modes**, as in C64
  graphic adventures: pen and fill colours that aren't among the mode's
  palette entries are drawn as ordered (4×4 Bayer) patterns of the nearest
  ones; the pattern lookup is `pattern[y & 3][x & 3]` inside the plot
  routine, so it costs little on top of the read-modify-write. `FILL`
  uses the same patterns; a `SETDITHER` switch turns it off.
- To keep that cheap, the graphics HAL has **per-mode pixel routines**
  (plot, line, fill, read pixel) behind a mode table from Step 4 on;
  turtle state is resolution-independent fixed point, so nothing above
  the HAL depends on the mode.
- Lines via the **VERA FX line helper**; software Bresenham fallback for
  `PENREVERSE` (XOR needs read-modify-write).
- **Turtle = hardware sprite**, 32–36 pre-rendered headings in free VRAM
  (`$18400–$195FF`, sprite 1: sprite 0 and `$13000` are the KERNAL's mouse
  pointer). No erase/redraw. Multiple turtles possible later (128 sprites).
- Turtle state in 16.16 fixed point with a sine table.
- `FILL` (scanline flood fill, stack in banked RAM), `LABEL` (ROM charset),
  `WRAP`/`WINDOW`/`FENCE`, `SETPC`/`SETBG` with 256-colour palette.
- Prototype with KERNAL `GRAPH_*` / `FB_*`, then replace.

## 6. Sound

- VERA PSG (16 voices) → `TONE freq duration`, sound effects.
- YM2151 FM (8 voices) → `PLAY [C4 E4 G4]`, `INSTRUMENT n`, using the ROM AUDIO
  bank routines via `JSRFAR`.
- Background sound queue driven by the VSYNC IRQ (60 Hz); `WAIT n` in 1/60 s.

## 7. I/O

- Console in ISO mode (Logo needs `[ ] " : \ |` and lowercase).
- `SAVE`/`LOAD`/`EDIT` via KERNAL file I/O → CMDR-DOS (SD card / host fs in emulator).
- Full-screen `EDIT` in 80×60 text mode, buffer in banked RAM.
- Later: `MOUSEPOS`, `BUTTON?`, joystick.

## 8. Milestones

- [x] **Step 1 — Toolchain & smoke test.** Install llvm-mos-sdk; `make` builds
      `LOGO.PRG`; boots in `x16emu`; proves banked RAM read/write, RAM size
      detection, VERA 320×240×8 bitmap, a sprite, and a PSG beep. Host build of
      the same tree compiles and runs.
- [x] **Step 2 — Core on host.** Node heap, GC, symbols, reader, printer, evaluator
      with `PRINT MAKE TO/END IF REPEAT OUTPUT STOP` + arithmetic. Golden tests.
      *Result:* passes on host; the X16 build is ~9 KB too big for low RAM
      even at `-Oz -flto` (arith/number ≈ 13 KB because of int32/float code).
- [x] **Step 3 — Core on X16.** Resident/banked split, bank loader, REPL
      running in the emulator, GC stress test.
      *Result:* `LOGO.PRG` is 28 KB of the 38.6 KB low RAM (reader/parser/REPL,
      arithmetic and the other primitives live in banks 1–3, 4–7 KB each).
      All golden tests pass in x16emu at 2 MB and 512 KB
      (`make emu-logo-test`). Real-speed timings (`tools/emu_bench.sh`):
      `fib 15` 7.1 s, 1000× `REPEAT` 1.5 s, 500-element list build 2.0 s,
      5000-deep tail loop 12.2 s (≈2.4 ms per user-procedure call, the
      first thing to speed up). Not done yet: moving buffers into golden RAM
      `$0400–$07FF`.
- [x] **Speed-up round 1** (after Step 3). Profiled with an x16emu
      instruction trace mapped to functions and source lines
      (`-trace`, diffing `loop 0` against `loop 50`). Changes: heap and
      stack accessors hand-written in 65C02 assembly (`src/core/raw_x16.s`;
      the C versions remain for the host build), argument collection folded
      into the evaluator loop (it was a separate function whose register
      save/restore cost more than its work), procedure-cache check done
      resident, fast path for `IF` on TRUE/FALSE.
      *Result:* tail loop 12.2 → 7.3 s, `fib 15` 7.1 → 4.5 s, 1000×`REPEAT`
      1.5 → 1.0 s, list build 2.0 → 1.3 s (≈1.6× overall); ≈4,000
      instructions per user-procedure call, about half of them in ~100
      stack/heap accesses.
      *Next ideas, not done:* force zero-page addressing in `raw_x16.s`;
      fewer heap reads per call (read car and cdr together); a cheaper
      non-tail call (≈6,100 instructions per recursion level, vs ≈3,900
      for a tail call: frame push/pop, two conses per call to save the
      old binding); eventually the evaluator's inner loop in assembly.
- [x] **Experiment: low-RAM stack window** (branch `stack-window`, not
      merged). The top 240 evaluator-stack entries in a low-RAM ring,
      spilling to banked RAM in 120-entry blocks, all in assembly; tested
      with windows of 240, 6 and 2. Gain 0–16% (tail loop 14%, `fib` 8%,
      deep recursion 1%), below the 20% required to justify the change.
      Kept from it: `tests/evalstack.lg` (deep stacks, pending inputs,
      STOP/OUTPUT unwinding, GC at depth, stack overflow and recovery) and
      the `deeprec` benchmark.
- [x] **Speed-up round 2: faster procedure calls** (branch `fast-calls`,
      merged). Old input values saved in the frame instead of two heap
      conses per input; one-entry pending-input frames (`K_ARG+i`); up to
      two inputs stored in the call node; `K_PROCRET+k`; fixnum `+`/`-`
      and comparison fast paths; zero-page addressing in `raw_x16.s`.
      Stack doubled to 32,512 entries (8 banks; minimum RAM now 184 KB).
      *Result vs `a0a997c`:* deep recursion 23.7 → 18.4 s (−22%), list
      build −20%, tail loop −18%, `fib` −16%, `REPEAT` −13%.
      New test `tests/frames.lg`.
- [x] **Step 4 — Turtle.** `FD BK LT RT PU PD HOME CS SETXY SETH SETPC`,
      sprite turtle, split screen. Graphics HAL built around a per-mode
      table (see §5) so 640×480 can be added later. Turtle engine goes in
      `src/services/` under the layering rule (§4). Checkpoints (commit and
      update these notes at each):
      - [x] **4a** Turtle engine + graphics mode table, host only:
        `src/services/turtle.c` (16.16 fixed-point position, heading,
        sine table, pen state, colour; plain-integer API, no `obj`),
        HAL `gfx` calls through a per-mode table; host golden tests that
        compare a checksum of the drawn screen.
        *Done:* positions limited to ±8191 so pixel maths is 16-bit
        (bank 4 went from 7.9 KB to 6.0 KB); sine table at whole degrees
        with second-order interpolation (error < 1e-6; long moves are
        within ~0.1 px from 16.16 precision); `gfx_checksum()` printed as
        `screen XXXXXXXX` at the end of a test run when the screen isn't
        blank — host (`LOGO_SCREENSUM`) and the X16 test build give the
        same value, so the emulator tests check VRAM pixel for pixel.
      - [x] **4b** Logo primitives in code bank 4 (`src/prims/graphics.c`):
        `FD BK LT RT PU PD HOME CS CLEAN SETXY SETX SETY SETH SETPC
        XCOR YCOR HEADING POS PENDOWNP SHOWTURTLE HIDETURTLE ST HT`;
        golden tests of positions and screen checksums.
        *Done* (plus `SETPOS PENCOLOR WRAP WINDOW FENCE`, commit 2f73e3e):
        tests `turtle.lg`, `turtle_wrap.lg`, `turtle_window.lg`, pictures
        checked by eye. Positions within 1/1024 of a whole number print as
        that number. KERNAL screen mode $80 already gives bitmap + text.
      - [x] **4c** X16 screen: layer 0 320×240×8 bitmap, layer 1 text
        over it, split screen with the command strip at the bottom,
        `FULLSCREEN`/`TEXTSCREEN`/`SPLITSCREEN`; fast lines (VERA FX or
        tuned software); checked with emulator screenshots.
        *Done:* own console on layer 1 (`src/hal/x16/console.c`) instead
        of the KERNAL screen editor: text window, scrolling with both VERA
        data ports, line editor (typing, backspace, ←/→, HOME, STOP) on
        GETIN. TEXTSCREEN = 30 opaque rows; SPLITSCREEN = bottom 5 rows,
        white on blue, graphics above; FULLSCREEN hides layer 1 until the
        next prompt. Starts in TEXTSCREEN; turtle use switches to split.
        Turtle sprite at z-depth 2 (behind opaque text). Test build sends
        output through the KERNAL to a dummy file so `-echo` still works;
        `tools/emu_screenshot.sh prog.lg out.png` (normal speed — warp mode
        skips frames). Line editor needs a manual check (`make run`).
        Fast lines moved to 4d (measure first).
      - [x] **4d** Sprite turtle with pre-drawn headings in VRAM,
        `SHOWTURTLE`/`HIDETURTLE`; real-speed drawing benchmark; README,
        PLAN, commit and push.
        *Done:* `tools/make_sprites.py` renders the emblem turtle (rainbow
        bands head to tail) in 36 headings, 16×16 at 4 bpp
        (`assets/sprites/TURTLES.BIN`, 4.6 KB), packed into `LOGO.BNK` as
        data bank 5 and copied to VRAM at start-up by a resident HAL
        routine. Benchmarks (real speed): 14,400 px of long lines 0.99 s
        (~390 cycles/px), 720 short moves 1.10 s (~3,900 instructions per
        `fd 2 rt 1`). Test builds print `@@RAN@@` (end of timed part) and
        write $EE to x16emu's debug port (end marker for traces).
        *Later:* faster lines (VERA FX line helper or an assembly
        Bresenham with auto-increment); check sprite colours on real
        hardware (emulator GIFs quantise colours).
- [x] **Step 5 — Words, lists, arrays, plists, the Logo library.**
      Done 2026-12-09; checkpoints 5a–5e in [NEXT.md](NEXT.md), behaviour
      checked against UCBLogo 6.2.5 ([UCBLOGO.md](UCBLOGO.md)).
      - 5a word/list primitives; 5b arrays (3-way node trees, up to 59,049
        members); 5c property lists; 5d `APPLY`/`INVOKE` templates, loops
        as C primitives, library autoload (`LOGOLIB/X.LG`, buried), the
        library (`MAP FILTER REDUCE ...`), `TO` optional/rest inputs.
      - Then: parser, reader and printer made non-recursive (the 6502
        stack is 256 bytes); `CATCH THROW ERROR`; `FOREVER TEST IFTRUE
        IFFALSE`; `READLIST READWORD READCHAR READCHARS KEYP`; the STOP
        key; maths (`SIN COS ARCTAN EXP LN LOG10 POWER FORM`); the loop
        parse cache (speed option 0); code banks 9 and 10.
      - Ran Harvey's CSLS programs and Hutton's tic-tac-toe (examples/).
      - Benchmarks at real X16 speed (`tools/emu_bench.sh`, 2026-12-09):

        | benchmark | what | s |
        |---|---|---|
        | repeat | 1000 × `make "x :x + 1` | 0.92 |
        | forloop / whileloop | the same with `FOR` / `WHILE` | 1.78 / 2.38 |
        | foreach | `FOREACH` over 500 items | 1.81 |
        | forinproc | a procedure with short FOR, WHILE, FOREACH loops, run 300 times | 5.91 |
        | fib | `fib 15`, doubly recursive | 3.61 |
        | tailloop | tail-recursive loop, 5000 calls | 6.22 |
        | deeprec | 10 × recursion 1000 deep | 18.91 |
        | buildlist | `fput` list of 500 by recursion | 1.11 |
        | applycall / apply | 200-item map by a procedure / `INVOKE` | 1.07 / 1.13 |
        | map | library `MAP` over 500 items | 3.08 |
        | mapapply | `MAP FILTER REDUCE` over 200 items | 2.79 |
        | array / listitem | 500 `SETITEM`+`ITEM` on an array / `ITEM` on a list | 2.00 / 3.71 |
        | squares / circles | turtle: 144 long lines / 720 short moves | 1.00 / 1.14 |

      - Sizes: `LOGO.PRG` 33,596 bytes (low RAM limit 38,655); C stack
        room 1,826 bytes. Code banks (of 8,188): 1 8,067; 2 7,304;
        3 7,829; 4 6,453; 6 6,163; 7 7,171; 8 6,694; 9 2,162;
        10 5,963 (bank 5: turtle sprites, 4,608). Heap: 7,170 free nodes
        at the 216 KB minimum, 31,746 at 512 KB and up.
- [x] **Step 6 — Sound.** Done 2026-12-10, code bank 11; details in
      [NEXT.md](NEXT.md).
      - 6a `TONE hz 60ths` on the PSG, blocking as in UCBLogo; `WAIT` and
        `TONE` check the STOP key each tick.
      - 6b `BGTONE QUIET SOUNDP`: a queue played on PSG voice 1 by the
        VSYNC interrupt (handler in bank 11 behind a resident stub;
        queue in golden RAM $0400).
      - 6c `PLAY` (X16 BASIC FMPLAY notation, the ROM's player on FM
        channel 0) and `INSTRUMENT` (ROM patches 0-162).
      - Tests compare a checksum of PSG register writes (read back from
        VRAM) and queue timing on host and X16; actual sound checked by
        recording x16emu's audio (`-wav`) and measuring it.
      - Sizes: `LOGO.PRG` 33,793 bytes; C stack room 1,628 bytes; bank 11
        2,443 of 8,188. Minimum RAM 224 KB.
      - Later: FM in the background, chords, more voices.
- [x] **Step 7 — Editor, SAVE/LOAD, friendly error messages.**
      Done 2026-12-11; details in [NEXT.md](NEXT.md), differences from
      UCBLogo in [UCBLOGO.md](UCBLOGO.md).
      Checkpoints (Tim, 2026-12-11: 7a, 7b, 7c, 7e first; 7d, the
      editor, stays queued after them):
      - [x] **7a** Workspace: `PO POALL POPS PONS POPLS POT POTS TEXT DEFINE
        COPYDEF ERASE ERALL ERPS ERNS ERPLS ERN ERPL PROCEDURES NAMES
        PLISTS CONTENTS PROCEDUREP PRIMITIVEP DEFINEDP`; procedures keep
        their source text (Tim's choice), so PO shows them as typed.
      - [x] **7b** `SAVE` / `LOAD`: SAVE writes what POALL prints; LOAD
        defines the procedures, runs the other instructions, then STARTUP.
      - [x] **7c** File streams: `OPENREAD OPENWRITE OPENAPPEND SETREAD
        SETWRITE READER WRITER ALLOPEN EOFP CLOSE CLOSEALL`.
      - [x] **7e** Friendly errors: infix names, the line after `in proc`,
        `||` for the empty word, ERROR's line item.
      - [x] **7d** Full-screen `EDIT ED EDALL EDPS EDNS EDPLS EDN EDPL`
        (80x60 text; F2 saves, F10/Esc/STOP quit; buffer in the top 4
        stack banks). Later: F1 help, F3 find, F5 load, F7 format.
      - [x] Command-line history: Up/Down at the prompt (last 20 lines).
      - [x] Extras asked for along the way (Tim): editor function keys
        (F2 save, F10/Esc/STOP quit, F4/F6/F8 cut/copy/paste lines;
        F1/F3/F5/F7 reserved), status messages that time out, Ctrl+A/E,
        Delete at the prompt, `ARCSIN ARCCOS` in the library.
      - [x] **7f** Wrap-up and audit (2026-12-11).
      - Benchmarks at real X16 speed (`tools/emu_bench.sh`, 2026-12-11),
        all within 2% of Step 5: repeat 0.90, forloop 1.79, whileloop
        2.38, foreach 1.81, forinproc 5.97, fib 3.64, tailloop 6.25,
        deeprec 19.03, buildlist 1.11, applycall 1.09, apply 1.19, map
        3.10, mapapply 2.79, array 2.00, listitem 3.68, squares 1.03,
        circles 1.19 s. (Step 5's table had applycall 0.71: a recording
        slip; the Step 5 build measures 1.07.)
      - Sizes: `LOGO.PRG` 34,284 bytes; C stack room 2,053 bytes. Code banks
        (of 8,188): 1 8,106; 2 7,304; 3 7,388; 4 7,103; 6 6,185; 7 8,150;
        8 6,748; 9 6,817; 10 6,090; 11 6,684; 12 7,787. Banks 1 and 7 are
        full: new code goes elsewhere. Minimum RAM 232 KB.
      - After Step 7 (2026-12-11, Tim): code bank 13 (BANK_GRAPHICS2,
        empty, for Step 8's FILL and LABEL); minimum RAM 240 KB.
      - Room work (2026-12-16): code bank 14 (BANK_NAMES) holds the
        primitives' names, out of resident RAM; C stack room 1,295 ->
        3,032 bytes. Minimum RAM 248 KB.
- [x] **Step 8 — Extras.** Checkpoints (proposed 2026-12-11): 8a
      `FILL`, `LABEL` and `FILLED` (bank 13; done 2026-12-11); 8b mouse
      and joystick (done 2026-12-11); 8c multiple turtles (TELL, WHO,
      ASK, EACH, 32 turtles as sprites 1-32, shapes SETSH SHAPE PUTSH
      GETSH and the triangle: done 2026-12-16); drawing in screen
      pixels without a turtle (LINE SETPIXEL PIXEL FILLAT: done
      2026-12-16); 8d the 640x480 4-colour mode (SETRES HIRES LORES
      SETHIRESCOLORS SETDITHER: done 2026-12-16; code bank 15, minimum
      RAM 256 KB); 8e the ROM cartridge (`make cart`: LOGO.CRT and
      LOGO.BIN, banks 32-43; boots with no SD card, the library read
      from ROM: done 2026-12-16); then wrap-up
      and audit (with Tim's "make every command fail" checks; done
      2026-12-16, NEXT.md). `FILL`, `LABEL`, multiple turtles, mouse/joystick,
      640×480 4-colour graphics mode, ROM cartridge build.
- [ ] **Step 9 — Games.** Three loop styles, each with a demo program:
      - *Turn-based* (blocking `READCHAR`/`READLIST`): tic-tac-toe with a
        minimax opponent.
      - *Text adventure* (`READLIST` parser, property-list world, room text
        loaded from SD, optional dithered 640×480 room pictures): a small
        adventure.
      - *Real-time*: polling with `KEY?`/`WAIT` (snake), and event-driven
        play (Breakout or Asteroids-style).
      - Ideas (Tim, 2026-12-11): an original area-claiming game with
        Qix-style mechanics (flood fills, ideally patterned); a
        point-and-click adventure in the SCUMM style (patterned and
        dithered backgrounds). See NEXT.md "Later" for the fill types.

      New machinery: sprites with speed and heading, moved by the 60 Hz
      VSYNC IRQ outside Logo (`SETSPEED`); `WHEN` handlers for hardware
      sprite collision, keys and timers, run safely between evaluator
      steps (the IRQ only sets flags); tile-layer commands (`SETTILE`)
      for boards, mazes and simulations; `TIMER`, joystick and mouse
      input if not already done in Step 8.
      Budget: today about 700 simple statements/s (≈10 per frame), so
      anything per-frame belongs in native code; interpreter speed-ups
      (procedure calls, variable lookup) come first.

      Parsing decisions (Tim, 2026-12-16):
      - **Explicit parse command**, for a whole file or for named
        procedures, so a game pays the first-call parse (runparse +
        treeify of the whole body) before play starts, not mid-game.
      - **Throw away fewer parsed trees** on redefinition: today every
        TO/DEFINE/LOAD bumps `defgen` and every procedure re-parses.
        Only do this where it can't cause subtle bugs. A new body with
        the same inputs can't change how other code parses; a change of
        input count, or a new name, can.
      - **The inner-list cache** (`list_trees`, eval.c, 32 entries,
        wiped at each collection and on each `defgen` change): profile
        first to see whether re-parsing after collections really costs
        games anything before changing it; a bug here would be subtle.

      9a measurements (x16emu instruction counts, a 10-line game step,
      tmp/step9): first call 259,600, later calls 42,400 (parsing ≈
      22,000 a line); one collection at 512 KB 2,795,600 (≈ 1.2 s, 81%
      in gc_collect itself). A collection makes ~3 inner lists parse
      again (~60,000, ≈ 2% of the collection), so **the inner-list cache
      stays as it is**. The collection pause is the real problem for
      games: Tim chose (2026-12-16) to speed up the collector itself
      (option 1), keeping each page of the sweep self-contained so an
      incremental sweep stays possible later.

      - [x] 9a: `PREPARSE`; redefinitions keep other procedures' parsed
        trees (core/procdef.c, bank 9; tests/redefine.lg).
      - [ ] 9b: faster collector; interpreter speed-ups (procedure
        calls, variable lookup).
        - [x] Sweep a bank at a time in assembly (raw_x16.s
          heap_sweep_bank; host check LOGO_GC_CHECK compares it with
          the old sweep, byte for byte), and keep push_mark's table
          read (volatile trace_mask). One collection at 512 KB:
          2,795,600 → 995,300 instructions; ~16 a node for the sweep
          (now ~half), the mark ~430,000 for a small workspace.
          tmp/step9/gcbench.lg at real speed: 8.84 s → 5.77 s.
        - [x] The mark in assembly (raw_x16.s heap_push_mark,
          heap_trace_fields, heap_drain; heap.c's C versions are the
          host's and the specification). A small workspace's mark
          ~430,000 → ~185,000 instructions; a collection 995,300 →
          840,900. Checked: NODES after RECYCLE identical to the C
          mark's through mark-stack overflow, deep nesting, arrays,
          property lists (tmp/step9/markcheck.lg).
        - [x] Interpreter: calls whose inputs (at most two) are all
          simple put them straight into pargs (eval.c leaf_inputs);
          stack_pargs (raw_x16.s) copies collected inputs. Game step
          31,107 → 29,128 instructions; benchmarks 1–9.5% faster
          (tailloop, whileloop −9.5%, fib −8.5%, deeprec −5.6%). Under
          the 20% bar, kept by Tim's choice (2026-12-16): small, local,
          and they add up in real programs. Further gains need a
          redesign (denser compiled form, or the stack's top in low
          RAM); interpreter tuning stops here for Step 9.
        - [ ] Later, if the pause still shows in games: the sweep
          (now ~60% of a collection, fixed by heap size) spread over
          frames, a bank per frame (~8 ms each).
      - [x] 9c: the 60 Hz dispatcher (x16/vsync.s; sound and mouse as
        tasks), then turtles that move by themselves (Tim, 2026-12-16):
        `SETSPEED n` (steps a second along the heading, negative
        backwards; turning re-aims), `SETVELOCITY [x y]` (a course of
        its own, for space games), `SPEED`, `VELOCITY`, and trails with
        the pen down: `SETTRAIL "lines` (drawn by the Logo side between
        instructions and in WAIT, Tim's idea) or `[dots n]` (timed by the
        interrupt, a ring of 32). Model and table: services/motion.h;
        the task: x16/motion.s (resident; host: motion_res.c). Motion
        table in RAM bank 5 over the sprite images (copied to VRAM at
        start-up). New code bank 16 (motion.c, and the engine's wrapped
        and clipped lines moved there from bank 4, services/lines.c):
        minimum RAM 256 → 264 KB. tests/motion.lg (host and emulator
        agree, screen checksum included).
      - [x] 9d: WHEN handlers (collisions, keys, timers) and TIMER,
        built 2026-12-16 (services/when.c, code bank 17; checks in
        x16/motion.s, now in RAM bank 5 after the images, and
        motion_res.c on the host; tests/when.lg agrees on host and
        emulator). WAIT became a machine loop (eval.c K_WAIT): a
        handler run from inside a primitive would nest machine(),
        whose locals llvm-mos keeps in static memory. Moved to make
        room: dir.c to bank 17, the line editor's helpers to bank 7.
        Decisions (Tim, 2026-12-16):
        - `WHEN [condition] [instructions]`, `WHEN [condition] []`
          removes one, `CLEARWHENS` removes all, `WHENS` lists; up to
          16. Conditions: `[touching a b]`, `[touching a]`, `[over a
          colour]`, `[edge a]`, `[every n]` (frames), `[key]`,
          `[click]`. Edge-triggered (once per event; `every` each time);
          the interrupt only sets flags, Logo runs handlers one at a
          time, in definition order, between instructions, in WAIT and
          **at the prompt** (Tim: a live system for interactive
          debugging, like LISP and Forth, in contrast to C).
        - TOUCHING: 16x16 bounding boxes for now (exact on host and
          X16); finer options later if needed.
        - Only explicit removal: errors, STOP and CS leave handlers.
          An error in a handler is reported "in WHEN [cond]", stops the
          program, and the handler stays.
        - Not yet: Logo expressions as conditions.
        - Elapsed time: `TIMER` (common name: MicroWorlds, Scratch,
          NetLogo) in seconds with 1/60 fractions, `RESETTIMER` /
          `RESETT` (Tim: seconds; MicroWorlds counts tenths, so ported
          MicroWorlds code needs adjusting).
        - Code bank 17 added (minimum RAM 272 KB).
      - [x] 9e: tiles, built 2026-12-16 (services/tiles.c, bank 17; a
        copy of the grid in RAM bank 5 for TEXTSCREEN and 640x480;
        tests/tiles.lg, screenshot-checked). Decision (Tim,
        2026-12-16): option A, tiles on the text layer (8x8 cells of
        user-defined characters, codes 128-159, own colours each, over
        the turtle drawing): `DEFTILE n [8 rows]`, `SETTILE [col row]
        n` (with colours), `TILE [col row]`, `CLEARTILES`, `WHEN
        [ontile a n]`. Option B, a 16-colour tile layer in place of the
        bitmap, later: an advanced option for games without turtles or
        with carefully managed sprites.
      - [ ] 9f: the demo games, then the Step 9 audit. Decisions (Tim,
        2026-12-16): start with three heavily documented teaching
        examples (examples/): noughts and crosses (tiles, mouse,
        minimax), a worm game (tiles, WHEN key/every/ontile), a
        two-ship gravity duel (SETVELOCITY, dot trails, touching,
        joysticks). Then a showcase: orbits with real orbital
        mechanics (burns that raise and lower apoapsis and periapsis,
        in the spirit of Kerbal Space Program), as a guide to an
        advanced version of the duel; higher-precision floats if
        needed. A city builder proposed next (tile graphics; alive,
        forgiving, no grind). Duel 2 (Tim, 2026-12-17): a showcase,
        six ships each with a special: seeking missile, temporary
        shield, active mines that slowly chase (and can hit their
        layer), cloak until firing, gravity push, random hyperspace
        jump (details: NEXT.md).

## 9. Development environment

- llvm-mos-sdk (macOS arm64 release) installed outside the repo; path set via
  `LLVM_MOS` in the Makefile (override with `make LLVM_MOS=/path/to/llvm-mos`).
- Emulator: `x16emu` r49+; path set via `X16EMU`.
- `make run` → `x16emu -prg build/x16/LOGO.PRG -run -scale 2`.
- `make test` → host build + golden tests.

## 10. Third-party code

- **Check the licence before borrowing.** Reading other projects (Prog8's
  `gfx2`/VERA FX libraries, X16 ROM sources, cc65, UCBLogo) for ideas is
  fine; copying or closely translating code requires a licence compatible
  with this project's MIT licence (e.g. GPL code can't be copied in).
- Anything borrowed is recorded in `docs/THIRD_PARTY.md` (source, version
  or commit, licence, what was taken) and keeps its copyright notice.

## 11. Future: Forth, and calling Forth from Logo

Not scheduled; recorded so earlier steps don't close the door.

The aim is a **three-layer teaching machine**: Logo for ideas, Forth for
speed, assembly for the last few cycles, each callable from the one above.
A primitive can exist in more than one layer (e.g. a Logo-library version
and a Forth version, or Forth instead of assembly), so learners can compare
implementations and swap one for another.

- **A Forth for the X16 would reuse** the HAL, `src/services/` (turtle,
  graphics modes, sound queue, sprite motion, events, tiles), the banked-code
  system (linker script, packer, bank checker, loader), and the build, CI,
  golden-test and benchmark tooling. It would **not** reuse the node heap,
  GC, reader, parser or evaluator.
- Its inner interpreter (`NEXT`, stack words) should be 65C02 assembly, not
  C, or it loses its speed advantage. Data stack in zero page; a small
  bridge to the llvm-mos C calling convention for service calls.
- Banked RAM maps naturally onto Forth `BLOCK`s: 8 × 1 KB blocks per bank.
- Check existing 65C02 Forths (Tali Forth 2, DurexForth) and their licences
  (§10) before writing a new kernel.

**Logo calling Forth** (for speed, or instead of hand-written assembly):

- The Forth kernel and its dictionary live in their own code bank(s),
  entered from Logo through a FAR wrapper like any other banked code.
  Calls from Forth into services go through resident entry points, so the
  bank rules (§2) still hold; `check_banks.py` covers it.
- Logo side, roughly: `FORTHLOAD "file.fs` compiles Forth source from SD;
  `FORTH "word [args]` runs a word; `FORTHDEFINE "spiral 2` turns a Forth
  word into a Logo primitive with arity 2. `FORTH` with no input could
  open an interactive Forth prompt, `BYE` returning to Logo.
- Marshalling: Logo numbers → 16-bit cells (32-bit as double cells),
  results back as Logo numbers; words → counted strings in a buffer.
  Lists are not passed. Number arrays could live in a banked-RAM region
  both languages address directly, so large data needs no copying.
- Safety: record the data-stack depth before a call and check it after;
  Forth `ABORT` or a stack error returns to Logo as an ordinary Logo error.
  Forth never holds node handles, so it can't confuse the GC. `WHEN`
  handlers only fire between Logo evaluator steps, never inside Forth.
- Speed: a threaded Forth should run several times faster than the Logo
  evaluator but slower than hand-written assembly; to be measured with the
  existing benchmark scripts.
