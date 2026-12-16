# Porting X16 Logo

X16 Logo is written for the Commander X16, but everything except
`src/hal/` is portable C (C23; from the C library only `string.h`,
`setjmp.h` and float arithmetic, plus `stdio.h`/`stdlib.h` in host-only
test hooks). This note is for anyone moving it to another
machine, or reading the code to see where the X16 shows through.

## Layers

| Directory | What | Platform-specific? |
|---|---|---|
| `src/core/` | heap and GC, words, reader, parser, evaluator, errors, REPL | no (one X16 assembly file with C equivalents, below) |
| `src/prims/` | the Logo primitives and their table (`table.c`) | no |
| `src/services/` | the turtle engine (fixed point, no Logo objects) | no |
| `src/hal/hal.h` | **the interface a port implements** | — |
| `src/hal/host/` | macOS/Linux build used for testing | the simplest port; start from it |
| `src/hal/x16/` | the Commander X16 (VERA, PSG, YM2151, KERNAL) | yes |

Rule: core, prims and services call the machine only through `hal.h`.
Exactly one `HAL_<NAME>` macro is defined by the Makefile; the core
tests only `HAL_X16` (for banking and assembly) and `HAL_HOST` (for
test/profiling hooks).

## What a port provides

1. **Every function in `hal.h`.** Each group says what it must do.
   Sound (`snd_*`, `fm_*`), showing the turtles (`spr_set`,
   `spr_load_images`: one sprite per turtle) and screen layout
   (`screen_set`) may do nothing on a machine without them. The shapes
   (`spr_shape_put_row`, `spr_shape_get_row`) must be kept, as `GETSH`
   reads them back. Without a mouse or joysticks, `mouse_get` reports
   a still pointer and `joy_get` says none is connected.
2. **Banked RAM, or a flat-memory imitation of it.** The heap and the
   evaluator stack live in 8 KB banks seen through one window
   (`MEM_WINDOW`, `mem_bank_set/get`, `mem_bank_count`). On a machine
   with flat memory, allocate `banks × 8 KB` and point the window at
   the selected bank, as `src/hal/host/hal_host.c` does. At least
   `MIN_BANKS` (`src/core/memmap.h`) are needed; with 58 or more the
   heap is full size (32,768 nodes). Banks 1–17 hold code only on the
   X16; a port can leave them unused (`hal_load_code` returns true).
3. **A 60 Hz tick** for `hal_wait_ticks` (`WAIT`, `TONE`), and a way to
   notice the user's interrupt key (`hal_stop_key`).
4. **A console** (`con_*`): ASCII, `\n` for newline, a line reader for
   the prompt and an unechoed character reader for `READCHAR`.
   `con_putc` starts with `con_redirected` (output to a file or the
   editor); the line reader handles Up/Down with `con_recall` (history,
   kept by the core: `con_history`). The editor needs `ed_screen`,
   `ed_row`, `ed_cursor` (an 80x60 text screen) and keys from `con_getc`.
   **Graphics** (`gfx_*`): the 320x240 mode's routines are per
   platform; the 640x480 4-colour mode (`src/hal/hires.c`, with its
   dithering) is shared and draws through the few routines in
   `src/hal/hires_io.h` (VRAM as a byte stream, the palette): supply
   those and it works as is.
5. **Files** (`hal_fopen` and friends): text files by name, a few open
   at once, for reading or writing: the Logo library's autoload
   (`LOGOLIB/NAME.LG`), `LOAD`, `SAVE`. `con_putc` must honour
   `con_output` (send output to a file while it is set).

## X16-only machinery you can ignore

- **Code banks.** On the X16 most code runs from banked RAM: files start
  with `#pragma clang section` inside `#if defined(HAL_X16)`, and calls
  between banks go through `FAR`/`FARV` (`src/core/bank.h`,
  `src/core/far.c`). On any other build these compile to plain calls.
  `tools/check_banks.py` checks the X16 rules after linking.
- **Assembly in the core.** `src/core/raw_x16.s` holds hand-written heap
  and stack accessors; the same operations are in C in
  `src/core/heapraw.h`, `src/core/stack.h` and `src/core/heap.c`,
  used whenever `HAL_X16` is not defined.
- **The cartridge build** (`make cart`; `src/hal/x16/cart/`,
  `tools/make_cart.py`) is X16-only. Its one effect on the HAL is in
  `src/hal/x16/file.c`: a library file not on the drive is read from
  cartridge ROM. A port with the library built in (ROM, flash) can do
  the same inside its `hal_fopen`.
- **`ZEROPAGE`**, golden RAM (`$0400-$07FF`, see `memmap.h`) and the
  60 Hz interrupt dispatcher (`src/hal/x16/vsync.s`, with its tasks `sndirq.s` and `mouseirq.s`) are X16 details.
- **No recursion in C.** The 6502 hardware stack is 256 bytes, so the
  parser, reader, printer and `EQUALP` keep pending work on the
  evaluator stack. Keep new code non-recursive if the target is small.

## Compiler

The code is built with Clang (llvm-mos for the X16, the system `cc`
on the host) and uses a few GCC/Clang extensions that another compiler
must support or replace:

| Extension | Where | Replacement |
|---|---|---|
| `__builtin_add_overflow`, `__builtin_mul_overflow` | `src/prims/arith.c` (integers overflow into floats) | `ckd_add`/`ckd_mul` from C23 `<stdckdint.h>`, or a manual range check |
| `__attribute__((noinline))`, `((always_inline))`, `((noreturn))` | keeping FAR wrappers out of line; the evaluator's fast paths; error functions | drop (correctness doesn't depend on them off the X16) |
| `__asm__("stack_sp")` (symbol name) | `src/core/stack.h`, for `raw_x16.s` | drop the name off the X16 |
| `#pragma clang section`, `({ ... })`, `__auto_type` | code banks and `FAR` (`src/core/bank.h`) | X16 only; compiled away elsewhere |
| `[[maybe_unused]]` | C23 attribute | any C23 compiler |

## Numbers and sizes the core assumes

- Objects are 16-bit handles (`obj`, `src/core/obj.h`): small integers
  inline, everything else a node index; at most 32,768 nodes.
- Floats are IEEE single precision (C `float`). Build with fused
  multiply-add off (`-ffp-contract=off`), or float results may differ in
  the last digit from the test files.

## Checking a port

`tools/run_tests.sh BINARY` runs `tests/*.lg` and compares with the
`.expected` files, which come from the host build. The run must end
with the same `screen XXXXXXXX` (pixel checksum, `gfx_checksum`) and
`sound XXXXXXXX` (PSG register checksum, `snd_checksum`) lines: a port
without the PSG fails `sound.lg` and `bgsound.lg` unless it computes the
same checksum as `src/hal/host/hal_host.c`. Behaviour is checked against
UCBLogo 6.2.5 (`docs/UCBLOGO.md`).
