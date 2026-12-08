#!/usr/bin/env python3
"""Add a fixed-frame race probe to a private, disposable M0 build tree.

Set RR_PERF_FRAMES=N and (optionally) RR_PERF_PHASE=3 at runtime. Start counting
only after a real race phase begins. Ordinary builds are unmodified.
"""
import argparse
from pathlib import Path

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("m0", type=Path, help="disposable tools/m0 source directory")
args = p.parse_args()
video = args.m0 / "video.c"
code = video.read_text()
anchor = "static void trace_frame(Uint64 begin, Uint64 presented)"
probe = r"""
static void trace_race(void)
{
    static unsigned target, phase_target = 3;
    static int configured, active;
    static unsigned frames;
    static Uint64 start;
    static u16 start_frame;
    static u32 start_clock;
    const char *s;
    u32 state, clock;
    u16 phase, frame;
    extern unsigned long long g_pixels;
    static unsigned long long start_pixels;
    if (!configured) {
        configured = 1;
        s = getenv("RR_PERF_FRAMES");
        if (s) target = (unsigned)strtoul(s, NULL, 10);
        s = getenv("RR_PERF_PHASE");
        if (s) phase_target = (unsigned)strtoul(s, NULL, 10);
    }
    if (!target) return;
    __builtin_memcpy(&state, RAM + 0x1D34F8, sizeof state);
    __builtin_memcpy(&phase, RAM + 0x1D9060, sizeof phase);
    __builtin_memcpy(&frame, RAM + 0x173310, sizeof frame);
    __builtin_memcpy(&clock, RAM + 0x12CD20, sizeof clock);
    if (!active && state == 1 && phase == phase_target) {
        active = 1;
        start = SDL_GetPerformanceCounter();
        start_frame = frame;
        start_clock = clock;
        start_pixels = g_pixels;
        printf("race probe start: state=%u phase=%u game_frame=%u clock=%u\n",
               state, (unsigned)phase, (unsigned)frame, clock);
        fflush(stdout);
        return;
    }
    if (!active) return;
    if (++frames != target && state == 1 && phase == phase_target) return;
    double elapsed = (SDL_GetPerformanceCounter() - start) /
                     (double)SDL_GetPerformanceFrequency();
    printf("race probe: state=%u phase=%u seconds=%.3f swaps=%u fps=%.3f "
           "game_updates=%u clock_ticks=%u pixels=%llu complete=%d\n",
           state, (unsigned)phase, elapsed, frames, frames / elapsed,
           (unsigned)(u16)(frame - start_frame),
           start_clock - clock, g_pixels - start_pixels, frames == target);
    fflush(stdout);
    { void report(int); report(0); }
}

"""
assert code.count(anchor) == 1, "unsupported video.c: expected device metrics hook"
needle = "    trace_frame(begin, presented);"
assert code.count(needle) == 1
code = code.replace(anchor, probe + anchor).replace(needle, needle + "\n    trace_race();")
video.write_text(code)
