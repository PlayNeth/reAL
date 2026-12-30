/* reAL - an HRTF set from a SOFA file (AES69: SimpleFreeFieldHRIR and the like), hrtf=path.sofa.
 *
 * libmysofa's reader (src/sofa, BSD licence) reads the file; this turns its impulse responses into a set as
 * reAL_hrtf.bin holds one, the way tools/hrtf_build.py and tools/hrtf_sadie.py make theirs:
 * - one distance: the one most directions were measured at (a set measured at several; the farthest of a tie);
 * - each ear's response becomes a whole-sample delay and 64 taps (at 48 kHz; as long a time at the file's rate) of
 *   minimum phase with the same levels, the last eighth faded out.  The louder ear's delay is where those fit the
 *   response best below 1.5 kHz, the other's such that the time between the ears there stays the measured one; both
 *   count from the earliest of the set, with Data.Delay added.  (64 taps cut out of the response from its
 *   onset on lose the bass where part of it comes before the onset, as in SADIE's: 7 dB at 100 Hz);
 * - one level for the whole set, the horizontal ring's mean energy at the built-in set's (0.82);
 * - rings of directions: a set measured in rings of elevation (most are) keeps its rings and its azimuths, up to 144 a
 *   ring (2.5 degrees), laid out evenly (between two measured azimuths, the responses are mixed); any other layout
 *   (CIPIC's interaural grid) is sampled onto rings 10 degrees apart from its three nearest measured directions.
 * Then it loads as a reAL_hrtf.bin would (rl_hrtf_load: resampled to the output's rate). */
#include "hrtf.h"
#include "dsp_util.h"
#include "sofa/hrtf/mysofa.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TARGET_E0 0.82
#define MAX_M 100000                /* (more directions than any real set: a damaged file) */

char *mysofa_getAttribute(struct MYSOFA_ATTRIBUTE *attr, char *name);

typedef struct { float az, el; int ok; } pos;     /* az clockwise from the front, as reAL counts it */
typedef struct { float d[2]; float *c[2]; float upside; } resp;

static float angle(const pos *a, const pos *b)
{
    const double r = M_PI / 180.0;
    double x = sin(a->el * r) * sin(b->el * r) + cos(a->el * r) * cos(b->el * r) * cos((a->az - b->az) * r);
    return (float)(acos(x > 1 ? 1 : x < -1 ? -1 : x) / r);
}
static void unit(const pos *a, float v[3])
{
    const double r = M_PI / 180.0;
    v[0] = (float)(cos(a->el * r) * cos(a->az * r));
    v[1] = (float)(cos(a->el * r) * sin(a->az * r));
    v[2] = (float)sin(a->el * r);
}
typedef struct { float az; int ix; } azix;
static int cmp_azix(const void *a, const void *b)
{
    const azix *x = a, *y = b;
    return x->az < y->az ? -1 : x->az > y->az ? 1 : x->ix - y->ix;
}
static int cmp_float(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y;
}
/* a direction of the output set: the weighted mix of measured responses */
typedef struct { int n; int idx[3]; float w[3]; } mix;

/* ---- the responses as minimum phase ---- */
#define AZ_MAX 144

typedef struct {
    uint32_t n;                 /* a power of two */
    uint32_t low;               /* bins below 1.5 kHz */
    double *w, *re, *im;        /* each stage's cos and -sin, one stage after another (n - 1 of each); the work arrays (4 n of each) */
} fft;

static int fft_init(fft *f, uint32_t rate)
{
    f->n = 1024;
    while (f->n < 1024.0 * rate / 48000.0 && f->n < 8192) f->n *= 2;
    f->low = (uint32_t)(1500.0 * f->n / rate);
    f->w = malloc(f->n * 10 * sizeof(double));
    if (!f->w) return 0;
    f->re = f->w + 2 * f->n; f->im = f->re + 4 * f->n;
    for (uint32_t half = 1; half < f->n; half *= 2)
        for (uint32_t k = 0; k < half; k++) {
            f->w[half - 1 + k] = cos(M_PI * k / half);
            f->w[f->n + half - 1 + k] = -sin(M_PI * k / half);
        }
    return 1;
}

/* in place, forwards; with re and im exchanged, backwards (times n) */
static void fft_run(const fft *f, double *re, double *im)
{
    const uint32_t n = f->n;
    for (uint32_t i = 1, j = 0; i < n; i++) {
        uint32_t b = n >> 1;
        for (; j & b; b >>= 1) j ^= b;
        j |= b;
        if (i < j) {
            double t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (uint32_t half = 1; half < n; half *= 2) {
        const double *restrict c = f->w + half - 1, *restrict s = f->w + n + half - 1;
        for (uint32_t i = 0; i < n; i += 2 * half) {
            double *restrict r0 = re + i, *restrict i0 = im + i, *restrict r1 = r0 + half, *restrict i1 = i0 + half;
            for (uint32_t k = 0; k < half; k++) {
                const double a = r1[k] * c[k] - i1[k] * s[k], b = r1[k] * s[k] + i1[k] * c[k];
                r1[k] = r0[k] - a; i1[k] = i0[k] - b;
                r0[k] += a; i0[k] += b;
            }
        }
    }
}

/* where x[] (n of them, going round) is largest from lag lo to hi (sign -1: lowest), to a fraction by a parabola through
 * the top, and what it is there */
static double peak_lag(const double *x, uint32_t n, int lo, int hi, double sign, double *top)
{
    int b = lo;
    for (int k = lo; k <= hi; k++) if (sign * x[(uint32_t)k & (n - 1)] > sign * x[(uint32_t)b & (n - 1)]) b = k;
    const double a = sign * x[(uint32_t)(b - 1) & (n - 1)], m = sign * x[(uint32_t)b & (n - 1)],
                 c = sign * x[(uint32_t)(b + 1) & (n - 1)];
    if (top) *top = m;
    const double q = a - 2.0 * m + c, d = q < 0.0 ? 0.5 * (a - c) / q : 0.0;
    return b + (d > 0.5 ? 0.5 : d < -0.5 ? -0.5 : d);
}

/* the natural logarithm of a positive, finite, normal number, to 1e-7 (msvcrt's, on the x87, took most of the time) */
static double ln(double x)
{
    uint64_t u;
    memcpy(&u, &x, 8);
    int e = (int)(u >> 52) - 1023;
    u = (u & 0xfffffffffffffULL) | 0x3ff0000000000000ULL;
    double m;
    memcpy(&m, &u, 8);
    if (m > M_SQRT2) { m *= 0.5; e++; }
    const double s = (m - 1.0) / (m + 1.0), q = s * s;
    return e * M_LN2 + 2.0 * s * (1.0 + q * (1.0 / 3 + q * (1.0 / 5 + q * (1.0 / 7 + q * (1.0 / 9)))));
}

/* two ears' responses (n samples each, no more than f->n / 2) to `taps` of minimum phase with the same levels, and where
 * those belong in the responses.  Both ears go through one transform as a complex signal's two halves: of a spectrum
 * Z = A + iB of two real signals, A = (Z(k) + Z*(-k)) / 2 and B = (Z(k) - Z*(-k)) / 2i.
 * Minimum phase begins upwards; responses recorded the other way up fit it upside down.  One direction can't say which
 * they are (the lobes are near as high): *upside is how much later both ears are if so, and the return value is a vote,
 * from -1 (upside down) to 1. */
static double min_phase(const fft *f, const float *l, const float *r, uint32_t n, float *out[2], uint32_t taps, int loud,
                        int maxlag, double at[2], double *upside)
{
    const uint32_t N = f->n, half = N / 2, fade = taps / 8;
    double *zr = f->re, *zi = f->im;            /* the responses' spectrum */
    double *cr = zr + N, *ci = zi + N;          /* the logarithms of their levels, then the cepstra; the taps' spectrum */
    double *xr = cr + N, *xi = ci + N;          /* the louder ear's response against its taps */
    double *yr = xr + N, *yi = xi + N;          /* one ear against the other: measured, and in the taps */
    double top[2] = { 0.0, 0.0 };
    for (uint32_t k = 0; k < N; k++) { zr[k] = k < n ? l[k] : 0.0; zi[k] = k < n ? r[k] : 0.0; }
    fft_run(f, zr, zi);
    for (uint32_t k = 0; k <= half; k++) {
        const uint32_t m = (N - k) & (N - 1);
        const double ar = 0.5 * (zr[k] + zr[m]), ai = 0.5 * (zi[k] - zi[m]);
        const double br = 0.5 * (zi[k] + zi[m]), bi = 0.5 * (zr[m] - zr[k]);
        cr[k] = ar * ar + ai * ai; ci[k] = br * br + bi * bi;
        if (cr[k] > top[0]) top[0] = cr[k];
        if (ci[k] > top[1]) top[1] = ci[k];
    }
    for (int ch = 0; ch < 2; ch++) if (!(top[ch] * 1e-8 > 1e-300)) top[ch] = 1e-292;
    for (uint32_t k = 0; k <= half; k++) {      /* (nothing deeper than 80 dB below the top: a zero has no logarithm) */
        const double a = cr[k] > top[0] * 1e-8 ? cr[k] : top[0] * 1e-8, b = ci[k] > top[1] * 1e-8 ? ci[k] : top[1] * 1e-8;
        cr[k] = cr[(N - k) & (N - 1)] = 0.5 * ln(a);
        ci[k] = ci[(N - k) & (N - 1)] = 0.5 * ln(b);
    }
    fft_run(f, cr, ci);                         /* (even and real: backwards is the same) */
    /* the response whose logarithm is that cepstrum folded to its causal half c: h(0) = e^c(0), and
     * h(k) = sum over j = 1 .. k of j / k c(j) h(k - j) */
    for (int ch = 0; ch < 2; ch++) {
        const double *c = ch ? ci : cr;
        double h[RL_HRTF_MAX_TAPS], jc[RL_HRTF_MAX_TAPS];
        h[0] = exp(c[0] / N);
        for (uint32_t k = 1; k < taps; k++) {
            jc[k] = 2.0 * k * c[k] / N;
            double sum = 0.0;
            for (uint32_t j = 1; j <= k; j++) sum += jc[j] * h[k - j];
            h[k] = sum / k;
        }
        for (uint32_t k = 0; k < taps; k++)
            out[ch][k] = (float)(k < taps - fade ? h[k] : h[k] * (0.5 + 0.5 * cos(M_PI * (k - (taps - fade) + 1) / fade)));
    }
    for (uint32_t k = 0; k < N; k++) {
        cr[k] = k < taps ? out[0][k] : 0.0; ci[k] = k < taps ? out[1][k] : 0.0;
        xr[k] = xi[k] = yr[k] = yi[k] = 0.0;
    }
    fft_run(f, cr, ci);
    for (uint32_t k = 1; k < f->low; k++) {     /* the correlations, of what is low */
        const uint32_t m = N - k;
        const double sr = 0.5 * (zr[k] + zr[m]), si = 0.5 * (zi[k] - zi[m]);        /* the left response, the right */
        const double tr = 0.5 * (zi[k] + zi[m]), ti = 0.5 * (zr[m] - zr[k]);
        const double ar = 0.5 * (cr[k] + cr[m]), ai = 0.5 * (ci[k] - ci[m]);        /* the left taps, the right */
        const double br = 0.5 * (ci[k] + ci[m]), bi = 0.5 * (cr[m] - cr[k]);
        xr[k] = loud ? tr * br + ti * bi : sr * ar + si * ai;
        xi[k] = loud ? ti * br - tr * bi : si * ar - sr * ai;
        xr[m] = xr[k]; xi[m] = -xi[k];
        const double ur = sr * tr + si * ti, ui = si * tr - sr * ti, vr = ar * br + ai * bi, vi = ai * br - ar * bi;
        yr[k] = ur - vi; yi[k] = ui + vr;
        yr[m] = ur + vi; yi[m] = vr - ui;
    }
    fft_run(f, xi, xr);                         /* (exchanged: backwards) */
    fft_run(f, yi, yr);
    /* (the left ear is later than the right by this much: as measured, less what the taps do already) */
    const double later = peak_lag(yr, N, -maxlag, maxlag, 1.0, NULL) - peak_lag(yi, N, -maxlag, maxlag, 1.0, NULL);
    double up, down;
    at[loud] = peak_lag(xr, N, 0, (int)n - 1, 1.0, &up);
    at[!loud] = at[loud] + (loud ? later : -later);
    *upside = peak_lag(xr, N, 0, (int)n - 1, -1.0, &down) - at[loud];
    return up + down > 0.0 ? (up - down) / (up + down) : 0.0;
}

/* ---- the file, step by step ---- */

typedef struct {
    struct MYSOFA_HRTF *h;
    uint32_t M, N, rate;            /* directions measured, samples of a response (two ears), their rate */
    const float *delays;            /* Data.Delay (ndelay of them: per ear, or per direction and ear), or NULL */
    uint32_t ndelay;
    pos *p;                         /* the measured directions (ok: used) */
    uint32_t nok;
    uint32_t nrings, ndirs;         /* the output's rings: elevation and directions of each, and the mix for each direction */
    float *ring_el;
    uint32_t *ring_n;
    mix *grid;
    uint32_t taps;
    resp *rs;                       /* the measured responses as delay and taps (in coefs) */
    float *coefs;
    char *why;
    int whylen;
} loader;

static int fail(const loader *L, const char *msg) { if (L->why && L->whylen) snprintf(L->why, L->whylen, "%s", msg); return 0; }
static int no_memory(const loader *L) { return fail(L, "out of memory"); }

/* (elevations and azimuths are told apart to half a degree) */
static float half_deg(float a) { return roundf(a * 2.0f) / 2.0f; }

static int read_header(loader *L)
{
    const struct MYSOFA_HRTF *h = L->h;
    const char *dt = mysofa_getAttribute(h->attributes, "DataType");
    const uint32_t M = L->M = h->M, N = L->N = h->N;
    if (dt && strcmp(dt, "FIR")) return fail(L, "not impulse responses (DataType is not FIR)");
    if (h->R != 2) return fail(L, "not two ears (R is not 2)");
    if (!M || M > MAX_M || !N || N > 1u << 20 || !h->DataIR.values || h->DataIR.elements != (uint64_t)M * 2 * N ||
        !h->SourcePosition.values || h->SourcePosition.elements != M * 3 || !h->DataSamplingRate.values ||
        h->DataSamplingRate.elements < 1) return fail(L, "its arrays are not the sizes it declares");
    const float frate = h->DataSamplingRate.values[0];
    if (!rl_isfinite_f(frate) || frate < 8000.0f || frate > 384000.0f) return fail(L, "its sampling rate is out of range");
    L->rate = (uint32_t)lrintf(frate);
    L->delays = h->DataDelay.values;
    L->ndelay = h->DataDelay.elements;
    if (L->ndelay != 2 && L->ndelay != M * 2) L->delays = NULL;     /* (a size neither per set nor per direction) */
    return 1;
}
/* one ear's response in a direction */
static const float *ir_of(const loader *L, uint32_t m, int ch) { return L->h->DataIR.values + ((size_t)m * 2 + ch) * L->N; }

/* the directions, in reAL's terms (SOFA's azimuth goes counterclockwise); dist: how far each is */
static void read_directions(loader *L, float *dist)
{
    const char *type = mysofa_getAttribute(L->h->SourcePosition.attributes, "Type");
    const int cart = type && !strcmp(type, "cartesian");
    pos *p = L->p;
    for (uint32_t m = 0; m < L->M; m++) {
        const float *v = L->h->SourcePosition.values + 3 * m;
        float az, el, r;
        if (cart) {
            double xy = sqrt((double)v[0] * v[0] + (double)v[1] * v[1]);
            az = (float)(atan2(v[1], v[0]) * 180.0 / M_PI);
            el = (float)(atan2(v[2], xy) * 180.0 / M_PI);
            r = (float)sqrt(xy * xy + (double)v[2] * v[2]);
        } else { az = v[0]; el = v[1]; r = v[2]; }
        dist[m] = r;
        p[m].ok = rl_isfinite_f(az) && rl_isfinite_f(el) && rl_isfinite_f(r) && el >= -90.5f && el <= 90.5f &&
                  fabsf(az) < 1e5f;
        if (!p[m].ok) continue;
        az = fmodf(-az, 360.0f);
        p[m].az = az < 0.0f ? az + 360.0f : az >= 360.0f ? 0.0f : az;
        p[m].el = el > 90.0f ? 90.0f : el < -90.0f ? -90.0f : el;
    }
}
/* only the distance most directions have (to the centimetre) */
static int one_distance(loader *L, const float *dist)
{
    pos *p = L->p;
    float best = 0.0f;
    uint32_t bestn = 0, k = 0;
    float *sorted = malloc(L->M * sizeof(float));
    if (!sorted) return no_memory(L);
    for (uint32_t m = 0; m < L->M; m++) if (p[m].ok) sorted[k++] = roundf(dist[m] * 100.0f);
    qsort(sorted, k, sizeof(float), cmp_float);
    for (uint32_t i = 0; i < k; ) {
        uint32_t j = i;
        while (j < k && sorted[j] == sorted[i]) j++;
        if (j - i >= bestn) { bestn = j - i; best = sorted[i]; }    /* (a tie: the farther one) */
        i = j;
    }
    free(sorted);
    for (uint32_t m = 0; m < L->M; m++) if (p[m].ok && roundf(dist[m] * 100.0f) != best) p[m].ok = 0;
    return 1;
}
/* only the directions with a response in both ears (a silent or broken one is left out) */
static int with_responses(loader *L)
{
    pos *p = L->p;
    for (uint32_t m = 0; m < L->M; m++) {
        for (int ch = 0; ch < 2 && p[m].ok; ch++) {
            const float *ir = ir_of(L, m, ch);
            float peak = 0.0f;
            for (uint32_t k = 0; k < L->N; k++) {
                if (!rl_isfinite_f(ir[k])) { peak = 0.0f; break; }
                if (fabsf(ir[k]) > peak) peak = fabsf(ir[k]);
            }
            if (!(peak > 0.0f)) p[m].ok = 0;
        }
        L->nok += p[m].ok;
    }
    return L->nok ? 1 : fail(L, "no usable responses");
}
static int find_directions(loader *L)
{
    L->p = calloc(L->M, sizeof(*L->p));
    float *dist = malloc(L->M * sizeof(float));
    if (!L->p || !dist) { free(dist); return no_memory(L); }
    read_directions(L, dist);
    const int ok = one_distance(L, dist);
    free(dist);
    return ok && with_responses(L);
}

/* rings: the measured ones (elevations to half a degree), when most directions lie on rings of four or more; else none */
static int find_rings(loader *L)
{
    float *els = malloc(L->nok * sizeof(float));
    if (!els) return no_memory(L);
    uint32_t k = 0, onrings = 0;
    for (uint32_t m = 0; m < L->M; m++) if (L->p[m].ok) els[k++] = half_deg(L->p[m].el);
    qsort(els, k, sizeof(float), cmp_float);
    for (uint32_t i = 0; i < k; ) {
        uint32_t j = i;
        while (j < k && els[j] == els[i]) j++;
        if (j - i >= 4 || fabsf(els[i]) >= 89.5f) {
            onrings += j - i;
            if (L->nrings < RL_HRTF_MAX_RINGS) { L->ring_el[L->nrings] = els[i]; L->ring_n[L->nrings] = 0; }
            L->nrings++;
        }
        i = j;
    }
    if (L->nrings > RL_HRTF_MAX_RINGS || onrings < k * 0.8) L->nrings = 0;      /* (not a set of rings) */
    free(els);
    return 1;
}
/* a direction between two measured ones (az[], d of them in order, going round) mixes them by how near it is to each */
static void between(const azix *az, uint32_t d, float want, mix *g)
{
    uint32_t hi = 0;
    while (hi < d && az[hi].az < want) hi++;
    uint32_t lo = hi ? hi - 1 : d - 1;
    hi %= d;
    float alo = az[lo].az, ahi = az[hi].az;
    float span = ahi - alo, at = want - alo;
    if (span <= 0.0f) span += 360.0f;
    if (at < 0.0f) at += 360.0f;
    float w = d == 1 || span <= 0.0f ? 0.0f : at / span;
    if (w < 0.0f) w = 0.0f;
    if (w > 1.0f) w = 1.0f;
    g->n = 2; g->idx[0] = az[lo].ix; g->w[0] = 1.0f - w; g->idx[1] = az[hi].ix; g->w[1] = w;
}
/* each measured ring: its measured azimuths (to half a degree), evenly laid out */
static int grid_of_rings(loader *L)
{
    const pos *p = L->p;
    size_t gridcap = 0;
    for (uint32_t r = 0; r < L->nrings; r++) {
        uint32_t cnt = 0;
        for (uint32_t m = 0; m < L->M; m++) if (p[m].ok && half_deg(p[m].el) == L->ring_el[r]) cnt++;
        azix *az = malloc(cnt * sizeof(*az));
        if (!az) return no_memory(L);
        uint32_t k = 0;
        for (uint32_t m = 0; m < L->M; m++)
            if (p[m].ok && half_deg(p[m].el) == L->ring_el[r]) { az[k].az = p[m].az; az[k].ix = (int)m; k++; }
        qsort(az, k, sizeof(*az), cmp_azix);
        uint32_t d = 0;                             /* (one of each azimuth) */
        for (uint32_t i = 0; i < k; i++)
            if (!d || roundf(az[i].az * 2.0f) != roundf(az[d - 1].az * 2.0f)) az[d++] = az[i];
        if (d > 1 && roundf(az[d - 1].az * 2.0f) == roundf((az[0].az + 360.0f) * 2.0f)) d--;
        const uint32_t naz = fabsf(L->ring_el[r]) >= 89.5f ? 1 : d > AZ_MAX ? AZ_MAX : d;
        if (L->ndirs + naz > gridcap) {
            size_t cap = gridcap ? gridcap * 2 : 1024;
            while (cap < L->ndirs + naz) cap *= 2;
            mix *g = realloc(L->grid, cap * sizeof(*g));
            if (!g) { free(az); return no_memory(L); }
            L->grid = g; gridcap = cap;
        }
        for (uint32_t a = 0; a < naz; a++) between(az, d, 360.0f * a / naz, &L->grid[L->ndirs + a]);
        L->ring_n[r] = naz;
        L->ndirs += naz;
        free(az);
    }
    return 1;
}
/* a direction from the three nearest measured (vec: those as vectors) */
static void nearest_three(const loader *L, const float *vec, const pos *want, mix *x)
{
    float wv[3], bc[3] = { -2.0f, -2.0f, -2.0f }, bd[3];
    int bi[3] = { -1, -1, -1 };
    unit(want, wv);
    for (uint32_t m = 0; m < L->M; m++) {          /* (nearest: the largest cosine) */
        if (!L->p[m].ok) continue;
        const float *v = vec + 3 * m, c = v[0] * wv[0] + v[1] * wv[1] + v[2] * wv[2];
        for (int k = 0; k < 3; k++)
            if (c > bc[k]) {
                for (int j = 2; j > k; j--) { bc[j] = bc[j - 1]; bi[j] = bi[j - 1]; }
                bc[k] = c; bi[k] = (int)m;
                break;
            }
    }
    for (int k = 0; k < 3; k++) bd[k] = bi[k] < 0 ? INFINITY : angle(want, &L->p[bi[k]]);
    if (bd[0] < 0.5f) { x->n = 1; x->idx[0] = bi[0]; x->w[0] = 1.0f; return; }
    float sum = 0.0f;
    x->n = 0;
    for (int k = 0; k < 3; k++)
        if (bi[k] >= 0) { x->idx[x->n] = bi[k]; x->w[x->n] = 1.0f / bd[k]; sum += x->w[x->n]; x->n++; }
    for (int k = 0; k < x->n; k++) x->w[k] /= sum;
}
/* no rings measured: rings 10 degrees apart over the measured elevations */
static int grid_of_any(loader *L)
{
    const pos *p = L->p;
    float lo = 90.0f, hi = -90.0f;
    for (uint32_t m = 0; m < L->M; m++)
        if (p[m].ok) { lo = p[m].el < lo ? p[m].el : lo; hi = p[m].el > hi ? p[m].el : hi; }
    lo = ceilf(lo / 10.0f) * 10.0f;
    hi = floorf(hi / 10.0f) * 10.0f;
    if (hi < lo) hi = lo;
    for (float e = lo; e <= hi + 0.01f && L->nrings < RL_HRTF_MAX_RINGS; e += 10.0f) {
        uint32_t naz = fabsf(e) >= 89.5f ? 1 : (uint32_t)lroundf(72.0f * cosf(e * (float)M_PI / 180.0f));
        L->ring_el[L->nrings] = e; L->ring_n[L->nrings] = naz < 1 ? 1 : naz;
        L->ndirs += L->ring_n[L->nrings];
        L->nrings++;
    }
    L->grid = calloc(L->ndirs, sizeof(*L->grid));
    float *vec = malloc((size_t)L->M * 3 * sizeof(float));
    if (!L->grid || !vec) { free(vec); return no_memory(L); }
    for (uint32_t m = 0; m < L->M; m++) if (p[m].ok) unit(&p[m], vec + 3 * m);
    mix *x = L->grid;
    for (uint32_t r = 0; r < L->nrings; r++)
        for (uint32_t a = 0; a < L->ring_n[r]; a++) {
            const pos want = { 360.0f * a / L->ring_n[r], L->ring_el[r], 1 };
            nearest_three(L, vec, &want, x++);
        }
    free(vec);
    return 1;
}
static int lay_out(loader *L)
{
    L->ring_el = malloc(RL_HRTF_MAX_RINGS * sizeof(float));
    L->ring_n = malloc(RL_HRTF_MAX_RINGS * sizeof(uint32_t));
    if (!L->ring_el || !L->ring_n) return no_memory(L);
    if (!find_rings(L)) return 0;
    return L->nrings ? grid_of_rings(L) : grid_of_any(L);
}

/* one direction's delays and taps.  Of a long response (a room's) only what is around its onset counts, 2.7 ms before and
 * 4 ms after the louder ear's first sample above a tenth of its peak (cut: room for that, of both ears).  Returns
 * min_phase's vote */
static double one_response(loader *L, const fft *ft, float *cut, uint32_t m)
{
    const uint32_t N = L->N, before = L->rate * 8 / 3000, after = L->rate / 250;
    const int maxlag = (int)(L->rate / 1000);           /* (the ears are less than a millisecond apart) */
    resp *rs = &L->rs[m];
    const float *ir[2] = { ir_of(L, m, 0), ir_of(L, m, 1) };
    float peak[2] = { 0.0f, 0.0f };
    for (int ch = 0; ch < 2; ch++)
        for (uint32_t k = 0; k < N; k++) if (fabsf(ir[ch][k]) > peak[ch]) peak[ch] = fabsf(ir[ch][k]);
    const int loud = peak[1] > peak[0];
    uint32_t on = 0;
    while (fabsf(ir[loud][on]) <= 0.1f * peak[loud]) on++;
    const uint32_t w0 = on > before ? on - before : 0, wn = (N - w0 < on - w0 + after ? N - w0 : on - w0 + after);
    const uint32_t edge = before / 8;
    for (int ch = 0; ch < 2; ch++)              /* (faded where it is cut) */
        for (uint32_t k = 0; k < wn; k++) {
            float w = 1.0f;
            if (w0 && k < edge) w = 0.5f - 0.5f * cosf((float)M_PI * (float)(k + 1) / (float)(edge + 1));
            if (w0 + wn < N && wn - k <= edge)
                w *= 0.5f - 0.5f * cosf((float)M_PI * (float)(wn - k) / (float)(edge + 1));
            cut[(size_t)ch * wn + k] = ir[ch][w0 + k] * w;
        }
    for (int ch = 0; ch < 2; ch++) rs->c[ch] = L->coefs + ((size_t)m * 2 + ch) * L->taps;
    double at[2], upside;
    const double vote = min_phase(ft, cut, cut + wn, wn, rs->c, L->taps, loud, maxlag, at, &upside);
    rs->upside = (float)upside;
    for (int ch = 0; ch < 2; ch++) {
        float extra = L->delays ? L->delays[L->ndelay == 2 ? (uint32_t)ch : m * 2 + ch] : 0.0f;
        if (!rl_isfinite_f(extra) || extra < 0.0f || extra > 1e5f) extra = 0.0f;
        rs->d[ch] = (float)(w0 + at[ch]) + extra;
    }
    return vote;
}
/* the responses the output's directions take.  (The taps: as long a time as 64 taps at 48 kHz; a file above 192 kHz keeps
 * RL_HRTF_MAX_TAPS, a shorter time, and so does its resampling in rl_hrtf_load) */
static int responses(loader *L)
{
    const uint32_t M = L->M;
    uint32_t taps = (uint32_t)ceil(64.0 * L->rate / 48000.0);
    if (taps > RL_HRTF_MAX_TAPS) taps = RL_HRTF_MAX_TAPS;
    if (taps > L->N) taps = L->N;
    L->taps = taps;
    resp *rs = L->rs = calloc(M, sizeof(*rs));
    L->coefs = calloc((size_t)M * 2 * taps, sizeof(float));
    fft ft = { 0 };
    float *cut = malloc(2 * (size_t)(L->rate * 8 / 3000 + L->rate / 250) * sizeof(float));
    if (!rs || !L->coefs || !cut || !fft_init(&ft, L->rate)) { free(cut); return no_memory(L); }
    double vote = 0.0;
    for (uint32_t g = 0; g < L->ndirs; g++)
        for (int j = 0; j < L->grid[g].n; j++) {
            const uint32_t m = (uint32_t)L->grid[g].idx[j];
            if (!rs[m].c[0] && L->grid[g].w[j] > 0.0f) vote += one_response(L, &ft, cut, m);
        }
    free(cut);
    free(ft.w);
    float base = INFINITY;
    for (uint32_t m = 0; m < M; m++)
        for (int ch = 0; ch < 2 && rs[m].c[0]; ch++) {
            if (vote < 0.0) rs[m].d[ch] += rs[m].upside;            /* (the whole file is one way up or the other) */
            if (rs[m].d[ch] < base) base = rs[m].d[ch];
        }
    /* (a mix's direction of no weight: any will do) */
    for (uint32_t g = 0; g < L->ndirs; g++)
        for (int j = 0; j < L->grid[g].n; j++) {
            resp *x = &rs[L->grid[g].idx[j]];
            if (!x->c[0]) x->c[0] = x->c[1] = L->coefs;
        }
    for (uint32_t m = 0; m < M; m++) { rs[m].d[0] -= base; rs[m].d[1] -= base; }
    return 1;
}

/* what puts the ring nearest the horizon at the built-in set's mean energy */
static float level(const loader *L)
{
    uint32_t r0 = 0, first = 0;
    for (uint32_t r = 1; r < L->nrings; r++) if (fabsf(L->ring_el[r]) < fabsf(L->ring_el[r0])) r0 = r;
    for (uint32_t r = 0; r < r0; r++) first += L->ring_n[r];
    double e0 = 0.0;
    for (uint32_t a = 0; a < L->ring_n[r0]; a++) {
        const mix *x = &L->grid[first + a];
        for (int ch = 0; ch < 2; ch++)
            for (uint32_t k = 0; k < L->taps; k++) {
                double v = 0.0;
                for (int j = 0; j < x->n; j++) v += x->w[j] * L->rs[x->idx[j]].c[ch][k];
                e0 += v * v;
            }
    }
    e0 /= L->ring_n[r0];
    return e0 > 0.0 ? (float)sqrt(TARGET_E0 / e0) : 1.0f;
}
/* as a reAL_hrtf.bin, loaded as one */
static int make_set(const loader *L, rl_hrtf_set *set, uint32_t out_rate)
{
    const float scale = level(L);
    const size_t bsize = 20 + 8 * (size_t)L->nrings + (size_t)L->ndirs * (8 + 8 * L->taps);
    uint8_t *blob = malloc(bsize), *q = blob;
    if (!blob) return no_memory(L);
    memcpy(q, "RLHRTF01", 8); q += 8;
    q = rl_put32(q, L->rate); q = rl_put32(q, L->taps); q = rl_put32(q, L->nrings);
    for (uint32_t r = 0; r < L->nrings; r++) { q = rl_putf(q, L->ring_el[r]); q = rl_put32(q, L->ring_n[r]); }
    for (uint32_t g = 0; g < L->ndirs; g++) {
        const mix *x = &L->grid[g];
        for (int ch = 0; ch < 2; ch++) {
            float d = 0.0f;
            for (int j = 0; j < x->n; j++) d += x->w[j] * L->rs[x->idx[j]].d[ch];
            q = rl_putf(q, d);
        }
        for (int ch = 0; ch < 2; ch++)
            for (uint32_t k = 0; k < L->taps; k++) {
                float v = 0.0f;
                for (int j = 0; j < x->n; j++) v += x->w[j] * L->rs[x->idx[j]].c[ch][k];
                q = rl_putf(q, v * scale);
            }
    }
    const int ok = rl_hrtf_load(set, blob, (uint32_t)bsize, out_rate);
    free(blob);
    return ok ? 1 : fail(L, "its directions don't make a set reAL can use");
}

int rl_hrtf_load_sofa(rl_hrtf_set *set, const void *data, uint32_t size, uint32_t out_rate, char *why, int whylen)
{
    memset(set, 0, sizeof(*set));
    int err = 0;
    loader L = { .why = why, .whylen = whylen };
    L.h = mysofa_load_data(data, size, &err);
    if (!L.h) {
        char m[64];
        if (err == MYSOFA_NO_MEMORY) return no_memory(&L);
        snprintf(m, sizeof(m), "not a SOFA file libmysofa reads (error %d)", err);
        return fail(&L, m);
    }
    const int ok = read_header(&L) && find_directions(&L) && lay_out(&L) && responses(&L) && make_set(&L, set, out_rate);
    free(L.grid); free(L.ring_n); free(L.ring_el); free(L.coefs); free(L.rs); free(L.p);
    mysofa_free(L.h);
    return ok;
}
