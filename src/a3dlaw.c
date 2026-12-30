/* reAL: how Aureal's A3D makes a sound duller (2.0 and 1.x), and where A3D 1.x puts one: how loud for each ear, how dull
 * and how high.  Measured from recordings of Aureal's own driver (tools/a3d-kit), 1.x to within 0.3 dB; the constants are
 * the re-a3d-api reconstruction's (tests/test_a3dlaw.c has the measurements). */
#include <math.h>
#include "a3dlaw.h"

/* The low-pass for high frequencies less by `alpha`: Aureal's cards have one pole, twice, at this place (measured with
 * Aureal's driver, 3.2 and 2.25: 28 distances and Eqs, to 0.002; tools/a3d-kit).  Up to 3.3.1 it was alpha itself, once:
 * at 32 away 4 kHz came 14 dB too loud.  An echo is damped the same way within what the emulated card can tell.
 * alpha is 0 to 0.99; from about 0.985 on the card's own numbers have nothing left and the sound is gone: with the fixes
 * it stays, very dull */
float rl_a3d_pole(float alpha) { return alpha * (2.2741f + alpha * (-2.0736f + alpha * 0.7995f)); }

/* the cone's level at half an angle of `deg` degrees: a table of 181 whole codes, 0.4 dB each, so with steps in it */
static float cone_code(const rl_source3d *s, int deg)
{
    const int in = (int)s->cone_inside / 2, out = (int)s->cone_outside / 2;
    double mb = 0.0;
    if (deg >= out) mb = s->cone_outside_volume;
    else if (deg > in) mb = (int)((deg - in) * ((double)s->cone_outside_volume / (out - in)));
    const int code = (int)(pow(2.0, mb * 0.001) * 128.0);
    return code ? (float)pow(10.0, (code - 128) * 0.02) : 0.0f;
}
static float cone_gain(const rl_source3d *s, const double *from, double d)      /* from the ear to the sound, d long */
{
    if (s->cone_outside_volume == 0 || (s->cone_inside >= 360 && s->cone_outside >= 360) || !(d > 0.0)) return 1.0f;
    const double x = s->cone_orient.x, y = s->cone_orient.y, z = s->cone_orient.z, n = sqrt(x * x + y * y + z * z);
    if (!(n > 0.0)) return 1.0f;
    double c = -(from[0] * x + from[1] * y + from[2] * z) / (n * d);
    c = c > 1.0 ? 1.0 : c < -1.0 ? -1.0 : c;
    const double a = acos(c) * (180.0 / 3.14159265358979);
    const int i = a >= 179.0 ? 179 : (int)a;
    const float lo = cone_code(s, i), hi = cone_code(s, i + 1);
    return lo + (float)(a - i) * (hi - lo);
}

void rl_a3d1_place(const rl_listener3d *l, const rl_source3d *s, float absorb, int old, rl_a3d1_at *o)
{
    const double k = l->distance_factor;
    o->ear[0] = o->ear[1] = 1.0f; o->pole = 0.0f; o->flat = 1;
    /* in metres, from the head, along the listener's axes: x to the right */
    double p[3] = { s->pos.x, s->pos.y, s->pos.z }, r[3] = { 1.0, 0.0, 0.0 };
    if (s->mode != RL_DS3DMODE_HEADRELATIVE) {
        const rl_vec3 f = l->front, t = l->top;
        r[0] = (double)t.y * f.z - (double)t.z * f.y; r[1] = (double)t.z * f.x - (double)t.x * f.z; r[2] = (double)t.x * f.y - (double)t.y * f.x;
        const double n = sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
        for (int i = 0; i < 3; i++) r[i] = n > 0.0 ? r[i] / n : i == 0;
        p[0] -= l->pos.x; p[1] -= l->pos.y; p[2] -= l->pos.z;
    }
    for (int i = 0; i < 3; i++) p[i] *= k;
    const double d = sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
    if (!(d >= 0.0254)) return;                         /* within the head (or no number): neither near nor far, nor to a side */
    o->flat = 0;

    const double m = s->min_dist * s->a3d1_unit * k, min = m > 1e-4 ? m : 1e-4, max = s->max_dist * k;
    /* 1 / distance to the power the rolloff gives: 1 at 1, down to a half towards 0, up to 1.5 at 10.  At 0 none */
    const double roll = l->rolloff_factor, e = roll == 0.0 ? 0.0 : roll < 1.0 ? 0.5 + 0.5 * roll : 1.0 + (roll - 1.0) * (14.222229 / 256.0);
    for (int i = 0; i < 2; i++) {
        const double off = i ? -0.0254 : 0.0254, q[3] = { p[0] + off * r[0], p[1] + off * r[1], p[2] + off * r[2] };
        const double de = sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
        double c = de > max ? max : de;
        if (c < min) c = min;
        o->ear[i] = (float)pow(min / c, e) * cone_gain(s, q, de);
    }
    const double x = (d > max ? max : d) - min, f = absorb;
    if (x > 0.0 && f > 0.0) {
        /* 17 minimum distances, for a game that says which version it was made for.  For one that does not, 17 of its units,
         * whatever the minimum (measured: 6 of minimum and distance without a version, to 0.001, 3 with one, to 0.003) */
        const double a = x / ((old ? k : min) * 17.0 / f + min + x);
        o->pole = rl_a3d_pole(a < 0.99 ? (float)a : 0.99f);     /* (as 2.0's: a3dwalk.c) */
    }
}

float rl_a3d1_doppler(const rl_listener3d *l, const rl_source3d *s)
{
    const double f = l->doppler_factor, k = l->distance_factor;
    if (!(f > 0.0)) return 1.0f;
    const int head = s->mode == RL_DS3DMODE_HEADRELATIVE;
    const double d[3] = { s->pos.x - (head ? 0.0f : l->pos.x), s->pos.y - (head ? 0.0f : l->pos.y), s->pos.z - (head ? 0.0f : l->pos.z) };
    const double n = sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), c = 340.5 / f, lim = floor(c - 1.0);
    if (!(n > 0.0)) return 1.0f;                        /* (Aureal's keeps the last one) */
    double vs = -(d[0] * s->vel.x + d[1] * s->vel.y + d[2] * s->vel.z) / n * k;      /* towards the listener */
    double vl = head ? 0.0 : -(d[0] * l->vel.x + d[1] * l->vel.y + d[2] * l->vel.z) / n * k;
    vs = vs > lim ? lim : vs < -lim ? -lim : vs;
    vl = vl > lim ? lim : vl < -lim ? -lim : vl;
    const double p = (c - vl) / (c - vs);
    return !(p >= 0.5) ? p < 0.5 ? 0.5f : 1.0f : p > 2.0 ? 2.0f : (float)p;
}
