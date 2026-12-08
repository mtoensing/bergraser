#!/usr/bin/env python3
"""Verify two native triangle paths against the same game commands and VRAM.

Use only an ignored disposable runtime tree. No dumps or game data are written.
"""
import argparse
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument("scalar",type=Path)
p.add_argument("spans",type=Path)
a=p.parse_args()
base=a.scalar.read_text()
new=a.spans.read_text()
start=base.index("static void tri(struct vtx")
end=base.index("/* --- the command queue",start)
chunk=new[new.index("static inline int constrain_span"):new.index("/* --- the command queue")]
chunk=chunk.replace("static void tri(struct vtx","static void tri_span(struct vtx",1)
scalar=base[start:end].replace("static void tri(struct vtx","static void tri_scalar(struct vtx",1)
wrapper=r'''
static void tri(struct vtx a,struct vtx b,struct vtx c,
                int textured,int shaded,int semi,int mode,u32 tp,u32 clut)
{
    static unsigned checked;
    if((LH(0x801D34F8u)&65535u)!=1||(LH(0x801D9060u)&65535u)!=3){
        tri_scalar(a,b,c,textured,shaded,semi,mode,tp,clut);return;
    }
    int x0=a.x,x1=a.x,y0=a.y,y1=a.y;
    if(b.x<x0)x0=b.x;if(c.x<x0)x0=c.x;
    if(b.x>x1)x1=b.x;if(c.x>x1)x1=c.x;
    if(b.y<y0)y0=b.y;if(c.y<y0)y0=c.y;
    if(b.y>y1)y1=b.y;if(c.y>y1)y1=c.y;
    if(x0<draw_x0)x0=draw_x0;if(x1>draw_x1)x1=draw_x1;
    if(y0<draw_y0)y0=draw_y0;if(y1>draw_y1)y1=draw_y1;
    if(x0>x1||y0>y1)return;
    const int w=x1-x0+1,h=y1-y0+1;
    static u16 before[1024*512],scalar[1024*512];
    for(int y=0;y<h;y++)memcpy(before+y*w,VRAM+(y0+y)*1024+x0,w*sizeof(*before));
    unsigned long long start=g_pixels;
    unsigned long e0=tex_empty,f0=tex_full;
    tri_scalar(a,b,c,textured,shaded,semi,mode,tp,clut);
    unsigned long long expected=g_pixels;
    unsigned long exp_empty=tex_empty,exp_full=tex_full;
    for(int y=0;y<h;y++){
        u16 *row=VRAM+(y0+y)*1024+x0;
        memcpy(scalar+y*w,row,w*sizeof(*scalar));
        memcpy(row,before+y*w,w*sizeof(*before));
    }
    g_pixels=start;tex_empty=e0;tex_full=f0;
    tri_span(a,b,c,textured,shaded,semi,mode,tp,clut);
    int equal=g_pixels==expected&&tex_empty==exp_empty&&tex_full==exp_full;
    int bad_x=-1,bad_y=-1;
    for(int y=0;y<h&&equal;y++){
        const u16 *row=VRAM+(y0+y)*1024+x0;
        for(int x=0;x<w;x++)if(row[x]!=scalar[y*w+x]){equal=0;bad_x=x0+x;bad_y=y0+y;break;}
    }
    if(!equal){
        fprintf(stderr,"SPAN MISMATCH triangle=%u expected=%llu actual=%llu xy=%d,%d "
                "p=%d,%d %d,%d %d,%d clip=%d,%d..%d,%d\n",checked,expected-start,g_pixels-start,
                bad_x,bad_y,a.x,a.y,b.x,b.y,c.x,c.y,x0,y0,x1,y1);
        fflush(stderr);
        exit(23);
    }
    if(++checked%100000==0){
        printf("live triangle parity: %u exact CPU/span matches\n",checked);
        fflush(stdout);
    }
}

'''
a.scalar.write_text(base.replace('#include <stdlib.h>','#include <stdlib.h>\n#include <string.h>')
                    .replace(base[start:end],scalar+chunk+wrapper))
