/* reAL - echoes (echo.h).
 *
 * A source keeps what it played (its ring), and each echo reads it further back.  An echo does not glide from one place
 * to the next: the two are crossfaded.  A3D's delays can be scaled as a game likes, and one that glides along with a
 * player who runs bends the pitch by as much.
 *
 * With an HRTF an echo goes to the nearest of 61 directions, at most 7.5 degrees off to the sides at ear level. */
#include "echo.h"
#include "spatial.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifdef __SSE2__
#include <emmintrin.h>
#endif

#define CHUNK 256

/* ---------------------------------------------------------------- directions */

static const struct { int8_t el; uint8_t n, first; } k_ring[6] = {
    { -60, 6, 0 }, { -30, 12, 6 }, { 0, 24, 18 }, { 30, 12, 42 }, { 60, 6, 54 }, { 90, 1, 60 } };

int rl_echo_dir(float az, float el)
{
    if (!rl_finite(az) || !rl_finite(el)) return k_ring[2].first;
    int r = (int)lrintf((el < -60.0f ? -60.0f : el > 90.0f ? 90.0f : el) / 30.0f) + 2;
    const int n = k_ring[r].n;
    int k = (int)lrintf(fmodf(az, 360.0f) * (float)n / 360.0f) % n;
    if (k < 0) k += n;
    return k_ring[r].first + k;
}
void rl_echo_dir_of(int k, float *az, float *el)
{
    int r = 5;
    while (r && k < k_ring[r].first) r--;
    *az = (float)(k - k_ring[r].first) * 360.0f / (float)k_ring[r].n;
    *el = (float)k_ring[r].el;
}

/* ---------------------------------------------------------------- the output */

void rl_echo_out_free(rl_echo_out *o)
{
    free(o->bus); free(o->hv);
    o->bus = NULL; o->hv = NULL; o->set = NULL;
    o->n = o->cap = o->tail = 0;
}
int rl_echo_out_init(rl_echo_out *o, const rl_hrtf_set *set, const rl_layout *lay, uint32_t rate)
{
    const uint32_t gen = o->gen + 1;
    rl_echo_out_free(o);
    o->gen = gen ? gen : 1;
    o->rate = rate;
    o->lay = *lay;
    if (set && set->dirs && lay->n == 2) {      /* (more speakers: panned, whatever the direct sound does) */
        o->hv = malloc(RL_ECHO_DIRS * sizeof(*o->hv));
        if (!o->hv) return 0;
        o->set = set;
        for (int k = 0; k < RL_ECHO_DIRS; k++) {
            float az, el;
            rl_hrtf_filter f;
            rl_echo_dir_of(k, &az, &el);
            rl_hrtf_lookup(set, az, el, &f);
            rl_hrtf_voice_reset(&o->hv[k]);
            rl_hrtf_voice_set(&o->hv[k], &f);
        }
    }
    o->n = o->set ? RL_ECHO_DIRS : lay->n < RL_MAXOUT ? lay->n : RL_MAXOUT;
    return 1;
}
int rl_echo_begin(rl_echo_out *o, uint32_t frames)
{
    if (!o->n) return 0;
    if (frames > o->cap) {
        free(o->bus);
        o->cap = 0;
        o->bus = malloc((size_t)o->n * frames * sizeof(float));
        if (!o->bus) return 0;
        o->cap = frames;
    }
    o->frames = frames;
    memset(o->used, 0, sizeof(o->used));
    return 1;
}
void rl_echo_end(rl_echo_out *o, float *mix)
{
    o->tail = o->tail > o->frames ? o->tail - o->frames : 0;
    for (uint32_t k = 0; k < o->n; k++) {
        const float *b = o->used[k] ? o->bus + (size_t)k * o->cap : NULL;
        if (o->set && b) o->tail = RL_HRTF_HIST;
        if (o->set) rl_hrtf_render(&o->hv[k], o->set, b, mix, o->frames);       /* (nothing at once when long silent) */
        else if (b) for (uint32_t i = 0; i < o->frames; i++) mix[i * o->lay.n + k] += b[i];
    }
}

/* ---------------------------------------------------------------- a source */

rl_echo *rl_echo_new(void) { return calloc(1, sizeof(rl_echo)); }
void rl_echo_free(rl_echo *e) { if (e) { free(e->ring); free(e); } }

void rl_echo_set(rl_echo *e, const rl_echo_to to[RL_ECHOES])
{
    e->busy = 0;
    for (int k = 0; k < RL_ECHOES; k++) {
        if (to[k].on) e->busy = 1;
        if (!to[k].on && !e->e[k].want.on) continue;
        e->e[k].want = to[k];
        e->e[k].dirty = 1;
    }
}

static uint32_t fade_len(const rl_echo_out *o) { return o->rate / 50 ? o->rate / 50 : 1; }

/* an echo as this output plays it; new: not one that goes on from before */
static void ray_make(rl_echo_ray *r, const rl_echo_to *t, const rl_echo_out *o, int new)
{
    memset(r, 0, sizeof(*r));
    r->a = 1.0f;
    if (new && t->hold > 0.0f) r->hold = (uint32_t)lrintf((t->hold < 1.0f ? t->hold : 1.0f) * (float)o->rate) + fade_len(o);
    if (!t->on || !(t->gain > 0.0f) || !rl_finite(t->az) || !rl_finite(t->el)) return;
    const float s = t->delay > 0.0f ? t->delay < RL_ECHO_MAX_S ? t->delay : RL_ECHO_MAX_S : 0.0f;
    r->delay = (uint32_t)lrintf(s * (float)o->rate);
    if (t->pole > 0.0f) r->a = 1.0f - powf(t->pole < 0.999f ? t->pole : 0.999f, 48000.0f / (float)o->rate);
    if (o->set) { r->n = 1; r->to[0] = (uint8_t)rl_echo_dir(t->az, t->el); r->w[0] = t->gain; return; }
    float pan[2];
    if (o->lay.n <= 2) {
        rl_spatial_echo_pan(t->az, t->el, pan);
        for (uint32_t c = 0; c < o->lay.n; c++) { r->to[r->n] = (uint8_t)c; r->w[r->n++] = t->gain * pan[c]; }
        return;
    }
    rl_spatial_stereo_pan(t->az, t->el, 0, pan);
    /* as a 3D buffer (route_speakers in buffer.c): the pair, panned, ahead and behind, the rest as it is */
    float g[12];
    const float az = t->az > 180.0f ? t->az - 360.0f : t->az;
    rl_speaker_gains3d(o->lay.mask, o->lay.n, az, t->el, t->dist, g);
    for (int bit = 0; bit < 12; bit++) {
        const int c = o->lay.idx[bit];
        const float w = t->gain * g[bit] * (bit == 0 || bit == 4 ? pan[0] : bit == 1 || bit == 5 ? pan[1] : 1.0f);
        if (c < 0 || c >= RL_MAXOUT || w == 0.0f || r->n == RL_MAXOUT) continue;
        r->to[r->n] = (uint8_t)c; r->w[r->n++] = w;
    }
}
static int same(const rl_echo_ray *a, const rl_echo_ray *b)
{ return a->delay == b->delay && a->n == b->n && a->a == b->a && !memcmp(a->to, b->to, a->n) && !memcmp(a->w, b->w, a->n * sizeof(float)); }

static uint32_t longest(const rl_echo *e)
{
    uint32_t d = 0;
    for (int k = 0; k < RL_ECHOES; k++) {
        if (e->e[k].on && e->e[k].cur.delay > d) d = e->e[k].cur.delay;
        if (e->e[k].fade && e->e[k].nxt.delay > d) d = e->e[k].nxt.delay;
        if (e->e[k].want.on && e->e[k].want.delay > 0.0f) {
            const float s = e->e[k].want.delay < RL_ECHO_MAX_S ? e->e[k].want.delay : RL_ECHO_MAX_S;
            const uint32_t w = (uint32_t)lrintf(s * (float)e->rate);
            if (w > d) d = w;
        }
    }
    return d;
}

int rl_echo_ringing(const rl_echo *e)
{
    if (!e->ring) return e->busy && !e->left;   /* (about to: nothing was mixed yet) */
    for (int k = 0; k < RL_ECHOES; k++)
        if (e->e[k].on || e->e[k].fade || (e->e[k].dirty && e->e[k].want.on)) return e->silent < longest(e) + e->rate / 20;      /* (and the low-passes' end) */
    return 0;
}

int rl_echo_feed(rl_echo *e, const rl_echo_out *o, const float *in)
{
    const uint32_t n = o->frames;
    e->fed = 1;
    if (e->gen != o->gen) {                     /* another output: from silence, the echoes as they are wanted now */
        if (e->ring && e->rate != o->rate) memset(e->ring, 0, e->size * sizeof(float));
        const uint32_t was = e->rate ? e->rate : 1;
        e->gen = o->gen; e->rate = o->rate;
        for (int k = 0; k < RL_ECHOES; k++) {
            e->e[k].fade = 0;
            e->e[k].dirty = 0;
            e->e[k].on = e->e[k].want.on;
            const uint32_t held = e->rate && e->e[k].id == e->e[k].want.id ? (uint32_t)((uint64_t)e->e[k].cur.hold * o->rate / was) : 0;
            ray_make(&e->e[k].cur, &e->e[k].want, o, e->e[k].id != e->e[k].want.id);
            if (held) e->e[k].cur.hold = held;
            e->e[k].id = e->e[k].want.id;
        }
    }
    if (in) {                                   /* (a sound may be silent for long) */
        uint32_t k = n;
        while (k && in[k - 1] == 0.0f) k--;
        if (k) e->silent = n - k; else in = NULL;
    }
    const uint32_t need = longest(e) + n + 1;
    if (!in) {
        const uint32_t was = e->silent;
        e->silent = was > 0x7fffffffu - n ? 0x7fffffffu : was + n;
        if (was >= need + e->rate / 20) {       /* nothing left to hear: a longer delay must not find older sound */
            if (e->ring && was < 0x40000000u) { memset(e->ring, 0, e->size * sizeof(float)); e->silent = 0x40000000u; }
            for (int k = 0; k < RL_ECHOES; k++) e->e[k].cur.z = e->e[k].cur.z2 = e->e[k].nxt.z = e->e[k].nxt.z2 = 0.0f;
        }
    }
    if (e->size < need) {
        uint32_t size = e->size ? e->size : 4096;
        while (size < need) size *= 2;
        float *ring = calloc(size, sizeof(float));
        if (!ring) return 0;
        for (uint32_t k = 1; k <= e->size; k++) ring[(e->w - k) & (size - 1)] = e->ring[(e->w - k) & (e->size - 1)];
        free(e->ring);
        e->ring = ring; e->size = size;
    }
    const uint32_t at = e->w & (e->size - 1), a = e->size - at < n ? e->size - at : n;
    if (in) { memcpy(e->ring + at, in, a * sizeof(float)); memcpy(e->ring, in + a, (n - a) * sizeof(float)); }
    else { memset(e->ring + at, 0, a * sizeof(float)); memset(e->ring, 0, (n - a) * sizeof(float)); }
    e->w += n;
    return 1;
}

/* n frames of what an echo repeats, from frame `from` of this period */
static void ray_read(const rl_echo *e, const rl_echo_ray *r, const rl_echo_out *o, uint32_t from, uint32_t n, float *x)
{
    const uint32_t at = (e->w - o->frames + from - r->delay) & (e->size - 1), k = e->size - at < n ? e->size - at : n;
    memcpy(x, e->ring + at, k * sizeof(float));
    memcpy(x + k, e->ring, (n - k) * sizeof(float));
}
/* its low-pass */
static void ray_damp(rl_echo_ray *r, uint32_t n, float *x)
{
    float z = r->z, w = r->z2;
    for (uint32_t i = 0; i < n; i++) { z += r->a * (x[i] - z); w += r->a * (z - w); x[i] = w; }
    r->z = z; r->z2 = w;
}
int rl_echo_one_by_one;
#ifdef __SSE2__
/* two to four at once, the same to the bit: each sample waits for the one before it, so one alone takes as long as four */
static void ray_damp4(rl_echo_ray *const *r, float *const *x, uint32_t m, uint32_t n)
{
    const uint32_t c = m > 2 ? 2 : 0, d = m > 3 ? 3 : 0;        /* (a place left over does the first one's work again) */
    float *x0 = x[0], *x1 = x[1], *x2 = x[c], *x3 = x[d], ez[4], ew[4];
    __m128 z = _mm_setr_ps(r[0]->z, r[1]->z, r[c]->z, r[d]->z), w = _mm_setr_ps(r[0]->z2, r[1]->z2, r[c]->z2, r[d]->z2);
    const __m128 a = _mm_setr_ps(r[0]->a, r[1]->a, r[c]->a, r[d]->a);
    uint32_t i = 0;
    for (; i + 4 <= n; i += 4) {
        __m128 v0 = _mm_loadu_ps(x0 + i), v1 = _mm_loadu_ps(x1 + i), v2 = _mm_loadu_ps(x2 + i), v3 = _mm_loadu_ps(x3 + i);
        _MM_TRANSPOSE4_PS(v0, v1, v2, v3);
        z = _mm_add_ps(z, _mm_mul_ps(a, _mm_sub_ps(v0, z))); v0 = w = _mm_add_ps(w, _mm_mul_ps(a, _mm_sub_ps(z, w)));
        z = _mm_add_ps(z, _mm_mul_ps(a, _mm_sub_ps(v1, z))); v1 = w = _mm_add_ps(w, _mm_mul_ps(a, _mm_sub_ps(z, w)));
        z = _mm_add_ps(z, _mm_mul_ps(a, _mm_sub_ps(v2, z))); v2 = w = _mm_add_ps(w, _mm_mul_ps(a, _mm_sub_ps(z, w)));
        z = _mm_add_ps(z, _mm_mul_ps(a, _mm_sub_ps(v3, z))); v3 = w = _mm_add_ps(w, _mm_mul_ps(a, _mm_sub_ps(z, w)));
        _MM_TRANSPOSE4_PS(v0, v1, v2, v3);
        _mm_storeu_ps(x0 + i, v0); _mm_storeu_ps(x1 + i, v1); _mm_storeu_ps(x2 + i, v2); _mm_storeu_ps(x3 + i, v3);
    }
    _mm_storeu_ps(ez, z); _mm_storeu_ps(ew, w);
    for (uint32_t k = 0; k < m; k++) { r[k]->z = ez[k]; r[k]->z2 = ew[k]; ray_damp(r[k], n - i, x[k] + i); }
}
#endif
/* its silence while it is new */
static void ray_hold(rl_echo_ray *r, const rl_echo_out *o, uint32_t n, float *x)
{
    const uint32_t len = fade_len(o), hold = r->hold;
    r->hold = hold > n ? hold - n : 0;
    if (hold) for (uint32_t i = 0; i < n; i++) x[i] *= hold > i + len ? 0.0f : hold > i ? 1.0f - (float)(hold - i) / (float)len : 1.0f;
}
/* onto its buses */
static void ray_add(const rl_echo_ray *r, rl_echo_out *o, uint32_t from, uint32_t n, const float *x)
{
    for (uint32_t j = 0; j < r->n; j++) {
        float *b = o->bus + (size_t)r->to[j] * o->cap;
        if (!o->used[r->to[j]]) { o->used[r->to[j]] = 1; memset(b, 0, o->frames * sizeof(float)); }
        b += from;
        uint32_t i = 0;
#ifdef __SSE2__
        const __m128 w = _mm_set1_ps(r->w[j]);
        for (; i + 4 <= n; i += 4) _mm_storeu_ps(b + i, _mm_add_ps(_mm_loadu_ps(b + i), _mm_mul_ps(_mm_loadu_ps(x + i), w)));
#endif
        for (; i < n; i++) b[i] += x[i] * r->w[j];
    }
}
/* n frames of an echo that changes in this period, its level going from g by d a frame (or whole: 1, 0) */
static void ray_fade(const rl_echo *e, rl_echo_ray *r, rl_echo_out *o, uint32_t from, uint32_t n, float g, float d)
{
    if (!r->n) return;
    float x[CHUNK];
    ray_read(e, r, o, from, n, x);
    if (r->a < 1.0f) ray_damp(r, n, x);
    ray_hold(r, o, n, x);
    if (d != 0.0f) for (uint32_t i = 0; i < n; i++) x[i] *= g + d * (float)i;
    ray_add(r, o, from, n, x);
}
/* the whole period of up to four echoes that stay as they are */
static void rays_run(const rl_echo *e, rl_echo_ray *const *r, uint32_t m, rl_echo_out *o)
{
    float x[4][CHUNK], *dx[4];
    rl_echo_ray *dr[4];
    uint32_t dm = 0;
    for (uint32_t k = 0; k < m; k++) if (r[k]->a < 1.0f) { dr[dm] = r[k]; dx[dm++] = x[k]; }
    for (uint32_t at = 0, n; at < o->frames; at += n) {
        n = o->frames - at < CHUNK ? o->frames - at : CHUNK;
        for (uint32_t k = 0; k < m; k++) ray_read(e, r[k], o, at, n, x[k]);
#ifdef __SSE2__
        if (dm > 1 && !rl_echo_one_by_one) ray_damp4(dr, dx, dm, n);
        else
#endif
        for (uint32_t k = 0; k < dm; k++) ray_damp(dr[k], n, dx[k]);
        for (uint32_t k = 0; k < m; k++) { ray_hold(r[k], o, n, x[k]); ray_add(r[k], o, at, n, x[k]); }     /* (in their order) */
    }
}

void rl_echo_run(rl_echo *e, rl_echo_out *o)
{
    if (!e->ring) return;
    const uint32_t len = fade_len(o);
    const int silent = !rl_echo_ringing(e);
    rl_echo_ray *still[4];
    uint32_t m = 0;
    for (int k = 0; k < RL_ECHOES; k++) {
        if (!e->e[k].on && !e->e[k].dirty && !e->e[k].fade) continue;
        if (!silent && !e->e[k].dirty && !e->e[k].fade) {
            if (e->e[k].cur.n) still[m++] = &e->e[k].cur;
            if (m == 4) { rays_run(e, still, m, o); m = 0; }
            continue;
        }
        if (m) { rays_run(e, still, m, o); m = 0; }     /* (those before it first: a sum depends on its order) */
        rl_echo_ray *cur = &e->e[k].cur, *nxt = &e->e[k].nxt;
        for (uint32_t done = 0; done < o->frames; ) {
            if (e->e[k].dirty && !e->e[k].fade) {       /* (one still changing gets there first) */
                e->e[k].dirty = 0;
                const int new = !e->e[k].on || !e->e[k].want.on || e->e[k].id != e->e[k].want.id;
                ray_make(nxt, &e->e[k].want, o, new);
                if (!e->e[k].on) memset(cur, 0, sizeof(*cur));
                if (!new) { nxt->z = cur->z; nxt->z2 = cur->z2; nxt->hold = cur->hold; }
                e->e[k].id = e->e[k].want.id;
                if (silent) { *cur = *nxt; e->e[k].on = e->e[k].want.on; }      /* (nothing heard of it: at once) */
                else if (e->e[k].on && same(cur, nxt)) e->e[k].on = e->e[k].want.on;
                else { e->e[k].fade = len; e->e[k].on = 1; }
            }
            if (silent && !e->e[k].fade) {              /* (one held back is so by the clock, sound or not) */
                cur->hold = cur->hold > o->frames - done ? cur->hold - (o->frames - done) : 0;
                break;
            }
            uint32_t n = o->frames - done < CHUNK ? o->frames - done : CHUNK;
            if (e->e[k].fade) {
                if (n > e->e[k].fade) n = e->e[k].fade;
                const float d = 1.0f / (float)len, t = 1.0f - (float)e->e[k].fade * d;
                ray_fade(e, cur, o, done, n, 1.0f - t, -d);
                ray_fade(e, nxt, o, done, n, t, d);
                if (!(e->e[k].fade -= n)) { *cur = *nxt; if (!cur->n && !e->e[k].want.on) e->e[k].on = 0; }
            } else ray_fade(e, cur, o, done, n, 1.0f, 0.0f);
            done += n;
        }
    }
    if (m) rays_run(e, still, m, o);
}
