#include <assert.h>
#include <stdio.h>
#include "video_pace.h"

int main(void)
{
    int boot_complete = 0;
    assert(galaxian_frame_hz(&boot_complete, 0, 0, 30) == 30);
    assert(galaxian_frame_hz(&boot_complete, 0, 1, 15) == 15);
    assert(galaxian_frame_hz(&boot_complete, 0, 1, 0) == 0);
    assert(galaxian_frame_hz(&boot_complete, 0, 1, 60) == 60);
    assert(galaxian_frame_hz(&boot_complete, 0, 1, 30) == 60);
    assert(galaxian_frame_hz(&boot_complete, 2, 1, 30) == 30);
    assert(boot_complete == 1);
    /* Race initialization reuses state zero with the old loading flag set. */
    assert(galaxian_frame_hz(&boot_complete, 0, 1, 30) == 30);
    assert(galaxian_frame_hz(&boot_complete, 1, 1, 30) == 30);
    puts("30 Hz race/60 Hz Galaxian pacing policy passed");
    return 0;
}
