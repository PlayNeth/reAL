/* reAL - the echoes of a sound off the walls (A3D's first reflections): up to 16 copies of it, each late by its own
 * time, damped by its own low-pass and from its own direction.
 * Platform independent. */
#ifndef REAL_ECHO_H
#define REAL_ECHO_H

#include <stdint.h>
#include "hrtf.h"
#include "speakers.h"

#define RL_ECHOES 16                /* a source's, at most */
#define RL_ECHO_MAX_S 8.0f          /* no later than this, in seconds */
#define RL_ECHO_DIRS 61             /* with an HRTF: the directions they come from (rl_echo_dir) */

/* one echo as wanted */
typedef struct rl_echo_to {
    int      on;
    uint32_t id;                    /* which one: another in the same place in the list takes nothing over from it */
    float    az, el, dist;          /* degrees, clockwise from ahead and up; metres */
    float    delay, gain;           /* seconds after the direct sound; linear */
    float    hold;                  /* seconds it stays silent when it is new (what it would have played then is lost) */
    float    pole;                  /* the feedback of a one-pole low-pass at 48 kHz, run twice: 0 (none) to 0.999 */
} rl_echo_to;

/* one echo as played: from the source's past, onto some of the output's buses */
typedef struct rl_echo_ray {
    uint32_t delay, n;
    uint32_t hold;                  /* frames of silence still to come, and of the fade after them */
    float    a, z, z2;              /* the low-pass y += a (x - y), and its y: the first time and the second */
    uint8_t  to[RL_MAXOUT];
    float    w[RL_MAXOUT];
} rl_echo_ray;

typedef struct rl_echo {
    struct rl_echo *next;
    float   *ring;                  /* what the source played, before its own level and damping */
    uint32_t size, w;               /* (a power of two), where the next frame goes */
    uint32_t silent;                /* frames of silence it was last fed */
    uint32_t gen, rate;             /* the output it was worked out for */
    int      fed, busy;             /* this period; any echo on */
    int      left;                  /* its buffer is gone, or plays something else */
    struct { rl_echo_to want; rl_echo_ray cur, nxt; uint32_t fade, id; int on, dirty; } e[RL_ECHOES];
} rl_echo;

/* where the echoes of every source go: with an HRTF one bus for each direction, convolved once however many echoes come
 * from there; else one for each speaker */
typedef struct rl_echo_out {
    uint32_t gen, rate, n, frames, cap;
    uint32_t tail;                  /* frames the HRTF still has to give: periods to go on with, echoes or not */
    rl_layout lay;
    float   *bus;
    uint8_t  used[RL_ECHO_DIRS];
    rl_hrtf_voice *hv;
    const rl_hrtf_set *set;
} rl_echo_out;

/* the output's rate, layout and HRTF (NULL: none): anew each time.  returns 0 without memory */
int  rl_echo_out_init(rl_echo_out *o, const rl_hrtf_set *set, const rl_layout *lay, uint32_t rate);
void rl_echo_out_free(rl_echo_out *o);
/* a period: begin, every source's feed and run, end (which adds to the mix).  begin returns 0 without memory */
int  rl_echo_begin(rl_echo_out *o, uint32_t frames);
void rl_echo_end(rl_echo_out *o, float *mix);

rl_echo *rl_echo_new(void);
void rl_echo_free(rl_echo *e);
/* the echoes from now on: one that changes, comes or goes does so over 20 ms */
void rl_echo_set(rl_echo *e, const rl_echo_to to[RL_ECHOES]);
/* what the source plays in this period, NULL for nothing.  returns 0 without memory */
int  rl_echo_feed(rl_echo *e, const rl_echo_out *o, const float *in);
void rl_echo_run(rl_echo *e, rl_echo_out *o);
/* tests: 1 damps the echoes one by one, not up to four at once, to compare against */
extern int rl_echo_one_by_one;
/* is there more to come without more sound? */
int  rl_echo_ringing(const rl_echo *e);

/* the bus for a direction, and a bus's own */
int  rl_echo_dir(float az, float el);
void rl_echo_dir_of(int k, float *az, float *el);

#endif
