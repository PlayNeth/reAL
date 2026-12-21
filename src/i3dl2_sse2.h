/* reAL: what the I3DL2 reverb's process kernels on SSE2 doubles (i3dl2_sse2.inc, generated) stand on.  The original's
 * x87 runs at 53-bit precision, a double's, and what it keeps goes through floats, so nothing gets near the range where
 * the x87's wider exponent would show: the samples are the same as i3dl2.inc's, bit for bit (tests/test_i3dl2.c), but for which NaN a NaN
 * is.
 * m is the arena less I3_BASE, so an address of the emulated machine is an offset in it. */
#ifndef REAL_I3DL2_SSE2_H
#define REAL_I3DL2_SSE2_H
#include <emmintrin.h>

typedef union { uint32_t u; float f; } s2_slot;     /* a stack slot of the original's */

/* fistp, rounding to nearest (the control word i3dl2_process sets) */
static inline int32_t s2_fist(double v) { return _mm_cvtsd_si32(_mm_set_sd(v)); }
/* 6ca59e90: a float to 16 bits, saturated (what doesn't fit 32 bits is INT32_MIN, as fistp's) */
static inline int32_t s2_fist16(float v)
{
    int32_t i = _mm_cvtss_si32(_mm_set_ss(v));
    return i > 0x7fff ? 0x7fff : i < -0x8000 ? -0x8000 : i;
}
/* the flags: the operands and the result of the last instruction that set them, read by the jumps after it */
#pragma push_macro("I3P")
#undef I3P
#define I3P(a) ((uint8_t *)((uintptr_t)m + (uint32_t)(a)))
#undef FLAGS_ADD
#undef FLAGS_SUB
#undef FLAGS_CMP
#undef FLAGS_AND
#undef FLAGS_TEST
#undef FLAGS_XOR
#undef FLAGS_INC
#undef FLAGS_DEC
#undef FLAGS_SHL
#undef FLAGS_SHR
#undef FLAGS_SAR
#undef FLAGS8_TEST
#undef FLAGS8_ADD
#define FLAGS_ADD(a, b)   (fa = (a), fb = (b), fr = fa + fb)
#define FLAGS_SUB(a, b)   (fa = (a), fb = (b), fr = fa - fb)
#define FLAGS_CMP         FLAGS_SUB
#define FLAGS_AND(a, b)   (fr = (a) & (b))
#define FLAGS_TEST        FLAGS_AND
#define FLAGS_XOR(a, b)   (fr = (a) ^ (b))
#define FLAGS_INC(a)      (fr = (a) + 1)
#define FLAGS_DEC(a)      (fr = (a) - 1)
#define FLAGS_SHL(a, n)   (fr = (a) << (n))
#define FLAGS_SHR(a, n)   (fr = (a) >> (n))
#define FLAGS_SAR(a, n)   (fr = (uint32_t)((int32_t)(a) >> (n)))
#define FLAGS8_TEST(a, b) (fr = (a) & (b) & 0xffu)
#define FLAGS8_ADD(a, b)  (fr = ((a) + (b)) & 0xffu)
#include "i3dl2_sse2.inc"
#pragma pop_macro("I3P")

#endif
