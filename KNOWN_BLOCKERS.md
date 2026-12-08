# Verified state — 2026-10-03, local Mac and real RG40XX-H

## Working prototype

- SSH to the configured RG40XX-H succeeds from this Mac. KNULLI Scarab,
  aarch64, glibc 2.40, firmware SDL2 2.32.8; no replacement libraries deployed.
  CPU observed at 1,512,000 kHz (schedutil), approximately 53 C during racing.
- NAS `Ridge Racer (Japan).chd` contains the supported original SLPS-00001:
  PSX.EXE SHA-1 `31ec5d3616a0fdb456da27a984fc5b92259ff1f6`.
  Data ISO and all twelve audio tracks are prepared and deployed privately.
  CHD extraction emits one BIN; split it into per-track BINs for the pinned
  runtime's track-length/position lookup. Preserve pregaps and every sector.
- Full generated-game ARM64 build succeeds in Ubuntu 22.04, also with the new
  standalone Dockerfile. Bootstrap lacked pip/SDL2; container supplies them.
- Actual device tests reach loading, menu and a moving race. No missing disc
  sectors or unresolved indirect jumps were reported. Captures/logs are ignored.
- Firmware controller map verified from es_input.cfg and SDL device enumeration.
  Runtime opens `Anbernic RG40XX-H Controller`, 17 buttons, 4 axes, 1 hat.
  SSH lacks the normal frontend-created controller database, so the port carries
  this target's mapping. No keyboard emulation is used for gameplay.
- PortMaster initialization must not inherit nounset/errexit. Its helper command
  contains arguments, so launch it with normal shell word splitting. Cleanup
  preserves the game's exit code despite optional PortMaster command failures.
- Final normal launcher starts `ridge.aarch64 0 data/PSX.EXE`, runs on the real
  display, and exits successfully after a test SIGALRM. Its interactive duration
  remains unlimited. EmulationStation resumes and no game/helper remains.

## Performance gate: FAIL

Same scripted first-track route, 30 FPS limit, real display/audio, screenshots
for evidence. Exclude the first mixed menu/race reporting interval:

| Build | First approximately 60 s of racing |
| --- | --- |
| GCC -O2 | 13.90 FPS / 60.439 s |
| GCC -O3 -mcpu=cortex-a53 | 14.53 FPS / 60.357 s |
| Above plus diagnostic register-index cache | 15.03 FPS / 60.399 s |

The last build is installed. Its 120-second run spends over 60 seconds driving;
a complete race was not verified. Approximately 102% CPU (one core) and 46 MB
RSS. Presentation costs approximately 2.4 ms/frame. Captures add some overhead;
these are diagnostic real-device results, not an uncaptured benchmark.

Final race captures f035 and f040 have lap times 0:06.166 and 0:14.500 and file
wall times 17 seconds apart: 8.334 game seconds / approximately 17 real seconds
(~0.49x speed, timestamp precision one second). This is visibly slow gameplay,
not a successful original-speed port. No physics, timers, render fidelity,
simulation rate or frames were changed to hide it.

Optional profiled O3 build (instrumentation overhead; separate from benchmarks):
GPU command/rasterization scopes account for about 36–39% wall time, GTE commands
2–4%, SPU mixing 2–3%, presentation about 3–4%. The remainder includes translated
code, hardware polling, shared-library calls and scheduling. CPU PC samples
inside the executable in race state: triangle rasterizer 31.5%, texture lookup
13.8%, pixel writes 8.1%, diagnostic `note` 7.5%, hardware reads 6.9%. These sample
percentages exclude shared libraries and must not be read as wall-time shares.
The cache targets the measured diagnostic cost while preserving every counter.
Next performance work should profile/optimize CPU triangle/texture processing
and hardware/audio polling independently. A renderer rewrite is outside this
MVP handoff; faster presentation alone cannot solve this result.

## Audio and manual acceptance still open

- Music tracks and SPU effects reach the SDL audio device; final run served
  6,917 music sectors (92.2 seconds), no missing disc sectors.
- 40 ms buffering underruns frequently: 306 in the 180 s O2 run, 176 in the
  150 s O3 run. At 80 ms: 6 in a 120 s profiling run, 5 in the final 120 s normal
  run. Durations/scenes differ; these are not directly normalized A/B counts.
  Default interactive buffer is now 80 ms. Remaining underruns are unresolved.
- Speaker audibility/quality and actual physical controls await user feedback.
  SDL detection and scripted driving do not establish those manual checks.
- Scripted tests force the digital pad: otherwise idle neGcon analogue throttle
  can override a scripted digital accelerator. Interactive mode retains analogue
  controls; physical response has not been claimed as tested.

## Validation and historical context

- `prepare-chd.py` reproduced all 16 prepared media/input files byte-for-byte
  against the initial extraction and validates the expected executable hash.
- One million synthetic accesses compare the cache to pinned upstream: same
  register order, read/write counts and IRQ counters, including collisions and
  table-capacity limits. Run this check inside the Linux build container.
- Shell syntax and diff whitespace checks pass. Full final build and normal
  launcher start/exit verified. Generated code retains upstream compiler warnings
  (including possible out-of-bounds paths); exercised paths do not prove all
  game states safe. Only the first-track prototype has been exercised.
- Earlier remote-workspace `Network is unreachable`, absent game inputs and
  absent cross-toolchain findings are historical and superseded locally.
