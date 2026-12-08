/* Native draw jobs with immutable texture inputs. Each worker owns disjoint
 * 32-row bands including the corresponding VRAM/owner/tile metadata. */
#define SDL_MAIN_HANDLED
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "live-gpu.h"

enum {MAX_THREADS=4};
extern u16 VRAM[1024*512];
extern unsigned long long g_pixels;
extern unsigned long tex_empty,tex_full;
static SDL_Thread *workers[MAX_THREADS-1];
static SDL_mutex *lock;
static SDL_cond *wake,*all_done;
static SDL_atomic_t next_band;
static int generation,quit,working, worker_count, reverse;
static const struct rr_native_triangle *batch;
static int batch_count,top_row,bottom_row;
static unsigned long counts[MAX_THREADS][3];
unsigned long rr_parallel_occluded;

static inline int extent(long w,int dx,int width,int *lo,int *hi)
{
    if(w<0){
        if(dx<=0)return 0;
        long n=(-w+dx-1)/dx;
        if(n>*hi)return 0;
        if(n>*lo)*lo=(int)n;
    }else if(dx<0&&w+(long)dx*width<0){
        long n=w/-dx;
        if(n<*lo)return 0;
        if(n<*hi)*hi=(int)n;
    }
    return 1;
}
static inline u16 sample(unsigned x,unsigned y,int px,int py,int cx,int cy,int depth)
{
    const u16 *row=VRAM+((py+y)<<10);
    if(depth==0){
        unsigned index=(row[(px+(x>>2))&1023u]>>((x&3u)<<2))&15u;
        return VRAM[(cy<<10)|((cx+index)&1023u)];
    }
    if(depth==1){
        unsigned index=(row[(px+(x>>1))&1023u]>>((x&1u)<<3))&255u;
        return VRAM[(cy<<10)|((cx+index)&1023u)];
    }
    return row[(px+x)&1023u];
}
static inline unsigned limit31(unsigned x){return x<31u?x:31u;}

static void render(const struct rr_native_triangle *t,int start,int stop,
                   unsigned long *full,unsigned long *empty,unsigned long *occluded,u32 *seen)
{
    const struct rr_vertex a=t->points[0],b=t->points[1],c=t->points[2];
    int miny=t->miny>start?t->miny:start;
    int maxy=t->maxy<stop?t->maxy:stop;
    int minx=t->minx,width=t->maxx-minx;
    if(miny>maxy)return;

    const int dx0=a.y-b.y,dx1=b.y-c.y,dx2=c.y-a.y;
    const int dy0=b.x-a.x,dy1=c.x-b.x,dy2=a.x-c.x;
    long row0=(long)dy0*(miny-a.y)+(long)dx0*(minx-a.x);
    long row1=(long)dy1*(miny-b.y)+(long)dx1*(minx-b.x);
    long row2=(long)dy2*(miny-c.y)+(long)dx2*(minx-c.x);
    const int depth=(t->tp>>7)&3,px=(t->tp&15)*64,py=(t->tp&16)*16;
    const int cx=(t->clut&63)*16,cy=(t->clut>>6)&511;
    const u64 unit=(u64)1<<48;
    const u64 reciprocal=(unit+t->area-1)/t->area;
    const int flat=a.r==b.r&&a.r==c.r&&a.g==b.g&&a.g==c.g&&a.b==b.b&&a.b==c.b;
    const int neutral=flat&&a.r==128&&a.g==128&&a.b==128;
    const int ownership=rr_gpu_active;
    #define CHANNEL(field) (dx1*a.field+dx2*b.field+dx0*c.field)
    const int du=CHANNEL(u),dv=CHANNEL(v),dr=CHANNEL(r),dg=CHANNEL(g),db=CHANNEL(b);
    #undef CHANNEL
    /* Multiplication in the same unsigned 64-bit ring is distributive.
     * Starting a new row from the exact numerator preserves all quotients. */
    const u64 step_u=(u64)du*reciprocal,step_v=(u64)dv*reciprocal,
              step_r=(u64)dr*reciprocal,step_g=(u64)dg*reciprocal,step_b=(u64)db*reciprocal;
    const unsigned xmask=255u&~(t->mx*8u),ymask=255u&~(t->my*8u);
    const unsigned xbits=(unsigned)(t->mx&t->ox)*8u,ybits=(unsigned)(t->my&t->oy)*8u;
    const u32 epoch=rr_gpu_epoch;
    int opaque=0;
    if(seen&&depth==0){
        /* Texture and CLUT reads are immutable for this entire batch. All
         * palette words nonzero proves no texture sample can be transparent. */
        const u16 *pal=VRAM+(cy<<10)+cx;
        opaque=1;
        for(int i=0;i<16;i++)if(!pal[i]){opaque=0;break;}
    }
    for(int y=miny;y<=maxy;y++,row0+=dy0,row1+=dy1,row2+=dy2){
        int lo=0,hi=width;
        if(!extent(row0,dx0,width,&lo,&hi)||!extent(row1,dx1,width,&lo,&hi)||
           !extent(row2,dx2,width,&lo,&hi))continue;
        long w0=row0+lo*dx0,w1=row1+lo*dx1,w2=row2+lo*dx2;
        #define START(field) (w1*a.field+w2*b.field+w0*c.field)
        u64 u=(u64)START(u)*reciprocal,v=(u64)START(v)*reciprocal,
            r=(u64)START(r)*reciprocal,g=(u64)START(g)*reciprocal,bl=(u64)START(b)*reciprocal;
        #undef START
        u16 *dst=VRAM+(y<<10),*owners=rr_gpu_owners+(y<<10);
        u32 touched=0;
        u32 *covered=seen?seen+(y-start)*32:NULL;
        for(int x=minx+lo;x<=minx+hi;x++,u+=step_u,v+=step_v,r+=step_r,g+=step_g,bl+=step_b){
            unsigned tile=(unsigned)x>>5,bit=1u<<(x&31);
            const int covered_before=covered&&(covered[tile]&bit)!=0;
            if(covered_before&&opaque){(*full)++;(*occluded)++;continue;}
            unsigned tu=((unsigned)(u>>48)&xmask)|xbits;
            unsigned tv=((unsigned)(v>>48)&ymask)|ybits;
            u16 color=sample(tu,tv,px,py,cx,cy,depth);
            if(!color){(*empty)++;continue;}
            (*full)++;
            if(covered_before){(*occluded)++;continue;}
            if(covered)covered[tile]|=bit;
            if(!neutral){
                unsigned cr=flat?(unsigned)a.r:(unsigned)(r>>48);
                unsigned cg=flat?(unsigned)a.g:(unsigned)(g>>48);
                unsigned cb=flat?(unsigned)a.b:(unsigned)(bl>>48);
                color=(color&32768u)|limit31((color&31u)*cr>>7)|
                    (limit31(((color>>5)&31u)*cg>>7)<<5)|
                    (limit31(((color>>10)&31u)*cb>>7)<<10);
            }
            dst[x]=color;
            if(ownership){owners[x]=t->owner;touched|=1u<<tile;}
        }
        u32 *tiles=rr_gpu_tiles+(y>>5)*32;
        while(touched){
            unsigned tile=(unsigned)__builtin_ctz(touched);
            tiles[tile]=epoch;
            touched&=touched-1;
        }
    }
}

static void run(int id)
{
    unsigned long full=0,empty=0,occluded=0;
    u32 seen[32*32];
    for(;;){
        int y=top_row+32*SDL_AtomicAdd(&next_band,1);
        if(y>bottom_row)break;
        int stop=y+31<bottom_row?y+31:bottom_row;
        if(reverse){
            memset(seen,0,sizeof seen);
            for(int i=batch_count-1;i>=0;i--)
                if(batch[i].miny<=stop&&batch[i].maxy>=y)
                    render(&batch[i],y,stop,&full,&empty,&occluded,seen);
        }else for(int i=0;i<batch_count;i++)
            if(batch[i].miny<=stop&&batch[i].maxy>=y)
                render(&batch[i],y,stop,&full,&empty,&occluded,NULL);
    }
    counts[id][0]=full;counts[id][1]=empty;counts[id][2]=occluded;
}
static int worker(void *arg)
{
    int id=(int)(intptr_t)arg, seen=0;
    SDL_LockMutex(lock);
    for(;;){
        while(!quit&&seen==generation)SDL_CondWait(wake,lock);
        if(quit)break;
        seen=generation;
        SDL_UnlockMutex(lock);
        run(id);
        SDL_LockMutex(lock);
        if(--working==0)SDL_CondSignal(all_done);
    }
    SDL_UnlockMutex(lock);
    return 0;
}
void rr_parallel_close(void)
{
    if(lock&&wake){
        SDL_LockMutex(lock);quit=1;SDL_CondBroadcast(wake);SDL_UnlockMutex(lock);
    }
    for(int i=0;i<worker_count;i++)SDL_WaitThread(workers[i],NULL);
    worker_count=0;
    if(all_done)SDL_DestroyCond(all_done);
    if(wake)SDL_DestroyCond(wake);
    if(lock)SDL_DestroyMutex(lock);
    lock=NULL;wake=all_done=NULL;
}
int rr_parallel_init(int total)
{
    if(total<2||total>MAX_THREADS)return 0;
    lock=SDL_CreateMutex();wake=SDL_CreateCond();all_done=SDL_CreateCond();
    if(!lock||!wake||!all_done){rr_parallel_close();return 0;}
    quit=0;generation=0;rr_parallel_occluded=0;
    const char *opt=getenv("RR_NATIVE_REVERSE");
    reverse=opt&&strcmp(opt,"1")==0;
    for(int i=1;i<total;i++){
        workers[i-1]=SDL_CreateThread(worker,"Bergraser native raster",(void*)(intptr_t)i);
        if(!workers[i-1]){rr_parallel_close();return 0;}
        worker_count++;
    }
    printf("native parallel CPU raster active: %d threads\n",total);
    return 1;
}
int rr_parallel_draw(const struct rr_native_triangle *items,int n,int top,int bottom)
{
    if(!worker_count)return 0;
    SDL_LockMutex(lock);
    batch=items;batch_count=n;top_row=top&~31;bottom_row=bottom;
    SDL_AtomicSet(&next_band,0);working=worker_count;generation++;
    SDL_CondBroadcast(wake);SDL_UnlockMutex(lock);
    run(0);
    SDL_LockMutex(lock);
    while(working)SDL_CondWait(all_done,lock);
    SDL_UnlockMutex(lock);
    unsigned long full=0,empty=0;
    for(int i=0;i<=worker_count;i++){
        full+=counts[i][0];empty+=counts[i][1];rr_parallel_occluded+=counts[i][2];
    }
    g_pixels+=full;tex_full+=full;tex_empty+=empty;
    return 1;
}
