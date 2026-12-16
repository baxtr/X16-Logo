# examples

Logo programs that show what X16 Logo can do, each checked against
UCBLogo 6.2.5.

Teaching examples (Step 9: heavily commented, to read top to bottom):

- `noughts.lg` — noughts and crosses against the computer: `NOUGHTS`,
  or `(NOUGHTS "computer)` to let it start. Click a square or press 1-9.
  Shows arrays, lists of lists with FILTER and FOREACH, a perfect
  rule-based strategy (Newell and Simon's rules, instant where minimax
  takes minutes), tiles for the board, the turtle for the pieces, and
  event-driven play with `WHEN [click]` and `WHEN [key]`.
  `check/noughts.lg` plays every possible game against it: it never
  loses (`tools/check_examples.sh`).

- `worm.lg` — steer a growing worm round a walled garden: `WORM`, arrow
  keys or W A S D. Shows tiles as the game's board and memory (`TILE`
  reads what is in a cell), a queue kept in two arrays used as a ring,
  one game step in a few lines, reading keys (with the rule that stops
  a worm reversing), and timing with `WHEN [every n]` (swapped for a
  faster handler as the worm grows). `check/worm.lg` plays a scripted
  game (`check/worm.expected`).

- `duel.lg` — two players, two ships, one sun: `DUEL`. Player 1 the
  arrow keys and X (or pad 1), player 2 J L I and K (or pad 2). Shows
  turtles that move by themselves (`SETVELOCITY`) with dotted trails,
  vectors as `[x y]` lists, Newton's gravity in five lines with a
  MEASURED time step (`TIMER`), game pads (`JOYSTICK`: buttons held)
  and keys (`WHEN [key]`: keys pressed), and hits with `WHEN
  [touching a b]`. `check/duel.lg` checks the orbits and a hit
  (`check/duel.expected`).

Other examples:

- `tictactoe.lg` — unbeatable tic-tac-toe by minimax, after chapter 11 of
  Graham Hutton, *Programming in Haskell* (2nd ed., CUP 2016); an
  independent Logo version written from the chapter's description, not
  a transcription of its code. `play` to play (you are O). Correct, and
  identical to UCBLogo, but slow on the X16 as written: about 0.5 s per
  grid examined, so the first reply would take hours (see docs/NEXT.md).
- `tictactoe-fast.lg` — the same game with the chapter's exercises done
  for a strict language on a small machine: one board changed in place,
  every position's value remembered (19683-entry array), search stopped
  at the first win found. Picks the same moves as `tictactoe.lg`. On the
  X16 the first reply takes 2-3 minutes, the rest under a second.
  `fastplay` to play.
- `sort.lg` — `SORT list` for any Logo values (numbers, words, lists,
  arrays, mixed), or `(SORT list test)` with your own before-test; a
  merge sort. Output identical to UCBLogo. Moves to `lib/LOGOLIB/`
  once memory and the assembly rewrites are settled.
- `check/` — checks run by `tools/check_examples.sh` (fast vs plain
  moves; a scripted game against UCBLogo).
