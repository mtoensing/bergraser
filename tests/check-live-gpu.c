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
    memset(rr_gpu_tiles,0,sizeof rr_gpu_tiles);
    rr_gpu_tiles[2*32+4]=7;
    mark_slot_dirty();
    for(unsigned i=0;i<SLOTS;i++)assert(pending_vram[i][2]==(1u<<4));
    pending_vram[0][2]=0; /* slot 0 uploaded after the first frame */
    memset(rr_gpu_tiles,0,sizeof rr_gpu_tiles);
    rr_gpu_tiles[2*32+9]=9;
    mark_slot_dirty();
    assert(pending_vram[0][2]==(1u<<9));
    assert(pending_vram[1][2]==((1u<<4)|(1u<<9)));
    assert(pending_vram[2][2]==pending_vram[1][2]);
    struct triangle t={
      {{4,8,2,4,0,128,255},{20,8,18,4,16,128,239},{4,32,2,28,0,128,255}},
      0,0,0,0,0,0,0
    };
    build_material(&t,1,960,256,0,480,0);
    const struct owner_material *mat=&owner_batch[1];
    assert(mat->channels[0][0]*12+mat->channels[0][1]*16+mat->channels[0][2]==10.0f);
    assert(mat->channels[1][0]*12+mat->channels[1][1]*16+mat->channels[1][2]==12.0f);
    assert(mat->channels[3][0]==0.0f && mat->channels[3][1]==0.0f && mat->channels[3][2]==128.0f);
    assert(((mat->texture_state[3]>>2)&511)==480);
    require_vram(1008,504,40,16);
    assert(needed_vram[15]==((1u<<31)|1u));
    assert(needed_vram[0]==needed_vram[15]);
    puts("live GPU owner, wrapped source, per-slot dirty history and affine planes passed");
    return 0;
}
