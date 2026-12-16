/* reAL - the DirectSound effects (dsfx.c) under the sanitizers: every kind, at rates from 100 Hz to 200 kHz, in
 * 8/16-bit PCM and float, mono and stereo, with and without reAL's fixes; random parameters (in range or not: the
 * setters must refuse what they can't take), parameter envelopes, discontinuities and random-length blocks.
 *   fuzz_dsfx [seed] [blocks per kind, rate and format] [kind]
 * (I3DL2, the machine translation of XP's code, runs a quarter of the blocks: it is slow under the sanitizers).
 * Float output must stay finite. */
#include "dsfx.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

static uint32_t rs;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static float frand(float lo, float hi) { return lo + (hi - lo) * (float)(rnd() >> 8) * (1.0f / 16777216.0f); }

#define MAXF 3000

int main(int argc, char **argv)
{
    static const unsigned rates[] = { 100, 4000, 8000, 11025, 22050, 44100, 48000, 96000, 192000, 200000 };
    static uint8_t buf[MAXF * 8];
    rs = argc > 1 ? (uint32_t)strtoul(argv[1], NULL, 0) : 0x2468aceu;
    if (!rs) rs = 1;
    int iters = argc > 2 ? atoi(argv[2]) : 40;
    int only = argc > 3 ? atoi(argv[3]) : -1;
    unsigned runs = 0;
    for (int k = 0; k < DSFX_NKINDS; k++) {
        if (only >= 0 && k != only) continue;
        const int kiters = k == DSFX_I3DL2 ? (iters + 3) / 4 : iters;
        for (unsigned ri = 0; ri < sizeof(rates) / sizeof(rates[0]); ri++)
            for (int fmt = 0; fmt < 6; fmt++) {
                const unsigned tag = fmt < 4 ? 1 : 3, bits = fmt < 2 ? 8 : fmt < 4 ? 16 : 32, ch = 1 + (fmt & 1);
                const unsigned blk = ch * bits / 8;
                dsfx *f = dsfx_new(k);
                if (!f) { fprintf(stderr, "fuzz_dsfx: no effect of kind %d\n", k); return 1; }
                /* (I3DL2 always with the ring fix: the original never returns at rates too low for its lines.  Its
                 * NaNs, the HF filter's root and the quality set through SetParam, are run too, with each fix alone
                 * now and then: float output is checked for them only with both their fixes, as without either XP's
                 * own output can be NaN) */
                const uint32_t i3nan = DSFX_FIX_I3DL2_HFROOT | DSFX_FIX_I3DL2_SETQUALITY;
                uint32_t fixes = rnd() & 1 ? 0 : ~0u;
                if (k == DSFX_I3DL2) {      /* (and each of the two alone, now and then) */
                    if (fixes && rnd() % 3 == 0) fixes &= ~(rnd() & 1 ? DSFX_FIX_I3DL2_HFROOT : DSFX_FIX_I3DL2_SETQUALITY);
                    fixes |= DSFX_FIX_I3DL2_RING;
                }
                dsfx_set_fixes(f, fixes);
                const int checkfin = k != DSFX_I3DL2 || (fixes & i3nan) == i3nan;
                if (dsfx_set_format(f, tag, ch, rates[ri], bits) < 0) { dsfx_free(f); continue; }
                runs++;
                const int np = dsfx_nparams(k);
                for (int it = 0; it < kiters; it++) {
                    if (rnd() % 3 == 0) {
                        float v = rnd() & 1 ? frand(-200, 20000) : frand(-2, 5);
                        dsfx_set_param(f, (int)(rnd() % (uint32_t)np), v);
                    }
                    if (rnd() % 10 == 0) {
                        dsfx_envseg s = { (int64_t)(rnd() % 100000), (int64_t)(rnd() % 100000) + 100000,
                                          frand(-100, 5000), frand(-100, 5000), 1u << (rnd() % 5), rnd() % 3 };
                        dsfx_add_envelope(f, (int)(rnd() % (uint32_t)np), 1, &s);
                    }
                    if (k == DSFX_I3DL2 && rnd() % 8 == 0) {
                        if (rnd() & 1) dsfx_i3dl2_set_preset(f, rnd() % 32);
                        else dsfx_i3dl2_set_quality(f, (int32_t)(rnd() % 5) - 1);
                    }
                    if (rnd() % 20 == 0) dsfx_discontinuity(f);
                    uint32_t n = 1 + rnd() % MAXF;
                    if (tag == 3) for (uint32_t i = 0; i < n * ch; i++) { float v = frand(-1.5f, 1.5f); memcpy(buf + 4 * i, &v, 4); }
                    else for (uint32_t i = 0; i < n * blk; i++) buf[i] = (uint8_t)rnd();
                    dsfx_process_at(f, buf, n, (int64_t)it * 30000);
                    if (tag == 3 && checkfin)
                        for (uint32_t i = 0; i < n * ch; i++) {
                            float v;
                            memcpy(&v, buf + 4 * i, 4);
                            if (!isfinite(v)) {
                                fprintf(stderr, "fuzz_dsfx: kind %d at %u Hz, %u ch: non-finite output (block %d)\n", k,
                                        rates[ri], ch, it);
                                return 1;
                            }
                        }
                }
                dsfx_free(f);
            }
    }
    printf("fuzz_dsfx: ok (%u kind/rate/format runs)\n", runs);
    return 0;
}
