#include "mixcore.h"
#include "cmss3.h"
#include "dsp_util.h"
#include "virt.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

float rl_db100_to_gain(int32_t mb)
{
    if (mb <= -10000) return 0.0f;
    if (mb >= 0) return 1.0f;
    return powf(10.0f, (float)mb / 2000.0f);
}

/* DirectSound pan: positive pan attenuates the left channel, negative the right. */
void rl_pan_gains(int32_t pan, float out[2])
{
    out[0] = pan > 0 ? rl_db100_to_gain(-pan) : 1.0f;
    out[1] = pan < 0 ? rl_db100_to_gain(pan) : 1.0f;
}

/* channel ch of a frame */
static inline float fetch1(const rl_voice *v, uint32_t frame, int ch)
{
    if (ch >= v->channels) ch = v->channels - 1;
    const uint8_t *p = v->data + (size_t)frame * v->block;
    switch (v->sfmt) {
    case RL_U8:  return ((int)p[ch] - 128) * (1.0f / 128.0f);
    case RL_S16: { int16_t s; memcpy(&s, p + ch * 2, 2); return s * (1.0f / 32768.0f); }
    case RL_S24: { const uint8_t *q = p + ch * 3;
                   int32_t s = (int32_t)((uint32_t)q[0] << 8 | (uint32_t)q[1] << 16 | (uint32_t)q[2] << 24);
                   return (s >> 8) * (1.0f / 8388608.0f); }
    case RL_S32: { int32_t s; memcpy(&s, p + ch * 4, 4); return s * (1.0f / 2147483648.0f); }
    case RL_F32: { float f; memcpy(&f, p + ch * 4, 4); return f; }
    }
    return 0.0f;
}

/* a positioned voice of more than two channels (mono3d) plays the mean of them all: out of line, as the rare case,
 * so the common reads stay small enough to inline */
static __attribute__((noinline)) float fetch_mean(const rl_voice *v, uint32_t frame)
{
    if (v->mono3d == 2) return fetch1(v, frame, 0);
    float s = 0.0f;
    for (int c = 0; c < v->channels; c++) s += fetch1(v, frame, c);
    return s / (float)v->channels;
}
static inline float fetch(const rl_voice *v, uint32_t frame, int ch)
{
    return __builtin_expect(v->mono3d && v->channels > 2, 0) ? fetch_mean(v, frame) : fetch1(v, frame, ch);
}

static void fire_range(const rl_voice *v, uint32_t lo, uint32_t hi, int incl_lo, rl_signal_fn signal)
{
    /* fire offsets in (lo, hi]  (or [lo, hi] if incl_lo) */
    for (uint32_t i = 0; i < v->n_notifies; i++) {
        uint32_t o = v->notifies[i].offset;
        if (o == RL_NOTIFY_STOP) continue;
        if ((incl_lo ? o >= lo : o > lo) && o <= hi) signal(v->notifies[i].event);
    }
}

void rl_fire_notifies(const rl_voice *v, uint32_t p0, uint32_t p1, uint32_t wraps, rl_signal_fn signal)
{
    if (!v->n_notifies || !signal) return;
    if (wraps == 0) {
        if (p1 > p0) fire_range(v, p0, p1, 0, signal);
    } else if (wraps == 1) {
        fire_range(v, p0, v->size, 0, signal);
        fire_range(v, 0, p1, 1, signal);
    } else {
        /* cursor lapped the whole buffer: every position was passed */
        fire_range(v, 0, v->size, 1, signal);
    }
}

void rl_fire_stop(const rl_voice *v, rl_signal_fn signal)
{
    if (!signal) return;
    for (uint32_t i = 0; i < v->n_notifies; i++)
        if (v->notifies[i].offset == RL_NOTIFY_STOP) signal(v->notifies[i].event);
}

/* linear-interpolated stereo sample at fixed point position `pos` (mono sources duplicate L) */
static inline void read_at(const rl_voice *v, uint64_t pos, uint32_t nframes, float *l, float *r)
{
    uint32_t idx  = (uint32_t)(pos >> 32);
    float    frac = (float)(uint32_t)pos * (1.0f / 4294967296.0f);
    uint32_t nxt  = idx + 1;
    if (v->sfmt == RL_S16 && v->channels <= 2 && nxt < nframes) {
        /* the common case, without the per-sample format switch */
        const int16_t *q = (const int16_t *)(const void *)(v->data + (size_t)idx * v->block);
        if (v->channels == 1) {
            float a = q[0] * (1.0f / 32768.0f), b = q[1] * (1.0f / 32768.0f);
            *l = *r = a + (b - a) * frac;
        } else {
            float a = q[0] * (1.0f / 32768.0f), b = q[2] * (1.0f / 32768.0f);
            float c = q[1] * (1.0f / 32768.0f), d = q[3] * (1.0f / 32768.0f);
            *l = a + (b - a) * frac;
            *r = c + (d - c) * frac;
        }
        return;
    }
    int have_next = 1;
    if (nxt >= nframes) { if (v->looping) nxt = 0; else have_next = 0; }
    float l0 = fetch(v, idx, 0), l1 = have_next ? fetch(v, nxt, 0) : 0.0f;
    *l = l0 + (l1 - l0) * frac;
    if (v->channels >= 2 && !(v->mono3d && v->channels > 2)) {          /* (mono3d: the mean, read once) */
        float r0 = fetch(v, idx, 1), r1 = have_next ? fetch(v, nxt, 1) : 0.0f;
        *r = r0 + (r1 - r0) * frac;
    } else {
        *r = *l;
    }
}

/* ---- windowed-sinc interpolation ----
 * Polyphase: for each kernel width a table of 256 phases (+1) x T taps, each row normalised to sum 1
 * (DC passes exactly); the weights for a position are interpolated linearly between two rows.
 * Sources played faster than the output rate use a kernel widened by a scale s <= out/in from a ladder
 * of widths (ratio 0.9, down to 0.25 = 4x), so nothing above the output Nyquist frequency aliases. */
#define SINC_PHASES 256
#define SINC_LEVELS 14               /* s = 0.9^j, last one clamped to 0.25 */
#define SINC_MAXT   128
#define KERNELS     4
#define MIXCHUNK 256

/* the kernels: half width in source frames at s = 1, cutoff (a fraction of the source Nyquist frequency), Kaiser
 * window.  RL_INTERP_SINC: 32 taps.  RL_INTERP_SINC_XP: Windows XP's kmixer.sys at its default "best" quality
 * (DefaultSrcQuality 3), which converts its MIDI synth's 22050 Hz: 60 taps a phase, flat to 10 kHz and -3 dB at
 * 10.5 kHz there.  Fitted to that filter's response (within 0.3 dB down to -68 dB), not taken from it; its own
 * kernel is for upsampling, so a source played faster than the output rate uses RL_INTERP_SINC's.
 * RL_INTERP_ALCHEMY: its filters' magnitude, flat to 0.98 of the Nyquist frequency and 3 dB down at it (0x10076c80, run in the
 * emulator), as near as 96 taps come */
static const struct { int w; double fc, beta; } s_kern[KERNELS] = { { 16, 0.93, 7.5 }, { 30, 0.9675, 11.0 }, { 16, 0.93, 7.5 }, { 48, 0.985, 8.0 } };

typedef struct sinc_tab { int half, taps; float s; float w[]; } sinc_tab;
static sinc_tab *s_tabs[KERNELS][SINC_LEVELS];

#define bessel_i0 rl_bessel_i0

static float level_scale(int j)
{
    float s = 1.0f;
    for (int i = 0; i < j; i++) s *= 0.9f;
    return j == SINC_LEVELS - 1 || s < 0.25f ? 0.25f : s;
}

/* RL_INTERP_BRIGHT's kernel is RL_INTERP_SINC's and what that takes out of linear interpolation's triangle: the triangle
 * less itself through the sinc. One value
 * for each phase of each tap; NULL without memory */
#define BR_N (2 * 16 * SINC_PHASES)
static double *bright_add(double fc, double beta, int W)
{
    double *g = malloc(sizeof(double) * 2 * (BR_N + 1)), *add = g ? g + BR_N + 1 : NULL, sum = 0;
    if (!g) return NULL;
    const double i0b = bessel_i0(beta);
    for (int n = 0; n <= BR_N; n++) {
        const double x = (double)(n - BR_N / 2) / SINC_PHASES, r = fabs(x) / W, px = M_PI * fc * x;
        g[n] = r < 1.0 ? (fabs(px) < 1e-12 ? 1.0 : sin(px) / px) * bessel_i0(beta * sqrt(1.0 - r * r)) / i0b : 0.0;
        sum += g[n];
    }
    for (int n = 0; n <= BR_N; n++) {
        double a = 0;
        for (int u = 1 - SINC_PHASES; u < SINC_PHASES; u++)
            if (n - u >= 0 && n - u <= BR_N) a += (1.0 - fabs((double)u) / SINC_PHASES) * g[n - u];
        const double x = fabs((double)(n - BR_N / 2) / SINC_PHASES);
        add[n] = (x < 1.0 ? 1.0 - x : 0.0) - a / sum;
    }
    memmove(g, add, sizeof(double) * (BR_N + 1));
    return g;
}
static const sinc_tab *sinc_get(int k, int j)
{
    sinc_tab *t = __atomic_load_n(&s_tabs[k][j], __ATOMIC_ACQUIRE);
    if (t) return t;
    const int W = s_kern[k].w;
    const double FC = s_kern[k].fc, BETA = s_kern[k].beta;
    const double s = level_scale(j), wid = W / s, i0b = bessel_i0(BETA);
    int half = (int)ceil(wid);
    half += half & 1;                                    /* taps a multiple of 4 */
    const int taps = 2 * half;
    t = malloc(sizeof(*t) + sizeof(float) * (size_t)(SINC_PHASES + 1) * taps);
    if (!t) return NULL;
    t->half = half; t->taps = taps; t->s = (float)s;
    double *add = k == 2 ? bright_add(FC, BETA, W) : NULL;
    if (k == 2 && !add) { free(t); return NULL; }
    for (int p = 0; p <= SINC_PHASES; p++) {
        double frac = (double)p / SINC_PHASES, sum = 0;
        float *row = t->w + (size_t)p * taps;
        for (int i = 1 - half; i <= half; i++) {
            double x = (i - frac) * s, r = fabs(x) / W, h = 0;
            if (r < 1.0) {
                double px = M_PI * FC * x;
                h = (fabs(px) < 1e-12 ? 1.0 : sin(px) / px) * bessel_i0(BETA * sqrt(1.0 - r * r)) / i0b;
            }
            row[i + half - 1] = (float)h; sum += h;
        }
        for (int i = 0; i < taps; i++) row[i] = (float)(row[i] / sum);
        if (add) {
            sum = 0;
            for (int i = 1 - half; i <= half; i++) sum += row[i + half - 1] += (float)add[i * SINC_PHASES - p + BR_N / 2];
            for (int i = 0; i < taps; i++) row[i] = (float)(row[i] / sum);
        }
    }
    free(add);
    sinc_tab *expect = NULL;
    if (!__atomic_compare_exchange_n(&s_tabs[k][j], &expect, t, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        free(t);                                         /* another thread built it first */
        t = expect;
    }
    return t;
}

void rl_mix_prepare(void)
{
    for (int j = 0; j < SINC_LEVELS; j++) sinc_get(0, j);
}

void rl_mix_prepare_interp(int interp)
{
    if (interp == RL_INTERP_SINC_XP) sinc_get(1, 0);
    if (interp == RL_INTERP_BRIGHT) sinc_get(2, 0);
    if (interp == RL_INTERP_ALCHEMY) sinc_get(3, 0);
}

/* the table for a resampler (RL_INTERP_SINC*) at a step (source frames per output frame, 32.32) */
static const sinc_tab *sinc_for_step(int interp, uint64_t step)
{
    int j = 0;
    if (step > (1ull << 32)) {
        float need = (float)(4294967296.0 / (double)step);
        while (j < SINC_LEVELS - 1 && level_scale(j) > need) j++;
    }
    return sinc_get(j ? 0 : interp == RL_INTERP_SINC_XP ? 1 : interp == RL_INTERP_BRIGHT ? 2 : 0, j);
}

/* (RL_MIX_REFERENCE: the scalar loops these replace, for tests/test_mixcore.c to compare them with) */
#if defined(__SSE2__) && !defined(RL_MIX_REFERENCE)
#define MIX_SSE2
#endif

typedef int16_t __attribute__((may_alias)) s16a;
typedef float   __attribute__((may_alias)) f32a;

#ifdef __SSE2__
#include <emmintrin.h>
/* the S16 kernels four taps at a time: weights interpolated between the two phase rows, samples widened */
static inline float sinc_s16_mono(const float *a, const float *b, float u, const uint8_t *p, int T)
{
    const __m128 vu = _mm_set1_ps(u);
    __m128 acc = _mm_setzero_ps();
    for (int k = 0; k < T; k += 4) {
        __m128 wa = _mm_loadu_ps(a + k), wb = _mm_loadu_ps(b + k);
        __m128 w = _mm_add_ps(wa, _mm_mul_ps(vu, _mm_sub_ps(wb, wa)));
        __m128i s = _mm_loadl_epi64((const __m128i *)(p + 2 * k));
        __m128 x = _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpacklo_epi16(s, s), 16));
        acc = _mm_add_ps(acc, _mm_mul_ps(w, x));
    }
    acc = _mm_add_ps(acc, _mm_movehl_ps(acc, acc));
    acc = _mm_add_ss(acc, _mm_shuffle_ps(acc, acc, 1));
    return _mm_cvtss_f32(acc);
}

static inline void sinc_s16_stereo(const float *a, const float *b, float u, const uint8_t *p, int T,
                                   float *l, float *r)
{
    const __m128 vu = _mm_set1_ps(u);
    __m128 acc = _mm_setzero_ps();
    for (int k = 0; k < T; k += 4) {
        __m128 wa = _mm_loadu_ps(a + k), wb = _mm_loadu_ps(b + k);
        __m128 w = _mm_add_ps(wa, _mm_mul_ps(vu, _mm_sub_ps(wb, wa)));
        __m128i s = _mm_loadu_si128((const __m128i *)(p + 4 * k));           /* L0 R0 L1 R1 L2 R2 L3 R3 */
        __m128 x01 = _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpacklo_epi16(s, s), 16));
        __m128 x23 = _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpackhi_epi16(s, s), 16));
        acc = _mm_add_ps(acc, _mm_mul_ps(_mm_unpacklo_ps(w, w), x01));
        acc = _mm_add_ps(acc, _mm_mul_ps(_mm_unpackhi_ps(w, w), x23));
    }
    acc = _mm_add_ps(acc, _mm_movehl_ps(acc, acc));                          /* L R */
    *l = _mm_cvtss_f32(acc);
    *r = _mm_cvtss_f32(_mm_shuffle_ps(acc, acc, 1));
}
/* the other formats the same way: float, unsigned 8-bit, 24- and 32-bit (mono and stereo).  One kernel per channel
 * count, the four samples of a step loaded by LOAD (frames k .. k+3; channel c of a stereo source), the weights
 * interpolated as above */
#define SINC_KERNEL_MONO(name, ptype, LOAD) \
static inline float name(const float *a, const float *b, float u, const ptype *q, int T) \
{ \
    const __m128 vu = _mm_set1_ps(u); \
    __m128 acc = _mm_setzero_ps(); \
    for (int k = 0; k < T; k += 4) { \
        __m128 wa = _mm_loadu_ps(a + k), wb = _mm_loadu_ps(b + k); \
        __m128 w = _mm_add_ps(wa, _mm_mul_ps(vu, _mm_sub_ps(wb, wa))); \
        acc = _mm_add_ps(acc, _mm_mul_ps(w, LOAD(q, k, 1, 0))); \
    } \
    acc = _mm_add_ps(acc, _mm_movehl_ps(acc, acc)); \
    acc = _mm_add_ss(acc, _mm_shuffle_ps(acc, acc, 1)); \
    return _mm_cvtss_f32(acc); \
}
#define SINC_KERNEL_STEREO(name, ptype, LOAD) \
static inline void name(const float *a, const float *b, float u, const ptype *q, int T, float *l, float *r) \
{ \
    const __m128 vu = _mm_set1_ps(u); \
    __m128 al = _mm_setzero_ps(), ar = _mm_setzero_ps(); \
    for (int k = 0; k < T; k += 4) { \
        __m128 wa = _mm_loadu_ps(a + k), wb = _mm_loadu_ps(b + k); \
        __m128 w = _mm_add_ps(wa, _mm_mul_ps(vu, _mm_sub_ps(wb, wa))); \
        al = _mm_add_ps(al, _mm_mul_ps(w, LOAD(q, k, 2, 0))); \
        ar = _mm_add_ps(ar, _mm_mul_ps(w, LOAD(q, k, 2, 1))); \
    } \
    al = _mm_add_ps(al, _mm_movehl_ps(al, al)); \
    al = _mm_add_ss(al, _mm_shuffle_ps(al, al, 1)); \
    ar = _mm_add_ps(ar, _mm_movehl_ps(ar, ar)); \
    ar = _mm_add_ss(ar, _mm_shuffle_ps(ar, ar, 1)); \
    *l = _mm_cvtss_f32(al); \
    *r = _mm_cvtss_f32(ar); \
}
static inline int32_t rd_s24(const uint8_t *q) { return (int32_t)((uint32_t)q[0] << 8 | (uint32_t)q[1] << 16 | (uint32_t)q[2] << 24) >> 8; }
static inline int32_t rd_s32(const uint8_t *q) { int32_t s; memcpy(&s, q, 4); return s; }
static inline float   rd_f32(const uint8_t *q) { float f; memcpy(&f, q, 4); return f; }
#define LOAD_F32(q, k, C, c) ((C) == 1 ? _mm_loadu_ps((const float *)(const void *)(q) + (k)) : \
    _mm_setr_ps(rd_f32((q) + ((k) * (C) + (c)) * 4), rd_f32((q) + (((k) + 1) * (C) + (c)) * 4), \
                rd_f32((q) + (((k) + 2) * (C) + (c)) * 4), rd_f32((q) + (((k) + 3) * (C) + (c)) * 4)))
/* 24-bit: one 32-bit load from the byte before each sample, its top three bytes the sample (shifted down, sign
 * kept): the value rd_s24 gives.  That reads the byte before the frame, so a window starting at the buffer's first
 * frame takes the bytewise loads (LOAD_S24B, the same values) */
#define LOAD_S24B(q, k, C, c) _mm_cvtepi32_ps(_mm_setr_epi32(rd_s24((q) + ((k) * (C) + (c)) * 3), \
    rd_s24((q) + (((k) + 1) * (C) + (c)) * 3), rd_s24((q) + (((k) + 2) * (C) + (c)) * 3), \
    rd_s24((q) + (((k) + 3) * (C) + (c)) * 3)))
#define LOAD_S24(q, k, C, c) _mm_cvtepi32_ps(_mm_srai_epi32(_mm_setr_epi32(rd_s32((q) + ((k) * (C) + (c)) * 3 - 1), \
    rd_s32((q) + (((k) + 1) * (C) + (c)) * 3 - 1), rd_s32((q) + (((k) + 2) * (C) + (c)) * 3 - 1), \
    rd_s32((q) + (((k) + 3) * (C) + (c)) * 3 - 1)), 8))
#define LOAD_S32(q, k, C, c) _mm_cvtepi32_ps(_mm_setr_epi32(rd_s32((q) + ((k) * (C) + (c)) * 4), \
    rd_s32((q) + (((k) + 1) * (C) + (c)) * 4), rd_s32((q) + (((k) + 2) * (C) + (c)) * 4), \
    rd_s32((q) + (((k) + 3) * (C) + (c)) * 4)))
SINC_KERNEL_MONO(sinc_f32_mono, uint8_t, LOAD_F32)
SINC_KERNEL_STEREO(sinc_f32_stereo, uint8_t, LOAD_F32)
/* unsigned 8-bit: the bytes widened in the register (as the S16 kernels do) */
static inline float sinc_u8_mono(const float *a, const float *b, float u, const uint8_t *p, int T)
{
    const __m128 vu = _mm_set1_ps(u);
    const __m128i z = _mm_setzero_si128();
    __m128 acc = _mm_setzero_ps();
    for (int k = 0; k < T; k += 4) {
        __m128 wa = _mm_loadu_ps(a + k), wb = _mm_loadu_ps(b + k);
        __m128 w = _mm_add_ps(wa, _mm_mul_ps(vu, _mm_sub_ps(wb, wa)));
        int32_t raw;
        memcpy(&raw, p + k, 4);
        __m128i x = _mm_unpacklo_epi16(_mm_unpacklo_epi8(_mm_cvtsi32_si128(raw), z), z);
        acc = _mm_add_ps(acc, _mm_mul_ps(w, _mm_cvtepi32_ps(x)));
    }
    acc = _mm_add_ps(acc, _mm_movehl_ps(acc, acc));
    acc = _mm_add_ss(acc, _mm_shuffle_ps(acc, acc, 1));
    return _mm_cvtss_f32(acc);
}

static inline void sinc_u8_stereo(const float *a, const float *b, float u, const uint8_t *p, int T, float *l, float *r)
{
    const __m128 vu = _mm_set1_ps(u);
    const __m128i z = _mm_setzero_si128();
    __m128 acc = _mm_setzero_ps();
    for (int k = 0; k < T; k += 4) {
        __m128 wa = _mm_loadu_ps(a + k), wb = _mm_loadu_ps(b + k);
        __m128 w = _mm_add_ps(wa, _mm_mul_ps(vu, _mm_sub_ps(wb, wa)));
        __m128i s = _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i *)(p + 2 * k)), z);   /* L0 R0 .. L3 R3 */
        __m128 x01 = _mm_cvtepi32_ps(_mm_unpacklo_epi16(s, z));
        __m128 x23 = _mm_cvtepi32_ps(_mm_unpackhi_epi16(s, z));
        acc = _mm_add_ps(acc, _mm_mul_ps(_mm_unpacklo_ps(w, w), x01));
        acc = _mm_add_ps(acc, _mm_mul_ps(_mm_unpackhi_ps(w, w), x23));
    }
    acc = _mm_add_ps(acc, _mm_movehl_ps(acc, acc));                          /* L R */
    *l = _mm_cvtss_f32(acc);
    *r = _mm_cvtss_f32(_mm_shuffle_ps(acc, acc, 1));
}
SINC_KERNEL_MONO(sinc_s24_mono, uint8_t, LOAD_S24)
SINC_KERNEL_STEREO(sinc_s24_stereo, uint8_t, LOAD_S24)
SINC_KERNEL_MONO(sinc_s24b_mono, uint8_t, LOAD_S24B)
SINC_KERNEL_STEREO(sinc_s24b_stereo, uint8_t, LOAD_S24B)
SINC_KERNEL_MONO(sinc_s32_mono, uint8_t, LOAD_S32)
SINC_KERNEL_STEREO(sinc_s32_stereo, uint8_t, LOAD_S32)
#endif

static inline void read_sinc(const rl_voice *v, const sinc_tab *t, uint64_t pos, uint32_t nframes,
                             float *l, float *r)
{
    const int T = t->taps;
    const uint32_t f32 = (uint32_t)pos;
    const float *a = t->w + (size_t)(f32 >> 24) * T, *b = a + T;
    const float u = (float)(f32 & 0xFFFFFF) * (1.0f / 16777216.0f);
    const int64_t base = (int64_t)(pos >> 32) - t->half + 1;
    const int inside = base >= 0 && base + T <= (int64_t)nframes;
#ifdef __SSE2__
    if (inside && v->sfmt == RL_S16 && v->channels <= 2) {
        const uint8_t *p = v->data + (size_t)base * v->block;
        if (v->channels == 1) {
            *l = *r = sinc_s16_mono(a, b, u, p, T) * (1.0f / 32768.0f);
        } else {
            sinc_s16_stereo(a, b, u, p, T, l, r);
            *l *= 1.0f / 32768.0f; *r *= 1.0f / 32768.0f;
        }
        return;
    }
    if (inside && v->channels <= 2 && v->sfmt != RL_S16) {
        const uint8_t *p = v->data + (size_t)base * v->block;
        float x, y;
        int st = v->channels == 2;
        switch (v->sfmt) {
        case RL_F32: if (st) sinc_f32_stereo(a, b, u, p, T, &x, &y); else x = y = sinc_f32_mono(a, b, u, p, T);
                     *l = x; *r = y; return;
        case RL_U8:  if (st) sinc_u8_stereo(a, b, u, p, T, &x, &y); else x = y = sinc_u8_mono(a, b, u, p, T);
                     /* weights sum to 1: the 128 offset taken off once, as below */
                     *l = (x - 128.0f) * (1.0f / 128.0f); *r = (y - 128.0f) * (1.0f / 128.0f); return;
        case RL_S24: if (base)                  /* (see LOAD_S24) */
                         { if (st) sinc_s24_stereo(a, b, u, p, T, &x, &y); else x = y = sinc_s24_mono(a, b, u, p, T); }
                     else if (st) sinc_s24b_stereo(a, b, u, p, T, &x, &y); else x = y = sinc_s24b_mono(a, b, u, p, T);
                     *l = x * (1.0f / 8388608.0f); *r = y * (1.0f / 8388608.0f); return;
        case RL_S32: if (st) sinc_s32_stereo(a, b, u, p, T, &x, &y); else x = y = sinc_s32_mono(a, b, u, p, T);
                     *l = x * (1.0f / 2147483648.0f); *r = y * (1.0f / 2147483648.0f); return;
        default: break;
        }
    }
#endif
    const int stereo = v->channels >= 2 && !(v->mono3d && v->channels > 2);   /* (mono3d: the mean, read once) */
    float w[SINC_MAXT];
    for (int k = 0; k < T; k++) w[k] = a[k] + u * (b[k] - a[k]);

    float al = 0.0f, ar = 0.0f;
    if (inside) {
        const uint8_t *p = v->data + (size_t)base * v->block;
        if (v->sfmt == RL_S16 && v->channels == 1) {
            const s16a *q = (const s16a *)p;
            for (int k = 0; k < T; k++) al += w[k] * (float)q[k];
            *l = *r = al * (1.0f / 32768.0f);
            return;
        }
        if (v->sfmt == RL_S16 && v->channels == 2) {
            const s16a *q = (const s16a *)p;
            for (int k = 0; k < T; k++) { al += w[k] * (float)q[2 * k]; ar += w[k] * (float)q[2 * k + 1]; }
            *l = al * (1.0f / 32768.0f); *r = ar * (1.0f / 32768.0f);
            return;
        }
        if (v->sfmt == RL_U8 && v->channels <= 2) {
            const int c = v->channels;
            for (int k = 0; k < T; k++) al += w[k] * (float)p[c * k];
            if (c == 2) for (int k = 0; k < T; k++) ar += w[k] * (float)p[2 * k + 1];
            /* weights sum to 1: subtract the 128 offset once */
            *l = (al - 128.0f) * (1.0f / 128.0f);
            *r = c == 2 ? (ar - 128.0f) * (1.0f / 128.0f) : *l;
            return;
        }
        if (v->sfmt == RL_F32 && v->channels == 1) {
            const f32a *q = (const f32a *)p;
            for (int k = 0; k < T; k++) al += w[k] * q[k];
            *l = *r = al;
            return;
        }
        for (int k = 0; k < T; k++) {
            al += w[k] * fetch(v, (uint32_t)(base + k), 0);
            if (stereo) ar += w[k] * fetch(v, (uint32_t)(base + k), 1);
        }
    } else {
        /* near the ends: wrap a looping buffer, silence outside a one-shot */
        for (int k = 0; k < T; k++) {
            int64_t n = base + k;
            if (n < 0 || n >= (int64_t)nframes) {
                if (!v->looping) continue;
                n %= (int64_t)nframes;
                if (n < 0) n += nframes;
            }
            al += w[k] * fetch(v, (uint32_t)n, 0);
            if (stereo) ar += w[k] * fetch(v, (uint32_t)n, 1);
        }
    }
    *l = al;
    *r = stereo ? ar : al;
}

/* source frames per output frame, 32.32 */
static uint64_t voice_step(const rl_voice *v, uint32_t out_rate)
{
    return v->pitch > 0.0f && v->pitch != 1.0f ? (uint64_t)((double)v->rate * v->pitch * 4294967296.0 / out_rate)
                                               : ((uint64_t)v->rate << 32) / out_rate;
}
/* RL_INTERP_ALCHEMY's rates (see bus_plan), and the one a voice is mixed at */
static const uint32_t s_buses[] = { 22050, 44100, 48000, 96000, 192000 };
#define BUSES (sizeof(s_buses) / sizeof(*s_buses))
static uint32_t bus_rate(const rl_voice *v, uint32_t out_rate)
{
    const uint32_t own = v->own_rate ? v->own_rate : v->rate;
    for (unsigned k = 0; k < BUSES && s_buses[k] <= out_rate; k++) if (s_buses[k] >= own) return s_buses[k];
    return out_rate;
}
/* a voice whose frames are the output's: copied */
static int voice_copies(const rl_voice *v, uint64_t step)
{
    return step == (1ull << 32) && (uint32_t)v->pos == 0 && (!v->xfade_left || (uint32_t)v->xfade_pos == 0);
}
/* the resampler's table, or NULL for linear interpolation (which copies when the rates match and the phase, which never
 * changes then, is 0), and for RL_INTERP_ALCHEMY, which has more to it (bus_plan), but for sources of more than two channels
 * that keep them (mix_inner_mc): those take RL_INTERP_SINC's */
static const sinc_tab *voice_table(const rl_voice *v, uint64_t step)
{
    if (v->interp == RL_INTERP_LINEAR || (v->interp == RL_INTERP_ALCHEMY && !v->was_mc) || voice_copies(v, step)) return NULL;
    return sinc_for_step(v->interp, step);
}

/* ---- RL_INTERP_ALCHEMY ----
 * ALchemy mixes sounds at a few rates of its own, each sound at the next one up from its own (0x100316b0; the output's where
 * there is none), and brings what is mixed there up from one to the next.  A sound is brought to its rate there by a cubic
 * through four samples (0x1007a5a0), its copies above its own Nyquist frequency with it as far as the rate goes; the steps
 * up let none through, and each loses 0.5 dB (a gain of 0.9441).  Here each voice goes the whole way by itself, the steps up
 * as one filter: the same sound but for their phase */
#define BUS_GAIN 0.944118f
typedef struct bus_run {
    const sinc_tab *t;          /* from its rate to the output's (NULL: the same) */
    float gain;
    uint64_t in, out;           /* source frames to one of its own, and its own to one of the output's, 32.32 */
} bus_run;

/* whether the voice is resampled that way, and how */
static int bus_plan(const rl_voice *v, uint64_t step, uint32_t out_rate, bus_run *b)
{
    if (v->interp != RL_INTERP_ALCHEMY) return 0;
    const uint32_t hz = bus_rate(v, out_rate);
    if (hz == out_rate && voice_copies(v, step)) return 0;      /* (at a lower rate it goes there and back up, whatever it plays at) */
    int up = 0;
    for (unsigned k = 0; k < BUSES; k++) up += s_buses[k] > hz && s_buses[k] <= out_rate;
    if (!up && hz < out_rate) up = 1;
    b->t = hz < out_rate ? sinc_get(3, 0) : NULL;
    if (hz < out_rate && !b->t) return 0;       /* (no memory: linear) */
    b->gain = 1.0f;
    while (up--) b->gain *= BUS_GAIN;
    b->in = voice_step(v, hz);
    b->out = ((uint64_t)hz << 32) / out_rate;
    return 1;
}

/* n source frames from `at` on, wherever they lie: a loop goes round, a one-shot has silence before and after it.  r is
 * written for two channels only (each format's loop by itself: the compiler does it four or eight at a time) */
static void bus_frames(const rl_voice *v, int64_t at, uint32_t nframes, uint32_t n, float *l, float *r)
{
    const int st = v->channels == 2;
    while (n) {
        uint32_t run = n;
        int64_t k = at;
        if (v->looping) {
            if (k < 0 || k >= (int64_t)nframes) { k %= (int64_t)nframes; if (k < 0) k += nframes; }
        } else if (k < 0 || k >= (int64_t)nframes) {
            if (k < 0 && -k < (int64_t)run) run = (uint32_t)-k;
            for (uint32_t i = 0; i < run; i++) l[i] = 0.0f;
            if (st) for (uint32_t i = 0; i < run; i++) r[i] = 0.0f;
            goto next;
        }
        if ((int64_t)run > (int64_t)nframes - k) run = (uint32_t)((int64_t)nframes - k);
        const uint8_t *p = v->data + (size_t)k * v->block;
        if (v->sfmt == RL_S16 && !((uintptr_t)p & 1) && v->channels <= 2) {
            const int16_t *q = (const int16_t *)(const void *)p;
            if (st) for (uint32_t i = 0; i < run; i++) { l[i] = q[2 * i] * (1.0f / 32768.0f); r[i] = q[2 * i + 1] * (1.0f / 32768.0f); }
            else for (uint32_t i = 0; i < run; i++) l[i] = q[i] * (1.0f / 32768.0f);
        } else if (v->sfmt == RL_U8 && v->channels <= 2) {
            if (st) for (uint32_t i = 0; i < run; i++) { l[i] = ((int)p[2 * i] - 128) * (1.0f / 128.0f); r[i] = ((int)p[2 * i + 1] - 128) * (1.0f / 128.0f); }
            else for (uint32_t i = 0; i < run; i++) l[i] = ((int)p[i] - 128) * (1.0f / 128.0f);
        } else {
            for (uint32_t i = 0; i < run; i++) l[i] = fetch(v, (uint32_t)k + i, 0);
            if (st) for (uint32_t i = 0; i < run; i++) r[i] = fetch(v, (uint32_t)k + i, 1);
        }
    next:
        at += run; n -= run; l += run;
        if (st) r += run;
    }
}
static inline float cubic(const float s[4], float f)
{
    const float m0 = 0.5f * (s[2] - s[0]), m1 = 0.5f * (s[3] - s[1]), d = s[1] - s[2];
    return s[1] + f * (m0 + f * (-3.0f * d - 2.0f * m0 - m1 + f * (2.0f * d + m0 + m1)));
}
#ifdef __SSE2__
/* four of them, the same operations in the same order */
static inline __m128 cubic4(const float *s0, const float *s1, const float *s2, const float *s3, __m128 f)
{
    __m128 a = _mm_loadu_ps(s0), b = _mm_loadu_ps(s1), c = _mm_loadu_ps(s2), e = _mm_loadu_ps(s3);
    _MM_TRANSPOSE4_PS(a, b, c, e);
    const __m128 half = _mm_set1_ps(0.5f), two = _mm_set1_ps(2.0f), m0 = _mm_mul_ps(half, _mm_sub_ps(c, a)),
                 m1 = _mm_mul_ps(half, _mm_sub_ps(e, b)), d = _mm_sub_ps(b, c);
    const __m128 k2 = _mm_sub_ps(_mm_sub_ps(_mm_mul_ps(_mm_set1_ps(-3.0f), d), _mm_mul_ps(two, m0)), m1),
                 k3 = _mm_add_ps(_mm_add_ps(_mm_mul_ps(two, d), m0), m1);
    return _mm_add_ps(b, _mm_mul_ps(f, _mm_add_ps(m0, _mm_mul_ps(f, _mm_add_ps(k2, _mm_mul_ps(f, k3))))));
}
#endif
/* n source frames from 32.32 position p on, `in` apart, by the cubic (or as they are, where p falls on them); r for two
 * channels only */
static void bus_read(const rl_voice *v, int64_t p, uint64_t in, uint32_t nframes, uint32_t n, float *l, float *r)
{
    enum { SPAN = 1024 };
    const int st = v->channels == 2;
    float a[SPAN], b[SPAN];
    if (in == (1ull << 32) && (uint32_t)p == 0) { bus_frames(v, p >> 32, nframes, n, l, r); return; }
    while (n) {
        /* as many as SPAN source frames are enough for: the one before the first to the second after the last */
        uint32_t m = 1;
        const uint64_t f0 = (uint32_t)p;
        if (in <= (uint64_t)(SPAN - 5) << 32) {
            const uint64_t most = (((uint64_t)(SPAN - 5) << 32) - f0) / (in ? in : 1);
            m = most + 1 < n ? (uint32_t)most + 1 : n;
        }
        bus_frames(v, (p >> 32) - 1, nframes, (uint32_t)((f0 + in * (m - 1)) >> 32) + 4, a, b);
        uint32_t i = 0;
#ifdef __SSE2__
        for (; i + 4 <= m; i += 4) {
            const uint64_t q0 = f0 + in * i, q1 = q0 + in, q2 = q1 + in, q3 = q2 + in;
            const __m128 f = _mm_mul_ps(_mm_setr_ps((float)(uint32_t)q0, (float)(uint32_t)q1, (float)(uint32_t)q2, (float)(uint32_t)q3),
                                        _mm_set1_ps(1.0f / 4294967296.0f));
            _mm_storeu_ps(l + i, cubic4(a + (q0 >> 32), a + (q1 >> 32), a + (q2 >> 32), a + (q3 >> 32), f));
            if (st) _mm_storeu_ps(r + i, cubic4(b + (q0 >> 32), b + (q1 >> 32), b + (q2 >> 32), b + (q3 >> 32), f));
        }
#endif
        for (; i < m; i++) {
            const uint64_t q = f0 + in * i;
            const float f = (float)(uint32_t)q * (1.0f / 4294967296.0f);
            l[i] = cubic(a + (q >> 32), f);
            if (st) r[i] = cubic(b + (q >> 32), f);
        }
        p += (int64_t)(in * m); n -= m; l += m;
        if (st) r += m;
    }
}
/* n output frames (MIXCHUNK at the most) from source position pos on */
static void bus_render(const rl_voice *v, const bus_run *b, uint64_t pos, uint32_t nframes, uint32_t n, float *l, float *r)
{
    float x[2][MIXCHUNK + SINC_MAXT + 4];
    if (!b->t) {
        bus_read(v, (int64_t)pos, b->in, nframes, n, l, r);
        if (v->channels != 2) memcpy(r, l, n * sizeof(*r));
        return;
    }
    /* (a sound of its bus's rate is taken as it is there: its frames are the bus's) */
    const uint32_t at = b->in == (1ull << 32) ? (uint32_t)pos : v->bus_at;
    const int T = b->t->taps, back = b->t->half - 1;
    const uint32_t m = (uint32_t)((at + b->out * (n - 1)) >> 32) + (uint32_t)T;
    const int st = v->channels == 2;
    bus_read(v, (int64_t)pos - (int64_t)((double)at * (double)b->in / 4294967296.0 + 0.5) - (int64_t)b->in * back, b->in, nframes, m, x[0], x[1]);
    for (uint32_t i = 0; i < n; i++) {
        const uint64_t q = at + b->out * i;
        const uint32_t f32 = (uint32_t)q;
        const float *wa = b->t->w + (size_t)(f32 >> 24) * T, *wb = wa + T, u = (float)(f32 & 0xFFFFFF) * (1.0f / 16777216.0f);
        const float *sl = x[0] + (q >> 32), *sr = x[1] + (q >> 32);
        float yl = 0.0f, yr = 0.0f;
#ifdef __SSE2__
        if (st) {                               /* (sinc_f32_mono for both, on the same weights) */
            const __m128 vu = _mm_set1_ps(u);
            __m128 al = _mm_setzero_ps(), ar = al;
            for (int k = 0; k < T; k += 4) {
                const __m128 pa = _mm_loadu_ps(wa + k), w = _mm_add_ps(pa, _mm_mul_ps(vu, _mm_sub_ps(_mm_loadu_ps(wb + k), pa)));
                al = _mm_add_ps(al, _mm_mul_ps(w, _mm_loadu_ps(sl + k)));
                ar = _mm_add_ps(ar, _mm_mul_ps(w, _mm_loadu_ps(sr + k)));
            }
            al = _mm_add_ps(al, _mm_movehl_ps(al, al)); ar = _mm_add_ps(ar, _mm_movehl_ps(ar, ar));
            yl = _mm_cvtss_f32(_mm_add_ss(al, _mm_shuffle_ps(al, al, 1)));
            yr = _mm_cvtss_f32(_mm_add_ss(ar, _mm_shuffle_ps(ar, ar, 1)));
        } else yl = yr = sinc_f32_mono(wa, wb, u, (const uint8_t *)sl, T);
#else
        for (int k = 0; k < T; k++) { const float w = wa[k] + u * (wb[k] - wa[k]); yl += w * sl[k]; yr += w * (st ? sr : sl)[k]; }
#endif
        l[i] = yl * b->gain;
        r[i] = yr * b->gain;
    }
}

/* after a mix: how far back of the position the next one reads (its sinc taps, as far as it has played since a
 * jump; the copy and linear interpolation read from the position on).  At this mix's step: a rate or Doppler change
 * that widens the kernel reads further back for one mix */
static void voice_hist(rl_voice *v, uint64_t step, uint32_t frames, int stopped)
{
    uint32_t h = 0;
    const sinc_tab *t = stopped ? NULL : voice_table(v, step);      /* (the next mix's) */
    if (t && t->half > 1) h = (uint32_t)t->half - 1;
    const double hz_now = (double)v->rate * (v->pitch > 0.0f ? v->pitch : 1.0f);
    const uint32_t as_out = (uint32_t)(hz_now < 1e9 ? hz_now + 0.5 : 1e9);     /* (copied: the output's rate) */
    if (!stopped && v->interp == RL_INTERP_ALCHEMY && !v->was_mc && !(voice_copies(v, step) && bus_rate(v, as_out) == as_out)) {
        /* (its filter's taps are frames of the rate it mixes at, and the cubic reads one before those) */
        const uint32_t own = v->own_rate ? v->own_rate : v->rate;
        uint32_t hz = own;
        for (unsigned k = BUSES; k--; ) if (s_buses[k] >= own) hz = s_buses[k];
        const double back = hz_now / (hz ? hz : 1) * s_kern[3].w + 2;
        h = back < 0x7fffffff ? (uint32_t)back : 0x7fffffffu;
    }
    uint64_t adv = (step >> 32) * frames + (((step & 0xffffffffu) * frames) >> 32);
    v->hist = (uint64_t)v->hist + adv >= h ? h : v->hist + (uint32_t)adv;
}

/* the cursor GetCurrentPosition reported for position p0 (bytes) h0 frames behind it, in bytes */
static uint32_t cursor_at(const rl_voice *v, uint32_t p0, uint32_t h0)
{
    const uint32_t n = rl_voice_frames(v), f = v->block ? p0 / v->block : 0;
    if (!n || h0 >= n) return p0;
    return (f >= h0 ? f - h0 : f + n - h0) * v->block;
}
/* a mix's notifications, by the play cursor GetCurrentPosition reports (hist frames behind the position, so a
 * notification never fires before that cursor reaches its offset, as on Windows): from the cursor at the mix's
 * start (position p0 in bytes, h0 frames behind) to the cursor now; the position wrapped `wraps` times */
static void fire_mix(const rl_voice *v, uint32_t p0, uint32_t h0, uint32_t wraps, rl_signal_fn signal)
{
    const uint32_t n = rl_voice_frames(v), blk = v->block;
    if (!v->n_notifies || !signal || !n) return;
    const uint32_t h1 = v->hist < n ? v->hist : 0;
    int64_t a = (int64_t)(p0 / blk) - (h0 < n ? h0 : 0);
    int64_t b = (int64_t)(v->pos >> 32) + (int64_t)wraps * n - h1;
    if (a < 0) { a += n; b += n; }
    if (b < a) b = a;
    rl_fire_notifies(v, (uint32_t)(a % n) * blk, (uint32_t)(b % n) * blk, (uint32_t)(b / n - a / n), signal);
}

/* the same for a one-shot's last mix.  A loop just let run out may end in the mix after its wrap: the cursor is still
 * at the buffer's end then, and the whole last pass is ahead of it */
static void fire_last(const rl_voice *v, uint32_t p0, uint32_t h0, rl_signal_fn signal)
{
    const uint32_t from = cursor_at(v, p0, h0);
    if (!signal) return;
    if (from > p0) fire_range(v, 0, v->size, 1, signal);
    else fire_range(v, from, v->size, 0, signal);
    rl_fire_stop(v, signal);
}

void rl_voice_jump(rl_voice *v, uint64_t newpos)
{
    /* (the frames before the jump are not on the way to the new position: nothing to replay; the crossfade the
     * jump starts is mixed, the voice not idle, so the filter follows the signal again while still unheard) */
    if (v->idle) v->idle_frames = 0;
    if (v->playing && v->xfade_left == 0) {
        v->xfade_pos = v->pos;
        v->xfade_left = RL_XFADE_PENDING;
    }
    v->pos = newpos;
    v->hist = 0;
}

void rl_voice_start(rl_voice *v)
{
    /* a voice starting from silence takes its gains immediately (no fade-in on attacks) */
    if (!v->playing) {
        v->cur_gain[0] = v->gain[0];
        v->cur_gain[1] = v->gain[1];
        for (int k = 0; k < RL_SENDS; k++) v->cur_send[k] = v->send_gain[k];
        v->xfade_left = 0;
        memset(v->lp_z, 0, sizeof(v->lp_z));
        memset(v->send_z, 0, sizeof(v->send_z));
        memset(v->mc_z, 0, sizeof(v->mc_z));
        v->lp_was = 0.0f;
        memset(v->send_was, 0, sizeof(v->send_was));
        memcpy(v->rc, v->rt, sizeof(v->rc));
        v->lfe_lim.env = 0.0f;
        if (v->cmss) rl_cmss3_reset(v->cmss);
        if (v->cmss_virt) rl_virt_reset(v->cmss_virt);
        if (v->hrtf) rl_hrtf_voice_restart(v->hrtf);
        v->idle = 0;
        v->quiet = 0;
        v->cmss_draining = 0;
        v->cmss_tail = 0;
    }
    v->playing = 1;
}

/* the rest of a loop wrap when the step is more than a buffer (a frequency far above the buffer's rate): a division,
 * out of line, as the rare case */
static __attribute__((noinline)) void wrap_more(uint64_t *pos, uint64_t end, uint32_t *wraps)
{
    uint64_t w = *pos / end;
    *pos -= w * end;
    *wraps += (uint32_t)w;
}

static inline int bad_sample(float f)       /* (by its bits: fast math folds the comparisons) */
{
    uint32_t u;
    memcpy(&u, &f, 4);
    __asm__("" : "+r"(u));
    return (u & 0x7fffffffu) >= 0x49800000u;
}
static void drop_bad(float *x, uint32_t n)
{
    uint32_t i = 0;
#ifdef __SSE2__
    const __m128i mag = _mm_set1_epi32(0x7fffffff), lim = _mm_set1_epi32(0x49800000);
    for (; i + 4 <= n; i += 4) {
        const __m128i v = _mm_loadu_si128((const __m128i *)(const void *)(x + i));
        _mm_storeu_si128((__m128i *)(void *)(x + i), _mm_and_si128(v, _mm_cmplt_epi32(_mm_and_si128(v, mag), lim)));
    }
#endif
    for (; i < n; i++) if (bad_sample(x[i])) x[i] = 0.0f;
}
/* whether a voice's samples have to be looked at (rl_mix_fixes) */
static inline int may_be_bad(const rl_voice *v) { return v->sfmt == RL_F32 && rl_mix_fixes; }

/* the position after `frames` output frames, as render_src moves it; returns 1 if a one-shot reaches its end (the
 * caller then rewinds and stops it as the mixer does), *played = the frames played before it stops */
static int advance(uint64_t *pos, int looping, uint64_t step, uint64_t end, uint32_t frames, uint32_t *wraps, uint32_t *played)
{
    *played = frames;
    if (!looping) {
        /* render_src renders frames until the one whose next position is at or past the end (that one included) */
        uint64_t need = *pos >= end ? 1 : step ? (end - *pos + step - 1) / step : UINT64_MAX;
        if (need <= frames) { *played = (uint32_t)need; return 1; }
        *pos += step * frames;
        return 0;
    }
    /* frame by frame: pos += step, then end subtracted while pos >= end - the same as one division */
    uint64_t p = *pos + step * frames;
    if (p >= end) { *wraps += (uint32_t)(p / end); p %= end; }
    *pos = p;
    return 0;
}

/* source frames at pos, pos + step, ... into l[] and r[] (mono sources: r = l); a one-shot that reaches its
 * end stops after that frame (*ended set) */
static uint32_t render_src(const rl_voice *v, const sinc_tab *kt, const bus_run *bus, uint64_t *ppos, uint64_t step, uint64_t end,
                           uint32_t nframes, uint32_t n, float *l, float *r, uint32_t *wraps, int *ended)
{
    if (bus) {
        uint32_t played;
        const uint64_t from = *ppos;
        *ended = advance(ppos, v->looping, step, end, n, wraps, &played);
        bus_render(v, bus, from, nframes, played, l, r);
        return played;
    }
    uint64_t pos = *ppos;
    uint32_t i = 0;
#ifdef __SSE2__
    /* sinc on a mono or stereo source: the format chosen once, the frames whose taps lie inside the buffer read by
     * its kernel directly (the arithmetic read_sinc does for them), the others by read_sinc */
#define SINC_RUN(...) do { \
        const int T = kt->taps; \
        const int64_t lo = v->sfmt == RL_S24, hi = (int64_t)nframes - T;   /* (S24 at 0: read_sinc, LOAD_S24) */ \
        while (i < n) { \
            const int64_t base = (int64_t)(pos >> 32) - kt->half + 1; \
            if (base >= lo && base <= hi) { \
                const uint32_t f32 = (uint32_t)pos; \
                const float *a = kt->w + (size_t)(f32 >> 24) * T, *b = a + T; \
                const float u = (float)(f32 & 0xFFFFFF) * (1.0f / 16777216.0f); \
                const uint8_t *p = v->data + (size_t)base * v->block; \
                __VA_ARGS__; \
            } else read_sinc(v, kt, pos, nframes, &l[i], &r[i]); \
            i++; \
            pos += step; \
            if (pos >= end) { \
                if (!v->looping) { *ended = 1; break; } \
                pos -= end; (*wraps)++; \
                if (__builtin_expect(pos >= end, 0)) wrap_more(&pos, end, wraps); \
            } \
        } \
        *ppos = pos; \
        return i; \
    } while (0)
    if (kt && v->channels <= 2) {
        const int st = v->channels == 2;
        switch (v->sfmt) {
        case RL_S16:
            if (st) SINC_RUN(float x, y; sinc_s16_stereo(a, b, u, p, T, &x, &y);
                             l[i] = x * (1.0f / 32768.0f); r[i] = y * (1.0f / 32768.0f));
            else SINC_RUN(l[i] = r[i] = sinc_s16_mono(a, b, u, p, T) * (1.0f / 32768.0f));
        case RL_F32:
            if (st) SINC_RUN(sinc_f32_stereo(a, b, u, p, T, &l[i], &r[i]));
            else SINC_RUN(l[i] = r[i] = sinc_f32_mono(a, b, u, p, T));
        case RL_U8:
            if (st) SINC_RUN(float x, y; sinc_u8_stereo(a, b, u, p, T, &x, &y);
                             l[i] = (x - 128.0f) * (1.0f / 128.0f); r[i] = (y - 128.0f) * (1.0f / 128.0f));
            else SINC_RUN(l[i] = r[i] = (sinc_u8_mono(a, b, u, p, T) - 128.0f) * (1.0f / 128.0f));
        case RL_S24:
            if (st) SINC_RUN(float x, y; sinc_s24_stereo(a, b, u, p, T, &x, &y);
                             l[i] = x * (1.0f / 8388608.0f); r[i] = y * (1.0f / 8388608.0f));
            else SINC_RUN(l[i] = r[i] = sinc_s24_mono(a, b, u, p, T) * (1.0f / 8388608.0f));
        case RL_S32:
            if (st) SINC_RUN(float x, y; sinc_s32_stereo(a, b, u, p, T, &x, &y);
                             l[i] = x * (1.0f / 2147483648.0f); r[i] = y * (1.0f / 2147483648.0f));
            else SINC_RUN(l[i] = r[i] = sinc_s32_mono(a, b, u, p, T) * (1.0f / 2147483648.0f));
        default: break;
        }
    }
#undef SINC_RUN
#endif
    while (i < n) {
        if (kt) read_sinc(v, kt, pos, nframes, &l[i], &r[i]);
        else read_at(v, pos, nframes, &l[i], &r[i]);
        i++;
        pos += step;
        if (pos >= end) {
            if (!v->looping) { *ended = 1; break; }
            pos -= end; (*wraps)++;
            if (__builtin_expect(pos >= end, 0)) wrap_more(&pos, end, wraps);
        }
    }
    *ppos = pos;
    return i;
}

/* ---- voices nobody can hear ----
 * A voice whose gains are all exactly 0, current and target (volume DSBVOLUME_MIN, a 3D source muted at its maximum
 * distance, an EAX path at -10000 mB), and whose effect sends are all 0 adds nothing to any bus.  Its position
 * moves on as mixing would move it - the same loop wraps, the same end of a one-shot, the same notifications - but
 * no sample is read or filtered.  Not during a crossfade after a jump (at most ~5 ms): the direct HF filter, which a
 * mix runs whatever the gains, then has the crossfaded signal to follow, which resume_filter does not replay.
 * (mono: only gain[0] reaches the output, the HRTF path.) */
int rl_mix_no_idle;
int rl_mix_fixes = 1;

static int voice_inaudible(const rl_voice *v, float *const *sends, int mono)
{
    if (rl_mix_no_idle || v->xfade_left || v->tap) return 0;
    if (v->gain[0] != 0.0f || v->cur_gain[0] != 0.0f) return 0;
    if (!mono && (v->gain[1] != 0.0f || v->cur_gain[1] != 0.0f)) return 0;
    for (int k = 0; k < RL_SENDS; k++)          /* (as the mixer counts a send active) */
        if (sends && sends[k] && (v->cur_send[k] > 0.0f || v->send_gain[k] > 0.0f)) return 0;
    return 1;
}

/* an inaudible voice's mix: the position, then what a mix does at the end of a block (no crossfade is running:
 * voice_inaudible) */
static int mix_idle(rl_voice *v, uint64_t step, uint64_t end, uint32_t frames, uint32_t p0, rl_signal_fn signal)
{
    uint32_t wraps = 0, played;
    const uint32_t h0 = v->hist;
    if (!v->idle) v->idle_frames = 0;
    v->idle = 1;
    int stopped = advance(&v->pos, v->looping, step, end, frames, &wraps, &played);
    v->idle_frames = v->idle_frames > 0x7fffffffu - played ? 0x7fffffffu : v->idle_frames + played;
    voice_hist(v, step, stopped ? 0 : frames, stopped);
    if (stopped) {
        v->pos = 0;                             /* DirectSound rewinds a finished buffer to 0 */
        v->playing = 0;
        fire_last(v, p0, h0, signal);
    } else {
        fire_mix(v, p0, h0, wraps, signal);
    }
    return stopped;
}

/* back from idle: the direct path's HF filter did not run while the voice was idle, but a mix runs it on what the
 * voice plays whatever its gains (the sends' filters run only while their send is on, and every send of an idle
 * voice is off, so they hold in a mix too).  Its state is replayed over the frames it missed, from where it
 * stopped: exactly what the mix would hold when the voice was idle for at most the replay's length, else within
 * (1 - a)^length of it (the filter forgets exponentially).  The replay is as long as the filter needs to forget to
 * 1e-7 of its start, at most RESUME_MAX frames, and reads the frames back from the position now at the step of now
 * (a rate or Doppler change while idle makes it approximate; a jump while idle leaves nothing to replay: see
 * rl_voice_jump). */
#define RESUME_MAX 4096
static uint32_t resume_len(float a)
{
    if (!(a < 1.0f) || !(a > 0.0f)) return 0;
    double w = log(1e-7) / log(1.0 - (double)a);
    w *= 1.25;                          /* (the second pass forgets later: k a (1 - a)^k beside (1 - a)^k) */
    return w >= RESUME_MAX ? RESUME_MAX : (uint32_t)w + 1;
}
static void resume_filter(const rl_voice *v, const sinc_tab *kt, uint64_t step, uint64_t end, uint32_t nframes, float la,
                          float z[4])
{
    uint32_t k = resume_len(la);
    if (k > v->idle_frames) k = v->idle_frames;
    if (!k || !step) return;
    /* the position k frames back (the positions the idle frames passed, wrapped as the mix wraps them) */
    uint64_t back = step * k, p;
    if (v->looping) p = (v->pos + (back / end + 1) * end - back) % end;
    else {
        if (back > v->pos) { k = (uint32_t)(v->pos / step); back = step * k; }
        p = v->pos - back;
    }
    for (uint32_t i = 0; i < k; i++) {
        float l, r;
        if (kt) read_sinc(v, kt, p, nframes, &l, &r);
        else read_at(v, p, nframes, &l, &r);
        if (may_be_bad(v)) { if (bad_sample(l)) l = 0.0f; if (bad_sample(r)) r = 0.0f; }
        if (v->mono3d) l = r = 0.5f * (l + r);      /* (as the mix: a positioned stereo voice plays its mean) */
        z[0] += la * (l - z[0]);
        z[1] += la * (r - z[1]);
        z[2] += la * (z[0] - z[2]);
        z[3] += la * (z[1] - z[3]);
        p += step;
        if (p >= end && v->looping) p %= end;
    }
}

/* a gain ramped from g by d per frame for the first `ramp` frames of the voice's block (i0 = this chunk's
 * start), then held at t: the same sequence the per-frame loop produced */
static inline void gain_run(float *gv, float g, float d, float t, uint32_t ramp, uint32_t i0, uint32_t n, float *out_g)
{
    if (d == 0.0f || i0 >= ramp) {      /* nothing to step: g held for the rest of the ramp, then t (the same values) */
        uint32_t k = i0 >= ramp ? 0 : ramp - i0 > n ? n : ramp - i0;
        for (uint32_t i = 0; i < k; i++) gv[i] = g;
        for (uint32_t i = k; i < n; i++) gv[i] = t;
        *out_g = k == n ? g : t;
        return;
    }
    for (uint32_t i = 0; i < n; i++) {
        if (i0 + i < ramp) g += d; else g = t;
        gv[i] = g;
    }
    *out_g = g;
}

/* a filter's coefficient as the mixes take it: below 1 it runs, below 0 it is shut */
static inline float lp_of(float a) { return a < 0.0f ? RL_LP_SHUT : a > 0.0f && a < 1.0f ? a : 1.0f; }

/* a filter whose coefficient changes from `was` to `a` (lp_of) glides to it over the voice's ramp, and one that shuts fades
 * out as it is, as ALchemy's (0x10074120): its coefficient at t (0..1) of the ramp, its output's gain in *g */
static inline float lp_at(float was, float a, float t, float *g)
{
    *g = a < 0.0f ? 1.0f - t : 1.0f;
    if (a < 0.0f) return was;
    if (was < 0.0f) was = 0.0f;
    return was + (a - was) * t;
}

/* n frames through a filter that glides, from frame i0 of the ramp on */
static void lp_glide(float *x, uint32_t n, uint32_t i0, uint32_t ramp, float was, float a, float *z, float *w)
{
    for (uint32_t i = 0; i < n; i++) {
        if (i0 + i + 1 < ramp) {
            float g;
            const float c = lp_at(was, a, (float)(i0 + i + 1) / (float)ramp, &g);
            *z += c * (x[i] - *z);
            *w += c * (*z - *w);
            x[i] = *w * g;
        } else if (a < 0.0f) {
            x[i] = *z = *w = 0.0f;
        } else if (a < 1.0f) {
            *z += a * (x[i] - *z);
            *w += a * (*z - *w);
            x[i] = *w;
        } else {
            *z = *w = x[i];
        }
    }
}

#ifdef MIX_SSE2
/* the HF filters of left, right and one or two sends (of the mono sum) at once: each frame waits for the one before, so
 * four take as long as one.  z and a: the filters' states (the first passes', then the second ones') and coefficients,
 * in that order (a: 0 for no second send) */
static void lowpass4(float *L, float *R, float *s0, float *s1, uint32_t n, float z[8], const float a[4])
{
    const __m128 av = _mm_loadu_ps(a), half = _mm_set_ss(0.5f);
    __m128 zv = _mm_loadu_ps(z), wv = _mm_loadu_ps(z + 4);
    for (uint32_t i = 0; i < n; i++) {
        const __m128 l = _mm_load_ss(L + i), r = _mm_load_ss(R + i), m = _mm_mul_ss(half, _mm_add_ss(l, r));
        const __m128 x = _mm_movelh_ps(_mm_unpacklo_ps(l, r), _mm_unpacklo_ps(m, m));
        zv = _mm_add_ps(zv, _mm_mul_ps(av, _mm_sub_ps(x, zv)));
        wv = _mm_add_ps(wv, _mm_mul_ps(av, _mm_sub_ps(zv, wv)));
        const __m128 s = _mm_movehl_ps(wv, wv);
        _mm_store_ss(L + i, wv);
        _mm_store_ss(R + i, _mm_shuffle_ps(wv, wv, 1));
        _mm_store_ss(s0 + i, s);
        _mm_store_ss(s1 + i, _mm_shuffle_ps(s, s, 1));
    }
    _mm_storeu_ps(z, zv);
    _mm_storeu_ps(z + 4, wv);
}
#endif

/* the end of a mix that began at p0, h0 (fire_mix): what the next one reads back, the notifications, a stop's too */
static int mix_end(rl_voice *v, uint64_t step, uint32_t frames, int stopped, uint32_t p0, uint32_t h0, uint32_t wraps,
                   rl_signal_fn signal)
{
    voice_hist(v, step, frames, stopped);
    if (stopped) {
        v->xfade_left = 0;
        fire_last(v, p0, h0, signal);
    } else {
        fire_mix(v, p0, h0, wraps, signal);
    }
    return stopped;
}

/* ---- one mix's parts ---- */

/* frames the gains and filters take to reach what is asked now: ~5 ms, or the block if that is shorter */
static uint32_t ramp_of(uint32_t frames, uint32_t out_rate)
{
    uint32_t r = out_rate / 200;
    if (r > frames) r = frames;
    return r < 1 ? 1 : r;
}

/* an effect send that is heard, during one mix: its bus, its gain on the way from g to t by d a frame, its filter (lp_of's
 * coefficient, the last mix's, the two passes' states) */
typedef struct { int k; float *bus, g, d, t, a, was, z, w; } send_run;

/* the sends that are heard: the bus there, and some gain.  Returns how many */
static int sends_begin(rl_voice *v, float *const *sends, uint32_t ramp, int resume, send_run *s)
{
    int n = 0;
    for (int k = 0; k < RL_SENDS; k++) {
        if (!sends || !sends[k]) { v->send_was[k] = 0.0f; continue; }
        if (v->cur_send[k] <= 0.0f && v->send_gain[k] <= 0.0f) continue;
        const float g = v->cur_send[k], t = v->send_gain[k], a = lp_of(v->send_lp_a[k]);
        /* (one that comes on fades in, with its filter as it is to be) */
        const float was = !resume && g > 0.0f && v->send_was[k] != 0.0f ? v->send_was[k] : a;
        s[n++] = (send_run){ k, sends[k], g, (t - g) / (float)ramp, t, a, was, v->send_z[k], v->send_z[RL_SENDS + k] };
    }
    return n;
}
static void sends_end(rl_voice *v, const send_run *s, int n)
{
    for (; n--; s++) {
        v->cur_send[s->k] = s->g; v->send_was[s->k] = s->a;
        v->send_z[s->k] = s->z; v->send_z[RL_SENDS + s->k] = s->w;
    }
}

/* m = the mean of L and R */
static void mean_of(float *m, const float *L, const float *R, uint32_t n)
{
    uint32_t i = 0;
#ifdef __SSE2__
    const __m128 half = _mm_set1_ps(0.5f);
    for (; i + 4 <= n; i += 4) _mm_storeu_ps(m + i, _mm_mul_ps(half, _mm_add_ps(_mm_loadu_ps(L + i), _mm_loadu_ps(R + i))));
#endif
    for (; i < n; i++) m[i] = 0.5f * (L[i] + R[i]);
}

/* the chunk's gain, moved on by it: a constant one in *c and NULL, or one for each frame in G */
static const float *gain_of(float *G, float *g, float d, float t, uint32_t ramp, uint32_t i0, uint32_t n, float *c)
{
    if (*g == t || i0 >= ramp) { *c = *g = t; return NULL; }
    gain_run(G, *g, d, t, ramp, i0, n, g);
    return G;
}

/* dst += y by the send's gain */
static void send_add(send_run *s, const float *y, uint32_t ramp, uint32_t i0, uint32_t n, float *G)
{
    float *dst = s->bus + i0, c;
    const float *gv = gain_of(G, &s->g, s->d, s->t, ramp, i0, n, &c);
    uint32_t i = 0;
    if (!y) return;
    if (gv) {
#ifdef __SSE2__
        for (; i + 4 <= n; i += 4)
            _mm_storeu_ps(dst + i, _mm_add_ps(_mm_loadu_ps(dst + i), _mm_mul_ps(_mm_loadu_ps(y + i), _mm_loadu_ps(gv + i))));
#endif
        for (; i < n; i++) dst[i] += y[i] * gv[i];
    } else {
#ifdef __SSE2__
        const __m128 vc = _mm_set1_ps(c);
        for (; i + 4 <= n; i += 4)
            _mm_storeu_ps(dst + i, _mm_add_ps(_mm_loadu_ps(dst + i), _mm_mul_ps(_mm_loadu_ps(y + i), vc)));
#endif
        for (; i < n; i++) dst[i] += y[i] * c;
    }
}

/* m, the voice in mono, through a send's own filter (into x, where it has one) and onto its bus */
static void send_mix(send_run *s, const float *m, uint32_t ramp, uint32_t i0, uint32_t n, float *x, float *G)
{
    const float *y = m;
    if (i0 < ramp && s->was != s->a) {
        memcpy(x, m, n * sizeof(float));
        lp_glide(x, n, i0, ramp, s->was, s->a, &s->z, &s->w);
        y = x;
    } else if (s->a < 0.0f) {
        s->z = s->w = 0.0f;
        y = NULL;
    } else if (s->a < 1.0f) {
        const float a = s->a;
        float z = s->z, w = s->w;
        for (uint32_t i = 0; i < n; i++) { z += a * (m[i] - z); w += a * (z - w); x[i] = w; }
        s->z = z; s->w = w;
        y = x;
    } else if (n) {
        s->z = s->w = m[n - 1];
    }
    send_add(s, y, ramp, i0, n, G);
}

/* the direct path's filter over left and right; `gliding`: this chunk is in the ramp and the coefficient was `was` */
static void direct_filter(float *L, float *R, uint32_t n, uint32_t i0, uint32_t ramp, int gliding, float was, float a, int once, float s[4])
{
    float z0 = s[0], z1 = s[1], w0 = s[2], w1 = s[3];
    if (gliding) {
        lp_glide(L, n, i0, ramp, was, a, &z0, &w0);
        lp_glide(R, n, i0, ramp, was, a, &z1, &w1);
    } else if (a < 0.0f) {
        memset(L, 0, n * sizeof(float)); memset(R, 0, n * sizeof(float));
        z0 = z1 = w0 = w1 = 0.0f;
    } else if (a < 1.0f && once) {
        for (uint32_t i = 0; i < n; i++) { z0 += a * (L[i] - z0); z1 += a * (R[i] - z1); L[i] = z0; R[i] = z1; }
    } else if (a < 1.0f) {
        for (uint32_t i = 0; i < n; i++) {
            z0 += a * (L[i] - z0); z1 += a * (R[i] - z1);
            w0 += a * (z0 - w0); w1 += a * (z1 - w1);
            L[i] = w0; R[i] = w1;
        }
    } else if (n) {                     /* (off: a filter that comes on goes on from what is heard, without a click) */
        z0 = w0 = L[n - 1]; z1 = w1 = R[n - 1];
    }
    s[0] = z0; s[1] = z1; s[2] = w0; s[3] = w1;
}

/* L and R added to a frame's first two channels, each by its gain: one a frame, or (gl, gr NULL) cl and cr */
static void add_pair(float *dst, uint32_t stride, const float *L, const float *R, const float *gl, const float *gr, float cl, float cr, uint32_t n)
{
    uint32_t i = 0;
#ifdef __SSE2__
    const __m128 vcl = _mm_set1_ps(cl), vcr = _mm_set1_ps(cr);
    for (; stride == 2 && i + 4 <= n; i += 4) {
        const __m128 lv = _mm_mul_ps(_mm_loadu_ps(L + i), gl ? _mm_loadu_ps(gl + i) : vcl);
        const __m128 rv = _mm_mul_ps(_mm_loadu_ps(R + i), gr ? _mm_loadu_ps(gr + i) : vcr);
        _mm_storeu_ps(dst + 2 * i, _mm_add_ps(_mm_loadu_ps(dst + 2 * i), _mm_unpacklo_ps(lv, rv)));
        _mm_storeu_ps(dst + 2 * i + 4, _mm_add_ps(_mm_loadu_ps(dst + 2 * i + 4), _mm_unpackhi_ps(lv, rv)));
    }
#endif
    for (; i < n; i++) { dst[i * stride] += L[i] * (gl ? gl[i] : cl); dst[i * stride + 1] += R[i] * (gr ? gr[i] : cr); }
}

/* the old position's sound under the new one's after a jump, fading out over `total` frames */
static void crossfade(rl_voice *v, const sinc_tab *kt, const bus_run *bus, uint64_t step, uint64_t end, uint32_t nframes, uint32_t total, float *L, float *R, uint32_t n)
{
    float ob[2][MIXCHUNK];
    if (bus) bus_render(v, bus, v->xfade_pos, nframes, n < v->xfade_left ? n : v->xfade_left, ob[0], ob[1]);
    for (uint32_t i = 0; i < n && v->xfade_left; i++) {
        float t = (float)v->xfade_left / (float)total;      /* 1 -> 0 */
        float ol = 0.0f, orr = 0.0f;
        if (v->xfade_pos < end) {
            if (bus) { ol = ob[0][i]; orr = ob[1][i]; }
            else if (kt) read_sinc(v, kt, v->xfade_pos, nframes, &ol, &orr);
            else read_at(v, v->xfade_pos, nframes, &ol, &orr);
        }
        L[i] = L[i] * (1.0f - t) + ol * t;
        R[i] = R[i] * (1.0f - t) + orr * t;
        v->xfade_pos += step;
        if (v->xfade_pos >= end && v->looping) v->xfade_pos %= end;
        v->xfade_left--;
    }
}

/* a voice of one or two channels: onto the first two channels of `out`, or (mono) as their mean by gain[0] */
static int mix_inner(rl_voice *v, float *out, uint32_t ostride, float *mono, float *const *sends, uint32_t frames, uint32_t out_rate, rl_signal_fn signal)
{
    uint32_t nframes = rl_voice_frames(v);
    if (!v->playing || !nframes || !out_rate) return 0;

    const uint64_t end  = (uint64_t)nframes << 32;
    const uint64_t step = voice_step(v, out_rate);
    const uint32_t p0 = rl_voice_play_bytes(v), h0 = v->hist;
    if (voice_inaudible(v, sends, mono != NULL)) {
        if (mono) v->cur_gain[1] = v->gain[1];  /* (not heard on this path; where a mix would have ramped it) */
        return mix_idle(v, step, end, frames, p0, signal);
    }
    const int resume = v->idle;         /* (back from idle: see resume_filter) */
    v->idle = 0;
    if (v->was_mc) { memset(v->lp_z, 0, sizeof(v->lp_z)); v->was_mc = 0; }  /* (from before it went the other way) */

    const sinc_tab *kt = voice_table(v, step);
    bus_run b;
    const bus_run *bus = bus_plan(v, step, out_rate, &b) ? &b : NULL;
    uint32_t wraps = 0;
    int stopped = 0;

    const uint32_t ramp = ramp_of(frames, out_rate);
    float gl = v->cur_gain[0], gr = v->cur_gain[1];
    const float tl = v->gain[0], tr = v->gain[1], dl = (tl - gl) / (float)ramp, dr = (tr - gr) / (float)ramp;
    send_run s[RL_SENDS];
    const int ns = sends_begin(v, sends, ramp, resume, s);
    const float la = lp_of(v->lp_a);
    /* (one that comes on takes its own at once) */
    const float lw = resume || v->lp_once || v->lp_was == 0.0f || (gl == 0.0f && (mono || gr == 0.0f)) ? la : v->lp_was;
    if (resume) resume_filter(v, kt, step, end, nframes, la, v->lp_z);

    /* declick a position jump: crossfade from the old position over ~5 ms */
    const uint32_t xf_total = out_rate / 200 ? out_rate / 200 : 1;
    if (v->xfade_left == RL_XFADE_PENDING) v->xfade_left = xf_total;

    float L[MIXCHUNK], R[MIXCHUNK], M[MIXCHUNK], X[MIXCHUNK], G[MIXCHUNK], G2[MIXCHUNK];
    for (uint32_t i0 = 0; i0 < frames && !stopped; ) {
        const uint32_t want = frames - i0 > MIXCHUNK ? MIXCHUNK : frames - i0;
        uint64_t pos = v->pos;
        const uint32_t n = render_src(v, kt, bus, &pos, step, end, nframes, want, L, R, &wraps, &stopped);
        if (stopped) {
            v->pos = 0;                /* DirectSound rewinds a finished buffer to 0 */
            v->playing = 0;
        } else {
            v->pos = pos;
        }
        if (v->xfade_left) crossfade(v, kt, bus, step, end, nframes, xf_total, L, R, n);
        if (bus) v->bus_at += (uint32_t)(bus->out * n);
        if (may_be_bad(v)) { drop_bad(L, n); drop_bad(R, n); }
        if (v->mono3d || v->tap || ns) mean_of(M, L, R, n);
        if (v->mono3d) { memcpy(L, M, n * sizeof(float)); memcpy(R, M, n * sizeof(float)); }
        if (v->tap) { memcpy(v->tap, M, n * sizeof(float)); v->tap += n; }

        const int in_ramp = i0 < ramp, gliding = in_ramp && lw != la;
        int joint = 0;                  /* the sends filtered with the direct path */
#ifdef MIX_SSE2
#define STEADY(j) (s[j].a > 0.0f && s[j].a < 1.0f && !(in_ramp && s[j].was != s[j].a))
        if (la > 0.0f && la < 1.0f && !gliding && ns && STEADY(0) && !v->lp_once) {
            float f[2][MIXCHUNK], *z = v->lp_z;
            const int two = ns > 1 && STEADY(1);
            float st[8] = { z[0], z[1], s[0].z, two ? s[1].z : 0.0f, z[2], z[3], s[0].w, two ? s[1].w : 0.0f };
            const float a[4] = { la, la, s[0].a, two ? s[1].a : 0.0f };
            lowpass4(L, R, f[0], f[1], n, st, a);
            z[0] = st[0]; z[1] = st[1]; z[2] = st[4]; z[3] = st[5];
            joint = 1 + two;
            for (int j = 0; j < joint; j++) {
                s[j].z = st[2 + j]; s[j].w = st[6 + j];
                send_add(&s[j], f[j], ramp, i0, n, G);
            }
        }
#undef STEADY
#endif
        for (int j = joint; j < ns; j++) send_mix(&s[j], M, ramp, i0, n, X, G);
        if (!joint) direct_filter(L, R, n, i0, ramp, gliding, lw, la, v->lp_once, v->lp_z);

        float cl, cr;
        const float *vl = gain_of(G, &gl, dl, tl, ramp, i0, n, &cl), *vr = gain_of(G2, &gr, dr, tr, ramp, i0, n, &cr);
        if (mono) {
            float *dst = mono + i0;
            mean_of(M, L, R, n);
            if (vl) for (uint32_t i = 0; i < n; i++) dst[i] = M[i] * vl[i];
            else for (uint32_t i = 0; i < n; i++) dst[i] = M[i] * cl;
        } else {
            add_pair(out + (size_t)i0 * ostride, ostride, L, R, vl, vr, cl, cr, n);
        }
        i0 += n;
    }
    v->cur_gain[0] = gl; v->cur_gain[1] = gr;
    v->lp_was = la;
    sends_end(v, s, ns);
    return mix_end(v, step, frames, stopped, p0, h0, wraps, signal);
}

int rl_voice_mix(rl_voice *v, float *out, float *const *sends, uint32_t frames, uint32_t out_rate, rl_signal_fn signal)
{
    if (!v->hrtf || !v->hrtf_set || !v->hrtf_set->dirs)
        return mix_inner(v, out, 2, NULL, sends, frames, out_rate, signal);

    /* HRTF path: render the voice to mono in chunks, then convolve into the stereo output */
    float mono[512];
    int stopped = 0;
    for (uint32_t done = 0; done < frames; ) {
        uint32_t n = frames - done > 512 ? 512 : frames - done;
        int silent = 1;                 /* (nothing rendered: an idle voice, or one that has stopped) */
        if (!stopped && v->playing) {
            float *sub[RL_SENDS];
            for (int k = 0; k < RL_SENDS; k++) sub[k] = sends && sends[k] ? sends[k] + done : NULL;
            memset(mono, 0, n * sizeof(float));
            stopped = mix_inner(v, NULL, 2, mono, sends ? sub : NULL, n, out_rate, signal);
            silent = v->idle;
        }
        rl_hrtf_render(v->hrtf, v->hrtf_set, silent ? NULL : mono, out + done * 2, n);
        done += n;
    }
    return stopped;
}

/* ------------------------------------------------------------------ more than two output channels */

/* every channel of a frame (sources of more than two channels) */
static inline void read_at_n(const rl_voice *v, uint64_t pos, uint32_t nframes, float *x)
{
    uint32_t idx = (uint32_t)(pos >> 32);
    float frac = (float)(uint32_t)pos * (1.0f / 4294967296.0f);
    uint32_t nxt = idx + 1;
    if (v->sfmt == RL_S16 && nxt < nframes) {
        const int16_t *q = (const int16_t *)(const void *)(v->data + (size_t)idx * v->block);
        const int nc = v->channels;
        for (int c = 0; c < nc; c++) {
            float a = q[c] * (1.0f / 32768.0f), b = q[nc + c] * (1.0f / 32768.0f);
            x[c] = a + (b - a) * frac;
        }
        return;
    }
    int have_next = 1;
    if (nxt >= nframes) { if (v->looping) nxt = 0; else have_next = 0; }
    for (int c = 0; c < v->channels; c++) {
        float a = fetch(v, idx, c), b = have_next ? fetch(v, nxt, c) : 0.0f;
        x[c] = a + (b - a) * frac;
    }
}

static inline void read_sinc_n(const rl_voice *v, const sinc_tab *t, uint64_t pos, uint32_t nframes, float *x)
{
    const int T = t->taps;
    const uint32_t f32 = (uint32_t)pos;
    const float *a = t->w + (size_t)(f32 >> 24) * T, *b = a + T;
    const float u = (float)(f32 & 0xFFFFFF) * (1.0f / 16777216.0f);
    float w[SINC_MAXT];
    int kw = 0;
#ifdef __SSE2__
    const __m128 vu = _mm_set1_ps(u);
    for (; kw + 4 <= T; kw += 4) {
        __m128 wa = _mm_loadu_ps(a + kw), wb = _mm_loadu_ps(b + kw);
        _mm_storeu_ps(w + kw, _mm_add_ps(wa, _mm_mul_ps(vu, _mm_sub_ps(wb, wa))));
    }
#endif
    for (; kw < T; kw++) w[kw] = a[kw] + u * (b[kw] - a[kw]);
    const int64_t base = (int64_t)(pos >> 32) - t->half + 1;
    for (int c = 0; c < v->channels; c++) x[c] = 0.0f;
    if (v->sfmt == RL_S16 && base >= 0 && base + T <= (int64_t)nframes) {
        /* inside the buffer: straight through the frames, scaled once at the end */
        const int nc = v->channels;
        const int16_t *q = (const int16_t *)(const void *)(v->data + (size_t)base * v->block);
#ifdef __SSE2__
        const __m128 sc = _mm_set1_ps(1.0f / 32768.0f);
        if (nc == 4) {
            __m128 acc = _mm_setzero_ps();
            for (int k = 0; k < T; k++, q += 4) {
                __m128i s = _mm_loadl_epi64((const __m128i *)q);
                __m128 fv = _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpacklo_epi16(s, s), 16));
                acc = _mm_add_ps(acc, _mm_mul_ps(_mm_set1_ps(w[k]), fv));
            }
            _mm_storeu_ps(x, _mm_mul_ps(acc, sc));
            return;
        }
        if (nc == 6) {
            __m128 acc0 = _mm_setzero_ps();
            float a4 = 0.0f, a5 = 0.0f;
            for (int k = 0; k < T; k++, q += 6) {
                const float wk = w[k];
                __m128i s = _mm_loadl_epi64((const __m128i *)q);
                __m128 fv = _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpacklo_epi16(s, s), 16));
                acc0 = _mm_add_ps(acc0, _mm_mul_ps(_mm_set1_ps(wk), fv));
                a4 += wk * (float)q[4];
                a5 += wk * (float)q[5];
            }
            _mm_storeu_ps(x, _mm_mul_ps(acc0, sc));
            x[4] = a4 * (1.0f / 32768.0f);
            x[5] = a5 * (1.0f / 32768.0f);
            return;
        }
        if (nc == 8) {
            __m128 acc0 = _mm_setzero_ps(), acc1 = _mm_setzero_ps();
            for (int k = 0; k < T; k++, q += 8) {
                const __m128 wv = _mm_set1_ps(w[k]);
                __m128i s = _mm_loadu_si128((const __m128i *)q);
                __m128 f0 = _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpacklo_epi16(s, s), 16));
                __m128 f1 = _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpackhi_epi16(s, s), 16));
                acc0 = _mm_add_ps(acc0, _mm_mul_ps(wv, f0));
                acc1 = _mm_add_ps(acc1, _mm_mul_ps(wv, f1));
            }
            _mm_storeu_ps(x, _mm_mul_ps(acc0, sc));
            _mm_storeu_ps(x + 4, _mm_mul_ps(acc1, sc));
            return;
        }
#endif
#define SINC_N(NC) for (int k = 0; k < T; k++, q += NC) for (int c = 0; c < NC; c++) x[c] += w[k] * (float)q[c]
        switch (nc) {                                  /* constant channel counts unroll */
        case 4: SINC_N(4); break;
        case 6: SINC_N(6); break;
        case 8: SINC_N(8); break;
        default: SINC_N(nc); break;
        }
#undef SINC_N
        for (int c = 0; c < nc; c++) x[c] *= 1.0f / 32768.0f;
        return;
    }
    for (int k = 0; k < T; k++) {
        int64_t n = base + k;
        if (n < 0 || n >= (int64_t)nframes) {
            if (!v->looping) continue;
            n %= (int64_t)nframes;
            if (n < 0) n += nframes;
        }
        for (int c = 0; c < v->channels; c++) x[c] += w[k] * fetch(v, (uint32_t)n, c);
    }
}

/* a source of more than two channels through its conversion matrix (C2DStream with the channel converter) */
static int mix_inner_mc(rl_voice *v, float *out, uint32_t nout, float *const *sends, uint32_t frames, uint32_t out_rate,
                        rl_signal_fn signal)
{
    uint32_t nframes = rl_voice_frames(v);
    if (!v->playing || !nframes || !out_rate) return 0;
    const uint64_t end  = (uint64_t)nframes << 32;
    const uint64_t step = voice_step(v, out_rate);
    const uint32_t p0 = rl_voice_play_bytes(v), h0 = v->hist;
    const float la = lp_of(v->lp_a);     /* (a 3D buffer with 3D off, with EAX) */
    /* (gain[0] is the level of every channel here.  A source whose LFE goes through the bass limiter, or that is
     * damped, is never idle: the limiter and the filters follow the source whatever its level, and what they hold while
     * idle would be wrong once it is heard again) */
    if (la == 1.0f && !(v->mc_lfe >= 0 && v->mc_lfe < v->channels && v->mc_lfe < RL_MAXOUT) && voice_inaudible(v, sends, 1)) {
        v->cur_gain[1] = v->cur_gain[0];
        return mix_idle(v, step, end, frames, p0, signal);
    }
    const int resume = v->idle;
    const float lw = resume || v->lp_was == 0.0f || v->cur_gain[0] == 0.0f ? la : v->lp_was;
    if (resume || !v->was_mc) memset(v->mc_z, 0, sizeof(v->mc_z));     /* (what they held then is long past) */
    v->was_mc = 1;
    v->idle = 0;
    const sinc_tab *kt = voice_table(v, step);
    uint32_t wraps = 0;
    int stopped = 0;
    const int nch = v->channels > RL_MAXOUT ? RL_MAXOUT : v->channels, check = may_be_bad(v);
    const uint32_t no = nout > RL_MAXOUT ? RL_MAXOUT : nout;

    const uint32_t ramp = ramp_of(frames, out_rate);
    float g = v->cur_gain[0];
    const float dg = (v->gain[0] - g) / (float)ramp;
    send_run s[RL_SENDS];
    const int ns = sends_begin(v, sends, ramp, resume, s);
    const uint32_t xf_total = out_rate / 200 ? out_rate / 200 : 1;
    if (v->xfade_left == RL_XFADE_PENDING) v->xfade_left = xf_total;
    const int lfe = v->mc_lfe, fl = no > 0 ? 0 : -1, fr = no > 1 ? 1 : -1;
    /* the matrix's non-zero entries (most are zero) */
    int ne = 0;
    uint8_t es[RL_MAXOUT * RL_MAXOUT], ec[RL_MAXOUT * RL_MAXOUT];
    float eg[RL_MAXOUT * RL_MAXOUT];
    for (uint32_t c = 0; c < no; c++)
        for (int k = 0; k < nch; k++)
            if (v->mc[k][c] != 0.0f) { es[ne] = (uint8_t)k; ec[ne] = (uint8_t)c; eg[ne] = v->mc[k][c]; ne++; }

    for (uint32_t i = 0; i < frames; i++) {
        if (i < ramp) { g += dg; for (int j = 0; j < ns; j++) s[j].g += s[j].d; }
        else { g = v->gain[0]; for (int j = 0; j < ns; j++) s[j].g = s[j].t; }
        float x[RL_MAXOUT] = { 0 }, ox[RL_MAXOUT] = { 0 };
        if (kt) read_sinc_n(v, kt, v->pos, nframes, x); else read_at_n(v, v->pos, nframes, x);
        if (v->xfade_left) {
            float t = (float)v->xfade_left / (float)xf_total;
            if (v->xfade_pos < end) {
                if (kt) read_sinc_n(v, kt, v->xfade_pos, nframes, ox); else read_at_n(v, v->xfade_pos, nframes, ox);
            }
            for (int c = 0; c < nch; c++) x[c] = x[c] * (1.0f - t) + ox[c] * t;
            v->xfade_pos += step;
            if (v->xfade_pos >= end && v->looping) v->xfade_pos %= end;
            v->xfade_left--;
        }
        if (check) for (int c = 0; c < nch; c++) if (bad_sample(x[c])) x[c] = 0.0f;
        if (ns) {
            float m = 0.0f;
            for (int c = 0; c < nch; c++) m += x[c];
            m /= (float)nch;
            for (int j = 0; j < ns; j++) {
                send_run *q = &s[j];
                float y = m;
                if (i < ramp && q->was != q->a) lp_glide(&y, 1, i, ramp, q->was, q->a, &q->z, &q->w);
                else if (q->a < 0.0f) y = q->z = q->w = 0.0f;
                else if (q->a < 1.0f) { q->z += q->a * (m - q->z); y = q->w += q->a * (q->z - q->w); }
                else if (i + 1 == frames) q->z = q->w = m;
                q->bus[i] += y * q->g;
            }
        }
        if (i < ramp && lw != la) for (int c = 0; c < nch; c++) lp_glide(x + c, 1, i, ramp, lw, la, v->mc_z + 2 * c, v->mc_z + 2 * c + 1);
        else if (la < 0.0f) for (int c = 0; c < nch; c++) x[c] = v->mc_z[2 * c] = v->mc_z[2 * c + 1] = 0.0f;
        else if (la < 1.0f)
            for (int c = 0; c < nch; c++) {
                float *z = v->mc_z + 2 * c;
                z[0] += la * (x[c] - z[0]);
                x[c] = z[1] += la * (z[0] - z[1]);
            }
        else if (i + 1 == frames) for (int c = 0; c < nch; c++) v->mc_z[2 * c] = v->mc_z[2 * c + 1] = x[c];
        float bass = 0.0f;
        if (lfe >= 0 && lfe < nch)
            bass = rl_bass_limit(&v->lfe_lim, x[lfe] * RL_LFE_IN_GAIN) * RL_LFE_OUT_GAIN;
        float *o = out + (size_t)i * nout;
        float acc[RL_MAXOUT] = { 0 };
        for (int e = 0; e < ne; e++) acc[ec[e]] += x[es[e]] * eg[e];
        if (fl >= 0) acc[fl] += bass;
        if (fr >= 0) acc[fr] += bass;
        for (uint32_t c = 0; c < no; c++) o[c] += acc[c] * g;
        v->pos += step;
        if (v->pos >= end) {
            if (v->looping) {
                wraps += (uint32_t)(v->pos / end);   /* (a division, as render_src) */
                v->pos %= end;
            } else {
                v->pos = 0;
                v->playing = 0;
                stopped = 1;
                break;
            }
        }
    }
    v->cur_gain[0] = v->cur_gain[1] = g;
    v->lp_was = la;
    sends_end(v, s, ns);
    return mix_end(v, step, frames, stopped, p0, h0, wraps, signal);
}

#define ROUTE_CHUNK 512

/* CMSS-3D: the voice's pair (with its volume and pan) through the upmixer onto the speakers */
static int mix_cmss(rl_voice *v, float *out, uint32_t nout, float *const *sends, uint32_t frames, uint32_t out_rate,
                    rl_signal_fn signal)
{
    float pair[ROUTE_CHUNK * 2], l[ROUTE_CHUNK], r[ROUTE_CHUNK], bit[12][ROUTE_CHUNK], tmp[ROUTE_CHUNK * 2];
    uint32_t m = rl_cmss3_mask(v->cmss), done = 0;
    int stopped = 0;
    /* a voice silent for a second: the upmixer's and the virtualizer's tails are long gone (what is left is ALchemy's
     * 1e-8 input dither, -160 dB), so they are not run until it plays again: the upmixer keeps its block timing
     * (rl_cmss3_skip), the rest of their state holds */
    const uint32_t tail = out_rate ? out_rate : 48000;
    while (done < frames) {
        uint32_t n = frames - done > ROUTE_CHUNK ? ROUTE_CHUNK : frames - done;
        int silent = 1;                 /* (nothing rendered: idle, or stopped) */
        if (!v->playing) {
            if (!v->cmss_draining) {
                v->cmss_draining = 1;
                v->cmss_tail = 2 * rl_cmss3_block(v->cmss);
            }
            if (!v->cmss_tail) break;
        }
        memset(pair, 0, n * 2 * sizeof(float));
        int ran_inner = 0;
        if (!stopped && v->playing) {
            float *sub[RL_SENDS];
            ran_inner = 1;
            for (int k = 0; k < RL_SENDS; k++) sub[k] = sends && sends[k] ? sends[k] + done : NULL;
            stopped = mix_inner(v, pair, 2, NULL, sends ? sub : NULL, n, out_rate, signal);
            silent = v->idle;
            if (stopped || !v->playing) {
                if (!v->cmss_draining) {
                    v->cmss_draining = 1;
                    v->cmss_tail = 2 * rl_cmss3_block(v->cmss);
                }
                stopped = 0;
            }
        }
        if (!ran_inner)
            v->cmss_tail = v->cmss_tail > n ? v->cmss_tail - n : 0;
        if (!silent) v->quiet = 0;
        else if (v->quiet >= tail) { rl_cmss3_skip(v->cmss, n); done += n; continue; }
        else v->quiet += n;
        for (uint32_t i = 0; i < n; i++) { l[i] = pair[2 * i]; r[i] = pair[2 * i + 1]; }
        float *o[12];
        for (int b = 0; b < 12; b++) o[b] = (m >> b) & 1 ? bit[b] : NULL;
        rl_cmss3_process(v->cmss, l, r, o, n);
        float *dst = out + (size_t)done * nout;
        if (v->cmss_virt) {
            /* stereo device: the quad through the converter's virtualizer (mode 3, or 0 on headphones) */
            static float zero[ROUTE_CHUNK];
            float *ch[ALRV_NOUT] = { bit[0], bit[1], zero, bit[4], bit[5], zero, zero, zero };
            if (nout == 2) {
                rl_virt_process(v->cmss_virt, ch, dst, n, tmp);
            } else {
                memset(pair, 0, n * 2 * sizeof(float));
                rl_virt_process(v->cmss_virt, ch, pair, n, tmp);
                for (uint32_t i = 0; i < n; i++) { dst[i * nout] += pair[2 * i]; dst[i * nout + 1] += pair[2 * i + 1]; }
            }
        } else {
            for (int b = 0; b < 12; b++) {
                int c = v->cmss_idx[b];
                if (!o[b] || c < 0 || (uint32_t)c >= nout) continue;
                for (uint32_t i = 0; i < n; i++) dst[i * nout + c] += bit[b][i];
            }
        }
        done += n;
    }
    return !v->playing && (!v->cmss_draining || !v->cmss_tail);
}

int rl_voice_mix_n(rl_voice *v, float *out, uint32_t nout, float *const *sends, uint32_t frames, uint32_t out_rate,
                   rl_signal_fn signal)
{
    if (v->mc_on && v->channels > 2) return mix_inner_mc(v, out, nout, sends, frames, out_rate, signal);
    if (v->cmss && v->channels == 2) return mix_cmss(v, out, nout, sends, frames, out_rate, signal);
    int hrtf = v->hrtf && v->hrtf_set && v->hrtf_set->dirs;
    if (!v->route_on) {
        if (nout == 2) return rl_voice_mix(v, out, sends, frames, out_rate, signal);
        if (!hrtf) return mix_inner(v, out, nout, NULL, sends, frames, out_rate, signal);
    }
    /* render the pair (and the mono sum) in chunks, then spread them over the speakers */
    float pair[ROUTE_CHUNK * 2], mono[ROUTE_CHUNK];
    const uint32_t no = nout > RL_MAXOUT ? RL_MAXOUT : nout;
    uint32_t ramp = out_rate / 200 ? out_rate / 200 : 1, done = 0;
    int stopped = 0;
    float w[3][RL_MAXOUT] = { { 0 } }, dw[3][RL_MAXOUT] = { { 0 } };
    for (int k = 0; k < 3; k++)
        for (uint32_t c = 0; c < no; c++) {
            w[k][c] = v->route_on ? v->rc[k][c] : (k == 2 ? 0.0f : (uint32_t)k == c ? 1.0f : 0.0f);
            float t = v->route_on ? v->rt[k][c] : w[k][c];
            dw[k][c] = (t - w[k][c]) / (float)ramp;
        }
    /* the weights ramp only when a target moved (an unchanged one would step by 0 for the whole ramp) */
    uint32_t left = 0;
    for (int k = 0; k < 3; k++) for (uint32_t c = 0; c < no; c++) if (dw[k][c] != 0.0f) left = ramp;
    while (done < frames) {
        uint32_t n = frames - done > ROUTE_CHUNK ? ROUTE_CHUNK : frames - done;
        int src_silent = 1;             /* (the voice rendered nothing: idle, or stopped) */
        if (!stopped && v->playing) {
            float *sub[RL_SENDS];
            for (int k = 0; k < RL_SENDS; k++) sub[k] = sends && sends[k] ? sends[k] + done : NULL;
            if (hrtf) {
                memset(mono, 0, n * sizeof(float));
                stopped = mix_inner(v, NULL, 2, mono, sends ? sub : NULL, n, out_rate, signal);
            } else {
                memset(pair, 0, n * 2 * sizeof(float));
                stopped = mix_inner(v, pair, 2, NULL, sends ? sub : NULL, n, out_rate, signal);
            }
            src_silent = v->idle;
        }
        /* the pair is the HRTF's output (its tail may outlast the voice's sound), the mono sum the voice's own */
        int out_silent = src_silent;
        if (hrtf) {
            memset(pair, 0, n * 2 * sizeof(float));
            out_silent = rl_hrtf_render(v->hrtf, v->hrtf_set, src_silent ? NULL : mono, pair, n);
        }
        if (out_silent && !left) { done += n; continue; }  /* all zero, the weights not moving: nothing to add */
        if (src_silent) {                                  /* (buffers the voice did not write) */
            memset(mono, 0, n * sizeof(float));
            if (!hrtf) memset(pair, 0, n * 2 * sizeof(float));
        } else if (!hrtf) {
            uint32_t j = 0;
#ifdef __SSE2__
            const __m128 half = _mm_set1_ps(0.5f);
            for (; j + 4 <= n; j += 4) {
                __m128 p0 = _mm_loadu_ps(pair + 2 * j), p1 = _mm_loadu_ps(pair + 2 * j + 4);
                __m128 pl = _mm_shuffle_ps(p0, p1, _MM_SHUFFLE(2, 0, 2, 0));
                __m128 pr = _mm_shuffle_ps(p0, p1, _MM_SHUFFLE(3, 1, 3, 1));
                _mm_storeu_ps(mono + j, _mm_mul_ps(half, _mm_add_ps(pl, pr)));
            }
#endif
            for (; j < n; j++) mono[j] = 0.5f * (pair[2 * j] + pair[2 * j + 1]);
        }
        uint32_t i = 0;
#ifdef MIX_SSE2
        /* the ramp, four speakers at a time (there is room for eight weights; two left over are half of four, and no
         * layout has an odd number) */
        for (; !(no & 1) && i < n && left; i++, left--) {
            float *o = out + (size_t)(done + i) * nout;
            const __m128 l = _mm_set1_ps(pair[2 * i]), r = _mm_set1_ps(pair[2 * i + 1]), m = _mm_set1_ps(mono[i]);
            for (uint32_t c = 0; c < no; c += 4) {
                const __m128 w0 = _mm_add_ps(_mm_loadu_ps(w[0] + c), _mm_loadu_ps(dw[0] + c));
                const __m128 w1 = _mm_add_ps(_mm_loadu_ps(w[1] + c), _mm_loadu_ps(dw[1] + c));
                const __m128 w2 = _mm_add_ps(_mm_loadu_ps(w[2] + c), _mm_loadu_ps(dw[2] + c));
                const __m128 s = _mm_add_ps(_mm_add_ps(_mm_mul_ps(l, w0), _mm_mul_ps(r, w1)), _mm_mul_ps(m, w2));
                _mm_storeu_ps(w[0] + c, w0); _mm_storeu_ps(w[1] + c, w1); _mm_storeu_ps(w[2] + c, w2);
                if (no - c >= 4) _mm_storeu_ps(o + c, _mm_add_ps(_mm_loadu_ps(o + c), s));
                else _mm_storel_pi((__m64 *)(void *)(o + c),
                                   _mm_add_ps(_mm_loadl_pi(_mm_setzero_ps(), (const __m64 *)(const void *)(o + c)), s));
            }
        }
#endif
        for (; i < n && left; i++, left--) {                /* the ramp */
            for (int k = 0; k < 3; k++) for (uint32_t c = 0; c < no; c++) w[k][c] += dw[k][c];
            float *o = out + (size_t)(done + i) * nout;
            const float l = pair[2 * i], r = pair[2 * i + 1], m = mono[i];
            for (uint32_t c = 0; c < no; c++) o[c] += l * w[0][c] + r * w[1][c] + m * w[2][c];
        }
#ifdef __SSE2__
        if (i < n && no == 4) {
            const __m128 w0 = _mm_loadu_ps(w[0]), w1 = _mm_loadu_ps(w[1]), w2 = _mm_loadu_ps(w[2]);
            for (; i < n; i++) {
                float *o = out + (size_t)(done + i) * nout;
                __m128 lv = _mm_set1_ps(pair[2 * i]), rv = _mm_set1_ps(pair[2 * i + 1]), mv = _mm_set1_ps(mono[i]);
                __m128 s = _mm_add_ps(_mm_add_ps(_mm_mul_ps(lv, w0), _mm_mul_ps(rv, w1)), _mm_mul_ps(mv, w2));
                _mm_storeu_ps(o, _mm_add_ps(_mm_loadu_ps(o), s));
            }
        } else if (i < n && no == 6) {
            const __m128 w0 = _mm_loadu_ps(w[0]), w1 = _mm_loadu_ps(w[1]), w2 = _mm_loadu_ps(w[2]);
            for (; i < n; i++) {
                float *o = out + (size_t)(done + i) * nout;
                const float l = pair[2 * i], r = pair[2 * i + 1], m = mono[i];
                __m128 s = _mm_add_ps(_mm_add_ps(_mm_mul_ps(_mm_set1_ps(l), w0), _mm_mul_ps(_mm_set1_ps(r), w1)),
                                      _mm_mul_ps(_mm_set1_ps(m), w2));
                _mm_storeu_ps(o, _mm_add_ps(_mm_loadu_ps(o), s));
                o[4] += l * w[0][4] + r * w[1][4] + m * w[2][4];
                o[5] += l * w[0][5] + r * w[1][5] + m * w[2][5];
            }
        } else if (i < n && no == 8) {
            const __m128 w0a = _mm_loadu_ps(w[0]), w1a = _mm_loadu_ps(w[1]), w2a = _mm_loadu_ps(w[2]);
            const __m128 w0b = _mm_loadu_ps(w[0] + 4), w1b = _mm_loadu_ps(w[1] + 4), w2b = _mm_loadu_ps(w[2] + 4);
            for (; i < n; i++) {
                float *o = out + (size_t)(done + i) * nout;
                __m128 lv = _mm_set1_ps(pair[2 * i]), rv = _mm_set1_ps(pair[2 * i + 1]), mv = _mm_set1_ps(mono[i]);
                __m128 sa = _mm_add_ps(_mm_add_ps(_mm_mul_ps(lv, w0a), _mm_mul_ps(rv, w1a)), _mm_mul_ps(mv, w2a));
                __m128 sb = _mm_add_ps(_mm_add_ps(_mm_mul_ps(lv, w0b), _mm_mul_ps(rv, w1b)), _mm_mul_ps(mv, w2b));
                _mm_storeu_ps(o, _mm_add_ps(_mm_loadu_ps(o), sa));
                _mm_storeu_ps(o + 4, _mm_add_ps(_mm_loadu_ps(o + 4), sb));
            }
        }
#endif
        for (; i < n; i++) {                               /* the weights held */
            float *o = out + (size_t)(done + i) * nout;
            const float l = pair[2 * i], r = pair[2 * i + 1], m = mono[i];
            for (uint32_t c = 0; c < no; c++) o[c] += l * w[0][c] + r * w[1][c] + m * w[2][c];
        }
        done += n;
    }
    /* the weights reached: a call shorter than the ramp continues from here next time */
    if (v->route_on) {
        if (!left) memcpy(v->rc, v->rt, sizeof(v->rc));
        else for (int k = 0; k < 3; k++) for (uint32_t c = 0; c < no; c++) v->rc[k][c] = w[k][c];
    }
    return stopped;
}
