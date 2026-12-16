#!/usr/bin/env bash
# emu_screenshot.sh prog.lg out.png
# Runs a Logo program in x16emu (LOGO_TEST_FILE build in build/x16test;
# `make emu-logo-test` builds it) and saves the screen at the end of the
# run as a PNG (needs python3 with Pillow). Runs at normal speed: in warp
# mode (EMU_WARP=-warp) the emulator skips frames and may miss the capture.
set -eu
PROG="$1"; OUT="$2"
DIR=build/x16test
X16EMU="${X16EMU:-x16emu}"
W=$(mktemp -d)
trap '[ -n "${KEEP:-}" ] && cp "$W/shot.gif" "$KEEP"; rm -rf "$W"' EXIT
cp "$DIR/LOGO.PRG" "$W/"
cp -R "$DIR/BANKS" "$W/"
cp -R "$DIR/LOGOLIB" "$W/"   # the library, for programs that use it
cp "$PROG" "$W/TEST.LG"
"$X16EMU" -sound none -fsroot "$W" -prg "$W/LOGO.PRG" -run -echo iso ${EMU_WARP-} -gif "$W/shot.gif,wait" \
    > "$W/log" 2>&1 &
pid=$!
for _ in $(seq 600); do
    grep -q "@@END@@" "$W/log" && break
    kill -0 $pid 2>/dev/null || break
    sleep 0.25
done
sleep 0.5
kill $pid 2>/dev/null || true
wait $pid 2>/dev/null || true
python3 -c "
from PIL import Image; import sys
im = Image.open(sys.argv[1]); im.seek(im.n_frames - 1)
pal = im.getpalette(); idx = im.tobytes()
rgb = bytes(c for i in idx for c in pal[i * 3:i * 3 + 3])   # ignore GIF transparency
Image.frombytes('RGB', im.size, rgb).save(sys.argv[2])
" "$W/shot.gif" "$OUT"
echo "saved $OUT"
