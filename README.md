# Bergraser

Ridge Racer 1 PS1 native recompilation MVP for PortMaster / RG40XX-H.
Prototype running on real hardware; see AGENTS.md for current acceptance status.

Read AGENT_TASK.md and KNOWN_BLOCKERS.md. Work on prototype/rg40xx.

## Build and run
Provide private Japan SLPS-00001 files in one folder: PSX.EXE, data.iso,
optionally disc.cue and its referenced raw tracks. Upstream bin2iso.py converts
raw data-track BIN to 2048-byte ISO sectors. Keep original filenames for CUE tracks.

On an ARM64 Linux build host with gcc, Python 3, git, pkg-config and SDL2 development files:

```sh
RR_DATA_DIR=/private/ridge CC=gcc bash scripts/build-arm64.sh
bash scripts/probe-rg40xx.sh
bash scripts/deploy-rg40xx.sh
bash scripts/smoke-rg40xx.sh
bash scripts/fetch-rg40xx-log.sh
```

For cross-compilation use an aarch64 compiler/sysroot and target-only
PKG_CONFIG_LIBDIR. A target-compatible build host is preferred.
Upstream setup installs pinned Python disassembly dependencies; use a dedicated environment.

Copy your media privately to /userdata/roms/ports/bergraser/data/.
Launch Bergraser from KNULLI Ports. No game media is shipped.
For the measured 640×480 near-60 race variant, see [the validated build and hardware results](docs/validated-640x480.md).

## Local ARM64 container and private CHD preparation

On an Apple Silicon Mac (Docker running), build the asset-free tool image:

```sh
docker build --platform linux/arm64 -t bergraser-dev:22.04 .
```

Keep the user's CHD under ignored `work/private/`. Extract into a **new** directory:

```sh
docker run --rm --platform linux/arm64 -v "$PWD:/repo" bergraser-dev:22.04 \
  python3 scripts/prepare-chd.py work/private/ridge-japan.chd work/game-data
docker run --rm --platform linux/arm64 -v "$PWD:/repo" \
  -e RR_DATA_DIR=/repo/work/game-data -e CC=gcc bergraser-dev:22.04 \
  bash scripts/build-arm64.sh
```

Preparation validates the original Japanese executable by SHA-1 and preserves
all 13 tracks. It splits the CHD's single BIN into per-track BINs because the
pinned runtime's CD position lookup expects per-track lengths. Original media
is never modified. Only the resulting `PSX.EXE`, `data.iso`, `disc.cue` and
`track*.bin` belong in the device's private `bergraser/data/` directory; neither
these files nor the generated binary may be published.

The build applies opt-in `RR_TRACE=1` timing diagnostics and a measured cache
for register diagnostic counters; game logic and rendering are unchanged. The launcher uses
the firmware's SDL2, with the RG40XX-H mapping verified against this device's
KNULLI `es_input.cfg`; no replacement system libraries are deployed.

For a repeatable race test on the actual screen:

```sh
RR_SECONDS=180 PAD_SCRIPT='1200:start 1260: 1600:start 1660: 2200:cross' \
  bash scripts/smoke-rg40xx.sh
bash scripts/fetch-rg40xx-log.sh
```

This pauses/restores EmulationStation, enables diagnostic captures and logs
5-second presentation metrics. Scripted runs use digital input to prevent an
idle live neGcon axis overriding the scripted throttle. Ordinary launches keep
upstream analogue controls. Image capture adds test overhead. Real button
operation and audible speaker output still need a person at the device.

## Performance investigation

Default compiler flags are `-O3 -mcpu=cortex-a53`. Override with `RR_CFLAGS`
for controlled comparisons. Set `RR_PROFILE=1` **at build time** to link optional
GPU/GTE/SPU timing scopes and glibc PC sampling; run with `RR_TRACE=1` to log
intervals and write private `profile-samples.txt`. Profile builds incur overhead
and should not replace normal-binary performance measurements. Sampling covers
the executable, not shared libraries. Keep profiling output private.

The normal launcher uses an 80 ms audio buffer after 40 ms produced frequent
underruns on this device. This changes buffering latency, not playback speed.
The smoke test accepts `LATENCY=80` for the same setting (default 40 for baseline
comparisons). `RR_SECONDS` bounds only the smoke test; interactive play is unlimited.

Validate the register-cache patch inside the build container:

```sh
python3 tests/check_histogram.py
```

It compares one million accesses with the pinned original, including collisions,
IRQ counters and capacity limits. Hardware test results and remaining limitations
are in `KNOWN_BLOCKERS.md`.
