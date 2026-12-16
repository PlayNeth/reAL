/* reAL - a user's reAL_hrtf.bin (rl_hrtf_load) under the sanitizers: generated sets (rates, taps and rings across
 * and beyond the limits the loader takes), then mutated (bit flips, truncation, special floats in elevations,
 * delays and coefficients), loaded for every output rate a device can run at, and those that load are looked up in
 * every direction and rendered.
 *   fuzz_hrtf [seed] [sets] */
#include "hrtf.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rs;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static float frand(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() >> 8) * (1.0f / 16777216.0f); }

static uint8_t *put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); return p + 4; }   /* (little-endian hosts) */
static uint8_t *putf(uint8_t *p, float f) { memcpy(p, &f, 4); return p + 4; }

static float special(void)
{
    static const uint32_t bits[] = { 0x7fc00000u, 0xffc00000u, 0x7f800000u, 0xff800000u, 0x7f7fffffu, 0xff7fffffu,
                                     0x00000001u, 0x80000000u };
    float f;
    memcpy(&f, &bits[rnd() % 8], 4);
    return f;
}

/* a well-formed set (most of the time), mutated or not */
static uint8_t *make_set(uint32_t *size)
{
    static const uint32_t mrates[] = { 7999, 8000, 22050, 44100, 48000, 96000, 384000, 384001 };
    uint32_t rate = mrates[rnd() % 8];
    uint32_t taps = rnd() % 16 ? 1 + rnd() % 128 : 1 + rnd() % (RL_HRTF_MAX_TAPS + 8);
    uint32_t nr = rnd() % 16 ? 1 + rnd() % 8 : 1 + rnd() % (RL_HRTF_MAX_RINGS + 4);
    uint32_t naz[RL_HRTF_MAX_RINGS + 4], n = 0;
    for (uint32_t r = 0; r < nr; r++) { naz[r] = rnd() % 32 ? 1 + rnd() % 24 : rnd() % 1100; n += naz[r]; }
    if (n > 4000000 / (8 + 8 * taps)) n = 4000000 / (8 + 8 * taps);    /* (at most 4 MB: the loader refuses the
                                                                         * rest as a short file anyway) */
    size_t sz = 20 + 8 * (size_t)nr + (size_t)n * (8 + 8 * taps);
    uint8_t *b = malloc(sz), *p = b;
    if (!b) return NULL;
    memcpy(p, "RLHRTF01", 8); p += 8;
    p = put32(p, rate); p = put32(p, taps); p = put32(p, nr);
    float el = frand(-90, -30);
    for (uint32_t r = 0; r < nr; r++) {
        p = putf(p, el);
        el += rnd() % 64 ? frand(0.5f, 30) : frand(-5, 0.5f);
        p = put32(p, naz[r]);
    }
    while (p + 8 + 8 * taps <= b + sz) {
        p = putf(p, frand(-5, 60)); p = putf(p, frand(-5, 60));
        for (uint32_t k = 0; k < 2 * taps; k++) p = putf(p, frand(-1, 1) / (1 + k));
    }
    sz = (size_t)(p - b);
    switch (rnd() % 5) {
    case 0: break;                             /* as made */
    case 1: for (int i = rnd() % 16; i >= 0; i--) b[rnd() % sz] ^= (uint8_t)(1u << (rnd() % 8)); break;
    case 2: sz = rnd() % sz; break;            /* truncated */
    case 3: for (int i = rnd() % 16; i >= 0; i--) {    /* special floats anywhere past the header */
                size_t at = 20 + 4 * (rnd() % ((sz - 20) / 4));
                putf(b + at, special());
            }
            break;
    case 4: for (int i = rnd() % 4; i >= 0; i--) b[rnd() % (sz < 64 ? sz : 64)] = (uint8_t)rnd(); break;  /* header */
    }
    *size = (uint32_t)sz;
    return b;
}

#define FR 1024

int main(int argc, char **argv)
{
    static const uint32_t orates[] = { 0, 8000, 11025, 22050, 44100, 48000, 96000, 192000, 384000, 705600, 768000 };
    static float in[FR], out[FR * 2];
    rs = argc > 1 ? (uint32_t)strtoul(argv[1], NULL, 0) : 0x13579bdu;
    if (!rs) rs = 1;
    int sets = argc > 2 ? atoi(argv[2]) : 300;
    unsigned loaded = 0, tried = 0;
    rl_hrtf_voice *v = malloc(sizeof(*v));
    if (!v) return 1;
    for (int si = 0; si < sets; si++) {
        uint32_t size;
        uint8_t *blob = make_set(&size);
        if (!blob) return 1;
        uint8_t *exact = malloc(size ? size : 1);   /* exactly the file's size, so reads past it are caught */
        if (!exact) return 1;
        memcpy(exact, blob, size);
        free(blob);
        for (unsigned oi = 0; oi < sizeof(orates) / sizeof(orates[0]); oi++) {
            rl_hrtf_set s;
            tried++;
            if (!rl_hrtf_load(&s, exact, size, orates[oi])) continue;
            loaded++;
            rl_hrtf_filter f;
            for (int d = 0; d < 24; d++) {
                float az = d < 20 ? frand(-720, 720) : d * 90.0f, el = d < 20 ? frand(-120, 120) : (d & 1 ? 90.0f : -90.0f);
                rl_hrtf_lookup(&s, az, el, &f);
                for (int ch = 0; ch < 2; ch++) {
                    if (!isfinite(f.delay[ch])) { fprintf(stderr, "fuzz_hrtf: non-finite delay\n"); return 1; }
                    for (uint32_t k = 0; k < s.taps; k++)
                        if (!isfinite(f.coef[ch][k])) { fprintf(stderr, "fuzz_hrtf: non-finite coefficient\n"); return 1; }
                }
                if (d == 0) { rl_hrtf_voice_reset(v); rl_hrtf_voice_set(v, &f); rl_hrtf_voice_restart(v); }
                else rl_hrtf_voice_set(v, &f);
                for (int i = 0; i < FR; i++) in[i] = frand(-1, 1);
                memset(out, 0, sizeof(out));
                rl_hrtf_render(v, &s, d & 3 ? in : NULL, out, 1 + rnd() % FR);
            }
            rl_hrtf_free(&s);
        }
        free(exact);
    }
    free(v);
    printf("fuzz_hrtf: ok (%u of %u loads accepted)\n", loaded, tried);
    return 0;
}
