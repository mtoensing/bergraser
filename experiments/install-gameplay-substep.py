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
for name in ("gameplay-rate.h","gameplay-substep.c","race-deadline.h"):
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
    s=replace(s,"r_v0 = psx_func_80025268(r_a0, r_a1, r_a2, r_a3);",
                "r_v0 = rr_substep_ai(psx_func_80025268, r_a0, r_a1, r_a2, r_a3);")
    for label in ("80015150","80015308"):
        s=replace(s,"    r_v0 = r_v0 + -1;\nL_"+label+":;",
                    "    r_v0 = rr_substep_clock(r_v0);\nL_"+label+":;")
    for old,new,label in (
        ("r_v0 = r_v1 + 1;", "r_v0 = r_v1 + rr_substep_ref();", "80014C60"),
        ("r_v0 = r_v0 + -1;", "r_v0 = r_v0 - rr_substep_ref();", "80014E64"),
        ("r_v0 = r_v0 + 1;", "r_v0 = r_v0 + rr_substep_ref();", "80014FF0"),
        ("r_v0 = r_v0 + -1;", "r_v0 = r_v0 - rr_substep_ref();", "80015004"),
        ("r_a0 = r_a0 + 1;", "r_a0 = r_a0 + rr_substep_ref();", "8001532C"),
        ("r_v1 = r_v1 + 1;", "r_v1 = r_v1 + rr_substep_ref();", "80015344"),
    ):
        s=replace(s,"    "+old+"\nL_"+label+":;", "    "+new+"\nL_"+label+":;")
    return s
def motion(s):
    s=replace(s,"    r_s2 = r_s1 + 88;\n    if (cond) goto L_8001C5F4;",
                "    r_s2 = r_s1 + 88;\n    if (!rr_substep_mechanics()) goto L_8001C794;\n"
                "    if (cond) goto L_8001C5F4;")
    s=replace(s,"    r_v0 = psx_func_8001B374(r_a0, r_a1, r_a2, r_a3);",
                "    r_v0 = rr_substep_ref() ? psx_func_8001B374(r_a0, r_a1, r_a2, r_a3) : 0;")
    s=replace(s,"    r_v0 = psx_func_80032E30(r_a0, r_a1, r_a2, r_a3);",
                "    if (!rr_substep_ref()) goto L_8001CD70;\n"
                "    r_v0 = psx_func_80032E30(r_a0, r_a1, r_a2, r_a3);")
    s=replace(s,"L_8001CC14:;\n    CYCLES(9);",
                "L_8001CC14:;\n    if (!rr_substep_impact(r_s1)) goto L_8001CD70;\n    CYCLES(9);")
    s=replace(s,"    if (cond) goto L_8001C844;\n    CYCLES(2);\n    r_a1 = r_s1 + 0;",
                "    if (cond || !rr_substep_effect(r_s1)) goto L_8001C844;\n"
                "    CYCLES(2);\n    r_a1 = r_s1 + 0;")
    s=replace(s,"    r_v0 = r_v0 + 1;\n    cond = ((s32)r_v1 >= 0);\n    SH(r_s2 + 98, r_v0);",
                "    r_v0 = r_v0 + rr_substep_ref();\n    cond = ((s32)r_v1 >= 0);\n    SH(r_s2 + 98, r_v0);")
    s=replace(s,"    r_v0 = psx_func_8001BD9C(r_a0, r_a1, r_a2, r_a3);",
                "    r_v0 = psx_func_8001BD9C(r_a0, r_a1, r_a2, r_a3);\n"
                "    rr_substep_contact(r_v0);")
    for axis,slot in ((0,40),(1,48)):
        s=replace(s,"    r_v0 = r_v0 + r_v1;\n    SW(g_sp + "+str(slot)+", r_v0);",
                    "    r_v0 = rr_substep_motion(r_s1, "+str(axis)+", r_v0) + r_v1;\n"
                    "    SW(g_sp + "+str(slot)+", r_v0);")
    s=replace(s,"    r_v1 = r_v1 + r_v0;\n    SW(g_sp + 44, r_v1);",
                "    r_v1 = rr_substep_motion(r_s1, 2, r_v1) + r_v0;\n    SW(g_sp + 44, r_v1);")
    s=replace(s,"    r_v0 = r_v0 + 12;\n    cond = ((s32)r_v0 <= 0);",
                "    r_v0 = r_v0 + 12 * rr_substep_ref();\n    cond = ((s32)r_v0 <= 0);")
    return s
def camera(s):
    # This is the accumulated yaw easing, not the camera transform; keep
    # constructing the transform from the current real player position.
    return replace(s,"    SW(r_at + -15144, r_v0);\nL_8002BF7C:;",
                     "    if (!rr_substep_pace() || rr_substep_ref()) SW(r_at + -15144, r_v0);\n"
                     "L_8002BF7C:;")
game=edit_function(game,"func_8002BBA0",camera)
game=edit_function(game,"st_race_main",race)
game=edit_function(game,"car_update_and_collide",motion)
game=replace(game,'#include "rt.h"', '#include "rt.h"\n'
             'u32 rr_substep_ai(u32 (*)(u32,u32,u32,u32),u32,u32,u32,u32);\n'
             'int rr_substep_pace(void);\n'
             'void rr_substep_begin(void);\nu32 rr_substep_clock(u32);\n'
             'u32 rr_substep_motion(u32,unsigned,u32);\n'
             'int rr_substep_ref(void);\nint rr_substep_mechanics(void);\nvoid rr_substep_contact(u32);\n'
             'int rr_substep_impact(u32);\nint rr_substep_effect(u32);')
a.translation.write_text(game)

video=a.runtime/"video.c"
code=video.read_text()
anchor="    double target = hz;"
assert code.count(anchor)==1
code=replace(code,'#include "video_pace.h"', '#include "video_pace.h"\n#include "race-deadline.h"')
code=replace(code,anchor,anchor+"\n    int rr_substep_pace(void);\n"
    "    static int phase_lock=-1;\n"
    "    if(phase_lock<0)phase_lock=getenv(\"RR_PHASE_LOCK\")!=NULL;\n"
    "    const int race_60=target==30.0 && rr_substep_pace();\n"
    "    if(race_60)target=60.0;")
code=replace(code,"    next_frame += (Uint64)((double)freq / target);",
    "    Uint64 period=(Uint64)((double)freq / target);\n    next_frame+=period;")
code=replace(code,"    if (now > next_frame) { next_frame = now; return; }",
    "    if(now>next_frame){\n"
    "        next_frame=phase_lock&&race_60?rr_race_deadline(next_frame,now,period):now;\n"
    "        return;\n    }")
video.write_text(code)
