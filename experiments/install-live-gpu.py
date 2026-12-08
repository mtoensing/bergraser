#!/usr/bin/env python3
"""Wire the opt-in live-GPU experiment into a disposable M0 source copy."""
import argparse
from pathlib import Path
import shutil

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("m0", type=Path)
args = p.parse_args()
root = Path(__file__).resolve().parent
for name in ("live-gpu.c", "live-gpu.h", "native-gpu.c", "parallel-native.c"):
    shutil.copyfile(root / name, args.m0 / name)

def change(s, before, after):
    assert s.count(before) == 1, before
    return s.replace(before, after)

file = args.m0 / "gpu.c"
s = file.read_text()
s = change(s, '#include "rt.h"', '#include "rt.h"\n#include "live-gpu.h"')
s = change(s, "    VRAM[((y & 511) << 10) | (x & 1023)] = c;",
           "    VRAM[((y & 511) << 10) | (x & 1023)] = c;\n    rr_gpu_wr(x & 1023, y & 511);")
s = change(s, "    if (minx > maxx || miny > maxy) return;",
           """    if (minx > maxx || miny > maxy) return;
    if (rr_native_replaying) {
        rr_gpu_owner=rr_native_replay_owner;
    } else {
        const int safe = textured && !semi && !mask_set && !mask_test;
        if (safe && rr_native_active && area <= (1L<<20)) {
            struct rr_native_triangle t = {
                {{a.x,a.y,a.u,a.v,a.r,a.g,a.b},
                 {b.x,b.y,b.u,b.v,b.r,b.g,b.b},
                 {c.x,c.y,c.u,c.v,c.r,c.g,c.b}},
                minx,maxx,miny,maxy,(int)area,tp,clut,tw_mx,tw_my,tw_ox,tw_oy,0
            };
            if (rr_native_try(t)) return;
        }
        if (rr_native_count) rr_native_flush();
        rr_gpu_next();
        if (safe)
            rr_gpu_tri((struct rr_vertex){a.x,a.y,a.u,a.v,a.r,a.g,a.b},
                       (struct rr_vertex){b.x,b.y,b.u,b.v,b.r,b.g,b.b},
                       (struct rr_vertex){c.x,c.y,c.u,c.v,c.r,c.g,c.b},
                       tp, clut, tw_mx, tw_my, tw_ox, tw_oy);
    }""")
s = change(s, "/* --- the command queue", """void rr_native_replay(const struct rr_native_triangle *t)
{
    int saved[]={draw_x0,draw_x1,draw_y0,draw_y1,mask_set,mask_test,tw_mx,tw_my,tw_ox,tw_oy};
    draw_x0=t->minx;draw_x1=t->maxx;draw_y0=t->miny;draw_y1=t->maxy;
    mask_set=mask_test=0;
    tw_mx=t->mx;tw_my=t->my;tw_ox=t->ox;tw_oy=t->oy;
    struct vtx v[3];
    for(int i=0;i<3;i++){
        struct rr_vertex c=t->points[i];
        v[i]=(struct vtx){c.x,c.y,c.r,c.g,c.b,c.u,c.v};
    }
    tri(v[0],v[1],v[2],1,1,0,0,t->tp,t->clut);
    draw_x0=saved[0];draw_x1=saved[1];draw_y0=saved[2];draw_y1=saved[3];
    mask_set=saved[4];mask_test=saved[5];tw_mx=saved[6];tw_my=saved[7];
    tw_ox=saved[8];tw_oy=saved[9];
}

/* --- the command queue""")
s = change(s, "            dst[x] = col;", "            dst[x] = col;\n            rr_gpu_wr(x, y);")
s = change(s, "    gp0_words++;\n    if (img_left > 0) {",
           "    gp0_words++;\n    rr_gpu_next();\n    if (img_left > 0) {")
s = change(s, "    prim_count++;\n    if (op == 0x02)",
           """    prim_count++;
    if (rr_native_count && (op==0x02 || (op>=0x40 && op<=0xDF)))
        rr_native_flush();
    if (op == 0x02)""")
s = change(s, "u32 gpu_read_word(void)\n{", "u32 gpu_read_word(void)\n{\n    if (rr_native_count) rr_native_flush();")
s = change(s, "void gpu_gp1(u32 v)\n{", "void gpu_gp1(u32 v)\n{\n    if (rr_native_count) rr_native_flush();")
s = change(s, "void gpu_write_ppm(const char *path)\n{", "void gpu_write_ppm(const char *path)\n{\n    if (rr_native_count) rr_native_flush();")
s = change(s, "void gpu_write_vram(const char *path)\n{", "void gpu_write_vram(const char *path)\n{\n    if (rr_native_count) rr_native_flush();")
file.write_text(s)

file = args.m0 / "hw.c"
s = file.read_text()
s = change(s, '#include "rt.h"', '#include "rt.h"\n#include "live-gpu.h"')
s = change(s, "    if (g_draw_cost) {", "    if (rr_native_count) rr_native_flush();\n    if (g_draw_cost) {")
file.write_text(s)

file = args.m0 / "video.c"
s = file.read_text()
s = change(s, '#include <SDL2/SDL.h>', '#include <SDL2/SDL.h>\n#include "live-gpu.h"')
start = s.index('    window = SDL_CreateWindow("Ridge Racer",')
end = s.index("    /* Linear filtering", start)
s = s[:start] + """    const char *opt = getenv("RR_LIVE_GPU");
    if (opt && strcmp(opt, "1") == 0) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        window = SDL_CreateWindow("Ridge Racer experimental GPU",
                                  SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                  640,480,SDL_WINDOW_OPENGL);
        if (!window || !rr_gpu_init(window)) {
            if (window) SDL_DestroyWindow(window);
            window = NULL;
            fprintf(stderr, "live GPU unavailable; falling back to software VRAM presentation\\n");
        }
    }
    if (!window) {
""" + "".join("    " + line if line.strip() else line for line in s[start:end].splitlines(keepends=True)) + "    }\n" + s[end:]
s = change(s, "    return 1;\n}\n\n/* --- the controller",
           "    if (!rr_gpu_active) rr_native_init_threads();\n    return 1;\n}\n\n/* --- the controller")
s = change(s, "    if (!renderer) return;",
           """    if (rr_gpu_active) {
        rr_gpu_present(window, vram, x, y, w, h, mods_is_open());
        goto after_present;
    }
    if (!renderer) return;""")
s = change(s, "    SDL_RenderPresent(renderer);\n    poll_input();",
           "    SDL_RenderPresent(renderer);\nafter_present:\n    poll_input();")
s = change(s, "    if (window) SDL_DestroyWindow(window);\n    SDL_Quit();",
           "    if (rr_gpu_active) rr_gpu_close(); else rr_parallel_close();\n    if (window) SDL_DestroyWindow(window);\n    SDL_Quit();")
file.write_text(s)
