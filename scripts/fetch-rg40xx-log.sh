#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
mkdir -p "$ROOT/device-logs"
HOST="${RG40XX_USER:-root}@${RG40XX_HOST:?Set RG40XX_HOST to the test device IP}"
scp "$HOST:/userdata/roms/ports/bergraser/*.log" "$ROOT/device-logs/"
for log in log.txt profile-samples.txt; do
  if ssh "$HOST" "test -f /userdata/roms/ports/bergraser/$log"; then
    scp "$HOST:/userdata/roms/ports/bergraser/$log" "$ROOT/device-logs/"
  fi
done
