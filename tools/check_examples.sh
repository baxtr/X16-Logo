#!/usr/bin/env bash
# check_examples.sh <host-binary> [full]
# Checks the example programs:
#  - a scripted tic-tac-toe game (examples/tictactoe-fast.lg) must give
#    the same output in X16 Logo and in UCBLogo (if UCBLOGO is set);
#  - tictactoe-fast.lg must choose the same moves as the plain minimax in
#    tictactoe.lg in every position 2-3 moves deep ("full": 2-5 moves,
#    17280 positions, about 5 minutes);
#  - noughts.lg must never lose, in every possible game;
#  - worm.lg's scripted game must play out as recorded;
#  - duel.lg's ships must orbit, and a torpedo hit.
set -u
BIN="$1"
DEPTHS="[2 3]"
[ "${2:-}" = full ] && DEPTHS="[2 3 4 5]"
fail=0
game=$(cat examples/tictactoe-fast.lg examples/check/game.lg)
ours=$(printf '%s\n' "$game" | "$BIN" 2>&1 | grep -v ' defined$')
if [ -n "${UCBLOGO:-}" ]; then
    ref=$(printf '%s\n' "$game" | "$UCBLOGO" 2>&1 \
          | grep -v 'Welcome to Berkeley\|^Thank you for using\|^Have a nice day\| defined$')
    if [ "$(printf '%s' "$ref" | sed '/^$/d')" = "$(printf '%s' "$ours" | sed '/^$/d')" ]; then
        echo "ok    tictactoe-fast game (same as UCBLogo)"
    else
        echo "FAIL  tictactoe-fast game differs from UCBLogo"
        diff <(printf '%s\n' "$ref" | sed '/^$/d') <(printf '%s\n' "$ours" | sed '/^$/d') | sed 's/^/      /'
        fail=1
    fi
fi
res=$( { cat examples/tictactoe.lg examples/tictactoe-fast.lg
         echo "make \"depths $DEPTHS"; cat examples/check/verify.lg; } | "$BIN" 2>&1 | tail -1)
case "$res" in
    *"different 0"*) echo "ok    fastmove = bestmove: $res" ;;
    *) echo "FAIL  fastmove vs bestmove: $res"; fail=1 ;;
esac
# noughts.lg's rule-based strategy: in every possible game the player
# (all moves tried) never wins, whoever starts
res=$(cat examples/noughts.lg examples/check/noughts.lg | "$BIN" 2>&1 | grep -v ' defined$')
if printf '%s\n' "$res" | grep -q '^player.first \[0 ' && printf '%s\n' "$res" | grep -q '^computer.first \[0 '; then
    echo "ok    noughts never loses: $(printf '%s' "$res" | tr '\n' ' ')"
else
    echo "FAIL  noughts: $res"
    fail=1
fi
# worm.lg's game logic: a scripted game (food placed, keys pressed by
# the script) must play out as recorded
if diff -q <(cat examples/worm.lg examples/check/worm.lg | "$BIN" 2>&1 | grep -v ' defined$') \
        examples/check/worm.expected >/dev/null; then
    echo "ok    worm scripted game"
else
    echo "FAIL  worm scripted game differs from examples/check/worm.expected"
    fail=1
fi
# duel.lg: ships hold their orbits, and a torpedo hits
if diff -q <(cat examples/duel.lg examples/check/duel.lg | "$BIN" 2>&1 | grep -v ' defined$') \
        examples/check/duel.expected >/dev/null; then
    echo "ok    duel orbits and a hit"
else
    echo "FAIL  duel differs from examples/check/duel.expected"
    fail=1
fi
exit $fail
