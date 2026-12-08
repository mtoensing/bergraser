/* Compile with experiments/live-gpu.c on include path and link SDL, GLES. */
#include <assert.h>
#include "live-gpu.c"

u8 RAM[0x200000], SPAD[0x400];
unsigned long long g_cycles, g_deadline;
void rr_native_init(void) {}
void rr_native_close(void) {}
void mods_draw(u32 *p,int pitch,int w,int h) { (void)p;(void)pitch;(void)w;(void)h; }

int main(void)
{
    rr_gpu_active=1;
    const unsigned i=33*1024+64;
    rr_gpu_next();
    rr_gpu_owner=2;
    rr_gpu_wr(64,33);
    assert(rr_gpu_owners[i]==2);
    assert(changed(64,32,1,1,rr_gpu_epoch-1));
    assert(!changed(64,32,1,1,rr_gpu_epoch));
    assert(!changed(0,0,1,1,rr_gpu_epoch-1));
    rr_gpu_next();
    rr_gpu_wr(64,33);
    assert(rr_gpu_owners[i]==0); /* later fallback write masks previous overlay */
    assert(changed(64,32,1,1,rr_gpu_epoch-1));
    rr_gpu_wr(1,1);
    assert(changed(1008,504,40,16,rr_gpu_epoch-1)); /* both coordinates wrap */
    assert(changed(0,1,16,1,rr_gpu_epoch-1)); /* 4bpp palette coarsely guarded */
    rr_gpu_active=0;
    rr_gpu_wr(999,222);
    assert(rr_gpu_owners[222*1024+999]==0);
    puts("live GPU ownership, late overwrite and wrapped source invalidation passed");
    return 0;
}
