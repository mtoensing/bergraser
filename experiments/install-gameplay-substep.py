#!/usr/bin/env python3
"""Wire the partial clock/motion spike into the pinned, private translation."""
import argparse
from pathlib import Path
import shutil
p=argparse.ArgumentParser(description=__doc__)
p.add_argument("runtime", type=Path)
p.add_argument("translation", type=Path)
a=p.parse_args()
here=Path(__file__).resolve().parent
for name in ("gameplay-rate.h","gameplay-substep.c"):
    shutil.copyfile(here/name,a.runtime/name)
game=a.translation.read_text()
def edit_function(game,name,edit):
    marker="u32 psx_"+name+"(u32 r_a0, u32 r_a1, u32 r_a2, u32 r_a3)\n{"
    assert game.count(marker)==1,name
    start=game.index(marker)+len(marker)
    end=game.index("\n}\n",start)
    return game[:start]+edit(game[start:end])+game[end:]
def replace(s,before,after):
    assert s.count(before)==1,before
    return s.replace(before,after)
def race(s):
    s="\n    rr_substep_begin();"+s
    for label in ("80015150","80015308"):
        s=replace(s,"    r_v0 = r_v0 + -1;\nL_"+label+":;",
                    "    r_v0 = rr_substep_clock(r_v0);\nL_"+label+":;")
    return s
def motion(s):
    for axis,slot in ((0,40),(1,48)):
        s=replace(s,"    r_v0 = r_v0 + r_v1;\n    SW(g_sp + "+str(slot)+", r_v0);",
                    "    r_v0 = rr_substep_motion(r_s1, "+str(axis)+", r_v0) + r_v1;\n"
                    "    SW(g_sp + "+str(slot)+", r_v0);")
    s=replace(s,"    r_v1 = r_v1 + r_v0;\n    SW(g_sp + 44, r_v1);",
                "    r_v1 = rr_substep_motion(r_s1, 2, r_v1) + r_v0;\n    SW(g_sp + 44, r_v1);")
    s=replace(s,"    r_v0 = r_v0 + 12;\n    cond = ((s32)r_v0 <= 0);",
                "    r_v0 = r_v0 + rr_substep_motion(r_s1, 3, 12);\n    cond = ((s32)r_v0 <= 0);")
    return s
game=edit_function(game,"st_race_main",race)
game=edit_function(game,"car_update_and_collide",motion)
game=replace(game,'#include "rt.h"', '#include "rt.h"\n'
             'void rr_substep_begin(void);\nu32 rr_substep_clock(u32);\n'
             'u32 rr_substep_motion(u32,unsigned,u32);')
a.translation.write_text(game)
