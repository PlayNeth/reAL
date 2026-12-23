#include "hrtf.h"
#include "dsp_util.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifdef __SSE2__
#include <emmintrin.h>
#endif

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static float rdf(const uint8_t *p) { uint32_t u = rd32(p); float f; memcpy(&f, &u, 4); return f; }

/* the resampling kernel: sinc windowed by a Kaiser window (beta 8), RS_HALF zero crossings either side */
#define RS_HALF 12
/* resampled filters begin this many of the set's samples early: a minimum phase response starts at its peak, and what the
 * kernel puts before that would be cut off (up to 5 dB of the top octaves at 192 kHz).  The whole set is that much later
 * (0.08 ms) */
#define RS_AHEAD 4
static double rs_kernel(double x)
{
    if (x <= -RS_HALF || x >= RS_HALF) return 0.0;
    const double r = x / RS_HALF, w = rl_bessel_i0(8.0 * sqrt(1.0 - r * r)) / rl_bessel_i0(8.0);
    return x == 0.0 ? 1.0 : sin(M_PI * x) / (M_PI * x) * w;
}

#define hfin rl_isfinite_f

/* a coefficient an impulse response can have: finite and below 2^20 in magnitude (larger finite ones overflowed to
 * inf where the lookup and the resampling add them up) */
static int hcoef(float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    __asm__("" : "+r"(u));
    return (u & 0x7fffffffu) < 0x49800000u;
}

/* a user's reAL_hrtf.bin is checked as the SOFA path checks its file: a sane rate, finite elevations rising ring by
 * ring (the lookup divides by their differences), finite coefficients of a sane size */
int rl_hrtf_load(rl_hrtf_set *set, const void *data, uint32_t size, uint32_t out_rate)
{
    const uint8_t *p = data, *end = p + size;
    memset(set, 0, sizeof(*set));
    if (size < 20 || memcmp(p, "RLHRTF01", 8)) return 0;
    uint32_t rate = rd32(p + 8), taps = rd32(p + 12), nr = rd32(p + 16);
    p += 20;
    if (rate < 8000 || rate > 384000 || !taps || taps > RL_HRTF_MAX_TAPS || !nr || nr > RL_HRTF_MAX_RINGS) return 0;
    uint32_t n = 0;
    for (uint32_t r = 0; r < nr; r++) {
        if (p + 8 > end) return 0;
        set->ring_el[r] = rdf(p);
        if (!hfin(set->ring_el[r]) || (r && !(set->ring_el[r] > set->ring_el[r - 1]))) return 0;
        set->ring_naz[r] = rd32(p + 4);
        set->ring_first[r] = n;
        if (!set->ring_naz[r] || set->ring_naz[r] > 1024) return 0;
        n += set->ring_naz[r];
        p += 8;
    }
    if ((uint64_t)(end - p) < (uint64_t)n * (8 + 8 * taps)) return 0;
    set->dirs = calloc(n, sizeof(rl_hrtf_filter));
    if (!set->dirs) return 0;

    /* resampling of the filters if the device doesn't run at the measured rate */
    double ratio = out_rate ? (double)out_rate / rate : 1.0;
    uint32_t otaps = (uint32_t)ceil(ratio == 1.0 ? taps : (taps + RS_AHEAD) * ratio);
    if (otaps > RL_HRTF_MAX_TAPS) otaps = RL_HRTF_MAX_TAPS;
    float tmp[RL_HRTF_MAX_TAPS];
    /* band-limited resampling: each output tap is the response at k / ratio through a Kaiser-windowed sinc whose
     * cutoff is the lower of the two Nyquist frequencies (linear interpolation aliased below the measured rate and
     * dulled the top octave above it), scaled by 1 / ratio to keep the gain.  The weights are the same for every
     * filter: worked out once. */
    double *rw = NULL;
    uint32_t rw_n = 0, rw_j0[RL_HRTF_MAX_TAPS], rw_len[RL_HRTF_MAX_TAPS];
    if (ratio != 1.0) {
        const double c = ratio < 1.0 ? ratio : 1.0, half = RS_HALF / c;
        rw_n = (uint32_t)(2.0 * half) + 2;
        if (rw_n > taps + 2) rw_n = taps + 2;     /* (a row takes at most taps weights) */
        rw = malloc((size_t)otaps * rw_n * sizeof(double));
        if (!rw) { free(set->dirs); set->dirs = NULL; return 0; }
        for (uint32_t k = 0; k < otaps; k++) {
            const double t = k / ratio - RS_AHEAD;
            long j0 = (long)ceil(t - half), j1 = (long)floor(t + half);
            if (j0 < 0) j0 = 0;
            if (j1 > (long)taps - 1) j1 = (long)taps - 1;
            rw_j0[k] = (uint32_t)j0;
            rw_len[k] = j1 >= j0 ? (uint32_t)(j1 - j0 + 1) : 0;
            for (uint32_t j = 0; j < rw_len[k]; j++) rw[(size_t)k * rw_n + j] = rs_kernel((t - (double)(j0 + j)) * c) * c / ratio;
        }
    }
    for (uint32_t i = 0; i < n; i++) {
        rl_hrtf_filter *f = &set->dirs[i];
        f->delay[0] = rdf(p) * (float)ratio;
        f->delay[1] = rdf(p + 4) * (float)ratio;
        for (int ch = 0; ch < 2; ch++) {    /* (a file's delay inside the history the convolution reads) */
            const float dmax = (float)(RL_HRTF_HIST - RL_HRTF_MAX_TAPS - 1 - 3);   /* (3: up to 4 samples go in before
                                                                             * the first of them is convolved) */
            uint32_t u;                     /* (NaN by its bits: fast math folds the comparisons) */
            memcpy(&u, &f->delay[ch], 4);
            __asm__("" : "+r"(u));
            if ((u & 0x7fffffffu) > 0x7f800000u || f->delay[ch] < 0.0f) f->delay[ch] = 0.0f;
            else if (f->delay[ch] > dmax) f->delay[ch] = dmax;
        }
        p += 8;
        for (int ch = 0; ch < 2; ch++) {
            for (uint32_t k = 0; k < taps; k++) { tmp[k] = rdf(p + 4 * k); if (!hcoef(tmp[k])) tmp[k] = 0.0f; }
            p += 4 * taps;
            if (ratio == 1.0) {
                memcpy(f->coef[ch], tmp, taps * sizeof(float));
            } else {
                for (uint32_t k = 0; k < otaps; k++) {
                    const double *w = rw + (size_t)k * rw_n;
                    double acc = 0.0;
                    for (uint32_t j = 0; j < rw_len[k]; j++) acc += tmp[rw_j0[k] + j] * w[j];
                    f->coef[ch][k] = (float)acc;
                }
            }
        }
    }
    free(rw);
    set->rate = out_rate ? out_rate : rate;
    set->taps = ratio == 1.0 ? taps : otaps;
    set->n_rings = nr;
    set->n_dirs = n;
    return 1;
}

void rl_hrtf_free(rl_hrtf_set *set)
{
    free(set->dirs);
    memset(set, 0, sizeof(*set));
}

static void mix_filter(rl_hrtf_filter *o, const rl_hrtf_filter *a, float w, uint32_t taps, int first)
{
    for (int ch = 0; ch < 2; ch++) {
        if (first) { o->delay[ch] = 0.0f; memset(o->coef[ch], 0, sizeof(o->coef[ch])); }
        o->delay[ch] += a->delay[ch] * w;
        for (uint32_t k = 0; k < taps; k++) o->coef[ch][k] += a->coef[ch][k] * w;
    }
}

/* filter on one ring at azimuth az (linear between the two neighbouring measurements) */
static void ring_lookup(const rl_hrtf_set *s, uint32_t r, float az, rl_hrtf_filter *o, float w, int first)
{
    uint32_t n = s->ring_naz[r];
    const rl_hrtf_filter *d = s->dirs + s->ring_first[r];
    if (n == 1) { mix_filter(o, d, w, s->taps, first); return; }
    float pos = az * n / 360.0f;
    uint32_t i0 = (uint32_t)floorf(pos) % n, i1 = (i0 + 1) % n;
    float fr = pos - floorf(pos);
    mix_filter(o, d + i0, w * (1.0f - fr), s->taps, first);
    mix_filter(o, d + i1, w * fr, s->taps, 0);
}

void rl_hrtf_lookup(const rl_hrtf_set *s, float az, float el, rl_hrtf_filter *out)
{
    az = fmodf(az, 360.0f);
    if (az < 0.0f) az += 360.0f;
    uint32_t nr = s->n_rings;
    if (el <= s->ring_el[0]) { ring_lookup(s, 0, az, out, 1.0f, 1); return; }
    if (el >= s->ring_el[nr - 1]) { ring_lookup(s, nr - 1, az, out, 1.0f, 1); return; }
    uint32_t r = 0;
    while (r + 1 < nr && s->ring_el[r + 1] < el) r++;
    float fr = (el - s->ring_el[r]) / (s->ring_el[r + 1] - s->ring_el[r]);
    ring_lookup(s, r, az, out, 1.0f - fr, 1);
    ring_lookup(s, r + 1, az, out, fr, 0);
}

void rl_hrtf_voice_reset(rl_hrtf_voice *v)
{
    memset(v, 0, sizeof(*v));
    v->quiet = RL_HRTF_HIST;
}

void rl_hrtf_voice_restart(rl_hrtf_voice *v)
{
    memset(v->hist, 0, sizeof(v->hist));
    v->w = 0;
    v->quiet = RL_HRTF_HIST;
    if (v->have_cur) { v->cur = v->target; v->dirty = 0; }
}

void rl_hrtf_voice_set(rl_hrtf_voice *v, const rl_hrtf_filter *f)
{
    /* reversed (coef[RL_HRTF_MAX_TAPS - 1 - k] = h[k]) so the convolution reads both arrays forwards */
    v->target.delay[0] = f->delay[0];
    v->target.delay[1] = f->delay[1];
    for (int ch = 0; ch < 2; ch++)
        for (int k = 0; k < RL_HRTF_MAX_TAPS; k++)
            v->target.coef[ch][RL_HRTF_MAX_TAPS - 1 - k] = f->coef[ch][k];
    if (!v->have_cur) { v->cur = v->target; v->have_cur = 1; v->dirty = 0; }
    else if (v->dirty || memcmp(&v->target, &v->cur, sizeof(v->cur))) v->dirty = 1;   /* (the same filter: no fade) */
}

static inline void conv(const rl_hrtf_voice *v, const rl_hrtf_filter *f, uint32_t taps, uint32_t w, float *l, float *r)
{
    const uint32_t mask = RL_HRTF_HIST - 1;
    float acc[2];
    for (int ch = 0; ch < 2; ch++) {
        uint32_t d = (uint32_t)(f->delay[ch] + 0.5f);
        /* x[w - d - k] for k < taps is contiguous: x0[j] = x[w - d - (taps - 1) + j] */
        const float *x0 = v->hist + ((w - d) & mask) + RL_HRTF_HIST - (taps - 1);
        const float *c = f->coef[ch] + RL_HRTF_MAX_TAPS - taps;          /* reversed: c[j] = h[taps - 1 - j] */
        float a = 0.0f;
        uint32_t j = 0;
#ifdef __SSE2__
        __m128 va = _mm_setzero_ps();
        for (; j + 4 <= taps; j += 4)
            va = _mm_add_ps(va, _mm_mul_ps(_mm_loadu_ps(c + j), _mm_loadu_ps(x0 + j)));
        __m128 sh = _mm_add_ps(va, _mm_movehl_ps(va, va));
        sh = _mm_add_ss(sh, _mm_shuffle_ps(sh, sh, 1));
        a = _mm_cvtss_f32(sh);
#endif
        for (; j < taps; j++) a += c[j] * x0[j];
        acc[ch] = a;
    }
    *l = acc[0];
    *r = acc[1];
}

int rl_hrtf_render(rl_hrtf_voice *v, const rl_hrtf_set *s, const float *in, float *out, uint32_t frames)
{
    const uint32_t mask = RL_HRTF_HIST - 1, taps = s->taps;
    if (!frames) return 1;                  /* (a pending crossfade would write one) */
    /* silence on a history of silence: every window the convolution reads is zero, so the output is exactly zero;
     * only what the block would have moved moves (the write position, a pending crossfade, which ends within a
     * block) */
    if (v->quiet >= RL_HRTF_HIST) {
        uint32_t k = in ? 0 : frames;
        if (in) while (k < frames && in[k] == 0.0f) k++;
        if (k == frames) {
            v->w += frames;
            if (v->dirty && frames) { v->cur = v->target; v->dirty = 0; }
            return 1;
        }
    }
    uint32_t q = v->quiet;
    /* crossfade from cur to target across this block (at most ~5 ms) */
    uint32_t xf = 0;
    if (v->dirty) {
        xf = s->rate / 200;
        if (xf > frames) xf = frames;
        if (xf < 1) xf = 1;
    }
    uint32_t n = 0;
    uint32_t d0 = (uint32_t)(v->cur.delay[0] + 0.5f), d1 = (uint32_t)(v->cur.delay[1] + 0.5f);
    for (; n < xf; n++) {
        const float x = in ? in[n] : 0.0f;
        v->hist[v->w & mask] = x;
        v->hist[(v->w & mask) + RL_HRTF_HIST] = x;
        q = x == 0.0f ? (q < RL_HRTF_HIST ? q + 1 : q) : 0;
        float l, r, l2, r2, t = (float)(n + 1) / (float)xf;
        conv(v, &v->cur, taps, v->w, &l, &r);
        conv(v, &v->target, taps, v->w, &l2, &r2);
        l += (l2 - l) * t;
        r += (r2 - r) * t;
        if (n + 1 == xf) {
            v->cur = v->target;
            v->dirty = 0;
            d0 = (uint32_t)(v->cur.delay[0] + 0.5f);
            d1 = (uint32_t)(v->cur.delay[1] + 0.5f);
        }
        out[n * 2] += l;
        out[n * 2 + 1] += r;
        v->w++;
    }
#ifdef __SSE2__
    const float *cL = v->cur.coef[0] + RL_HRTF_MAX_TAPS - taps;
    const float *cR = v->cur.coef[1] + RL_HRTF_MAX_TAPS - taps;
    for (; n + 4 <= frames; n += 4) {
        const uint32_t w0 = v->w;
        for (uint32_t k = 0; k < 4; k++) {
            const float x = in ? in[n + k] : 0.0f;
            const uint32_t idx = (w0 + k) & mask;
            v->hist[idx] = x;
            v->hist[idx + RL_HRTF_HIST] = x;
            q = x == 0.0f ? (q < RL_HRTF_HIST ? q + 1 : q) : 0;
        }
        const uint32_t i0 = (w0 - d0) & mask, i1 = (w0 - d1) & mask;
        if (i0 <= RL_HRTF_HIST - 4 && i1 <= RL_HRTF_HIST - 4) {
            const float *x0L = v->hist + i0 + RL_HRTF_HIST - (taps - 1);
            const float *x0R = v->hist + i1 + RL_HRTF_HIST - (taps - 1);
            __m128 accL = _mm_setzero_ps(), accR = _mm_setzero_ps();
            if (d0 == d1) {
                for (uint32_t j = 0; j < taps; j++) {
                    const __m128 xv = _mm_loadu_ps(x0L + j);
                    accL = _mm_add_ps(accL, _mm_mul_ps(_mm_set1_ps(cL[j]), xv));
                    accR = _mm_add_ps(accR, _mm_mul_ps(_mm_set1_ps(cR[j]), xv));
                }
            } else {
                for (uint32_t j = 0; j < taps; j++) {
                    accL = _mm_add_ps(accL, _mm_mul_ps(_mm_set1_ps(cL[j]), _mm_loadu_ps(x0L + j)));
                    accR = _mm_add_ps(accR, _mm_mul_ps(_mm_set1_ps(cR[j]), _mm_loadu_ps(x0R + j)));
                }
            }
            const __m128 lo = _mm_unpacklo_ps(accL, accR);
            const __m128 hi = _mm_unpackhi_ps(accL, accR);
            _mm_storeu_ps(out + n * 2, _mm_add_ps(_mm_loadu_ps(out + n * 2), lo));
            _mm_storeu_ps(out + n * 2 + 4, _mm_add_ps(_mm_loadu_ps(out + n * 2 + 4), hi));
        } else {
            for (uint32_t k = 0; k < 4; k++) {
                float l, r;
                conv(v, &v->cur, taps, w0 + k, &l, &r);
                out[(n + k) * 2] += l;
                out[(n + k) * 2 + 1] += r;
            }
        }
        v->w = w0 + 4;
    }
#endif
    for (; n < frames; n++) {
        const float x = in ? in[n] : 0.0f;
        v->hist[v->w & mask] = x;
        v->hist[(v->w & mask) + RL_HRTF_HIST] = x;
        q = x == 0.0f ? (q < RL_HRTF_HIST ? q + 1 : q) : 0;
        float l, r;
        conv(v, &v->cur, taps, v->w, &l, &r);
        out[n * 2] += l;
        out[n * 2 + 1] += r;
        v->w++;
    }
    v->quiet = q;
    return 0;
}
