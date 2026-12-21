/* Shared small DSP math and float-bit helpers (platform independent). */
#ifndef REAL_DSP_UTIL_H
#define REAL_DSP_UTIL_H

#include <math.h>
#include <stdint.h>
#include <string.h>

/* Finite test by bit pattern: safe under -ffast-math (which folds isinf/isnan). */
static inline int rl_isfinite_f(float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    __asm__("" : "+r"(u));
    return (u & 0x7f800000u) != 0x7f800000u;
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
