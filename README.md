<p align="center">
  <img src="assets/logo/turtle-64-x8.png" width="256" alt="X16 Logo turtle: a top-down turtle in the rainbow bands of the Commander X16 boot logo">
</p>

# X16 Logo

An educational implementation of the **Logo** programming language for the
[Commander X16](https://www.commanderx16.com/), with turtle graphics on the
VERA video chip, sound on the VERA PSG and YM2151, and the full set of word,
list, variable and procedure primitives (UCBLogo dialect).

> **Status:** Steps 1–7 of 9 are done: the interpreter core, turtle
> graphics, the word, list, array and property-list primitives with the
> Logo library (checked against UCBLogo 6.2.5), sound (PSG tones, a
> background queue, FM tunes), and the workspace: a full-screen editor,
> SAVE/LOAD, file streams, command-line history and UCBLogo's error
> messages. The same tests pass on the X16 (emulator, 512 KB and 2 MB) as
> in the host build. Next: extras (Step 8). See [docs/PLAN.md](docs/PLAN.md) for the architecture and
> roadmap, and [docs/UCBLOGO.md](docs/UCBLOGO.md) for where X16 Logo
> differs from UCBLogo.

## Turtle graphics

```logo
repeat 36 [repeat 4 [fd 60 rt 90] rt 10]
```

The screen is 320×240 with the origin in the middle; positions are
limited to ±8191. Logo starts with the text screen; the first turtle
command splits it (graphics above, five text lines below).

- **Moving and the pen:** `FORWARD/FD BACK/BK LEFT/LT RIGHT/RT HOME SETXY
  SETX SETY SETPOS SETHEADING/SETH`, `XCOR YCOR POS HEADING`,
  `CLEARSCREEN/CS CLEAN PENUP/PU PENDOWN/PD PENDOWNP`, `SETPENCOLOR/SETPC
  PENCOLOR/PC` (0–255, the VERA palette), `SHOWTURTLE/ST HIDETURTLE/HT
  SHOWNP`, `WRAP WINDOW FENCE`.
- **Filling and text:** `FILL` fills the area around the turtle in the
  pen colour, up to any line of another colour. `FILLED colour
  [instructions]` runs the instructions, then fills the shape the turtle
  went round in the colour and outlines it in the pen colour. `LABEL
  text` writes the text at the turtle in the pen colour with the X16's
  8×8 font.
- **Several turtles:** up to 32. `TELL 2` or `TELL [1 2 3]` chooses which
  turtles the turtle commands go to, and `WHO` says which. `ASK 2 [FD
  10]` runs a list for other turtles; `EACH [SETH 90 * WHO]` runs it for
  each told turtle in turn. Each turtle has its own position, heading,
  pen, colour and shape.
- **Turtles that move by themselves:** `SETSPEED n` (or `SETSP`) moves
  the told turtles `n` steps a second along their heading until told
  otherwise (negative: backwards; turning turns the motion too).
  `SETVELOCITY [x y]` moves them `x` steps a second to the right and `y`
  up whatever their heading, as a spaceship drifts while it turns.
  `SPEED` and `VELOCITY` report; `SETSPEED 0` stops. They move 60 times
  a second while the program does other things; with the pen down they
  leave a trail: a line (`SETTRAIL "lines`, the default) or a dot every
  `n` frames (`SETTRAIL [dots 6]`), whose spacing shows the speed.
  `WRAP`, `FENCE` (a moving turtle stops at the edge) and `WINDOW` apply.
- **Events:** `WHEN [condition] [instructions]` runs the instructions
  each time the condition becomes true: `[touching 1 2]`, `[touching
  1]` (any other turtle), `[over 1 4]` (turtle 1 over colour 4), `[edge
  1]` (a FENCE stopped it), `[every 30]` (frames), `[click]`, `[key]`.
  They run between instructions, during `WAIT`, and at the prompt too
  (except `[key]`), one at a time; `STOP` ends one. `WHEN [condition]
  []` removes one, `CLEARWHENS` all, `WHENS` lists them. `TIMER` gives
  the seconds since start or `RESETTIMER`/`RESETT`.
- **Tiles:** up to 32 tiles of your own, 8×8 pixels, placed in a 40×25
  grid over the drawing: `DEFTILE 1 [..XXXX.. .X....X. ...]` (eight rows
  as pictures, or numbers 0–255), `SETTILE [col row] 1` or `(SETTILE
  [col row] 1 fg bg)` (colours 0–15, 0 transparent; tile 0 empties a
  cell), `TILE [col row]`, `CLEARTILES`, and `WHEN [ontile 1 2] [...]`
  for a turtle entering a tile. They stay through TEXTSCREEN and the
  640×480 mode (where they aren't shown).
- **Shapes:** `SETSH "triangle` gives the classic Logo triangle, `SETSH
  1`–`32` a shape made with `PUTSH n rows` from 16 rows of 16 colours;
  `SHAPE` and `GETSH n` read them back. `ATARI.SHAPE` converts Atari
  Logo shapes.
- **Drawing without a turtle**, in screen pixels with (0, 0) at the top
  left: `LINE x1 y1 x2 y2`, `SETPIXEL x y` and `FILLAT x y`, each with an
  optional colour, and `PIXEL x y`.
- **640×480:** `HIRES` or `SETRES 640` (`LORES` or `SETRES 320` goes
  back) gives 4 colours at a time, chosen with `SETHIRESCOLORS [c1 c2 c3
  c4]`, and 80×60 text. Other colours are drawn as dither patterns
  (`SETDITHER "false` for the nearest instead).
- **The mouse:** `MOUSEPOS`, `CLICKPOS`, `BUTTONP/BUTTON?`, `BUTTON`; the
  pointer appears when one is first used.
- **Joysticks:** `JOYSTICK n` outputs the buttons held, e.g. `[up a]`;
  `JOYSTICKP n`. 0 is the keyboard, 1–4 controllers (see [Running in the
  emulator](#running-in-the-emulator) for game controllers).
- **Screen layouts:** `TEXTSCREEN/TS SPLITSCREEN/SS FULLSCREEN/FS`.

## The language

X16 Logo follows UCBLogo (Berkeley Logo). Names are not case-sensitive;
`?` forms (`EMPTY?`) are the same as `P` forms (`EMPTYP`). Press **STOP**
(Ctrl+C or Pause/Break) to stop a running program.

```logo
to tree :size
if :size < 5 [stop]
fd :size lt 30 tree :size * 0.7 rt 60 tree :size * 0.7 lt 30 bk :size
end
```

| Topic | Commands and operations |
|---|---|
| Arithmetic | `+ - * /` `SUM DIFFERENCE PRODUCT QUOTIENT MINUS REMAINDER MODULO ABS INT ROUND SQRT POWER RANDOM` |
| Maths | `SIN COS ARCTAN` (degrees; `(ARCTAN x y)`), `RADSIN RADCOS RADARCTAN EXP LN LOG10 FORM` |
| Comparison, logic | `= <> < > <= >=` `EQUALP NOTEQUALP LESSP GREATERP LESSEQUALP GREATEREQUALP NUMBERP WORDP LISTP EMPTYP MEMBERP SUBSTRINGP BEFOREP AND OR NOT` |
| Words and lists | `FIRST BUTFIRST/BF LAST BUTLAST/BL FPUT LPUT LIST SENTENCE/SE WORD COUNT ITEM FIRSTS BUTFIRSTS/BFS MEMBER ASCII CHAR UPPERCASE LOWERCASE REVERSE GENSYM QUOTED` |
| Arrays | `{a b c}` `{a b}@0` `ARRAY MDARRAY LISTTOARRAY ARRAYTOLIST ARRAYP SETITEM MDITEM MDSETITEM .SETITEM .EQ .SETFIRST .SETBF` (up to 59,049 members) |
| Property lists | `PPROP GPROP REMPROP PLIST PLISTP PLISTS` |
| Variables | `MAKE THING :name LOCAL LOCALMAKE NAME NAMEP IGNORE` |
| Procedures | `TO … END` with optional inputs `[:x 5]`, a rest input `[:more]` and a default count; `OUTPUT/OP STOP BURY UNBURY BURIEDP BURIED`; `PREPARSE name` (or a list, e.g. `preparse procedures`) parses procedures now rather than on their first call, so a game doesn't pause mid-play |
| Control | `RUN IF IFELSE REPEAT REPCOUNT FOREVER FOR FOREACH WHILE UNTIL DO.WHILE DO.UNTIL TEST IFTRUE/IFT IFFALSE/IFF WAIT BYE` (`WAIT` in 60ths of a second) |
| Templates | `APPLY INVOKE`, with `[? * 2]`, `[?1 + ?2]`, `[[x] :x * 2]` or a procedure name; `#` and `?REST` in `FOREACH` |
| Errors | `CATCH THROW ERROR`; `THROW "ERROR`, `"TOPLEVEL`, `"SYSTEM` |
| Input, output | `PRINT/PR TYPE SHOW READLIST/RL READWORD/RW READCHAR/RC READCHARS/RCS KEYP/KEY?`; `CLEARTEXT/CT` clears the text, `CURSOR` and `SETCURSOR [column row]` read and move the text cursor (from the top left of the text: the whole screen, or the strip under the graphics) |
| Sound | `TONE hz 60ths` (PSG square wave; waits until the note ends); `BGTONE hz 60ths` (queued, plays in the background; `0` is a rest), `QUIET SOUNDP/SOUND?`; `PLAY [t120 o4 l8 c d e f g2]` (YM2151 FM, X16 BASIC `FMPLAY` notation, waits until the tune ends), `INSTRUMENT n` (ROM patch 0-162, as `FMINST`) |
| Workspace | `PO/PRINTOUT POALL POPS PONS POPLS POT POTS` (procedures as typed, comments included), `TEXT DEFINE COPYDEF`, `ERASE/ER ERALL ERPS ERNS ERPLS ERN ERPL`, `PROCEDURES NAMES PLISTS CONTENTS`, `PRIMITIVES` (every built-in name, sorted), `PROCEDUREP PRIMITIVEP DEFINEDP` (and `?` forms) |
| Editor | `EDIT name` (or a list, or a contents list) `ED EDALL EDPS EDNS EDPLS EDN EDPL`: an 80×60 full-screen editor; arrows, Home/End (or Ctrl+A/Ctrl+E), PgUp/PgDn, Backspace/Del, Tab; **F2** saves the changes (and runs any instructions), **F10**, **Esc** or **STOP** quit without saving; **F4** cuts the cursor's line, **F6** copies it, **F8** pastes above the cursor's line (F4 or F6 again at once takes the next line too); F1 Help, F3 Find, F5 Load, F7 Format are planned; `(EDIT)` edits the same again |
| Paging | `MORE` before anything long pages its output: `more print primitives`, `more poall`, `more dir`. At `-- more --`, Space shows a page more, Return a line more, STOP (or Esc, Q) stops |
| Prompt | Up and Down bring back the last 20 lines typed; Left/Right, Home/End (or Ctrl+A/Ctrl+E), Backspace and Delete edit the line |
| Disk | `DIR` prints the folders (ending in `/`) and files; `FILES` and `DIRS` output them as sorted lists; each takes an optional pattern with `*` and `?`, case ignored, maybe in a folder: `(dir "*.lg)`, `(files "LOGOLIB/ARC*)`. `FILTER` narrows further: `filter [memberp "test ?] files` |
| Files | `SAVE "name` (everything `POALL` prints; says `x saved` for each procedure), `LOAD "name` (defines its procedures, saying `x defined`, runs its instructions, then `STARTUP`); `(SAVE "name "quiet)`, `(LOAD "name "quiet)` say nothing; streams `OPENREAD OPENWRITE OPENAPPEND CLOSE CLOSEALL SETREAD SETWRITE READER WRITER ALLOPEN EOFP/EOF?` (up to 6 files open; `READLIST READWORD READCHAR READCHARS KEYP` read the `SETREAD` file, `PRINT TYPE SHOW PO` write to the `SETWRITE` file) |
| Memory | `RECYCLE NODES` |
| Turtle graphics | see [above](#turtle-graphics) |

**The Logo library** is loaded the first time a program uses one of its
procedures (from `LOGOLIB/` next to `LOGO.PRG`; it costs nothing until
then): `MAP MAP.SE FILTER FIND REDUCE CROSSMAP CASCADE CASCADE.2 TRANSFER
REMOVE REMDUP COMBINE PICK ISEQ RSEQ PUSH POP QUEUE DEQUEUE`, and (ours)
`ARCSIN ARCCOS` (degrees, like `SIN` and `COS`), and `LIBRARY`, which
lists the library's procedures without loading them.

[examples/](examples/) has Graham Hutton's minimax tic-tac-toe (from
*Programming in Haskell*, written independently in Logo), plain and with
the exercise's optimisations.

## Requirements

| Tool | Version | Notes |
|---|---|---|
| [llvm-mos-sdk](https://github.com/llvm-mos/llvm-mos-sdk/releases) | v23.4.0+ | Default location `~/opt/llvm-mos` |
| [x16emu](https://github.com/X16Community/x16-emulator/releases) | R49+ | Only needed for `make run` / `make emu-test` |
| Host C compiler | clang or gcc with C2x | For the host test build |
| GNU make, bash | | |

Install llvm-mos (macOS shown; use `llvm-mos-linux.tar.xz` on Linux):

```sh
mkdir -p ~/opt
curl -L https://github.com/llvm-mos/llvm-mos-sdk/releases/latest/download/llvm-mos-macos.tar.xz \
  | tar -xJ -C ~/opt
xattr -dr com.apple.quarantine ~/opt/llvm-mos   # macOS only
```

Then point the build at your tools:

```sh
cp config.local.mk.example config.local.mk   # edit paths
```

## Building

```sh
make            # build both targets
make x16        # → build/x16/LOGO.PRG + LOGO.BNK, SELFTEST.PRG
make host       # → build/host/logo (native, with ASan/UBSan)
make test       # host build + test suite
make run        # launch LOGO.PRG in x16emu
make cart       # → build/x16/LOGO.CRT + LOGO.BIN, the ROM cartridge
make run-cart   # boot LOGO.CRT in x16emu, with an empty SD card
make emu-test   # unattended hardware self-test in x16emu
make emu-logo-test  # run tests/*.lg in x16emu (EMU_RAM=512 for 512 KB)
make emu-cart-test  # the same, booted from the cartridge (TESTS="..." for some)
make size       # section sizes of the X16 build
```

### Running in the emulator

`make run` starts x16emu with `-scale 2`. `RUN_FLAGS` passes more x16emu
options:

```sh
make run RUN_FLAGS=-joy1                  # a game controller as joystick 1
make run RUN_FLAGS="-joy1 -joy2"          # two controllers, joysticks 1 and 2
make run RUN_FLAGS="-joy1 -sound none"    # options can be combined
```

`-joy1` to `-joy4` connect up to four controllers, one per port.
`JOYSTICK 0` is the keyboard joystick and is always there (arrows, Z = B,
X = A, A = Y, S = X, D = L, C = R, Enter = Start, Shift = Select).

x16emu maps a modern controller onto an SNES controller **by position**:
the bottom face button is SNES B, the right one A, the left one Y and the
top one X. Logo reports the SNES names, so:

- **Xbox (and other Xbox-layout controllers):** the buttons are in the
  right places, but their letters are the other way round from the SNES
  (the Xbox A button gives `b`, X gives `y`, and so on). Nothing can be
  changed to fix this; the SNES letters are the ones a program sees on
  real hardware.
- **Nintendo Switch:** its letters match the SNES, but SDL reports
  Nintendo buttons by their printed letters, so by default A/B and X/Y
  come out swapped. Tell SDL to report positions instead and the
  letters match:

  ```sh
  SDL_GAMECONTROLLER_USE_BUTTON_LABELS=0 make run RUN_FLAGS="-joy1 -joy2"
  ```

  This setting is harmless for an Xbox controller, so it can be used
  when one of each is connected.

`forever [show list joystick 1 joystick 2 wait 10]` shows what each
controller is sending (Ctrl+C stops it).

`tools/emu_bench.sh build/x16test` times `tests/bench/*.lg` at real X16
speed (run `make emu-logo-test` first to build `build/x16test`).
`tools/emu_profile.sh a.lg b.lg N` gives an instruction-level profile of
the X16 build (per function and per source line) from an emulator trace.
`tools/emu_screenshot.sh prog.lg out.png` saves the X16 screen after a
program runs (shapes are exact; the emulator's GIF output may change colours).

To run on real hardware, copy `build/x16/LOGO.PRG` **and** the `BANKS/`
folder (pinned IRQ bank + demand-paged code banks) to the same directory
on the SD card, then `LOAD "LOGO.PRG"` and `RUN`. Copy the `LOGOLIB`
folder too, for the library. At least **96 KB** of banked RAM is needed;
512 KB or more gives the full 256 KB heap and expands the demand-paged
code cache into spare banks above the heap so code banks never evict. Or
use a cartridge (below).

### Running from a cartridge

`make cart` puts X16 Logo in cartridge ROM: the program, its pinned and
demand-paged banked code and the whole library, 240 KB in ROM banks
32–46. With the cartridge in,
the X16 starts Logo when it is switched on, with no SD card needed (hold
**Shift** while it starts to go to BASIC instead). Two files hold the
same ROM image:

- `build/x16/LOGO.BIN`: the raw image, 16 KB per bank from bank 32. This
  is the file to write to a real cartridge's ROM or flash (with an EPROM
  programmer, or the cartridge's own flashing tool), and what
  `x16emu -cartbin` takes.
- `build/x16/LOGO.CRT`: the emulator's cartridge format, with the banks
  marked as ROM: `x16emu -cart build/x16/LOGO.CRT`. `make run-cart` does
  this with an empty folder as the SD card.

Logo runs from RAM using a demand-paged LRU code bank cache (3 slots /
24 KB minimum, expanding automatically into spare banks above the heap on
512 KB+ machines): at start-up the cartridge copies only `LOGO.PRG` and
the 8 KB pinned IRQ/state bank into RAM, and copies code banks from
cartridge ROM on demand. Library files
(`LOGOLIB/...`) are read from the cartridge when they aren't on the SD
card. A copy on the SD card comes first, so a changed library file there
replaces the cartridge's. `LOAD`, `SAVE` and the other file commands
use the SD card as usual. `FILES` and `DIR` list only the SD card. The
cartridge needs the same 96 KB of banked RAM or more.

### Host build environment variables

| Variable | Effect |
|---|---|
| `LOGO_BANKS=64` | Simulate a 512 KB machine (default 256 = 2 MB) |
| `LOGO_SCREEN=out.ppm` | Save the 320×240 graphics screen on exit |
| `LOGO_TRACE_SND=1` | Log sound calls to stdout |
| `LOGO_PROFILE=1` | Print heap, stack and call counters on exit |
| `LOGO_SCREENSUM=1` | Print `screen XXXXXXXX` (a checksum of the drawing) on exit |

## Layout

```
docs/            plan and design notes
src/main.c       entry point
src/core/        portable interpreter core (Step 2+)
src/prims/       Logo primitives (in banked RAM on the X16)
src/hal/hal.h    hardware abstraction interface
src/hal/x16/     Commander X16 implementation (VERA, PSG, KERNAL, banks)
src/hal/x16/cart/  the cartridge's boot code (ROM bank 32)
src/hal/host/    native implementation for testing
lib/LOGOLIB/     the Logo library (one procedure per file, autoloaded)
examples/        example programs
assets/logo/     turtle emblem (generated by tools/make_logo.py)
tests/           golden-output tests
tools/           test and emulator scripts
.github/         CI: builds both targets and runs tests on every push
```

## License

MIT — see [LICENSE](LICENSE).
