/* reAL: Aureal A3D 2.0 (IA3d4), for games that ask COM for it (a3d=on).
 *
 * A3D 2.0 is a COM library of its own (a3dapi.dll) that came with the sound card's drivers.  A game makes CLSID_A3dApi
 * and, where that works, plays its 3D sounds as A3D sources in place of DirectSound3D's: position, velocity, gain,
 * pitch and an "Eq" (0 dull to 1), with the level's walls handed over for occlusion and reflections.  Here a source is
 * one of reAL's own buffers with 3D control, so it goes through the same mixer, HRTF and speaker panning as the rest.
 *
 * Answers as Aureal's a3dapi.dll 3.02 does on Windows 11 without its card (tests/a3dtest.c nocoop) in the root's
 * calls, the listener, the matrices and the geometry's, but for what says that there is a card: here there is one, with
 * occlusion and reflections.  That DLL makes no source there, so the sources and the rules below are the re-a3d-api
 * reconstruction's, not measured.  Worked out once a frame, in Flush:
 *   distance   gain = min / (min + scale (d - min)), scale the root's times the source's; past max it holds, or is
 *              silent with A3D_MUTE
 *   Eq         the product of the root's, the source's (each through a polynomial) and the distance's,
 *              1 - scale (d - min) / (17 min + d), as the feedback of a one-pole low-pass
 *   Doppler    (c - vl) / (c - vs) with c = 340.5 m/s over the scales
 *   occlusion  the line from the listener to the sound against the polygons: where one is in the way the gain and the
 *              high frequencies are its material's transmittance (the latter through the Eq's polynomial), reached over
 *              half a second, or at once for a sound that starts
 *   reflections  each polygon that would show the sound as a mirror does gives one, up to 16: from where the image is,
 *              its material's reflectance times the image's own distance gain and Eq, later by the way's extra length
 *              (15 times a second at most; echo.c plays them)
 * What is set between two Flushes waits for the second, a Play too.
 *
 * Polygons stay from one Flush to the next until Clear.  A list records them once, to be called after each Clear (as
 * Unreal does, one for each surface of the level). */
#define COBJMACROS
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "real.h"
#include "a3d.h"

#define G(n, a, b, c, d0, d1, d2, d3, d4, d5, d6, d7) \
    static const GUID n = { a, b, c, { d0, d1, d2, d3, d4, d5, d6, d7 } }
G(CLSID_A3dApi_,    0x92fa2c24, 0x253c, 0x11d2, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);
G(IID_A3d3,         0xc398e560, 0xd90b, 0x11d1, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);
G(IID_A3d4,         0xe4c40280, 0xccba, 0x11d2, 0x9d, 0xcf, 0x00, 0x50, 0x04, 0x11, 0x58, 0x2f);
G(IID_A3dGeom,      0xc398e561, 0xd90b, 0x11d1, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);
G(IID_A3dSource,    0xc398e562, 0xd90b, 0x11d1, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);
G(IID_A3dListener,  0xc398e563, 0xd90b, 0x11d1, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);
G(IID_A3dList,      0xc398e564, 0xd90b, 0x11d1, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);
G(IID_A3dMaterial,  0xc398e565, 0xd90b, 0x11d1, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);

#define ERR(n) ((HRESULT)(0x80040000u | (n)))
enum { E_CREATEBUF = 10, E_NODATA = 15, E_STOP = 18, E_NEEDFMT = 19, E_NOTSOURCE = 21, E_OUTSIDE = 26, E_NOBEGIN = 28,
       E_BADBEGIN = 29, E_UNIMPL = 55, E_NOTREQ = 61, E_NOTSUP = 62, E_BEFOREINIT = 63, E_NATIVE = 65, E_FMTSET = 68, E_CSONCE = 75, E_NORMAL = 27 };
enum { E_MEMORY = 1, E_BOXLATE = 67, E_LISTCLOSED = 72, E_LISTNOTBEGUN = 73 };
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
struct a3d_root {
    const void *vtbl, *vtbl_lst, *vtbl_geom;
    LONG ref;
    IDirectSound *ds;
    IDirectSoundBuffer *primary;
    IDirectSound3DListener *lst;
    a3d_source *sources;
    int version;                /* the newest interface asked for: 3 or 4 */
    DWORD features, coop, cs_hand;
    BOOL cs_set;
    float out_gain, units, doppler, dscale, eq, eq_curve, max_delay, bias, hf;
    DWORD fallback;
    /* the listener, within its matrix */
    float lpos[3], lvel[3], lfront[3], lup[3], lang[3], lmat[16];
    BOOL by_ang;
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

static const float s_id[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
/* One lock for all of A3D, never deleted: a source may be released on another thread (Unreal's timer does) while its
 * root goes.  Taken before the device's */
static CRITICAL_SECTION s_cs;
static INIT_ONCE s_once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK init_lock(INIT_ONCE *o, void *p, void **c) { (void)o; (void)p; (void)c; InitializeCriticalSection(&s_cs); return TRUE; }
#define ENTER() EnterCriticalSection(&s_cs)
#define LEAVE() LeaveCriticalSection(&s_cs)

/* the Eq's curve, SetEq's of the root and of a source */
static float eq_curve(float e)
{
    float c = e * (3.7264376f + e * (-17.449827f + e * (43.63063f + e * (-52.999165f + e * (27.087683f + e * (0.77741671f - e * 3.7731748f))))));
    return c < 0.0f ? 0.0f : c > 1.0f ? 1.0f : c;
}
static void xform(const float *m, const float *v, float w, float *o)    /* a point (w 1) or a direction (0) */
{
    const float x = v[0], y = v[1], z = v[2];
    for (int k = 0; k < 3; k++) o[k] = m[k] * x + m[4 + k] * y + m[8 + k] * z + m[12 + k] * w;
}
static void mul(const float *a, const float *b, float *out)     /* a point goes through a, then b */
{
    float t[16];
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) {
        t[4 * i + j] = 0.0f;
        for (int k = 0; k < 4; k++) t[4 * i + j] += a[4 * i + k] * b[4 * k + j];
    }
    memcpy(out, t, sizeof(t));
}
static float dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void set3(float *d, float x, float y, float z) { d[0] = x; d[1] = y; d[2] = z; }
static void cross(const float *a, const float *b, float *o)
{ set3(o, a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]); }
static void unit(float *v)
{
    const float n = sqrtf(dot(v, v));
    if (n > 0.0f) { v[0] /= n; v[1] /= n; v[2] /= n; }
}

typedef struct { float pos[3], vel[3], front[3], up[3], right[3]; } a3d_ears;

/* ---------------------------------------------------------------- occlusion */

static a3d_el *el_add(a3d_els *g, DWORD kind)
{
    if (g->n == g->cap) {
        const UINT32 cap = g->cap ? g->cap * 2 : 64;
        a3d_el *e = cap > 0x100000u ? NULL : g->e ? HeapReAlloc(GetProcessHeap(), 0, g->e, cap * sizeof(*e)) : HeapAlloc(GetProcessHeap(), 0, cap * sizeof(*e));
        if (!e) return NULL;
        g->e = e; g->cap = cap;
    }
    a3d_el *e = &g->e[g->n++];
    e->kind = kind;
    return e;
}
static void els_free(a3d_els *g) { if (g->e) HeapFree(GetProcessHeap(), 0, g->e); memset(g, 0, sizeof(*g)); }

/* is q, a point of its plane, within the triangle o, a, b?  Seen along the axis that i and j are not */
static BOOL within(const float *q, const float *o, const float *a, const float *b, int i, int j, BOOL second)
{
    const float e = g_cfg.fixes ? 0.0001f : 0.000001f, u0 = q[i] - o[i], v0 = q[j] - o[j], u1 = a[i] - o[i], v1 = a[j] - o[j], u2 = b[i] - o[i], v2 = b[j] - o[j];
    const float det = u1 * v2 - u2 * v1;
    if (det == 0.0f) return FALSE;
    const float x = (u0 * v2 - u2 * v0) / det, y = (u1 * v0 - u0 * v1) / det;
    if (g_cfg.fixes) return x >= -e && y >= -e && x + y <= 1.0f + e;
    if (second && u1 == 0.0f && v2 == 0.0f) return FALSE;       /* (Aureal's leaves out half of such a quad, and the line o-a) */
    return x >= -e && y > 0.0f && y < 1.0f && x + y <= 1.0f + e;
}
/* does the line from l along to, as far as its end, go through the polygon? */
static BOOL hit(const float *l, const float *to, const a3d_el *e)
{
    const float *n = e->p.n, d = dot(to, n);
    if (fabsf(d) < 0.000001f) return FALSE;
    const float t = (dot(e->p.v[0], n) - dot(l, n)) / d;
    if (!(t >= 0.0f && t < 1.0f)) return FALSE;
    const float q[3] = { l[0] + t * to[0], l[1] + t * to[1], l[2] + t * to[2] };
    const float x = fabsf(n[0]), y = fabsf(n[1]), z = fabsf(n[2]);
    const int i = x > y && x > z ? 1 : 0, j = i || (y > x && y > z) ? 2 : 1;
    return within(q, e->p.v[0], e->p.v[1], e->p.v[2], i, j, FALSE) ||
           ((e->kind & ~EL_SUB) == EL_QUAD && within(q, e->p.v[0], e->p.v[2], e->p.v[3], i, j, TRUE));
}

/* how far open the polygon at *i is where the line goes through it: its openings come after it.  *i on to the one hit */
static float opening(const a3d_root *r, const float *l, const float *to, const a3d_els *g, UINT32 *i)
{
    float open = 0.0f;
    for (UINT32 k = *i + 1; k < g->n && open <= 0.0f && (g->e[k].kind == (EL_SUB | EL_TRI) || g->e[k].kind == (EL_SUB | EL_QUAD)); k++) {
        const a3d_el *o = &g->e[k];
        if (!hit(l, to, o)) continue;
        open = o->p.open_at ? *o->p.open_at : o->p.open;
        if (r->version < 4) open = 1.0f - open;                 /* (IA3d3's is 1 for closed) */
        open = open > 1.0f ? 1.0f : open;
        *i = k;
    }
    return open;
}
/* A walk along the geometry.  Aureal's takes the first polygon in the way as given, not the nearest, and stops: with two
 * materials it depends on the order.  Behind an open part the walk goes on, and if nothing else is hit the opening's
 * factor is the gain: a door just opening lets less through than when closed.  With the fixes, of all that is in the way
 * what lets least through counts, and an opening goes from the material (0) to nothing (1). */
typedef struct { a3d_root *r; a3d_source *s; const float *l, *to; float mat[4], through[2], factor; } a3d_walk;
enum { W_OWN = 1, W_LISTS = 2 };
/* FALSE: no need to go on */
static BOOL walk(a3d_walk *w, const a3d_els *g, UINT32 from, UINT32 end, a3d_list *of, int what)
{
    for (UINT32 i = from; i < end; i++) {
        const a3d_el *e = &g->e[i];
        if (e->kind == EL_LIST) {
            if (what & W_LISTS && !(w->s->occ_list == e->list && !g_cfg.fixes) && !walk(w, &e->list->els, 0, e->list->els.n, e->list, W_OWN)) return FALSE;
            continue;
        }
        if (!(what & W_OWN)) continue;
        if (e->kind == EL_MATERIAL) { memcpy(w->mat, e->mat, sizeof(w->mat)); continue; }
        if ((e->kind != EL_TRI && e->kind != EL_QUAD) || e->p.flags & EL_NO_OCCLUDE || !hit(w->l, w->to, e)) continue;
        const UINT32 wall = i;
        float open = opening(w->r, w->l, w->to, g, &i);
        if (g_cfg.fixes) {
            open = open > 0.0f ? open : 0.0f;
            for (int k = 0; k < 2; k++) {
                const float a = w->mat[2 + k] + open * (1.0f - w->mat[2 + k]);
                if (a < w->through[k]) w->through[k] = a;
            }
            if (1.0f - open > w->factor) w->factor = 1.0f - open;
            continue;
        }
        if (open > 0.0f) { w->through[0] = w->through[1] = w->factor = open; continue; }
        w->through[0] = w->mat[2]; w->through[1] = w->mat[3]; w->factor = 1.0f;
        if (of) { w->s->occ_list = of; w->s->occ_at = wall; memcpy(w->s->occ_mat, w->mat, sizeof(w->mat)); }
        return FALSE;
    }
    return TRUE;
}
/* what is between the listener at l and the source at l + to */
static void occlude(a3d_root *r, a3d_source *s, const float *l, const float *to)
{
    a3d_walk w = { .r = r, .s = s, .l = l, .to = to, .through = { 1.0f, 1.0f } };
    if (g_cfg.fixes) {
        memcpy(w.mat, r->first, sizeof(w.mat));
        walk(&w, &r->geo, 0, r->geo.n, NULL, W_OWN | W_LISTS);
    } else {
        /* the list that was in the way the last time first, then what is not in a list, then the other lists; with the
         * material the last walk ended at.  (Not kept: Aureal's stores 2048 to a block, and lists come before the blocks
         * filled after them; a list of three blocks or more loses those in the middle) */
        a3d_list *was = s->occ_list;
        BOOL on = TRUE;
        memcpy(w.mat, r->walked, sizeof(w.mat));
        if (was && was->called) {
            const UINT32 at = s->occ_at;
            memcpy(w.mat, s->occ_mat, sizeof(w.mat));
            on = walk(&w, &was->els, at, was->els.n, was, W_OWN) && walk(&w, &was->els, 0, at, was, W_OWN);
        }
        if (on && walk(&w, &r->geo, 0, r->geo.n, NULL, W_OWN)) walk(&w, &r->geo, 0, r->geo.n, NULL, W_LISTS);
        memcpy(r->walked, w.mat, sizeof(w.mat));
    }
    s->occ_to[0] = w.through[0]; s->occ_to[1] = w.through[1];
    s->occ_factor = w.factor;
}
/* the occlusion of this frame: the walk when it is due, and the way there.  due: 33 ms since the last ones.  (Aureal's
 * starts a sound that comes in between as if nothing were in the way, and takes the length of one frame for the rest) */
static void source_occlude(a3d_root *r, a3d_source *s, const float *l, const float *to, BOOL due, UINT32 pass)
{
    if (!(r->enabled & F_OCCLUDE) || !(s->render & RM_OCCLUDE)) {
        for (int k = 0; k < 2; k++) { s->occ[k] = s->occ_to[k] = 1.0f; s->occ_rate[k] = 0.0f; }
        s->occ_factor = 0.0f;
        return;
    }
    const float was[2] = { s->occ_to[0], s->occ_to[1] };
    const BOOL start = s->play == P_PENDING;
    if ((due && (pass + 1) % r->occl_every == 0) || (start && g_cfg.fixes)) occlude(r, s, l, to);
    for (int k = 0; k < 2; k++) {
        if (start) { s->occ[k] = s->occ_to[k]; s->occ_rate[k] = 0.0f; continue; }
        if (s->occ_to[k] != was[k]) { s->occ_rate[k] = 2.0f * (s->occ_to[k] - s->occ[k]); s->occ_dt[k] = r->dt; }
        if (s->occ_rate[k] == 0.0f) continue;
        s->occ[k] += s->occ_rate[k] * (g_cfg.fixes ? r->dt : s->occ_dt[k]);
        if (s->occ_rate[k] > 0.0f ? s->occ[k] >= s->occ_to[k] : s->occ[k] <= s->occ_to[k]) { s->occ[k] = s->occ_to[k]; s->occ_rate[k] = 0.0f; }
    }
}

/* ---------------------------------------------------------------- reflections */

/* how loud at a distance, and its high frequencies */
static void distance(const a3d_root *r, const a3d_source *s, float d, float *gain, float *hf)
{
    const float k = r->dscale * s->dscale;
    *gain = *hf = 1.0f;
    if (!(d > s->dmin) || k == 0.0f) return;
    if (d > s->dmax) {
        if (s->dmode) { *gain = *hf = 0.0f; return; }
        d = s->dmax > s->dmin ? s->dmax : s->dmin;              /* (a maximum below the minimum: no roll-off) */
    }
    *gain = s->dmin / ((d - s->dmin) * k + s->dmin);
    *hf = 1.0f - (d - s->dmin) * k / (17.0f * s->dmin + d);
}
static float clamp01(float x) { return x > 0.0f ? x < 1.0f ? x : 1.0f : 0.0f; }     /* (NaN: 0) */

/* A polygon sends back what reaches it as if the sound were behind it, as far away on the other side: a mirror image of
 * it, heard when the line to it goes through the polygon.  The 16 most audible are played.
 * Aureal's sorts them only roughly, into ten bins over the range of the last time, and past 16 takes them as given; it
 * tells them apart by the game's Tag alone, so that of polygons with no Tag only one is heard; an open door sends back
 * as much as a closed one; a sound that starts is looked at by the next walk, up to a fifteenth of a second later; and they
 * stay clear where the root's Eq makes all else dull (under water).  With the fixes none of that is so.
 * One that is new is silent until the next walk: the echo of a shot's first instant is heard from a wall far away, but
 * not from one near by, where it would only slap.  With the fixes it is always the time between two walks, for a sound
 * that is over before the second one too: without them that one has no echo. */
typedef struct { DWORD tag; UINT32 at; float p[3], d, gain, hf, heard; } a3d_image;
#define BINS 10
typedef struct {
    a3d_root *r; a3d_source *s;
    const float *l, *src;       /* the listener, and the sound */
    float mat[4], tint[2];
    UINT32 at;                  /* polygons gone by */
    a3d_image im[BINS][RL_ECHOES];      /* (with the fixes: the first row, loudest first) */
    int n[BINS];
    float lo, scale, heard[2];
} a3d_mirror;

static void image_add(a3d_mirror *w, const a3d_image *m)
{
    if (g_cfg.fixes) {
        a3d_image *a = w->im[0];
        int n = w->n[0], k;
        for (k = 0; k < n; k++) {                               /* (on the edge of two halves of a wall: one of them) */
            const float d[3] = { a[k].p[0] - m->p[0], a[k].p[1] - m->p[1], a[k].p[2] - m->p[2] };
            if (dot(d, d) > 0.000001f * m->d * m->d) continue;
            if (a[k].heard >= m->heard) return;
            memmove(a + k, a + k + 1, (n - k - 1) * sizeof(*a));
            n--;
            break;
        }
        for (k = n; k > 0 && a[k - 1].heard < m->heard; k--) { }
        if (k < RL_ECHOES) {
            if (n == RL_ECHOES) n--;
            memmove(a + k + 1, a + k, (n - k) * sizeof(*a));
            a[k] = *m;
            n++;
        }
        w->n[0] = n;
        return;
    }
    if (m->heard < w->heard[0]) w->heard[0] = m->heard;
    else if (m->heard > w->heard[1]) w->heard[1] = m->heard;
    int b = (int)((m->heard - w->lo) * w->scale);
    b = b < 0 ? 0 : b >= BINS ? BINS - 1 : b;
    if (w->n[b] < RL_ECHOES) w->im[b][w->n[b]++] = *m;
}
static void mirror(a3d_mirror *w, const a3d_els *g, int what)
{
    const a3d_root *r = w->r;
    const a3d_source *s = w->s;
    /* (PolygonBloatFactor: only whether a polygon counts is asked of an image nearer to it, or farther.
     * 0: as far as can be.  Aureal's is too far for a float, and few walls count then) */
    const float far_ = r->bloat == 0.0f ? (g_cfg.fixes ? 1e6f : 1e38f) : r->bloat <= 1.0f ? 2.0f / r->bloat : 1.0f / r->bloat + 1.0f;
    for (UINT32 i = 0; i < g->n; i++) {
        const a3d_el *e = &g->e[i];
        if (e->kind == EL_LIST) {
            if (what & W_LISTS) mirror(w, &e->list->els, W_OWN);
            continue;
        }
        if (!(what & W_OWN)) continue;
        if (e->kind == EL_MATERIAL) { memcpy(w->mat, e->mat, sizeof(w->mat)); continue; }
        if (e->kind != EL_TRI && e->kind != EL_QUAD) continue;
        w->at++;
        if (e->p.flags & EL_NO_REFLECT) continue;
        const float *n = e->p.n, *v = e->p.v[0], h = (w->src[0] - v[0]) * n[0] + (w->src[1] - v[1]) * n[1] + (w->src[2] - v[2]) * n[2];
        float to[3], back = w->mat[0];
        a3d_image m = { .tag = e->p.tag, .at = w->at };
        for (int k = 0; k < 3; k++) {
            m.p[k] = w->src[k] - 2.0f * h * n[k] - w->l[k];
            to[k] = w->src[k] - far_ * h * n[k] - w->l[k];
        }
        if (!hit(w->l, to, e)) continue;
        if (g_cfg.fixes) back *= 1.0f - clamp01(opening(r, w->l, to, g, &i));
        m.d = sqrtf(dot(m.p, m.p));
        float dg, dh;
        distance(r, s, m.d, &dg, &dh);
        m.gain = clamp01(s->rgain * r->gscale * r->out_gain * back * dg * s->gain * w->tint[0]);
        m.hf = clamp01(w->mat[1] * dh * s->eq_curve * w->tint[1] * (g_cfg.fixes ? r->eq_curve : 1.0f));
        m.heard = 0.5f * m.gain + 0.5f * m.hf;
        if (g_cfg.fixes && !(m.gain > 0.00001f)) continue;
        image_add(w, &m);
    }
}
static void echoes_off(a3d_source *s)
{
    for (int k = 0; k < RL_ECHOES; k++) s->echo[k].on = 0;
    s->echoes = 0;
}
/* the reflections of a sound at l + to, d away */
static void reflect(a3d_root *r, a3d_source *s, const a3d_ears *l, const float *to, float d)
{
    static a3d_mirror w;                                        /* (large; one at a time, under the lock) */
    const float src[3] = { l->pos[0] + to[0], l->pos[1] + to[1], l->pos[2] + to[2] };
    memset(w.n, 0, sizeof(w.n));
    w.r = r; w.s = s; w.l = l->pos; w.src = src; w.at = 0;
    for (int k = 0; k < 2; k++) w.tint[k] = s->occ[k] * 0.65f + 0.35f;  /* (less behind a wall, though not by that wall) */
    if (g_cfg.fixes) {
        memcpy(w.mat, r->first, sizeof(w.mat));
        mirror(&w, &r->geo, W_OWN | W_LISTS);
    } else {
        w.heard[0] = 1.0f; w.heard[1] = 0.0f;
        w.lo = s->heard[0];
        w.scale = s->heard[1] > s->heard[0] ? BINS / (s->heard[1] - s->heard[0]) : BINS;
        memcpy(w.mat, r->walked, sizeof(w.mat));
        mirror(&w, &r->geo, W_OWN);
        mirror(&w, &r->geo, W_LISTS);
        memcpy(r->walked, w.mat, sizeof(w.mat));
        if (w.heard[1] > w.heard[0]) memcpy(s->heard, w.heard, sizeof(s->heard));
    }

    /* those that were there keep their places; the others take what is free */
    const a3d_image *take[RL_ECHOES], *in[RL_ECHOES] = { NULL };
    int n = 0;
    for (int b = BINS - 1; b >= 0; b--) for (int k = 0; k < w.n[b] && n < RL_ECHOES; k++) {
        const a3d_image *m = &w.im[b][k];
        int j;
        if (!g_cfg.fixes) {
            for (j = 0; j < RL_ECHOES && s->wall[j].tag != m->tag; j++) { }
            if (j < RL_ECHOES && in[j]) continue;
            if (j < RL_ECHOES) in[j] = m;
        }
        take[n++] = m;
    }
    if (g_cfg.fixes)                /* the same polygon by its Tag, or that Tag, or much the same place, or the same in the order */
        for (int pass = 0; pass < 4; pass++) for (int k = 0; k < n; k++) {
            if (!take[k] || (pass != 2 && (take[k]->tag != 0) != (pass < 2))) continue;
            float best = 0.04f * take[k]->d * take[k]->d;       /* (place: within a fifth of the way there) */
            int found = -1;
            for (int j = 0; j < RL_ECHOES; j++) {
                if (in[j] || !s->echo[j].on) continue;
                if (pass == 2) {
                    const float *p = s->wall[j].p, *q = take[k]->p, e[3] = { p[0] - q[0], p[1] - q[1], p[2] - q[2] };
                    if (dot(e, e) < best) { best = dot(e, e); found = j; }
                } else if (s->wall[j].tag == take[k]->tag && (pass == 1 || s->wall[j].at == take[k]->at)) { found = j; break; }
            }
            if (found >= 0) { in[found] = take[k]; take[k] = NULL; }
        }
    else for (int k = 0; k < n; k++) for (int j = 0; j < RL_ECHOES; j++) if (in[j] == take[k]) { take[k] = NULL; break; }
    BOOL new[RL_ECHOES] = { FALSE };
    for (int k = 0, j = 0; k < n; k++) {
        if (!take[k]) continue;
        while (j < RL_ECHOES && in[j]) j++;
        if (j == RL_ECHOES) break;
        in[j] = take[k];
        new[j] = TRUE;
    }
    s->echoes = n;
    LOG_TRACE("A3D: %d reflections", n);
    for (int j = 0; j < RL_ECHOES; j++) {
        rl_echo_to *t = &s->echo[j];
        const a3d_image *m = in[j];
        if (!m) { t->on = 0; if (n || g_cfg.fixes) { s->wall[j].tag = 0; s->wall[j].at = 0; } continue; }
        if (new[j] || !t->on) t->id = ++s->echo_id;
        s->wall[j].tag = m->tag; s->wall[j].at = m->at; memcpy(s->wall[j].p, m->p, sizeof(m->p));
        const float x = dot(m->p, l->right), y = dot(m->p, l->up), z = dot(m->p, l->front);
        const float a = atan2f(x, z) * 57.29578f, late = s->rdelay * r->dlscale * (m->d - d) / (340.5f * r->units);
        t->az = a < 0.0f ? a + 360.0f : a;
        t->el = atan2f(y, sqrtf(x * x + z * z)) * 57.29578f;
        t->dist = m->d / r->units;
        t->delay = late > 0.0f ? late < r->max_delay ? late : r->max_delay : 0.0f;
        t->gain = new[j] && !g_cfg.fixes ? 0.0f : m->gain * (float)g_cfg.a3d_reflections * 0.01f;
        t->hold = g_cfg.fixes ? 0.033f * (float)(r->refl_every < 15 ? r->refl_every : 15) : 0.0f;
        t->alpha = 1.0f - m->hf < 0.99f ? 1.0f - m->hf : 0.99f;
        t->on = 1;
        LOG_TRACE("A3D: reflection %d%s: tag %lu, %.2f away at %.1f %.1f, %.2f ms late, gain %.4f, damping %.4f", j, new[j] ? " new" : "",
                  (unsigned long)m->tag, m->d, t->az, t->el, t->delay * 1000.0f, t->gain, t->alpha);
    }
}

static LONGLONG now_us(void)
{
    static LONGLONG f;
    LARGE_INTEGER t;
    if (!f) { QueryPerformanceFrequency(&t); f = t.QuadPart; }
    QueryPerformanceCounter(&t);
    return t.QuadPart / f * 1000000 + t.QuadPart % f * 1000000 / f;
}

/* ---------------------------------------------------------------- a frame */

/* everything of a source worked out and given to its buffer.  Root locked */
static void source_update(a3d_root *r, a3d_source *s, const a3d_ears *l, BOOL due)
{
    if (!s->buf) return;
    const BOOL rel = s->transform == 1, flat = (s->render & (RM_MONO | RM_NATIVE)) != 0;
    const float zs = r->cs_hand ? 1.0f : -1.0f;                 /* (right-handed: DirectSound's z is the other way) */
    float pos[3], vel[3], front[3];
    memcpy(pos, s->pos, 12);
    const BOOL flip = rel && r->cs_hand && !g_cfg.fixes;        /* (Aureal's: within the source's matrix z is the other way) */
    if (flip) pos[2] = -pos[2];
    xform(s->mat, pos, 1.0f, pos);
    if (flip) pos[2] = -pos[2];
    xform(s->mat, s->vel, 0.0f, vel); xform(s->mat, s->front, 0.0f, front);
    static const float zero[3];
    const float *lp = rel ? zero : l->pos, *lv = rel ? zero : l->vel;
    float to[3] = { pos[0] - lp[0], pos[1] - lp[1], pos[2] - lp[2] };
    const float d = sqrtf(dot(to, to));
    float dist = 1.0f, deq = 1.0f, cone = 1.0f, dop = 1.0f, occ[2] = { 1.0f, 1.0f };
    BOOL set_echoes = FALSE;
    if (!(s->render & RM_NATIVE)) {
        float way[3];                                           /* (the polygons are not relative to the head) */
        for (int k = 0; k < 3; k++) way[k] = rel ? l->right[k] * to[0] + l->up[k] * to[1] + l->front[k] * to[2] * zs : to[k];
        BOOL on = s->play != P_IDLE;
        if (due && s->play == P_PLAYING && !s->looping) {       /* (over: left as it is) */
            DWORD st = 0;
            IDirectSoundBuffer_GetStatus(s->buf, &st);
            on = (st & DSBSTATUS_PLAYING) != 0;
        }
        const UINT32 pass = s->traces;
        if (due && on) s->traces++;
        if (on || !(r->enabled & F_OCCLUDE) || !(s->render & RM_OCCLUDE)) source_occlude(r, s, l->pos, way, due && on, pass);
        if (!(r->enabled & F_REFLECT) || !(s->render & RM_REFLECT)) { set_echoes = s->echoes != 0; echoes_off(s); }
        else if (on && ((due && pass % r->refl_every == 0) || (s->play == P_PENDING && g_cfg.fixes))) { reflect(r, s, l, way, d); set_echoes = TRUE; }
    } else if (s->echoes) { echoes_off(s); set_echoes = TRUE; }
    if (!flat) {
        occ[0] = s->occ[0]; occ[1] = s->occ[1];
        distance(r, s, d, &dist, &deq);
        if (s->cone_gain < 1.0f && d > 0.0f) {                  /* (the angles are half ones: 0 to 180) */
            const float n = sqrtf(dot(front, front));
            float c = n > 0.0f ? -dot(front, to) / (n * d) : 1.0f;
            c = c > 1.0f ? 1.0f : c < -1.0f ? -1.0f : c;
            const float a = acosf(c) * 57.29578f;
            if (a >= s->cone_out) cone = s->cone_gain;
            else if (a > s->cone_in) cone = 1.0f + (s->cone_gain - 1.0f) * (a - s->cone_in) / (s->cone_out - s->cone_in);
        }
        const float scale = r->doppler * s->doppler;
        if (scale > 0.0f && d > 0.0f && (vel[0] != lv[0] || vel[1] != lv[1] || vel[2] != lv[2])) {
            const float c = 340.5f * r->units / scale;
            float vs = -dot(vel, to) / d, vl = -dot(lv, to) / d;    /* towards the listener; the listener's, away */
            const float lim = c - 1.0f;
            vs = vs > lim ? lim : vs < -lim ? -lim : vs;
            vl = vl > lim ? lim : vl < -lim ? -lim : vl;
            if (c != vs) dop = (c - vl) / (c - vs);
        }
    }
    /* inside the head: both ears alike, wherever it is.  (Aureal's leaves the root's Eq out there: a sound of the
     * listener's own stays clear under water, where the rest is dull) */
    const BOOL inside = d < 0.071f && !(s->render & RM_NATIVE);
    if (inside) { memcpy(pos, lp, 12); deq = 1.0f; }
    float alpha = 1.0f - s->eq_curve * (inside && !g_cfg.fixes ? 1.0f : r->eq_curve) * deq * occ[1];
    alpha = alpha > 0.99f ? 0.99f : alpha < 0.0f ? 0.0f : alpha;
    const float gain = s->gain * dist * cone * occ[0] * r->out_gain;
    s->alpha = alpha;
    s->audibility = gain * 0.5f + (1.0f - alpha) * 0.5f;

    float level = gain;
    LONG pan = 0;
    if (s->render & RM_NATIVE) {                                /* two channels straight through: a level for each */
        const float l = s->pan[0], r2 = s->pan[1], top = l > r2 ? l : r2;
        level *= top;
        if (l != r2) pan = l <= 0.0001f * top ? 10000 : r2 <= 0.0001f * top ? -10000 : (LONG)lrintf(2000.0f * log10f(r2 / l));
    }
    const LONG vol = !(level > 0.00001f) ? DSBVOLUME_MIN : level >= 1.0f ? 0 : (LONG)lrintf(2000.0f * log10f(level));
    float hz = (float)s->fmt.nSamplesPerSec * s->pitch * dop;
    const DWORD rate = !(hz >= 100.0f) ? 100 : hz > 200000.0f ? 200000 : (DWORD)lrintf(hz);
    if (vol != s->set_vol) { IDirectSoundBuffer_SetVolume(s->buf, vol); s->set_vol = vol; }
    if (pan != s->set_pan) { IDirectSoundBuffer_SetPan(s->buf, pan); s->set_pan = pan; }
    if (rate != s->set_rate) { IDirectSoundBuffer_SetFrequency(s->buf, rate); s->set_rate = rate; }
    if (s->b3d) {
        IDirectSound3DBuffer_SetMode(s->b3d, flat ? DS3DMODE_DISABLE : rel ? DS3DMODE_HEADRELATIVE : DS3DMODE_NORMAL, DS3D_DEFERRED);
        IDirectSound3DBuffer_SetPosition(s->b3d, pos[0], pos[1], pos[2] * zs, DS3D_DEFERRED);
    }
    rl_buffer *b = rl_buffer_from_iface(s->buf);
    if (b) {
        rl_device *dev = rl_buffer_lock(b);
        b->a3d_alpha = alpha;
        /* (a sound played again once over: what still sounds of the last time goes on by itself) */
        if (s->play == P_PENDING && !b->voice.playing && g_cfg.fixes) rl_device_echo_drop(dev, b);
        if (set_echoes || s->play == P_PENDING) rl_device_echo_set(dev, b, s->echo);
        if (!s->b3d) rl_buffer_update_gains(b);                 /* (the others at the commit) */
        LeaveCriticalSection(&dev->lock);
    }
}

static void source_start(a3d_source *s)
{
    if (s->play != P_PENDING || !s->buf) return;
    s->play = SUCCEEDED(IDirectSoundBuffer_Play(s->buf, 0, 0, s->looping ? DSBPLAY_LOOPING : 0)) ? P_PLAYING : P_IDLE;
}

/* the polygons there are */
static UINT32 polygons(const a3d_els *g)
{
    UINT32 n = 0;
    for (UINT32 i = 0; i < g->n; i++) n += g->e[i].kind == EL_LIST ? polygons(&g->e[i].list->els) : g->e[i].kind == EL_TRI || g->e[i].kind == EL_QUAD;
    return n;
}

static void frame(a3d_root *r)
{
    const unsigned cw = rl_fpu_enter();
    const float zs = r->cs_hand ? 1.0f : -1.0f;
    a3d_ears l;
    float *pos = l.pos, *f = l.front, *u = l.up;
    xform(r->lmat, r->lpos, 1.0f, pos);
    xform(r->lmat, r->lvel, 0.0f, l.vel);
    xform(r->lmat, r->lfront, 0.0f, f);
    xform(r->lmat, r->lup, 0.0f, u);
    unit(f); unit(u);
    if (r->cs_hand) cross(u, f, l.right); else cross(f, u, l.right);
    unit(l.right);
    const LONGLONG t = now_us();
    const float dt = (float)(t - r->t_flush) * 0.000001f;
    if (dt >= 0.0f && dt <= 5.0f) r->dt = dt;                   /* (after a pause: as the frame before) */
    r->t_flush = t;
    const BOOL due = t - r->t_trace >= 33000;
    if (due) r->t_trace = t;
    if (r->lst) {
        IDirectSound3DListener_SetPosition(r->lst, pos[0], pos[1], pos[2] * zs, DS3D_DEFERRED);
        IDirectSound3DListener_SetOrientation(r->lst, f[0], f[1], f[2] * zs, u[0], u[1], u[2] * zs, DS3D_DEFERRED);
    }
    int n = 0, on = 0;
    for (a3d_source *s = r->sources; s; s = s->next) {
        source_update(r, s, &l, due);
        n++;
        if (s->play) on++;
    }
    if (r->lst) IDirectSound3DListener_CommitDeferredSettings(r->lst);
    for (a3d_source *s = r->sources; s; s = s->next) source_start(s);
    rl_fpu_leave(cw);
    r->frames++;
    const DWORD now = GetTickCount();
    if (g_cfg.log_level >= 2 && (!r->said || now - r->said >= 5000)) {
        rl_log(2, "A3D: %u frames, %d sources (%d started), %u polygons; listener %.2f %.2f %.2f", r->frames, n, on,
               polygons(&r->geo), pos[0], pos[1], pos[2]);
        int k = 0;
        for (a3d_source *s = r->sources; s && k < 4; s = s->next)
            if (s->play && ++k)
                rl_log(2, "A3D:   source at %.2f %.2f %.2f%s gain %.3f pitch %.3f eq %.2f min %.2f max %.0f scale %.2f -> %ld mB, %lu Hz, damping %.2f, through walls %.2f %.2f, %d reflections",
                       s->pos[0], s->pos[1], s->pos[2], s->transform ? " (head)" : "", s->gain, s->pitch, s->eq, s->dmin, s->dmax,
                       s->dscale * r->dscale, (long)s->set_vol, (unsigned long)s->set_rate, s->alpha, s->occ[0], s->occ[1], s->echoes);
        r->said = now ? now : 1;
        r->frames = 0;
    }
}

/* ---------------------------------------------------------------- sources */
#define S(p) ((a3d_source *)(p))
/* a source's method, under the lock: s and its root (NULL once that is gone) */
#define SB a3d_source *s = S(p_); ENTER(); a3d_root *r = s->root; (void)r
#define SE(x) do { HRESULT h_ = (x); LEAVE(); return h_; } while (0)
#define NATIVE_OK (s->render & RM_NATIVE ? ERR(E_NATIVE) : S_OK)

static void source_quiet(a3d_source *s)     /* its reflections, before the sound is stopped */
{
    rl_buffer *b = rl_buffer_from_iface(s->buf);
    if (!b) return;
    rl_device *dev = rl_buffer_lock(b);
    rl_device_echo_drop(dev, b);
    LeaveCriticalSection(&dev->lock);
}
static void source_free_data(a3d_source *s)
{
    source_quiet(s);
    if (s->buf) IDirectSoundBuffer_Stop(s->buf);
    if (s->b3d) IDirectSound3DBuffer_Release(s->b3d);
    if (s->buf) IDirectSoundBuffer_Release(s->buf);
    s->b3d = NULL; s->buf = NULL;
    s->play = P_IDLE;
}
static HRESULT WINAPI src_QueryInterface(void *p_, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_A3dSource)) return E_NOINTERFACE;
    InterlockedIncrement(&S(p_)->ref);
    *out = p_;
    return S_OK;
}
static ULONG WINAPI src_AddRef(void *p_) { return InterlockedIncrement(&S(p_)->ref); }
static ULONG WINAPI src_Release(void *p_)
{
    a3d_source *s = S(p_);
    const LONG n = InterlockedDecrement(&s->ref);
    if (n > 0) return n;
    ENTER();
    if (s->root) for (a3d_source **q = &s->root->sources; *q; q = &(*q)->next) if (*q == s) { *q = s->next; break; }
    source_free_data(s);
    LEAVE();
    HeapFree(GetProcessHeap(), 0, s);
    return 0;
}
static HRESULT src_alloc(a3d_root *r, a3d_source *s, INT bytes)
{
    if (bytes < 1) return E_INVALIDARG;
    if (!s->has_fmt || !s->fmt.nSamplesPerSec) return ERR(E_NEEDFMT);
    if (!r || !r->ds) return ERR(E_BEFOREINIT);
    source_free_data(s);
    DSBUFFERDESC d;
    memset(&d, 0, sizeof(d));
    d.dwSize = sizeof(d);
    d.dwFlags = DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLPAN | DSBCAPS_CTRLFREQUENCY;
    if (!(s->render & RM_NATIVE)) d.dwFlags = (d.dwFlags & ~DSBCAPS_CTRLPAN) | DSBCAPS_CTRL3D;
    if (!(s->type & 4)) d.dwFlags |= DSBCAPS_STATIC;
    d.dwBufferBytes = (DWORD)bytes;
    d.lpwfxFormat = &s->fmt;
    s->size = (DWORD)bytes;
    if (FAILED(IDirectSound_CreateSoundBuffer(r->ds, &d, &s->buf, NULL))) { s->buf = NULL; return ERR(E_CREATEBUF); }
    if (d.dwFlags & DSBCAPS_CTRL3D) IDirectSoundBuffer_QueryInterface(s->buf, &IID_IDirectSound3DBuffer, (void **)&s->b3d);
    s->set_vol = 1; s->set_rate = 0; s->set_pan = 0;
    rl_buffer *b = rl_buffer_from_iface(s->buf);
    if (b) b->is_a3d = TRUE;                    /* (not playing yet: nobody reads it) */
    return S_OK;
}
/* a WAVE file in memory: its format and its data */
static HRESULT src_load(a3d_root *r, a3d_source *s, const BYTE *p, DWORD n)
{
    if (!p || n < 12 || memcmp(p, "RIFF", 4) || memcmp(p + 8, "WAVE", 4)) return ERR(14);
    const BYTE *data = NULL;
    DWORD len = 0;
    WAVEFORMATEX fmt;
    memset(&fmt, 0, sizeof(fmt));
    for (DWORD at = 12; n - at >= 8; ) {
        DWORD c;
        memcpy(&c, p + at + 4, 4);
        const DWORD room = n - at - 8, use = c < room ? c : room;
        if (!memcmp(p + at, "fmt ", 4) && use >= 16) {
            memcpy(&fmt, p + at + 8, 16);
        } else if (!memcmp(p + at, "data", 4)) { data = p + at + 8; len = use; }
        if (use >= room) break;
        at += 8 + use + (use & 1);      /* (at most n: use < room) */
    }
    if (!data || !fmt.nBlockAlign || fmt.wFormatTag != WAVE_FORMAT_PCM) return ERR(14);
    len -= len % fmt.nBlockAlign;
    if (!len) return ERR(14);
    const WAVEFORMATEX old = s->fmt;            /* (kept if the new one is refused) */
    const BOOL had = s->has_fmt;
    s->fmt = fmt; s->has_fmt = TRUE;
    HRESULT hr = src_alloc(r, s, (INT)len);
    if (FAILED(hr)) { if (s->buf) { s->fmt = old; s->has_fmt = had; } return hr; }
    void *q; DWORD m;
    hr = IDirectSoundBuffer_Lock(s->buf, 0, len, &q, &m, NULL, NULL, 0);
    if (FAILED(hr)) return ERR(12);
    memcpy(q, data, m);
    IDirectSoundBuffer_Unlock(s->buf, q, m, NULL, 0);
    return S_OK;
}
static HRESULT WINAPI src_LoadWaveFile(void *p_, LPSTR name)
{
    if (!name) return E_POINTER;
    HANDLE f = CreateFileA(name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return ERR(9);
    const DWORD n = GetFileSize(f, NULL);
    DWORD got = 0;
    BYTE *m = n && n < 0x10000000u ? HeapAlloc(GetProcessHeap(), 0, n) : NULL;
    HRESULT hr = m && ReadFile(f, m, n, &got, NULL) ? S_OK : ERR(9);
    CloseHandle(f);
    if (SUCCEEDED(hr)) { SB; hr = src_load(r, s, m, got); LEAVE(); }
    if (m) HeapFree(GetProcessHeap(), 0, m);
    return hr;
}
static HRESULT WINAPI src_LoadWaveData(void *p_, LPVOID d, DWORD n) { if (!d) return E_POINTER; SB; SE(src_load(r, s, d, n)); }
static HRESULT WINAPI src_AllocateWaveData(void *p_, INT n) { SB; SE(src_alloc(r, s, n)); }
static HRESULT WINAPI src_FreeWaveData(void *p_)
{
    SB;
    if (!s->buf) SE(ERR(E_NODATA));
    source_free_data(s);
    SE(S_OK);
}
static HRESULT WINAPI src_SetWaveFormat(void *p_, LPVOID f)
{
    if (!f) return E_POINTER;
    SB;
    if (s->buf) SE(ERR(E_FMTSET));
    memcpy(&s->fmt, f, sizeof(s->fmt));
    if (s->fmt.wFormatTag == WAVE_FORMAT_PCM) s->fmt.cbSize = 0;
    s->has_fmt = TRUE;
    SE(S_OK);
}
static HRESULT WINAPI src_GetWaveFormat(void *p_, LPVOID f)
{
    if (!f) return E_POINTER;
    SB;
    if (!s->has_fmt) SE(ERR(E_NEEDFMT));
    memcpy(f, &s->fmt, sizeof(s->fmt));
    SE(S_OK);
}
static HRESULT WINAPI src_GetWaveSize(void *p_) { SB; SE((HRESULT)(s->buf ? s->size : 0)); }
static HRESULT WINAPI src_GetType(void *p_, LPDWORD t) { if (!t) return E_POINTER; *t = S(p_)->type; return S_OK; }
static HRESULT WINAPI src_Lock(void *p_, DWORD at, DWORD n, LPVOID *p1, LPDWORD n1, LPVOID *p2, LPDWORD n2, DWORD fl)
{
    if (!p1 || !n1) return E_POINTER;
    SB;
    if (!s->buf) SE(ERR(E_NODATA));
    if (n > s->size && !(g_cfg.fixes && fl & DSBLOCK_ENTIREBUFFER)) SE(E_INVALIDARG);   /* (Aureal's asks it of a length it does not use) */
    if (fl & DSBLOCK_ENTIREBUFFER) { at = 0; n = s->size; fl &= ~DSBLOCK_ENTIREBUFFER; }
    SE(IDirectSoundBuffer_Lock(s->buf, at, n, p1, n1, p2, n2, fl));
}
static HRESULT WINAPI src_Unlock(void *p_, LPVOID p1, DWORD n1, LPVOID p2, DWORD n2)
{
    SB;
    if (!s->buf) SE(ERR(E_NODATA));
    SE(IDirectSoundBuffer_Unlock(s->buf, p1, n1, p2, n2));
}
static HRESULT WINAPI src_Play(void *p_, INT mode)
{
    SB;
    if (!s->buf) SE(ERR(E_NODATA));
    if (mode != 0 && mode != 1) SE(E_INVALIDARG);
    s->looping = mode;
    if (s->play == P_PLAYING) {                                     /* (looping or not may have changed) */
        DWORD st = 0;
        IDirectSoundBuffer_GetStatus(s->buf, &st);
        if (st & DSBSTATUS_PLAYING) SE(IDirectSoundBuffer_Play(s->buf, 0, 0, mode ? DSBPLAY_LOOPING : 0));
    }
    s->play = P_PENDING;                                            /* (the next Flush starts it) */
    SE(S_OK);
}
static HRESULT WINAPI src_Stop(void *p_)
{
    SB;
    if (!s->buf) SE(ERR(E_NODATA));
    s->play = P_IDLE;
    source_quiet(s);
    SE(FAILED(IDirectSoundBuffer_Stop(s->buf)) ? ERR(E_STOP) : S_OK);
}
static HRESULT WINAPI src_SetWavePosition(void *p_, DWORD at)
{
    SB;
    if (!s->buf) SE(ERR(E_NODATA));
    if (at >= s->size) SE(E_INVALIDARG);
    SE(IDirectSoundBuffer_SetCurrentPosition(s->buf, at));
}
static HRESULT WINAPI src_GetWavePosition(void *p_, LPDWORD at)
{
    if (!at) return E_POINTER;
    SB;
    if (!s->buf) SE(ERR(E_NODATA));
    SE(IDirectSoundBuffer_GetCurrentPosition(s->buf, at, NULL));
}
static HRESULT WINAPI src_Rewind(void *p_) { return src_SetWavePosition(p_, 0); }
/* bytes to a frame: as reAL plays it, whatever nBlockAlign says */
static DWORD frame_bytes(const a3d_source *s)
{
    const DWORD n = s->fmt.wFormatTag == WAVE_FORMAT_PCM ? (DWORD)s->fmt.nChannels * (s->fmt.wBitsPerSample / 8) : s->fmt.nBlockAlign;
    return n ? n : 1;
}
static HRESULT WINAPI src_SetWaveTime(void *p_, float t)
{
    a3d_source *s = S(p_);
    if (!(t >= 0.0f)) return E_INVALIDARG;
    if (!s->buf) return ERR(E_NODATA);
    const double at = (double)t * s->fmt.nSamplesPerSec;
    return at * frame_bytes(s) >= s->size ? E_INVALIDARG : src_SetWavePosition(p_, (DWORD)at * frame_bytes(s));
}
static HRESULT WINAPI src_GetWaveTime(void *p_, float *t)
{
    DWORD at = 0;
    if (!t) return E_POINTER;
    HRESULT hr = src_GetWavePosition(p_, &at);
    if (SUCCEEDED(hr)) *t = (float)((double)(at / frame_bytes(S(p_))) / S(p_)->fmt.nSamplesPerSec);
    return hr;
}
static HRESULT WINAPI src_GetStatus(void *p_, LPDWORD st)
{
    if (!st) return E_POINTER;
    SB;
    *st = 0;
    if (s->play == P_PENDING) *st = ST_WAITING;
    else if (s->play == P_PLAYING && s->buf) {
        DWORD d = 0;
        IDirectSoundBuffer_GetStatus(s->buf, &d);
        if (d & DSBSTATUS_PLAYING) *st = ST_PLAYING | (d & DSBSTATUS_LOOPING ? ST_LOOPING : 0);
    }
    SE(S_OK);
}
/* three floats, set and got both ways */
#define VEC3(IF, T, NAME, FIELD, RET) \
static HRESULT WINAPI IF##_Set##NAME##3f(void *p_, float x, float y, float z) { T *s = T##_(p_); set3(s->FIELD, x, y, z); return RET; } \
static HRESULT WINAPI IF##_Get##NAME##3f(void *p_, float *x, float *y, float *z) \
{ T *s = T##_(p_); if (!x || !y || !z) return E_POINTER; *x = s->FIELD[0]; *y = s->FIELD[1]; *z = s->FIELD[2]; return S_OK; } \
static HRESULT WINAPI IF##_Set##NAME##3fv(void *p_, float *v) { return v ? IF##_Set##NAME##3f(p_, v[0], v[1], v[2]) : E_POINTER; } \
static HRESULT WINAPI IF##_Get##NAME##3fv(void *p_, float *v) { return v ? IF##_Get##NAME##3f(p_, v, v + 1, v + 2) : E_POINTER; }
#define a3d_source_(p) S(p)
VEC3(src, a3d_source, Position, pos, NATIVE_OK)
VEC3(src, a3d_source, Velocity, vel, NATIVE_OK)
/* the angles' vectors: heading about y, pitch about x, roll about z, degrees; at 0 0 0 front is +z left-handed and -z
 * right-handed.  (measured, both: tests/a3dtest.c) */
static void angles(const float *a, float *f, float *u, DWORD left)
{
    const float d = 0.017453293f, ch = cosf(a[0] * d), sh = sinf(a[0] * d), cp = cosf(a[1] * d), sp = sinf(a[1] * d),
                cr = cosf(a[2] * d), sr = sinf(a[2] * d), k = left ? 1.0f : -1.0f;
    set3(f, k * sh * cp, k * -sp, k * ch * cp);
    set3(u, sh * sp * cr - ch * sr, cp * cr, ch * sp * cr + sh * sr);
}
/* and back, for the getters of an orientation given as vectors (or not at all).  Aureal's gives a front along x
 * heading 0, a roll of 90 degrees or more too little, and left-handed the pitch and the roll the other way round than its
 * setter takes them; with the fixes what is read is what sets the same vectors.  (straight ahead reads 360 left-handed) */
static void unangles(const float *f, const float *u, float *a, DWORD left)
{
    const float d = 57.29578f, k = left ? 1.0f : -1.0f, flat = sqrtf(f[0] * f[0] + f[2] * f[2]);
    float h = f[0] != 0.0f || f[2] != 0.0f ? atan2f(k * f[0], k * f[2]) : 0.0f;
    float deg = h * d;
    if (deg < 0.0f || (left && f[0] == 0.0f && f[2] > 0.0f)) deg += 360.0f;
    if (g_cfg.fixes) {
        a[0] = deg;
        a[1] = atan2f(-k * f[1], flat) * d;
        a[2] = atan2f((u[2] * sinf(h) - u[0] * cosf(h)) * flat, u[1]) * d;
        return;
    }
    const float c[3] = { f[1] * u[2] - f[2] * u[1], f[2] * u[0] - f[0] * u[2], f[0] * u[1] - f[1] * u[0] };
    const float side = sqrtf(c[0] * c[0] + c[2] * c[2]);
    a[0] = f[2] != 0.0f ? deg : 0.0f;
    a[1] = flat != 0.0f ? atanf(f[1] / flat) * d : 0.0f;
    a[2] = side != 0.0f ? atanf(c[1] / side) * d : 0.0f;
}
static HRESULT WINAPI src_SetOrientationAngles3f(void *p_, float h, float p, float b)
{ a3d_source *s = S(p_); set3(s->ang, h, p, b); s->by_ang = TRUE; angles(s->ang, s->front, s->up, s->root ? s->root->cs_hand : 0); return NATIVE_OK; }
static HRESULT WINAPI src_GetOrientationAngles3f(void *p_, float *h, float *p, float *b)
{ a3d_source *s = S(p_); if (!h || !p || !b) return E_POINTER; if (!s->by_ang) unangles(s->front, s->up, s->ang, s->root ? s->root->cs_hand : 0);
  *h = s->ang[0]; *p = s->ang[1]; *b = s->ang[2]; return S_OK; }
static HRESULT WINAPI src_SetOrientationAngles3fv(void *p_, float *v) { return v ? src_SetOrientationAngles3f(p_, v[0], v[1], v[2]) : E_POINTER; }
static HRESULT WINAPI src_GetOrientationAngles3fv(void *p_, float *v) { return v ? src_GetOrientationAngles3f(p_, v, v + 1, v + 2) : E_POINTER; }
static HRESULT WINAPI src_SetOrientation6f(void *p_, float a, float b, float c, float d, float e, float f)
{ a3d_source *s = S(p_); s->by_ang = FALSE; set3(s->front, a, b, c); set3(s->up, d, e, f); return NATIVE_OK; }
static HRESULT WINAPI src_GetOrientation6f(void *p_, float *a, float *b, float *c, float *d, float *e, float *f)
{ a3d_source *s = S(p_); if (!a || !b || !c || !d || !e || !f) return E_POINTER;
  *a = s->front[0]; *b = s->front[1]; *c = s->front[2]; *d = s->up[0]; *e = s->up[1]; *f = s->up[2]; return S_OK; }
static HRESULT WINAPI src_SetOrientation6fv(void *p_, float *v) { return v ? src_SetOrientation6f(p_, v[0], v[1], v[2], v[3], v[4], v[5]) : E_POINTER; }
static HRESULT WINAPI src_GetOrientation6fv(void *p_, float *v) { return v ? src_GetOrientation6f(p_, v, v + 1, v + 2, v + 3, v + 4, v + 5) : E_POINTER; }
static HRESULT WINAPI src_SetCone(void *p_, float in, float out, float g)
{
    a3d_source *s = S(p_);
    if (!(g >= 0.0f && g <= 1.0f) || !(in <= out) || !(in >= 0.0f) || !(out <= 180.0f)) return E_INVALIDARG;
    s->cone_in = in; s->cone_out = out; s->cone_gain = g;
    return NATIVE_OK;
}
static HRESULT WINAPI src_GetCone(void *p_, float *in, float *out, float *g)
{ a3d_source *s = S(p_); if (!in || !out || !g) return E_POINTER; *in = s->cone_in; *out = s->cone_out; *g = s->cone_gain; return S_OK; }
static HRESULT WINAPI src_SetMinMaxDistance(void *p_, float mn, float mx, DWORD mode)
{
    a3d_source *s = S(p_);
    s->dmin = mn > 0.000001f ? mn : 0.000001f;
    s->dmax = mx > 0.000001f ? mx : 0.000002f;
    s->dmode = mode;
    return NATIVE_OK;
}
static HRESULT WINAPI src_GetMinMaxDistance(void *p_, float *mn, float *mx, LPDWORD mode)
{ a3d_source *s = S(p_); if (!mn || !mx || !mode) return E_POINTER; *mn = s->dmin; *mx = s->dmax; *mode = s->dmode; return S_OK; }
/* one float within a range */
#define NUM(IF, T, NAME, FIELD, LO, HI, RET) \
static HRESULT WINAPI IF##_Set##NAME(void *p_, float v) { T *s = T##_(p_); if (!(v >= (LO) && v <= (HI))) return E_INVALIDARG; s->FIELD = v; return RET; } \
static HRESULT WINAPI IF##_Get##NAME(void *p_, float *v) { if (!v) return E_POINTER; *v = T##_(p_)->FIELD; return S_OK; }
#define BIG 3.4e38f
NUM(src, a3d_source, Gain, gain, 0.0f, 1.0f, S_OK)
NUM(src, a3d_source, Pitch, pitch, 0.25f, 4.0f, S_OK)
NUM(src, a3d_source, DopplerScale, doppler, 0.0f, BIG, NATIVE_OK)
NUM(src, a3d_source, DistanceModelScale, dscale, 0.0f, BIG, NATIVE_OK)
NUM(src, a3d_source, Priority, priority, 0.0f, 1.0f, S_OK)
NUM(src, a3d_source, ReflectionDelayScale, rdelay, 0.0f, BIG, NATIVE_OK)
NUM(src, a3d_source, ReflectionGainScale, rgain, 0.0f, BIG, NATIVE_OK)
static HRESULT WINAPI src_SetEq(void *p_, float v)
{ a3d_source *s = S(p_); if (!(v >= 0.0f && v <= 1.0f)) return E_INVALIDARG; s->eq = v; s->eq_curve = eq_curve(v); return NATIVE_OK; }
static HRESULT WINAPI src_GetEq(void *p_, float *v) { if (!v) return E_POINTER; *v = S(p_)->eq; return S_OK; }
static HRESULT WINAPI src_SetRenderMode(void *p_, DWORD m) { S(p_)->render = m; return S_OK; }
static HRESULT WINAPI src_GetRenderMode(void *p_, LPDWORD m) { if (!m) return E_POINTER; *m = S(p_)->render; return S_OK; }
static HRESULT WINAPI src_GetAudibility(void *p_, float *v) { if (!v) return E_POINTER; *v = S(p_)->audibility; return S_OK; }
static HRESULT WINAPI src_GetOcclusionFactor(void *p_, float *v) { if (!v) return E_POINTER; *v = S(p_)->occ_factor; return S_OK; }
static HRESULT WINAPI src_SetPanValues(void *p_, DWORD n, float *v)
{ if (!v) return E_POINTER; for (DWORD k = 0; k < n && k < 2; k++) S(p_)->pan[k] = v[k]; return S_OK; }
static HRESULT WINAPI src_GetPanValues(void *p_, DWORD n, float *v)
{ if (!v) return E_POINTER; for (DWORD k = 0; k < n && k < 2; k++) v[k] = S(p_)->pan[k]; return S_OK; }
static HRESULT WINAPI src_SetWaveEvent(void *p_, DWORD at, HANDLE ev)
{
    SB;
    if (!s->buf) SE(ERR(E_NODATA));
    (void)at; (void)ev;
    SE(ERR(E_UNIMPL));                          /* (the buffer would need DSBCAPS_CTRLPOSITIONNOTIFY; Unreal sets none) */
}
static HRESULT WINAPI src_ClearWaveEvents(void *p_) { return S(p_)->buf ? S_OK : ERR(E_NODATA); }
static HRESULT WINAPI src_SetTransformMode(void *p_, DWORD m) { if (m >= 2) return E_INVALIDARG; S(p_)->transform = m; return S_OK; }
static HRESULT WINAPI src_GetTransformMode(void *p_, LPDWORD m) { if (!m) return E_POINTER; *m = S(p_)->transform; return S_OK; }

static const void *const src_vtbl[] = {
    (void *)src_QueryInterface, (void *)src_AddRef, (void *)src_Release, (void *)src_LoadWaveFile,
    (void *)src_LoadWaveData, (void *)src_AllocateWaveData, (void *)src_FreeWaveData, (void *)src_SetWaveFormat,
    (void *)src_GetWaveFormat, (void *)src_GetWaveSize, (void *)src_GetType, (void *)src_Lock, (void *)src_Unlock,
    (void *)src_Play, (void *)src_Stop, (void *)src_Rewind, (void *)src_SetWaveTime, (void *)src_GetWaveTime,
    (void *)src_SetWavePosition, (void *)src_GetWavePosition, (void *)src_SetPosition3f, (void *)src_GetPosition3f,
    (void *)src_SetPosition3fv, (void *)src_GetPosition3fv, (void *)src_SetOrientationAngles3f,
    (void *)src_GetOrientationAngles3f, (void *)src_SetOrientationAngles3fv, (void *)src_GetOrientationAngles3fv,
    (void *)src_SetOrientation6f, (void *)src_GetOrientation6f, (void *)src_SetOrientation6fv,
    (void *)src_GetOrientation6fv, (void *)src_SetVelocity3f, (void *)src_GetVelocity3f, (void *)src_SetVelocity3fv,
    (void *)src_GetVelocity3fv, (void *)src_SetCone, (void *)src_GetCone, (void *)src_SetMinMaxDistance,
    (void *)src_GetMinMaxDistance, (void *)src_SetGain, (void *)src_GetGain, (void *)src_SetPitch,
    (void *)src_GetPitch, (void *)src_SetDopplerScale, (void *)src_GetDopplerScale,
    (void *)src_SetDistanceModelScale, (void *)src_GetDistanceModelScale, (void *)src_SetEq, (void *)src_GetEq,
    (void *)src_SetPriority, (void *)src_GetPriority, (void *)src_SetRenderMode, (void *)src_GetRenderMode,
    (void *)src_GetAudibility, (void *)src_GetOcclusionFactor, (void *)src_GetStatus, (void *)src_SetPanValues,
    (void *)src_GetPanValues, (void *)src_SetWaveEvent, (void *)src_ClearWaveEvents, (void *)src_SetTransformMode,
    (void *)src_GetTransformMode, (void *)src_SetReflectionDelayScale, (void *)src_GetReflectionDelayScale,
    (void *)src_SetReflectionGainScale, (void *)src_GetReflectionGainScale,
};

/* ---------------------------------------------------------------- materials and lists */
#define M(p) ((a3d_material *)(p))
static HRESULT WINAPI mat_QueryInterface(void *p_, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_A3dMaterial)) return E_NOINTERFACE;
    InterlockedIncrement(&M(p_)->ref);
    *out = p_;
    return S_OK;
}
static ULONG WINAPI mat_AddRef(void *p_) { return InterlockedIncrement(&M(p_)->ref); }
static ULONG WINAPI mat_Release(void *p_)
{ const LONG n = InterlockedDecrement(&M(p_)->ref); if (n <= 0) HeapFree(GetProcessHeap(), 0, p_); return n > 0 ? n : 0; }
static HRESULT WINAPI mat_Load(void *p_, LPSTR f) { (void)p_; (void)f; return ERR(E_UNIMPL); }
static HRESULT WINAPI mat_Save(void *p_, LPSTR f) { (void)p_; (void)f; return ERR(E_UNIMPL); }
static HRESULT WINAPI mat_UnSerialize(void *p_, LPVOID d, UINT n) { (void)p_; (void)d; (void)n; return ERR(E_UNIMPL); }
static HRESULT WINAPI mat_Serialize(void *p_, LPVOID *d, UINT *n) { (void)p_; (void)d; (void)n; return ERR(E_UNIMPL); }
static HRESULT mat_new(const a3d_material *from, void **out);
static HRESULT WINAPI mat_Duplicate(void *p_, void **out) { return out ? mat_new(M(p_), out) : E_POINTER; }
static HRESULT WINAPI mat_SetNameID(void *p_, LPSTR n) { if (!n) return E_POINTER; lstrcpynA(M(p_)->name, n, 64); return S_OK; }
static HRESULT WINAPI mat_GetNameID(void *p_, LPSTR n, INT c) { if (!n || c < 1) return E_POINTER; lstrcpynA(n, M(p_)->name, c); return S_OK; }
static HRESULT WINAPI mat_SelectPreset(void *p_, DWORD k) { (void)p_; (void)k; return S_OK; }
static HRESULT WINAPI mat_GetClosestPreset(void *p_, LPDWORD k) { (void)p_; if (!k) return E_POINTER; *k = 0; return S_OK; }
#define PAIR(NAME, FIELD) \
static HRESULT WINAPI mat_Set##NAME(void *p_, float g, float h) \
{ if (!(g >= 0.0f && g <= 1.0f && h >= 0.0f && h <= 1.0f)) return E_INVALIDARG; M(p_)->FIELD[0] = g; M(p_)->FIELD[1] = h; M(p_)->FIELD##_hf = eq_curve(h); return S_OK; } \
static HRESULT WINAPI mat_Get##NAME(void *p_, float *g, float *h) \
{ if (!g || !h) return E_POINTER; *g = M(p_)->FIELD[0]; *h = M(p_)->FIELD[1]; return S_OK; }
PAIR(Reflectance, refl)
PAIR(Transmittance, trans)
static const void *const mat_vtbl[] = {
    (void *)mat_QueryInterface, (void *)mat_AddRef, (void *)mat_Release, (void *)mat_Load, (void *)mat_Save,
    (void *)mat_UnSerialize, (void *)mat_Serialize, (void *)mat_Duplicate, (void *)mat_SetNameID,
    (void *)mat_GetNameID, (void *)mat_SelectPreset, (void *)mat_GetClosestPreset, (void *)mat_SetReflectance,
    (void *)mat_GetReflectance, (void *)mat_SetTransmittance, (void *)mat_GetTransmittance,
};
static HRESULT mat_new(const a3d_material *from, void **out)
{
    a3d_material *m = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*m));
    *out = m;
    if (!m) return E_OUTOFMEMORY;
    if (from) *m = *from;
    else m->refl[0] = m->refl_hf = 1.0f;        /* (all of the sound back, none of it through; the getter's 0 is not so) */
    m->vtbl = &mat_vtbl;
    m->ref = 1;
    return S_OK;
}
#define L(p) ((a3d_list *)(p))
static HRESULT WINAPI list_QueryInterface(void *p_, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_A3dList)) return E_NOINTERFACE;
    InterlockedIncrement(&L(p_)->ref);
    *out = p_;
    return S_OK;
}
static ULONG WINAPI list_AddRef(void *p_) { return InterlockedIncrement(&L(p_)->ref); }
static ULONG WINAPI list_Release(void *p_)
{
    a3d_list *l = L(p_);
    const LONG n = InterlockedDecrement(&l->ref);
    if (n > 0) return n;
    ENTER();
    a3d_root *r = l->root;
    if (r) {
        for (a3d_list **q = &r->lists; *q; q = &(*q)->next) if (*q == l) { *q = l->next; break; }
        for (a3d_source *s = r->sources; s; s = s->next) if (s->occ_list == l) s->occ_list = NULL;
        if (l->recording && !--r->recording) r->rec.n = 0;
    }
    els_free(&l->els);
    LEAVE();
    HeapFree(GetProcessHeap(), 0, l);
    return 0;
}
/* emptied: the lists in it let go */
static void els_clear(a3d_els *g)
{
    const UINT32 n = g->n;
    g->n = 0;
    for (UINT32 i = 0; i < n; i++) if (g->e[i].kind == EL_LIST) { g->e[i].list->called = FALSE; list_Release(g->e[i].list); }
}
#define LB a3d_list *l = L(p_); ENTER(); a3d_root *r = l->root
static HRESULT WINAPI list_Begin(void *p_)
{
    LB;
    if (l->ended) SE(ERR(E_LISTCLOSED));
    if (!r || l->failed || l->recording) { l->failed = TRUE; SE(E_FAIL); }
    l->at = r->rec.n;
    l->recording = l->begun = TRUE;
    r->recording++;
    SE(S_OK);
}
/* closed for good; the number of its elements, materials too (Unreal counts on it: it calls lists until it has 500) */
static HRESULT WINAPI list_End(void *p_)
{
    LB;
    if (!l->begun) SE(ERR(E_LISTNOTBEGUN));
    if (l->ended) SE(ERR(E_LISTCLOSED));
    if (!r || !l->recording) SE(E_FAIL);
    const UINT32 n = r->rec.n - l->at;
    if (!l->failed && n && (l->els.e = HeapAlloc(GetProcessHeap(), 0, n * sizeof(a3d_el)))) {
        memcpy(l->els.e, r->rec.e + l->at, n * sizeof(a3d_el));
        l->els.n = l->els.cap = n;
        l->ended = TRUE;
    } else l->failed = TRUE;
    l->recording = FALSE;
    if (!--r->recording) r->rec.n = 0;
    SE(l->failed ? E_FAIL : (HRESULT)n);
}
static HRESULT WINAPI list_Call(void *p_)
{
    LB;
    if (!r || !l->ended) SE(S_OK);
    a3d_el *e = el_add(&r->geo, EL_LIST);
    if (!e) SE(ERR(E_MEMORY));
    e->list = l;
    InterlockedIncrement(&l->ref);
    l->called = TRUE;
    SE((HRESULT)l->els.n);
}
/* (a saving: only the material of a list passed over would tell) */
static HRESULT WINAPI list_EnableBoundingVol(void *p_) { return L(p_)->begun ? ERR(E_BOXLATE) : S_OK; }
static const void *const list_vtbl[] = {
    (void *)list_QueryInterface, (void *)list_AddRef, (void *)list_Release, (void *)list_Begin, (void *)list_End,
    (void *)list_Call, (void *)list_EnableBoundingVol,
};

/* ---------------------------------------------------------------- the root, its listener and geometry (one object) */
#define R(p) ((a3d_root *)(p))
#define RL(p) ((a3d_root *)((char *)(p) - offsetof(a3d_root, vtbl_lst)))
#define RG(p) ((a3d_root *)((char *)(p) - offsetof(a3d_root, vtbl_geom)))
static void root_close(a3d_root *r)
{
    ENTER();
    for (a3d_source *s = r->sources, *n; s; s = n) {        /* (sources the game still holds: without a buffer) */
        n = s->next;
        source_free_data(s);
        s->root = NULL; s->next = NULL;
    }
    r->sources = NULL;
    els_clear(&r->geo);
    for (a3d_list *l = r->lists, *n; l; l = n) { n = l->next; l->root = NULL; l->next = NULL; }
    r->lists = NULL;
    r->recording = 0;
    els_free(&r->geo); els_free(&r->rec);
    if (r->lst) IDirectSound3DListener_Release(r->lst);
    if (r->primary) IDirectSoundBuffer_Release(r->primary);
    if (r->ds) IDirectSound_Release(r->ds);
    r->lst = NULL; r->primary = NULL; r->ds = NULL;
    LEAVE();
}
static ULONG root_release(a3d_root *r)
{
    const LONG n = InterlockedDecrement(&r->ref);
    if (n > 0) return n;
    LOG_INFO("A3D: closed");
    root_close(r);
    HeapFree(GetProcessHeap(), 0, r);
    return 0;
}
static HRESULT root_qi(a3d_root *r, REFIID iid, void **out)
{
    char gb[64];
    if (!out) return E_POINTER;
    if (IsEqualIID(iid, &IID_A3d4)) { r->version = 4; *out = &r->vtbl; }
    else if (IsEqualIID(iid, &IID_A3d3)) { if (r->version < 3) r->version = 3; *out = &r->vtbl; }   /* (the first methods of IA3d4) */
    else if (IsEqualIID(iid, &IID_IUnknown)) *out = &r->vtbl;
    else if (IsEqualIID(iid, &IID_A3dListener)) *out = &r->vtbl_lst;
    else if (IsEqualIID(iid, &IID_A3dGeom)) *out = &r->vtbl_geom;
    else {
        *out = NULL;
        LOG_INFO("A3D: interface %s not offered", rl_guid_str(iid, gb));
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&r->ref);
    return S_OK;
}
static HRESULT WINAPI root_QueryInterface(void *p_, REFIID i, void **o) { return root_qi(R(p_), i, o); }
static ULONG WINAPI root_AddRef(void *p_) { return InterlockedIncrement(&R(p_)->ref); }
static ULONG WINAPI root_Release(void *p_) { return root_release(R(p_)); }
#define READY if (!R(p_)->ds) return ERR(E_BEFOREINIT)
static HRESULT WINAPI root_SetOutputMode(void *p_, DWORD a, DWORD b, DWORD c) { READY; (void)a; (void)b; (void)c; return S_OK; }
static HRESULT WINAPI root_GetOutputMode(void *p_, LPDWORD a, LPDWORD b, LPDWORD c)
{ if (!a || !b || !c) return E_POINTER; READY; *a = 2; *b = 1; *c = 2; return S_OK; }
static HRESULT WINAPI root_SetResourceManagerMode(void *p_, DWORD m) { READY; (void)m; return ERR(E_UNIMPL); }
static HRESULT WINAPI root_GetResourceManagerMode(void *p_, LPDWORD m) { READY; if (!m) return E_POINTER; return ERR(E_UNIMPL); }
static HRESULT WINAPI root_SetHFAbsorbFactor(void *p_, float f) { R(p_)->hf = f; return S_OK; }
static HRESULT WINAPI root_GetHFAbsorbFactor(void *p_, float *f) { if (!f) return E_POINTER; *f = R(p_)->hf; return S_OK; }
static HRESULT WINAPI root_RegisterVersion(void *p_, DWORD v) { READY; (void)v; return S_OK; }
typedef struct { DWORD dwSize, dwFlags, r1, r2, dwOutputChannels, dwMinSampleRate, dwMaxSampleRate, dwMax2DBuffers, dwMax3DBuffers; } caps_hw;
typedef struct { DWORD dwSize, dwVersion, dwFlags, r1, r2, dwOutputChannels, dwMinSampleRate, dwMaxSampleRate, dwMax2DBuffers, dwMax3DBuffers; } caps_sw;
static HRESULT WINAPI root_GetSoftwareCaps(void *p_, caps_sw *c)
{
    if (!c) return E_POINTER;
    READY;
    const DWORD n = c->dwSize;
    memset(c, 0, sizeof(*c));
    c->dwSize = n; c->dwVersion = 20; c->dwFlags = F_DIRECT | F_OCCLUDE; c->dwOutputChannels = 2;     /* (as 3.02's) */
    c->dwMinSampleRate = 6000; c->dwMaxSampleRate = 100000; c->dwMax2DBuffers = c->dwMax3DBuffers = 64;
    return S_OK;
}
static HRESULT WINAPI root_GetHardwareCaps(void *p_, caps_hw *c)
{
    if (!c) return E_POINTER;
    READY;
    const DWORD n = c->dwSize;
    memset(c, 0, sizeof(*c));
    c->dwSize = n; c->dwFlags = F_DIRECT | F_REFLECT | F_OCCLUDE;
    c->dwOutputChannels = 2; c->dwMinSampleRate = 100; c->dwMaxSampleRate = 200000;
    c->dwMax2DBuffers = c->dwMax3DBuffers = (DWORD)g_cfg.max_voices;
    return S_OK;
}
static HRESULT WINAPI root_Clear(void *p_)
{
    a3d_root *r = R(p_);
    ENTER();
    if (r->recording) SE(E_FAIL);
    els_clear(&r->geo);
    memcpy(r->first, r->bound, sizeof(r->first));
    SE(S_OK);
}
static HRESULT WINAPI root_Flush(void *p_)
{
    a3d_root *r = R(p_);
    ENTER();
    if (r->recording) SE(E_FAIL);
    if (r->ds) frame(r);
    SE(S_OK);
}
static HRESULT WINAPI root_Compat(void *p_, DWORD a, DWORD b) { (void)p_; LOG_CALL("A3D: Compat(%lu, %lu)", a, b); return S_OK; }
static HRESULT WINAPI root_Init(void *p_, GUID *dev, DWORD features, DWORD prefs)
{
    a3d_root *r = R(p_);
    (void)dev;
    HRESULT hr;
    LOG_INFO("A3D: Init, features %#lx, preferences %#lx", features, prefs);
    ENTER();
    if (r->ds) { LEAVE(); return S_OK; }
    hr = rl_dsound_create(&IID_IDirectSound, (void **)&r->ds, FALSE);
    if (SUCCEEDED(hr)) hr = IDirectSound_Initialize(r->ds, NULL);
    if (SUCCEEDED(hr)) {
        IDirectSound_SetCooperativeLevel(r->ds, GetDesktopWindow(), DSSCL_NORMAL);
        DSBUFFERDESC d;
        memset(&d, 0, sizeof(d));
        d.dwSize = sizeof(d);
        d.dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D;
        hr = IDirectSound_CreateSoundBuffer(r->ds, &d, &r->primary, NULL);
    }
    if (SUCCEEDED(hr)) hr = IDirectSoundBuffer_QueryInterface(r->primary, &IID_IDirectSound3DListener, (void **)&r->lst);
    if (SUCCEEDED(hr)) r->features = features;
    else {
        LOG_INFO("A3D: no output (%08lx)", hr);
        root_close(r);
        hr = ERR(23);
    }
    LEAVE();
    return hr;
}
static HRESULT WINAPI root_IsFeatureAvailable(void *p_, DWORD f)
{
    const a3d_root *r = R(p_);
    const BOOL has = (f & r->features & (F_REFLECT | F_OCCLUDE)) != 0;
    if (r->version > 3) return has;                             /* (a BOOL from IA3d4 on) */
    return has ? S_OK : f & r->features ? ERR(E_NOTSUP) : ERR(E_NOTREQ);
}
static HRESULT WINAPI root_NewSource(void *p_, DWORD type, void **out)
{
    a3d_root *r = R(p_);
    READY;
    if (type > 15) return E_INVALIDARG;
    if (!out) return E_POINTER;
    a3d_source *s = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*s));
    *out = s;
    if (!s) return E_OUTOFMEMORY;
    s->vtbl = &src_vtbl;
    s->ref = 1;
    s->type = type;
    s->gain = s->pitch = s->doppler = s->dscale = s->eq = s->eq_curve = s->rdelay = s->rgain = s->pan[0] = s->pan[1] = s->cone_gain = 1.0f;
    s->occ[0] = s->occ[1] = s->occ_to[0] = s->occ_to[1] = 1.0f;
    s->priority = 0.5f;
    s->dmin = r->units; s->dmax = 5000.0f * r->units;
    s->render = type & 1 ? RM_NATIVE : RM_REFLECT | RM_OCCLUDE;
    set3(s->front, 0.0f, 0.0f, -1.0f);
    set3(s->up, 0.0f, 1.0f, 0.0f);
    memcpy(s->mat, s_id, sizeof(s_id));
    s->root = r;
    ENTER();
    s->next = r->sources;
    r->sources = s;
    LEAVE();
    return S_OK;
}
static HRESULT WINAPI root_DuplicateSource(void *p_, void *from, void **out)
{
    a3d_root *r = R(p_);
    if (!from || !out) return E_POINTER;
    a3d_source *o = S(from), *q;
    ENTER();
    for (q = r->sources; q && q != o; q = q->next) { }
    if (!q) { LEAVE(); return ERR(E_NOTSOURCE); }
    if (!o->buf) { LEAVE(); return ERR(E_NODATA); }
    HRESULT hr = root_NewSource(p_, o->type, out);
    if (SUCCEEDED(hr)) {
        a3d_source *s = *out, *next = s->next;
        *s = *o;
        s->ref = 1; s->next = next; s->play = P_IDLE; s->buf = NULL; s->b3d = NULL; s->set_vol = 1; s->set_rate = 0; s->set_pan = 1;
        s->occ[0] = s->occ[1] = s->occ_to[0] = s->occ_to[1] = 1.0f;
        s->occ_rate[0] = s->occ_rate[1] = s->occ_factor = 0.0f; s->occ_list = NULL; s->traces = 0;
        echoes_off(s); memset(s->wall, 0, sizeof(s->wall)); s->heard[0] = s->heard[1] = 0.0f;
        hr = IDirectSound_DuplicateSoundBuffer(r->ds, o->buf, &s->buf);
        rl_buffer *b = SUCCEEDED(hr) ? rl_buffer_from_iface(s->buf) : NULL;
        if (b) b->is_a3d = TRUE;
        if (SUCCEEDED(hr)) { if (o->b3d) IDirectSoundBuffer_QueryInterface(s->buf, &IID_IDirectSound3DBuffer, (void **)&s->b3d); }
        else { src_Release(s); *out = NULL; hr = ERR(22); }
    }
    LEAVE();
    return hr;
}
static HRESULT WINAPI root_SetCooperativeLevel(void *p_, HWND w, DWORD l)
{
    READY;
    if (!w || (l != 1 && l != 3)) return E_INVALIDARG;
    ENTER();
    if (R(p_)->ds) IDirectSound_SetCooperativeLevel(R(p_)->ds, w, l);
    R(p_)->coop = l;
    LEAVE();
    return S_OK;
}
static HRESULT WINAPI root_GetCooperativeLevel(void *p_, LPDWORD l) { if (!l) return E_POINTER; READY; *l = R(p_)->coop; return S_OK; }
static HRESULT WINAPI root_SetCoordinateSystem(void *p_, DWORD c)
{
    a3d_root *r = R(p_);
    if (r->cs_set) return ERR(E_CSONCE);
    if (c > 1) return E_INVALIDARG;
    r->cs_hand = c;
    r->cs_set = TRUE;
    return S_OK;
}
static HRESULT WINAPI root_GetCoordinateSystem(void *p_, LPDWORD c) { if (!c) return E_POINTER; *c = R(p_)->cs_hand; return S_OK; }
#define a3d_root_(p) R(p)
NUM(root, a3d_root, MaxReflectionDelayTime, max_delay, 0.0f, BIG, S_OK)
NUM(root, a3d_root, OutputGain, out_gain, 0.0f, 1.0f, S_OK)
NUM(root, a3d_root, RMPriorityBias, bias, 0.0f, 1.0f, S_OK)
NUM(root, a3d_root, UnitsPerMeter, units, 1e-30f, BIG, S_OK)
NUM(root, a3d_root, DopplerScale, doppler, 0.0f, BIG, S_OK)
NUM(root, a3d_root, DistanceModelScale, dscale, 0.0f, BIG, S_OK)
static HRESULT WINAPI root_SetNumFallbackSources(void *p_, DWORD n) { READY; R(p_)->fallback = n; return S_OK; }
static HRESULT WINAPI root_GetNumFallbackSources(void *p_, LPDWORD n) { if (!n) return E_POINTER; READY; *n = R(p_)->fallback; return S_OK; }
static HRESULT WINAPI root_DisableViewer(void *p_) { (void)p_; return S_OK; }
static HRESULT WINAPI root_SetEq(void *p_, float v)
{ if (!(v >= 0.0f && v <= 1.0f)) return E_INVALIDARG; R(p_)->eq = v; R(p_)->eq_curve = eq_curve(v); return S_OK; }
static HRESULT WINAPI root_GetEq(void *p_, float *v) { if (!v) return E_POINTER; *v = R(p_)->eq; return S_OK; }
static HRESULT WINAPI root_Shutdown(void *p_) { root_close(R(p_)); return S_OK; }  /* (Aureal's frees the object: a Release after it is safe here) */
static HRESULT WINAPI root_RegisterApp(void *p_, REFIID i) { (void)p_; (void)i; return S_OK; }

static HRESULT WINAPI lst_QueryInterface(void *p_, REFIID i, void **o) { return root_qi(RL(p_), i, o); }
static ULONG WINAPI lst_AddRef(void *p_) { return InterlockedIncrement(&RL(p_)->ref); }
static ULONG WINAPI lst_Release(void *p_) { return root_release(RL(p_)); }
typedef a3d_root a3d_listener;
#define a3d_listener_(p) RL(p)
VEC3(lst, a3d_listener, Position, lpos, S_OK)
VEC3(lst, a3d_listener, Velocity, lvel, S_OK)
static HRESULT WINAPI lst_SetOrientationAngles3f(void *p_, float h, float p, float b)
{ a3d_root *r = RL(p_); set3(r->lang, h, p, b); r->by_ang = TRUE; angles(r->lang, r->lfront, r->lup, r->cs_hand); return S_OK; }
static HRESULT WINAPI lst_GetOrientationAngles3f(void *p_, float *h, float *p, float *b)
{ a3d_root *r = RL(p_); if (!h || !p || !b) return E_POINTER; if (!r->by_ang) unangles(r->lfront, r->lup, r->lang, r->cs_hand);
  *h = r->lang[0]; *p = r->lang[1]; *b = r->lang[2]; return S_OK; }
static HRESULT WINAPI lst_SetOrientationAngles3fv(void *p_, float *v) { return v ? lst_SetOrientationAngles3f(p_, v[0], v[1], v[2]) : E_POINTER; }
static HRESULT WINAPI lst_GetOrientationAngles3fv(void *p_, float *v) { return v ? lst_GetOrientationAngles3f(p_, v, v + 1, v + 2) : E_POINTER; }
static HRESULT WINAPI lst_SetOrientation6f(void *p_, float a, float b, float c, float d, float e, float f)
{ a3d_root *r = RL(p_); r->by_ang = FALSE; set3(r->lfront, a, b, c); set3(r->lup, d, e, f); return S_OK; }
static HRESULT WINAPI lst_GetOrientation6f(void *p_, float *a, float *b, float *c, float *d, float *e, float *f)
{ a3d_root *r = RL(p_); if (!a || !b || !c || !d || !e || !f) return E_POINTER;
  *a = r->lfront[0]; *b = r->lfront[1]; *c = r->lfront[2]; *d = r->lup[0]; *e = r->lup[1]; *f = r->lup[2]; return S_OK; }
static HRESULT WINAPI lst_SetOrientation6fv(void *p_, float *v) { return v ? lst_SetOrientation6f(p_, v[0], v[1], v[2], v[3], v[4], v[5]) : E_POINTER; }
static HRESULT WINAPI lst_GetOrientation6fv(void *p_, float *v) { return v ? lst_GetOrientation6f(p_, v, v + 1, v + 2, v + 3, v + 4, v + 5) : E_POINTER; }

static HRESULT WINAPI geom_QueryInterface(void *p_, REFIID i, void **o) { return root_qi(RG(p_), i, o); }
static ULONG WINAPI geom_AddRef(void *p_) { return InterlockedIncrement(&RG(p_)->ref); }
static ULONG WINAPI geom_Release(void *p_) { return root_release(RG(p_)); }
static HRESULT WINAPI geom_Enable(void *p_, DWORD f)
{ a3d_root *r = RG(p_); LOG_CALL("A3D: geometry %#lx on", f); if (!(f & r->features & (F_REFLECT | F_OCCLUDE))) return ERR(E_NOTSUP); r->enabled |= f; return S_OK; }
static HRESULT WINAPI geom_Disable(void *p_, DWORD f) { LOG_CALL("A3D: geometry %#lx off", f); RG(p_)->enabled &= ~f; return S_OK; }
static BOOL WINAPI geom_IsEnabled(void *p_, DWORD f) { return (RG(p_)->enabled & f) != 0; }
#define a3d_geom_(p) RG(p)
typedef a3d_root a3d_geom;
#define DW(NAME, FIELD) \
static HRESULT WINAPI geom_Set##NAME(void *p_, DWORD v) { RG(p_)->FIELD = v; return S_OK; } \
static HRESULT WINAPI geom_Get##NAME(void *p_, LPDWORD v) { if (!v) return E_POINTER; *v = RG(p_)->FIELD; return S_OK; }
DW(RenderMode, rmode)
#define EVERY(NAME, FIELD) \
static HRESULT WINAPI geom_Set##NAME(void *p_, DWORD v) { if (!v) return E_INVALIDARG; RG(p_)->FIELD = v; return S_OK; } \
static HRESULT WINAPI geom_Get##NAME(void *p_, LPDWORD v) { if (!v) return E_POINTER; *v = RG(p_)->FIELD; return S_OK; }
EVERY(ReflectionUpdateInterval, refl_every)
EVERY(OcclusionUpdateInterval, occl_every)
#define NOTDONE(NAME) \
static HRESULT WINAPI geom_Set##NAME(void *p_, DWORD v) { (void)p_; (void)v; return ERR(E_UNIMPL); } \
static HRESULT WINAPI geom_Get##NAME(void *p_, LPDWORD v) { (void)p_; (void)v; return ERR(E_UNIMPL); }
NOTDONE(OcclusionMode)
NOTDONE(ReflectionMode)
NUM(geom, a3d_geom, ReflectionGainScale, gscale, 0.0f, BIG, S_OK)
NUM(geom, a3d_geom, PolygonBloatFactor, bloat, 0.0f, BIG, S_OK)
static HRESULT WINAPI geom_SetReflectionDelayScale(void *p_, float v) { if (v >= 0.0f) RG(p_)->dlscale = v; return S_OK; }  /* (as Aureal's: no error) */
static HRESULT WINAPI geom_GetReflectionDelayScale(void *p_, float *v) { if (!v) return E_POINTER; *v = RG(p_)->dlscale; return S_OK; }
#define TOP(r) (r)->stack[(r)->depth]
static ULONG WINAPI geom_PushMatrix(void *p_)
{ a3d_root *r = RG(p_); if (r->depth >= DEPTH - 1) return (ULONG)E_FAIL; memcpy(r->stack[r->depth + 1], TOP(r), 64); r->depth++; return S_OK; }
static ULONG WINAPI geom_PopMatrix(void *p_) { a3d_root *r = RG(p_); if (!r->depth) return (ULONG)E_FAIL; r->depth--; return S_OK; }
static HRESULT WINAPI geom_LoadIdentity(void *p_) { memcpy(TOP(RG(p_)), s_id, 64); return S_OK; }
static HRESULT WINAPI geom_LoadMatrix(void *p_, float *m) { if (!m) return E_POINTER; memcpy(TOP(RG(p_)), m, 64); return S_OK; }
static HRESULT WINAPI geom_GetMatrix(void *p_, float *m) { if (!m) return E_POINTER; memcpy(m, TOP(RG(p_)), 64); return S_OK; }
static HRESULT WINAPI geom_MultMatrix(void *p_, float *m) { if (!m) return E_POINTER; mul(m, TOP(RG(p_)), TOP(RG(p_))); return S_OK; }
static HRESULT WINAPI geom_Translate3f(void *p_, float x, float y, float z)
{ float m[16]; memcpy(m, s_id, 64); m[12] = x; m[13] = y; m[14] = z; return geom_MultMatrix(p_, m); }
static HRESULT WINAPI geom_Translate3fv(void *p_, float *v) { return v ? geom_Translate3f(p_, v[0], v[1], v[2]) : E_POINTER; }
static HRESULT WINAPI geom_Rotate3f(void *p_, float a, float x, float y, float z)
{
    const float n = sqrtf(x * x + y * y + z * z), c = cosf(a * 0.017453293f), s = sinf(a * 0.017453293f), k = 1.0f - c;
    if (!(n > 0.0f)) return E_INVALIDARG;
    x /= n; y /= n; z /= n;
    float m[16] = { x * x * k + c, y * x * k + z * s, x * z * k - y * s, 0, x * y * k - z * s, y * y * k + c, y * z * k + x * s, 0,
                    x * z * k + y * s, y * z * k - x * s, z * z * k + c, 0, 0, 0, 0, 1 };
    return geom_MultMatrix(p_, m);
}
static HRESULT WINAPI geom_Rotate3fv(void *p_, float a, float *v) { return v ? geom_Rotate3f(p_, a, v[0], v[1], v[2]) : E_POINTER; }
static HRESULT WINAPI geom_Scale3f(void *p_, float x, float y, float z)
{ float m[16]; memcpy(m, s_id, 64); m[0] = x; m[5] = y; m[10] = z; return geom_MultMatrix(p_, m); }
static HRESULT WINAPI geom_Scale3fv(void *p_, float *v) { return v ? geom_Scale3f(p_, v[0], v[1], v[2]) : E_POINTER; }
static HRESULT WINAPI geom_Begin(void *p_, DWORD m)
{
    a3d_root *r = RG(p_);
    const DWORD k = m & ~EL_SUB;
    r->begin = k >= 2 && k <= 4 ? m : 0xffffffffu;
    if (r->begin == 0xffffffffu) return ERR(E_BADBEGIN);
    r->per = (int)k; r->pflags = 0;
    if (g_cfg.fixes) r->nv = 0;                 /* (Aureal's makes what is left of a polygon part of the next block's first) */
    return S_OK;
}
static HRESULT WINAPI geom_End(void *p_)
{ a3d_root *r = RG(p_); if (r->begin == 0xffffffffu) return ERR(E_NOBEGIN); r->begin = 0xffffffffu; return S_OK; }
static HRESULT WINAPI geom_Vertex3f(void *p_, float x, float y, float z)
{
    a3d_root *r = RG(p_);
    const float v[3] = { x, y, z };
    if (r->begin == 0xffffffffu) return ERR(E_OUTSIDE);
    if (!r->begin) return S_OK;                 /* (before the first Begin: taken, and nothing comes of it) */
    ENTER();
    xform(TOP(r), v, 1.0f, r->v[r->nv]);
    if (++r->nv < r->per) SE(S_OK);
    r->nv = 0;
    /* Aureal's: once off, off for the rest of the block.  For reflections with the fixes too: Nerf Arena Blast gives a
     * wall as one block, its small triangles first, not to reflect, then the two largest, which are to.  There only walls
     * of one or two triangles ever did, and its sounds were set by ear with that: with all of them it is too much */
    if (g_cfg.fixes) r->pflags &= EL_NO_REFLECT;
    if (!(r->rmode & F_OCCLUDE)) r->pflags |= EL_NO_OCCLUDE;
    if (!(r->rmode & F_REFLECT)) r->pflags |= EL_NO_REFLECT;
    a3d_el *e = el_add(r->recording ? &r->rec : &r->geo, r->begin);
    if (!e) SE(ERR(E_MEMORY));
    memcpy(e->p.v, r->v, sizeof(r->v));
    const float a[3] = { r->v[1][0] - r->v[0][0], r->v[1][1] - r->v[0][1], r->v[1][2] - r->v[0][2] };
    const float b[3] = { r->v[2][0] - r->v[0][0], r->v[2][1] - r->v[0][1], r->v[2][2] - r->v[0][2] };
    cross(b, a, e->p.n);                        /* (Normal's is not used) */
    unit(e->p.n);
    e->p.open = r->opening; e->p.open_at = r->open_at; e->p.flags = r->pflags; e->p.tag = r->tag;
    SE(S_OK);
}
static HRESULT WINAPI geom_Vertex3fv(void *p_, float *v) { return v ? geom_Vertex3f(p_, v[0], v[1], v[2]) : E_POINTER; }
static HRESULT WINAPI geom_Normal3f(void *p_, float x, float y, float z)
{ (void)p_; return x == 0.0f && y == 0.0f && z == 0.0f ? ERR(E_NORMAL) : S_OK; }
static HRESULT WINAPI geom_Normal3fv(void *p_, float *v) { return v ? geom_Normal3f(p_, v[0], v[1], v[2]) : E_POINTER; }
static HRESULT WINAPI geom_Tag(void *p_, DWORD t) { RG(p_)->tag = t; return S_OK; }      /* (for the polygons after it: which is which, to the reflections) */
static HRESULT WINAPI geom_SetOpeningFactorf(void *p_, float v) { RG(p_)->opening = v; RG(p_)->open_at = NULL; return S_OK; }
static HRESULT WINAPI geom_SetOpeningFactorfv(void *p_, float *v)      /* (the game's own float, read as it is at each Flush) */
{ if (!v) return E_POINTER; RG(p_)->open_at = v; return S_OK; }
static HRESULT WINAPI geom_NewMaterial(void *p_, void **out) { (void)p_; return out ? mat_new(NULL, out) : E_POINTER; }
static HRESULT WINAPI geom_BindMaterial(void *p_, void *m)     /* (its values as they are now, not the object; NULL is a fault in Aureal's) */
{
    a3d_root *r = RG(p_);
    if (!m) return E_POINTER;
    ENTER();
    a3d_el *e = el_add(r->recording ? &r->rec : &r->geo, EL_MATERIAL);
    if (!e) SE(ERR(E_MEMORY));
    e->mat[0] = M(m)->refl[0]; e->mat[1] = M(m)->refl_hf;
    e->mat[2] = M(m)->trans[0]; e->mat[3] = M(m)->trans_hf;
    if (!r->recording) memcpy(r->bound, e->mat, sizeof(r->bound));
    SE(S_OK);
}
static HRESULT WINAPI geom_NewList(void *p_, void **out)
{
    a3d_root *r = RG(p_);
    if (!out) return E_POINTER;
    a3d_list *l = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*l));
    *out = l;
    if (!l) return ERR(E_MEMORY);
    l->vtbl = &list_vtbl; l->ref = 1; l->root = r;
    ENTER();
    l->next = r->lists; r->lists = l;
    SE(S_OK);
}
static HRESULT WINAPI geom_BindListener(void *p_) { a3d_root *r = RG(p_); ENTER(); memcpy(r->lmat, TOP(r), 64); LEAVE(); return S_OK; }
static HRESULT WINAPI geom_BindSource(void *p_, void *q)
{ a3d_root *r = RG(p_); if (!q) return E_POINTER; ENTER(); memcpy(S(q)->mat, TOP(r), 64); LEAVE(); return S_OK; }
static HRESULT WINAPI geom_NewEnvironment(void *p_, void **out) { (void)p_; if (out) *out = NULL; return ERR(E_UNIMPL); }
static HRESULT WINAPI geom_BindEnvironment(void *p_, void *e) { (void)p_; (void)e; return ERR(E_UNIMPL); }

static const void *const root_vtbl[] = {
    (void *)root_QueryInterface, (void *)root_AddRef, (void *)root_Release, (void *)root_SetOutputMode,
    (void *)root_GetOutputMode, (void *)root_SetResourceManagerMode, (void *)root_GetResourceManagerMode,
    (void *)root_SetHFAbsorbFactor, (void *)root_GetHFAbsorbFactor, (void *)root_RegisterVersion,
    (void *)root_GetSoftwareCaps, (void *)root_GetHardwareCaps, (void *)root_Clear, (void *)root_Flush,
    (void *)root_Compat, (void *)root_Init, (void *)root_IsFeatureAvailable, (void *)root_NewSource,
    (void *)root_DuplicateSource, (void *)root_SetCooperativeLevel, (void *)root_GetCooperativeLevel,
    (void *)root_SetMaxReflectionDelayTime, (void *)root_GetMaxReflectionDelayTime, (void *)root_SetCoordinateSystem,
    (void *)root_GetCoordinateSystem, (void *)root_SetOutputGain, (void *)root_GetOutputGain,
    (void *)root_SetNumFallbackSources, (void *)root_GetNumFallbackSources, (void *)root_SetRMPriorityBias,
    (void *)root_GetRMPriorityBias, (void *)root_DisableViewer, (void *)root_SetUnitsPerMeter,
    (void *)root_GetUnitsPerMeter, (void *)root_SetDopplerScale, (void *)root_GetDopplerScale,
    (void *)root_SetDistanceModelScale, (void *)root_GetDistanceModelScale, (void *)root_SetEq, (void *)root_GetEq,
    (void *)root_Shutdown, (void *)root_RegisterApp,
};
static const void *const lst_vtbl[] = {
    (void *)lst_QueryInterface, (void *)lst_AddRef, (void *)lst_Release, (void *)lst_SetPosition3f,
    (void *)lst_GetPosition3f, (void *)lst_SetPosition3fv, (void *)lst_GetPosition3fv,
    (void *)lst_SetOrientationAngles3f, (void *)lst_GetOrientationAngles3f, (void *)lst_SetOrientationAngles3fv,
    (void *)lst_GetOrientationAngles3fv, (void *)lst_SetOrientation6f, (void *)lst_GetOrientation6f,
    (void *)lst_SetOrientation6fv, (void *)lst_GetOrientation6fv, (void *)lst_SetVelocity3f,
    (void *)lst_GetVelocity3f, (void *)lst_SetVelocity3fv, (void *)lst_GetVelocity3fv,
};
static const void *const geom_vtbl[] = {
    (void *)geom_QueryInterface, (void *)geom_AddRef, (void *)geom_Release, (void *)geom_Enable,
    (void *)geom_Disable, (void *)geom_IsEnabled, (void *)geom_SetOcclusionMode, (void *)geom_GetOcclusionMode,
    (void *)geom_SetReflectionMode, (void *)geom_GetReflectionMode, (void *)geom_SetReflectionGainScale,
    (void *)geom_GetReflectionGainScale, (void *)geom_SetReflectionDelayScale, (void *)geom_GetReflectionDelayScale,
    (void *)geom_PushMatrix, (void *)geom_PopMatrix, (void *)geom_LoadIdentity, (void *)geom_LoadMatrix,
    (void *)geom_GetMatrix, (void *)geom_MultMatrix, (void *)geom_Translate3f, (void *)geom_Translate3fv,
    (void *)geom_Rotate3f, (void *)geom_Rotate3fv, (void *)geom_Scale3f, (void *)geom_Scale3fv, (void *)geom_Begin,
    (void *)geom_End, (void *)geom_Vertex3f, (void *)geom_Vertex3fv, (void *)geom_Normal3f, (void *)geom_Normal3fv,
    (void *)geom_Tag, (void *)geom_SetOpeningFactorf, (void *)geom_SetOpeningFactorfv, (void *)geom_NewMaterial,
    (void *)geom_BindMaterial, (void *)geom_NewList, (void *)geom_BindListener, (void *)geom_BindSource,
    (void *)geom_NewEnvironment, (void *)geom_BindEnvironment, (void *)geom_SetRenderMode,
    (void *)geom_GetRenderMode, (void *)geom_SetPolygonBloatFactor, (void *)geom_GetPolygonBloatFactor,
    (void *)geom_SetReflectionUpdateInterval, (void *)geom_GetReflectionUpdateInterval,
    (void *)geom_SetOcclusionUpdateInterval, (void *)geom_GetOcclusionUpdateInterval,
};

BOOL rl_a3d_handles(REFCLSID clsid) { return g_cfg.a3d && clsid && IsEqualCLSID(clsid, &CLSID_A3dApi_); }

HRESULT rl_a3d_create(REFIID iid, void **out)
{
    char gb[64];
    if (!out) return E_POINTER;
    *out = NULL;
    a3d_root *r = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*r));
    if (!r) return E_OUTOFMEMORY;
    r->vtbl = &root_vtbl; r->vtbl_lst = &lst_vtbl; r->vtbl_geom = &geom_vtbl;
    r->ref = 1;
    InitOnceExecuteOnce(&s_once, init_lock, NULL, NULL);
    r->out_gain = r->units = r->doppler = r->dscale = r->eq = r->eq_curve = r->hf = r->gscale = r->dlscale = 1.0f;
    r->max_delay = 0.3f; r->bias = 0.5f; r->bloat = 1.0f; r->refl_every = 2; r->occl_every = 1; r->coop = 1;
    r->rmode = F_REFLECT | F_OCCLUDE;
    r->bound[0] = r->bound[1] = r->first[0] = r->first[1] = r->walked[0] = r->walked[1] = 1.0f;     /* (nothing goes through) */
    r->lfront[2] = -1.0f; r->lup[1] = 1.0f;
    memcpy(r->stack[0], s_id, 64); memcpy(r->lmat, s_id, 64);
    HRESULT hr = root_qi(r, iid, out);
    LOG_INFO("A3D: made for %s: %s", rl_guid_str(iid, gb), SUCCEEDED(hr) ? "A3D 2.0" : "refused");
    root_release(r);
    return hr;
}
