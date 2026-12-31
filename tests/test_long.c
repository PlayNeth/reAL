/* test_long - hours of sound through each part of the mixer, as fast as it goes: does what plays for a whole day still sound as it
 * did in its first minute?  Rounding that adds up, an oscillator that grows or dies, a counter that runs over: nothing a test of
 * seconds sees.  The input is one second of sound over and over; the level (each side) and the peak of the last minute have to be the
 * first one's (the first half minute is not looked at: tails build up).
 *
 *   test_long [hours (1)] [words of the parts' names]                         host-built; tests/long.sh */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../src/alrv.h"
#include "../src/cmss3.h"
#include "../src/dsfx.h"
#include "../src/limiter.h"
#include "../src/mixcore.h"
#include "../src/reverb.h"
#include "../src/virt.h"
#include "../src/wavecore.h"
#include "../src/music/msynth.h"

enum { RATE = 48000, BLOCK = 480, MINUTE = 6000 };              /* (blocks) */
static double g_hours = 1;
static int g_fails;
static float g_in[RATE * 2];
static int16_t g_s16[RATE * 2];

/* a part: made, a block of stereo floats from the second's block `b`, let go of */
typedef struct { const char *name; void *(*make)(int kind); void (*block)(void *p, int b, float *out); void (*drop)(void *p); int kind; double tol; } part;
typedef struct { double sq[2], peak; int bad; } level;

static void add(level *l, const float *x)
{
    for (int i = 0; i < BLOCK * 2; i++) {
        const double v = x[i];
        if (!(fabs(v) < 1e6)) { l->bad = 1; continue; }
        l->sq[i & 1] += v * v; if (fabs(v) > l->peak) l->peak = fabs(v);
    }
}
static double db(double a, double b) { return a <= 0 && b <= 0 ? 0 : 10 * log10((a + 1e-30) / (b + 1e-30)); }
static void run(const part *p)
{
    const clock_t t0 = clock();
    const int64_t blocks = (int64_t)(g_hours * 60 * MINUTE);
    level a = { 0 }, z = { 0 }, any = { 0 };
    static float out[BLOCK * 2];
    void *o = p->make(p->kind);
    if (!o) { printf("  FAILED %s: not made\n", p->name); g_fails++; return; }
    for (int64_t n = 0; n < blocks; n++) {
        memset(out, 0, sizeof(out));
        p->block(o, (int)(n % (RATE / BLOCK)), out);
        if (n >= MINUTE / 2 && n < MINUTE * 3 / 2) add(&a, out);
        if (n >= blocks - MINUTE) add(&z, out);
        else if (n % 97 == 0) add(&any, out);
    }
    p->drop(o);
    const double l = db(z.sq[0], a.sq[0]), r = db(z.sq[1], a.sq[1]), pk = 2 * db(z.peak, a.peak);
    const int bad = a.bad || z.bad || any.bad || a.sq[0] <= 0 || fabs(l) > p->tol || fabs(r) > p->tol || fabs(pk) > 20 * p->tol || any.peak > 2 * a.peak;
    printf("  %-34s %+.4f %+.4f dB, peak %+.3f dB  (%.0f times as fast as it plays)%s\n", p->name, l, r, pk, g_hours * 3600 / ((double)(clock() - t0) / CLOCKS_PER_SEC + 1e-9), bad ? "   FAILED" : "");
    g_fails += bad;
}

/* ---- DirectSound's effects: 16 bits, as a game's buffer has them */
static int s_same;                      /* blocks an effect left as they were, one after another */
static void *fx_make(int kind)
{
    dsfx *f = dsfx_new(kind);
    if (!f) return NULL;
    dsfx_set_fixes(f, ~0u);             /* (first, as src/fx.c) */
    if (dsfx_set_format(f, 1, 2, RATE, 16) < 0) return NULL;
    if (kind == DSFX_PARAMEQ) dsfx_set_param(f, 2, 9);              /* (its default is 0 dB) */
    dsfx_discontinuity(f);
    s_same = 0;
    return f;
}
static void fx_block(void *p, int b, float *out)
{
    int16_t x[BLOCK * 2];
    memcpy(x, g_s16 + b * BLOCK * 2, sizeof(x));
    dsfx_process_at(p, x, BLOCK, 0);
    s_same = memcmp(x, g_s16 + b * BLOCK * 2, sizeof(x)) ? 0 : s_same + 1;
    for (int i = 0; i < BLOCK * 2; i++) out[i] = x[i] / 32768.0f;
    if (s_same > 100) out[0] = NAN;     /* (not at work) */
}
static void fx_drop(void *p) { dsfx_free(p); }

/* ---- EAX's reverb */
static void *rv_make(int env)
{
    rl_reverb *r = calloc(1, sizeof(*r));
    if (!r) return NULL;
    rl_reverb_init(r, RATE);
    rl_reverb_set_eax1(r, (uint32_t)env, 0.5f, env == 23 ? 8 : 2, 0.5f);
    return r;
}
static void rv_block(void *p, int b, float *out)
{
    float m[BLOCK];
    for (int i = 0; i < BLOCK; i++) m[i] = g_in[(b * BLOCK + i) * 2];
    rl_reverb_process(p, m, out, BLOCK);
}
static void rv_drop(void *p) { rl_reverb_free(p); free(p); }

/* ---- a looping sound, at a rate that never falls on the output's frames */
static void *vo_make(int interp)
{
    rl_voice *v = calloc(1, sizeof(*v));
    rl_mix_prepare(); rl_mix_prepare_interp(interp);
    v->data = (const uint8_t *)g_s16; v->size = sizeof(g_s16); v->channels = 2; v->block = 4; v->sfmt = RL_S16;
    v->rate = 44099; v->own_rate = 44100; v->pitch = 1.0003f; v->interp = interp; v->looping = v->playing = 1;
    v->gain[0] = v->gain[1] = 0.7f; v->lp_a = 0.6f;
    rl_voice_start(v);
    return v;
}
static void nosig(void *e) { (void)e; }
static void vo_block(void *p, int b, float *out) { (void)b; rl_voice_mix(p, out, NULL, BLOCK, RATE, nosig); }

/* ---- the limiter, with what it is there for: too loud */
static void *li_make(int fixed) { rl_limiter *l = calloc(1, sizeof(*l)); rl_limiter_init(l, RATE, 2, fixed); return l; }
static void li_block(void *p, int b, float *out) { for (int i = 0; i < BLOCK * 2; i++) out[i] = 3 * g_in[b * BLOCK * 2 + i]; rl_limiter_process(p, out, BLOCK); }

/* ---- a stereo sound through CMSS-3D and the virtualizer after it */
static void *cm_make(int kind)
{
    rl_voice *v = vo_make(RL_INTERP_SINC);
    (void)kind;
    v->cmss = rl_cmss3_create(RATE, 0x3, 1);
    for (int b = 0; b < 12; b++) v->cmss_idx[b] = -1;
    v->cmss_virt = calloc(1, sizeof(rl_virt)); rl_virt_init(v->cmss_virt, RATE);
    return v;
}
static void cm_block(void *p, int b, float *out) { (void)b; rl_voice_mix_n(p, out, 2, NULL, BLOCK, RATE, nosig); }
static void cm_drop(void *p) { rl_voice *v = p; rl_cmss3_destroy(v->cmss); rl_virt_free(v->cmss_virt); free(v->cmss_virt); free(v); }

/* ---- the synthesizer: one note held for all that time, its pitch and level swayed, and one played every second.  Its clock starts
 * so that the 2^32nd sample comes two minutes later (at 22050 Hz: after 54 hours of a game's music) */
typedef struct { msynth *s; int64_t at; } synth;
enum { SRATE = 24000, NLEN = 6000 };
static int wave_and_instrument(msynth *s)
{
    const uint32_t bytes = NLEN * 2, wsz = 24 + 32 + 4 + bytes;
    uint8_t *b = calloc(1, wsz + 4);
    uint32_t *u = (uint32_t *)b, seed = 1;
    void *h;
    u[0] = 2; u[1] = 7; u[2] = 2; u[3] = wsz; u[4] = 24; u[5] = 56;
    u[8] = 1; *(uint16_t *)(b + 36) = 1; *(uint16_t *)(b + 38) = 1; u[10] = 22050; *(uint16_t *)(b + 50) = 16;
    u[14] = bytes;
    for (uint32_t i = 0; i < bytes; i++) b[60 + i] = (uint8_t)((seed = seed * 1103515245 + 12345) >> 16);
    int r = msynth_download(s, b, wsz, &h);
    free(b);
    /* (tests/test_msynth.c, noise_dl) */
    uint32_t a[64] = { 3, 8, 4, 0, 32, 56, 128, 140 };
    uint8_t *q = (uint8_t *)a;
    a[9] = 1; a[10] = 2;
    q[56 + 2] = 127; q[56 + 6] = 127;
    a[14 + 7] = 1; a[14 + 8] = 7; a[14 + 9] = 20; q[56 + 0x28] = 60;
    a[14 + 13] = 1; a[14 + 14] = 16; a[14 + 16] = 100; a[14 + 17] = NLEN - 200;
    a[32] = 3;
    a[35] = 8; a[36] = 3;
    static const uint16_t c[3][3] = { { 9, 0, 3 }, { 0, 0, 0x500 }, { 0, 0, 0x501 } };
    static const int32_t v[3] = { 50 << 16, 7000 << 16, 200 << 16 };
    for (int k = 0; k < 3; k++) { memcpy(a + 37 + 3 * k, c[k], 6); a[39 + 3 * k] = (uint32_t)v[k]; }
    a[3] = 140 + 8 + 12 * a[36];
    return r < 0 ? r : msynth_download(s, a, a[3], &h);
}
static void sy_msg(synth *y, int st, int d1, int d2) { const uint8_t m[3] = { (uint8_t)st, (uint8_t)d1, (uint8_t)d2 }; msynth_midi(y->s, y->at, m, 3, 1); }
static void *sy_make(int kind)
{
    synth *y = calloc(1, sizeof(*y));
    (void)kind;
    y->s = msynth_new(SRATE, 32, 1, 1);
    if (!y->s || wave_and_instrument(y->s) < 0) return NULL;
    msynth_set_gain(y->s, 0);
    y->at = (1ll << 32) - 120ll * SRATE;
    msynth_seek(y->s, y->at);
    sy_msg(y, 0x90, 48, 90); sy_msg(y, 0xb0, 1, 127);
    return y;
}
static void sy_block(void *p, int b, float *out)
{
    synth *y = p;
    int16_t x[BLOCK * 2];
    if (b == 0) sy_msg(y, 0x90, 67, 100);
    if (b == 50) sy_msg(y, 0x80, 67, 0);
    memset(x, 0, sizeof(x));
    msynth_render(y->s, x, SRATE * BLOCK / RATE, y->at);
    y->at += SRATE * BLOCK / RATE;
    for (int i = 0; i < SRATE * BLOCK / RATE * 2; i++) out[i] = x[i] / 32768.0f;
}
static void sy_drop(void *p) { msynth_free(((synth *)p)->s); free(p); }

/* ---- a waveOut stream on a PC that has been on for 49 days and 17 hours: every sample has to come, each once, and the
 * position a game reads has to be what has been played */
typedef struct { wc_stream s; uint32_t ring[RATE]; double t, t0; uint32_t rp; int64_t given, done, played; int hd[4]; int started, wrong; } wavesim;
static void wv_put(void *c, uint32_t at, const uint8_t *src, uint32_t n) { wavesim *m = c; if (src) memcpy(m->ring + at, src, n * 4); else memset(m->ring + at, 0, n * 4); }
static void wv_done(void *c, void *h) { (void)h; ((wavesim *)c)->done++; }
static void wv_give(wavesim *m)
{
    while (m->given < m->done + 4) { wc_write(&m->s, m->t, &m->hd[m->given % 4], (const uint8_t *)(g_s16 + m->given % 20 * (RATE / 20) * 2), RATE / 20, 0, 0); m->given++; }
}
static void *wv_make(int kind)
{
    wavesim *m = calloc(1, sizeof(*m));
    (void)kind;
    m->t = m->t0 = 4294967.296 - 90;
    m->s.put = wv_put; m->s.done = wv_done; m->s.ctx = m;
    wc_init(&m->s, RATE, 4, 0, RATE, BLOCK, BLOCK + RATE / 100 + 32, 32, m->t);
    wv_give(m);
    return m;
}
static void wv_block(void *p, int b, float *out)
{
    wavesim *m = p;
    (void)b;
    for (int i = 0; i < BLOCK; i++) {
        const uint32_t x = m->ring[(m->rp + i) % RATE];
        const int16_t *y = (const int16_t *)&x;
        if (!m->started && x) m->started = 1;
        if (m->started) { uint32_t w; memcpy(&w, g_s16 + m->played % RATE * 2, 4); if (w != x) m->wrong++; m->played++; }
        out[i * 2] = y[0] / 32768.0f; out[i * 2 + 1] = y[1] / 32768.0f;
    }
    m->rp = (m->rp + BLOCK) % RATE;
    for (int k = 0; k < 2; k++) { m->t += 0.005; wc_mixer_at(&m->s, m->rp); wc_tick(&m->s, m->t); wv_give(m); }
    const double pos = (double)wc_position(&m->s, m->t), is = (m->t - m->t0) * RATE;
    if (fabs(pos - is) > RATE / 100 || m->wrong) out[0] = NAN;
}
static void wv_drop(void *p)
{
    wavesim *m = p;
    if (m->wrong) printf("  (%d samples were not the next one's)\n", m->wrong);
    wc_free(&m->s); free(m);
}

static const part s_parts[] = {
    { "effect: gargle", fx_make, fx_block, fx_drop, DSFX_GARGLE, 0.05 },
    { "effect: chorus", fx_make, fx_block, fx_drop, DSFX_CHORUS, 0.05 },
    { "effect: flanger", fx_make, fx_block, fx_drop, DSFX_FLANGER, 0.05 },
    { "effect: echo", fx_make, fx_block, fx_drop, DSFX_ECHO, 0.05 },
    { "effect: distortion", fx_make, fx_block, fx_drop, DSFX_DISTORTION, 0.05 },
    { "effect: compressor", fx_make, fx_block, fx_drop, DSFX_COMPRESSOR, 0.05 },
    { "effect: equaliser", fx_make, fx_block, fx_drop, DSFX_PARAMEQ, 0.05 },
    { "effect: Waves reverb", fx_make, fx_block, fx_drop, DSFX_WAVES, 0.05 },
    { "effect: I3DL2 reverb", fx_make, fx_block, fx_drop, DSFX_I3DL2, 0.05 },
    { "EAX, a room", rv_make, rv_block, rv_drop, 2, 0.05 },
    { "EAX, drugged", rv_make, rv_block, rv_drop, 23, 0.05 },
    { "a sound, resampler linear", vo_make, vo_block, free, RL_INTERP_LINEAR, 0.05 },
    { "a sound, resampler sinc", vo_make, vo_block, free, RL_INTERP_SINC, 0.05 },
    { "a sound, resampler alchemy", vo_make, vo_block, free, RL_INTERP_ALCHEMY, 0.05 },
    { "a stereo sound with CMSS-3D", cm_make, cm_block, cm_drop, 0, 0.05 },
    { "the synthesizer, past 2^32 samples", sy_make, sy_block, sy_drop, 0, 0.05 },
    { "waveOut, on after 49.7 days", wv_make, wv_block, wv_drop, 0, 0.05 },
    { "the limiter", li_make, li_block, free, 1, 0.05 },
    { "the limiter, fixes=false", li_make, li_block, free, 0, 0.05 },
};

int main(int argc, char **argv)
{
    unsigned s = 1;
    if (argc > 1) g_hours = atof(argv[1]);
    if (!(g_hours >= 0.05)) return 2;
    for (int i = 0; i < RATE * 2; i++) {
        s = s * 1103515245u + 12345u;
        g_in[i] = 0.25f * sinf((float)(i / 2) * (float)(2 * 3.14159265 * (i & 1 ? 330 : 440) / RATE)) + 0.1f * ((float)(s >> 16 & 0x7fff) / 16384.0f - 1);
        g_s16[i] = (int16_t)lrintf(g_in[i] * 32767);
    }
    printf("%.2f hours of sound, its last minute against its first:\n", g_hours);
    for (unsigned k = 0; k < sizeof(s_parts) / sizeof(s_parts[0]); k++) {
        int wanted = argc < 3;
        for (int j = 2; j < argc; j++) wanted |= strstr(s_parts[k].name, argv[j]) != NULL;
        if (wanted) { run(&s_parts[k]); fflush(stdout); }
    }
    printf(g_fails ? "test_long: %d FAILED\n" : "test_long: ok\n", g_fails);
    return g_fails != 0;
}
