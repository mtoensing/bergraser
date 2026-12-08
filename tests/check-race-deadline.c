#include <assert.h>
#include <stdio.h>
#include "../experiments/race-deadline.h"

int main(void)
{
    assert(rr_race_deadline(1016,1011,16)==1016); /* early: sleep as before */
    assert(rr_race_deadline(1016,1016,16)==1016);
    assert(rr_race_deadline(1016,1017,16)==1016); /* small miss: keep phase */
    assert(rr_race_deadline(1016,1023,16)==1016);
    assert(rr_race_deadline(1016,1024,16)==1024); /* rebase major miss */
    assert(rr_race_deadline(1016,1100,16)==1100);
    uint64_t locked=1000;
    for(int i=1;i<=360;i++){
        locked+=16;
        locked=rr_race_deadline(locked,1000+16*i+(i%5==1?2:0),16);
    }
    assert(locked==6760);
    puts("Paced race deadline preserves phase through small slips, never emits extra steps");
}
