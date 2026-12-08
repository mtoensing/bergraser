#ifndef RR_LIVE_GPU_H
#define RR_LIVE_GPU_H
#include "rt.h"

struct rr_vertex { int x,y,u,v,r,g,b; };
struct SDL_Window;
extern int rr_gpu_active;
extern u16 rr_gpu_owners[1024 * 512], rr_gpu_owner;
extern u32 rr_gpu_tiles[32 * 16], rr_gpu_epoch;
static inline void rr_gpu_wr(unsigned x, unsigned y)
{
    if (!rr_gpu_active) return;
    rr_gpu_owners[(y << 10) | x] = rr_gpu_owner;
    rr_gpu_tiles[(y >> 5) * 32 + (x >> 5)] = rr_gpu_epoch;
}
static inline void rr_gpu_next(void)
{
    if (!rr_gpu_active) return;
    rr_gpu_epoch++;
    rr_gpu_owner = 0;
}
int rr_gpu_init(struct SDL_Window *);
void rr_gpu_present(struct SDL_Window *, const u16 *, int, int, int, int, int);
void rr_gpu_close(void);
void rr_gpu_tri(struct rr_vertex, struct rr_vertex, struct rr_vertex,
                u32, u32, int, int, int, int);
#endif

#ifndef RR_NATIVE_DEFER_H
#define RR_NATIVE_DEFER_H
struct rr_native_triangle {
    struct rr_vertex points[3];
    int minx,maxx,miny,maxy,area;
    u32 tp,clut;
    int mx,my,ox,oy;
    u16 owner;
};
extern int rr_native_active, rr_native_replaying;
extern int rr_native_count;
extern u16 rr_native_replay_owner;
void rr_native_init(void);
int rr_native_init_threads(void);
void rr_native_close(void);
int rr_native_try(struct rr_native_triangle);
void rr_native_flush(void);
void rr_native_replay(const struct rr_native_triangle *);
int rr_parallel_init(int total);
void rr_parallel_close(void);
int rr_parallel_draw(const struct rr_native_triangle *,int,int,int);
#endif
