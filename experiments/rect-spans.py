#!/usr/bin/env python3
"""Optimize exact native bulk fills and rectangular spans, including owner state."""
from pathlib import Path
import argparse
p=argparse.ArgumentParser(description=__doc__)
p.add_argument("gpu",type=Path)
a=p.parse_args()
s=a.gpu.read_text()
def change(old,new):
    global s
    assert s.count(old)==1,old
    s=s.replace(old,new)

change("static void draw_rect(u32 op)",r"""/* The callers prove a single in-bounds physical VRAM row. A bulk write
 * is one writer epoch; address wrapping is split into contiguous spans. */
static inline void fill_vram_span(int x,int y,int n,u16 c)
{
    u16 *dst=VRAM+(y<<10)+x;
    for(int i=0;i<n;i++)dst[i]=c;
    if(rr_gpu_active){
        u16 *owners=rr_gpu_owners+(y<<10)+x;
        if(!rr_gpu_owner)memset(owners,0,(size_t)n*sizeof *owners);
        else for(int i=0;i<n;i++)owners[i]=rr_gpu_owner;
        u32 *tiles=rr_gpu_tiles+(y>>5)*32;
        for(int tile=x>>5,last=(x+n-1)>>5;tile<=last;tile++)tiles[tile]=rr_gpu_epoch;
    }
}
static void draw_rect(u32 op)""")
change("""    const struct tex_sampler sampler = tex_setup(texpage, clut);
    for (j = 0; j < h; j++)""",r"""    if(!tex&&!semi&&!mask_test){
        int left=x>draw_x0?x:draw_x0, top=y>draw_y0?y:draw_y0;
        int right=x+w-1<draw_x1?x+w-1:draw_x1, bottom=y+h-1<draw_y1?y+h-1:draw_y1;
        if(left<0)left=0;if(top<0)top=0;
        if(right>1023)right=1023;if(bottom>511)bottom=511;
        if(left<=right&&top<=bottom){
            int span=right-left+1;
            u16 color=to15(col)|(mask_set?0x8000:0);
            for(j=top;j<=bottom;j++)fill_vram_span(left,j,span,color);
            g_pixels+=(unsigned)span*(unsigned)(bottom-top+1);
        }
        return;
    }
    const struct tex_sampler sampler = tex_setup(texpage, clut);
    /* Clipped texture sampling still runs in the original loop below so
     * transparent/hit counters stay exact, even outside the draw area. */
    if(tex&&!mask_test&&x>=0&&y>=0&&x+w<=1024&&y+h<=512&&x>=draw_x0&&y>=draw_y0&&
       x+w-1<=draw_x1&&y+h-1<=draw_y1){
        unsigned count=0;
        for(j=0;j<h;j++){
            const int yy=y+j;
            u16 *dst=VRAM+(yy<<10),*owners=rr_gpu_owners+(yy<<10);
            u32 touched=0;
            for(i=0;i<w;i++){
                u16 t;
                if(!tex_lookup(bu+i,bv+j,&sampler,&t))continue;
                int xx=x+i;
                if(semi&&(t&0x8000))t=blend(dst[xx],t,mode);
                dst[xx]=t|(mask_set?0x8000:0);
                if(rr_gpu_active){owners[xx]=rr_gpu_owner;touched|=1u<<(xx>>5);}
                count++;
            }
            u32 *tiles=rr_gpu_tiles+(yy>>5)*32;
            while(touched){
                unsigned tile=(unsigned)__builtin_ctz(touched);
                tiles[tile]=rr_gpu_epoch;
                touched&=touched-1;
            }
        }
        g_pixels+=count;
        return;
    }
    for (j = 0; j < h; j++)""")
change("""        int i, j;
        for (j = 0; j < h; j++)
            for (i = 0; i < w; i++)
                vram_put(x + i, y + j, to15(fifo[0]));""",r"""        if(w){
            const u16 color=to15(fifo[0]);
            const int first=w<1024-x?w:1024-x;
            for(int j=0;j<h;j++){
                int yy=(y+j)&511;
                fill_vram_span(x,yy,first,color);
                if(first<w)fill_vram_span(0,yy,w-first,color);
            }
        }""")
a.gpu.write_text(s)
