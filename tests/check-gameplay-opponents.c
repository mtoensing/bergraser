/* Compile with experiments/gameplay-substep.c and the pinned M0 rt.h. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "rt.h"

u8 RAM[0x200000], SPAD[0x400];
u32 hw_read32(u32 p) { (void)p; abort(); }
u32 hw_read16(u32 p) { (void)p; abort(); }
void hw_write32(u32 p,u32 v,int width) { (void)p;(void)v;(void)width;abort(); }
void rr_substep_begin(void);
u32 rr_substep_clock(u32);
u32 rr_substep_ai(u32 (*original)(u32,u32,u32,u32),u32,u32,u32,u32);

enum { AI=0x1e9250, STRIDE=0x114, SPAN=65536 };
static unsigned decisions;
static u32 update(u32 a,u32 b,u32 c,u32 d)
{
    decisions++;
    assert(a==1&&b==2&&c==3&&d==4);
    SW(AI+8, SPAN-2); /* Negative displacement through the lap boundary. */
    SW(AI+16, -3);
    SW(AI+20, 9);
    SW(AI+24, 150);
    SW(AI+STRIDE+16, 100000); /* Don't smear a discontinuity. */
    SW(AI+STRIDE*2+16, 7);   /* Tolerate externally replacing an actor. */
    return 17;
}

int main(void)
{
    setenv("RR_EXPERIMENTAL_SUBSTEP","1",1);
    SH(0x1d34f8,1);
    SH(0x1d9060,3);
    SW(0x1e90e0,256);
    for(unsigned i=0;i<3;i++)SH(AI+STRIDE*i,1);
    SW(AI+8,3);
    SW(AI+16,-6);
    SW(AI+20,12);
    SW(AI+24,100);
    rr_substep_begin();
    assert(rr_substep_clock(60)==60);
    assert(rr_substep_ai(update,1,2,3,4)==17);
    assert(decisions==1);
    assert(LW(AI+8)==1&&(s32)LW(AI+16)==-5&&LW(AI+20)==11&&LW(AI+24)==125);
    assert(LW(AI+STRIDE+16)==100000);
    SW(AI+24,126); /* External motion between halves must survive. */
    SH(AI+STRIDE*2,0);
    rr_substep_begin();
    assert(rr_substep_clock(60)==59);
    rr_substep_ai(update,1,2,3,4);
    assert(decisions==1);
    assert(LW(AI+8)==SPAN-2&&(s32)LW(AI+16)==-3&&LW(AI+20)==9&&LW(AI+24)==151);
    assert(LW(AI+STRIDE+16)==100000&&LW(AI+STRIDE*2+16)==3);
    SH(0x1d9060,5);
    rr_substep_begin();
    assert(rr_substep_ai(update,1,2,3,4)==17);
    assert(decisions==2);
    puts("AI decision cadence, wrap, signed split, external movement, despawn and teleport pass");
}
