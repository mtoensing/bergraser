/* Compare four concurrent bands with an independent scalar reference. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../experiments/live-gpu.h"
enum {N=820, LEN=1024*512};
u16 VRAM[LEN],rr_gpu_owners[LEN],rr_gpu_owner;
u32 rr_gpu_tiles[32*16],rr_gpu_epoch=21;
int rr_gpu_active;
unsigned long long g_pixels;
unsigned long tex_empty,tex_full;
extern unsigned long rr_parallel_occluded;
static u16 expected[LEN], expected_owner[LEN];
static u32 expected_tiles[32*16];
static unsigned long exp_empty,exp_full;
static struct rr_native_triangle t[N];
static u32 seed=88127461;
static u32 rnd(void){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;}
static int max(int a,int b){return a>b?a:b;}
static int min(int a,int b){return a<b?a:b;}
static long edge(struct rr_vertex a,struct rr_vertex b,int x,int y)
{
    return (long)(b.x-a.x)*(y-a.y)-(long)(b.y-a.y)*(x-a.x);
}
static u16 read_word(int x,int y){return expected[((y&511)<<10)|(x&1023)];}
static void scalar(struct rr_native_triangle *p)
{
    struct rr_vertex a=p->points[0],b=p->points[1],c=p->points[2];
    for(int y=p->miny;y<=p->maxy;y++)for(int x=p->minx;x<=p->maxx;x++){
        long w0=edge(a,b,x,y),w1=edge(b,c,x,y),w2=edge(c,a,x,y);
        if(w0<0||w1<0||w2<0)continue;
        #define DIV(ch) ((w1*a.ch+w2*b.ch+w0*c.ch)/p->area)
        int u=DIV(u),v=DIV(v),r=DIV(r),g=DIV(g),bl=DIV(b);
        #undef DIV
        u=((u&~(p->mx*8))|((p->mx&p->ox)*8))&255;
        v=((v&~(p->my*8))|((p->my&p->oy)*8))&255;
        int px=(p->tp&15)*64,py=(p->tp&16)*16,depth=(p->tp>>7)&3;
        int cx=(p->clut&63)*16,cy=(p->clut>>6)&511;
        u16 color;
        if(depth==0)color=read_word(cx+((read_word(px+(u>>2),py+v)>>((u&3)*4))&15),cy);
        else if(depth==1)color=read_word(cx+((read_word(px+(u>>1),py+v)>>((u&1)*8))&255),cy);
        else color=read_word(px+u,py+v);
        if(!color){exp_empty++;continue;}
        color=(color&32768)|min(31,(color&31)*r>>7)|
              (min(31,((color>>5)&31)*g>>7)<<5)|(min(31,((color>>10)&31)*bl>>7)<<10);
        expected[(y<<10)|x]=color;
        expected_owner[(y<<10)|x]=p->owner;
        expected_tiles[(y>>5)*32+(x>>5)]=rr_gpu_epoch;
        exp_full++;
    }
}
int main(void)
{
    for(int i=0;i<LEN;i++){u32 v=rnd();expected[i]=VRAM[i]=(v&31)?v>>16:0;}
    for(int i=0;i<N;i++){
        struct rr_native_triangle *p=&t[i];
        int x=(int)(rnd()%320)-20,y=(int)(rnd()%220)-20;
        for(int j=0;j<3;j++){
            struct rr_vertex *v=&p->points[j];
            v->x=x+(int)(rnd()%100);v->y=y+(int)(rnd()%100);
            v->u=rnd()&255;v->v=rnd()&255;
            v->r=rnd()&255;v->g=rnd()&255;v->b=rnd()&255;
            if(i%3==0)v->r=v->g=v->b=128;
        }
        p->area=edge(p->points[0],p->points[1],p->points[2].x,p->points[2].y);
        if(p->area<=0){
            struct rr_vertex q=p->points[1];p->points[1]=p->points[2];p->points[2]=q;
            p->area=-p->area;
        }
        if(!p->area){i--;continue;}
        struct rr_vertex a=p->points[0],b=p->points[1],c=p->points[2];
        p->minx=max(0,min(a.x,min(b.x,c.x)));p->maxx=min(319,max(a.x,max(b.x,c.x)));
        p->miny=max(0,min(a.y,min(b.y,c.y)));p->maxy=min(239,max(a.y,max(b.y,c.y)));
        p->tp=16|(rnd()&15)|((i&3)<<7);p->clut=(480<<6)|(rnd()&63);
        p->mx=rnd()&31;p->my=rnd()&31;p->ox=rnd()&31;p->oy=rnd()&31;
        p->owner=i+1;
        scalar(p);
    }
    rr_gpu_active=1;
    assert(rr_parallel_init(4));
    assert(rr_parallel_draw(t,N,0,239));
    rr_parallel_close();
    assert(g_pixels==exp_full&&tex_full==exp_full&&tex_empty==exp_empty);
    assert(memcmp(VRAM,expected,sizeof expected)==0);
    assert(memcmp(rr_gpu_owners,expected_owner,sizeof expected_owner)==0);
    assert(memcmp(rr_gpu_tiles,expected_tiles,sizeof expected_tiles)==0);
    if(getenv("RR_NATIVE_REVERSE"))assert(rr_parallel_occluded>0);
    printf("4-core native raster: %d exact overlapping polygons, %llu writes, %lu transparent, %lu occluded\n",
           N,g_pixels,tex_empty,rr_parallel_occluded);
    return 0;
}
