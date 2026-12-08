#ifndef RR_RACE_DEADLINE_H
#define RR_RACE_DEADLINE_H
#include <stdint.h>

/* Phase-lock a real-time simulation only when it has render headroom.
 * Catch small slips in the next interval, not by emitting an extra step or
 * duplicate frame now. A half-period lateness limit avoids catch-up bursts. */
static inline uint64_t rr_race_deadline(uint64_t ideal,uint64_t now,uint64_t period)
{
    if(now>ideal && now-ideal>=period/2)return now;
    return ideal;
}
#endif
