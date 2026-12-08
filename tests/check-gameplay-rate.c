#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include "../experiments/gameplay-rate.h"

static void discrete_time(void)
{
    rr_reference_clock original = {0}, double_rate = {0};
    unsigned a = 0, b = 0;
    for (unsigned i = 0; i < 30u * 90; i++) {
        a += rr_reference_advance(&original, false, false);
        assert(!rr_reference_advance(&double_rate, true, false));
        assert(!rr_reference_advance(&double_rate, true, true));
        b += rr_reference_advance(&double_rate, true, false);
    }
    assert(a == 2700 && b == a);
}

static void continuous_time(void)
{
    const int32_t samples[] = {INT32_MIN, INT32_MIN + 1, -3, -1, 0,
                               1, 3, 5, INT32_MAX - 1, INT32_MAX};
    rr_fractional_delta axis = {0};
    int64_t sum = 0, input_sum = 0;
    for (unsigned i = 0; i < sizeof samples / sizeof *samples; i++) {
        int32_t step = samples[i];
        int32_t first = rr_step_delta(&axis, step, true);
        int32_t second = rr_step_delta(&axis, step, true);
        assert((int64_t)first + second == step);
        assert(axis.residual == 0);
    }
    for (unsigned i = 0; i < 10000; i++) {
        int32_t step = samples[i % (sizeof samples / sizeof *samples)];
        sum += rr_step_delta(&axis, step, true);
        input_sum += step;
        assert(2 * sum + axis.residual == input_sum);
    }
    assert(rr_step_delta(&axis, INT32_MIN, false) == INT32_MIN);
    assert(axis.residual == 0);
}

int main(void)
{
    discrete_time();
    continuous_time();
    puts("30 Hz reference scheduling and 60 Hz signed substep math passed");
    return 0;
}
