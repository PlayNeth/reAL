/* Shared small DSP math and float-bit helpers (platform independent). */
#ifndef REAL_DSP_UTIL_H
#define REAL_DSP_UTIL_H

#include <math.h>
#include <stdint.h>
#include <string.h>

/* Finite test by bit pattern: safe under -ffast-math (which folds isinf/isnan; the empty asm keeps clang, told there is no
 * NaN, from dropping this one). */
static inline int rl_isfinite_f(float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    __asm__("" : "+r"(u));
    return (u & 0x7f800000u) != 0x7f800000u;
}

/* A 32-bit integer and a float, little endian, into a file's bytes; return the place after. */
static inline uint8_t *rl_put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
    return p + 4;
}
static inline uint8_t *rl_putf(uint8_t *p, float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    return rl_put32(p, u);
}

/* Modified Bessel function I0(x) for Kaiser window design. */
static inline double rl_bessel_i0(double x)
{
    double sum = 1.0, term = 1.0, q = x * x * 0.25;
    for (int k = 1; k < 64 && term > 1e-12 * sum; k++) {
        term *= q / ((double)k * k);
        sum += term;
    }
    return sum;
}

/* Millibels -> linear as ALchemy computes it: 2^(log2(10) * (float)(mb * 0.0005)). */
static inline float rl_mb_lin(int32_t mb)
{
    float x = (float)((double)mb * 0.0005000000237487257);
    return (float)exp2((double)3.321928024291992f * (double)x);
}

#endif
