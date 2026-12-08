#ifndef BERGRASER_EXPERIMENTAL_GAMEPLAY_RATE_H
#define BERGRASER_EXPERIMENTAL_GAMEPLAY_RATE_H

#include <stdbool.h>
#include <stdint.h>

/* Experimental timing primitives for a future 60 Hz simulation. Keep game
 * timers, edge-triggered scripted actions and accumulated continuous motion
 * separate. These helpers do not change the original game on their own. */
typedef struct {
    unsigned substep;  /* 0 after a completed 30 Hz reference tick */
} rr_reference_clock;

typedef struct {
    int32_t residual;  /* signed numerator remainder in half-tick units */
} rr_fractional_delta;

/* Input/physics can sample every 60 Hz step. Original discrete scheduler
 * events (countdown, UI/audio triggers and timer units) run once every two
 * accepted simulation steps. Pausing never consumes a pending half tick. */
static inline bool rr_reference_advance(rr_reference_clock *clock,
                                        bool double_rate, bool paused)
{
    if (paused) return false;
    if (!double_rate) {
        clock->substep = 0;
        return true;
    }
    clock->substep ^= 1u;
    return clock->substep == 0;
}

/* Signed residuals guarantee zero rounding drift under a constant original
 * delta; e.g., -3 over a pair is applied as -1 then -2, not -1 then -1.
 * Keep independent state for each car and each continuous quantity. Do not
 * apply to one-off impulses, thresholds or dimensionless coefficients. */
static inline int32_t rr_step_delta(rr_fractional_delta *delta,
                                    int32_t original_per_tick, bool double_rate)
{
    if (!double_rate) {
        delta->residual = 0;
        return original_per_tick;
    }
    int64_t numerator = (int64_t)original_per_tick + delta->residual;
    int32_t result = (int32_t)(numerator / 2);
    delta->residual = (int32_t)(numerator - 2 * (int64_t)result);
    return result;
}

#endif
