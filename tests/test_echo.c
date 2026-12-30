/* test_echo - a source's echoes (src/echo.c): each at its time, level, damping and place whatever the period; changes
 * without a step; damped four at a time as one by one; the tail; another output; every
 * source's together.  `bench`: how long 32 sources of 16 take. */
#include "../src/echo.h"
#include "../src/spatial.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int s_fail;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); s_fail++; } } while (0)
static uint32_t s_seed = 1;
static uint32_t rnd(void) { s_seed ^= s_seed << 13; s_seed ^= s_seed >> 17; return s_seed ^= s_seed << 5; }

static void put(rl_echo_to *t, float az, float delay, float gain, float pole)
{ static uint32_t id; memset(t, 0, sizeof(*t)); t->on = 1; t->id = ++id; t->az = az; t->dist = 5; t->delay = delay; t->gain = gain; t->pole = pole; }

/* `n` frames of `in` (NULL: silence) in periods of at most `most` */
static void play(rl_echo *e, rl_echo_out *o, const float *in, float *out, uint32_t n, uint32_t most)
{
    memset(out, 0, n * o->lay.n * sizeof(float));
    for (uint32_t at = 0; at < n; ) {
        uint32_t k = 1 + rnd() % most;
        if (k > n - at) k = n - at;
        CHECK(rl_echo_begin(o, k), "begin");
        CHECK(rl_echo_feed(e, o, in ? in + at : NULL), "feed");
        rl_echo_run(e, o);
        rl_echo_end(o, out + (size_t)at * o->lay.n);
        at += k;
    }
}

int main(int argc, char **argv)
{
    enum { N = 48000 };
    rl_layout st;
    rl_layout_init(&st, RL_LAYOUT_STEREO);
    float *in = calloc(N, 4), *out = calloc(N * 8, 4), *ref = calloc(N * 8, 4);
    rl_echo_out o = { 0 };
    CHECK(rl_echo_out_init(&o, NULL, &st, 48000), "init");

    /* against each echo worked out one by one */
    for (int round = 0; round < 8; round++) {
        rl_echo *e = rl_echo_new();
        rl_echo_to t[RL_ECHOES];
        memset(t, 0, sizeof(t));
        memset(ref, 0, N * 2 * 4);
        for (int i = 0; i < N; i++) in[i] = i < N / 2 ? (float)(int32_t)rnd() / 2147483648.0f : 0.0f;
        for (int k = 0; k < RL_ECHOES; k++) {
            if (rnd() % 3 == 0) continue;
            put(&t[k], (float)(rnd() % 360), (rnd() % 20000) / 48000.0f, (rnd() % 100) / 100.0f, k & 1 ? (rnd() % 99) / 100.0f : 0);
            const int d = (int)lrintf(t[k].delay * 48000);
            float pan[2], z = 0, w = 0;
            rl_spatial_echo_pan(t[k].az, 0, pan);
            for (int i = d; i < N; i++) {
                z += (1.0f - t[k].pole) * (in[i - d] - z); w += (1.0f - t[k].pole) * (z - w);
                for (int c = 0; c < 2; c++) ref[2 * i + c] += w * t[k].gain * pan[c];
            }
        }
        rl_echo_set(e, t);
        play(e, &o, in, out, N, round & 1 ? 3000 : 480);
        float worst = 0;
        for (int i = 0; i < 2 * N; i++) if (fabsf(out[i] - ref[i]) > worst) worst = fabsf(out[i] - ref[i]);
        CHECK(worst < 1e-4f, "round %d: off by %g", round, worst);
        CHECK(!rl_echo_ringing(e), "still ringing");
        rl_echo_free(e);
    }

    /* up to four damped at once against one by one: the same to the bit, while they change, come, go and are held back */
    for (int c = 0; c < 2; c++) {
        rl_layout l8;
        rl_layout_init(&l8, c ? RL_LAYOUT_71 : RL_LAYOUT_STEREO);
        for (int one = 0; one < 2; one++) {
            float *to = one ? ref : out;
            memset(to, 0, N * 8 * 4);
            s_seed = 77 + c;
            rl_echo_one_by_one = one;
            rl_echo_out_init(&o, NULL, &l8, 48000);
            rl_echo *e = rl_echo_new();
            rl_echo_to t[RL_ECHOES];
            memset(t, 0, sizeof(t));
            for (int at = 0, n, p = 0; at < N; at += n, p++) {
                n = 1 + rnd() % 900;
                if (n > N - at) n = N - at;
                if (p % 5 == 0) {
                    for (int k = 0; k < RL_ECHOES; k++) {
                        if (rnd() % 3) continue;
                        put(&t[k], (float)(rnd() % 360), (rnd() % 9600) / 48000.0f, (rnd() % 100) / 100.0f, rnd() % 4 ? (rnd() % 99) / 100.0f : 0);
                        t[k].on = rnd() % 4 != 0; t[k].id = rnd() % 3; t[k].hold = rnd() % 2 ? 0.02f : 0;
                    }
                    rl_echo_set(e, t);
                }
                rl_echo_begin(&o, n); rl_echo_feed(e, &o, rnd() % 9 ? in + at : NULL); rl_echo_run(e, &o); rl_echo_end(&o, to + (size_t)at * l8.n);
            }
            rl_echo_free(e);
        }
        rl_echo_one_by_one = 0;
        CHECK(!memcmp(out, ref, N * 8 * 4), "%d speakers: four at once are not one by one", (int)l8.n);
    }
    rl_echo_out_init(&o, NULL, &st, 48000);

    /* a delay longer than all before finds the sound that is that old, and none older than a silence */
    rl_echo_to t[RL_ECHOES];
    memset(t, 0, sizeof(t));
    rl_echo *e = rl_echo_new();
    put(&t[0], 0, 0.001f, 1, 0);
    rl_echo_set(e, t);
    memset(in, 0, N * 4); in[2000] = 1;
    play(e, &o, in, out, 4000, 480);
    CHECK(fabsf(out[2 * 2048] - 0.531f) < 0.002f, "first echo %g", out[2 * 2048]);
    t[0].delay = 0.2f;
    rl_echo_set(e, t);
    CHECK(rl_echo_ringing(e), "more to come");
    play(e, &o, NULL, out, 12000, 480);
    CHECK(fabsf(out[2 * (2000 + 9600 - 4000)] - 0.531f) < 0.002f, "further back %g", out[2 * 7600]);
    play(e, &o, NULL, out, N, 480);
    CHECK(!rl_echo_ringing(e), "over");
    t[0].delay = 1.5f; rl_echo_set(e, t);
    play(e, &o, NULL, out, N, 480); play(e, &o, NULL, out, N, 480);
    float top = 0;
    for (int i = 0; i < 2 * N; i++) if (fabsf(out[i]) > top) top = fabsf(out[i]);
    CHECK(top == 0, "older sound found after a silence: %g", top);
    rl_echo_free(e);

    /* a steady tone while the echo changes its place, level, time and damping, comes and goes: no steps */
    e = rl_echo_new();
    memset(t, 0, sizeof(t));
    put(&t[0], 90, 0.010f, 0.5f, 0);
    rl_echo_set(e, t);
    for (int i = 0; i < N; i++) in[i] = sinf(i * 6.2831853f * 200 / 48000);
    float step = 0, last = 0, *q = out;
    for (int k = 0; k < 40; k++) {
        play(e, &o, in + k * 1200, q, 1200, 480);
        for (int i = 0; i < 1200; i++) { if (k && fabsf(q[2 * i] - last) > step) step = fabsf(q[2 * i] - last); last = q[2 * i]; }
        put(&t[0], (float)(rnd() % 360), (rnd() % 1000) / 48000.0f, (rnd() % 100) / 100.0f, (rnd() % 90) / 100.0f);
        if (k % 5 == 4) t[0].on = 0;
        rl_echo_set(e, t);
        if (k % 3 == 0) { t[0].gain *= 0.5f; rl_echo_set(e, t); }       /* (twice before it gets there) */
    }
    CHECK(step < 0.06f, "a step of %g", step);          /* (the tone's own: 0.026) */
    memset(t, 0, sizeof(t)); rl_echo_set(e, t);
    play(e, &o, in, out, 2400, 480);
    CHECK(!rl_echo_ringing(e) && out[2 * 2300] == 0, "off");
    rl_echo_free(e);

    /* another rate and layout in the middle: at the new rate from there */
    e = rl_echo_new();
    memset(t, 0, sizeof(t));
    put(&t[3], 90, 0.1f, 1, 0);
    rl_echo_set(e, t);
    memset(in, 0, N * 4); in[10] = 1;
    play(e, &o, in, out, 1000, 480);
    rl_layout l71;
    rl_layout_init(&l71, RL_LAYOUT_71);
    rl_echo_out_init(&o, NULL, &l71, 44100);
    play(e, &o, in, out, 8820, 480);
    float g[12];
    rl_speaker_gains3d(RL_LAYOUT_71, 8, 90, 0, 5, g);
    float pan[2];
    rl_spatial_stereo_pan(90, 0, 0, pan);
    for (int c = 0; c < 8; c++) {
        const float want = c < 2 ? g[c] * pan[c] : 0;
        if (c < 2) CHECK(fabsf(out[8 * 4420 + c] - want) < 1e-4f, "7.1 channel %d: %g, not %g", c, out[8 * 4420 + c], want);
    }
    CHECK(fabsf(out[8 * 4420 + l71.idx[10]] - g[10]) < 1e-4f && out[8 * 4420 + l71.idx[9]] == 0, "7.1 sides");
    rl_echo_free(e);

    /* 5.1, behind to the right: the rear pair, panned; and nearer than half a metre, split evenly */
    rl_layout l51;
    rl_layout_init(&l51, RL_LAYOUT_51);
    rl_echo_out_init(&o, NULL, &l51, 48000);
    for (int near_ = 0; near_ < 2; near_++) {
        e = rl_echo_new();
        memset(t, 0, sizeof(t));
        put(&t[0], 150, 0.001f, 1, 0); if (near_) t[0].dist = 0.1f;
        rl_echo_set(e, t);
        play(e, &o, in, out, 480, 480);
        rl_speaker_gains3d(RL_LAYOUT_51, 6, 150, 0, t[0].dist, g);
        rl_spatial_stereo_pan(150, 0, 0, pan);
        const float *q51 = out + 6 * 58;
        CHECK(fabsf(q51[l51.idx[4]] - g[4] * pan[0]) < 1e-4f && fabsf(q51[l51.idx[5]] - g[5] * pan[1]) < 1e-4f && fabsf(q51[0] - g[0] * pan[0]) < 1e-4f, "5.1: %g %g, not %g %g",
              q51[l51.idx[4]], q51[l51.idx[5]], g[4] * pan[0], g[5] * pan[1]);
        rl_echo_free(e);
    }
    /* the damping is for 48 kHz: at 96 the same cut-off */
    rl_echo_out_init(&o, NULL, &st, 96000);
    e = rl_echo_new();
    memset(t, 0, sizeof(t));
    put(&t[0], 90, 0, 1, 0.81f);
    rl_echo_set(e, t);
    play(e, &o, in, out, 480, 480);
    CHECK(fabsf(out[2 * 11 + 1] / out[2 * 10 + 1] - 2 * 0.9f) < 1e-4f, "damping at 96 kHz: %g", out[2 * 11 + 1] / out[2 * 10 + 1]);
    /* and it goes on over a change, but not into another echo */
    for (int other = 0; other < 2; other++) {
        for (int i = 0; i < N; i++) in[i] = 1;
        rl_echo_set(e, t); play(e, &o, in, out, 9600, 480);
        const float was = t[0].gain;
        if (other) put(&t[0], 90, 0, 1, 0.81f);
        t[0].gain = was * 0.99999f;
        rl_echo_set(e, t); play(e, &o, in, out, 2, 2); play(e, &o, in, out, 1900, 480);
        float low = 9;
        for (int i = 0; i < 1900; i++) if (out[2 * i + 1] < low) low = out[2 * i + 1];
        const float full = out[2 * 1899 + 1];
        CHECK(other ? low < 0.9995f * full : low > 0.9999f * full, "changed %d: %g of %g", other, low, full);
    }
    rl_echo_free(e);

    /* a new one held back: silent, a fade, then as if it had always been; one that goes on is not held again */
    rl_echo_out_init(&o, NULL, &st, 48000);
    for (int i = 0; i < N; i++) in[i] = 1;
    memset(t, 0, sizeof(t));
    put(&t[0], 90, 0.001f, 1, 0); t[0].hold = 0.05f;
    e = rl_echo_new(); rl_echo_set(e, t);
    play(e, &o, in, out, 6000, 480);
    const float lvl = out[2 * 5999 + 1];
    CHECK(out[2 * 2399 + 1] == 0 && fabsf(out[2 * 2880 + 1] - 0.5f * lvl) < 0.01f && fabsf(out[2 * 3361 + 1] - lvl) < 1e-5f, "held: %g %g %g of %g",
          out[2 * 2399 + 1], out[2 * 2880 + 1], out[2 * 3361 + 1], lvl);
    t[0].delay = 0.01f; rl_echo_set(e, t); play(e, &o, in, out, 6000, 480);
    float least = 9;
    for (int i = 0; i < 6000; i++) if (out[2 * i + 1] < least) least = out[2 * i + 1];
    CHECK(least > 0.999f * lvl, "held again: %g", least);
    rl_echo_free(e);
    /* held back by the clock: over a silence too, and over another output */
    put(&t[0], 90, 0.001f, 1, 0); t[0].hold = 0.05f;
    e = rl_echo_new(); rl_echo_set(e, t);
    play(e, &o, NULL, out, 4800, 480);
    play(e, &o, in, out, 480, 480);
    CHECK(fabsf(out[2 * 479 + 1] - lvl) < 1e-5f, "held after a silence: %g", out[2 * 479 + 1]);
    rl_echo_free(e);
    put(&t[0], 90, 0.001f, 1, 0); t[0].hold = 0.05f;
    e = rl_echo_new(); rl_echo_set(e, t);
    play(e, &o, in, out, 960, 480);
    rl_echo_out_init(&o, NULL, &st, 96000);
    play(e, &o, in, out, 9600, 480);
    CHECK(out[2 * 2800 + 1] == 0 && out[2 * 6800 + 1] > 0.99f * lvl, "another output while held: %g, then %g", out[2 * 2800 + 1], out[2 * 6800 + 1]);
    rl_echo_free(e);

    /* the ring's place wrapping round */
    rl_echo_out_init(&o, NULL, &st, 48000);
    for (int i = 0; i < N; i++) in[i] = (float)(int32_t)rnd() / 2147483648.0f;
    put(&t[0], 90, 0.05f, 1, 0.3f);
    for (int k = 0; k < 2; k++) {
        e = rl_echo_new();
        if (k) e->w = 0xffffff00u;
        rl_echo_set(e, t);
        CHECK(rl_echo_ringing(e), "about to sound");
        play(e, &o, in, k ? out : ref, 9600, 480);
        rl_echo_free(e);
    }
    CHECK(!memcmp(out, ref, 9600 * 8), "wrapped");
    e = rl_echo_new(); rl_echo_set(e, t); e->left = 1; CHECK(!rl_echo_ringing(e), "let go before any mix"); rl_echo_free(e);

    /* every direction's bus is the nearest */
    int bad = 0;
    for (int i = 0; i < 20000; i++) {
        const float az = (rnd() % 7200) / 10.0f - 360, el = (rnd() % 1800) / 10.0f - 90, r = 0.017453293f;
        float a2, e2;
        const int k = rl_echo_dir(az, el);
        if (k < 0 || k >= RL_ECHO_DIRS) { bad++; continue; }
        rl_echo_dir_of(k, &a2, &e2);
        if (rl_echo_dir(a2, e2) != k) bad++;
        const float c = sinf(el * r) * sinf(e2 * r) + cosf(el * r) * cosf(e2 * r) * cosf((az - a2) * r);
        if (el > -75 && acosf(c > 1 ? 1 : c) / r > 27) bad++;
    }
    CHECK(!bad, "%d directions", bad);

    /* through an HRTF: the filter of its direction, at its time */
    rl_hrtf_set s;
    CHECK(rl_hrtf_load_builtin(&s, 48000), "hrtf");
    rl_echo_out_init(&o, &s, &st, 48000);
    e = rl_echo_new();
    memset(t, 0, sizeof(t));
    put(&t[0], 92, 0.01f, 0.5f, 0);
    rl_echo_set(e, t);
    memset(in, 0, N * 4); in[100] = 1;
    play(e, &o, in, out, 4000, 480);
    rl_hrtf_filter f;
    rl_hrtf_lookup(&s, 90, 0, &f);
    float worst = 0;
    for (int c = 0; c < 2; c++) for (uint32_t k = 0; k < s.taps; k++) {
        const float d = fabsf(out[2 * (580 + (int)(f.delay[c] + 0.5f) + (int)k) + c] - 0.5f * f.coef[c][k]);
        if (d > worst) worst = d;
    }
    CHECK(worst < 1e-5f, "hrtf off by %g", worst);
    rl_echo_free(e);

    /* the last source let go in the middle of its sound: the HRTF gives what it has, and keeps nothing for the next */
    for (int i = 0; i < N; i++) in[i] = sinf(i * 6.2831853f * 3000 / 48000);
    e = rl_echo_new(); rl_echo_set(e, t);
    play(e, &o, in, out, 9600, 480);
    rl_echo_to none[RL_ECHOES];
    memset(none, 0, sizeof(none));
    rl_echo_set(e, none);
    e->left = 1;
    int p = 0;
    for (; rl_echo_ringing(e) && p < 100; p++) {
        rl_echo_begin(&o, 480); rl_echo_feed(e, &o, NULL); rl_echo_run(e, &o); memset(out, 0, 3840); rl_echo_end(&o, out);
    }
    CHECK(p == 2, "let go: %d periods", p);
    rl_echo_free(e);
    CHECK(o.tail > 0, "no tail");
    for (p = 0; o.tail && p < 100; p++) { rl_echo_begin(&o, 480); rl_echo_end(&o, out); }
    memset(out, 0, 3840); rl_echo_begin(&o, 480); rl_echo_end(&o, out);
    top = 0;
    for (int i = 0; i < 960; i++) if (fabsf(out[i]) > top) top = fabsf(out[i]);
    CHECK(top == 0 && p == 3, "the HRTF kept %g after %d periods", top, p);

    if (argc > 1 && !strcmp(argv[1], "bench")) {
        for (int h = 0; h < 2; h++) {
            rl_echo_out_init(&o, h ? &s : NULL, &st, 48000);
            rl_echo *v[32];
            for (int i = 0; i < N; i++) in[i] = (float)(int32_t)rnd() / 2147483648.0f;
            for (int k = 0; k < 32; k++) {
                v[k] = rl_echo_new();
                for (int j = 0; j < RL_ECHOES; j++) { put(&t[j], (float)(rnd() % 360), (rnd() % 20000) / 48000.0f, 0.1f, 0.4f); t[j].el = (float)(rnd() % 180) - 90; }
                rl_echo_set(v[k], t);
            }
            struct timespec a, b;
            clock_gettime(CLOCK_MONOTONIC, &a);
            for (int p = 0; p < 1000; p++) {
                rl_echo_begin(&o, 480);
                for (int k = 0; k < 32; k++) { rl_echo_feed(v[k], &o, in + (p % 100) * 480); rl_echo_run(v[k], &o); }
                memset(out, 0, 960 * 4);
                rl_echo_end(&o, out);
            }
            clock_gettime(CLOCK_MONOTONIC, &b);
            printf("32 sources of 16 echoes%s: %.2f%% of one core\n", h ? ", HRTF" : "", ((b.tv_sec - a.tv_sec) + (b.tv_nsec - a.tv_nsec) * 1e-9) * 10);
            for (int k = 0; k < 32; k++) rl_echo_free(v[k]);
        }
    }
    rl_echo_out_free(&o);
    rl_hrtf_free(&s);
    free(in); free(out); free(ref);
    printf(s_fail ? "test_echo: %d FAILED\n" : "test_echo: ok\n", s_fail);
    return s_fail != 0;
}
