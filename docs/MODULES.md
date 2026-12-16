# Parts of X16 Logo other X16 developers could reuse

A survey (2026-12-16) of what could be separated out into modules for
other Commander X16 projects. Nothing has been extracted yet; this is
the plan to work from when we do.

The project is MIT-licensed, so all of it can be shared. Two borrowed
pieces carry their own notes, which must travel with them (see
THIRD_PARTY.md): the palette (BSD) and the label font (public domain,
from the X16 ROM). The Logo interpreter itself (evaluator, parser,
primitives) is too tied to Logo to be useful on its own; the
candidates are everything around it.

## Worth separating out, in rough order of value for effort

**1. Smaller float helpers for llvm-mos** (`src/hal/x16/float.c`,
`tools/test_float.c`)
- Exact replacements for llvm-mos's int → float conversions and float
  comparisons. They save about 1.8 KB in any llvm-mos program that uses
  floats, on any 6502 machine, and come with a test against the host's
  IEEE floats (8M conversions, 12M comparisons).
- Coupling: none; the file can be copied as is.
- Better still: offer it to the llvm-mos SDK (Apache-2.0 with the LLVM
  exception accepts MIT code), so everyone gets it.

**2. Emulator test and profiling tools** (`tools/emu_*.sh`)
- Golden tests: run a program in x16emu with input from a file, capture
  the output, compare with an expected file (`emu_logo_test.sh`).
- Real-speed benchmarks (`emu_bench.sh`).
- The profiler (`emu_profile.sh`): turns an `x16emu -trace` run into
  instruction counts per function and per source line. As far as we
  know nothing else does this for llvm-mos on the X16.
- Screenshots of the emulator screen (`emu_screenshot.sh`).
- Coupling: light. They assume the `@@BEGIN@@`/`@@RAN@@`/`@@END@@`
  markers, a `TEST.LG` input file and the `build/x16test` path. Make
  those settings and document the marker protocol (about a page).

**3. Banked-code kit for llvm-mos**
- Running C from banked RAM at $A000:
  - the linker-script overlay pattern (`logo.ld`);
  - `pack_banks.py`, which writes the signed bank images;
  - the loader that checks those signatures (`hal_load_code`);
  - `bank.h`'s rules with the FAR wrappers;
  - `check_banks.py`, which reads the linked program and catches calls
    into the wrong bank, banked code writing the bank register, and the
    C stack running short.
- Why: the hardest problem in large X16 C programs; `check_banks.py` has
  caught real bugs here.
- Coupling: medium. The checker's ALLOWED list is project-specific and
  would move to a config file; the FAR macros would lose their few
  includes of Logo headers.
- Needs a small example program and a write-up of the rules.

**4. Cartridge kit** (`src/hal/x16/cart/boot.s`, `cart.ld`,
`tools/make_cart.py`, `src/hal/x16/cartrom.s`)
- Puts any PRG plus its code banks plus data files on a cartridge and
  boots it; writes both the raw `.BIN` and the emulator's `.CRT`; reads
  files from cartridge ROM with interrupts handled safely.
- Coupling: small. These become settings: the "LOGO" id, the patched
  symbol's name (`hal_code_source`), the first code bank, the library
  folder naming.
- Caveat: untested on real hardware. Wait for the physical card before
  publishing.

**5. 640×480 four-colour mode with dithering** (`src/hal/hires.c`,
`hires_io.h`, `src/hal/x16/screen.c`)
- Switches VERA to the 2 bpp bitmap and back (palette slots 240–243) and
  draws other colours as the best mix of the four with Bayer ordered
  dithering, plus the fill support that copes with patterns.
- Coupling: portable by design (hardware only through `hires_io.h`);
  still uses a few hal.h constants.
- The X16 community has little 640×480 bitmap code, so this fills a gap.

**6. Fast flood fill and polygon fill** (`src/prims/fill.c`)
- A row-at-a-time flood fill reading rows through VERA's auto-increment
  and auto-decrement (`gfx_scan`, 4.6× faster than pixel reads); an
  even-odd polygon fill; LABEL's run-length text drawing.
- Coupling: medium. Pending work is kept on Logo's evaluator stack and
  heap (`spush`, `cons`); it would need a small stack interface passed
  in.

## Useful, but more tied in

**7. Sound helpers and the 60 Hz dispatcher**
- The dispatcher (`vsync.s`, Step 9c): one handler chained in front of
  the KERNAL's, running background tasks on VSYNC from one code bank;
  each task in its own file with a reset and a tick routine, and the
  rules for tasks (cycle budget, registers, VERA save/restore) in its
  header. Tasks so far: the PSG queue (`sndirq.s`) and mouse sampling
  (`mouseirq.s`).
- FM through the ROM's audio bank (`fm.s`), saving the zero-page
  registers the ROM would otherwise overwrite.
- Coupling: tied to code bank 11 and fixed golden-RAM addresses
  (memmap.h); the task list is a few `jsr`s in `vs_tick`.

**8. Full-screen text editor** (`edbuf.c`, `editor.c`, `edscreen.c`)
- An 80×60 nano-style editor on a gap buffer, about 600 lines.
- Coupling: medium; needs a screen interface (the `ed_*` routines) and
  loses its bank attributes.

**9. Turtle engine** (`src/services/turtle.c`)
- Fixed-point turtle maths, an exact sine table, WRAP/WINDOW/FENCE
  edges, line drawing that matches the host build.
- Written to be language-neutral (a Forth or BASIC extension could use
  it); only FILLED's point list touches Logo's heap.

**10. Text console over the bitmap** (`con.c`, `x16/console.c`)
- Split and full screen, a line editor with history, the MORE pager, the
  cursor window.
- Coupling: medium; written against hal.h's names.

**11. Small, easy pieces**
- `make_sprites.py`: pre-rotated sprite images, 4 bpp, 36 headings.
- `make_label_font.py`: pulls the 8×8 ISO font out of `rom.bin`.
- `spr_set`: sprite addressing in 32-byte units.
- DOS helpers (`dos.h`, `dir.c`): drive status, the directory listing
  parser, the host-filesystem `CD` workaround, the `CIOUT` trick that
  keeps file output out of `-echo` logs.

**12. Banked-RAM heap with garbage collection** (`heap.c`, `raw_x16.s`)
- Nodes stored by byte plane, 16-bit handles, mark-and-sweep without
  recursion. Valuable to anyone writing a Lisp or Scheme for the X16.
- Coupling: high (Logo's object tags). The hardest to separate.

## How to package it

- One folder first: `x16-kit/` in this repo (or a sibling repo), one
  subfolder and README per module. The project keeps using its own
  copies so nothing gets out of step.
- Order: float.c (as an llvm-mos contribution); the test and profiling
  tools; the banking kit and checker; the cartridge kit (after the card
  confirms it); hires and fill.
- Effort: 1–2 a session or two; 3–4 each need an example program; 5–12
  need API design, so later.
- Costs: published modules become an API that's harder to change; each
  needs an example and a test; the project slows while extracting; the
  banking and cartridge kits assume llvm-mos, so cc65 users get only the
  ideas.

## Interaction with Step 9 (games)

- Unaffected, extract any time: float, the tools, cartridge, hires,
  fill, editor, DOS helpers.
- Affected: Step 9 puts sprite motion and `WHEN` event flags into the
  VSYNC interrupt (with sound and mouse already there), and speeds up
  procedure calls and variable lookup in the evaluator and heap. Build
  the interrupt as a small dispatcher with separate sound, mouse and
  sprite tasks from the start, so it stays separable (module 7 and the
  new sprite mover). Leave module 12 until those speed-ups settle.
- New candidates Step 9 creates: the IRQ sprite mover, the tile-layer
  commands, and the event-flag mechanism. Give them their own files and
  a HAL-style interface as they are written.
