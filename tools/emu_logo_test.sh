#!/usr/bin/env bash
# emu_logo_test.sh <dir-with-test-build>
# Runs each tests/*.lg on the X16 emulator using the LOGO_TEST_FILE build
# (which reads TEST.LG instead of the keyboard and prints @@BEGIN@@ /
# @@END@@ around the session), and diffs the echoed output with the same
# .expected files the host build uses.
#
#   TESTS="tests/gc.lg"   run selected tests
#   EMU_RAM=512           machine size in KB (default 2048)
#   EMU_TIMEOUT=180       seconds per test
#   EMU_CART=x.crt        boot this cartridge instead of loading LOGO.PRG
#   EMU_FSROOT=dir        the emulated SD card (default: the build dir);
#                         with EMU_CART, a folder without LOGOLIB tests
#                         the cartridge's library
#
# A test also fails if its stacks got too deep (high-water marks printed
# by the test build): more than HW_MAX bytes of the 256-byte 6502 stack
# (the rest is for interrupts), or less than C_SPARE bytes of C stack
# left. Recursive C code is what overflows them (docs/NEXT.md).
set -u
HW_MAX="${HW_MAX:-200}"
C_SPARE="${C_SPARE:-256}"
DIR="$1"
X16EMU="${X16EMU:-x16emu}"
RAM="${EMU_RAM:-2048}"
TIMEOUT="${EMU_TIMEOUT:-180}"
FSROOT="${EMU_FSROOT:-$DIR}"
if [ -n "${EMU_CART:-}" ]; then
    START=(-cart "$EMU_CART")
else
    START=(-prg "$DIR/LOGO.PRG" -run)
fi
pass=0
fail=0

for t in ${TESTS:-tests/*.lg}; do
    exp="${t%.lg}.expected"
    cp "$t" "$FSROOT/TEST.LG"
    log=$(mktemp)
    start=$(date +%s)
    "$X16EMU" -sound none -fsroot "$FSROOT" "${START[@]}" -echo iso -warp -ram "$RAM" \
        >"$log" 2>&1 &
    pid=$!
    for _ in $(seq $((TIMEOUT * 4))); do
        grep -q "@@END@@" "$log" && break
        kill -0 "$pid" 2>/dev/null || break
        sleep 0.25
    done
    kill "$pid" 2>/dev/null
    wait "$pid" 2>/dev/null
    secs=$(( $(date +%s) - start ))

    got=$(tr '\r' '\n' <"$log" | sed -n '/@@BEGIN@@/,/@@END@@/p' | sed '1d;$d' \
          | grep -v -e '^@@RAN@@$' -e '^@@CSTACK ')
    # deepest C soft-stack use during the run (test build, src/main.c)
    cstk=$(tr '\r' '\n' <"$log" | sed -n 's/^@@CSTACK \([0-9]*\) OF \([0-9]*\) HW \([0-9]*\)@@$/, C stack \1 of \2, 6502 stack \3 of 256/p')
    read -r soft room hw <<<"$(tr '\r' '\n' <"$log" | sed -n 's/^@@CSTACK \([0-9]*\) OF \([0-9]*\) HW \([0-9]*\)@@$/\1 \2 \3/p')"
    if ! grep -q "@@END@@" "$log"; then
        echo "FAIL  $t (no @@END@@ after ${secs}s)"
        tr '\r' '\n' <"$log" | tail -5 | sed 's/^/      /'
        fail=$((fail + 1))
    elif [ -n "$cstk" ] && { [ "$hw" -gt "$HW_MAX" ] || [ $((room - soft)) -lt "$C_SPARE" ]; }; then
        echo "FAIL  $t (stack too deep$cstk: limits 6502 $HW_MAX, C spare $C_SPARE)"
        fail=$((fail + 1))
    elif diff -u "$exp" <(printf '%s\n' "$got") >"$log.diff"; then
        echo "ok    $t (${secs}s, ${RAM} KB${cstk})"
        pass=$((pass + 1))
    else
        echo "FAIL  $t"
        sed 's/^/      /' "$log.diff"
        fail=$((fail + 1))
    fi
    rm -f "$log" "$log.diff"
done
rm -f "$FSROOT/TEST.LG"

echo "emulator: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
