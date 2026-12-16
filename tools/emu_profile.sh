#!/usr/bin/env bash
# emu_profile.sh PROG_A.lg PROG_B.lg [N]
# Instruction-level profile of the X16 build: runs both programs under
# x16emu -trace (LOGO_TEST_FILE build in build/x16test, `make
# emu-logo-test` first; add -g to X16_EXTRA for per-line results) and
# prints per-function and per-source-line instruction counts of B minus A,
# divided by N. Typical use: A = "loop 0", B = "loop 50", N = 50 gives
# the cost of one iteration.  Traces are large (GBs); TMPDIR is used.
set -eu
A="$1"; B="$2"; N="${3:-1}"
DIR=build/x16test
X16EMU="${X16EMU:-x16emu}"
OBJDUMP="${OBJDUMP:-$HOME/opt/llvm-mos/bin/llvm-objdump}"
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT

"$OBJDUMP" -d -l --no-show-raw-insn "$DIR/LOGO.elf" > "$W/dis.txt"
awk '/^Disassembly of section/{sec=$4} /^[0-9a-f]+ <.*>:$/{a=$1; n=$2; gsub(/[<>:]/,"",n); print a, n, sec}' \
    "$W/dis.txt" > "$W/syms.txt"

for which in A B; do
    prog=$([ $which = A ] && echo "$A" || echo "$B")
    mkdir -p "$W/$which"
    cp "$DIR/LOGO.PRG" "$W/$which/"
    cp -R "$DIR/BANKS" "$W/$which/"
    cp "$prog" "$W/$which/TEST.LG"
    "$X16EMU" -sound none -fsroot "$W/$which" -prg "$W/$which/LOGO.PRG" -run -echo iso -warp -trace \
        > "$W/$which.trace" 2>&1 &
    pid=$!
    # the test build ends by writing $EE to x16emu's debug port
    until grep -qi 'User debug 1: \$ee' "$W/$which.trace" 2>/dev/null; do
        kill -0 $pid 2>/dev/null || { echo "emulator exited early" >&2; exit 1; }
        sleep 1
    done
    kill $pid 2>/dev/null || true
    python3 tools/trace_profile.py "$W/syms.txt" "$W/$which.trace" > "$W/$which.f.json"
    python3 tools/trace_profile.py "$W/syms.txt" "$W/$which.trace" --lines "$W/dis.txt" > "$W/$which.l.json"
done

python3 - "$W" "$N" <<'PY'
import json, os, sys
w, n = sys.argv[1], int(sys.argv[2])
for kind in ("f", "l"):
    a = json.load(open(f"{w}/A.{kind}.json")); b = json.load(open(f"{w}/B.{kind}.json"))
    d = {k: b.get(k, 0) - a.get(k, 0) for k in set(a) | set(b)}
    tot = sum(d.values())
    print(("per function" if kind == "f" else "per source line") + f": {tot / n:.0f} instructions")
    for k, v in sorted(d.items(), key=lambda x: -x[1])[:int(os.environ.get("TOP", "25"))]:
        print(f"{v / n:9.0f} {100 * v / tot:5.1f}%  {k}")
    print()
PY
