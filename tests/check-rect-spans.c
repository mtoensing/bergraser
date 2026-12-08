/* Compile twice against the instrumented runtime gpu.c; diff all digests. */
#include <inttypes.h>
#include <stdio.h>
#include "gpu.c"

unsigned long gp0_words,gp1_cmds;
u16 rr_gpu_owners[1024*512],rr_gpu_owner,rr_native_replay_owner;
u32 rr_gpu_tiles[32*16],rr_gpu_epoch=1;
int rr_gpu_active=1,rr_native_active,rr_native_replaying,rr_native_count;
int rr_native_try(struct rr_native_triangle t) { (void)t; return 0; }
void rr_native_flush(void) {}
void rr_gpu_tri(struct rr_vertex a,struct rr_vertex b,struct rr_vertex c,
                u32 p,u32 k,int m,int n,int o,int q)
{ (void)a;(void)b;(void)c;(void)p;(void)k;(void)m;(void)n;(void)o;(void)q; }
void video_image(const u16 *p,int x,int y,int w,int h)
{ (void)p;(void)x;(void)y;(void)w;(void)h; }

static u32 rng=0xefbc1056u;
static u32 rnd(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
static u64 hash16(const u16 *array,int n){
    u64 sum=UINT64_C(0xcbf29ce484222325);
    for(int i=0;i<n;i++)sum=(sum^array[i])*UINT64_C(0x100000001b3);
    return sum;
}
static void rect(unsigned i)
{
    if(i%5==0){
        gpu_gp0(0x02000000u|(rnd()&0xffffffu));
        gpu_gp0(rnd());
        gpu_gp0(rnd()&0x01ff03ffu);
    }else{
        unsigned variation=i&31u,texture=variation&4u;
        int x=(int)(rnd()%1150)-60,y=(int)(rnd()%620)-60;
        gpu_gp0(0xe1000000u|(rnd()&0x1ffu));
        gpu_gp0(0xe2000000u|(i%3?(rnd()&0xfffffu):0));
        gpu_gp0(0xe3000000u|(i%5==1?(rnd()&0x7ffffu):0));
        gpu_gp0(0xe4000000u|(i%5==1?(rnd()&0x7ffffu):0x7ffffu));
        gpu_gp0(0xe5000000u|(i%2?(rnd()&0x3fffffu):0));
        gpu_gp0(0xe6000000u|((i%3==0)?i%4:0));
        gpu_gp0(0x60000000u|(variation<<24)|(rnd()&0xffffffu));
        gpu_gp0(((u32)y&65535u)<<16|((u32)x&65535u));
        if(texture)gpu_gp0(rnd());
        if(!(variation&24u))gpu_gp0((rnd()%90<<16)|(rnd()%180));
    }
}
int main(void)
{
    for(int i=0;i<1024*512;i++){
        u32 value=rnd();
        VRAM[i]=(value&7)?(u16)(value>>8):0;
        rr_gpu_owners[i]=(u16)rnd();
    }
    for(unsigned i=0;i<512;i++){
        rect(i);
        u64 tile=0;
        for(int t=0;t<32*16;t++)tile=tile*UINT64_C(0x100000001b3)^rr_gpu_tiles[t];
        printf("%u %016" PRIx64 " %016" PRIx64 " %016" PRIx64 " %llu %lu %lu\n",
               i,hash16(VRAM,1024*512),hash16(rr_gpu_owners,1024*512),tile,g_pixels,tex_empty,tex_full);
    }
}
