# Next steps

Working log of what to do next; the roadmap and history are in
[PLAN.md](PLAN.md) §8. Updated 2026-12-09: Step 5 complete; all tests
pass on host and x16emu 2 MB / 512 KB. Step 6 (sound) complete 2026-12-10. Next: Step 7.

## Resume here

**Open proposals, 2026-12-16 (awaiting Tim's answers; pick up later).**

*TOWARDS.* UCBLogo's `TOWARDS [x y]` outputs the heading from the
turtle to a point (probed: `towards [10 10]` from home is 45; towards
its own position is 0; `towards "a` is "towards doesn't like a as
input"). Small and standard. Proposed extensions for games:
1. `TOWARDS n`: a turtle number (`SETH TOWARDS 2`); a number can't be
   mistaken for an [x y] list. MicroWorlds-style Logos take turtle
   names here.
2. `DISTANCE [x y]` and `DISTANCE n`: not in UCBLogo, in LCSI's Logos;
   games need it constantly (examples/check/duel.lg computes it by hand).
3. With several turtles told, both answer for the first (as POS does).
4. Aiming ahead of a moving target (lead / intercept) as a library
   procedure, `LEAD`, rather than a primitive.
Recommendation: TOWARDS with the extension, plus DISTANCE; LEAD in the
library. Question for Tim: standard only, or with turtle numbers and
DISTANCE?

*Duel 2: a special weapon or defence per ship* (Tim: "like Star
Control"; an original roster, each with the torpedo plus one special,
paid for from a recharging battery; players pick ships first):
- Seeker: homing missile, re-aimed each tick (TOWARDS, SETSPEED).
- Warden: shield bubble, hits ignored for 1.5 s (PUTSH shape, a flag).
- Mason: lays mines that drift in orbit, explode on contact (extra
  turtles, WHEN [touching]).
- Phantom: cloak, invisible and trail-free for 3 s (HT, PU, TIMER).
- Gale: a pulse that shoves the enemy away, gravity reversed
  (DISTANCE, the duel's gravity with the sign flipped).
- Lancer: blinks a short way forward (SETPOS, a flash of dots).
Limits: 32 turtles (2 mines per Mason); 16 handlers (use [touching n]
per ship and work out the attacker in the handler); per-tick work tiny
(the missile re-aims a few times a second).
Proposed: keep examples/duel.lg as the simple teaching example, and
make "duel 2" the advanced version (ship choice, specials, later exact
orbits from the orbits showcase): simple duel -> orbits showcase ->
duel 2. Questions for Tim: (1) TOWARDS as above? (2) these six ships,
or his own designs? (3) duel 2 as a separate advanced example? (4)
duel 2 before or after the orbits showcase?

*Answers, 2026-12-17 (Tim; a longer reply was lost):* duel 2 is a
SHOWCASE (not a teaching example). Its six ships' specials, as Tim
set them (replacing the proposal above where they differ):
1. Seeking missile.
2. Temporary shield.
3. Active mines that slowly chase the target, and can also hit the
   ship that laid them.
4. Cloak, until the ship fires.
5. Gravity push.
6. Random hyperspace jump.
Still open: TOWARDS (standard only, or turtle numbers and DISTANCE);
duel 2 before or after the orbits showcase; the city builder below.

*City builder* (proposed earlier the same day; also awaiting answers):
setting (modern, retro-future, island), map 64x64 or 128x128, option B
(the 16-colour tile layer) as its first step, how live it runs, teaching
capstone or showcase, small general helper commands if Logo is too slow.

**Done 2026-12-16: Step 9d, WHEN handlers** (PLAN.md 9d). As built,
with two changes from the design below: WAIT is a machine loop
(K_WAIT), not a primitive that runs handlers itself (nesting machine()
corrupts its static locals on llvm-mos); and the motion task moved
into RAM bank 5, after the images, to give back low RAM. Found on the
way: motion.c cleared the table from a constant in its own code bank,
which reads as bank 5's bytes once bank 5 is mapped (garbage turtles
moving); mt_xfer's buffers must be resident. Design as planned:
- *Where turtles are, for the interrupt.* TOUCHING needs every visible
  turtle's pixel, moving or not. A second region of bank 5, after the
  motion table: per turtle SP_XL/XH/YL/YH and SP_VIS (32-byte arrays at
  $A600). The engine writes it whenever it places a sprite
  (place_sprite, turtle_show; resident helper), the motion task as it
  moves one. Cleared at start-up after spr_load_images.
- *Handler table* (16 entries, bank 5 at $A700, byte arrays): kind, a,
  b, n (16-bit), counter, state (true last frame), fire (set by the
  checker, cleared by C). Instruction lists and condition lists are Logo
  objects in a resident array (GC roots).
- *Who checks what.* The interrupt (motion.s, after moving): touching
  (16x16 boxes on SP_*), edge (MF_STOPPED newly set), every n, click (a
  press counter the mouse task bumps). The Logo side, once per new
  frame: key (con_keyp), over (gfx_read at the turtle's pixel; mode-
  independent; may miss a frame during a long primitive or a
  collection). Edge-triggered: fire when true now and not last frame.
- *Running.* ev_any (golden RAM) is checked with mt_any between
  instructions (eval.c), each frame of WAIT and at the prompt. The
  lowest-numbered fired handler runs as an inserted call (a frame like
  a template's, so STOP ends it and errors say "in WHEN [cond]"); a
  K_WHEN marker clears "in a handler" when it returns; one at a time.
- *At the prompt:* con_readline returns early (CON_EVENT) when ev_any is
  set, keeping the typed text; the REPL runs the handler(s), then the
  line editor redraws the prompt and the unfinished line.
- *TIMER*: the KERNAL's jiffy clock (RDTIM) minus a reset value, in
  seconds; host: ticks counted in WAIT.
- Code: probably code bank 17 (bank 16 has ~425 bytes).

**Done 2026-12-09 (option B chosen):** the parser, reader and printer
are no longer recursive; pending work sits on the evaluator stack. The
printer moved to bank 6 (C stack room 1,199 → 1,749 bytes). The emulator
tests fail if a test uses more than 200 bytes of 6502 stack or leaves
under 256 bytes of C stack. Bank 6 is nearly full (7.7 of 8 KB): new
code goes in bank 8.

**Done 2026-12-09:** loop primitives `FOR FOREACH WHILE UNTIL DO.WHILE
DO.UNTIL` in C (`src/prims/loops.c`, code bank 8 with the templates),
matching UCBLogo 6.2.5 (`tests/loops.lg`; remaining differences are
error wording only, where UCBLogo's messages come from its Logo library).
`FOR` reads `[var start end step]` as UCBLogo does: each member run on
its own, step only with exactly four members. Instruction lists are
parsed when first run. Numbers to/from text (`numtext.c`, 3 KB) moved
from low RAM to bank 7: C stack room 1,175 → 4,511 bytes.
Benchmarks (1000 rounds of `make "s :s + :i`): `REPEAT` 0.91 s, `FOR`
1.76 s, `WHILE` 2.39 s; `FOREACH` over 500 items 1.73 s.

**Done 2026-12-09: 5d-2 library loading.** "I don't know how to X" loads
`LOGOLIB/X.LG` (UCBLogo's autoload) from the parser, `( )` calls and
`APPLY`/`FOREACH` templates; library files may only define procedures
(so loading never runs Logo code mid-parse), everything loaded is
buried (`WF_BURIED`; `BURY UNBURY BURIEDP`), and a file with an error is
closed and reported. HAL: `hal_file_open/readline/close` (X16: KERNAL,
logical file 4, missing file detected from the drive status channel).
Library sources in `lib/LOGOLIB/`, copied next to LOGO.PRG by the build;
test fixtures in `tests/LOGOLIB/`. *Decision:* no start-up core file —
with autoload it isn't needed (and costs start-up time and memory);
easy to add later (`LOAD` in Step 7).

**Done 2026-12-09: 5d-3 the library.** `lib/LOGOLIB/`: `MAP MAP.SE FILTER
FIND REDUCE CROSSMAP CASCADE CASCADE.2 TRANSFER REMOVE REMDUP COMBINE
PICK ISEQ RSEQ PUSH POP QUEUE DEQUEUE` (helpers `LIB.COLLECT LIB.WORD`),
written from the UCBLogo manual's descriptions (not its GPL source),
built on the C `FOREACH`. `tests/library.lg` is identical to UCBLogo.
Needed for it, also done: `TO` with optional `[:x default]`, rest `[:x]`
and default-count inputs (`tests/inputs.lg`, UCBLogo's syntax; PF_VAR
procedures, defaults precompiled as MAKE trees, set-up in bank 8);
`~` line continuation; `?REST`/`?IN`/`?OUT` (any `?word` that isn't a
procedure is a variable; FOREACH binds `?REST`); `LOCALMAKE NAME IGNORE`
primitives. Speed: `MAP` over 500 items 3.05 s (~6 ms per item; a C
`MAP` would be ~2x faster — backlog).
Fixed: the 5d-2 autoloader wrote the RAM-bank register from banked
code in its error path (harmless, same bank, but against the rule); the
bank check had flagged it and the output filter hid it.

**CSLS programs, 2026-12-09** (Harvey, *Computer Science Logo Style*,
from `~/opt/src/ucblogo/csls`, run in both interpreters, not copied in):
- All files load like UCBLogo except `pascal`, `plot`, `streams` (need
  `.MACRO` / backquote) and `master`, `mines`, `buttons` (UCBLogo-only
  helpers `CSLSLOAD`, `LogoPlatform`).
- Output identical to UCBLogo: `pour [8 5 3] 4` (water-jug search),
  `pokerhand`, the `match` pattern matcher; `student` matches for its
  first 10 lines, then needs `THROW`.
- Fixed to get there (`tests/compat.lg`, identical to UCBLogo): an
  instruction may span any number of lines (the reader now resumes line
  by line; "Line too long" is gone), an open `(` continues a line,
  `|...|` quoting, `MEMBERP` on arrays, and programs may redefine the 20
  primitives that are library procedures (or absent) in UCBLogo
  (`QUOTED REVERSE ABS FOR ...`).
- **Missing, by how many CSLS programs use it:** `CATCH THROW ERROR` (9),
  `FOREVER` (9), `TEXT DEFINE PROCEDUREP NAMES ERASE ERPLS COPYDEF`
  (Step 7), `TEST IFTRUE IFFALSE` (5), `READCHAR READWORD READLIST KEYP`
  (5), `CLEARTEXT SETCURSOR CURSOR` (4), `LABEL FILL ARC SETPENSIZE
  PENPAINT PENERASE SETBG` (Step 8), `OPENREAD SETREAD CLOSE OPENWRITE
  SETWRITE EOFP` (Step 7), `SIN COS EXP LN FORM`, `TIME`, `TONE` (Step 6),
  `.MACRO` and backquote, `GOTO`, `MOUSEPOS BUTTONP`.
- Code size: bank 1 7.8 KB and bank 3 7.8 KB (about 400 bytes free
  each); new primitives go to banks 2, 6, 7 or 8.

**Hutton's tic-tac-toe, 2026-12-09** (`examples/tictactoe.lg`, from
*Programming in Haskell* ch. 11, written independently): output
identical to UCBLogo, including play. Needed `READLIST READWORD` (added)
and parentheses inside lists kept as characters until the list is run
(UCBLogo: `[Your square (1-9)?]` prints as written; runparse now splits
`(`, `)`, also off quoted words). **Speed is the problem:** about 0.5 s
per grid at real X16 speed (234 grids 122 s), so replying to the first
move (~55,000 grids) would take ~8 hours. Options in the reply to Tim.
Bank 1 is now 8,036 of 8,188 bytes.

**Hutton exercise version, 2026-12-09** (`examples/tictactoe-fast.lg`):
one board array changed in place, a base-3 position number, every
position's value remembered in a 19683-entry array (Hutton's "build the
tree once"), search stopped as soon as the mover finds a win (exact
values, so the memo stays valid), win check only through the square just
played. Same moves as the plain version in all 17,280 positions 2-5
moves deep (`tools/check_examples.sh build/host/logo full`); a scripted
game is identical to UCBLogo. X16 real speed: first reply 105 s (to a
corner, 673 positions) or 165 s (to the centre, 1001 positions); later
replies ~0.4 s (all positions already known). Arrays may now have up to
59049 members (length stored as a raw 16-bit number).

**Speed option 0 done, 2026-12-09:** loops re-parsed their instruction
lists every time the loop statement started. `FOR WHILE UNTIL DO.WHILE
DO.UNTIL` now take parsed lists from the evaluator's cache, and FOR's
start/end/step members that are numbers or `:variables` skip parsing.
The cache (eval.c `list_trees`) became two-way set-associative, 32
entries (208 bytes): the 16-entry direct-mapped one lost lists to
collisions (first tic-tac-toe reply: 4,288 parses before, 70 after).
Real X16: loops started repeatedly inside procedures 10.23 -> 5.82 s
(`bench/forinproc.lg`), tic-tac-toe first reply 105.5 -> 84.2 s; other
benchmarks unchanged. Profile (418,000 instructions per position before
the fix): heap access 23%, evaluator stack 16%, evaluator 15%, parsing
13-15% (now ~0), allocation 11%, arrays 8.5%.
Also: the profiler failed silently past 10M instructions (fixed); x16emu
runs use `-sound none` (CoreAudio failures stopped every test).

**Done 2026-12-09: `CATCH THROW ERROR`** (UCBLogo behaviour, see
UCBLOGO.md "CATCH, THROW, ERROR"; `tests/catch.lg`). CATCH and loop
frames are now chained on the evaluator stack (`xp`, eval.h: a CATCH
frame is 5 entries, a loop frame gained a link and is 11), so THROW and
errors unwind procedure frames and loops innermost first and put back
inputs, locals, FOR's variable and FOREACH's `#`/`?REST`. This also
fixed an old bug: an error inside a top-level FOR left the variable
changed. Errors carry UCBLogo's error codes (`err_code`); `err_simple`
takes one. A caught error resumes the evaluator from the REPL's
handler (`eval_catch_error`, `eval_resume`). The rare work (unwinding,
THROW, CATCH set-up) is in `src/core/unwind.c`, code bank 6; resident
cost ~1.0 KB (C stack room 3,493 -> 2,554 bytes; part of it is
`machine()` no longer inlined into `eval_line`, which costs nothing per
call). Speed unchanged (fib 3.59 s, tailloop 6.18, forinproc 5.88).
**Code banks 9 and 10 added, 2026-12-09** (Tim chose "the heap starts
later" over a smaller evaluator stack): stack now banks 11-18, heap
19-50, minimum RAM 216 KB (was 200); a 512 KB machine still gets the
full heap and 13 spare banks. `unwind.c` moved to bank 9
(BANK_CONTROL, for the rest of Step 5's control primitives); bank 10
(then reserved for sound; now BANK_MATHS, see below) Free then: bank 1 121, 2 2,160, 3 387,
4 1,749, 6 2,029, 7 1,138, 8 1,498, 9 6,328, 10 8,188 bytes.
Add further banks the same way (bank.h, memmap.h, logo.ld, Makefile).

**Done 2026-12-09: `FOREVER TEST IFTRUE IFT IFFALSE IFF`** (UCBLogo
behaviour, see UCBLOGO.md; `tests/forever.lg`). With no control codes
left (`ctl` is 4 bits, all 16 used), `FOREVER` is `REPEAT` with one
input (count -1) and `IFTRUE`/`IFFALSE` are `IF` with one input;
`TEST` (bank 9, `src/prims/control.c`) keeps its result in a hidden
variable made local to the calling procedure. Resident cost ~0.3 KB.

**Done 2026-12-09: `READCHAR RC READCHARS RCS KEYP KEY?`** (bank 7,
repl.c; `tests/readchar.lg` identical to UCBLogo). They read the input
stream a character at a time (HAL `con_getc`): the keyboard on the X16
(no echo, no Return needed; arrow keys arrive as their codes), the test
file in test builds, standard input on the host, where, as in UCBLogo,
the rest of a line is then read as instructions. `KEYP` peeks the
KERNAL keyboard queue (`cx16_k_kbdbuf_peek`); reading a file it is
false only at the end. Resident cost 128 bytes.

**Done 2026-12-09: the STOP key** stops a running program: every 256
instructions or REPEAT rounds the evaluator calls `hal_stop_key` (X16:
KERNAL STOP, `src/hal/x16/stop.s`, then the keyboard queue is emptied;
host: SIGINT). Error 16 `Stopping...` as in UCBLogo, but not caught by
`CATCH "ERROR` (deliberate, see UCBLOGO.md). Host tests send SIGINT
(`tools/run_tests.sh`).

**Done 2026-12-09: maths.** `SIN COS ARCTAN RADSIN RADCOS RADARCTAN EXP
LN LOG10`, fractional `POWER` (`src/prims/maths.c`, code bank 10 =
BANK_MATHS) and `FORM` (`src/prims/form.c`, bank 2). llvm-mos has no
maths library, so these are our own single-precision routines: reduce
to a small range, short series by one Horner loop over coefficient
tables, undo the reduction. Angles reduce by whole quarter turns, exact
in degrees (`SIN 180`, `COS 90` are 0). Measured against libm double
over 400,000 inputs each: worst relative error 1.5e-7 (SIN, COS), 2-3e-7
(ARCTAN, LN), 9e-8 (EXP); RADSIN/RADCOS 3e-9 absolute. `tests/maths.lg`
matches UCBLogo to 4 decimal places; deliberate difference: `LN 0`, `EXP
1000`, `POWER -8 1/3` are errors (UCBLogo outputs inf/nan). The host
build now uses `-ffp-contract=off` (no fused multiply-add) so its floats
round exactly as the X16's. Sizes: bank 10 6.0 KB, bank 2 7.3 KB; low
RAM -250 bytes (the float compare/divide library routines are resident):
C stack room 1,826 bytes. **Sound (Step 6) gets bank 11** (bank.h,
memmap.h, logo.ld, Makefile; minimum RAM 224 KB).

**Done 2026-12-10: 6a `TONE`, code bank 11.** `TONE pitch duration`
(`src/prims/sound.c`, bank 11 = BANK_SOUND) plays a square wave on PSG
voice 0 for duration 60ths and returns when it ends: UCBLogo's
undocumented TONE (its Mac version takes 60ths; CSLS `crypto` uses
`tone 440 15`), fractions dropped, nothing if either input is 0 or
less; pitches above 24,411 Hz (the 16-bit PSG limit) play at 24,411.
`WAIT` moved to bank 11; both now check the STOP key every tick
(`WAIT 60000` couldn't be stopped). Test builds keep a checksum of
every PSG register write (read back from VRAM on the X16) and print
`sound XXXXXXXX` after the run, like `screen`; `tests/sound.lg` agrees
on host and x16emu (2 MB, 512 KB, 224 KB). Stack now banks 12-19, heap
20-51, minimum RAM 224 KB. C stack room 1,795 bytes; bank 11 973 bytes.
*Heard by Tim 2026-12-10* (`make run`: `tone 440 60`): as described.

**Done 2026-12-10: 6b background sound queue.** Tim chose: `TONE`
stays blocking (UCBLogo); new `BGTONE pitch 60ths` queues (pitch 0 is a
rest; integer inputs, 0-24,411 Hz, 0-65,535 ticks), `QUIET` empties the
queue, `SOUNDP`/`SOUND?` is TRUE until the last note ends; the STOP key
also quiets it. Played on PSG voice 1 (TONE uses voice 0, so they mix)
by the 60 Hz VSYNC interrupt: `src/hal/x16/sndirq.s`, a 16-entry ring
(15 usable; a full queue makes BGTONE wait) in **golden RAM $0400-$045A**
(first use of it; memmap.h). Resident cost is only the interrupt stub
(maps bank 11 in, calls `bg_tick` there, puts the bank back) and the
remove routine; installed by the first BGTONE (`hal_init` runs before
the code banks are loaded). The handler saves VERA CTRL and port 0's
address. The X16 sound HAL is now mostly in bank 11
(`src/hal/x16/sndbank.c`); `err_stopped` and `snd_shutdown_x16` reach it
through FARV (both added to check_banks' ALLOWED). Host build simulates
the queue, advanced by `hal_wait_ticks`, so `tests/bgsound.lg` (timing
via SOUNDP, full queue, rests, QUIET, drawing while playing) gives the
same output on both. Checked by recording x16emu's audio (`-wav`,
without `-sound none`) and measuring it: notes, rest and lengths exact
to the tick, voice silenced at the end, also while the turtle draws.
C stack room 1,660 bytes (test build 1,462); bank 11 1,766 bytes.
*Heard by Tim 2026-12-10* (`bgtone 262 20 bgtone 330 20 bgtone 392
40 repeat 36 [fd 60 bk 60 rt 10]`): plays while the turtle draws.

**Done 2026-12-10: 6c FM `PLAY` and `INSTRUMENT`.** `PLAY notes` plays a
word, or a list of words joined with spaces, in X16 BASIC's FMPLAY
notation (`[t120 o4 l8 c d e f g2 r4 >c]`: tempo, octave, lengths, dots,
sharps/flats, rests, volume...) through the ROM's own player
(`bas_fmplaystring`) on FM channel 0, and returns when it ends (like
TONE; the player also stops on the STOP key, then we release the note
and report Stopping...). Letters go to capitals; up to 255 characters.
`INSTRUMENT n` loads ROM patch 0-162 (`ym_loadpatch`, as FMINST).
*Decision:* PLAN's `PLAY [C4 E4 G4]` would mean quarter notes in this
notation, not octave 4; we use the X16's documented language rather
than invent one. `src/hal/x16/fm.s` (bank 11) maps ROM bank 10 in via
$01 and saves llvm-mos's callee-saved rc20-rc29 ($0E-$17, inside the
KERNAL's r0-r15, which the ROM uses) in golden RAM $0460; the note
string is in golden RAM $0500 (the ROM wants low RAM). Host: inputs
checked, calls logged (LOGO_TRACE_SND); `tests/fm.lg`. Checked by WAV
(FFT): C4 E4 G4 quarter notes at 120 bpm 0.5 s each, rest, patch 64 at
A5 880 Hz, and an FM C3 sounding together with a BGTONE (the queue's
interrupt runs fine during the ROM player). Resident cost 32 bytes.

**Step 7 is complete (2026-12-11), with its audit:**
- **String literals out of low RAM:** banked files' string literals were
  resident (clang's section pragma moves only named constants). New
  `BSTR("...")` (bank.h) puts one in the file's bank; applied to the 37
  literals passed straight to err_str/err_simple/con_puts/puts_ (strings
  read at once, so the bank is mapped). C stack room 1,627 -> 2,053.
  Not used for strings handed to word_from_text/intern (they can switch
  banks while reading) or kept for later.
- Per-function comments in arith.c, data.c, logic.c, error.c (Tim's
  list for after Step 7).
- Benchmarks all within 2% of Step 5 (PLAN). Step 5's applycall 0.71 s
  was a recording slip: the Step 5 build measures 1.07 s.
- KERNAL interrupt and llvm-mos's callee-saved registers ($0E-$17, in
  the KERNAL's r6-r11): the KERNAL symbols show no save/restore around
  its interrupt code, but every test and benchmark runs with the 60 Hz
  interrupt and none has gone wrong. **Check again in Step 8** when
  mouse or joystick reading is turned on (the KERNAL's mouse code runs
  in the interrupt).
- Banks 1 (82 bytes free) and 7 (38) are full: new code goes to other
  banks.

**Done 2026-12-11: editor cut/copy/paste, whole lines** (Tim chose this
over a Shift selection for now; keys may be remapped later). F4 cuts
the cursor's line, F6 copies it and goes down a line, F8 pastes the
clipboard above the cursor's line; F4 or F6 again at once adds the next
line, so several lines move together (nano-style), any other key starts
a new clipboard. The clipboard is a 5th borrowed stack bank (8 KB;
edbuf.h ED_CLIP), emptied at each EDIT. Ctrl+X/C/V can't be used: on
the X16 Ctrl+C is STOP, Ctrl+V is F11's code, Ctrl+X Shift+Tab; and
Shift+arrows give the same codes as arrows (a selection would read the
KERNAL's modifier state). Bank 11 6.7 KB; C stack room 1,620 bytes.

**Done 2026-12-11: editor function keys and command-line history**
(Tim). Editor: **F2** saves and leaves; **F10, Esc, STOP** quit without
saving (Esc as DOS programs use it); F1 Help, F3 Find, F5 Load, F7
Format show "not implemented yet" on the status line until the next
key, other function keys "no use yet". *Later (Tim):* load, find,
help, and format (as a helper library). History: the REPL keeps the
last 20 lines typed at a prompt (`core/history.c`, heap T_STR chains,
not READLIST's or files'); Up/Down in the X16 line editor, and in the
test builds' and host's line readers (`hal/con.c con_recall`), so
`tests/history.lg` (raw key bytes) runs everywhere.
- **Found:** string literals in banked files go to *resident* .rodata
  (the section pragma only moves named constants): the editor's
  status texts cost 300 bytes of low RAM until made named arrays. Other
  banked files have many literals (error messages, "Make \"" ...): for
  the 7f audit.
- Status-line messages go after 3 seconds (Tim): `con_getc_wait`
  (hal.h) polls the keyboard a frame at a time; builds reading a file
  just read on, so only the keyboard check below can show the timeout.
- `con_history` reuses word.c's `str_copy` (lines up to 255
  characters come back). C stack room 1,666 bytes.

**Done 2026-12-11: 7d the editor** (Tim: Esc keeps, STOP cancels;
function keys later; memory option (a), refined: the text borrows the
top 4 evaluator-stack banks rather than heap banks, free unless EDIT runs
deep in a recursion). `tests/edit.lg` (generated by
`tools/make_edit_test.py`: raw key codes) covers editing, new
procedures, STOP, `(EDIT)`, a mistake sent back to the editor, long
lines, Tab, EDN/EDPL/EDNS/EDPLS/EDPS/EDALL.
- `src/services/editor.c` (bank 11): gap buffer, keys, drawing only what
  changed; `src/services/edbuf.c` (resident: switches banks to reach the
  text); `src/hal/x16/edscreen.c` (bank 11): an 80x60 map of its own at
  VRAM $14400, scale 1x, graphics and sprites hidden, all registers put
  back on leaving; host: an in-memory screen (`LOGO_EDSCREEN=1` prints
  it). `.EDIT` (repl.c) fills the text with PO's output
  (`con_output = CON_TO_EDITOR`), runs the editor, reads it back with
  LOAD's `read_file`; EDIT and friends are lib/LOGOLIB files.
- **Bugs found on the way:** `.EDIT`'s error handler left `src_lb`
  pointing into a dead stack frame (an error inside a TO body), which
  corrupted memory about one run in 20; the evaluator stack also needed
  restoring there. The test runner now sets AddressSanitizer's
  `detect_stack_use_after_return`. EDIT/ED needed a default input count
  of 1 (`to edit [:ed.what []] 1`), or `edit "sq` ran EDIT with none.
- **Low RAM:** the editor's resident parts cost ~400 bytes; plot and
  line drawing (gfx.c, ~600 bytes) moved to the turtle's bank 4. C stack
  room 1,741 bytes. Banks: 4 7.1 KB, 7 7.1 KB, 11 5.3 KB, 12 7.7 KB.
- *Needs Tim at the keyboard* (`make run`): `edit "anything`, type,
  arrows, PgUp/PgDn, Esc and STOP; then `fd 50` to see the picture
  survived.

**Done 2026-12-11: 7e friendly error messages** (`tests/errmsgs.lg`,
as UCBLogo apart from UCBLOGO.md "Error messages").
- Operators: the parser marks call trees written as operators
  (`TC_INFIX` in the node's extra byte, above the input count, now read
  through `TC_NARGS`); the evaluator copies the mark to `cur_infix` for
  the 11 operator primitives only, on the path that already tests for
  them, and clears it when APPLY/loops dispatch. error.c names `/`.
- The line: proc_cache marks each line's first tree (`TC_LINE`);
  `current_line_impl` (unwind.c) finds the running instruction from
  the procedure frame's [rem][K_SEQ] entry and counts marks. Shown by
  the REPL under the message, ERROR's fourth item. Errors while
  preparing a body (`parse_proc`/`parse_line`, parse.c) report that
  procedure and line.
- **Low RAM:** the message-building extras and the post-load start-up
  (eval_init, words_init, prims_init: `setup.c`) moved to bank 9 behind
  wrappers; C stack room 1,391 -> 1,744 bytes.

**2026-12-11: up to 6 files open** (was 4; Tim). The KERNAL allows 10
logical files and drive 8 has 13 data channels; how many CMDR-DOS on a
real SD card holds open at once is the open check below.

**Done 2026-12-11: 7c file streams** (`src/prims/streams.c`, bank 7;
`tests/streams.lg` matches UCBLogo apart from UCBLOGO.md "File
streams"). Open files are named in `stream_name[]` (indexed by HAL
handle, a GC root); `stream_reader` is SETREAD's file, `con_output`
SETWRITE's. READLIST/READWORD/READCHAR(S)/KEYP follow `stream_reader`
(READLIST by pointing the REPL's line reading at the file for the
call); prompts and error messages go to the screen, the writer is put
back after an error. HAL: `hal_fopen` takes a mode ('r' 'w' 'a';
X16 ",S,A" appends), `hal_fgetc` added.
**Low RAM:** the 12 new primitives' table entries cost ~270 bytes;
won back by sharing the reader's word buffer with runparse's
(`tbuf` = `wbuf`, reader.c: they never overlap). C stack room 1,390.

**Done 2026-12-11: 7b `SAVE` and `LOAD`.** SAVE (listing.c) sends
POALL into the file (`con_output`, below); the file matches UCBLogo's
byte for byte (`tests/saveload.lg`). LOAD is `lib/LOGOLIB/LOAD.LG`:
`run .load :load.file`, then STARTUP; `.LOAD` (repl.c) reads the file
with the library loader's code (`read_file`): TO defines (keeping the
source, silently), other instructions are collected and returned.
Differences in UCBLOGO.md "Workspace".
- **File HAL redone for 7c:** handles, up to 4 files open, reading or
  writing (`hal_fopen/freadline/feof/fputc/fclose`; X16 logical files
  4-7, "@:NAME,S,W" to write). `con_output` sends console output
  (PRINT, PO, ...) to a file: SAVE now, SETWRITE in 7c; the REPL puts it
  back on the screen before reporting an error.
- **Low RAM:** the file routines run from bank 7 behind resident
  wrappers (only hal_fputc/hal_feof resident); numtext.c (3 KB) moved
  from bank 7 to bank 9 to make room; the autoloader's 256-byte name
  buffer on the C stack became txt_a (deepest test C stack 1,042 ->
  922 bytes). C stack room 1,405 (test build 1,251); banks 7 5.1 KB, 9 5.5 KB, 12 7.2 KB.
- Test harness: x16emu -echo copies every CHROUT to the log, file
  writes included, so hal_fputc sends bytes with CIOUT after CHKOUT.

**Done 2026-12-11: 7a workspace primitives** (`src/prims/listing.c`,
new code bank 12 = BANK_WORKSPACE; `tests/workspace.lg` matches UCBLogo
apart from the differences in UCBLOGO.md "Workspace").
- *Tim's choice:* procedures keep their source text, so PO (and SAVE,
  EDIT) give them back as typed. A T_PROC's b field is now
  (formals . (lines . source)), source = (title . body lines) as T_STR
  chains; accessors in parse.h. The REPL captures each physical line
  while a TO is open (repl.c `src_lb`); library files keep none.
- **Bugs found on the way:** the source capture allocates between the
  lines of a multi-line instruction, which the reader had assumed never
  happens — its unfinished list (`rd_head`) is now a GC root; and
  proc_define's new `cons(stored, cons(lines, NIL))` needed `stored`
  protected (both caught by `make gc-stress`). On the X16, PO crashed:
  print_obj was given an output function in bank 12, called after
  print_obj had mapped its own bank. New rule 5 in bank.h: callbacks
  handed to bank-switching resident code must be resident.
- The "is a primitive" list (`redefinable`) moved from bank 1 to
  listing.c (resident wrapper `check_redefine`); bank 1 gained 270
  bytes. pbuf moved to golden RAM $0700 (memmap.h; golden RAM now
  full). Minimum RAM 232 KB (stack banks 13-20, heap 21-52).
- Sizes: C stack room 1,654 bytes; bank 12 6,828 of 8,188.
- x16emu ran 5-8x slower than usual from about 00:45 (the previous
  commit's build too, so not the code; display asleep?). Use a long
  EMU_TIMEOUT then.

**Audit after Step 6 (2026-12-11).** Tim's rule from now on: a focused
audit at the end of every step, and code commented for future
developers and porters. Fixed:
- **GC bug in `POS`** (graphics.c): `cons(fix16_obj(x), cons(y, NIL))`
  — C may evaluate arguments in any order; the host built the inner
  cons first and lost it to a GC inside fix16_obj (`[96.8525] 96.8525`).
  Latent on the X16 (its compiler happened to use the safe order).
  Found with the new **`make gc-stress`** (host: GC before every
  allocation, abort on any use of a freed node); the whole suite now
  passes under it except gc.lg's heap-size check.
- `PLAY`: the space between words could take the length to 256 before
  the next word was copied (2 bytes past the host's buffer; the X16's
  was big enough). Bounded exactly now.
- `tools/check_banks.py`: a jsr or jmp past the end of its own bank's
  code is now an error (jmp wasn't checked); its comment says what it
  can't see (calls to another bank at a coinciding address).
- Loop/CATCH frame sizes were written out in eval.c, unwind.c and
  loops.c; now `LOOP_FRAME`, `CATCH_FRAME`, `XP_LINK` in eval.h
  (byte-identical X16 binary).
- hal.h: sound comments put in order and named correctly; new
  [PORTING.md](PORTING.md) (layers, what a port provides, X16-only
  parts, compiler extensions, checking a port); selftest.h header.

Findings, with Tim's decisions (2026-12-11):
- **Low RAM: done.** `txt_a`/`txt_b` moved to golden RAM $0500-$06FF
  on the X16, shared with PLAY's string: C stack room 1,628 -> 2,140
  bytes. Still resident: `line` 512, `wbuf tbuf pbuf numbuf obarray`
  256 each; golden RAM $0700-$07FF is free.
- STOP during PLAY: **confirmed by Tim**, it stops correctly.
- **Keep in mind** when choosing how to speed up lines: VERA FX line
  drawing (backlog) would clash with the sound interrupt's DATA0
  writes (save/clear FX state in sndirq.s, or pause the queue while
  drawing).
- Whether the KERNAL's IRQ handler preserves r0-r15 (llvm-mos keeps
  callee-saved registers at $0E-$17): x16emu runs the real ROM, so
  real hardware wouldn't tell more; check in the emulator by watching
  writes to $0E-$17 during interrupts. **After Step 7**, with Tim's
  real-hardware run.
- **After Step 7:** per-function comments for arith.c, data.c, logic.c,
  error.c. hal/x16/file.c: CRLF files give an extra empty line
  (harmless), drive 8 is fixed.

**Step 6 is complete (2026-12-10).** Sizes: LOGO.PRG 33,793 bytes, C
stack room 1,628 (test build ~1,430), bank 11 2,443 bytes. Benchmarks
unchanged (nothing new runs unless sound is used: the interrupt is
installed by the first BGTONE). Backlog: FM in the background
(`BGPLAY`, queue FM notes from the interrupt with our own YM writes —
the ROM player can't be called from the interrupt), chords
(`bas_fmchordstring`), more channels/voices, PSG volume/waveform.

**Done 2026-12-11: `PRIMITIVES`** (listing.c): every built-in name,
sorted, with the operators, as UCBLogo; `PRIMITIVEP "+` is TRUE.
`tests/primitives.lg`. Bank 12 had filled up, so DEFINE and COPYDEF
moved to a new `src/prims/define.c` in bank 6.
- **Found (audit):** the emulator test build had been failing the bank
  check (`main` calling bank 11: `snd_shutdown_x16`, a FAR wrapper, and
  `snd_all_off` behind it were inlined), but make left the program in
  place and the next `make emu-logo-test` ran the tests with it. Fixed
  with `noinline` on those and on `err_stopped`, and the Makefile now has
  `.DELETE_ON_ERROR`, so a build that fails a check leaves nothing to
  run. Lesson: every function a FAR wrapper calls, and every wrapper,
  must be noinline (BANKED_ENTRY), or LTO may move code across banks.

**Done 2026-12-11: `FILL` and `LABEL`** (8a, `src/prims/fill.c`, code
bank 13; `tests/fill.lg`). FILL is a scanline flood fill: it paints a
run of the old colour on one row (the HAL's new `gfx_span`, which uses
VERA's auto-increment) and remembers where each run starts on the rows
above and below, on the evaluator stack, so no recursion and no buffer.
LABEL draws with the X16's ISO font, copied from the ROM by
`tools/make_label_font.py` into `font_iso.inc` (public domain:
docs/THIRD_PARTY.md). The turtle's pixel and pen colour come through one
FAR wrapper (`turtle_pixel`); the pixel read (`m0_read`, only FILL uses
it) moved into bank 13 with them. Speed (real X16 speed, `emu_bench.sh`):
filling the whole screen took 8.1 s reading pixel by pixel; the HAL's
`gfx_scan` (one VRAM address, then the data port with auto-increment
or -decrement) brought it to 1.75 s. 1,560 LABEL characters take 3 s.
A hand-written `gfx_scan` loop could be faster again (later, if games
need it; `tests/fill_edges.lg` checks the edges). There are now more than 256
primitives, so the primitive number (`cur_prim`, `nprims`) is 16 bits.
Next: `FILLED colour [instructions]`.

**Done 2026-12-11: `FILLED colour [instructions]`** (8a; `tests/filled.lg`).
A library procedure, lib/LOGOLIB/FILLED.LG, around `.POLYSTART` and
`.POLYEND` (prims/fill.c, bank 13): while recording, the turtle's
`move_to` notes each move's pixel (before wrapping) in `poly_pts`, a
GC root; the REPL stops recording at the prompt. `.POLYEND` fills by
rows with an active-edge table (edges sorted by top row on the
evaluator stack; only the edges crossing a row are looked at) and the
outline is drawn from the turtle bank (`turtle_outline`). Speed: a
360-step circle filled in 2.1 s (0.7 s of it drawing the circle); the
first version, which looked at every edge on every row, took 8.5 s.
Differences from UCBLogo: docs/UCBLOGO.md "FILLED".
- **Code bank 4 is full** (8,136 of 8,188 bytes): `.POLYSTART` moved to
  bank 13 to fit. New turtle code (8b mouse, 8c turtles) must go
  elsewhere, or something must move out of bank 4.
- **Found:** our `AND` and `OR` don't take instruction lists, which
  UCBLogo runs lazily (`or [true] [1 / 0]`). For the backlog.

**Done 2026-12-11: the mouse** (8b; `src/prims/input.c`,
`src/hal/x16/input.c`, both bank 13; `tests/mouse.lg`). `MOUSEPOS
CLICKPOS BUTTONP BUTTON? BUTTON`. The first one used installs our
interrupt (the sound queue's, sndirq.s) and calls the KERNAL's
mouse_config(1, 40, 30); the interrupt's new `mouse_tick` calls the
KERNAL's mouse_get every VSYNC and keeps the position, the buttons and
the last press (and where) in golden RAM $0470, so clicks between the
program's looks aren't lost. The pointer is the KERNAL's sprite 0 with
its image at VRAM $13000, so the turtle moved to sprite 1 and its
images to $18400. The editor turns sprites off, so the pointer hides
there. Host: a still mouse from LOGO_MOUSE="x y buttons" (default the
centre, where the X16's starts). Resident cost 127 bytes.
- **KERNAL interrupt vs llvm-mos's registers, rechecked (x16-rom r49
  source):** the KERNAL's interrupt mouse code (mouse_scan,
  mouse_update_position, sprite_set_position) uses only r0-r1 ($02-
  $05), pushed and popped around it; our callee-saved $0E-$17 (r6-r11)
  aren't touched. mouse_tick saves r0-r1 around its own mouse_get too.
- **Found:** golden RAM isn't cleared at start-up, so `ms_on` began as
  garbage and the mouse was never started (MOUSEPOS gave [1755 5435]);
  hal_init clears it now.
- **To try with a real mouse** (Tim is on a trackpad 2026-12-17..28;
  checked in x16emu only at the start position): moving gives MOUSEPOS
  in turtle coordinates; a left click makes BUTTON 1 once, then 0;
  right click 2; middle 3; BUTTONP true while held; CLICKPOS where the
  click was; a quick click inside a long drawing still shows in BUTTON;
  the pointer hides in the editor and comes back; BYE hides it.
  Example: `forever [if buttonp [setpos mousepos]]` draws with the
  mouse.

Tim confirmed the mouse on the trackpad (moving, left button, drawing
with `forever [if buttonp [setpos mousepos]]`).

**Done 2026-12-11: joysticks** (8b; `src/prims/input.c`,
`src/hal/x16/input.c`, bank 13; `tests/joystick.lg`). `JOYSTICK n`
(buttons held, as a list of words), `JOYSTICKP n` / `JOYSTICK? n`.
Ours (UCBLogo has none); 0 is the KERNAL's keyboard joystick, 1-4 the
controller ports; the KERNAL reads them in its interrupt (only $9F01
port pins and its own variables: nothing of ours). `make run
RUN_FLAGS=-joy1` puts a game controller (Tim: the Xbox controller) on
joystick 1 in x16emu. The tests see none connected (as the host).
Bank 13 is nearly full (7,691 of 8,188); resident 98 bytes (the KERNAL
call), C stack room 1,295.
- **To try:** `forever [show joystick 1 wait 10]` with the controller;
  then 0 with the keyboard keys. Which physical button shows which
  name (the emulator maps by position, SNES layout). **Watch for:** the
  keyboard joystick's keys also go to Logo's keyboard buffer, so after
  STOP they may appear at the prompt (arrows recalling history). If
  that's a nuisance, empty the buffer when a program stops.
- Tim confirmed joystick 0 (keyboard) with `make run`. Once STOP
  (Ctrl+C) didn't stop `forever [show joystick 0 wait 10]`; it worked on
  the next try (maybe the KVM switch). **If it comes back:** the
  KERNAL's STOP flag (kbdbuf.s `stkey`) is cleared by the next key put
  in the buffer, so a key auto-repeating could hide a STOP between our
  looks; the fix would be to latch STOP in our VSYNC interrupt (one key
  per frame, so none slips by), with the interrupt installed at start.

**Resume here (2026-12-16):** 8a and 8b are done, hand-tests included
(joysticks 2026-12-15; the real-mouse list above waits until after
Dec 28). Working on step 1 of the agreed order (below, "Missing UCBLogo
names"): room.
- *Done 2026-12-16: primitive names out of resident RAM.* New code bank
  14 (BANK_NAMES; minimum RAM 240 -> 248 KB). The table entries moved
  to `src/prims/prims.def`, included by `table.c` (the resident table,
  now holding each name's offset) and `names.c` (the names, in bank 14);
  `names.h` gets the offsets at compile time (offsetof on a struct with
  one member per entry, named after its line), so `prims[]` stays const.
  Code reads a name with `prim_name(i)`, which copies it out of the bank.
  C stack room 1,295 -> 3,032 bytes; bank 14 has 1,802 of 8,188 used.
  Host tests 51/51, emulator 46/46 (2 MB and 512 KB), emu-test passes.
- *Next: the compiler's float and 64-bit helpers* (`__mulsf3`,
  `__addsf3`, `__divsf3`, `__floatsisf`, `__floatunsisf`, compares,
  `__muldi3` ...): about 5.3 KB of resident code, called from banks 2, 9,
  10 and some resident code (`num_to_int`, `arg_fix16`). Moving them
  means gathering their callers into one bank or calling them through
  FAR wrappers; measure speed (perf gate) before keeping it. Integer
  division helpers are another ~2.8 KB but hot: leave them.
- *8c, first part done (2026-12-16): TELL, WHO, 32 turtles.* Design
  below ("8c design"). Turtle n is sprite n; HAL `spr_set(n, x, y, k,
  visible)` replaces spr_show/spr_move/spr_heading (no state per
  sprite in the HAL). The current turtle's state is `turtle_cur`
  (resident struct, turtle.c, bank 4 code unchanged apart from that);
  the others wait in bank 14 (`services/turtles.c`, section
  .bank14.data: data written at run time in a code bank, so only bank
  14 code touches it); `turtle_select(n)` swaps. Per-turtle primitives
  are TRT in prims.def (bank field BANK_TURTLE_EACH = 15, not a real
  bank); `prim_call` runs them for each told turtle (far.c
  turtle_each); FILL/LABEL/FILLED select the first told turtle first
  (turtle_first). A hidden turtle's moves skip the sprite (as before:
  without that, `circles` bench was 22% slower). Bench vs before:
  squares 1.03-1.04 (1.03-1.04), circles 1.24-1.26 (1.24), circle_st
  0.76-0.77 (0.75). Resident cost 157 bytes (C stack room 3,032 ->
  2,875); bank 4 8,054 of 8,188; bank 14 3,428. `tests/turtles.lg`
  (host 52/52, emulator 47/47); screenshot checked four turtles on the
  X16 build.
- *8c, second part done (2026-12-16): ASK and EACH.* Loops in
  prims/loops.c (bank 8) sharing CTL_ASK (ASK has 2 inputs, EACH 1).
  To free control codes, WHILE UNTIL DO.WHILE DO.UNTIL now share
  CTL_WHILE and are told apart by name (prim_name, as IFTRUE/IFFALSE):
  2 codes left for Step 9 (WHEN). The frame's f1 is the told turtles
  (WHO's value), put back by finish(), by x_undo (unwind.c: errors,
  THROW) and by drop_x (eval.c: STOP/OUTPUT leaving a procedure).
  `turtles_set(x, show)` / `turtles_who()` (far.c -> tell.c) let other
  banks tell turtles. A loop's value is now loop_arg at LA_DONE
  (NOVALUE except ASK, which outputs like RUN). Resident cost 96 bytes
  (C stack room 2,779); bank 8 7,050; bank 14 3,489. Benchmarks
  unchanged (whileloop 2.40-2.41 / 2.40-2.42 before; forloop, foreach,
  squares the same). tests/turtles.lg covers both; host 52/52,
  emulator 47/47.
- *8c, shapes done (2026-12-16).* Decided with Tim: user shapes 1-32,
  16x16, 8 bpp (any colours), no turning; the triangle as a second
  turning shape (visible among many turtles), 18 headings (every 20
  degrees: VRAM and bank 5 have no room for 36 beside 32 full-colour
  shapes); Atari's 8x16 bit shapes through the library's ATARI.SHAPE
  (loaded only when used), each bit two pixels wide. VRAM (vera.h):
  triangle $13100, shapes 1-9 $13A00, 10-32 $19600 (both 256-aligned).
  `tools/make_sprites.py` draws the triangle (white outline, dark grey
  edge) after the turtle in TURTLES.BIN (6,912 bytes; the turtle's
  images unchanged). HAL: image numbers in spr_set (SPR_IMG_TRIANGLE
  36, SPR_IMG_SHAPE 64), `spr_shape_put_row/get_row`; sums in 32-byte
  units keep it small. SETSH/SHAPE are per-turtle (bank 4, via
  shape_arg/shape_obj in bank 14); PUTSH/GETSH in prims/shapes.c.
  Resident cost 287 bytes (C stack room 2,492); bank 4 8,130 of 8,188
  (nearly full again), bank 5 6,912, bank 14 4,809. tests/shapes.lg;
  host 53/53, emulator 48/48; screenshot checked on the X16 build.
  `tools/emu_screenshot.sh` now copies LOGOLIB too.
- *Found on the way (to do):* UCBLogo's AND and OR take instruction
  lists as inputs and run them only when needed (`(and "false [print
  "x])` prints nothing); ours says "and doesn't like [...] as input".
- *8c is complete.* Later for shapes: an editor (Atari EDSH), other
  sprite sizes, turning shapes. **Tim's note (2026-12-16): flips and 90
  degree turns for custom shapes, in slower non-resident code.** VERA
  flips a sprite for free (H/V bits in its attributes: one more
  per-turtle setting, no VRAM); 90 degree turns as library functions
  on rows (ROTATE.SHAPE, FLIP.SHAPE: rows in, rows out, e.g. `PUTSH 2
  ROTATE.SHAPE GETSH 1`), loaded only when used. With the flips, two
  images give four directions: 0 as is, 180 both flips, 90 and 270 the
  turned copy with one flip.
- *Done 2026-12-16: drawing without a turtle* (the "To return to soon"
  item above). Tim chose screen pixels: (0, 0) top left, y down.
  `LINE x1 y1 x2 y2 (colour)`, `SETPIXEL x y (colour)`, `PIXEL x y`
  (-1 off the screen), `FILLAT x y (colour)`; colour defaults to the
  first told turtle's pen; positions rounded, within +-8191 (so the
  line routine's sums fit in 16 bits: no clipping code needed, off-
  screen pixels are skipped). prims/draw.c in bank 14; they reach
  m0_line (bank 4), gfx_read and FILL's flood (bank 13, now
  fill_at_impl, shared with FILL) through gfx_line_far, gfx_read_far,
  fill_at (far.c). Resident cost 70 bytes (C stack room 2,422); bank
  13 7,784, bank 14 6,122. tests/draw.lg (the X16's screen checksum
  matches the host's); host 54/54, emulator 49/49.
- *8d, the 640x480 4-colour mode (2026-12-16).* Decided with Tim: one
  turtle step = 1 pixel (+-320 x +-240); SETRES 320/640 with HIRES/LORES
  aliases; black/white/red/cyan to start, SETHIRESCOLORS [c1 c2 c3 c4]
  picks any four (our name: UCBLogo's SETPALETTE n [r g b] is another
  thing); dithering on by default, SETDITHER "false for the nearest.
  - *Design.* hal/hires.c is shared by host and X16 (X16: code bank 15)
    and draws through hal/hires_io.h (VRAM as a byte stream, palette),
    so both make the same bytes and screen checksums compare them. The
    four are palette entries 240-243 (layer 0 palette offset 15; saved
    and put back by LORES); pens 240-243 are solid and PIXEL gives
    240-243. A pen colour's 4x4 Bayer pattern (one VRAM byte per row)
    is the best mix of two of the four in sixteenths (weighted RGB
    distance; worked out on a colour change). FILL with a pattern that
    holds the colour filled over: flood in a solid temporary colour,
    noting the runs (a heap list), then paint the pattern over them
    (prims/fill.c fill_at_impl).
  - *HAL shape changed:* the gfx_mode table of function pointers is
    gone. Each gfx_* routine is one function that checks gfx_m: on the
    6502 indirect calls at every call site cost far more (bank 4 and 13
    overflowed). gfx_plot/gfx_line are now resident stubs into bank 15
    (lo-res's too: they moved out of full bank 4, which has 617 bytes
    free now); read/span/scan/leaves/solid stay in bank 13 and go on to
    bank 15 in hi-res. The turtle-free LINE calls gfx_line directly.
  - *X16 display:* scale 128 and layer 0 as a 640-wide 2 bpp bitmap
    (x16/screen.c); the KERNAL's text map is 128 cells wide, so the
    console just becomes 80x60 (con_resize; 10-row split strip), MORE's
    page follows (con_more_cols/rows), the mouse range follows. Sprites
    show at half size (VERA scales them with everything).
  - *Moves for room:* mouse/joystick code (prims/input.c, x16/input.c)
    bank 13 -> 15; BANK_TURTLE_EACH is now bank 0 (only CTRL entries
    had it). The sine table is 16-bit. Minimum RAM 256 KB (bank 15).
  - *Found and fixed:* the dither distance squared an int16 in `int`
    (16 bits on the 6502, 32 on the host): patterns differed. Checked
    all 256 colours' patterns host vs X16: identical.
  - *Resident cost* ~600 bytes in all (C stack room 2,422 -> 1,826):
    stubs into bank 15 (~250), the console's variable size (~250, the
    compiler can't fold the sums; whole-row loops now always do 80
    cells to claw some back). To recover later.
  - *Speed* (emu_bench, before -> after): squares 1.02-1.04 -> 0.97
    (the lo-res pixel inlined into the line loop, now in bank 15),
    circles 1.27 -> 1.28-1.30, circle_st 0.75-0.78 -> 0.80-0.81 (a mode
    check and bank switch per move). Tests: host 55/55; emulator all
    pass, gc.lg only at normal emulator speed (40 s; it timed out at
    189 s while the emulator ran 5-8x slow, as the old build did, 345
    s). tests/hires.lg's picture checksum matches host and X16.
  - *Limits:* a patterned area can't be refilled as a whole (its
    pixels of one colour aren't joined), as on 8-bit machines; the
    host's PPM now uses the full 256-colour palette.
- **Done 2026-12-16: 8e the ROM cartridge** (Tim has a physical card
  on order). `make cart` -> build/x16/LOGO.CRT (x16emu -cart) and
  LOGO.BIN (raw from bank 32: x16emu -cartbin, or for programming the
  card); `make run-cart`; `make emu-cart-test`.
  - *Layout:* bank 32 is src/hal/x16/cart/boot.s (cart.ld): "CX16",
    the entry at $C004, a header at $C007 ("LOGO", the places of
    LOGO.PRG, LOGO.BNK, the library directory, and _start), vectors to
    an RTI. From bank 33 a page-aligned stream (tools/make_cart.py):
    LOGO.PRG, LOGO.BNK, the library (directory, then files). 192 KB,
    banks 32-43.
  - *Boot:* the KERNAL (r49 boot_cartridge) calls $C004 with
    interrupts off after setting up screen, sound and DOS; Shift skips
    it. boot.s copies a 114-byte copier to $9E00 (make_cart checks
    LOGO.PRG ends below), which copies LOGO.PRG to $0801 and LOGO.BNK
    to RAM banks 1-15 with interrupts off, maps the KERNAL back, CLI,
    and jumps to _start (taken from the PRG's SYS stub). BYE returns
    to the KERNAL, which starts BASIC.
  - *Knowing:* make_cart patches the cartridge's copy of LOGO.PRG:
    `hal_code_source` (x16/system.c, volatile, initialised 'D') becomes
    'C', and hal_load_code then skips loading LOGO.BNK (the signatures
    are still checked). Chosen over a golden-RAM marker, which cost
    ~130 resident bytes once LTO reshuffled main.
  - *Library from ROM:* x16/file.c: a file opened to read that isn't
    on the drive (or no SD card) is looked up in the cartridge's
    directory (case ignored); an SD copy wins. cartrom.s cart_get
    reads a byte with SEI around the ROM-bank switch (a cartridge bank
    has no IRQ handler) and steps the place. in_use[] now says drive or
    cartridge; one next_byte() serves both in freadline/fgetc.
  - *Moves:* the file HAL went from bank 7 to bank 15 (BANK_FILES);
    the directory listing (DIR/FILES/DIRS) split out to x16/dir.c and
    stays in bank 7 (both didn't fit bank 15); dos_status() is in
    x16/dos.h, one copy per bank. Their string constants are now banked
    too. Bank 15 has 454 bytes free, bank 7 ~580.
  - *Cost:* resident 27 bytes (C stack room 1,826 -> 1,799).
  - *Not done:* FILES/DIR don't list the cartridge's library (needs
    room in bank 7); dir.lg is left out of emu-cart-test for that. An
    NMI while a cartridge bank other than 32 is mapped would crash
    (no vectors there; only for a few cycles at a time).
  - *For the real card:* which card it is decides how LOGO.BIN gets
    written (programmer or its own flasher); the image starts at bank
    32. Untested on hardware so far.
- **Done 2026-12-16: the Step 8 audit** (with Tim's make-every-command-
  fail checks; code, comments and docs; optimisations).
  - *Failure checks:* a script of ~170 bad calls (tmp/audit/fail.lg,
    not kept: every Step 8 primitive with wrong types, ranges, list
    shapes and counts; FILLED/ASK/EACH with errors, THROW and STOP
    inside; LOAD/SAVE/OPENREAD on missing files and folders, too many
    files open, CLOSE/SETREAD of unopened ones; sound) on host and X16:
    the same output on both, every error named the right input, and
    after all of it no file was open and the turtle state was as left.
    STOP (host, SIGINT) inside ASK, EACH, FILLED, FILLAT, PUTSH/GETSH
    and hi-res LINE loops: stops, told turtles back, next line runs.
    Nothing crashed with a wrong bank mapped. Found nothing to fix;
    noted: a THROW caught inside FILLED leaves recording on until the
    prompt (bounded by POLY_MAX; harmless); TONE with a duration or
    frequency <= 0 does nothing (by design).
  - *Resident room 1,799 -> 3,996 bytes of C stack:*
    - src/hal/x16/float.c replaces compiler-rt's int->float and float
      compare helpers (__floatsisf 914 bytes, __floatunsisf 852,
      __lesf2 & co 280, __gesf2 321, __unordsf2 95 -> ~560 in all).
      Same results: tools/test_float.c (run by make test) checks 8 M
      conversions and 12 M compares (NaN, inf, +-0, denormals) against
      the host. Speed: float-heavy benches 4-8% faster, the rest the
      same (all 18 tests/bench within noise).
    - The placeholder arrow sprite (272 bytes + its loop) is
      SELFTEST-only: LOGO.PRG loads the real images before showing any.
  - *Comments/docs fixed:* stale "mode table" wording (hires.c,
    hires.h), mouse/joystick bank (hal.h: 15, not 13), FILL's header
    (patterns in 640x480), an orphaned comment in fill.c, turtle state
    size (16 bytes), per-turtle state lists (turtle.h, UCBLOGO.md: also
    shape), PIXEL ranges in 640x480 (UCBLOGO.md), PORTING (shapes must
    be stored; mouse/joystick without hardware), hal.h's files note
    (cartridge). README's turtle section is now a list (it was one
    paragraph), with SHAPE and GETSH added.
  - *Redundancy:* show_graphics shared within bank 14 (draw.c,
    screen.c). Kept on purpose: the per-bank copies of show_graphics
    (bank 4) and x_ctl (eval.c, unwind.c) - banks can't call each
    other; PUTSH checking all rows before writing any; gfx_plot, used
    only by WRAP's per-pixel wrapped line (drawing it as one gfx_line
    per screen tile would be slower for long moves).
  - *Still open from the float note above:* __mulsf3, __addsf3,
    __divsf3, __fixsfsi (~1.5 KB together) and the 64-bit helpers
    stay; with nearly 4 KB of room now there's no pressure.
- **Done 2026-12-16: the cheap names** `BURIED`, `CLEARTEXT`/`CT`,
  `CURSOR`, `SETCURSOR` (UCBLOGO.md "The text window and BURIED";
  tests/textwin.lg). HAL: con_clear_text, con_cursor, con_set_cursor
  (hal.h); the host keeps the X16's cursor model so tests agree. Found
  on the way: con_resize left the text window's top row as it was in
  FULLSCREEN (fixed). Cost: resident 40 bytes (C stack room 3,956);
  bank 14 +594 (con_* inlined into the primitives; ~700 free), bank 12
  ~160 free. Primitives 293 -> 298.
- *Next:* the pen and graphics names, after 8c/8d (agreed order, item
  3 below): pen modes and size, BG/PALETTE, TOWARDS, ARC.

**8c design: multiple turtles (agreed with Tim, 2026-12-16).** Modelled
on Atari Logo (1983; checked in its Reference Manual, archive.org
"AtariLOGOReferenceManual", pp. 24-47, 102-115, 192-204), because its
hardware-sprite turtles suit games. UCBLogo has none of these names, so
no clashes; list them in UCBLOGO.md as additions.
- *Turtles 1-32* (Atari: 0-3). Turtle n is VERA sprite n (sprite 0 is
  the mouse pointer). Turtle 1 is the one Logo starts with. 32 to begin
  with; bigger games or simulations can write their own helpers.
- *Commands for 8c:* `TELL n` / `TELL [list]` (who later commands go
  to; Atari: the first TELL to a turtle also shows it; `TELL [1 1 1 1]
  FD 10` moves turtle 1 four times), `WHO` (the number or list; inside
  EACH, the turtle whose turn it is), `ASK n [list]` (runs the list
  for those turtles without changing TELL; all turtles do the first
  instruction, then the second...; outputs what the list outputs, e.g.
  `SETH ASK 1 [HEADING]`), `EACH [list]` (each current turtle runs the
  whole list in turn: `EACH [SETH 90 * WHO]`). Per-turtle state:
  position, heading, pen (up/down/colour), shown, shape.
- *Shapes:* Atari `SETSH n` / `SHAPE` (0-15, 0 the turtle; 1-15 blank),
  `PUTSH n [16 numbers]` / `GETSH n` (16 rows of 8 bits), `EDSH n` (an
  editor). Ours: turtles stay 16x16 4bpp; user shapes may be any VERA
  size; accept Atari's 8x16 one-colour lists as a compatible form.
  All turtles share TURTLES.BIN's 36 headings (4.5 KB of VRAM), so 32
  turtles cost no more VRAM than one. A user shape is one image (no
  turning) or a set of turned images; flips can save some.
- *VERA sprites:* 128; width and height each 8/16/32/64; 4bpp (palette
  offset) or 8bpp; 8 bytes of attributes each (VRAM address 32-byte
  aligned, mode, x/y 10 bits, collision mask 4 bits, depth, flips, size,
  palette offset). No rotation. There is a per-scanline sprite pixel
  budget: check the exact figure in the VERA docs before relying on many
  large sprites on one line.
- *Code:* commands, per-turtle state and shapes in C in bank 14 (~6 KB
  free); `EACH` and perhaps the shape editor could be Logo library.
- **Step 9, not 8c (Tim): speed and events.** Atari `SETSP n` / `SPEED`
  (steps per 16/60 s, -200..200, the turtle moves by itself), `WHEN
  cond [list]` / `WHEN cond []`, `COND`, `TOUCHING t1 t2`, `OVER t pen`,
  `POD`/`PODS` (Atari numbers events 0-21: 4 turtles x 3 pens, 6
  turtle pairs, joystick button/move, once a second; demon 0 has
  priority; CS, an error or EDIT clears them). Ours: no number table
  (32 turtles, 256 colours); e.g. `WHEN [TOUCHING 1 2] [...]`,
  `WHEN [OVER 1 red] [...]`. Movement and collision checks in 6502
  assembly in the 60 Hz interrupt (VERA's sprite collisions only say
  which mask groups touched, so narrow them down in software; OVER
  reads the pixels under the turtle). *Drawing trails (Tim's idea):*
  the interrupt only moves the sprite and position (fixed point) and
  sets a flag when the pen is down; the evaluator, between instructions
  (the same check WHEN uses), and WAIT draw the line from the last
  drawn point to the turtle. A straight move at a fixed heading gives
  the same line however many frames it covers; the trail may lag a
  frame or two, and the interrupt never touches VERA's address
  registers for drawing.

**Done 2026-12-16 (see the 8c notes above); kept for the record. To
return to soon (Tim, 2026-12-11): drawing without the turtle.**
Tim asked whether there is a line primitive independent of the turtle
(Bresenham x1 y1 to x2 y2) and whether FILL is independent of it.
- *As built:* the HAL has turtle-free `gfx_line(x0, y0, x1, y1, colour)`
  (Bresenham, clipped; `src/hal/hal.h`, `src/hal/x16/gfx.c` `m0_line`)
  and `gfx_plot`, `gfx_read`, `gfx_span`, `gfx_scan`. Logo has no
  command for them: lines come only from turtle moves
  (`PU SETXY x1 y1 PD SETXY x2 y2`, through `turtle.c` wrapped_line /
  clipped_line, which apply the pen and WRAP/WINDOW/FENCE).
- *FILL:* the algorithm in `src/prims/fill.c` (row-at-a-time flood,
  pending pixels on the evaluator stack) needs only a seed pixel and
  a colour; the command `p_fill` takes both from the turtle (its pixel
  via `turtle_pixel`, the pen colour), as UCBLogo. `FILLED` and `LABEL`
  also use the turtle.
- *Proposed (not yet agreed):* `LINE x1 y1 x2 y2` (optional colour,
  else the pen colour), `SETPIXEL x y colour`, `PIXEL x y` (outputs
  the colour), `FILLAT x y colour` — thin wrappers over the HAL; split
  p_fill into a seed+colour routine the turtle FILL and FILLAT share.
  None of these are in UCBLogo (note in UCBLOGO.md if added).
- *To decide with Tim:* screen pixels (0-319 / 0-239, y down; carries
  straight to 640x480 and suits Step 9 games and tiles) or turtle
  coordinates (origin centre, y up; consistent with SETXY). Possibly
  both (e.g. a mode, or `.`-prefixed pixel versions). Whether they
  obey WRAP/WINDOW/FENCE (suggest: no, just clip).
- *Where:* banks 4 and 13 are nearly full: this goes in the new bank 14
  with 8c, or as an extra checkpoint after it. Tests: host golden tests
  with screen checksums (same Bresenham walk on host and X16), and the
  usual make-every-command-fail error checks.

**Missing UCBLogo names (Tim, 2026-12-14; from docs/usage-notes.txt
"cursor, setcursor, buried").** Compared names only: `src/prims/table.c`
+ `lib/LOGOLIB/` against 6.2.5's `init.c` table + `logolib/`. 167 of
~440 UCBLogo names are absent here; ~45 of those don't count (infix
operators and `TO`, handled by the parser; the object system, only
with `--enable-objects`; wxWidgets-only window/font/picture commands).
About 120 real gaps (~70 features, many are aliases):
- *Text screen:* `SETMARGINS SETTEXTCOLOR SETTC STANDOUT` (CLEARTEXT CT
  CURSOR SETCURSOR done 2026-12-16)
- *Workspace:* (BURIED done 2026-12-16) `BURYALL BURYNAME UNBURYALL UNBURYNAME NAMELIST
  PLLIST PON POPL SAVEL`
- *Debugging:* `TRACE UNTRACE TRACED TRACEDP STEP UNSTEP STEPPED
  STEPPEDP PAUSE CO CONTINUE`
- *Control:* `GOTO TAG RUNRESULT CASE COND .MAYBEOUTPUT ?` (`?1` slot)
- *Pen:* `PENPAINT PPT PENERASE PE PENREVERSE PX PENMODE PEN SETPEN
  PENSIZE SETPENSIZE PENPATTERN SETPENPATTERN`
- *Other graphics:* `ARC TOWARDS BG BACKGROUND SETBG SETBACKGROUND PALETTE
  SETPALETTE SCRUNCH SETSCRUNCH REFRESH NOREFRESH LABELSIZE SETLABELHEIGHT`
- *Files:* `DRIBBLE NODRIBBLE OPENUPDATE READPOS SETREADPOS WRITEPOS
  SETWRITEPOS READRAWLINE ERASEFILE ERF FILEP FILEQ EDITFILE PREFIX
  SETPREFIX`
- *Bits:* `BITAND BITOR BITXOR BITNOT ASHIFT LSHIFT`
- *Parsing/words:* `PARSE RUNPARSE RAWASCII BACKSLASHEDP BACKSLASHEDQ
  VBARREDP VBARRED? QREST`
- *Misc/host:* `TIME RERANDOM ARITY GC HELP SHELL SETEDITOR SETLIBLOC
  SETHELPLOC SETTEMPLOC SETCSLSLOC CSLSLOAD FULLTEXT LINEP .SETSEGMENTSIZE`
- **Lower priority, to discuss with Tim (decided 2026-12-14):** macros
  (`.MACRO .DEFMACRO MACROP MACRO? MACROEXPAND`, backquote) and the
  object system (`ASK TALKTO KINDOF ONEOF HAVE SELF PARENTS SOMETHING
  ...`).
- **Clash with the rest of Step 8:**
  - *Resident room is the shared limit.* Every primitive costs 8 bytes
    of resident table (its name is in bank 14 since 2026-12-16). C stack
    room is 3,032 and the build fails below 1,024: room for the names,
    but the code behind them must go in banks, not resident RAM.
  - *Pen and graphics names belong with 8c/8d:* pen mode, pen size, BG,
    PALETTE, TOWARDS and ARC are per-turtle state (8c) or depend on the
    640x480 4-colour mode (8d). Do them with or after those.
  - *Text screen:* `SETCURSOR`/`CURSOR`/`SETMARGINS` depend on the text
    area's size, which 8d's mode changes; small, decide the coordinate
    range with 8d in mind.
  - *Independent of Step 8 (only room and a code bank):* bury, trace/
    step, bit ops, `TIME`, files, parsing.
  - **Agreed order (Tim, 2026-12-14):** 1. 8c's code bank 14, and free
    resident room (e.g. primitive names out of resident RAM). 2. The
    cheap ones: `BURIED`, `CLEARTEXT`/`CT`, `CURSOR`, `SETCURSOR`.
    3. Pen and graphics names after 8c/8d. Work resumes in a day or two,
    after Tim's usage limit resets.
  - **SORT (2026-12-14):** `examples/sort.lg`, a general merge sort
    (any values, optional before-test; identical to UCBLogo). Tim: move
    it to `lib/LOGOLIB/` after the memory work and the choice of which
    functions to rewrite in assembly.
  - **Joysticks hand-tested (Tim, 2026-12-15): done.** Switch and Xbox
    controllers together (`RUN_FLAGS="-joy1 -joy2"`), and the keyboard
    joystick's keys. x16emu maps by position (SDL A/B/X/Y -> SNES
    B/A/Y/X), so at first A/B and X/Y came out swapped on both. With
    `SDL_GAMECONTROLLER_USE_BUTTON_LABELS=0` the Switch reports its own
    letters; the Xbox has every button in the SNES place, with the
    Xbox letters the other way round (expected; not ours to fix). Written
    up in README, "Running in the emulator".

**Later (Tim, 2026-12-11):** 8a's FILL is solid only (UCBLogo). Look
again at **pattern fills** (an 8x8 tile of colours; also the dithering
the 640x480 4-colour mode needs), **bitmap fills** (needs picture
loading), and **procedural fills** (colour from a Logo expression of
x, y). Game ideas for Step 9 once the game loop exists: an original
area-claiming game with Qix-style mechanics (claiming = flood fill;
patterned fills for claimed areas), and point-and-click adventures in
the SCUMM style (patterned and dithered backgrounds, a parser or verbs,
rooms as property lists). Our own names, art and levels, not copies.

**Plans (Tim, 2026-12-11):** code bank 13 added (BANK_GRAPHICS2, for
Step 8; minimum RAM 240 KB, checked: 232 KB is refused). The real
hardware run waits until December 28 or after. Step 8 next, starting
with 8a FILL and LABEL. After Step 8: discuss the backlog (editor F1
Help / F3 Find / F5 Load, Shift selection, LIBRARY reading folders,
speed: MAP/FILTER in C, faster lines) together with Forth (PLAN §11).

**Fixed 2026-12-11: an unclosed `(` failed silently** (Tim, in
drawtriangles.lg: an open parenthesis on a line with a comment). Two
bugs: (1) an open `(` made the reader continue the instruction onto the
next lines, so a procedure's END and everything after it became part of
it, silently; now an END line inside an unfinished instruction is
UCBLogo's error "END inside multi-line instruction [in name]" (repl.c,
also at top level and while LOADing). (2) At the end of the input an
instruction with only a ( open was passed on, but reader_parse hadn't
set *out (only for a complete one), so the caller got a stale value:
"Internal error: bad token" or nothing; now *out is always the
instruction so far, and the parser reports "')' missing".
`tests/unclosed.lg` matches UCBLogo but for `RUN [print (sum 1 2]`.

**Done 2026-12-11: `MORE`** (Tim's idea): `more print primitives` pages
everything the rest of that line prints. Pager in `hal/con.c` (shared,
so host and X16 print the same and tests/more.lg runs on both): rows of
40, 29 a page, `-- more --` then Space (page), Return (line), STOP/Esc/q
(drop the rest, stop the program via hal_stop_key). On the text screen;
off at the next prompt or error; files and the editor aren't paged.
- Low RAM: the test build had fallen under its 256-byte margin; its
  end-of-run reports (main.c) moved to bank 9 behind `test_reports`
  (test build 1,266 -> 1,692 bytes of room). C stack room 1,616.
- *Needs Tim at the keyboard:* `more print primitives`, Space, Return,
  STOP.

**For the next audit (Tim, 2026-12-11):** make every command fail in
several ways and check it recovers, especially the ones that go
through the HAL (files, streams, LOAD/SAVE, DIR/FILES, EDIT, sound,
the editor screen): bad inputs, missing files and folders, full disk or
too many files open, errors in the middle of the work (inside SAVE's
printing, a library file's TO, a folder listing), STOP pressed during
it. On the X16 in particular: an error with the wrong bank mapped
crashes there and nowhere else (SAVE's handler, found 2026-12-11).
After each: the next command works, files are closed, output is on the
screen, the current folder is unchanged.

**Done 2026-12-11: LOAD and SAVE list the procedures** (Tim): `x defined`
/ `x saved` for each, unless `(LOAD "f "quiet)` / `(SAVE "f "quiet)`
(table.c `quiet_arg`; LOAD.LG checks its input itself for a clean
message). EDIT stays silent.
- **Found:** SAVE's error handler (since 7b) passed errors on with a
  plain longjmp, leaving bank 12 mapped for the REPL (bank 7): any error
  while saving crashed the X16 into garbage code. Shown by the new
  `(save "f [loud])` test. Fixed with `err_rejump` (error.c, resident:
  maps the outer handler's bank first), also used by the file reader;
  bank.h rule 6.
- **Code banks are nearly full:** 12 has ~210 bytes free, 7 ~430, 1
  ~80, 6 ~680. Before adding more workspace or file commands, split
  listing.c (contents, sorting, ERASE, FILES/DIRS/DIR to another bank,
  with wrappers for printout's use of contents) or add code bank 13
  (minimum RAM 240 KB).

**Done 2026-12-11: `DIR FILES DIRS`** (Tim). HAL `hal_dir_open/next/close`:
X16 reads CMDR-DOS's listing (`$:pattern=D`, the BASIC-program format
of DOS"$; logical file 11, bank 7). A folder is listed by `CD:path`
first and `CD:..` per part after: x16emu's host filesystem ignores
paths in the listing command (`$//path/:` and `$:path/` both gave
nothing). If an error stopped a listing halfway (out of space), Logo
would stay in that folder. Host: opendir + fnmatch with case folded. Sorted in Logo (listing.c), so the order is the same
everywhere. `tests/dir.lg` lists only LOGOLIB/ (the top folder holds
what other tests wrote). Bank 7 filled up, so streams.c moved to bank 10
(it only calls resident code). Bank 12 now has 159 bytes free.
*Needs a real SD card:* `dir`, `(dir "*.lg)` and a folder listing.

**Done 2026-12-11: `LIBRARY`** (Tim chose an index file over reading the
folder at run time): `lib/LOGOLIB/INDEX.TXT`, made by
`tools/make_lib_index.py` from each file's name and first comment line
(helpers LIB.* left out), rebuilt by make when a library file changes
and committed; `LIBRARY.LG` reads the names with READWORD and puts the
reader back. The usage lines are there for a later HELP / F1.
`tests/libindex.lg`. Later, if users add their own library files:
read the folder instead (needs directory reading in the HAL).

**Step 5 is complete (2026-12-09).** Next, in order:
1. Step 7 (PLAN §8): editor, SAVE/LOAD, workspace primitives, file
   streams, friendly errors. Code bank 11 (sound) has 5.7 KB free.
2. On hold (Tim, 2026-12-09): the next speed step (evaluator inner loop
   in assembly, est. 1.5-2x; C MAP/FILTER/FIND/REDUCE ~2x for those;
   Forth as a separate language project).

**How to work (set up 2026-12-08):**
- Reference interpreter: UCBLogo 6.2.5 at `~/opt/ucblogo/bin/ucblogo`
  ([UCBLOGO.md](UCBLOGO.md)). Probe behaviour with small .lg files
  before deciding; don't trust memory or the manual alone.
- `make emu-logo-test` prints each test's C-stack and 6502-stack peaks;
  anything that nests must be checked there (the host can't show it).
- The build fails if C stack room drops under 1 KB (now 1,199 bytes).

## Open checks (need a person at the emulator / real X16)

- [ ] The editor at the keyboard (`make run`): `edit "anything`, typing,
      arrows, Home/End, PgUp/PgDn, Backspace/Del, F2 saves, F10/Esc/STOP
      quit, F1 shows its message, which goes after 3 seconds (also a
      mistake's message after F2); the turtle picture and console text
      come back after.
- [x] History at the prompt; the editor's function keys and message
      timeout. Confirmed by Tim 2026-12-11.
- [ ] Editor cut/copy/paste (`make run`): F4 a line, F4 again for the
      next, move, F8; F6 twice and F8.
- [x] Home/End at the prompt and in the editor, Ctrl+A/Ctrl+E, Delete
      at the prompt. Confirmed by Tim 2026-12-11, once his Karabiner
      Home/End rule left x16emu out (docs/external/).

- [x] FM by ear (`make run`): `play [t120 o4 l8 c d e f g2]`,
      `instrument 64 play [o5 l4 a]`, and the STOP key during a long
      `play [t60 l1 c d e f]`. Confirmed by Tim 2026-12-11.

- [x] Line editor at the prompt (`make run`): keyboard confirmed working
      2026-12-08 (after the REPL moved to bank 7).
- [ ] Turtle sprite colours (emulator GIF screenshots quantise colours;
      shapes in them are exact).
- [ ] Is the 16×16 rainbow turtle readable, or use a simpler shape?
- [ ] LOGO.PRG + LOGO.BNK on real hardware (SD card), 512 KB and 2 MB.
- [x] Keys at the keyboard (`make run`): `repeat 5 [show ascii readchar]`
      shows each key at once without Return (arrows 145 17 157 29);
      `forever [if keyp [show readchar]]` shows keys as typed. Confirmed
      by Tim 2026-12-09.
- [x] STOP key (`make run`): `forever [make "x 1]`, then Ctrl+C (or
      Pause/Break) prints `Stopping...` and returns to the prompt.
      Confirmed by Tim 2026-12-09.
- [x] `MORE` at the keyboard: `more print primitives`, Space, Return,
      STOP. Confirmed by Tim 2026-12-11.
- [ ] `DIR`, `FILES`, `DIRS` on a real SD card, with a pattern and a
      folder: does CMDR-DOS on the card list as x16emu's host folder does?
- [ ] Six files open at once on a real SD card (after Step 7, with the
      editor): `repeat 6 [openwrite word "f repcount]`, write to each,
      read them back; does CMDR-DOS hold them all?
- [ ] Library autoload from a real SD card: does `LOGOLIB/NAME.LG` open
      (tested with x16emu's host filesystem only), and how long does a
      load take (instant in the emulator)?

## Step 5 — words, lists, arrays, property lists, Logo library

Already built: `FIRST BUTFIRST/BF LAST BUTLAST/BL FPUT LPUT LIST SENTENCE/SE
WORD COUNT ITEM EMPTYP WORDP LISTP NUMBERP EQUALP` (and `?` forms), `MAKE
THING LOCAL NAMEP RUN IF IFELSE REPEAT REPCOUNT STOP OUTPUT`, arithmetic.

Code-size note (2026-12-09): bank 1 (reader/parser) 6.5 KB, bank 2
(arithmetic) 6.0, bank 3 (data/logic/misc/plists) 7.6, bank 4 (turtle)
6.4, bank 6 (arrays, printer) 6.2, bank 7 (REPL, number text) 5.5,
bank 8 (loops, templates) 4.8. LOGO.PRG 31.1 KB; C stack room 4.5 KB.

Checkpoints (commit, push, tick here and in PLAN at each):

- [x] **5a More word and list primitives** (bank 3, `src/prims/words.c`):
      `MEMBERP/MEMBER? MEMBER SUBSTRINGP/SUBSTRING? BEFOREP/BEFORE? ASCII
      CHAR UPPERCASE LOWERCASE REVERSE GENSYM QUOTED ARRAYP/ARRAY?
      FIRSTS BUTFIRSTS/BFS` (UCBLogo behaviour with case ignored;
      `ARRAYP` is FALSE until 5b). Test `tests/words2.lg` (edge cases,
      errors, GC loop); host and x16emu pass.
      *Done* 2026-12-08. Bank 3 grew 4.2 → 6.3 KB (1.8 KB left), so 5b
      goes in a new code bank 6. The bank-3 files now share two 256-byte
      text buffers (`txt_a`, `txt_b`), saving 512 bytes of low RAM.
      `REMOVE` moves to the library (5d).
- [x] **5b Arrays** (new code bank 6, `src/prims/array.c`): `ARRAY
      (ARRAY n origin) MDARRAY LISTTOARRAY ARRAYTOLIST ARRAYP ITEM SETITEM
      .SETITEM MDITEM MDSETITEM .EQ .SETFIRST .SETBF`; `{a b c}` and
      `{a b}@0` literals in the reader; printer shows `{...}@origin`;
      `EQUALP` compares arrays by identity; `FIRST` of an array is its
      origin; `COUNT` works on arrays. Test `tests/arrays.lg`.
      *Done* 2026-12-08. Storage: header `T_ARRAY` over a 3-way tree of
      `T_AVEC` nodes (3 handles each), walked with base-3 digits taken by
      subtraction (no division); missing subtrees read as `[]`, so a new
      array is one node. O(log n) access, ~4 bytes per member when full
      (a list costs 8). Max length 16383. Benchmarks (real speed): 500
      `SETITEM` + 500 `ITEM` 1.98 s (`bench/array.lg`); the same on a
      list 3.65 s (`bench/listitem.lg`). Bank 6 is 4.9 KB; bank 1 7.9 KB
      (287 bytes left, after the reader's `{}`); low RAM: soft stack now
      starts ~2 KB above the end of BSS. LOGO.BNK packs code banks 1-4,
      data bank 5, code bank 6 (`.bank5` dropped from the linker overlay:
      an empty overlay section broke `.bank6`'s load address).
- [x] **5c Property lists** (bank 3, `src/prims/plist.c`): `PPROP GPROP
      REMPROP PLIST PLISTP/PLIST? PLISTS`. Stored in the `T_BIND` c field
      as `[prop value ...]`; names fold case, numbers name the word they
      spell, property names compare as `EQUALP`; new properties go at the
      front and `PLIST` outputs the list itself (UCBLogo). `PLISTS`
      outputs `[[] [] [names]]`. Test `tests/plists.lg` (incl. GC).
      *Done* 2026-12-08. Bank 3 now 7.5 KB (700 bytes left): new
      primitives go to bank 6 (3.2 KB free) or the reserved bank 8.
      Later (Step 7 workspace): `ERPL ERPLS`, and `PLISTS` must skip
      buried (library) names.
- [x] **5d Logo library**, in three commits (plus loops):
  - [x] **5d-1 `APPLY`/`INVOKE` and templates** (2026-12-08). Word
        templates name a procedure; `[? * 2]`/`[?1 + ?2]` explicit slots;
        `[[x y] :x + :y]` lambda; `[[x] [line] [line]]` procedure text.
        A list template becomes an anonymous `T_PROC` (flags `PF_RUN`:
        body runs like `RUN` so its last value is the output; `PF_SLOTS`:
        inputs `?1..?n` and `?`), cached by (template, #inputs) in bank 6
        (`src/prims/template.c`, cache marked by the GC). The parser reads
        a bare `?`, `?N` or `#` that isn't a procedure as a variable.
        Tail calls through `APPLY`/`INVOKE` reuse the frame. Up to 31
        inputs. Test `tests/templates.lg`. Speed: existing benchmarks
        unchanged; `bench/apply.lg` (200 `INVOKE [? * ?]`) 1.12 s vs
        1.04 s calling a procedure directly (`bench/applycall.lg`).
        *Differences from UCBLogo:* `STOP`/`OUTPUT` inside any template
        leave the template, not the procedure that called `APPLY`;
        no `(? n)` form or `?REST`. Revisit with the literature suite.
        *Low RAM:* `apply()` loops on what `control()` returns so
        `user_call` keeps one call site (two call sites stopped LTO
        inlining it: +1 KB resident and a call per procedure call).
        `tools/check_banks.py` now reports C stack room (1,615 bytes)
        and fails below 1 KB.
  - [x] **5d-2 Loading library files** (2026-12-09): autoload of
        `LOGOLIB/X.LG`, buried library procedures (see "Resume here").
  - [x] **Loops as C primitives** (2026-12-09): `FOR FOREACH WHILE UNTIL
        DO.WHILE DO.UNTIL`, see "Resume here".
  - [x] **5d-3 The library** (2026-12-09), see "Resume here".
- [x] **5e Wrap-up** (2026-12-09): README status and command
      reference (checked against the primitive table), PLAN Step 5 entry
      with the benchmark table and size report.

Design decisions (2026-12-05):
1. Arrays: **chunked nodes** first. Revisit if the literature test suite
   (below) shows array-heavy programs are too slow.
2. Property lists: in the word's binding node (`T_BIND` c field, already
   reserved for this) — no cost to programs that don't use them.
3. Library loading, three layers:
   - a small **core** loaded at start-up (`MAP FILTER REDUCE FOREACH FOR
     WHILE UNTIL`, and anything the core itself needs);
   - **autoload**: on "I don't know how to X", look for `LOGOLIB/X.LG`
     on the SD card, load it and retry (UCBLogo's scheme) — the rest of
     the library costs nothing until used;
   - programs can `LOAD` library files they need explicitly (Step 7
     `LOAD`; a program file may start with `load "lib/turtles`).
   Library procedures are buried (hidden from listings and `ERALL`).

## Fixed: recursion on the 6502 stack (2026-12-08/09)

Recursive C pushes a return address and saved zero-page registers on the
256-byte 6502 hardware stack (the parser: 11-16 bytes per nesting level),
so `EQUALP` on 40-deep lists and ~16 nested brackets crashed the X16
(host builds were fine). `EQUALP`, `SETITEM`'s loop check, the parser,
reader and printer now keep pending work on the evaluator stack.
`tests/cstack.lg` checks deep cases; emulator runs report and limit both
stacks. Still recursive but bounded: `MDARRAY` (20 dimensions, 174 bytes
measured), `intern` (2 levels). Write new code without recursion.

## Differences from UCBLogo (found 2026-12-08, `make ucb-compare`)

Reference: UCBLogo 6.2.5, see [UCBLOGO.md](UCBLOGO.md). To decide:

- ~~STOP/OUTPUT in templates and loops~~ *decided and done 2026-12-08*,
  see UCBLOGO.md "Decisions": templates match UCBLogo; `STOP` in
  `REPEAT` ends the procedure (deliberate); loops become C primitives.
  Also fixed a tail-call bug (an unused value leaked out as the output).
  Recursion through a `?`/lambda template in tail position no longer
  reuses the frame (templates always get their own frame).
- ~~Bugs on our side~~ *fixed 2026-12-08:* `PLIST` outputs a copy;
  arrays print without `@origin`; evaluating `{...}` makes a new array
  each time (an array inside a quoted list is shared data); `MDITEM []`
  outputs the array.
- **Printing depth:** ours prints `...` below 100 levels (UCBLogo: no
  limit); UCBLogo shortens deep values inside error messages.
- ~~**Error messages**~~ *done in 7e (2026-12-11):* operators named as
  written, the line under `in proc`, `||` for the empty word. Left:
  UCBLogo's "I don't know how  to" (two spaces, a typo we don't copy).
- **A `TO` line with bad inputs:** UCBLogo reports it at once and runs the
  body lines as instructions; ours reads the whole definition first and
  then reports the error (safer at the keyboard).
- **`(? 2)` / `(?REST 2)` forms** are not supported (`?2` works; `?REST`
  is the rest of the first data input).
- **Named-slot formals:** UCBLogo doesn't accept `[[:x] ...]`; ours
  strips the colon.
- **Deliberate:** arrays have at most 59049 members (UCBLogo: memory
  only); numbers are 32-bit floats (6 significant digits, UCBLogo
  has 15) and integers above 2^31 become floats; `RECYCLE` and `ABS` are
  extras; `NODES` outputs the free node count (UCBLogo: a list); `CHAR`
  rejects codes above 255; `.SETBF` requires a list; `.EQ 3 3` is TRUE
  (small integers live in the handle; UCBLogo boxes every number).

## Compatibility suite from the literature (after Step 5, ongoing)

Run programs from 60 years of Logo books and papers to find gaps:
Papert *Mindstorms*, Abelson & diSessa *Turtle Geometry*, Harvey
*Computer Science Logo Style* (vols 1–3), Logo manuals (MIT, Terrapin,
LCSI, UCBLogo), magazine listings. Collect them under `tests/literature/`
with expected output (text, and screen checksums for drawings), noting
source and dialect; record each gap as a NEXT.md item. Check licences
before committing listings (PLAN §10): cite and summarise, or keep
long copyrighted listings out of the repository.

## Backlog (not scheduled; pick when useful)

- **TOWARDS [x y]** (UCBLogo: the heading from the turtle to a point)
  is missing; found writing examples/check/duel.lg (2026-12-16), which
  uses 90 - (ARCTAN dx dy) instead. Small, standard: add it.

Speed (keep the 20% bar for risky changes, tests first):
- `MAP`/`FILTER` in C (like FOREACH): ~2x faster than the Logo library.
- `FOR` overhead ~0.85 ms per round (general number maths in loop_step):
  a small-integer fast path; `WHILE` re-evaluates its condition list.
- Faster lines: VERA FX line helper, or assembly Bresenham with VERA
  auto-increment (~390 → <60 cycles/pixel).
- Turtle maths: avoid 32-bit multiplies in `fix16_mul` for ±1/0 sines;
  cache sin/cos of the current heading.
- Evaluator inner loop in assembly (biggest remaining win; large job).
- Branch `stack-window` (low-RAM stack window): revisit only together
  with the assembly evaluator.

Features already planned elsewhere: Step 6 sound (PSG `TONE`, FM `PLAY`,
background queue), Step 7 editor/`SAVE`/`LOAD`, Step 8 extras (`FILL`,
`LABEL`, 640×480 4-colour mode with dithering, multiple turtles,
mouse/joystick, ROM cartridge), Step 9 games (sprite motion, `WHEN`
events, tiles), §11 Forth.

Compatibility:
- **Compare error messages across the language (Tim, 2026-12-15).** 7e
  matched the wording; this is about *which* error is reported first.
  Found by chance: `print :my-var` (Tim trying a dashed name from
  *Symbolic Computing*, maybe pseudocode) gives UCBLogo "my has no
  value" but ours "I don't know how to var": both read `:my - var`, but
  we check the procedure name before evaluating the variable. Sweep the
  primitives and common mistakes with `make ucb-compare`, list the
  differences, and decide which to match.

Housekeeping:
- `.elf` side files read back as zeros on the exFAT volume; the build
  keeps a `cp` copy (`LOGO.elf`). Re-test if macOS's exFAT driver
  changes.
- Low RAM: C stack room 1,199 bytes; measured peak use 951 (tests incl.
  `cstack.lg`). The emulator tests report both stacks' high-water marks.
- ~~Bank 1 full~~ *Done 2026-12-08:* the REPL (`repl.c`) moved to code
  bank 7 (2.1 KB), reaching `reader_parse`/`proc_define` in bank 1
  through resident wrappers; bank 1 now 5.9 KB (2.2 KB free). Code
  banks 1-8 reserved (stack from bank 9, heap from 17); minimum RAM
  200 KB, full heap still from 512 KB.
