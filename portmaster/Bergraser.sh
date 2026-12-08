#!/usr/bin/env bash
# PortMaster's sourced scripts probe unset variables and optional commands.
# Do not impose nounset/errexit on their initialization.
if [[ -d /opt/system/Tools/PortMaster ]]; then
  controlfolder=/opt/system/Tools/PortMaster
elif [[ -d /opt/tools/PortMaster ]]; then
  controlfolder=/opt/tools/PortMaster
else
  controlfolder=/userdata/system/.local/share/PortMaster
fi
source "$controlfolder/control.txt"
[ ! -f "$controlfolder/mod_${CFW_NAME}.txt" ] || source "$controlfolder/mod_${CFW_NAME}.txt"
get_controls
set -eo pipefail
GAMEDIR="$(cd -- "$(dirname -- "$0")" && pwd)/bergraser"
cd "$GAMEDIR"
export SDL_GAMECONTROLLERCONFIG="${sdl_controllerconfig}
$(cat "$GAMEDIR/gamecontrollerdb.txt")"
export HZ="${HZ:-30}"
export LATENCY="${LATENCY:-80}"
export SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-mali}"
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/var/run}"

# Instrumentation and synthetic input are not part of this playable build.
# Keep the controller mapping from PortMaster. HZ=30 above remains the
# non-race cap; active motion/renderer uses a scoped 60 update target.
export RR_EXPERIMENTAL_SUBSTEP=1
export RR_PHASE_LOCK=1
export RR_LIVE_GPU=1
export RR_GPU_OWNER=1
export RR_GPU_NATIVE=1
export RR_NATIVE_THREADS=4
for item in data/PSX.EXE data/data.iso ridge.aarch64; do
  [ -f "$item" ] || { echo "Missing: $item" >>log.txt; exit 2; }
done
chmod +x ridge.aarch64
$GPTOKEYB ridge.aarch64 &
KEY_PID=$!
finish() {
  status=$?
  set +e
  kill "$KEY_PID" 2>/dev/null
  pm_finish
  exit "$status"
}
trap finish EXIT
pm_platform_helper "$GAMEDIR/ridge.aarch64"
# Upstream alarm(0) disables its diagnostic run-duration limit.
./ridge.aarch64 0 data/PSX.EXE >log.txt 2>&1
