/* reAL: what A3D 2.0 (a3d.c) works out once a frame, in Flush, for each source, by the re-a3d-api reconstruction's
 * rules:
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
 *              (15 times a second at most; echo.c plays them) */
#define COBJMACROS
#include <math.h>
#include <string.h>
#include "real.h"
#include "a3d_int.h"

typedef struct { float pos[3], vel[3], front[3], up[3], right[3]; } a3d_ears;

/* ---------------------------------------------------------------- occlusion */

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
/* The low-pass for high frequencies less by `alpha`: Aureal's cards have one pole, twice, at this place (measured with
 * Aureal's driver, 3.2 and 2.25: 28 distances and Eqs, to 0.002; tools/a3d-kit).  Up to 3.3.1 it was alpha itself, once:
 * at 32 away 4 kHz came 14 dB too loud.  An echo is damped the same way within what the emulated card can tell.
 * alpha is 0 to 0.99; from about 0.985 on the card's own numbers have nothing left and the sound is gone: with the fixes
 * it stays, very dull */
static float pole(float alpha) { return alpha * (2.2741f + alpha * (-2.0736f + alpha * 0.7995f)); }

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
void a3d_echoes_off(a3d_source *s)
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
        const float alpha = 1.0f - m->hf < 0.99f ? 1.0f - m->hf : 0.99f;
        t->pole = pole(alpha);
        t->on = 1;
        LOG_TRACE("A3D: reflection %d%s: tag %lu, %.2f away at %.1f %.1f, %.2f ms late, gain %.4f, damping %.4f", j, new[j] ? " new" : "",
                  (unsigned long)m->tag, m->d, t->az, t->el, t->delay * 1000.0f, t->gain, alpha);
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

/* what was worked out, to the source's buffer.  at: where it is from the head, as DirectSound's head-relative (x right,
 * y up, z ahead).  The listener is left alone: the device has one, for the game's own DirectSound3D sounds, and another
 * A3D object may have its head elsewhere */
static void source_give(a3d_root *r, a3d_source *s, const float *at, BOOL flat, float gain, float alpha, float dop, BOOL set_echoes)
{
    float level = gain;
    LONG pan = 0;
    if (s->render & RM_NATIVE) {                                /* two channels straight through: a level for each */
        const float l = s->pan[0], r2 = s->pan[1], top = l > r2 ? l : r2;
        level *= top;
        if (l != r2) pan = l <= 0.0001f * top ? 10000 : r2 <= 0.0001f * top ? -10000 : (LONG)lrintf(2000.0f * log10f(r2 / l));
    }
    const LONG vol = !(level > 0.00001f) ? DSBVOLUME_MIN : level >= 1.0f ? 0 : (LONG)lrintf(2000.0f * log10f(level));
    const float hz = (float)s->fmt.nSamplesPerSec * s->pitch * dop;
    const DWORD rate = !(hz >= 100.0f) ? 100 : hz > 200000.0f ? 200000 : (DWORD)lrintf(hz);
    if (vol != s->set_vol) { IDirectSoundBuffer_SetVolume(s->buf, vol); s->set_vol = vol; }
    if (pan != s->set_pan) { IDirectSoundBuffer_SetPan(s->buf, pan); s->set_pan = pan; }
    if (rate != s->set_rate) { IDirectSoundBuffer_SetFrequency(s->buf, rate); s->set_rate = rate; }
    if (s->b3d) {
        IDirectSound3DBuffer_SetMode(s->b3d, flat ? DS3DMODE_DISABLE : DS3DMODE_HEADRELATIVE, DS3D_DEFERRED);
        IDirectSound3DBuffer_SetPosition(s->b3d, at[0], at[1], at[2], DS3D_DEFERRED);
    }
    rl_buffer *b = rl_buffer_from_iface(s->buf);
    if (!b) return;
    rl_device *dev = rl_buffer_lock(b);
    b->a3d_pole = pole(alpha);
    if (b->a3d_pole > 0.992f && !g_cfg.fixes) b->a3d_pole = 1.0f;
    b->a3d_metre = 1.0f / r->units;
    /* (a sound played again once over: what still sounds of the last time goes on by itself) */
    if (s->play == P_PENDING && !b->voice.playing && g_cfg.fixes) rl_device_echo_drop(dev, b);
    if (set_echoes || s->play == P_PENDING) rl_device_echo_set(dev, b, s->echo);
    b->src3d = b->src3d_pending;            /* (its own only: a commit would take what the game has deferred, too) */
    b->src3d_dirty = FALSE;
    rl_buffer_update_gains(b);
    LeaveCriticalSection(&dev->lock);
}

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
        if (!(r->enabled & F_REFLECT) || !(s->render & RM_REFLECT)) { set_echoes = s->echoes != 0; a3d_echoes_off(s); }
        else if (on && ((due && pass % r->refl_every == 0) || (s->play == P_PENDING && g_cfg.fixes))) { reflect(r, s, l, way, d); set_echoes = TRUE; }
    } else if (s->echoes) { a3d_echoes_off(s); set_echoes = TRUE; }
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
            if (!(dop > 0.0f && dop < BIG)) dop = 1.0f;         /* (a velocity over a time of 0: no shift, not 100 Hz) */
        }
    }
    /* inside the head: both ears alike, wherever it is.  (Aureal's leaves the root's Eq out there: a sound of the
     * listener's own stays clear under water, where the rest is dull) */
    const BOOL inside = d < 0.071f && !(s->render & RM_NATIVE);
    if (inside) deq = 1.0f;
    float alpha = 1.0f - s->eq_curve * (inside && !g_cfg.fixes ? 1.0f : r->eq_curve) * deq * occ[1];
    alpha = alpha > 0.0f ? alpha < 0.99f ? alpha : 0.99f : 0.0f;    /* (NaN: 0) */
    const float gain = s->gain * dist * cone * occ[0] * r->out_gain;
    s->alpha = alpha;
    s->audibility = gain * 0.5f + (1.0f - alpha) * 0.5f;

    float at[3] = { 0.0f, 0.0f, 0.0f };
    if (rel && !inside) set3(at, to[0], to[1], to[2] * zs);
    else if (!inside) set3(at, dot(to, l->right), dot(to, l->up), dot(to, l->front));
    source_give(r, s, at, flat, gain, alpha, dop, set_echoes);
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

static BOOL is_unit(const float *v) { const float n = dot(v, v); return n > 0.5f && n < 2.0f; }

void a3d_frame(a3d_root *r)
{
    const unsigned cw = rl_fpu_enter();
    a3d_ears l;
    const float *pos = l.pos;
    float *f = l.front, *u = l.up;
    xform(r->lmat, r->lpos, 1.0f, l.pos);
    xform(r->lmat, r->lvel, 0.0f, l.vel);
    xform(r->lmat, r->lfront, 0.0f, f);
    xform(r->lmat, r->lup, 0.0f, u);
    unit(f); unit(u);
    if (!is_unit(f) || !is_unit(u)) {                           /* (none, or not finite: the last one) */
        memcpy(f, r->head[0], sizeof(l.front)); memcpy(u, r->head[1], sizeof(l.up));
        if (!is_unit(f)) { set3(f, 0.0f, 0.0f, r->cs_hand ? 1.0f : -1.0f); set3(u, 0.0f, 1.0f, 0.0f); }
    }
    memcpy(r->head[0], f, sizeof(l.front)); memcpy(r->head[1], u, sizeof(l.up));
    if (r->cs_hand) cross(u, f, l.right); else cross(f, u, l.right);
    unit(l.right);
    if (!is_unit(l.right)) set3(l.right, 1.0f, 0.0f, 0.0f);     /* (looking along its own up) */
    const LONGLONG t = now_us();
    const float dt = (float)(t - r->t_flush) * 0.000001f;
    if (dt >= 0.0f && dt <= 5.0f) r->dt = dt;                   /* (after a pause: as the frame before) */
    r->t_flush = t;
    const BOOL due = t - r->t_trace >= 33000;
    if (due) r->t_trace = t;
    int n = 0, on = 0;
    for (a3d_source *s = r->sources; s; s = s->next) {
        source_update(r, s, &l, due);
        n++;
        if (s->play) on++;
    }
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
