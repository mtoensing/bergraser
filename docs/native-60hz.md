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
