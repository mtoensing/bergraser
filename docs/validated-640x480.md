# Validated 640×480 playable build

The PortMaster launcher uses a 640×480 GLES rendering target for opaque
race geometry, with verified native VRAM fallback for HUD, effects and
unsupported PS1 primitives. Player and opponent motion advance on both
race half steps. Mechanical progression, the race clock and opponent
decisions retain their original reference cadence. Other scenes retain the
normal 30 FPS cap. The playable build does not contain the benchmark's
autopilot, reference-input replay, or profiling hooks.

## Build

Supply a private original Japanese SLPS-00001 executable and disc media.
Use a fresh checkout for this build profile: upstream patches 0001–0007
are required; the independent affine-span experiment (patch 0008) is not
in this validated binary.

Build the ARM64 Docker image in the project root (see the README), then
generate the patched M0 translation with the normal private-data bootstrap.
Use a private directory mounted under the project rather than committing
any generated files:

    docker run --rm --platform linux/arm64 -v "$PWD:/repo" \
      -e RR_DATA_DIR=/repo/work/game-data -e RR_PATCH_PROFILE=playable -e CC=gcc \
      bergraser-dev:22.04 bash scripts/build-arm64.sh
    bash experiments/build-playable-640x480.sh \
      work/rr-decomp work/rr-decomp/build/m0 dist/bergraser/ridge.aarch64

The second command produces the playable artifact. It refuses a stale
translation without the exact optimized VBlank-poll hook, and checks that
the true motion and AI hooks are present. The launcher retains normal
PortMaster controller mapping. No proprietary inputs or resulting executable
are distributed in this branch.

## Measurements: RG40XX-H, KNULLI / Mali-G31

| Scenario at 640×480 | World updates / sampled changing images | Mean FPS | p95 / p99 | Intervals >20 / >25 / >33.333 ms |
| --- | ---: | ---: | --- | ---: |
| Full paced first-course lap | 5,160 / 5,160 | 59.700 | 16.901 / 17.300 ms | 6 / 2 / 1 |
| Long alternate course, 368-node section | 2,600 / 2,600 | 59.680 | 16.957 / 18.092 ms | 3 / 2 / 0 |

The full lap completed in 86.433 seconds versus 86.000 seconds of reference
race time. It crossed the normal checkpoint and start line and advanced
2,580 timer/AI reference ticks. In the alternate section, 1,300 reference
ticks and the normal checkpoint bonus were verified. Both tests used real
disc audio; each reported five buffer underruns cumulatively, including
setup. The actual handheld panel reports a nominal 59 Hz mode. These
are near-60 measurements, not fixed 60.000 FPS or validation of every
course, vehicle and controller action. The strict 16.667 ms reference is
below the observed panel cadence on many frames.

Separately, the playable-only binary and exact PortMaster launcher started
successfully with the normal controller mapping and audio, then cleanly
exited in a bounded launch smoke check. No replacement system libraries
are required.
