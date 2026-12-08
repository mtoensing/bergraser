/* Optional device-only profiling via GNU ld --wrap. No game material.
 * These are wall-time scopes, including scheduling; the remaining time also
 * includes translated game code, hardware bookkeeping and unwrapped work.
 * Profile builds add clock-read overhead and are not release benchmarks.
 */
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include <signal.h>
#include <string.h>

/* glibc's low-frequency PC sampler adds no hooks to translated functions. */
extern char __executable_start;
static unsigned short samples[131072];
__attribute__((constructor)) static void sample_start(void)
{
    profil(samples, sizeof(samples), (size_t)&__executable_start, 4096);
}

static uint64_t gpu_ns, gte_ns, spu_ns;
static uint64_t now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + t.tv_nsec;
}

void __real_gpu_gp0(uint32_t);
void __wrap_gpu_gp0(uint32_t command)
{
    uint64_t t = now_ns();
    __real_gpu_gp0(command);
    gpu_ns += now_ns() - t;
}

void __real_gte_command(uint32_t);
void __wrap_gte_command(uint32_t command)
{
    uint64_t t = now_ns();
    __real_gte_command(command);
    gte_ns += now_ns() - t;
}

void __real_spu_mix(int16_t *, int);
void __wrap_spu_mix(int16_t *samples, int count)
{
    uint64_t t = now_ns();
    __real_spu_mix(samples, count);
    spu_ns += now_ns() - t;
}

void rr_profile_report(double seconds)
{
    printf("profile: gpu_gp0=%.1f%% gte_command=%.1f%% spu_mix=%.1f%% of wall time\n",
           gpu_ns / (seconds * 1e7), gte_ns / (seconds * 1e7),
           spu_ns / (seconds * 1e7));
    gpu_ns = gte_ns = spu_ns = 0;
    {
        sigset_t block, old;
        FILE *f;
        sigemptyset(&block);
        sigaddset(&block, SIGPROF);
        sigprocmask(SIG_BLOCK, &block, &old);
        f = fopen("profile-samples.txt", "a");
        if (f) {
            extern unsigned char RAM[];
            uint32_t state;
            memcpy(&state, RAM + 0x1D34F8, sizeof(state));
            for (size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); i++)
                if (samples[i]) fprintf(f, "%u %zx %u\n", state, i * 32, samples[i]);
            fclose(f);
        }
        memset(samples, 0, sizeof(samples));
        sigprocmask(SIG_SETMASK, &old, NULL);
    }
}
