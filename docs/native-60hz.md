# Bergraser: native 640×480 and 60 Hz development

The existing KNULLI launcher keeps the original 30 Hz pacing. The port draws
the PS1 display region in 1024×512 shared VRAM (normally a 320×240 region) and
scales the finished region to the device's 640×480 display with SDL. Neither
changing the SDL window nor raising HZ is a 60 Hz game mode.

## Exact CPU improvements

The native M0 runtime comes from https://github.com/kazuyette/rr-decomp.
Our performance patches are independent of KNULLI, can be applied to upstream
main 3b42b36e222b2d9aa968666706e940bf49ee76f8, and do not hardcode game media
or alter the race clock. They step triangle edges using integer additions,
compute exact affine channel quotients with a bounded reciprocal, avoid
locking SDL's audio queue on every MMIO access, and let a verified read-only
VBlank loop skip empty polls without crossing the emulated deadline.

Device preparation: RG40XX-H / KNULLI Scarab, usual schedutil CPU governor,
built-in SDL/Mali libraries, GCC 11 on Ubuntu 22.04 with -O3 -mcpu=cortex-a53.
Stock native resolution, HZ=30, LATENCY=80, 115 s scripted runs using the
same first-course launch/input sequence, no image capture. Exclude the first
mixed state interval, take the following twelve state-1 intervals:

| Variant | Wall time | Pooled FPS | 5 s FPS range |
| --- | ---: | ---: | ---: |
| Previously installed | 60.480 s | 14.93 | 14.00–16.01 |
| Exact triangle arithmetic | 60.323 s | 15.81 | 14.74–16.60 |
| Also batch SDL audio queue polling | 60.260 s | 26.95 | 23.75–30.00 |
| Also skip verified idle VBlank iterations | 60.170 s | 29.63 | 28.47–30.00 |

Those are comparable wall-clock sampling windows, not identical frame-index
ranges. A separate, fixed-frame A/B did run the same phase-3 interval via an
unchanged copy of the actual PortMaster launcher:

| Fixed window | Wall time | FPS | Updates / clock ticks | Native pixels |
| --- | ---: | ---: | ---: | ---: |
| Baseline | 30.206 s | 14.898 | 450 / 450 | 113,191,465 |
| Optimized including predecoded texture state | 15.000 s | 30.000 | 450 / 450 | 113,191,465 |

Both started at game frame 440 / clock 1571 and exited normally (zero disc
misses or unresolved dispatches, five audio dry events). Total GPU packet,
ordering-table, hardware register and VBlank counts matched. Total emulated
instruction counts differed by 13 out of 176.8 billion; do not claim a
bit-identical full-process trace. This is a scripted interval, not a full lap
or manual audio/controller check.
 The usual
emulated VBlank diagnostic is not a displayed FPS or wall-clock race timer.
The updated uncapped diagnostic at the same native resolution reached 32.67
to 48.28 FPS in state-1 windows, not 60 FPS; menus reached higher values but
are not racing. HZ=0 is diagnostic only and changes wall-clock pace.

## Galaxian loading pace, independently of race simulation

The minigame's own timer uses frame/60. The stock PortMaster HZ=30 cap
therefore halves its rate even after the underlying CPU improvements. A
separate upstream-ready change opts in via RR_LOADING_60=1. It selects 60
only while the original loading flag is active before the first nonzero
main state, and latches completion so state zero reused later for race
setup does not turn it back on. With the opt-in unset, behavior is unchanged.

Identical on-device loading game frame 60–420, through the actual launcher:

| Build / pace | 360 updates and swaps | Game's clock / wall clock | First title from video init |
| --- | ---: | ---: | ---: |
| Previously installed, cap 30 | 13.133 s / 27.41 Hz | 6.000 / 13.133 s | 17.870 s |
| Optimized, cap 30 | 12.000 s / 30.00 Hz | 6.000 / 12.000 s | 16.304 s |
| Optimized, Galaxian 60 opt-in, race cap 30 | 6.009 s / 59.91 Hz | 6.000 / 6.009 s | 8.542 s |

All three reached the title at swap 481 with identical minigame
counter (466), virtual VBlank diagnostic (97,561), and 1,283 game data
sectors served without misses. Host CD fetches totaled only 9–20 ms.
The main regression was the global cap plus runtime CPU overhead, not
NAS/SD I/O or a 3D GPU bottleneck. A race parity rerun for the opt-in
was stopped before completion to release the device; the separate pacing
policy unit test confirms the latch and no override of non-30 caps.
The previous optimized 30 Hz race A/B remains verified.

## Real 640×480 GPU proof, not integrated in the game yet

Build tests/gles-render-target.c with an ARM64 SDL2 and GLES2 toolchain:

    cc -O2 -Wall -Wextra -Werror tests/gles-render-target.c \
       $(pkg-config --cflags --libs sdl2 glesv2) -o gles-render-target

On the target use SDL_VIDEODRIVER=mali, XDG_RUNTIME_DIR=/var/run. Pause the
frontend only for the test and restore it on exit. The probe creates a real
640×480 GPU FBO in an SDL EGL context. A diagonal readback returns different
values within the same 2×2 source pixel, proving it is not an upscale. It
also demonstrates PS1 VRAM texture-page sampling with normalized storage of
the original 16-bit words: 4-/8-bit palettes and direct RGB555. It uses no
original assets. The untextured throughput microbenchmark omits game logic,
VRAM synchronization, blending and display presentation. Do not equate it
with game FPS.

In a separate on-device proof, experiments/capture-polygon.py captured the
native VRAM and metadata for one real opaque race polygon on the first
course. The GLES replay path textured it from an R16UI snapshot and produced
16,384 non-black samples on the 640×480 target, with correct page/palette and
texture-window inputs. This tests live game data through the 640×480 shader,
not complete scene composition or matching pixels against a reference for an
entire frame. The ephemeral fixture stayed on-device and was deleted; it
contains original game textures and must never be published.

A production backend has to consume commands in PS1 order, sample a separate
native VRAM texture, and rasterize world primitives into a high-resolution
target with native texture interpolation. E1–E6 state, texture windows,
palette wrap, per-texel STP, transparency/blending, mask bits, clipping and
frame/display-page changes must survive. GPU writes that are later sampled by
the game or DMA cannot merely disappear into a visual-only high-res buffer:
first instrument/classify dependencies, keep the exact CPU path as fallback,
and add ordered copy/upload barriers with dirty-page updates. Native g_pixels
also affects emulated DMA timing, so replacing it by high-res fragment counts
would incorrectly change guest behavior. First compare a real game command
stream at native resolution, then enable 2× output for eligible passes.

## Live renderer and actual raster acceleration (development checkpoint)

On the RG40XX-H the live GLES prototype renders real temporal race frames,
not just a captured triangle. CPU VRAM is the fallback; an owner map prevents
an earlier eligible triangle from overwriting software-drawn HUD/sprites.
Dirty texture page / CLUT tiles disqualify candidates with late mutations.
At true 640×480, 93.21–94.08% of native visible pixels were eligible in three
120-frame intervals. This is eligibility/visibility coverage, not a claim
that every 640×480 sample is drawn by the polygon path.

Actual played interval: phase 3, 450 updates/swaps, 450 timer ticks, same
script and initial frame 440 / clock 1571. HZ=0 intentionally removes the
wall-clock cap to measure renderer headroom; stock game logic advances one
original nominal 30 Hz tick per swap. No claim of correct-speed 60 gameplay.

| Renderer / build | FPS | Native writes |
| --- | ---: | ---: |
| Optimized native, ordinary compiler | 35.516 | 113,191,465 |
| Optimized native, GCC LTO | 38.745 | 113,191,465 |
| Exact scanline and affine stepping (separate live run) | 45.697 | 111,204,911 |
| Native CPU + GPU 640×480 owner compositor | 28.474 | 113,191,465 |
| Deferred native/GPU integer compute + 640×480 compositor | 16.037 | 113,191,465 |
| Four native CPU bands + LTO, normal SDL | 59.831 | 113,191,465 |
| Four native CPU bands + LTO, 640×480 GLES | 31.377 | 113,191,465 |

The faster span result had a different exact game command stream after the
window started; compare the independent shadow verifier, not just cross-run
totals. The shadow verifier compared more than 600,000 live triangle draws
from identical canonical VRAM against the scalar implementation with no
pixel or counter mismatch. 4,096 synthetic cases also matched.

GPU compute really skipped native per-pixel CPU work, but synchronous
dispatch/map/apply cost 38–43 ms per large batch: this path is explicitly
rejected for release. CPU GP0/raster was 62.8–64.0% wall time in the
post-optimization profile; GTE 6.9–7.9%, SPU 2.5–2.7%. With native CPU
bands, batches took about 1.8–2.25 ms each (roughly one large batch per race
frame). Batches below the current 24-triangle threshold stayed scalar.
An asset-free four-thread test matched full VRAM, owner metadata and
counters against an independent scalar reference on 820 overlapping draws.
The high-res path incurred 7.3–10.4 ms swap time plus ~5.5 ms uploads and
submission.

Measured dirty upload (single-slot texture, cropped owner map) reduced
transfers from roughly 2 MiB to ~310 KiB/frame and reached 43.337 unpaced
FPS. Its p50/p99/max intervals were 19.20/35.84/40.76 ms (404/450 over
16.667 ms). With a 60 presentation cap, it reached 43.483 FPS and p99
36.84 ms in the same interval. Both runs ended at native VRAM digest
83bacd275ce4705b with identical updates/clock and 113,191,465 pixel writes.
The hardware accepted and reported swap interval zero. Three separate
fence samples took 45.47/20.29/24.46 ms with only 0.08–0.15 ms after the
fence for swap; this points to queued GPU work and/or transfer synchronization,
not a forced vblank cap. The forced fence outlier is not clean frame pacing.

The triple texture/owner/VBO ring and optional RR_GPU_OWNER=1 single-pass
shader are a later, experimental build, not the measured 43.3 FPS build.
The one-pass shader shades the final per-pixel owner instead of re-drawing
occluded polygons, falling back to native VRAM for unsupported pixels.
Asset-free tests verify independently accumulated dirty bits for each
texture slot, affine channel planes, and owner invalidation. The newest
shader still needs a fresh real-device check; do not activate it in a
normal launcher.

Private reproducibility (no checked-in media): run the existing
scripts/build-arm64.sh with validated SLPS-00001 inputs, then run
bash experiments/build-live-gpu.sh with the same local build directory.
The second script applies hooks only to a disposable runtime copy. Enable
RR_NATIVE_THREADS=4 for parallel native rendering. For the real high-res
compositor add RR_LIVE_GPU=1 and RR_GPU_NATIVE=1. Use RR_GPU_TRACE=1 for
per-stage costs, RR_PERF_FRAMES=450 for the race gate, and
PAD_SCRIPT='1200:start 1260: 1600:start 1660: 2200:cross' with PAD_DIGITAL=1.
Use HZ=0 only while measuring native headroom. The optional fragment
backend is experimental and remains disabled; it is not the measured
CPU-band or compute backend. Leave all experimental options off for a
normal build, do not overwrite the installed port, and never distribute
private runtime binaries containing generated game code.

## Genuine 60 Hz gameplay mode (separate from renderer)

The matching C in upstream src/fn documents what the functions do. The M0
build currently executes independently translated code generated from the
original user's executable by tools/recomp.py via tools/m0/build.py. Editing
only src/fn or changing only HZ does not alter this runtime's gameplay logic.

Split game timing from video presentation explicitly. The current race loop
(st_race_main, 0x80014C2C) increments the 30 Hz reference frame counter and
decrements the race clock in fixed units. Its countdown edges, camera cuts,
race phases and audio/UI side effects must run once at their original elapsed
time, not fire every half tick. Player car_simulate (0x80019CF4) mixes per-tick
RPM/accelerator deltas and multiplicative damping; car_update_and_collide
(0x8001C490) uses per-tick displacement, vertical velocity and collision
impulses. Convert continuous deltas to 1/60 s substeps using fractional
residuals, preserve impulse and threshold semantics, and cover AI, camera and
finish/results logic before exposing the mode as playable. Keep 30 Hz as a
regression baseline and do not label repeated or blended display frames as
60 Hz simulation.

A separate, opt-in phase-3 test now installs reference-clock and movement
hooks at checked sites in the generated translation (rather than changing
the matching C that M0 does not execute). The native race clock decrements
once per pair of accepted updates; X/Z and vertical displacement and
gravity deltas use signed half-step accumulators per vehicle and axis.
The flags are absent from the normal launcher. On the local private ARM64
run, both control and experiment reached the same starting game-frame/clock
and ended after 450 actual game updates and swaps; control decremented 450
race-clock ticks, experiment 225, with no missing sectors or dispatches.
That verifies the first live split clock and movement hooks, not equivalent
racing physics. Acceleration, damping, steering/AI/camera, lap time and
scripted event cadence still need treatment before any enablement.

Acceptance: identical initial state and elapsed input, a phase-3 race clock
advancing 1 second per real second, ≈60 real unique world frames/s at 640×480,
two native simulation substeps per reference tick, consistent distance and
speed over time and no repeated/missing countdown, gear-change, collision or
checkpoint events. A matching fixed-frame replay plus a complete manual race
are required; a menu, synthetic GL result or changing the cap does not pass.

### Validation tools and staging

- Run tests/check-rasterizer.c twice against unmodified and patched gpu.c,
  and compare stdout. On this run all 4096 synthetic VRAM hashes and texture
  and pixel counters matched.
- Run python3 tests/check-vblank-poll.py work/rr-decomp for the asset-free
  generated-code recognizer check.
- Apply scripts/perf-meter.py only to an ignored, disposable source copy.
  Set RR_PERF_FRAMES=450 and RR_PERF_PHASE=3 for the above fixed race interval.
- The private candidate was staged on the RG40XX-H without replacing
  ridge.aarch64. Its unchanged launcher started on the real display and
  detected the built-in controller. Preserve the existing executable as a
  rollback before any future atomic binary-only swap; no media or saves need
  to move.
- tests/check-gameplay-rate.c verifies experimental signed half-step
  accumulators and paired reference-tick scheduling (including pause). They
  are not yet wired to actual race physics and do not enable a gameplay mode.
