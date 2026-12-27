/* reAL - EAX 4 FX slot effects (eax4dsp.c) under the sanitizers: every effect at every rate a device can run at
 * (8 kHz to 768 kHz), with random valid property changes between random-length blocks.
 *   fuzz_eax4 [seed] [iterations per effect and rate] [nofixes]
 * nofixes: ALchemy's effects as they are (the fixes off), checked only for memory: their arithmetic can give
 * non-finite output where ALchemy's would (the equalizer and vocal morpher below 44.1 kHz) */
#include "eax4dsp.h"
#include "eax.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rs;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static float frand(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() >> 8) * (1.0f / 16777216.0f); }

#define MAXF 4096

int main(int argc, char **argv)
{
    static const uint32_t rates[] = { 8000, 11025, 16000, 22050, 44100, 48000, 96000, 192000, 384000, 705600, 768000 };
    static float bus[MAXF];
    rs = argc > 1 ? (uint32_t)strtoul(argv[1], NULL, 0) : 0x1234567u;
    if (!rs) rs = 1;
    int iters = argc > 2 ? atoi(argv[2]) : 120;
    const int nofixes = argc > 3 && !strcmp(argv[3], "nofixes");
    if (nofixes) eax4dsp_fixes = eax_fixes = 0;
    for (unsigned ri = 0; ri < sizeof(rates) / sizeof(rates[0]); ri++)
        for (int t = EAX4FX_NONE + 1; t < EAX4FX_COUNT; t++) {
            if (t == EAX4FX_REVERB) continue;
            eax4fx_unit *u = eax4fx_unit_new(t, rates[ri]);
            if (!u) { fprintf(stderr, "fuzz_eax4: no unit for effect %d at %u Hz\n", t, rates[ri]); return 1; }
            uint32_t fx[16];
            eax4fx_effect_defaults(t, fx);
            eax4fx_unit_props(u, fx);
            for (int it = 0; it < iters; it++) {
                if (rnd() % 4 == 0) {          /* a property set the way an application would: validated by eax4fx */
                    uint32_t id = 2 + rnd() % (uint32_t)eax4fx_effect_props(t), w;
                    for (int tries = 0; tries < 50; tries++) {
                        switch (rnd() % 5) {
                        case 0: { float f = frand(-30000, 30000); memcpy(&w, &f, 4); break; }
                        case 1: { float f = frand(-2, 2); memcpy(&w, &f, 4); break; }
                        case 2: w = rnd() % 31; break;
                        case 3: w = (uint32_t)((int32_t)(rnd() % 61) - 30); break;     /* (tunings, both ways) */
                        default: w = (uint32_t)((int32_t)(rnd() % 20000) - 10000); break;
                        }
                        if (eax4fx_effect_set(t, fx, id, &w, 4) == EAX_OK) break;
                    }
                    eax4fx_unit_props(u, fx);
                }
                uint32_t n = 1 + rnd() % MAXF;
                int loud = rnd() % 8 == 0;
                for (uint32_t i = 0; i < n; i++) bus[i] = loud ? frand(-64, 64) : frand(-1, 1);
                if (rnd() % 16 == 0) memset(bus, 0, n * sizeof(float));    /* the silence path */
                if (rnd() % 4 == 0) eax4fx_unit_feed(u, rnd() % 2);         /* its sounds come and go */
                const float *side[2];
                const int sides = eax4fx_unit_process(u, bus, side, n);
                for (uint32_t i = 0; !nofixes && i < n * (uint32_t)sides; i++)
                    if (!isfinite(side[i / n][i % n])) {
                        fprintf(stderr, "fuzz_eax4: effect %d at %u Hz: non-finite output (block %d)\n", t, rates[ri], it);
                        return 1;
                    }
            }
            eax4fx_unit_free(u);
        }
    printf("fuzz_eax4: ok\n");
    return 0;
}
