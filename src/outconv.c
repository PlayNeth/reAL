/* reAL - the mix converted to the device's integer formats.  See outconv.h.
 *
 * Built without -ffast-math (build.sh): the rounding is ALchemy's, to the bit. */
#include <emmintrin.h>
#include "outconv.h"

/* ALchemy rounds with x + 1.5e-8f + 1.5 * 2^52 in a double, whose low half is then the whole number: the nearest,
 * and the 1.5e-8 takes an exact half upwards (a float of this size is never within 1.5e-8 of a half without being
 * one).  That is floor(x + 0.5): the same for every float there is, within the range (checked on all of them).
 * The floor without a call to the C library's per sample: truncation (cvttsd2si), one down below 0.  Exact for
 * every value the callers let through (|v| < 2^31) */
static inline int32_t nearest(float v)
{
    const double d = (double)v + 0.5;
    int32_t i = _mm_cvttsd_si32(_mm_set_sd(d));
    if ((double)i > d) i--;
    return i;
}

int16_t rl_out_s16_one(float x, uint32_t *dither)
{
    float v = x * 32768.0f;
    if (dither && x != 0.0f) {
        /* two even spreads of one step each, summed: -1 to 1 step, most often near 0 */
        uint32_t s = *dither ? *dither : 0x9e3779b9u;
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        *dither = s;
        v += (float)((int32_t)(s & 0xffff) - (int32_t)(s >> 16)) * (1.0f / 65536.0f);
    }
    if (!(v < 32767.5f)) return v != v ? 0 : 32767;        /* (a NaN: nothing) */
    if (v < -32768.0f) return -32768;
    return (int16_t)nearest(v);
}

int32_t rl_out_s32_one(float x, int fixed)
{
    const float v = x * 2147483648.0f;
    /* (ALchemy's test lets full scale exactly through to the rounding, where it wraps to the lowest value) */
    if (!fixed && v == 2147483648.0f) return -2147483647 - 1;
    if (!(v < 2147483648.0f)) return v != v ? 0 : 2147483647;
    if (v < -2147483648.0f) return -2147483647 - 1;
    return (int32_t)nearest(v);
}

#ifdef __SSE2__
static inline __m128i nearest2_pd(__m128d v)
{
    const __m128d d = _mm_add_pd(v, _mm_set1_pd(0.5));
    const __m128i i = _mm_cvttpd_epi32(d);
    const __m128d gt = _mm_cmpgt_pd(_mm_cvtepi32_pd(i), d);
    const __m128i corr = _mm_shuffle_epi32(_mm_castpd_si128(gt), _MM_SHUFFLE(2, 0, 2, 0));
    return _mm_add_epi32(i, corr);
}
#endif

void rl_out_s16(int16_t *dst, const float *src, uint32_t n, uint32_t *dither)
{
    uint32_t i = 0;
#ifdef __SSE2__
    if (!dither) {
        const __m128 sc = _mm_set1_ps(32768.0f), lo = _mm_set1_ps(-32768.0f), hi = _mm_set1_ps(32767.5f);
        const __m128i zero = _mm_setzero_si128();
        for (; i + 4 <= n; i += 4) {
            const __m128 v = _mm_mul_ps(_mm_loadu_ps(src + i), sc);
            if (_mm_movemask_ps(_mm_and_ps(_mm_cmpge_ps(v, lo), _mm_cmplt_ps(v, hi))) == 0xF) {
                const __m128i i0 = nearest2_pd(_mm_cvtps_pd(v));
                const __m128i i1 = nearest2_pd(_mm_cvtps_pd(_mm_movehl_ps(v, v)));
                const __m128i p = _mm_packs_epi32(_mm_unpacklo_epi64(i0, i1), zero);
                _mm_storel_epi64((__m128i *)(dst + i), p);
            } else {
                for (uint32_t k = 0; k < 4; k++) dst[i + k] = rl_out_s16_one(src[i + k], NULL);
            }
        }
    } else {
        /* four at a time, the generator's steps one after the other: the same numbers as one by one.  A group with a 0 in
         * it, which takes none, or with a sample to be held within the range, goes one by one */
        const __m128 sc = _mm_set1_ps(32768.0f), lo = _mm_set1_ps(-32768.0f), hi = _mm_set1_ps(32767.5f), z = _mm_setzero_ps();
        const __m128 u = _mm_set1_ps(1.0f / 65536.0f);
        const __m128i m16 = _mm_set1_epi32(0xffff);
        uint32_t s = *dither;
        for (; i + 4 <= n; i += 4) {
            const __m128 x = _mm_loadu_ps(src + i);
            uint32_t q[4], t = s ? s : 0x9e3779b9u;
            for (int k = 0; k < 4; k++) { t ^= t << 13; t ^= t >> 17; t ^= t << 5; q[k] = t; }
            const __m128i r = _mm_set_epi32((int)q[3], (int)q[2], (int)q[1], (int)q[0]);
            const __m128 v = _mm_add_ps(_mm_mul_ps(x, sc),
                _mm_mul_ps(_mm_cvtepi32_ps(_mm_sub_epi32(_mm_and_si128(r, m16), _mm_srli_epi32(r, 16))), u));
            if (_mm_movemask_ps(_mm_and_ps(_mm_cmpneq_ps(x, z), _mm_and_ps(_mm_cmpge_ps(v, lo), _mm_cmplt_ps(v, hi)))) == 0xF) {
                const __m128i i0 = nearest2_pd(_mm_cvtps_pd(v)), i1 = nearest2_pd(_mm_cvtps_pd(_mm_movehl_ps(v, v)));
                _mm_storel_epi64((__m128i *)(dst + i), _mm_packs_epi32(_mm_unpacklo_epi64(i0, i1), _mm_setzero_si128()));
                s = t;
            } else {
                *dither = s;
                for (uint32_t k = 0; k < 4; k++) dst[i + k] = rl_out_s16_one(src[i + k], dither);
                s = *dither;
            }
        }
        *dither = s;
    }
#endif
    for (; i < n; i++) dst[i] = rl_out_s16_one(src[i], dither);
}

void rl_out_s32(int32_t *dst, const float *src, uint32_t n, int fixed)
{
    uint32_t i = 0;
#ifdef __SSE2__
    const __m128 sc = _mm_set1_ps(2147483648.0f), lo = _mm_set1_ps(-2147483648.0f), hi = _mm_set1_ps(2147483648.0f);
    for (; i + 4 <= n; i += 4) {
        const __m128 v = _mm_mul_ps(_mm_loadu_ps(src + i), sc);
        if (_mm_movemask_ps(_mm_and_ps(_mm_cmpge_ps(v, lo), _mm_cmplt_ps(v, hi))) == 0xF) {
            const __m128i i0 = nearest2_pd(_mm_cvtps_pd(v));
            const __m128i i1 = nearest2_pd(_mm_cvtps_pd(_mm_movehl_ps(v, v)));
            _mm_storeu_si128((__m128i *)(dst + i), _mm_unpacklo_epi64(i0, i1));
        } else {
            for (uint32_t k = 0; k < 4; k++) dst[i + k] = rl_out_s32_one(src[i + k], fixed);
        }
    }
#endif
    for (; i < n; i++) dst[i] = rl_out_s32_one(src[i], fixed);
}
