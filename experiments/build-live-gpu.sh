#!/usr/bin/env bash
# Private experiment only; never publish the generated binary or its input.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$ROOT/work/rr-decomp"
OUT="$ROOT/work/ridge-live-experimental.aarch64"
IMAGE="$(printenv RR_IMAGE || printf 'bergraser-dev:22.04')"
LTO="$(printenv RR_LTO || printf '1')"
METER="$(printenv RR_PROFILE_METER || printf '1')"
TRIAL="$(mktemp -d "$ROOT/work/live-gpu-build.XXXXXX")"
trap 'rm -rf "$TRIAL"' EXIT
mkdir -p "$TRIAL/tools" "$TRIAL/build/m0"
cp -R "$SRC/tools/m0" "$TRIAL/tools/"
for f in game table cdfiles ram; do
    test -f "$SRC/build/m0/$f.c" || { echo "Run the existing private build first" >&2; exit 1; }
    cp "$SRC/build/m0/$f.c" "$TRIAL/build/m0/"
done
python3 "$ROOT/experiments/install-live-gpu.py" "$TRIAL/tools/m0"
if [ "$METER" = 1 ]; then
    python3 "$ROOT/scripts/perf-meter.py" "$TRIAL/tools/m0"
fi
tar -C "$TRIAL" -cf - tools/m0 build/m0/{game,table,cdfiles,ram}.c |
    docker run --rm -i --platform linux/arm64 -e RR_LTO="$LTO" "$IMAGE" bash -c '
        set -e
        mkdir /tmp/build; cd /tmp/build; tar xf -
        flags=""
        [ "$RR_LTO" != 1 ] || flags="-flto=4"
        gcc -O3 -mcpu=cortex-a53 $flags -fcommon -DWITH_SDL -I tools/m0 \
          tools/m0/{main,hw,gpu,gte,video,audio,spu,mods,live-gpu,native-gpu,parallel-native}.c \
          build/m0/{game,table,cdfiles,ram}.c \
          $(pkg-config --cflags --libs sdl2 glesv2) -o /tmp/ridge
        cat /tmp/ridge
    ' >"$TRIAL/ridge.aarch64"
mv "$TRIAL/ridge.aarch64" "$OUT"
chmod +x "$OUT"
printf '%s\n' "$OUT"
