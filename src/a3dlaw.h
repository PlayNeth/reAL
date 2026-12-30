/* reAL: A3D's rules (a3dlaw.c) */
#ifndef REAL_A3DLAW_H
#define REAL_A3DLAW_H
#include "spatial.h"

/* the feedback of a one-pole low-pass at 48 kHz, run twice (rl_buffer.a3d_pole), for high frequencies less by `alpha` (0 to 1) */
float rl_a3d_pole(float alpha);

/* A sound with its 3D off (A3D 2.0's mono sources, A3D 1.x's DS3DMODE_DISABLE) is 2 dB louder than one a metre ahead, not as
 * loud as one that never had any: 3.5 dB less than that at reAL's levels (measured: 2.07 and 1.8 dB) */
#define RL_A3D_MONO 0.6683f

/* A3D 1.x: a level for each ear, the low-pass, and whether the sound is at the listener, with no direction.
 * absorb: IA3d's SetHFAbsorbFactor; old: the game has not said which A3D 1.x it was made for (IA3d2's RegisterVersion) */
typedef struct { float ear[2], pole; int flat; } rl_a3d1_at;
void rl_a3d1_place(const rl_listener3d *l, const rl_source3d *s, float absorb, int old, rl_a3d1_at *o);
float rl_a3d1_doppler(const rl_listener3d *l, const rl_source3d *s);

#endif
