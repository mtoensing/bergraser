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
static int frame_time_order(const void *p, const void *q)
{
    Uint64 a=*(const Uint64 *)p, b=*(const Uint64 *)q;
    return (a>b)-(a<b);
}

static void trace_race(void)
{
    static unsigned target, phase_target = 3;
    static int configured, active;
    static unsigned frames;
    static Uint64 start,last,interval[4000];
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
        start = last = SDL_GetPerformanceCounter();
        start_frame = frame;
        start_clock = clock;
        start_pixels = g_pixels;
        printf("race probe start: state=%u phase=%u game_frame=%u clock=%u\n",
               state, (unsigned)phase, (unsigned)frame, clock);
        fflush(stdout);
        return;
    }
    if (!active) return;
    Uint64 now=SDL_GetPerformanceCounter();
    if(frames<sizeof interval/sizeof *interval)interval[frames]=now-last;
    last=now;
    if (++frames != target && state == 1 && phase == phase_target) return;
    double frequency=(double)SDL_GetPerformanceFrequency();
    double elapsed = (now - start) / frequency;
    printf("race probe: state=%u phase=%u seconds=%.3f swaps=%u fps=%.3f "
           "game_updates=%u clock_ticks=%u pixels=%llu complete=%d\n",
           state, (unsigned)phase, elapsed, frames, frames / elapsed,
           (unsigned)(u16)(frame - start_frame),
           start_clock - clock, g_pixels - start_pixels, frames == target);
    if(frames&&frames<=sizeof interval/sizeof *interval){
        unsigned over60=0;
        for(unsigned i=0;i<frames;i++)if(interval[i]*60>frequency)over60++;
        qsort(interval,frames,sizeof *interval,frame_time_order);
        printf("race frame intervals: p50_ms=%.3f p95_ms=%.3f p99_ms=%.3f max_ms=%.3f over_16.667ms=%u/%u\n",
               interval[(frames-1)*50/100]*1000.0/frequency,
               interval[(frames-1)*95/100]*1000.0/frequency,
               interval[(frames-1)*99/100]*1000.0/frequency,
               interval[frames-1]*1000.0/frequency,over60,frames);
    }
    if(getenv("RR_PERF_HASH")){
        extern u16 VRAM[1024*512];
        u64 hash=0xcbf29ce484222325ULL;
        for(unsigned i=0;i<1024*512;i++)hash=(hash^VRAM[i])*0x100000001b3ULL;
        printf("race endpoint native VRAM digest: %016llx\n",(unsigned long long)hash);
    }
    fflush(stdout);
    { void report(int); report(0); }
}

"""
assert code.count(anchor) == 1, "unsupported video.c: expected device metrics hook"
needle = "    trace_frame(begin, presented);"
assert code.count(needle) == 1
code = code.replace(anchor, probe + anchor).replace(needle, needle + "\n    trace_race();")
video.write_text(code)
