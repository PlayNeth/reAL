/* reAL: A3D's rules (a3dlaw.c) */
#ifndef REAL_A3DLAW_H
#define REAL_A3DLAW_H
#include "spatial.h"

/* the feedback of a one-pole low-pass at 48 kHz, run twice (rl_buffer.a3d_pole), for high frequencies less by `alpha` (0 to 1) */
float rl_a3d_pole(float alpha);

/* A3D 1.x: a level for each ear, the low-pass, and whether the sound is at the listener, with no direction.
 * absorb: IA3d's SetHFAbsorbFactor */
typedef struct { float ear[2], pole; int flat; } rl_a3d1_at;
void rl_a3d1_place(const rl_listener3d *l, const rl_source3d *s, float absorb, rl_a3d1_at *o);
float rl_a3d1_doppler(const rl_listener3d *l, const rl_source3d *s);

#endif
