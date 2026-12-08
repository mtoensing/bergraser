/* Phase-3-only movement and race-clock spike for the pinned M0 translation.
 * Does not retime acceleration/damping/steering/AI, lap clocks or camera yet.
 * Do not enable in the normal launcher. */
#include <stdlib.h>
#include <string.h>
#include "rt.h"
#include "gameplay-rate.h"

struct entity_state {
    u32 address;
    rr_fractional_delta axis[4];
};
static struct entity_state entities[32];
static rr_reference_clock clock30;
static int enabled=-1, live;

void rr_substep_begin(void)
{
    if(enabled<0){
        const char *opt=getenv("RR_EXPERIMENTAL_SUBSTEP");
        enabled=opt&&strcmp(opt,"1")==0;
    }
    int next=enabled&&(LH(0x801D34F8u)&65535u)==1&&(LH(0x801D9060u)&65535u)==3;
    if(next&&!live){
        memset(entities,0,sizeof entities);
        clock30=(rr_reference_clock){0};
    }
    live=next;
}
u32 rr_substep_clock(u32 before)
{
    return before-(live ? rr_reference_advance(&clock30,true,false) : 1);
}
u32 rr_substep_motion(u32 addr,unsigned axis,u32 old_delta)
{
    if(!live||axis>=4)return old_delta;
    u32 phys=PHYS(addr);
    if(!phys||phys>=0x200000u)return old_delta;
    for(unsigned i=0;i<sizeof entities/sizeof *entities;i++){
        struct entity_state *entity=&entities[i];
        if(entity->address&&entity->address!=phys)continue;
        entity->address=phys;
        return (u32)rr_step_delta(&entity->axis[axis],(s32)old_delta,true);
    }
    /* Preserve signed truncation semantics if the experimental table fills. */
    return (u32)((s32)old_delta/2);
}
