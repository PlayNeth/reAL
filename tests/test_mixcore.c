/* Native unit tests for the platform independent parts of reAL. */
#include "../src/mixcore.h"
#include "../src/cmss3.h"
#include "../src/virt.h"
#include "../src/eax.h"
#include "../src/spatial.h"
#include "../src/reverb.h"
#include "../src/dsp_util.h"
#include <stdlib.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/* the mixer once more, with the scalar loops its SSE2 ones replaced (ref_...) */
#define RL_MIX_REFERENCE
#define rl_db100_to_gain ref_db100_to_gain
#define rl_pan_gains ref_pan_gains
#define rl_fire_notifies ref_fire_notifies
#define rl_fire_stop ref_fire_stop
#define rl_mix_prepare ref_mix_prepare
#define rl_mix_prepare_interp ref_mix_prepare_interp
#define rl_mix_no_idle ref_mix_no_idle
#define rl_mix_fixes ref_mix_fixes
#define rl_voice_jump ref_voice_jump
#define rl_voice_start ref_voice_start
#define rl_voice_mix ref_voice_mix
#define rl_voice_mix_n ref_voice_mix_n
extern int ref_mix_fixes;
#include "../src/mixcore.c"
#undef rl_db100_to_gain
#undef rl_pan_gains
#undef rl_fire_notifies
#undef rl_fire_stop
#undef rl_mix_prepare
#undef rl_mix_prepare_interp
#undef rl_mix_no_idle
#undef rl_mix_fixes
#undef rl_voice_jump
#undef rl_voice_start
#undef rl_voice_mix
#undef rl_voice_mix_n

static int fails;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); fails++; } } while (0)
#define NEAR(a, b) (fabsf((float)(a) - (float)(b)) < 1e-3f)

static int fired[8];
static void sig(void *ev) { fired[(int)(intptr_t)ev]++; }

static void test_gain(void)
{
    CHECK(NEAR(rl_db100_to_gain(0), 1.0f));
    CHECK(NEAR(rl_db100_to_gain(-600), 0.501187f));
    CHECK(rl_db100_to_gain(-10000) == 0.0f);
    float g[2];
    rl_pan_gains(0, g);    CHECK(NEAR(g[0], 1) && NEAR(g[1], 1));
    rl_pan_gains(600, g);  CHECK(NEAR(g[0], 0.501187f) && NEAR(g[1], 1));
    rl_pan_gains(-600, g); CHECK(NEAR(g[0], 1) && NEAR(g[1], 0.501187f));
}

static int16_t pcm[100];

static rl_voice make_voice(int looping)
{
    for (int i = 0; i < 100; i++) pcm[i] = (int16_t)(i * 100);
    rl_voice v;
    memset(&v, 0, sizeof(v));
    v.data = (const uint8_t *)pcm;
    v.size = sizeof(pcm);
    v.channels = 1;
    v.block = 2;
    v.sfmt = RL_S16;
    v.rate = 44100;
    v.playing = 1;
    v.looping = looping;
    v.gain[0] = v.gain[1] = 1.0f;
    v.cur_gain[0] = v.cur_gain[1] = 1.0f;
    return v;
}

static void test_basic_mix(void)
{
    rl_voice v = make_voice(1);
    float out[20] = { 0 };
    rl_voice_mix(&v, out, NULL, 10, 44100, NULL);
    for (int i = 0; i < 10; i++) {
        CHECK(NEAR(out[i * 2], i * 100 / 32768.0f));
        CHECK(NEAR(out[i * 2 + 1], i * 100 / 32768.0f));
    }
    CHECK(rl_voice_play_bytes(&v) == 20);
}

static void test_resample(void)
{
    rl_voice v = make_voice(1);
    v.rate = 22050;
    float out[8] = { 0 };
    rl_voice_mix(&v, out, NULL, 4, 44100, NULL);
    /* frames: 0, 0.5, 1, 1.5 -> 0, 50, 100, 150 */
    CHECK(NEAR(out[0], 0));
    CHECK(NEAR(out[2], 50 / 32768.0f));
    CHECK(NEAR(out[4], 100 / 32768.0f));
    CHECK(NEAR(out[6], 150 / 32768.0f));
    CHECK(rl_voice_play_bytes(&v) == 4);
}

static void test_notify_loop(void)
{
    rl_notify n[3] = { { 0, (void *)1 }, { 100, (void *)2 }, { RL_NOTIFY_STOP, (void *)3 } };
    rl_voice v = make_voice(1);
    v.notifies = n; v.n_notifies = 3;
    float out[400];
    memset(fired, 0, sizeof(fired));
    rl_voice_mix(&v, out, NULL, 75, 44100, sig);   /* 0 -> 150 bytes */
    CHECK(fired[1] == 0 && fired[2] == 1 && fired[3] == 0);
    rl_voice_mix(&v, out, NULL, 50, 44100, sig);   /* 150 -> wrap -> 50 bytes */
    CHECK(fired[1] == 1 && fired[2] == 1 && fired[3] == 0);
    CHECK(rl_voice_play_bytes(&v) == 50);
    CHECK(v.playing);
}

static void test_one_shot_end(void)
{
    rl_notify n[2] = { { 150, (void *)1 }, { RL_NOTIFY_STOP, (void *)2 } };
    rl_voice v = make_voice(0);
    v.notifies = n; v.n_notifies = 2;
    float out[400];
    memset(fired, 0, sizeof(fired));
    memset(out, 0, sizeof(out));
    int stopped = rl_voice_mix(&v, out, NULL, 150, 44100, sig);
    CHECK(stopped == 1);
    CHECK(!v.playing);
    CHECK(rl_voice_play_bytes(&v) == 0);
    CHECK(fired[1] == 1 && fired[2] == 1);
    /* after the end the output must be silent */
    CHECK(out[2 * 120] == 0.0f);
}

static void test_u8_stereo(void)
{
    uint8_t d[4] = { 0x80, 0xFF, 0x00, 0x80 };
    rl_voice v;
    memset(&v, 0, sizeof(v));
    v.data = d; v.size = 4; v.channels = 2; v.block = 2; v.sfmt = RL_U8;
    v.rate = 1000; v.playing = 1; v.looping = 1; v.gain[0] = v.gain[1] = 1; v.cur_gain[0] = v.cur_gain[1] = 1;
    float out[4] = { 0 };
    rl_voice_mix(&v, out, NULL, 2, 1000, NULL);
    CHECK(NEAR(out[0], 0) && NEAR(out[1], 127 / 128.0f));
    CHECK(NEAR(out[2], -1) && NEAR(out[3], 0));
}

/* a positioned (mono3d) voice of more than two channels plays the mean of them all; one of two the mean of both;
 * and a step many times the buffer (any frequency is taken) wraps a loop in one go */
static void test_mono3d(void)
{
    int16_t d[2 * 4] = { 4000, 8000, 12000, 16000,  -4000, -8000, -12000, -16000 };
    rl_voice v;
    memset(&v, 0, sizeof(v));
    v.data = (uint8_t *)d; v.size = sizeof(d); v.channels = 4; v.block = 8; v.sfmt = RL_S16;
    v.rate = 1000; v.playing = 1; v.looping = 1; v.mono3d = 1;
    v.gain[0] = v.gain[1] = 1; v.cur_gain[0] = v.cur_gain[1] = 1;
    float out[4] = { 0 };
    rl_voice_mix(&v, out, NULL, 2, 1000, NULL);
    CHECK(NEAR(out[0], 10000 / 32768.0f) && NEAR(out[1], 10000 / 32768.0f));
    CHECK(NEAR(out[2], -10000 / 32768.0f) && NEAR(out[3], -10000 / 32768.0f));

    int16_t s[2 * 2] = { 1000, 3000, -1000, -3000 };
    memset(&v, 0, sizeof(v));
    v.data = (uint8_t *)s; v.size = sizeof(s); v.channels = 2; v.block = 4; v.sfmt = RL_S16;
    v.rate = 1000; v.playing = 1; v.looping = 1; v.mono3d = 1;
    v.gain[0] = v.gain[1] = 1; v.cur_gain[0] = v.cur_gain[1] = 1;
    memset(out, 0, sizeof(out));
    rl_voice_mix(&v, out, NULL, 2, 1000, NULL);
    CHECK(NEAR(out[0], 2000 / 32768.0f) && NEAR(out[1], 2000 / 32768.0f));
    CHECK(NEAR(out[2], -2000 / 32768.0f));

    /* 0xffffffff Hz from a 2-frame loop at 1 kHz: about 4.3 million wraps per frame, done by a division */
    memset(&v, 0, sizeof(v));
    v.data = (uint8_t *)s; v.size = sizeof(s); v.channels = 2; v.block = 4; v.sfmt = RL_S16;
    v.rate = 0xffffffffu; v.playing = 1; v.looping = 1;
    v.gain[0] = v.gain[1] = 1; v.cur_gain[0] = v.cur_gain[1] = 1;
    float big[2 * 64] = { 0 };
    rl_voice_mix(&v, big, NULL, 64, 1000, NULL);
    CHECK((v.pos >> 32) < 2);
}

static void test_spatial(void)
{
    rl_listener3d l; rl_source3d s; float g[2];
    rl_listener_defaults(&l); rl_source_defaults(&s);

    s.pos.z = 1; rl_spatialize(&l, &s, g, NULL);
    CHECK(NEAR(g[0], 1) && NEAR(g[1], 1));

    s.pos.x = 1; s.pos.z = 0; rl_spatialize(&l, &s, g, NULL);
    CHECK(NEAR(g[0], 0) && NEAR(g[1], 1));

    s.pos.x = -1; rl_spatialize(&l, &s, g, NULL);
    CHECK(NEAR(g[0], 1) && NEAR(g[1], 0));

    /* inverse distance: 2x min distance straight ahead -> 0.5 */
    s.pos.x = 0; s.pos.z = 2; rl_spatialize(&l, &s, g, NULL);
    CHECK(NEAR(g[0], 0.5f) && NEAR(g[1], 0.5f));

    /* rolloff 0 -> no attenuation */
    l.rolloff_factor = 0; rl_spatialize(&l, &s, g, NULL);
    CHECK(NEAR(g[0], 1));
    l.rolloff_factor = 1;

    /* listener turned to face +x: a source at +x is now in front */
    l.front.x = 1; l.front.z = 0;
    s.pos.x = 5; s.pos.z = 0; s.min_dist = 5;
    rl_spatialize(&l, &s, g, NULL);
    CHECK(NEAR(g[0], 1) && NEAR(g[1], 1));
    /* and a source at +z is to the listener's left */
    s.pos.x = 0; s.pos.z = 5; rl_spatialize(&l, &s, g, NULL);
    CHECK(NEAR(g[0], 1) && NEAR(g[1], 0));

    /* max distance clamp */
    rl_listener_defaults(&l); rl_source_defaults(&s);
    s.max_dist = 4; s.pos.z = 100; rl_spatialize(&l, &s, g, NULL);
    CHECK(NEAR(g[0], 0.25f));
    s.mute_at_max = 1; rl_spatialize(&l, &s, g, NULL);
    CHECK(g[0] == 0.0f);

    /* cone: source faces away from listener, outside volume -6 dB */
    rl_source_defaults(&s);
    s.pos.z = 1; s.cone_inside = 90; s.cone_outside = 180; s.cone_outside_volume = -600;
    s.cone_orient.z = 1; /* pointing away from listener at origin */
    rl_spatialize(&l, &s, g, NULL);
    CHECK(NEAR(g[0], 0.501187f));
    s.cone_orient.z = -1; /* pointing at listener */
    rl_spatialize(&l, &s, g, NULL);
    CHECK(NEAR(g[0], 1));

    /* disabled mode */
    s.mode = RL_DS3DMODE_DISABLE; s.pos.x = 100;
    rl_spatialize(&l, &s, g, NULL);
    CHECK(NEAR(g[0], 1) && NEAR(g[1], 1));
}

static void test_send(void)
{
    rl_voice v = make_voice(1);
    v.send_gain[0] = v.cur_send[0] = 0.5f;
    float out[20] = { 0 }, send[10] = { 0 };
    float *sb[RL_SENDS] = { send };
    rl_voice_mix(&v, out, sb, 10, 44100, NULL);
    CHECK(NEAR(send[4], 0.5f * 400 / 32768.0f));
    v.send_gain[0] = v.cur_send[0] = 0.0f;
    memset(send, 0, sizeof(send));
    rl_voice_mix(&v, out, sb, 10, 44100, NULL);
    CHECK(send[3] == 0.0f);
}

/* EAX 3 reverb panning: a reverb panned fully right ends up louder on the right */
static double pan_side_ratio(float angle, float spread)
{
    const uint32_t rate = 48000, frames = rate;
    rl_reverb r;
    rl_reverb_init(&r, rate);
    alrv_props e;
    alrv_props_default(&e);
    alrv_props_from_eax1(&e, 0, 1.0f, 1.5f, 1.0f);
    e.reflections_pan[0] = e.reverb_pan[0] = angle;
    e.reflections_pan[1] = e.reverb_pan[1] = spread;
    rl_reverb_set_props(&r, &e);
    float *in = calloc(frames, sizeof(float)), *out = calloc(frames * 2, sizeof(float));
    in[200] = 1.0f;
    rl_reverb_process(&r, in, out, frames);
    double el = 0, er = 0;
    for (uint32_t i = 0; i < frames; i++) { el += out[2 * i] * out[2 * i]; er += out[2 * i + 1] * out[2 * i + 1]; }
    free(in); free(out); rl_reverb_free(&r);
    return 10 * log10(er / el);
}

/* a reverb whose pan turns every 100 ms (Condemned, F.E.A.R. steer a slot's reverb at a talking source as the camera
 * turns): the output must not step at the updates.  Second differences of the output at the updates against the
 * rest, with a steady tone in */
static void test_reverb_pan_turning(void)
{
    const uint32_t rate = 48000, blk = 480;
    rl_reverb r;
    rl_reverb_init(&r, rate);
    alrv_props e;
    alrv_props_default(&e);
    e.room = 0.3162f;
    rl_reverb_set_props(&r, &e);
    float in[480], out[960];
    double prev[2][2] = { { 0 } }, at_upd = 0, rest = 0;
    for (uint32_t b = 0; b < 200; b++) {
        if (b >= 50 && b % 10 == 0) {
            e.reflections_pan[0] = e.reverb_pan[0] = (float)(b / 10) * 20.0f;
            e.reflections_pan[1] = e.reverb_pan[1] = 0.0f;
            rl_reverb_set_props(&r, &e);
        }
        for (uint32_t i = 0; i < blk; i++) in[i] = 0.3f * sinf((float)(b * blk + i) * 2.0f * 3.14159265f * 220.0f / rate);
        memset(out, 0, sizeof(out));
        rl_reverb_process(&r, in, out, blk);
        for (uint32_t i = 0; i < blk; i++) for (int c = 0; c < 2; c++) {
            double x = out[2 * i + c], d2 = fabs(x - 2 * prev[c][1] + prev[c][0]);
            prev[c][0] = prev[c][1]; prev[c][1] = x;
            if (b < 60) continue;
            if (b % 10 == 0 && i < 64) { if (d2 > at_upd) at_upd = d2; } else if (d2 > rest) rest = d2;
        }
    }
    rl_reverb_free(&r);
    printf("     reverb pan turning: second difference at the updates %.5f, elsewhere %.5f\n", at_upd, rest);
    CHECK(at_upd < 2.0 * rest && rest < 0.002);   /* (and no zipper from the ramp itself) */
}

static void test_reverb_pan(void)
{
    double c = pan_side_ratio(0, 1), right = pan_side_ratio(90, 0), left = pan_side_ratio(-90, 0);
    printf("     reverb pan: R/L centre %.1f dB, panned right %.1f dB, panned left %.1f dB\n", c, right, left);
    CHECK(fabs(c) < 1.0 && right > 3.0 && left < -3.0);
}

/* a NaN or infinite pan in ALLPARAMETERS (a game's 0 / 0) is no pan, and leaves nothing behind */
static void test_reverb_bad_pan(void)
{
    static const float bad[2] = { NAN, INFINITY };
    for (int k = 0; k < 2; k++) {
        rl_reverb r;
        eax3_listener l;
        alrv_props p;
        memset(&l, 0, sizeof(l));
        eax3l_reset(&l);
        alrv_props_default(&p);
        rl_reverb_init(&r, 48000);
        eax3_reverb all = l.p;
        all.reverb_pan[0] = bad[k]; all.reflections_pan[2] = -bad[k];
        CHECK(eax3l_set(&l, EAX3L_ALL, &all, sizeof(all)) == EAX_OK);
        eax3l_apply(&l, &p);
        CHECK(p.reverb_pan[0] == 0.0f && p.reverb_pan[1] == 1.0f);
        CHECK(p.reflections_pan[0] == 0.0f && p.reflections_pan[1] == 1.0f);
        rl_reverb_set_props(&r, &p);
        static float in[4800], out[9600];
        for (int i = 0; i < 4800; i++) in[i] = (float)(i * 7919 % 1000) / 1000.0f - 0.5f;
        double e = 0;
        for (int b = 0; b < 4; b++) {
            memset(out, 0, sizeof(out));
            rl_reverb_process(&r, in, out, 4800);
            for (int i = 0; i < 9600; i++) e += (double)out[i] * out[i];
        }
        CHECK(e > 0.0 && e < 1e6);
        rl_reverb_free(&r);
    }
}

/* an HF reference past half the output rate filters as half the rate does (at the rate itself the reverb was silent) */
static void test_reverb_hf_reference(void)
{
    alrv_props e;
    alrv_params a, b;
    alrv_props_default(&e);
    e.hf_ref = 5512.5f; alrv_compute_params(&a, &e, 11025);
    e.hf_ref = 11025.0f; alrv_compute_params(&b, &e, 11025);
    CHECK(a.in_lp_f == 0.5f && !memcmp(&a, &b, sizeof(a)));
}

/* ---- resampler quality ---- */
static float rs_src[96000];
/* level (dB re full scale) of frequency f in x (Hann-windowed single-bin DFT) */
static double tone_db(const float *x, int n, double f, double rate)
{
    double re = 0, im = 0, wsum = 0;
    for (int i = 0; i < n; i++) {
        double w = 0.5 - 0.5 * cos(2 * M_PI * i / (n - 1));
        re += w * x[i] * cos(2 * M_PI * f * i / rate); im += w * x[i] * sin(2 * M_PI * f * i / rate);
        wsum += w;
    }
    return 20 * log10(2 * sqrt(re * re + im * im) / wsum + 1e-20);
}
/* play a looping float tone (amplitude 0.5) at src_rate * pitch into out_rate; left channel out */
static void rs_play(int interp, double f, uint32_t src_rate, float pitch, uint32_t out_rate, float *outl, int n)
{
    int len = (int)src_rate;   /* one second, integer periods for integer f -> seamless loop */
    for (int i = 0; i < len; i++) rs_src[i] = (float)(0.5 * sin(2 * M_PI * f * i / src_rate));
    rl_voice v; memset(&v, 0, sizeof(v));
    v.data = (const uint8_t *)rs_src; v.size = len * 4; v.channels = 1; v.block = 4; v.sfmt = RL_F32;
    v.rate = src_rate; v.pitch = pitch; v.looping = 1; v.interp = interp;
    v.gain[0] = v.gain[1] = 1.0f;
    rl_voice_start(&v);
    static float out[2 * 65536];
    memset(out, 0, sizeof(out));
    rl_voice_mix(&v, out, NULL, (uint32_t)n, out_rate, NULL);
    for (int i = 0; i < n; i++) outl[i] = out[2 * i];
}
static void test_resampler_quality(void)
{
    static float y[65536];
    const int n = 32768;
    double r[2][4];
    for (int m = 0; m < 2; m++) {
        /* 22.05k -> 48k, 9 kHz tone: wanted level and its image at 22050 - 9000 */
        rs_play(m, 9000, 22050, 1.0f, 48000, y, n);
        r[m][0] = tone_db(y, n, 9000, 48000);
        r[m][1] = tone_db(y, n, 13050, 48000) - r[m][0];
        /* 22.05k -> 48k, 3 kHz tone: passband level and image at 19050 */
        rs_play(m, 3000, 22050, 1.0f, 48000, y, n);
        r[m][2] = tone_db(y, n, 19050, 48000) - tone_db(y, n, 3000, 48000);
        /* 44.1k source pitched up 2x into 48k: an 18 kHz tone becomes 36 kHz (above Nyquist), the
         * alias lands at 12 kHz */
        rs_play(m, 18000, 44100, 2.0f, 48000, y, n);
        r[m][3] = tone_db(y, n, 12000, 48000) + 6.02;   /* re the tone's level */
    }
    printf("     resampler (linear -> sinc): 9 kHz@22k level %.1f -> %.1f dB, its image %.1f -> %.1f dB,\n"
           "       3 kHz image %.1f -> %.1f dB, alias when pitched up %.1f -> %.1f dB\n",
           r[0][0] + 6.02, r[1][0] + 6.02, r[0][1], r[1][1], r[0][2], r[1][2], r[0][3], r[1][3]);
    CHECK(r[1][1] < -70 && r[1][2] < -70 && r[1][3] < -70);
    CHECK(fabs(r[1][0] + 6.02) < 1.0);              /* 9 kHz (0.82 of Nyquist) within 1 dB */

    /* RL_INTERP_SINC_XP, midisynth=xp's (Windows XP's kmixer at its best quality: XP's MIDI synth's 22050 Hz flat
     * to 10 kHz, -3.3 dB at 10.5 kHz, -15 dB at its Nyquist frequency).  Played faster than the output rate it is
     * RL_INTERP_SINC's, so the pitched-up alias stays as low */
    static const double xf[] = { 3000, 9000, 10000, 10500, 11000 }, xk[] = { 0.0, 0.0, -0.2, -3.3, -13.0 };
    double xr[5], ximg = 0;
    for (int k = 0; k < 5; k++) {
        rs_play(RL_INTERP_SINC_XP, xf[k], 22050, 1.0f, 44100, y, n);
        xr[k] = tone_db(y, n, xf[k], 44100) + 6.02;
        if (k == 1) ximg = tone_db(y, n, 22050 - xf[k], 44100) + 6.02 - xr[k];
    }
    rs_play(RL_INTERP_SINC_XP, 18000, 44100, 2.0f, 48000, y, n);
    const double xalias = tone_db(y, n, 12000, 48000) + 6.02;
    printf("     resampler (XP's): 3, 9, 10, 10.5, 11 kHz@22k %.1f %.1f %.1f %.1f %.1f dB, 9 kHz image %.1f dB, "
           "alias %.1f dB\n", xr[0], xr[1], xr[2], xr[3], xr[4], ximg, xalias);
    for (int k = 0; k < 4; k++) CHECK(fabs(xr[k] - xk[k]) < 0.5);
    CHECK(xr[4] < -10 && xr[4] > -17);              /* (kmixer: -15 at 11025) */
    CHECK(ximg < -90 && xalias < -70);

    /* RL_INTERP_BRIGHT, resampler=bright: an 11025 Hz sound's own tones as sinc's, their images as linear's; pitched up
     * past the output rate, sinc's */
    static const double bf[] = { 500, 3000, 4000, 4500 };
    for (int k = 0; k < 4; k++) {
        double lv[3][2];
        static const int m3[3] = { RL_INTERP_LINEAR, RL_INTERP_SINC, RL_INTERP_BRIGHT };
        for (int m = 0; m < 3; m++) {
            rs_play(m3[m], bf[k], 11025, 1.0f, 48000, y, n);
            lv[m][0] = tone_db(y, n, bf[k], 48000) + 6.02;
            lv[m][1] = tone_db(y, n, 11025 - bf[k], 48000) + 6.02;
        }
        printf("     resampler (bright): %.0f Hz@11k %.2f dB (sinc %.2f), its image %.1f dB (linear %.1f)\n", bf[k], lv[2][0], lv[1][0], lv[2][1], lv[0][1]);
        CHECK(fabs(lv[2][0] - lv[1][0]) < 0.4 && fabs(lv[2][1] - lv[0][1]) < 1.0);
    }
    static uint8_t mute[1000];
    memset(mute, 128, sizeof(mute));
    rl_voice q; memset(&q, 0, sizeof(q));               /* 8-bit silence is silent: every phase's weights sum to 1 */
    q.data = mute; q.size = 1000; q.channels = 1; q.block = 1; q.sfmt = RL_U8; q.rate = 11025; q.looping = 1; q.interp = RL_INTERP_BRIGHT;
    q.gain[0] = q.gain[1] = 1.0f;
    rl_voice_start(&q);
    float qo[2 * 2000] = { 0 }, qm = 0;
    rl_voice_mix(&q, qo, NULL, 2000, 48000, NULL);
    for (int i = 0; i < 4000; i++) qm = fmaxf(qm, fabsf(qo[i]));
    CHECK(qm < 1e-6f);
    rs_play(RL_INTERP_BRIGHT, 18000, 44100, 2.0f, 48000, y, n);
    CHECK(tone_db(y, n, 12000, 48000) + 6.02 < -70);

    /* RL_INTERP_ALCHEMY against what ALchemy 2.4.2.1 plays (Windows 11, tests/dsprobe.c rates and out): tones' levels re a
     * sound of the output's rate, 0.5 dB down for each rate on the way up; no image of a 22050 or 44100 Hz sound, and one
     * of an 11025 Hz sound below 11025 Hz only */
    static const struct { double f; uint32_t rate, out; double db; } am[] = {
        { 1000, 11025, 48000, -1.0 }, { 4000, 11025, 48000, -3.0 }, { 1000, 22050, 48000, -1.0 }, { 8000, 22050, 48000, -1.0 },
        { 1000, 44100, 48000, -0.5 }, { 10000, 44100, 48000, -0.5 }, { 18000, 44100, 48000, -0.4 }, { 15000, 48000, 48000, 0.0 },
        { 10000, 96000, 48000, 0.0 }, { 1000, 11025, 44100, -0.5 }, { 1000, 11025, 96000, -1.5 }, { 1000, 44100, 96000, -1.0 },
        { 1000, 48000, 96000, -0.5 }, { 1000, 22050, 192000, -2.0 }, { 1000, 44100, 192000, -1.5 }, { 1000, 48000, 192000, -1.0 } };
    for (unsigned k = 0; k < sizeof(am) / sizeof(*am); k++) {
        rs_play(RL_INTERP_ALCHEMY, am[k].f, am[k].rate, 1.0f, am[k].out, y, n);
        const double d = tone_db(y, n, am[k].f, am[k].out) + 6.02, im = tone_db(y, n, am[k].rate - am[k].f, am[k].out) + 6.02;
        if (fabs(d - am[k].db) > 0.15) printf("     alchemy: %.0f Hz@%u to %u: %.2f dB, ALchemy's %.1f\n", am[k].f, am[k].rate, am[k].out, d, am[k].db);
        CHECK(fabs(d - am[k].db) <= 0.15);
        if (am[k].rate == 22050 || (am[k].rate == 44100 && am[k].rate - am[k].f < am[k].out / 2)) CHECK(im < -85);
    }
    {   /* by its own rate, also where the one it is played at is the output's to the hertz (then it could be copied) */
        static float cs[4800], co[2 * 9600];
        for (int i = 0; i < 4800; i++) cs[i] = 0.5f * (float)sin(2 * M_PI * i / 48.0);
        double cl[3];
        for (int k = 0; k < 3; k++) {
            rl_voice c; memset(&c, 0, sizeof(c));
            c.data = (const uint8_t *)cs; c.size = sizeof(cs); c.channels = 1; c.block = 4; c.sfmt = RL_F32; c.own_rate = 22050;
            c.rate = 47990 + 10 * k; c.looping = 1; c.interp = RL_INTERP_ALCHEMY; c.gain[0] = c.gain[1] = 1.0f;
            rl_voice_start(&c);
            memset(co, 0, sizeof(co));
            rl_voice_mix(&c, co, NULL, 9600, 48000, NULL);
            double sum = 0;
            for (int i = 4800; i < 9600; i++) sum += (double)co[2 * i] * co[2 * i];
            cl[k] = 10 * log10(sum / 4800 / 0.125);
        }
        CHECK(fabs(cl[1] + 1.0) < 0.05 && fabs(cl[0] - cl[1]) < 0.02 && fabs(cl[2] - cl[1]) < 0.02);
    }
    double ai[2];
    rs_play(RL_INTERP_ALCHEMY, 4000, 11025, 1.0f, 48000, y, n);
    ai[0] = tone_db(y, n, 7025, 48000) + 6.02; ai[1] = tone_db(y, n, 15025, 48000) + 6.02;
    printf("     resampler (alchemy): 4 kHz@11k's images %.1f dB at 7 kHz, %.1f dB at 15 kHz\n", ai[0], ai[1]);
    CHECK(ai[0] > -20 && ai[0] < -8 && ai[1] < -85);
    {   /* in blocks of any size it plays the same, a jump and the end of a one-shot too, and 8-bit silence is silent */
        static uint8_t sb[2 * 3000];
        static float o[2][2 * 9000];
        static const uint32_t rates[] = { 8000, 11025, 16000, 22050, 32000, 44100, 48000, 96000 };
        for (unsigned r = 0; r < 8; r++) for (int loop = 0; loop < 2; loop++) for (int c = 1; c <= 2; c++) for (int sp = 0; sp < 3; sp++) {
            for (int i = 0; i < 6000; i++) sb[i] = (uint8_t)(rand() >> 7);
            for (int w = 0; w < 2; w++) {
                rl_voice t; memset(&t, 0, sizeof(t));
                t.data = sb; t.size = 3000 * c; t.channels = c; t.block = c; t.sfmt = RL_U8; t.own_rate = rates[r]; t.interp = RL_INTERP_ALCHEMY;
                t.rate = sp ? rates[r] * (sp == 1 ? 3 : 1) / (sp == 1 ? 2 : 7) : rates[r]; t.pitch = sp == 2 ? 1.1f : 0.0f; t.looping = loop;
                t.gain[0] = t.gain[1] = 1.0f;
                rl_voice_start(&t);
                memset(o[w], 0, sizeof(o[w]));
                for (uint32_t at = 0; at < 9000; ) {
                    uint32_t m = w ? 1 + (uint32_t)rand() % 700 : 480;
                    if (at < 960 && at + m > 960) m = 960 - at;
                    if (m > 9000 - at) m = 9000 - at;
                    if (at == 960) rl_voice_jump(&t, 1234ull << 32);
                    rl_voice_mix(&t, o[w] + 2 * at, NULL, m, 48000, NULL);
                    at += m;
                }
            }
            float most = 0;             /* (not to the bit: where a block starts is rounded to 2^-32 of a frame) */
            for (int i = 0; i < 2 * 9000; i++) most = fmaxf(most, fabsf(o[0][i] - o[1][i]));
            if (most > 2e-5f) printf("     alchemy: %u Hz, %d channels, loop %d, speed %d: blocks %.6f apart\n", rates[r], c, loop, sp, most);
            CHECK(most <= 2e-5f);
        }
        memset(sb, 128, sizeof(sb));
        q.data = sb; q.size = 1000; q.pos = 0; q.interp = RL_INTERP_ALCHEMY;
        memset(qo, 0, sizeof(qo)); qm = 0;
        rl_voice_mix(&q, qo, NULL, 2000, 48000, NULL);
        for (int i = 0; i < 4000; i++) qm = fmaxf(qm, fabsf(qo[i]));
        CHECK(qm < 1e-6f);
    }

    /* DC passes exactly at any phase; same-rate playback is a bit-exact copy */
    for (int i = 0; i < 1000; i++) rs_src[i] = 0.25f;
    rl_voice v; memset(&v, 0, sizeof(v));
    v.data = (const uint8_t *)rs_src; v.size = 4000; v.channels = 1; v.block = 4; v.sfmt = RL_F32;
    v.rate = 30001; v.looping = 1; v.interp = RL_INTERP_SINC; v.gain[0] = v.gain[1] = 1.0f;
    rl_voice_start(&v);
    float out[2 * 500] = { 0 };
    rl_voice_mix(&v, out, NULL, 500, 48000, NULL);
    float maxerr = 0;
    for (int i = 0; i < 500; i++) maxerr = fmaxf(maxerr, fabsf(out[2 * i] - 0.25f));
    CHECK(maxerr < 1e-6f);
    for (int i = 0; i < 1000; i++) rs_src[i] = (float)sin(i * 0.37);
    v.rate = 48000; v.pos = 0;
    memset(out, 0, sizeof(out));
    rl_voice_mix(&v, out, NULL, 500, 48000, NULL);
    int exact = 1;
    for (int i = 0; i < 500; i++) if (out[2 * i] != rs_src[i]) exact = 0;
    CHECK(exact);
}

/* Doppler (ALchemy's formula) and the voice pitch it drives */
static void test_doppler(void)
{
    rl_listener3d l; rl_source3d s;
    rl_listener_defaults(&l); rl_source_defaults(&s);
    s.pos.z = 10;
    CHECK(rl_spatial_doppler(&l, &s, 1.0f) == 1.0f);           /* nothing moves */
    s.vel.z = -34.238f;                                         /* approaching at c/10 */
    float up = rl_spatial_doppler(&l, &s, 1.0f);
    s.vel.z = 34.238f;                                          /* receding */
    float down = rl_spatial_doppler(&l, &s, 1.0f);
    printf("     doppler: approaching %.4f (want %.4f), receding %.4f (want %.4f)\n", up, 1 / 0.9, down, 1 / 1.1);
    CHECK(fabsf(up - 1.0f / 0.9f) < 1e-4f && fabsf(down - 1.0f / 1.1f) < 1e-4f);
    CHECK(rl_spatial_doppler(&l, &s, 0.0f) == 1.0f);           /* factor 0 turns it off */
    s.vel.z = 0; s.vel.x = 50;                                  /* moving sideways: no shift */
    CHECK(rl_spatial_doppler(&l, &s, 1.0f) == 1.0f);
    s.vel.x = 0; l.vel.z = 34.238f;                             /* listener moving towards the source */
    CHECK(fabsf(rl_spatial_doppler(&l, &s, 1.0f) - 1.1f) < 1e-4f);
    s.mode = RL_DS3DMODE_DISABLE;
    CHECK(rl_spatial_doppler(&l, &s, 1.0f) == 1.0f);

    /* pitch 2 plays the data twice as fast */
    static int16_t data[1000];
    rl_voice v; memset(&v, 0, sizeof(v));
    v.data = (const uint8_t *)data; v.size = sizeof(data); v.channels = 1; v.block = 2; v.sfmt = RL_S16;
    v.rate = 22050; v.pitch = 2.0f; v.gain[0] = v.gain[1] = 1.0f;
    rl_voice_start(&v);
    float out[2 * 100];
    rl_voice_mix(&v, out, NULL, 100, 44100, NULL);
    CHECK((v.pos >> 32) == 100);
}

/* EAX HF damping: the low-pass on the direct path and on the send, run twice.  ALchemy fits one pass so that its *power*
 * response at the reference frequency equals the HF gain: the two together have that gain. */
static double tone_power(float lp_a, int on_send, double f, uint32_t rate)
{
    static int16_t sine[48000];
    for (int i = 0; i < 48000; i++) sine[i] = (int16_t)(16000 * sin(2 * M_PI * f * i / rate));
    rl_voice v; memset(&v, 0, sizeof(v));
    v.data = (const uint8_t *)sine; v.size = sizeof(sine); v.channels = 1; v.block = 2; v.sfmt = RL_S16;
    v.rate = rate; v.looping = 1;
    v.gain[0] = v.gain[1] = 1.0f; v.send_gain[0] = 1.0f;
    v.lp_a = on_send ? 1.0f : lp_a; v.send_lp_a[0] = on_send ? lp_a : 1.0f;
    rl_voice_start(&v);
    static float out[2 * 24000], send[24000];
    memset(out, 0, sizeof(out)); memset(send, 0, sizeof(send));
    float *sb[RL_SENDS] = { send };
    rl_voice_mix(&v, out, sb, 24000, rate, NULL);
    double e = 0;
    for (int i = 12000; i < 24000; i++) e += on_send ? (double)send[i] * send[i] : (double)out[2 * i] * out[2 * i];
    return e;
}

static void test_eax_lowpass(void)
{
    const uint32_t rate = 48000;
    float a = eax_lp_coef(0.1f, 5000.0f / rate);     /* -2000 mB at 5 kHz */
    CHECK(a > 0.0f && a < 1.0f);
    CHECK(eax_lp_coef(1.0f, 5000.0f / rate) == 1.0f);
    for (int on_send = 0; on_send < 2; on_send++) {
        double ref = tone_power(1.0f, on_send, 5000, rate), hf = tone_power(a, on_send, 5000, rate);
        double lf = tone_power(a, on_send, 100, rate) / tone_power(1.0f, on_send, 100, rate);
        printf("     EAX low-pass (%s): power at 5 kHz %.3f (want 0.010), at 100 Hz %.3f\n",
               on_send ? "send" : "direct", hf / ref, lf);
        CHECK(fabs(hf / ref - 0.01) < 0.001);
        CHECK(lf > 0.95);
        CHECK(tone_power(RL_LP_SHUT, on_send, 100, rate) == 0.0);       /* (a coefficient of 0: nothing gets through) */
    }
    /* shut and opened as it plays: what was heard dies away, and is back, within the ramp (5 ms) without a jump; the send,
     * open, plays on.  With two channels, and with four through their matrix */
    for (int mc = 0; mc < 2; mc++) {
        static float src[4800 * 4], out[2 * 960], send[960];
        for (int i = 0; i < 4800 * 4; i++) src[i] = 0.5f;
        rl_voice v; memset(&v, 0, sizeof(v));
        v.data = (const uint8_t *)src; v.sfmt = RL_F32; v.channels = mc ? 4 : 2; v.block = mc ? 16 : 8;
        v.size = 4800u * v.block; v.rate = 48000; v.looping = 1;
        v.gain[0] = v.gain[1] = v.send_gain[0] = 1.0f;
        v.lp_a = 0.4f; v.send_lp_a[0] = 0.4f;
        v.mc_on = mc; v.mc_lfe = -1;
        for (int c = 0; c < 2; c++) v.mc[c][c] = 1.0f;
        rl_voice_start(&v);
        float *sb[RL_SENDS] = { send };
        float last = 0.0f, slast = 0.0f, step = 0.0f;
        for (int part = 0; part < 7; part++) {
            memset(out, 0, sizeof(out)); memset(send, 0, sizeof(send));
            if (part) v.lp_a = part == 3 || part == 6 ? 1.0f : part == 5 ? 0.01f : RL_LP_SHUT;
            if (part == 2) v.send_lp_a[0] = RL_LP_SHUT;
            if (part == 3) v.send_lp_a[0] = 1.0f;
            if (mc) rl_voice_mix_n(&v, out, 2, sb, 960, 48000, NULL); else rl_voice_mix(&v, out, sb, 960, 48000, NULL);
            for (int i = 0; i < 960 && part; i++) {
                step = fmaxf(step, fmaxf(fabsf(out[2 * i] - last), fabsf(send[i] - slast)));
                last = out[2 * i]; slast = send[i];
            }
            last = out[2 * 959]; slast = send[959];
            if (part >= 3) {
                const float want = part == 4 ? 0.0f : 0.5f;
                CHECK(fabsf(out[2 * 959] - want) < (part == 5 ? 5e-3f : 1e-6f) && fabsf(send[959] - 0.5f) < 1e-6f);
                continue;
            }
            if (!part) { CHECK(fabsf(out[2 * 959] - 0.5f) < 1e-3f && fabsf(send[959] - 0.5f) < 1e-3f); continue; }
            if (part == 1) { CHECK(out[0] > 0.49f && fabsf(out[2 * 480]) < 5e-3f && fabsf(send[959] - 0.5f) < 1e-3f); }
            else { CHECK(fabsf(out[2 * 959]) < 1e-6f && send[0] > 0.49f && fabsf(send[480]) < 5e-3f); }
        }
        CHECK(step < 0.02f);
        /* muted for a while with its filter running, then heard with it shut: nothing of what it held */
        v.lp_a = v.send_lp_a[0] = 0.01f;
        for (int part = 0; part < 4; part++) {
            const float g = part == 1 || part == 2 ? 0.0f : 1.0f;
            v.gain[0] = v.gain[1] = v.send_gain[0] = g;
            if (part == 3) v.lp_a = v.send_lp_a[0] = RL_LP_SHUT;
            memset(out, 0, sizeof(out)); memset(send, 0, sizeof(send));
            if (mc) rl_voice_mix_n(&v, out, 2, sb, 960, 48000, NULL); else rl_voice_mix(&v, out, sb, 960, 48000, NULL);
            float most = 0.0f;
            for (int i = 0; i < 960; i++) most = fmaxf(most, fmaxf(fabsf(send[i]), mc ? 0.0f : fabsf(out[2 * i])));
            if (part == 3) CHECK(most == 0.0f);
        }
    }
}

/* a damped source of four channels played as two (positioned), then through its matrix, then as two again: each way has its
 * own filters, and what they held when it last went that way is not heard again */
static void test_eax_way(void)
{
    static float loud[4800 * 4], quiet[4800 * 4], out[2 * 960];
    for (int i = 0; i < 4800 * 4; i++) loud[i] = 0.5f;
    for (int way = 0; way < 2; way++) {
        rl_voice v; memset(&v, 0, sizeof(v));
        v.data = (const uint8_t *)loud; v.size = sizeof(loud); v.sfmt = RL_F32; v.channels = 4; v.block = 16; v.rate = 48000; v.looping = 1;
        v.playing = 1; v.pitch = 1.0f; v.gain[0] = v.gain[1] = 1.0f; v.mc_lfe = -1; v.lp_a = 0.01f;
        for (int c = 0; c < 4; c++) v.mc[c][c & 1] = 0.5f;
        for (int k = 0; k < RL_SENDS; k++) v.send_lp_a[k] = 1.0f;
        for (int part = 0; part < 3; part++) {
            if (part) v.data = (const uint8_t *)quiet;
            v.mc_on = (part == 1) != way;
            memset(out, 0, sizeof(out));
            rl_voice_mix_n(&v, out, 2, NULL, 960, 48000, NULL);
            float most = 0.0f;
            for (int i = 0; i < 1920; i++) most = fmaxf(most, fabsf(out[i]));
            if (part) CHECK(most == 0.0f); else CHECK(most > 0.4f);
        }
    }
}

/* A3D's damping is one pole (lp_once); a source of more than two channels that isn't positioned has each of them damped;
 * and one played in mono plays the mean of them, or (mono3d 2: ALchemy) the first */
static void test_damping_kinds(void)
{
    enum { N = 4800 };
    static float src[N * 4], out[N * 4], got[2][N * 2];
    for (int i = 0; i < N * 4; i++) src[i] = (float)sin(i * (0.01 + 0.3 * (i % 4))) * 0.5f;
    rl_voice v; memset(&v, 0, sizeof(v));
    v.data = (const uint8_t *)src; v.size = sizeof(src); v.channels = 4; v.block = 16; v.sfmt = RL_F32;
    v.rate = 48000; v.looping = 1; v.gain[0] = v.gain[1] = 1.0f; v.lp_a = 0.2f;
    v.mc_on = 1; v.mc_lfe = -1;
    for (int c = 0; c < 4; c++) v.mc[c][c] = 1.0f;
    rl_voice_start(&v);
    memset(out, 0, sizeof(out));
    rl_voice_mix_n(&v, out, 4, NULL, N, 48000, NULL);
    double worst = 0;
    for (int c = 0; c < 4; c++) {
        float z = 0, w = 0;
        for (int i = 0; i < N; i++) { z += 0.2f * (src[4 * i + c] - z); w += 0.2f * (z - w); worst = fmax(worst, fabs(out[4 * i + c] - w)); }
    }
    CHECK(worst < 1e-6);
    v.mc_on = 0; v.lp_once = 1;
    for (int k = 0; k < 2; k++) {
        v.mono3d = 1 + k; v.pos = 0; v.playing = 0;
        rl_voice_start(&v);
        memset(got[k], 0, sizeof(got[k]));
        rl_voice_mix(&v, got[k], NULL, N, 48000, NULL);
        float z = 0;
        worst = 0;
        for (int i = 0; i < N; i++) {
            const float *x = src + 4 * i;
            z += 0.2f * ((k ? x[0] : (x[0] + x[1] + x[2] + x[3]) / 4) - z);
            worst = fmax(worst, fmax(fabs(got[k][2 * i] - z), fabs(got[k][2 * i + 1] - z)));
        }
        CHECK(worst < 1e-6);
    }
    /* a filter that comes on while the voice plays goes on from what is heard */
    static float send[N];
    float *sb[RL_SENDS] = { send };
    for (int i = 0; i < N * 4; i++) src[i] = 0.5f;
    v.lp_once = 0; v.mono3d = 1; v.send_gain[0] = 1.0f;
    for (int mc = 0; mc < 2; mc++) {
        v.mc_on = mc; v.playing = 0; v.lp_a = v.send_lp_a[0] = 1.0f;
        rl_voice_start(&v);
        for (int k = 0; k < 2; k++) {
            memset(out, 0, sizeof(out)); memset(send, 0, sizeof(send));
            rl_voice_mix_n(&v, out, mc ? 4 : 2, sb, 480, 48000, NULL);
            v.lp_a = v.send_lp_a[0] = 0.05f;
        }
        worst = 0;
        for (int i = 0; i < 480; i++) worst = fmax(worst, fmax(fabs(out[(mc ? 4 : 2) * i] - 0.5), fabs(send[i] - 0.5)));
        CHECK(worst < 1e-5);
    }
}

/* energy of the reverb tail in a window starting at t seconds */
static double tail_energy(float decay, float t)
{
    const uint32_t rate = 48000, frames = rate * 3;
    rl_reverb r;
    rl_reverb_init(&r, rate);
    rl_reverb_set_eax1(&r, 0, 1.0f, decay, 1.0f);   /* damping 1.0 -> hf ratio 1.0: flat decay */
    float *in = calloc(frames, sizeof(float)), *out = calloc(frames * 2, sizeof(float));
    in[200] = 1.0f;          /* ALchemy fades the input in over the first 128 samples */
    rl_reverb_process(&r, in, out, frames);
    double e = 0;
    uint32_t s = (uint32_t)(t * rate), n = rate / 10;
    for (uint32_t i = s; i < s + n; i++) e += out[i * 2] * out[i * 2] + out[i * 2 + 1] * out[i * 2 + 1];
    free(in); free(out); rl_reverb_free(&r);
    return e;
}

/* ALchemy's damping conversion must reproduce its own EAX3 presets for each environment's
 * default EAX1 damping (that is how Creative fitted the constants). */
static void test_eax1_conversion(void)
{
    struct { int env; float hfr; int roomhf; } exp[] = {
        { 0, 0.83f, -100 }, { 7, 0.70f, -500 }, { 15, 0.54f, -3300 }, { 16, 0.67f, -800 }, { 19, 0.50f, -2000 },
    };
    for (unsigned i = 0; i < sizeof(exp) / sizeof(exp[0]); i++) {
        int e = exp[i].env;
        alrv_props p;
        alrv_props_default(&p);
        alrv_props_from_eax1(&p, (uint32_t)e, 1.0f, 1.0f, rl_eax1_presets[e].damping);
        float t = p.decay_hf;       /* (of a decay of 1 s: the ratio) */
        int rh = (int)lrintf(2000.0f * log10f(p.room_hf));
        printf("     env %2d: damping %.3f -> hfratio %.3f (preset %.2f), roomHF %d (preset %d)\n",
               e, rl_eax1_presets[e].damping, t, exp[i].hfr, rh, exp[i].roomhf);
        /* only generic and concert hall are fitted to land on the preset (verified); the rest is
         * simply what ALchemy computes */
        if (e == 0 || e == 7) {
            CHECK(fabsf(t - exp[i].hfr) < 0.015f);
            CHECK(abs(rh - exp[i].roomhf) <= 25);
        }
    }
}

/* a jump while playing crossfades instead of stepping */
static void test_declick(void)
{
    static int16_t sq[2000];
    for (int i = 0; i < 2000; i++) sq[i] = i < 1000 ? 16000 : -16000;
    rl_voice v; memset(&v, 0, sizeof(v));
    v.data = (const uint8_t *)sq; v.size = sizeof(sq); v.channels = 1; v.block = 2; v.sfmt = RL_S16;
    v.rate = 48000; v.looping = 1; v.gain[0] = v.gain[1] = 1.0f;
    rl_voice_start(&v);
    float out[400] = { 0 };
    rl_voice_mix(&v, out, NULL, 50, 48000, NULL);         /* inside the +16000 half */
    rl_voice_jump(&v, (uint64_t)1500 << 32);               /* jump into the -16000 half */
    rl_voice_mix(&v, out + 100, NULL, 150, 48000, NULL);
    float maxstep = 0.0f;
    for (int i = 1; i < 200; i++) { float d = fabsf(out[i * 2] - out[(i - 1) * 2]); if (d > maxstep) maxstep = d; }
    printf("     declick: largest sample step %.4f (raw jump would be 0.98)\n", maxstep);
    CHECK(maxstep < 0.05f);

    /* volume change ramps */
    rl_voice w = make_voice(1);
    for (int i = 0; i < 100; i++) pcm[i] = 16000;
    float o2[1000] = { 0 };
    w.gain[0] = w.gain[1] = 0.0f;               /* drop from 1.0 to 0.0 */
    rl_voice_mix(&w, o2, NULL, 400, 48000, NULL);
    CHECK(o2[0] > 0.4f && o2[2 * 120] > 0.0f && o2[2 * 239] < 0.01f && o2[2 * 300] == 0.0f);
}

static void test_reverb(void)
{
    /* 60 dB energy drop per decay time: compare windows 1 s apart for a 2 s decay -> ~30 dB */
    double e1 = tail_energy(2.0f, 0.5f), e2 = tail_energy(2.0f, 1.5f);
    double db = 10.0 * log10(e1 / e2);
    printf("     reverb: 2.0s decay, drop over 1s = %.1f dB (expect ~30)\n", db);
    CHECK(db > 24 && db < 36);
    /* longer decay -> more energy late */
    CHECK(tail_energy(5.0f, 1.5f) > tail_energy(1.0f, 1.5f) * 100);
    CHECK(rl_eax1_presets[15].decay == 3.145f && rl_eax1_presets[19].volume == 0.097f);
}

static void test_cmss_tail(void)
{
    enum { SR = 48000, SRC_N = 1000, BLK = 480 };
    int16_t src[SRC_N * 2];
    for (int i = 0; i < SRC_N; i++) {
        int16_t s = (int16_t)(16000.0 * sin(2.0 * M_PI * 440.0 * i / SR));
        src[2 * i] = s;
        src[2 * i + 1] = (int16_t)(-s);
    }
    rl_cmss3 *cmss = rl_cmss3_create(SR, 0x3, 1);
    rl_virt *virt = calloc(1, sizeof(*virt));
    CHECK(cmss && virt);
    if (!cmss || !virt) { rl_cmss3_destroy(cmss); free(virt); return; }
    rl_virt_init(virt, SR);

    rl_voice v;
    memset(&v, 0, sizeof(v));
    v.data = (const uint8_t *)src;
    v.size = sizeof(src);
    v.channels = 2;
    v.block = 4;
    v.sfmt = RL_S16;
    v.rate = SR;
    v.pitch = 1.0f;
    v.interp = RL_INTERP_LINEAR;
    v.gain[0] = v.gain[1] = 1.0f;
    v.lp_a = 1.0f;
    v.cmss = cmss;
    v.cmss_virt = virt;
    rl_voice_start(&v);

    /* 1. Natural end of a non-looping buffer: drains 2 * block frames of tail after ending */
    float out[BLK * 2];
    int done = 0;
    for (int k = 0; k < 3; k++) {
        memset(out, 0, sizeof(out));
        done = rl_voice_mix_n(&v, out, 2, NULL, BLK, SR, NULL);
        CHECK(!done);
    }
    uint32_t expect_calls = (2 * rl_cmss3_block(cmss) + BLK - 1) / BLK;
    CHECK(!v.playing && v.cmss_draining && v.cmss_tail == 2 * rl_cmss3_block(cmss));
    double tail_energy = 0.0;
    uint32_t drain_calls = 0;
    while (!done && drain_calls < 16) {
        memset(out, 0, sizeof(out));
        done = rl_voice_mix_n(&v, out, 2, NULL, BLK, SR, NULL);
        for (int i = 0; i < BLK * 2; i++) tail_energy += (double)out[i] * out[i];
        drain_calls++;
    }
    CHECK(done == 1 && v.cmss_tail == 0 && drain_calls == expect_calls && tail_energy > 1e-3);

    /* 2. Explicit Stop mid-playback also drains the full tail */
    v.pos = 0;
    rl_voice_start(&v);
    memset(out, 0, sizeof(out));
    CHECK(!rl_voice_mix_n(&v, out, 2, NULL, BLK, SR, NULL));
    v.playing = 0;
    tail_energy = 0.0;
    drain_calls = 0;
    done = 0;
    while (!done && drain_calls < 16) {
        memset(out, 0, sizeof(out));
        done = rl_voice_mix_n(&v, out, 2, NULL, BLK, SR, NULL);
        for (int i = 0; i < BLK * 2; i++) tail_energy += (double)out[i] * out[i];
        drain_calls++;
    }
    CHECK(done == 1 && v.cmss_tail == 0 && drain_calls == expect_calls && tail_energy > 1e-3);

    rl_virt_free(virt);
    free(virt);
    rl_cmss3_destroy(cmss);
}

/* a loop of 64 frames let run out just after it wrapped (the cursor, behind the sinc's taps, still before the wrap),
 * its end in the same mix: the last pass's notifications all fire */
static void test_notify_last_pass(void)
{
    rl_voice v = make_voice(1);
    rl_notify nt[3] = { { 20, (void *)1 }, { 100, (void *)2 }, { RL_NOTIFY_STOP, (void *)3 } };
    static float out[960];
    v.size = 128; v.rate = 22050; v.interp = RL_INTERP_SINC;
    v.notifies = nt; v.n_notifies = 3;
    int k = 0;
    do rl_voice_mix(&v, out, NULL, 480, 48000, sig);
    while (++k < 1000 && (uint32_t)(v.pos >> 32) >= v.hist);
    CHECK((uint32_t)(v.pos >> 32) < v.hist);
    memset(fired, 0, sizeof(fired));
    v.looping = 0;
    rl_voice_mix(&v, out, NULL, 480, 48000, sig);
    CHECK(!v.playing && fired[1] && fired[2] && fired[3] == 1);
}

static int not_finite(const float *x, int n)
{
    int bad = 0;
    for (int i = 0; i < n; i++) bad += !rl_isfinite_f(x[i]);
    return bad;
}
/* one bad sample in a float buffer: nothing of it stays, in the filters, the sends, CMSS-3D, or the filter's replay for
 * a voice back from silence.  With the fixes off it gets through, as it did */
static void test_bad_sample(void)
{
    static const uint32_t bits[4] = { 0x7fc00000u, 0x7f800000u, 0xff7fffffu, 0x7f000000u };
    enum { N = 4800 };
    static float data[N * 6], out[960], bus[480];
    for (int kind = 0; kind < 4; kind++)            /* mono, CMSS-3D, six channels, muted while it passes */
        for (int b = 0; b < 4; b++) {
            const int ch = kind == 1 ? 2 : kind == 2 ? 6 : 1;
            for (int i = 0; i < N * ch; i++) data[i] = 0.3f * sinf(i * 0.05f);
            memcpy(&data[1000 * ch], &bits[b], 4);
            rl_voice v = make_voice(1);
            v.data = (const uint8_t *)data; v.size = sizeof(float) * N * ch; v.channels = ch; v.block = 4 * ch; v.sfmt = RL_F32;
            v.rate = 44100; v.interp = RL_INTERP_SINC;
            v.lp_a = 0.4f; v.send_lp_a[0] = 0.3f; v.send_gain[0] = v.cur_send[0] = 0.5f;
            if (kind == 1) {
                v.cmss = rl_cmss3_create(48000, 0x33, 0);
                for (int k = 0; k < 12; k++) v.cmss_idx[k] = k < 2 ? k : -1;
            }
            v.mc_lfe = -1;
            if (kind == 2) { v.mc_on = 1; for (int k = 0; k < 6; k++) v.mc[k][k & 1] = 0.5f; }
            if (kind == 3) v.gain[0] = v.gain[1] = v.cur_gain[0] = v.cur_gain[1] = v.send_gain[0] = v.cur_send[0] = 0.0f;
            float *sends[RL_SENDS] = { bus }, most = 0.0f;
            int bad = 0;
            for (int k = 0; k < 20; k++) {
                if (kind == 3 && k == 3) v.gain[0] = v.gain[1] = 1.0f;
                memset(out, 0, sizeof(out)); memset(bus, 0, sizeof(bus));
                rl_voice_mix_n(&v, out, 2, sends, 480, 48000, NULL);
                bad += not_finite(out, 960) + not_finite(bus, 480);
                for (int i = 0; i < 960; i++) if (fabsf(out[i]) > most) most = fabsf(out[i]);
            }
            CHECK(!bad && most > 0.1f && most < 2.0f);
            rl_cmss3_destroy(v.cmss);
        }
    rl_voice v = make_voice(1);
    v.data = (const uint8_t *)data; v.size = sizeof(float) * N; v.block = 4; v.sfmt = RL_F32;
    memcpy(&data[10], &bits[0], 4);
    rl_mix_fixes = 0;
    rl_voice_mix(&v, out, NULL, 100, 44100, NULL);
    rl_mix_fixes = 1;
    CHECK(not_finite(out, 200) > 0);
}

static unsigned s_seed;
static int rnd(int n) { s_seed = s_seed * 1103515245u + 12345u; return (int)((s_seed >> 8) % (unsigned)n); }
/* the SSE2 loops (the HF filters together, the speakers' weights as they move) against the scalar ones, bit for bit */
static void test_sse2(void)
{
    static int16_t data[2 * 3000];
    static float o1[700 * 8], o2[700 * 8], b1[RL_SENDS][700], b2[RL_SENDS][700];
    s_seed = 99;
    int differ = 0;
    for (int i = 0; i < 6000; i++) data[i] = (int16_t)(rnd(60000) - 30000);
    for (int cs = 0; cs < 1500; cs++) {
        static const uint32_t layouts[4] = { 2, 4, 6, 8 };
        const uint32_t nout = layouts[cs & 3];
        rl_voice a = make_voice(rnd(4) != 0);
        a.playing = 0;
        a.data = (const uint8_t *)data; a.channels = 1 + rnd(2); a.block = 2 * a.channels; a.size = a.block * (20 + rnd(2900));
        a.rate = 8000 + rnd(60000); a.interp = rnd(2);
        a.mono3d = a.channels == 2 && rnd(2);
        a.lp_a = rnd(4) ? 0.05f + rnd(900) * 0.001f : 1.0f;
        for (int k = 0; k < RL_SENDS; k++) {
            a.send_lp_a[k] = rnd(3) ? 0.05f + rnd(900) * 0.001f : 1.0f;
            a.send_gain[k] = rnd(2) ? rnd(100) * 0.01f : 0.0f;
        }
        a.route_on = nout > 2;
        for (int k = 0; k < 3; k++) for (uint32_t c = 0; c < nout; c++) a.rt[k][c] = rnd(100) * 0.01f;
        rl_voice b = a;
        rl_voice_start(&a); ref_voice_start(&b);
        for (int bl = 0; bl < 10; bl++) {
            const int n = 1 + rnd(rnd(3) ? 700 : 9), rate = rnd(5) ? 48000 : 192000;
            if (rnd(2)) for (int k = 0; k < 3; k++) for (uint32_t c = 0; c < nout; c++) a.rt[k][c] = b.rt[k][c] = rnd(100) * 0.01f;
            if (rnd(2)) for (int k = 0; k < RL_SENDS; k++) a.send_gain[k] = b.send_gain[k] = rnd(2) ? rnd(100) * 0.01f : 0.0f;
            if (rnd(2)) a.gain[0] = b.gain[0] = rnd(100) * 0.01f;
            /* (one filter or all of them glide to another coefficient, shut or open) */
            for (int k = -1; k < RL_SENDS; k++) {
                if (rnd(3)) continue;
                const float c = !rnd(4) ? RL_LP_SHUT : rnd(4) ? 0.05f + rnd(900) * 0.001f : 1.0f;
                if (k < 0) a.lp_a = b.lp_a = c; else a.send_lp_a[k] = b.send_lp_a[k] = c;
            }
            float *s1[RL_SENDS], *s2[RL_SENDS];
            const int buses = rnd(RL_SENDS + 1);
            for (int k = 0; k < RL_SENDS; k++) { s1[k] = k < buses ? b1[k] : NULL; s2[k] = k < buses ? b2[k] : NULL; }
            memset(o1, 0, sizeof(o1)); memset(o2, 0, sizeof(o2)); memset(b1, 0, sizeof(b1)); memset(b2, 0, sizeof(b2));
            rl_voice_mix_n(&a, o1, nout, s1, n, rate, NULL);
            ref_voice_mix_n(&b, o2, nout, s2, n, rate, NULL);
            differ += memcmp(o1, o2, sizeof(o1)) || memcmp(b1, b2, sizeof(b1)) || memcmp(a.lp_z, b.lp_z, sizeof(a.lp_z)) ||
                      memcmp(a.send_z, b.send_z, sizeof(a.send_z)) || memcmp(a.rc, b.rc, sizeof(a.rc)) || a.pos != b.pos;
        }
    }
    CHECK(differ == 0);
}

int main(void)
{
    test_send();
    test_reverb_pan_turning();
    test_damping_kinds();
    test_eax_lowpass();
    test_eax_way();
    test_doppler();
    test_resampler_quality();
    test_reverb_pan();
    test_reverb_bad_pan();
    test_reverb_hf_reference();
    test_eax1_conversion();
    test_declick();
    test_reverb();
    test_gain();
    test_basic_mix();
    test_resample();
    test_notify_loop();
    test_one_shot_end();
    test_notify_last_pass();
    test_bad_sample();
    test_sse2();
    test_u8_stereo();
    test_spatial();
    test_mono3d();
    test_cmss_tail();
    if (fails) { printf("%d check(s) failed\n", fails); return 1; }
    printf("mixcore tests: all passed\n");
    return 0;
}
