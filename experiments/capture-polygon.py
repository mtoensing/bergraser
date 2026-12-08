#!/usr/bin/env python3
"""Inject a single, opt-in GPU replay fixture capture in a private M0 tree.

The fixture contains original texture data from the user's running game.
Use a private on-device temporary directory; never commit/share the fixture.
"""
import argparse
from pathlib import Path

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("gpu", type=Path)
args = p.parse_args()
text = args.gpu.read_text()
needle = "    if (minx > maxx || miny > maxy) return;"
capture = r"""
    /* RR_GPU_FIXTURE is only enabled in a disposable diagnostic build. */
    {
        static int checked, captured;
        static const char *path;
        if (!checked) {
            checked = 1;
            path = getenv("RR_GPU_FIXTURE");
        }
        if (path && !captured && textured && !semi && !mask_set && !mask_test
                && area >= 2048) {
            u16 phase;
            __builtin_memcpy(&phase, RAM + 0x1D9060, sizeof phase);
            if (phase == 3 && a.x >= draw_x0 && b.x >= draw_x0 && c.x >= draw_x0
                    && a.y >= draw_y0 && b.y >= draw_y0 && c.y >= draw_y0
                    && maxx <= draw_x0 + 300 && maxy <= draw_y0 + 220) {
                FILE *out = fopen(path, "wb");
                if (out) {
                    const s32 info[] = {
                        1, draw_x0, draw_y0, draw_x1, draw_y1, (s32)tp, (s32)clut,
                        tw_mx, tw_my, tw_ox, tw_oy,
                        a.x, a.y, a.u, a.v, a.r, a.g, a.b,
                        b.x, b.y, b.u, b.v, b.r, b.g, b.b,
                        c.x, c.y, c.u, c.v, c.r, c.g, c.b
                    };
                    if (fwrite(info, sizeof info, 1, out) == 1
                            && fwrite(VRAM, sizeof VRAM, 1, out) == 1) {
                        captured = 1;
                        printf("GPU fixture: opaque race polygon area=%ld depth=%u\n",
                               area, (tp >> 7) & 3);
                    }
                    fclose(out);
                }
            }
        }
    }
"""
assert text.count(needle) == 1, "apply after the exact triangle patch"
args.gpu.write_text(text.replace(needle, needle + "\n" + capture))
