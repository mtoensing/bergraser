#!/usr/bin/env bash
set -euo pipefail
HOST="${RG40XX_USER:-root}@${RG40XX_HOST:?Set RG40XX_HOST to the test device IP}"
duration="${RR_SECONDS:-20}"
[[ "$duration" =~ ^[1-9][0-9]*$ ]] || { echo 'RR_SECONDS must be positive' >&2; exit 2; }
latency="${LATENCY:-40}"
[[ "$latency" =~ ^[1-9][0-9]*$ ]] || { echo 'LATENCY must be positive' >&2; exit 2; }
printf -v remote 'bash -s -- %q %q %q' "$duration" "${PAD_SCRIPT:-}" "$latency"
ssh -o ConnectTimeout=5 "$HOST" "$remote" <<'REMOTE'
controlfolder=/userdata/system/.local/share/PortMaster
source "$controlfolder/control.txt"
[ ! -f "$controlfolder/mod_${CFW_NAME}.txt" ] || source "$controlfolder/mod_${CFW_NAME}.txt"
get_controls
set -eo pipefail
cd /userdata/roms/ports/bergraser
export SDL_GAMECONTROLLERCONFIG="${sdl_controllerconfig}
$(cat gamecontrollerdb.txt)"
ldd ./ridge.aarch64
[ -f data/PSX.EXE ] && [ -f data/data.iso ]
ES_PID="$(pgrep -f 'exit-on-reboot-required' | head -1)"
trap '[ -z "$ES_PID" ] || kill -CONT "$ES_PID" 2>/dev/null || true' EXIT
[ -z "$ES_PID" ] || kill -STOP "$ES_PID"
export SDL_VIDEODRIVER=mali XDG_RUNTIME_DIR=/var/run HZ=30
export IMAGES="$PWD/captures/$(date +%Y%m%d-%H%M%S)"
mkdir -p "$IMAGES"
export PAD_SCRIPT="$2"
export LATENCY="$3"
export RR_TRACE=1
# A scripted digital throttle must not be replaced by an idle live neGcon axis.
[ -z "$PAD_SCRIPT" ] || export PAD_DIGITAL=1
# No dummy audio: test the real device; this is boot smoke, not a race benchmark.
./ridge.aarch64 "$1" data/PSX.EXE >smoke.log 2>&1
cat smoke.log
REMOTE
