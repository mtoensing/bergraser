#!/usr/bin/env bash
# Build the playable target from freshly generated, private M0 inputs.
# Usage: build-playable-640x480.sh PATCHED_UPSTREAM FRESH_M0_DIR OUTPUT
set -euo pipefail
test "$#" -eq 3
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$(cd "$1" && pwd)"
GENERATED="$(cd "$2" && pwd)"
OUTPUT="$3"
IMAGE="$(printenv RR_IMAGE || printf 'bergraser-dev:22.04')"
mkdir -p "$(dirname "$OUTPUT")"
TRIAL="$(mktemp -d)"
trap 'rm -rf "$TRIAL"' EXIT
mkdir -p "$TRIAL/tools" "$TRIAL/build/m0"
for f in game table cdfiles ram; do
    cp "$GENERATED/$f.c" "$TRIAL/build/m0/"
done
cp -R "$SRC/tools/m0" "$TRIAL/tools/"
python3 - "$TRIAL/build/m0/game.c" "$TRIAL/tools/m0/hw.c" <<'PY'
from pathlib import Path
import sys
game, hw=(Path(arg).read_text() for arg in sys.argv[1:])
assert game.count("L_80048EE4:;\n    hw_skip_vblank_poll(r_v1, 5);\n    CYCLES(5);")==1, (
    "Stale or incompatible generated translation. Run the patched tools/m0/build.py "
    "with the private executable and data before building the playable port.")
assert hw.count("void hw_skip_vblank_poll(u32 address, unsigned step)")==1, (
    "Optimized host wait-loop helper is missing.")
PY
python3 "$ROOT/experiments/install-live-gpu.py" "$TRIAL/tools/m0"
python3 "$ROOT/experiments/rect-spans.py" "$TRIAL/tools/m0/gpu.c"
python3 "$ROOT/experiments/install-gameplay-substep.py" "$TRIAL/tools/m0" "$TRIAL/build/m0/game.c"
grep -Fq 'rr_substep_begin();' "$TRIAL/build/m0/game.c"
grep -Fq 'rr_substep_ai(psx_func_80025268,' "$TRIAL/build/m0/game.c"
grep -Fq 'rr_substep_motion(r_s1, 2,' "$TRIAL/build/m0/game.c"
tar -C "$TRIAL" -cf - tools/m0 build/m0/{game,table,cdfiles,ram}.c |
    docker run --rm -i --platform linux/arm64 "$IMAGE" bash -c '
        set -e
        mkdir /tmp/build; cd /tmp/build; tar xf -
        gcc -O3 -mcpu=cortex-a53 -flto=4 -fcommon -DWITH_SDL -I tools/m0 \
          tools/m0/{main,hw,gpu,gte,video,audio,spu,mods,live-gpu,native-gpu,parallel-native,gameplay-substep}.c \
          build/m0/{game,table,cdfiles,ram}.c \
          $(pkg-config --cflags --libs sdl2 glesv2) -lm -o /tmp/ridge
        cat /tmp/ridge
    ' >"$TRIAL/ridge.aarch64"
chmod +x "$TRIAL/ridge.aarch64"
mv "$TRIAL/ridge.aarch64" "$OUTPUT"
printf '%s\n' "$OUTPUT"
