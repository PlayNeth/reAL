/* test_hrtf - the built-in HRTF set (hrtf=builtin, SADIE II KU100): unfolds and loads at every device rate, its left half
 * mirrors the right, it lateralises the right way round, its level is the one tools/hrtf_sadie.py set, and a voice
 * renders through it from its first direction (set with no Play in between: the first set used to leave the voice
 * silent, its coefficients the wrong way round, until the next change of direction or a restart). */
#include "../src/hrtf.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_fail;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); s_fail++; } } while (0)

static int cmp_double(const void *x, const void *y) { double a = *(const double *)x, b = *(const double *)y; return a < b ? -1 : a > b; }
static double energy(const float *h, uint32_t n) { double e = 0; for (uint32_t k = 0; k < n; k++) e += (double)h[k] * h[k]; return e; }
/* |H(f)| in dB */
static double mag_db(const float *h, uint32_t n, double f, double rate)
{
    double re = 0, im = 0;
    for (uint32_t k = 0; k < n; k++) { re += h[k] * cos(2 * M_PI * f * k / rate); im -= h[k] * sin(2 * M_PI * f * k / rate); }
    return 10 * log10(re * re + im * im);
}

int main(void)
{
    rl_hrtf_set s;
    CHECK(rl_hrtf_load_builtin(&s, 48000), "load at 48000");
    CHECK(s.rate == 48000 && s.taps == 64 && s.n_rings == 17 && s.n_dirs == 752, "48000: rate %u taps %u rings %u dirs %u",
          s.rate, s.taps, s.n_rings, s.n_dirs);

    /* the left half is the right half with the ears swapped, through the interpolation too */
    double worst = 0;
    rl_hrtf_filter a, b;
    for (float el = -90.0f; el <= 90.0f; el += 7.3f)
        for (float az = 0.0f; az < 360.0f; az += 3.7f) {
            rl_hrtf_lookup(&s, az, el, &a);
            rl_hrtf_lookup(&s, 360.0f - az, el, &b);
            for (int ch = 0; ch < 2; ch++) {
                double d = fabs(a.delay[ch] - b.delay[ch ^ 1]);
                if (d > worst) worst = d;
                for (uint32_t k = 0; k < s.taps; k++) {
                    d = fabs(a.coef[ch][k] - b.coef[ch ^ 1][k]);
                    if (d > worst) worst = d;
                }
            }
        }
    CHECK(worst < 1e-5, "mirror symmetry: worst difference %g", worst);

    /* azimuth clockwise from the front: 90 is the right */
    rl_hrtf_lookup(&s, 90.0f, 0.0f, &a);
    double el_ = energy(a.coef[0], s.taps), er = energy(a.coef[1], s.taps);
    printf("az 90: energy L %.3f R %.3f, delay L %.1f R %.1f\n", el_, er, a.delay[0], a.delay[1]);
    CHECK(er > 8 * el_ && a.delay[1] + 10 < a.delay[0], "az 90 is not on the right");
    rl_hrtf_lookup(&s, 0.0f, 0.0f, &a);
    CHECK(fabs(energy(a.coef[0], s.taps) - energy(a.coef[1], s.taps)) < 1e-6 && a.delay[0] == a.delay[1], "front is not centred");

    /* level: the horizontal ring's mean energy, both ears (0.82 in tools/hrtf_sadie.py, after 16-bit rounding) */
    double e0 = 0;
    for (int k = 0; k < 72; k++) {
        rl_hrtf_lookup(&s, k * 5.0f, 0.0f, &a);
        e0 += energy(a.coef[0], s.taps) + energy(a.coef[1], s.taps);
    }
    e0 /= 72;
    printf("horizontal ring mean energy %.4f\n", e0);
    CHECK(fabs(e0 - 0.82) < 0.01, "level %.4f", e0);

    /* the tone: averaged over the directions the measurement is flat (diffuse-field equalised), the bass too, which 64
     * taps cut out of a response lose; straight ahead it has all its bass as well */
    {
        static const double f[] = { 50, 100, 200, 400, 1000, 2000, 4000 };
        double lev[7], ahead[7];
        for (int i = 0; i < 7; i++) {
            double p = 0.0, w = 0.0;
            for (int e = -75; e <= 75; e += 15) for (int az = 0; az < 360; az += 10) {
                rl_hrtf_lookup(&s, (float)az, (float)e, &a);
                for (int ch = 0; ch < 2; ch++) for (int k = -2; k <= 2; k++) {
                    p += cos(e * M_PI / 180) * pow(10, mag_db(a.coef[ch], s.taps, f[i] * pow(2, k / 12.0), 48000) / 10);
                    w += cos(e * M_PI / 180);
                }
            }
            lev[i] = 10 * log10(p / w);
            rl_hrtf_lookup(&s, 0.0f, 0.0f, &a);
            ahead[i] = mag_db(a.coef[0], s.taps, f[i], 48000);
        }
        printf("level at 50, 100, 200, 400 Hz, 2 and 4 kHz against 1 kHz: %.1f %.1f %.1f %.1f %.1f %.1f dB; straight ahead at 50 "
               "and 100 Hz: %.1f %.1f dB\n", lev[0] - lev[4], lev[1] - lev[4], lev[2] - lev[4], lev[3] - lev[4], lev[5] - lev[4],
               lev[6] - lev[4], ahead[0] - lev[4], ahead[1] - lev[4]);
        for (int i = 0; i < 7; i++) CHECK(fabs(lev[i] - lev[4]) < 1.0, "level at %.0f Hz %.1f dB", f[i], lev[i] - lev[4]);
        CHECK(fabs(ahead[0] - lev[4]) < 1.5 && fabs(ahead[1] - lev[4]) < 1.5, "bass straight ahead");
    }

    /* the other rates: the filters resampled band-limited, their response kept up to 40% of the lower rate (both
     * ears, a grid of directions; notches aside, so the 95th percentile of the differences) */
    static const uint32_t rates[] = { 22050, 32000, 44100, 88200, 96000, 192000 };
    static double dif[40000];
    for (unsigned i = 0; i < sizeof(rates) / sizeof(rates[0]); i++) {
        rl_hrtf_set r;
        int ok = rl_hrtf_load_builtin(&r, rates[i]);
        CHECK(ok && r.rate == rates[i] && r.taps <= RL_HRTF_MAX_TAPS, "load at %u", rates[i]);
        if (!ok) continue;
        const double lim = 0.4 * (rates[i] < 48000 ? rates[i] : 48000);
        int n = 0;
        for (float az = 0.0f; az < 360.0f; az += 30.0f)
            for (float el = -30.0f; el <= 60.0f; el += 30.0f) {
                rl_hrtf_lookup(&s, az, el, &a);
                rl_hrtf_lookup(&r, az, el, &b);
                for (int ch = 0; ch < 2; ch++)
                    for (double f = 200.0; f < lim && n < 40000; f *= 1.1)
                        dif[n++] = fabs(mag_db(b.coef[ch], r.taps, f, rates[i]) - mag_db(a.coef[ch], s.taps, f, 48000));
            }
        qsort(dif, n, sizeof(double), cmp_double);
        printf("%6u Hz: response within %.2f dB of 48 kHz's (95%% of %d points to %.0f Hz)\n", rates[i], dif[n * 95 / 100], n, lim);
        CHECK(dif[n * 95 / 100] < 0.4, "%u Hz: 95th percentile %.2f dB", rates[i], dif[n * 95 / 100]);
        rl_hrtf_free(&r);
    }

    /* a voice on the right renders louder on the right, finite throughout */
    rl_hrtf_voice *v = calloc(1, sizeof *v);
    rl_hrtf_voice_reset(v);
    rl_hrtf_lookup(&s, 80.0f, 0.0f, &a);
    rl_hrtf_voice_set(v, &a);
    enum { N = 4800 };
    float *in = malloc(N * sizeof(float)), *out = calloc(2 * N, sizeof(float));
    unsigned seed = 1;
    for (int i = 0; i < N; i++) { seed = seed * 1103515245u + 12345u; in[i] = (float)((seed >> 9) & 0xffff) / 32768.0f - 1.0f; }
    for (int i = 0; i < N; i += 480) rl_hrtf_render(v, &s, in + i, out + 2 * i, 480);
    double l = 0, rr = 0;
    int finite = 1;
    for (int i = 0; i < N; i++) {
        l += (double)out[2 * i] * out[2 * i];
        rr += (double)out[2 * i + 1] * out[2 * i + 1];
        if (!isfinite(out[2 * i]) || !isfinite(out[2 * i + 1])) finite = 0;
    }
    printf("render az 80: L %.1f dB, R %.1f dB\n", 10 * log10(l / N), 10 * log10(rr / N));
    CHECK(finite && rr > 4 * l, "render");
    /* a file's delays past the history are brought inside it: a block (4 samples at a time) and sample by sample agree */
    {
        enum { T = RL_HRTF_MAX_TAPS };          /* (the longest filter reaches furthest back) */
        uint8_t set[20 + 8 + 8 + 8 * T], *p = set;
        const uint32_t hd[3] = { 48000, T, 1 }, naz = 1;
        const float el = 0.0f, far[2] = { 5000.0f, 5000.0f }, one = 1.0f, none = 0.0f;
        memcpy(p, "RLHRTF01", 8); p += 8;
        memcpy(p, hd, 12); p += 12;
        memcpy(p, &el, 4); memcpy(p + 4, &naz, 4); p += 8;
        memcpy(p, far, 8); p += 8;
        for (int k = 0; k < 2 * T; k++) { memcpy(p, k % T == T - 1 ? &one : &none, 4); p += 4; }
        rl_hrtf_set t;
        CHECK(rl_hrtf_load(&t, set, (uint32_t)(p - set), 48000), "a set of one direction");
        rl_hrtf_voice *x = calloc(1, sizeof(*x)), *y = calloc(1, sizeof(*y));
        float *o2 = calloc(2 * N, sizeof(float));
        rl_hrtf_lookup(&t, 0.0f, 0.0f, &a);
        CHECK(a.delay[0] + (float)t.taps + 3.0f <= (float)RL_HRTF_HIST, "delay %.1f is past the history", a.delay[0]);
        rl_hrtf_voice_reset(x); rl_hrtf_voice_set(x, &a);
        rl_hrtf_voice_reset(y); rl_hrtf_voice_set(y, &a);
        memset(out, 0, 2 * N * sizeof(float));
        CHECK(rl_hrtf_render(x, &t, in, out, 0) == 1 && out[0] == 0.0f && out[1] == 0.0f, "a block of nothing wrote");
        rl_hrtf_render(x, &t, in, out, N);
        for (int i = 0; i < N; i++) rl_hrtf_render(y, &t, in + i, o2 + 2 * i, 1);
        double d = 0;
        for (int i = 2048; i < 2 * N; i++) if (fabs(out[i] - o2[i]) > d) d = fabs(out[i] - o2[i]);
        CHECK(d < 1e-5, "far delay: a block and single samples differ by %g", d);
        free(x); free(y); free(o2);
        rl_hrtf_free(&t);
    }
    free(in); free(out); free(v);
    rl_hrtf_free(&s);

    printf(s_fail ? "test_hrtf: %d FAILED\n" : "test_hrtf: all passed\n", s_fail);
    return s_fail != 0;
}
