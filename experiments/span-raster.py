#!/usr/bin/env python3
"""Build a bit-exact scanline-span / interpolant stepping experiment."""
import argparse
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument("gpu",type=Path)
a=p.parse_args()
s=a.gpu.read_text()
before="static void tri(struct vtx a, struct vtx b, struct vtx c,"
assert s.count(before)==1
s=s.replace(before,"""static inline int constrain_span(long w, int dx, int width, int *lo, int *hi)
{
    if (w < 0) {
        if (dx <= 0) return 0;
        long k = (-w + dx - 1) / dx;
        if (k > *hi) return 0;
        if (k > *lo) *lo = (int)k;
    } else if (dx < 0 && w + (long)dx * width < 0) {
        long k = w / -dx;
        if (k < *lo) return 0;
        if (k < *hi) *hi = (int)k;
    }
    return 1;
}

"""+before)
before="""    for (y = miny; y <= maxy; y++, row0 += dy0, row1 += dy1, row2 += dy2) {
        long w0 = row0, w1 = row1, w2 = row2;
        u16 *dst = VRAM + (y << 10);
        int hit = 0;
        for (x = minx; x <= maxx; x++, w0 += dx0, w1 += dx1, w2 += dx2) {"""
after="""    const int width = maxx-minx;
    const int span = width >= 24;
    #define CHANNEL_EDGE(field) (dx1*a.field+dx2*b.field+dx0*c.field)
    const int du=CHANNEL_EDGE(u), dv=CHANNEL_EDGE(v), dr=CHANNEL_EDGE(r),
              dg=CHANNEL_EDGE(g), db=CHANNEL_EDGE(b);
    #undef CHANNEL_EDGE
    for (y = miny; y <= maxy; y++, row0 += dy0, row1 += dy1, row2 += dy2) {
        int lo=0, hi=width;
        if (span && (!constrain_span(row0,dx0,width,&lo,&hi) ||
                     !constrain_span(row1,dx1,width,&lo,&hi) ||
                     !constrain_span(row2,dx2,width,&lo,&hi))) continue;
        long w0 = row0 + (long)lo*dx0, w1 = row1 + (long)lo*dx1,
             w2 = row2 + (long)lo*dx2;
        #define CHANNEL_START(field) (w1*a.field+w2*b.field+w0*c.field)
        long nu=CHANNEL_START(u), nv=CHANNEL_START(v), nr=CHANNEL_START(r),
             ng=CHANNEL_START(g), nb=CHANNEL_START(b);
        #undef CHANNEL_START
        u16 *dst = VRAM + (y << 10);
        int hit = 0;
        for (x = minx+lo; x <= minx+hi; x++, w0 += dx0, w1 += dx1, w2 += dx2,
             nu+=du,nv+=dv,nr+=dr,ng+=dg,nb+=db) {"""
assert s.count(before)==1
s=s.replace(before,after)
s=s.replace('if ((w0 | w1 | w2) < 0) {','if (!span && (w0 | w1 | w2) < 0) {')
for field in ('u','v','r','g','b'):
    s=s.replace(f'tri_div(w1 * a.{field} + w2 * b.{field} + w0 * c.{field},',f'tri_div(n{field},')
a.gpu.write_text(s)
