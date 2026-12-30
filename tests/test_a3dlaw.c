/* test_a3dlaw - A3D 1.x's distance, treble, cone and Doppler (src/a3dlaw.c) against what Aureal's own driver was recorded
 * to do in 86Box (tools/a3d-kit: a3d1test.exe record and more; noise a second long, against the same one at 1 ahead). */
#include <math.h>
#include <stdio.h>
#include "../src/a3dlaw.h"

static int bad;
static void check(const char *what, double got, double want, double off)
{
    if (fabs(got - want) <= off) return;
    printf("  %s: %.3f, recorded %.3f\n", what, got, want);
    bad = 1;
}
static double db(double g) { return g > 0 ? 20 * log10(g) : -200; }

int main(void)
{
    rl_listener3d l; rl_source3d s; rl_a3d1_at o;
    char t[96];
    rl_listener_defaults(&l); rl_source_defaults(&s);

    /* the low frequencies' level */
    static const struct { float z, absorb, roll; double gain; } far[] = {
        { 1, 1, 1, 0 }, { 8, 1, 1, -18.07 }, { 32, 1, 1, -30.14 }, { 8, 0.01f, 1, -18.06 }, { 32, 0.01f, 1, -30.12 },
        { 8, 3, 1, -18.07 }, { 32, 3, 1, -30.21 }, { 32, 1, 0, -0.02 }, { 32, 3, 0, -0.12 }, { 32, 1, 2, -31.84 } };
    for (int k = 0; k < 10; k++) {
        s.pos.z = far[k].z; l.rolloff_factor = far[k].roll;
        rl_a3d1_place(&l, &s, far[k].absorb, 1, &o);
        sprintf(t, "%g ahead, absorb %g, rolloff %g", far[k].z, far[k].absorb, far[k].roll);
        check(t, db(o.ear[0]), far[k].gain, 0.15); check(t, db(o.ear[1]), far[k].gain, 0.15);
    }
    /* the low-pass's pole at 8 ahead, fitted against the sound with an absorption of 0.06 (tools/a3d-kit/fit.py) */
    static const double soak[][2] = { { 0.06, 0.053 }, { 0.25, 0.193 }, { 0.5, 0.326 }, { 2, 0.653 }, { 5, 0.800 }, { 10, 0.861 } };
    s.pos.z = 8; l.rolloff_factor = 1;
    for (int k = 0; k < 6; k++) {
        rl_a3d1_place(&l, &s, (float)soak[k][0], 1, &o);
        sprintf(t, "8 ahead, absorb %g", soak[k][0]); check(t, o.pole, soak[k][1], 0.002);
    }
    /* rolloffs at 8 ahead, against that of 0.1 */
    static const double roll[][2] = { { 0.1, 0 }, { 0.5, -3.6 }, { 0.9, -7.2 }, { 1.5, -8.6 }, { 3, -10.1 }, { 10, -17.1 } };
    double first = 0;
    s.pos.z = 8;
    for (int k = 0; k < 6; k++) {
        l.rolloff_factor = (float)roll[k][0]; rl_a3d1_place(&l, &s, 1, 1, &o);
        if (!k) first = db(o.ear[0]);
        sprintf(t, "8 ahead, rolloff %g", roll[k][0]); check(t, db(o.ear[0]) - first, roll[k][1], 0.15);
    }
    l.rolloff_factor = 1;
    /* the distance factor changes neither; a minimum and a maximum */
    rl_a3d1_place(&l, &s, 1, 1, &o);
    const rl_a3d1_at was = o;
    l.distance_factor = 2; rl_a3d1_place(&l, &s, 1, 1, &o); l.distance_factor = 1;
    check("8 ahead, distance factor 2", db(o.ear[0]), db(was.ear[0]), 0.02); check("its treble", o.pole, was.pole, 0.001);
    s.min_dist = 4; rl_a3d1_place(&l, &s, 1, 1, &o); check("8 ahead, minimum 4", db(o.ear[0]), -6.02, 0.1);
    s.min_dist = 1; s.max_dist = 4; rl_a3d1_place(&l, &s, 1, 1, &o); check("8 ahead, maximum 4", db(o.ear[0]), -12.04, 0.1); s.max_dist = 1e9f;
    /* by the minimum distance, for a game that has said its version and for one that has not: level and pole (RUN4.BAT, against 8 ahead) */
    static const struct { double z, min, max, db, pole[2]; } near_[] = { { 8, 1, 1e9, -18.07, { 0.492, 0.492 } }, { 8, 4, 1e9, -6.02, { 0.113, 0.314 } },
        { 8, 0.25, 1e9, -30.13, { 0.811, 0.530 } }, { 8, 2, 1e9, -12.04, { 0, 0.438 } }, { 32, 2, 1e9, -24.12, { 0, 0.798 } }, { 8, 1, 4, -12.04, { 0, 0.285 } } };
    for (int k = 0; k < 6; k++) for (int old = 0; old < 2; old++) {
        s.pos.z = (float)near_[k].z; s.min_dist = (float)near_[k].min; s.max_dist = (float)near_[k].max;
        rl_a3d1_place(&l, &s, 1, old, &o);
        sprintf(t, "%g ahead, minimum %g, %s", near_[k].z, near_[k].min, old ? "no version" : "version 12");
        check(t, db(o.ear[0]), near_[k].db, 0.1); if (near_[k].pole[old] > 0) check(t, o.pole, near_[k].pole[old], 0.002);
    }
    s.pos.z = 8; s.min_dist = 1; s.max_dist = 1e9f; s.a3d1_unit = 2;                 /* (set with a distance factor of 2, fixes=false) */
    rl_a3d1_place(&l, &s, 1, 1, &o); check("a minimum of 1 with a factor of 2", db(o.ear[0]), -12.04, 0.1); check("its treble", o.pole, 0.438, 0.002);
    s.a3d1_unit = 1;
    /* a cone of 60 and 180 degrees, -2000 outside, 1 ahead: the ear that is further round, as recorded with the 3D gone flat */
    static const double cone[][2] = { { 0, 0 }, { 20, 0 }, { 45, -16.4 }, { 60, -26.6 }, { 80, -35.8 }, { 100, -38.5 }, { 180, -38.5 } };
    s.pos.z = 1; s.cone_inside = 60; s.cone_outside = 180; s.cone_outside_volume = -2000;
    for (int k = 0; k < 7; k++) {
        const double a = cone[k][0] * 0.017453293;
        s.cone_orient = (rl_vec3){ (float)sin(a), 0, (float)-cos(a) };
        rl_a3d1_place(&l, &s, 1, 1, &o);
        sprintf(t, "a cone turned away by %g", cone[k][0]); check(t, db(o.ear[0] < o.ear[1] ? o.ear[0] : o.ear[1]), cone[k][1], 0.3);
    }
    s.cone_outside_volume = 0;
    /* at the listener: no direction, no distance */
    s.pos.z = 0; rl_a3d1_place(&l, &s, 1, 1, &o); check("at the listener", o.flat && o.ear[0] == 1.0f && o.pole == 0.0f, 1, 0);
    s.pos.x = 0.05f; rl_a3d1_place(&l, &s, 1, 1, &o); check("0.05 to the right", o.flat, 0, 0); check("0.05 to the right", db(o.ear[0]), 0, 0.01);
    /* Doppler: a tone of 1000 Hz ahead */
    static const struct { float vs, vl, f; double hz; } dop[] = { { 0, 0, 1, 1000 }, { 50, 0, 1, 872 }, { -50, 0, 1, 1172 }, { 0, 50, 1, 1146.8 },
        { 50, 0, 3, 694.2 }, { -300, 0, 1, 2000 }, { -500, 0, 1, 2000 } };
    s.pos = (rl_vec3){ 0, 0, 1 };
    for (int k = 0; k < 7; k++) {
        s.vel.z = dop[k].vs; l.vel.z = dop[k].vl; l.doppler_factor = dop[k].f;
        sprintf(t, "going %g, the listener %g, factor %g", dop[k].vs, dop[k].vl, dop[k].f); check(t, 1000 * rl_a3d1_doppler(&l, &s), dop[k].hz, 0.8);
    }
    printf("a3dlaw: %s\n", bad ? "FAILED" : "all passed");
    return bad;
}
