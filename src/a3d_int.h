/* reAL: Aureal A3D 2.0, what a3d.c (the COM side) and a3dwalk.c (what is worked out once a frame) share */
#ifndef REAL_A3D_INT_H
#define REAL_A3D_INT_H
#include <math.h>
#include "real.h"

enum { F_REFLECT = 2, F_DIRECT = 8, F_OCCLUDE = 0x40 };                 /* features */
enum { RM_MONO = 1, RM_REFLECT = 4, RM_OCCLUDE = 8, RM_NATIVE = 0x20 }; /* a source's render mode */
enum { ST_PLAYING = 1, ST_LOOPING = 4, ST_WAITING = 0x1000 };         /* (8, reflections still sounding, is IA3d5's) */
enum { P_IDLE, P_PENDING, P_PLAYING };

typedef struct a3d_root a3d_root;
typedef struct a3d_source a3d_source;
typedef struct a3d_list a3d_list;
/* what a game's geometry is made of, in the order it came: polygons (Begin's mode: 2 lines, 3 triangles, 4 quads, SUB an
 * opening in the polygon before), materials bound and lists called */
enum { EL_MATERIAL, EL_LIST, EL_TRI = 3, EL_QUAD = 4 };
#define EL_SUB 0x80000000u
#define EL_NO_OCCLUDE 1
#define EL_NO_REFLECT 2
typedef struct {
    DWORD kind;
    union {
        struct { float v[4][3], n[3], open; const float *open_at; DWORD flags, tag; } p;    /* (open_at: read at each Flush) */
        float mat[4];           /* reflectance, transmittance: gain and high frequencies */
        a3d_list *list;         /* (referenced) */
    };
} a3d_el;
typedef struct { a3d_el *e; UINT32 n, cap; } a3d_els;
struct a3d_source {
    const void *vtbl;
    LONG ref;
    a3d_root *root;             /* NULL once the root is gone: no buffer then */
    a3d_source *next;
    IDirectSoundBuffer *buf;
    IDirectSound3DBuffer *b3d;
    WAVEFORMATEX fmt;
    BOOL has_fmt;
    DWORD size, type;
    int play, looping;
    float pos[3], vel[3], front[3], up[3], ang[3];
    float cone_in, cone_out, cone_gain, dmin, dmax;
    DWORD dmode, render, transform;
    float gain, pitch, doppler, dscale, eq, eq_curve, priority, pan[2], rdelay, rgain;
    float mat[16];              /* where BindSource put it */
    float audibility, alpha;
    float occ_to[2], occ[2], occ_rate[2], occ_dt[2], occ_factor;   /* gain and high frequencies: wanted, now, a second's change */
    UINT32 traces;
    a3d_list *occ_list;         /* the wall of the last time, looked at first (fixes=false) */
    UINT32 occ_at;
    float occ_mat[4];
    rl_echo_to echo[RL_ECHOES]; /* the reflections it has, each in its place while its polygon gives one */
    struct { DWORD tag; UINT32 at; float p[3]; } wall[RL_ECHOES];       /* (p: where the image was, from the listener) */
    UINT32 echo_id;
    int echoes;
    float heard[2];             /* the last walk's faintest and loudest (fixes=false) */
    DWORD set_rate;             /* what the buffer was last given */
    LONG set_vol, set_pan;
    BOOL by_ang;                /* the orientation was given as angles */
    BOOL dist_set;              /* SetMinMaxDistance called: the default is 1 and 5000 m in whatever unit there is */
    BOOL flat_only;             /* no buffer of the other kind to be had for this sound */
    DSBPOSITIONNOTIFY *marks;   /* SetWaveEvent's */
    DWORD n_marks;
};
typedef struct a3d_material { const void *vtbl; LONG ref; float refl[2], trans[2], refl_hf, trans_hf; char name[64]; } a3d_material;
struct a3d_list {
    const void *vtbl;
    LONG ref;
    a3d_root *root;             /* NULL once that is gone */
    a3d_list *next;
    a3d_els els;
    UINT32 at;                  /* where in the root's recording it began */
    BOOL recording, begun, ended, failed, called;
};
#define DEPTH 32
#define BIG 3.4e38f             /* near a float's end: no limit, but finite */
struct a3d_root {
    const void *vtbl, *vtbl_lst, *vtbl_geom;
    LONG ref;
    IDirectSound *ds;
    a3d_source *sources;
    int version;                /* the newest interface asked for: 3 or 4 */
    DWORD features, coop, cs_hand;
    BOOL cs_set;
    float out_gain, units, doppler, dscale, eq, eq_curve, max_delay, bias, hf;
    DWORD fallback;
    /* the listener, within its matrix */
    float lpos[3], lvel[3], lfront[3], lup[3], lang[3], lmat[16];
    BOOL by_ang;
    float head[2][3];           /* front and up at the last Flush that had them */
    /* geometry */
    float stack[DEPTH][16];
    int depth;
    DWORD enabled, rmode, refl_every, occl_every;
    float gscale, dlscale, bloat, opening;
    DWORD begin;
    int per, nv;
    float v[4][3];              /* the polygon being given */
    const float *open_at;
    DWORD pflags, tag;
    a3d_els geo, rec;           /* what is there, and what is being recorded into lists */
    int recording;
    a3d_list *lists;
    float bound[4], first[4];   /* the material bound outside a list, and as it was at the last Clear */
    float walked[4];            /* the last one a walk came by */
    LONGLONG t_flush, t_trace;  /* microseconds */
    float dt;
    UINT32 frames;
    DWORD said;
};

static inline void xform(const float *m, const float *v, float w, float *o)    /* a point (w 1) or a direction (0) */
{
    const float x = v[0], y = v[1], z = v[2];
    for (int k = 0; k < 3; k++) o[k] = m[k] * x + m[4 + k] * y + m[8 + k] * z + m[12 + k] * w;
}
static inline float dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static inline void set3(float *d, float x, float y, float z) { d[0] = x; d[1] = y; d[2] = z; }
static inline void cross(const float *a, const float *b, float *o)
{ set3(o, a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]); }
static inline void unit(float *v)
{
    const float n = sqrtf(dot(v, v));
    if (n > 0.0f) { v[0] /= n; v[1] /= n; v[2] /= n; }
}

/* a3dwalk.c, both under a3d.c's lock */
void a3d_frame(a3d_root *r);                    /* a Flush: every source worked out and given to its buffer */
void a3d_echoes_off(a3d_source *s);             /* no reflections any more */
/* a3d.c, under its lock */
void a3d_source_remake(a3d_source *s);         /* its buffer again, now that it is to be 3D or no longer */

#endif
