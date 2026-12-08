#!/usr/bin/env python3
"""Add a disposable exact Galaxian boot/timer/I/O probe to private M0 sources."""
import argparse
from pathlib import Path

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("m0", type=Path)
args = p.parse_args()
video = args.m0 / "video.c"
code = video.read_text()
needle = "int video_init(void)\n{\n    SDL_SetMainReady();"
video_probe = r"""
static Uint64 boot_start;
static void trace_loading_game(Uint64 present_begin, Uint64 presented,
                               Uint64 finished)
{
    static unsigned swaps, first_swaps, first_frame, logged;
    static Uint64 first_ticks, total_present, total_pace, first_present, first_pace;
    extern unsigned long long rr_cd_fetch_ns;
    extern unsigned long cd_sectors_served, cd_sectors_missing;
    extern unsigned long g_vblanks;
    u16 state;
    u32 active, game, frame;
    swaps++;
    total_present += presented - present_begin;
    total_pace += finished - presented;
    __builtin_memcpy(&state, RAM + 0x1D34F8, sizeof state);
    __builtin_memcpy(&active, RAM + 0x12CFB0, sizeof active);
    __builtin_memcpy(&game, RAM + 0x173148, sizeof game);
    if (game && PHYS(game) <= 0x200000u - sizeof frame)
        __builtin_memcpy(&frame, RAM + PHYS(game), sizeof frame);
    else
        frame = 0;
    double frequency = (double)SDL_GetPerformanceFrequency();
    if (!first_ticks && state == 0 && active == 1 && frame >= 60) {
        first_swaps = swaps;
        first_frame = frame;
        first_ticks = finished;
        first_present = total_present;
        first_pace = total_pace;
        printf("galaxian start frame=%u swaps=%u wall=%.4f\n",
               frame, swaps, (finished - boot_start) / frequency);
    }
    if (first_ticks && !logged && state == 0 && active == 1 &&
            frame >= first_frame + 360) {
        unsigned delta = swaps - first_swaps;
        double seconds = (finished - first_ticks) / frequency;
        printf("galaxian fixed window: frames=%u-%u updates=%u swaps=%u "
               "seconds=%.4f fps=%.3f game_hz=%.3f game_seconds=%.4f "
               "present_ms=%.3f wait_ms=%.3f\n",
               first_frame, frame, frame - first_frame, delta, seconds,
               delta / seconds, (frame - first_frame) / seconds,
               (frame - first_frame) / 60.0,
               (total_present - first_present) * 1000.0 / frequency / delta,
               (total_pace - first_pace) * 1000.0 / frequency / delta);
        logged = 1;
    }
    if (state == 3 && first_ticks) {
        printf("first title frame: wall=%.4f swaps=%u last_galaxian_frame=%u "
               "cd_sectors=%lu cd_missing=%lu disc_fetch_ms=%.3f vblanks=%lu\n",
               (finished - boot_start) / frequency, swaps, frame,
               cd_sectors_served, cd_sectors_missing, rr_cd_fetch_ns / 1e6,
               g_vblanks);
        fflush(stdout);
        { void report(int); report(0); }
    }
}

"""
assert code.count(needle) == 1
code = code.replace(needle, video_probe + needle + "\n    boot_start = SDL_GetPerformanceCounter();")
marker = "    trace_frame(begin, presented);"
assert code.count(marker) == 1
video.write_text(code.replace(marker, marker + "\n    trace_loading_game(begin, presented, SDL_GetPerformanceCounter());"))

hw = args.m0 / "hw.c"
code = hw.read_text()
code = "#include <time.h>\n" + code
sig = "static void cd_fetch(u32 lba, u8 *out)"
assert code.count(sig) == 1
code = code.replace(sig, "static void cd_fetch_unprofiled(u32 lba, u8 *out)")
marker = "u8 RAM[0x200000];"
profile = r"""
unsigned long long rr_cd_fetch_ns;
static void cd_fetch(u32 lba, u8 *out)
{
    struct timespec begin, finish;
    clock_gettime(CLOCK_MONOTONIC, &begin);
    cd_fetch_unprofiled(lba, out);
    clock_gettime(CLOCK_MONOTONIC, &finish);
    rr_cd_fetch_ns += (finish.tv_sec - begin.tv_sec) * 1000000000LL
                      + finish.tv_nsec - begin.tv_nsec;
}
"""
assert code.count(marker) == 1
hw.write_text(code.replace(marker, profile + "\n" + marker))
