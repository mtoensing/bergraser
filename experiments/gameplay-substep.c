/* Phase-3-only movement and race-clock spike for the pinned M0 translation.
 * Mechanical car work is sampled at the 30 Hz reference cadence. AI decisions retain that cadence while positions advance in both half steps.
 * Camera and all-track validation are still open.
 * Do not enable in the normal launcher. */
#include <stdlib.h>
#include <string.h>
#include "rt.h"
#include "gameplay-rate.h"

struct entity_state {
    u32 address;
    rr_fractional_delta axis[4];
    unsigned impact_pair, effect_pair;
};
static struct entity_state entities[32];
static rr_reference_clock clock30;
static int enabled=-1, live, reference;
static unsigned reference_pair;
enum { NPC_COUNT=12, NPC_STRIDE=0x114 };
static const u32 npc_offsets[]={8,16,20,24};
struct npc_step { s32 remainder[4]; int pending; };
static struct npc_step npc_steps[NPC_COUNT];
unsigned long rr_substep_ai_ticks, rr_substep_ai_halfsteps;
static u32 npc_address(unsigned i) { return 0x801E9250u+i*NPC_STRIDE; }
static int wrap_progress(int p, int span)
{
    if(p<0)p+=span;
    if(p>=span)p-=span;
    return p;
}
typedef u32 (*npc_update)(u32,u32,u32,u32);
u32 rr_substep_ai(npc_update original,u32 a,u32 b,u32 c,u32 d)
{
    if(!live) { rr_substep_ai_ticks++; return original(a,b,c,d); }
    int span=(int)LW(0x801E90E0u);
    if(span<32||span>1024)span=0;
    else span*=256;
    if(reference){
        for(unsigned i=0;i<NPC_COUNT;i++){
            u32 addr=npc_address(i);
            struct npc_step *step=&npc_steps[i];
            if(!step->pending)continue;
            step->pending=0;
            if(LH(addr)!=1)continue;
            for(unsigned axis=0;axis<4;axis++){
                u32 field=addr+npc_offsets[axis];
                u32 old=LW(field), next=old+(u32)step->remainder[axis];
                if(!axis&&span&&old<(u32)span)next=(u32)wrap_progress((s32)next,span);
                SW(field,next);
            }
            rr_substep_ai_halfsteps++;
        }
        return 0;
    }
    u32 before[NPC_COUNT][4];
    int active[NPC_COUNT];
    for(unsigned i=0;i<NPC_COUNT;i++){
        u32 addr=npc_address(i);
        active[i]=LH(addr)==1;
        npc_steps[i].pending=0;
        if(!active[i])continue;
        for(unsigned axis=0;axis<4;axis++)before[i][axis]=LW(addr+npc_offsets[axis]);
    }
    rr_substep_ai_ticks++;
    u32 result=original(a,b,c,d);
    for(unsigned i=0;i<NPC_COUNT;i++){
        u32 addr=npc_address(i), mid[4];
        s32 delta[4];
        if(!active[i]||LH(addr)!=1)continue;
        int split=1;
        for(unsigned axis=0;axis<4;axis++){
            u32 old=before[i][axis], now=LW(addr+npc_offsets[axis]);
            delta[axis]=(s32)(now-old);
            int wrap=!axis&&span&&old<(u32)span&&now<(u32)span;
            if(wrap){
                if(delta[axis]>span/2)delta[axis]-=span;
                if(delta[axis]<-span/2)delta[axis]+=span;
            }
            if(delta[axis]>2048||delta[axis]<-2048){split=0;break;}
            mid[axis]=old+(u32)(delta[axis]/2);
            if(wrap)mid[axis]=(u32)wrap_progress((s32)mid[axis],span);
        }
        if(!split)continue;
        for(unsigned axis=0;axis<4;axis++){
            SW(addr+npc_offsets[axis],mid[axis]);
            npc_steps[i].remainder[axis]=delta[axis]-delta[axis]/2;
        }
        npc_steps[i].pending=1;
    }
    return result;
}
unsigned long rr_substep_world_updates, rr_substep_contacts, rr_substep_mechanical_ticks,
              rr_substep_impulses;
void rr_substep_contact(u32 result) { if(result)rr_substep_contacts++; }

void rr_substep_begin(void)
{
    if(enabled<0){
        const char *opt=getenv("RR_EXPERIMENTAL_SUBSTEP");
        enabled=opt&&strcmp(opt,"1")==0;
    }
    int next=enabled&&(LH(0x801D34F8u)&65535u)==1&&(LH(0x801D9060u)&65535u)==3;
    if(next&&!live){
        memset(entities,0,sizeof entities);
        memset(npc_steps,0,sizeof npc_steps);
        clock30=(rr_reference_clock){0};
        reference_pair=0;
    }
    live=next;
    reference=!live||clock30.substep==1;
    if(live&&!reference)reference_pair++;
    rr_substep_world_updates++;
}
int rr_substep_ref(void) { return !live||reference; }
/* Update the main engine/controls on the first half, then run real motion
 * and contact again on the second half using the held mechanical state. */
int rr_substep_mechanics(void)
{
    if(live&&reference)return 0;
    rr_substep_mechanical_ticks++;
    return 1;
}
int rr_substep_pace(void)
{
    return live&&(LH(0x801D34F8u)&65535u)==1&&(LH(0x801D9060u)&65535u)==3;
}
u32 rr_substep_clock(u32 before)
{
    return before-(live ? rr_reference_advance(&clock30,true,false) : 1);
}
static struct entity_state *entity_for(u32 addr)
{
    u32 phys=PHYS(addr);
    if(!phys||phys>=0x200000u)return NULL;
    for(unsigned i=0;i<sizeof entities/sizeof *entities;i++){
        struct entity_state *entity=&entities[i];
        if(entity->address&&entity->address!=phys)continue;
        entity->address=phys;
        return entity;
    }
    return NULL;
}
int rr_substep_effect(u32 addr)
{
    if(!live)return 1;
    struct entity_state *entity=entity_for(addr);
    if(!entity)return 1;
    if(entity->effect_pair==reference_pair)return 0;
    entity->effect_pair=reference_pair;
    return 1;
}
int rr_substep_impact(u32 addr)
{
    if(live){
        struct entity_state *entity=entity_for(addr);
        if(entity){
            if(entity->impact_pair==reference_pair)return 0;
            entity->impact_pair=reference_pair;
        }
    }
    rr_substep_impulses++;
    return 1;
}
u32 rr_substep_motion(u32 addr,unsigned axis,u32 old_delta)
{
    if(!live||axis>=4)return old_delta;
    struct entity_state *entity=entity_for(addr);
    if(entity)return (u32)rr_step_delta(&entity->axis[axis],(s32)old_delta,true);
    return (u32)((s32)old_delta/2);
}
