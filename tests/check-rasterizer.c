/* Compile twice, once with each version of gpu.c on the include path.
 * Compare stdout byte-for-byte; includes texture and write counters. */
#include <inttypes.h>
#include <stdio.h>
#include "gpu.c"

unsigned long gp0_words, gp1_cmds;
void video_image(const u16 *p, int x, int y, int w, int h)
{
    (void)p; (void)x; (void)y; (void)w; (void)h;
}

static uint32_t random_state = 0x18453721u;
static uint32_t next(void)
{
    uint32_t x = random_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return random_state = x;
}

static uint32_t hash_vram(void)
{
    uint32_t sum = UINT32_C(2166136261);
    for (size_t i = 0; i < sizeof(VRAM) / sizeof(*VRAM); i++)
        sum = (sum ^ VRAM[i]) * UINT32_C(16777619);
    return sum;
}

static void polygon(int trial)
{
    int shade = trial & 1, texture = (trial >> 1) & 1;
    int quad = (trial >> 2) & 1, semi = (trial >> 3) & 1;
    int raw = (trial >> 4) & 1, depth = (trial >> 5) & 3;
    int mode = (trial >> 7) & 3, n = quad ? 4 : 3;
    uint32_t op = UINT32_C(0x20000000) | ((uint32_t)shade << 28) |
        ((uint32_t)quad << 27) | ((uint32_t)texture << 26) |
        ((uint32_t)semi << 25) | ((uint32_t)raw << 24);
    uint32_t page = (uint32_t)((depth << 7) | (mode << 5)) | (next() & 31u);
    uint32_t clut = next() & 0x7fffu;
    uint32_t base_color = (trial & 32) ? UINT32_C(0x808080) : next() & 0xffffffu;
    int x0 = (int)(next() % 960) - 48, y0 = (int)(next() % 520) - 44;
    gpu_gp0(0xe1000000u | page);
    gpu_gp0(0xe2000000u | ((trial & 7) ? 0u : (next() & 0xfffffu)));
    gpu_gp0(0xe3000000u | ((trial & 3) ? 0u : (next() & 0x3fc7fu)));
    gpu_gp0(0xe4080000u | ((trial & 3) ? 0x7ffffu : (next() & 0x7ffffu)));
    gpu_gp0(0xe5000000u | ((trial & 3) ? 0u : (next() & 0x3fffffu)));
    gpu_gp0(0xe6000000u | (uint32_t)((trial >> 9) & 3));
    for (int i = 0; i < n; i++) {
        int x = x0 + (int)(next() % 160), y = y0 + (int)(next() % 120);
        uint32_t color = (trial & 32) ? base_color : next() & 0xffffffu;
        uint32_t uv = next() & 0xffffu;
        if ((trial % 13) == 0) { /* exercise oversized-area exact fallback */
            x = i & 1 ? 32767 - x : -32768 + x;
            y = i & 2 ? 32767 - y : -32768 + y;
        } else if ((trial % 29) == 0) {
            x = x0; y = y0; /* zero area */
        }
        if (i == 0) gpu_gp0(op | (shade ? color : base_color));
        else if (shade) gpu_gp0(color);
        gpu_gp0(((uint32_t)y & 0xffffu) << 16 | ((uint32_t)x & 0xffffu));
        if (texture) gpu_gp0(uv | (i == 0 ? clut : i == 1 ? page : 0u) << 16);
    }
}

int main(void)
{
    for (size_t i = 0; i < sizeof(VRAM) / sizeof(*VRAM); i++) {
        uint32_t v = next();
        VRAM[i] = (u16)((v & 15u) ? v >> 16 : 0u);
    }
    for (int trial = 0; trial < 4096; trial++) {
        polygon(trial);
        printf("%d %08" PRIx32 " %llu %lu %lu\n",
               trial, hash_vram(), g_pixels, tex_empty, tex_full);
    }
    return 0;
}
