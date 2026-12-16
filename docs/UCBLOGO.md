# UCBLogo as the reference interpreter

X16 Logo follows the Berkeley Logo (UCBLogo) dialect. A local UCBLogo is
used to check behaviour: `tools/ucb_compare.sh` runs test files through
both interpreters and shows where they differ. UCBLogo is GPL-3; it is
run as a reference only and none of its code is copied into this project
(PLAN §10). Reading its source to understand a
behaviour is fine.

## Build (macOS, terminal only)

Source: <https://github.com/jrincayc/ucblogo-code>, tag `version_6.2.5`
(commit a021543). No graphics, no wxWidgets, no docs. `configure` needs
the autoconf-archive macros (`AX_CFLAGS_WARN_ALL`, `AX_CHECK_COMPILE_FLAG`)
as well as autoconf and automake:

    brew install autoconf automake autoconf-archive
    git clone https://github.com/jrincayc/ucblogo-code.git ~/opt/src/ucblogo
    cd ~/opt/src/ucblogo && git checkout version_6.2.5
    autoreconf --install
    ./configure --prefix=$HOME/opt/ucblogo --disable-wx --disable-x11 --disable-docs
    make && make install

Its own unit tests (`load "UnitTests.lg` then `RunAll` in `tests/`): 57
pass; the 29 object-system tests fail because it was built without
`--enable-objects`.

Set `UCBLOGO := $(HOME)/opt/ucblogo/bin/ucblogo` in `config.local.mk`,
or pass `UCBLOGO=...` to the tool:

    make host
    UCBLOGO=~/opt/ucblogo/bin/ucblogo tools/ucb_compare.sh build/host/logo [tests/x.lg ...]

Without file names it compares every test that doesn't draw (the
graphics-free build crashes on turtle commands). `evalstack.lg` times out
in UCBLogo (it recurses until X16 Logo's stack overflows).

## Findings (2026-12-08)

`STOP` / `OUTPUT` in 6.2.5, measured with probe programs:

| Where | UCBLogo 6.2.5 |
|---|---|
| `STOP` in `RUN`, `IF` | ends the procedure |
| `STOP` in `REPEAT` (not last instruction) | ends this round only, like *continue* (the manual says it ends the procedure; the code has done this since the 2007 import) |
| `OUTPUT` in `REPEAT` | outputs from the procedure |
| `STOP` in any template (`APPLY`, `FOREACH`) | ends that template call only |
| `OUTPUT` in a `?` or lambda template, `APPLY` used as a command | outputs from the procedure that called `APPLY` |
| `OUTPUT` in a `?` or lambda template whose value is needed | error: `apply didn't output to print` |
| `OUTPUT` in a procedure-text template | the template's output |
| `FOREACH` | a `.MACRO` (the manual calls it a library procedure) |

### Decisions (2026-12-08)

1. **Templates match UCBLogo:** `OUTPUT` in a `?` or lambda template
   outputs from the procedure that ran `APPLY`; if `APPLY`'s value was
   wanted, the template ends without a value (`apply didn't output to
   ...`). `STOP` ends the template only. Procedure-text templates are
   their own procedure.
2. **`STOP` inside `REPEAT` ends the procedure**, as UCBLogo's manual,
   LCSI/Terrapin/MIT Logo and the classic books have it; a deliberate
   departure from 6.2.5's "skip to the next round".
3. **`FOR FOREACH WHILE UNTIL DO.WHILE DO.UNTIL` are C primitives** with
   UCBLogo's behaviour (`STOP` in `FOREACH`'s template skips to the next
   item, `OUTPUT` outputs from the procedure), for speed. Done
   2026-12-09; `tests/loops.lg` matches 6.2.5 except error wording.

Also found and fixed: a procedure whose last instruction called an
operation without using its value (`to a1  b1  end`, `b1` outputs 3)
output that value, because the tail call reused the frame. UCBLogo (and
now X16 Logo) reports `You don't say what to do with 3  in a1`.

### CATCH, THROW, ERROR (2026-12-09)

Probed in 6.2.5 and matched (`tests/catch.lg`):

- Tags compare case-insensitively; numbers work as tags; `(THROW tag
  value)` gives `CATCH` its output, plain `THROW` none.
- `CATCH` used as a command runs its list as statements (a value left
  over is an error inside it); used as an operation, the list's value is
  `CATCH`'s output.
- `OUTPUT` inside `CATCH` outputs from the procedure; if the `CATCH`'s
  own value is wanted, it ends without one (`catch didn't output to
  ...`), as for templates.
- `CATCH "ERROR` catches errors, including parse errors in its list, and
  doesn't output; `ERROR` then outputs `[code message procedure line]`
  once (message a single word), else `[]`. An uncaught error clears it.
- `THROW "ERROR` is error 21 (`Throw "Error`); `(THROW "ERROR msg)` is
  error 35 with msg as the message, located where the throwing procedure
  was called. `THROW "TOPLEVEL` goes back to the prompt silently,
  `THROW "SYSTEM` leaves Logo.
- A `THROW` with no matching `CATCH` reports `Can't find catch tag for
  x` with no location, and `CATCH "ERROR` doesn't catch it.
- Error codes are UCBLogo's (manual, `ERROR`): 2 stack overflow, 4 / 7
  bad input (4 for dividing by zero and `ITEM` past the end), 5 didn't
  output, 6 not enough inputs, 8 too many, 9 / 30 you don't say, 11 no
  value, 13 don't know how, 22 is a primitive, 31 STOP/OUTPUT outside
  a procedure, ...

Differences (deliberate or accepted):

- `STOP` inside `CATCH` ends the procedure (6.2.5 ends just the
  `CATCH`), as decided for `REPEAT`.
- `ERROR`'s 4th member (the instruction line) is always `[]`: X16 Logo
  doesn't keep the source text of running instructions. Likewise error
  messages don't echo the line.
- A procedure called as the last instruction of another (a tail call)
  reuses its caller's frame, so `(THROW "ERROR msg)` there can't name
  the caller.
- Errors from infix operators name the primitive (`quotient doesn't
  like 0`, UCBLogo `/ doesn't like 0`).

### FOREVER, TEST, IFTRUE, IFFALSE (2026-12-09)

Matched (`tests/forever.lg`): `FOREVER` sets `REPCOUNT`; `OUTPUT`
inside it outputs from the procedure; `TEST` is local to the procedure
that runs it and seen by the procedures it calls (a `TEST` at top level
stays in force); `IFTRUE`/`IFT` and `IFFALSE`/`IFF` can output, and
without a `TEST` give error 25 `iftrue without TEST`.
Difference (deliberate): `STOP` inside `FOREVER` ends the procedure, as
for `REPEAT` (6.2.5 leaves just the loop).

### The STOP key (2026-12-09)

UCBLogo 6.2.5 (SIGINT) reports error 16 `Stopping...`, and `CATCH
"ERROR` catches it. X16 Logo gives the same error but doesn't let
`CATCH "ERROR` catch it, following UCBLogo's manual (the interrupt key
acts like `THROW "TOPLEVEL`): otherwise `forever [catch "error
[step]]` could never be stopped.

### Maths (2026-12-09)

`SIN COS ARCTAN RADSIN RADCOS RADARCTAN EXP LN LOG10 POWER FORM` follow
UCBLogo (`tests/maths.lg`, compared to 4 decimal places: X16 Logo's
floats are single precision, about 7 digits, UCBLogo's double).
`(ARCTAN x y)` is the angle of the point (x, y), -180 to 180. `FORM`
rounds exact halves to even, as UCBLogo (printf) does. Differences:
- `LN 0`, `LN -1`, `LOG10 0`, `EXP 1000`, `POWER -8 1/3` are errors
  (code 4, "... doesn't like ..."); UCBLogo outputs inf or nan words,
  which only fail later ("You don't say what to do with -inf").
- `SIN 180` and `COS 90` are exactly 0 (UCBLogo: 0 too, after its own
  reduction; `RADSIN 3.14159265` is tiny but not 0 in both).
- `FORM`'s precision is 0 to 9 and width up to 60; a negative precision
  (UCBLogo: the width is a printf format) is an error.

### Sound (2026-12-10)

UCBLogo's only sound primitive is `TONE pitch duration`, undocumented;
its source (`ltone`, graphics.c) truncates both inputs and does nothing
if the pitch is 0 or less, and its Mac version counts the duration in
60ths of a second (CSLS `crypto` uses `tone 440 15`). X16 Logo's `TONE`
does the same and waits until the note ends; a duration of 0 or less
does nothing, and pitches above 24,411 Hz (the PSG's limit) play at
24,411. `WAIT` matches UCBLogo (60ths; `wait 1.5` and `wait -1` are
errors) and can be stopped with the STOP key.

Ours only (UCBLogo has nothing like them): `BGTONE QUIET SOUNDP/SOUND?`
(a background queue on the PSG) and `PLAY INSTRUMENT` (the YM2151
through the X16 ROM, in X16 BASIC's `FMPLAY` notation). The tests
(`sound.lg`, `bgsound.lg`, `fm.lg`) therefore can't be compared with
UCBLogo beyond `TONE`'s error messages.

### Workspace (2026-12-11)

`PO POALL POPS PONS POPLS POT POTS TEXT DEFINE COPYDEF ERASE ERALL
ERPS ERNS ERPLS ERN ERPL PROCEDURES NAMES PLISTS CONTENTS PROCEDUREP
PRIMITIVEP DEFINEDP` follow UCBLogo (`tests/workspace.lg`): lists
sorted by name, buried (library) procedures left out, `PO` printing
procedures as typed (comments, `~` line breaks) and variables and
properties as `Make "v 3` / `Pprop "pl "k 7`, a procedure made by
`DEFINE` or `COPYDEF` rebuilt from its tokens with the new name.
Differences:
- `TEXT` shows `(list ...)` as `( list ... )`: our reader splits
  parentheses into words when it reads a line (UCBLogo keeps `(list`
  until the line is run). `PO` shows the text as typed.
- A default input count equal to the number of required inputs
  (`to f :a [:b 2] 1`) isn't kept: `TEXT` and a rebuilt title leave it
  out (same meaning).
- `ERASE` of a program's own version of a primitive that UCBLogo keeps
  in its library (`ABS`, `FOR`, ... see listing.c) brings our primitive
  back; UCBLogo then says "I don't know how to abs".
- `PRIMITIVES` lists 260 names (UCBLogo 6.2.5: 333; it has more
  primitives, and counts some that are library procedures here, such as
  `MAP` and `EDIT`). Both include the operators (`+ - * / = < > <= >=
  <>`), and `PRIMITIVEP "+` is TRUE.
- No `FULLTEXT`.
- `SAVE` writes the same file as UCBLogo (checked byte for byte).
  `LOAD` is a library procedure (`lib/LOGOLIB/LOAD.LG`) over the
  primitive `.LOAD`, which defines a file's procedures as it reads and
  hands back its other instructions, run once the file is closed (so
  loading never runs Logo code while reading). So a file's procedures
  are all defined before any of its instructions run (UCBLogo: in file
  order), and errors say `in load` ("I can't open file x.lg  in load").
- `LOAD` says `x defined` for each procedure and `SAVE` says `x saved`
  (Tim, 2026-12-11; UCBLogo says nothing); `(LOAD "f "quiet)` and
  `(SAVE "f "quiet)` say nothing, as UCBLogo.

### Error messages (2026-12-11)

As UCBLogo (`tests/errmsgs.lg`): a primitive written as an operator is
named that way (`/ doesn't like 0 as input`), the empty word shows as
`||`, an error inside a procedure prints the line it happened on under
the message (`[print :x / 0]`) and `ERROR` outputs that line as its
fourth item, and "I don't know how to x" found while preparing a body
says `in` which procedure. Differences: UCBLogo's "I don't know how  to"
has two spaces (we print one); an instruction split over lines with
`~` shows as one line (UCBLogo shows the first physical line); a
call left without an input at the end of a line is "not enough inputs
to sum" (UCBLogo reads further and complains about the `+`).

### EDIT (2026-12-11)

`EDIT ED EDALL EDPS EDNS EDPLS EDN EDPL` work as UCBLogo's: the text is
what `PO` prints (a new procedure starts as `to name` / `end`), and on
leaving it is read back as by `LOAD`. UCBLogo hands the text to an
external editor; ours is built in (80x60, F2 saves; F10, Esc or STOP
quit without saving; F1 F3 F5 F7 reserved for help, find, load,
format). A
mistake found reading the text back (an unclosed `[`) puts you back in
the editor with the message on its status line. `(EDIT)` with no input
edits the same names again (UCBLogo: the same text). Errors say `in
edit` (the commands are library procedures, as `LOAD`). The text has
to fit in 32 KB (and the clipboard, F4/F6/F8 whole lines, in 8 KB),
and EDIT can't run deep inside a recursion (it borrows the top 5 banks
of the evaluator stack): "Not enough room to edit here".

### Unclosed brackets (2026-12-11)

As UCBLogo (`tests/unclosed.lg`): an `END` line that an unfinished
instruction (an open `(`, `[` or `{`) would swallow is an error, "END
inside multi-line instruction" (with "in name" inside a TO), not part of
the instruction; at the end of the input an open `(` is "')' missing".
Difference: `RUN [print (sum 1 2]` says "')' missing" and goes on
(UCBLogo prints an empty line and stops reading).

### File streams (2026-12-11)

`OPENREAD OPENWRITE OPENAPPEND CLOSE CLOSEALL SETREAD SETWRITE READER
WRITER ALLOPEN EOFP` follow UCBLogo (`tests/streams.lg`): files named by
the word they were opened with, `ALLOPEN` newest first, `READLIST` at
the end of a file outputs the empty word and `READWORD READCHAR
READCHARS` output `[]`, prompts read from the keyboard whatever
`SETREAD` says, error messages go to the screen and `SETWRITE` stays
set after them. Differences:
- `EOFP` reading the keyboard is always false (UCBLogo: whether its
  standard input has ended).
- `SETREAD [a]` (a list other than `[]`) says "setread doesn't like [a]
  as input"; UCBLogo says "File a not open". Both reject lists in
  `OPENREAD`/`OPENWRITE`. Names may hold spaces (`"|my file.txt|`).
- At most 6 files open at once, counting `LOAD`/`SAVE` and the library
  loader (X16 logical files 4-9; our choice, not a KERNAL limit). No `OPENUPDATE`, `DRIBBLE`,
  `ERASEFILE`.

### FILL and LABEL (2026-12-11)

Not compared with UCBLogo (its graphics-free build has no screen); from
the UCBLogo manual. `FILL` fills the pen colour into the turtle's pixel
and every pixel of the same colour joined to it across or up and down
(not diagonally), so a line of any other colour bounds it. Ours does
nothing if the turtle is off the screen or the pixel already has the pen
colour. `LABEL text` writes the text as `PRINT` shows it (a list without
its outer brackets), across the screen whatever the heading, with its
bottom left corner at the turtle, in the pen colour on a transparent
background; the turtle doesn't move. The font is the X16's own 8x8 ISO
font (letters and Latin-1 from 160 up; other characters are blank), so
8 pixels per character; text off the screen is clipped.

### FILLED (2026-12-11)

As UCBLogo's manual and source (graphics.c `lfilled`): the points are
the turtle's start and every place it moves to, pen up or down; the
polygon is filled even-odd (wxWidgets' default, so a five-pointed
star's middle stays empty), then outlined in the pen colour. Ours is a
library procedure (lib/LOGOLIB/FILLED.LG) around the primitives
`.POLYSTART` and `.POLYEND`, so:
- a STOP or OUTPUT in the instructions ends FILLED (in UCBLogo, the
  procedure that called FILLED) and nothing is filled;
- an error in the instructions says "in filled" and shows FILLED's RUN
  line, as errors inside UCBLogo's library procedures do (`MAP` says
  "in map1");
- FILLED inside FILLED is "FILLED can't be used inside FILLED"
  (UCBLogo: "Couldn't initialize graphics");
- the colour is 0-255 (UCBLogo also takes an RGB list);
- at most 1000 moves ("Too many turtle moves for FILLED").
In WRAP mode the points are before wrapping, so a shape that crosses an
edge is one shape, clipped.

### The mouse (2026-12-11)

`MOUSEPOS CLICKPOS BUTTONP BUTTON? BUTTON` as UCBLogo's help: turtle
coordinates; BUTTON outputs the button of the last press since the last
BUTTON (1 left, 2 right, 3 middle) or 0. Ours: the whole screen is the
graphics window (UCBLogo keeps the last position inside its window);
the pointer only appears once a mouse primitive is used; before any
press, CLICKPOS is where the pointer started. Not yet: `BUTTONACT`
(Step 9's event handlers).

### Joysticks (2026-12-11)

Ours; UCBLogo has none. `JOYSTICK n` (0-4) outputs the buttons held as
a list in the order `[up down left right a b x y l r select start]`
(empty if none, or nothing connected); `JOYSTICKP n` / `JOYSTICK? n`
whether one is connected. 0 is the X16 KERNAL's keyboard joystick
(arrows; X or left Ctrl A; Z or left Alt B; S X; A Y; D L; C R; Return
Start; left Shift Select), which counts as connected once a key is
used; 1-4 are the SNES-style controller ports.

### Several turtles (2026-12-16, Step 8c)

Ours; UCBLogo has one turtle. After Atari Logo (1983), whose turtles
are hardware sprites as ours are, but numbered 1-32 (Atari: 0-3).
`TELL n` / `TELL [n ...]` chooses the turtles that turtle commands go
to; a list may repeat a number (`TELL [1 1] FD 10` moves turtle 1
twice, as Atari). `WHO` outputs the number, or the list if TELL was
given a list. A turtle told for the first time appears at home (Atari's
rule); the others start hidden. Each turtle has its own position,
heading, pen (up/down, colour), shown/hidden and shape; WRAP/WINDOW/FENCE, the
screen and FILLED are shared. With several told, a command runs for
each in turn and an operation (XCOR, POS, ...) gives the first one's
value; CLEARSCREEN clears once and homes each; FENCE needs every told
turtle on the screen; a move that fails for one stops there (the
earlier ones have moved). FILL, LABEL and FILLED use the first told
turtle.

`ASK turtles [list]` runs the list with those turtles told, in step
(each instruction for each turtle, then the next), and outputs what the
list outputs, as RUN does: `SETH ASK 2 [HEADING]`. `EACH [list]`: each
told turtle in turn runs the whole list, with WHO giving that turtle
(`EACH [SETH 90 * WHO]`). Both put the told turtles back afterwards,
also after an error, THROW, or STOP/OUTPUT leaving a procedure from
inside the list. ASK doesn't show a turtle it hasn't been TELLed.
Shapes (as Atari Logo): `SETSH n` gives the told turtles shape n
(SHAPE outputs the current one). 0 or the word TURTLE is the turtle and
the word TRIANGLE the classic Logo triangle; both turn with the heading
(the triangle every 20 degrees). Shapes 1-32 (Atari: 1-15) start blank
and don't turn: `PUTSH n rows` sets one from 16 rows of 16 colour
numbers (0-255, the pen colours; 0 transparent), checked in full
before any is written; `GETSH n` outputs them. Atari's PUTSH/GETSH use
16 numbers of 8 bits each instead; the library's `ATARI.SHAPE numbers
(colour)` turns those into rows, each bit two pixels wide. Not yet:
Atari's shape editor EDSH, other sprite sizes. Step 9: SETSP/SPEED,
WHEN, TOUCHING, OVER.

### Drawing without a turtle (2026-12-16)

Ours; UCBLogo has none. In screen pixels: (0, 0) is the top left, x
0-319 to the right, y 0-239 downwards (0-639 and 0-479 in the 640x480
mode; Tim's choice: suits games and tiles). `LINE x1 y1 x2 y2 (colour)`
draws the same pixels a turtle would; `SETPIXEL x y (colour)`; `PIXEL
x y` outputs the colour there, or -1 off the screen; `FILLAT x y
(colour)` fills from that pixel as FILL does from the turtle. The
colour defaults to the first told turtle's pen colour. Positions are
rounded to whole pixels and limited to +-8191; drawing off the screen
just isn't seen. No turtle moves, WRAP/WINDOW/FENCE don't apply, and
FILLED doesn't record them. MSWLogo/FMSLogo have SETPIXEL and PIXEL
too, but for the pixel under the turtle (with an [r g b] colour), not
at x y.

### The 640x480 mode (2026-12-16, Step 8d)

Ours; UCBLogo's screen is whatever window it has. `SETRES 640` (or
`HIRES`) gives 640x480 with four colours; `SETRES 320` (or `LORES`)
the usual 320x240 with 256. Either clears the screen and sends every
turtle home at heading 0 (pens, shapes and shown/hidden stay). In
640x480 a turtle step is one pixel, so the field is +-320 x +-240, and
the text under the graphics is 80 columns; turtles show at half size
(VERA scales sprites with the screen). The four colours start as
black, white, dark red and cyan (pen colours 0-3); `SETHIRESCOLORS [c1
c2 c3 c4]` picks any four of the 256 (they are copied into palette
entries 240-243, put back by LORES). Pen colours 240-243 are the four
themselves, and PIXEL reports a pixel as one of 240-243. Any other pen
colour is drawn as a 4x4 ordered (Bayer) pattern of the two nearest of
the four, or with `SETDITHER "false` as the nearest one. FILL and
FILLAT fill with the pattern, even when it holds the colour filled
over; a patterned area can't be refilled as a whole afterwards (its
pixels of one colour aren't joined), as on 8-bit machines; likewise a
line drawn in a dithered colour has gaps a FILL passes through. The
original plan's name SETSCREENMODE became SETRES (Tim's choice, with
HIRES/LORES); UCBLogo's SETPALETTE n [r g b] (one palette entry) is a
different thing, so ours is SETHIRESCOLORS.

### The text window and BURIED (2026-12-16)

`CLEARTEXT`/`CT`, `CURSOR`, `SETCURSOR [column row]` as UCBLogo:
positions from the top left of the text window, which here is the
whole text screen (TEXTSCREEN, 40x30) or the strip under the graphics
(SPLITSCREEN and FULLSCREEN, 40x5); 80x60 and 80x10 in the 640x480
mode. SETCURSOR outside the window, or with anything but two whole
numbers, is "setcursor doesn't like [...] as input" (as UCBLogo, which
also names the list). Turning a split on moves the cursor to the
strip's bottom row, so CURSOR there is [0 4] after a newline. The host
build keeps the same cursor without a screen, so tests agree.

`BURIED` outputs a contents list of what is buried, as UCBLogo. Ours
buries a name for all three kinds at once (BURY "v buries a procedure,
variable and property list called v; UCBLogo's BURY takes a contents
list to say which), so BURIED lists a buried name in each part where it
has something. Library procedures are buried when autoloaded, so they
show (`[[foo lib.collect map] ...]`); UCBLogo's own system variables
(`caseignoredp`, `logoversion` ...) don't exist here.

### Disk listings (2026-12-11)

`DIR FILES DIRS` are ours (UCBLogo has none; MSWLogo has DIR and
FILES): files or folders, sorted by name, with an optional pattern in
parentheses because the input is optional, as for `(ARCTAN x y)`.

Other differences found by `ucb_compare.sh` are listed in NEXT.md.

### PREPARSE and redefinition (Step 9, 2026-12-16)

`PREPARSE name` or `PREPARSE [names]` (an extra; UCBLogo has nothing
like it) parses procedures now instead of on their first call, so a
game can pay for parsing before play starts: `preparse procedures` at
the end of a game's file parses all of it. Measured in x16emu, parsing
costs about 22,000 instructions a line: a 10-line procedure's first
call took 259,600 instructions, later ones 42,400. Errors are PO's for
a primitive or an unknown name, and an error in a body is reported at
once ("not enough inputs to sum in broken").

Parsed procedures now stay parsed when another procedure is defined:
a new procedure, or a new body taking its inputs the same way (same
number, optional and rest inputs, default count), leaves every other
procedure's parsed form alone. Anything that could change how calls
parse still makes them all parse again on their next call: a different
number of inputs, replacing a primitive, ERASE, COPYDEF, or a new
procedure named with `?` or `#` (template slots). Our TO also redefines
an existing procedure, as before; UCBLogo's TO refuses ("f is already
defined").

### Turtles that move by themselves (Step 9, 2026-12-16)

Extras (UCBLogo has no moving turtles; Atari Logo's `SETSP` inspired
them, with units and details of our own, chosen with Tim):

- `SETSPEED n` / `SETSP n`: `n` turtle steps a second along the heading,
  negative backwards; turning (RT, LT, SETH, HOME, CS) turns the motion.
  `SPEED` outputs `n`, or after `SETVELOCITY` the velocity's length; 0
  when not moving. (Atari's documented range is 0-199 with no stated
  unit; ours is steps a second, up to 7,620.)
- `SETVELOCITY [x y]`: steps a second right and up, whatever the
  heading (turning only turns the picture). `VELOCITY` outputs `[x y]`.
- `SETTRAIL "lines` or `SETTRAIL [dots n]`: what a moving turtle with
  its pen down leaves. Lines are drawn between the program's
  instructions and during WAIT, from where the trail was last drawn;
  dots are timed by the interrupt, one every `n` frames, so their
  spacing shows the speed (up to 32 wait to be drawn; more are dropped
  while the program is busy, leaving a gap).
- Edges: WRAP moves a moving turtle across (its trail line goes on
  across the edge), FENCE stops it where it was (SPEED becomes 0), WINDOW
  lets it go to the coordinate limit (±8191) and stops it there.
- Positions move in the 60 Hz interrupt (x16/motion.s), exactly as
  fix16 turtle positions; POS and XCOR report where a turtle is now.
  SETRES stops every turtle. In the test builds (and on the host)
  turtles move only during WAIT, so tests don't depend on timing.

### WHEN handlers and TIMER (Step 9d, 2026-12-16)

Extras (Atari Logo had numbered event "demons"; ours name the condition
as a list, chosen with Tim):

- `WHEN [condition] [instructions]`; the same condition again replaces
  its handler, `WHEN [condition] []` removes it, `CLEARWHENS` removes
  all, `WHENS` outputs `[[condition instructions] ...]`; up to 16.
- Conditions: `[touching a b]`, `[touching a]` (16x16 sprite boxes;
  hidden turtles don't touch), `[over a colour]` (the pixel under the
  turtle's centre), `[edge a]` (a FENCE or WINDOW's limit stopped moving
  turtle a), `[every n]` (frames), `[click]` (a mouse press), `[key]` (a
  key waiting; not at the prompt, where the keys are the typist's).
- A handler fires as its condition becomes true (once per contact;
  `every`, `click` and `key` each time; `key` fires once for every key
waiting, so the handler must READCHAR it) and runs as a procedure of
no inputs:
  `STOP` ends it, an error is reported "in WHEN [condition]" and stops
  the program, and the handler stays (only explicit removal; Tim: a
  live system). Handlers run one at a time, between instructions,
  during `WAIT` (each frame), and at the prompt, where the line being
  typed is kept and shown again after the handler's output. After one
  returns, the program runs an instruction before the next may start,
  so a handler slower than its own `[every n]` slows the program but
  can't stop it.
- `WAIT n` now ends n frames after it started, however long handlers
  run during it.
- `TIMER`: seconds since start-up or `RESETTIMER` (`RESETT`), with 1/60
  fractions (Scratch's and NetLogo's unit; MicroWorlds' TIMER counts
  tenths).

### Tiles (Step 9e, 2026-12-16)

Extras: tiles on the text layer (Tim's option A; a 16-colour tile layer
in place of the bitmap is planned as an advanced option).

- `DEFTILE n rows`: tile n (1-32) as 8 rows, each a number 0-255 (bit 7
  the left pixel) or a word of 8 characters ("." or space empty).
  Tiles are character codes 128-159 of the text layer's font, which the
  ISO font doesn't print.
- `SETTILE [col row] n`, `(SETTILE [col row] n fg bg)`: colours 0-15,
  0 transparent (default white on transparent); n 0 empties the cell.
  The grid is the cells above the text strip, 40 x 25, from the top
  left. `TILE [col row]` outputs the tile there; `CLEARTILES`.
- `WHEN [ontile a n]`: turtle a's centre enters a cell holding tile n.
- A copy of the grid is kept (RAM bank 5), so tiles come back after
  TEXTSCREEN and after the 640x480 mode, where they aren't shown (SETTILE
  there stores them for LORES). FULLSCREEN now keeps the text layer on,
  with the strip's text invisible, so tiles stay visible.
