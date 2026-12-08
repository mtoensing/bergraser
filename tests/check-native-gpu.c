/* Asset-free checks for ordering/indexing in the native compute draw queue. */
#include <assert.h>
#include "native-gpu.c"

u8 RAM[0x200000],SPAD[0x400];
u16 VRAM[1024*512],rr_gpu_owners[1024*512],rr_gpu_owner;
u32 rr_gpu_tiles[32*16],rr_gpu_epoch=1;
int rr_gpu_active;
unsigned long long g_pixels;
unsigned long tex_empty,tex_full;
void rr_gpu_tri(struct rr_vertex a,struct rr_vertex b,struct rr_vertex c,
                u32 p,u32 k,int mx,int my,int ox,int oy)
{(void)a;(void)b;(void)c;(void)p;(void)k;(void)mx;(void)my;(void)ox;(void)oy;}
void rr_native_replay(const struct rr_native_triangle *t) {(void)t;}
int rr_parallel_init(int n) {(void)n;return 0;}
void rr_parallel_close(void) {}
int rr_parallel_draw(const struct rr_native_triangle *t,int n,int a,int b)
{(void)t;(void)n;(void)a;(void)b;return 0;}

int main(void)
{
    struct rr_native_triangle t = {
        {{31,31,0,0,128,128,128},{65,31,31,0,128,128,128},
         {31,65,0,31,128,128,128}},31,65,31,65,1156,0x1f,0x7fa0,0,0,0,0,3
    };
    memset(pending,0,sizeof pending);
    assert(!source_intersects(&t,pending));
    pending[8*32+31]=1;
    assert(source_intersects(&t,pending)); /* texture page */
    pending[8*32+31]=0;
    pending[15*32+16]=1;
    assert(source_intersects(&t,pending)); /* palette */
    assert(!source_hits_self(&t,960,256,64,256));
    assert(source_hits_self(&t,0,0,64,64));
    rr_native_count=2;
    commands[0]=t;
    t.owner=9;
    commands[1]=t;
    assert(fill_tables());
    assert(heads[TILES]==32);              /* 16 tiles times two commands */
    for(int y=1;y<=4;y++)for(int x=1;x<=4;x++){
        unsigned tile=y*TILE_W+x;
        assert(heads[tile+1]-heads[tile]==2);
        assert(indices[heads[tile]]==0 && indices[heads[tile]+1]==1);
    }
    assert(material[27]>>16==3 && material[32+27]>>16==9);
    puts("native GPU tile order, texture/palette dependency and owner packing passed");
    return 0;
}
