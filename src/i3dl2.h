/* reAL: DirectSound's I3DL2 environmental reverb (GUID_DSFX_STANDARD_I3DL2REVERB), Windows XP SP3's dsdmo.dll
 * (5.3.2600.5512) translated instruction for instruction (src/i3dl2.inc, tools/i3dl2/asm2c.py) so that it
 * computes bit for bit what the original does.  Platform independent, but for x86: the set-up code keeps the
 * original's x87 arithmetic in long double, the process kernels are SSE2 (i3dl2_sse2.h). */
#ifndef REAL_I3DL2_H
#define REAL_I3DL2_H
#include <stdint.h>

typedef struct i3dl2 i3dl2;
#define I3DL2_FIX_QUALITY 1     /* the default quality (2, as GetQuality reports it) is the one that runs; in the
                                 * original the object's own copy stays 0 until SetQuality, so it runs at half rate */
#define I3DL2_FIX_RING 2        /* Process leaves the data as it is while a delay line it runs has length 0: the
                                 * original makes such lines at up to about 200 Hz, and up to about 670 Hz at the
                                 * odd qualities, and its wrap-around loops on them never end */
#define I3DL2_FIX_HFROOT 4      /* the HF filter's coefficient (6ca5a1a0) takes a root that rounding can take below 0 when
                                 * the HF reference is a multiple of the rate the reverb runs at (11025 at 22050 Hz at
                                 * half rate, with some room HF values): the original's NaN then fills the output; the
                                 * fix takes the root of 0 there */
#define I3DL2_FIX_SETQUALITY 8  /* a change from an even quality to an odd one through SetParam (index 12) goes on as
                                 * SetQuality does (its GetAllParameters and SetAllParameters after the SetParam): the
                                 * original runs the odd quality on coefficients worked out for the even one, into NaN */
#define I3DL2_REF_KERNELS 0x100 /* tests, built with -DI3DL2_REFERENCE: the kernels as i3dl2.inc has them */
i3dl2 *i3dl2_new(uint32_t fixes);
/* the fixes that can change at any time (I3DL2_FIX_RING, I3DL2_FIX_HFROOT, I3DL2_FIX_SETQUALITY) */
void i3dl2_set_fixes(i3dl2 *r, uint32_t fixes);
void i3dl2_free(i3dl2 *r);
/* the format (tag 1: PCM 8/16, tag 3: float 32; mono or stereo): the effect starts over with its parameters */
int i3dl2_set_format(i3dl2 *r, unsigned tag, unsigned channels, unsigned rate, unsigned bits);
/* IMediaParams::SetParam / GetParam (13 parameters: the DSFXI3DL2Reverb fields, then the quality) */
int i3dl2_set_param(i3dl2 *r, int index, float v);
float i3dl2_get_param(const i3dl2 *r, int index);
/* the value GetParam, GetAllParameters and what is built on them (SetQuality, a format set) read, without the effect
 * set to it: IMediaParams' envelopes (dsfx.c) keep the newest segment's end there */
void i3dl2_store_param(i3dl2 *r, int index, float v);
/* a bit for each parameter stored by the original's own code (SetParam, SetAllParameters, SetPreset, SetQuality, a
 * format set) since the last call: SetAllParameters stops at the first one refused */
uint32_t i3dl2_take_stored(i3dl2 *r);
/* IDirectSoundFXI3DL2Reverb */
int i3dl2_set_all(i3dl2 *r, const void *params);       /* DSFXI3DL2Reverb, 48 bytes */
int i3dl2_get_all(i3dl2 *r, void *params);
int i3dl2_set_preset(i3dl2 *r, uint32_t preset);
int i3dl2_get_preset(i3dl2 *r, uint32_t *preset);
int i3dl2_set_quality(i3dl2 *r, int32_t quality);
int i3dl2_get_quality(i3dl2 *r, int32_t *quality);
void i3dl2_discontinuity(i3dl2 *r);
/* in place, frames of the format */
void i3dl2_process(i3dl2 *r, void *data, uint32_t frames);
/* debugging: the original's object (0x4c8 bytes) as it stands, a function's frame (tests only) */
void i3dl2_object(const i3dl2 *r, void *out);
void i3dl2_frame(i3dl2 *r, uint32_t fn, void *out);

#endif
