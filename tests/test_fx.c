/* Compare reAL's EAX 4 effect DSP with ALchemy (records from tools/re/gen_fx_gt.py), fixes off.
 * usage: test_fx <effect> <file>
 *        test_fx --slot <effect> <file>    a slot's effect as its sounds come and go (gen_fxs_gt.py)
 *        test_fx --self    reAL's own: what a slot does with them, an idle chorus, and the fixes */
#include "../src/eax.h"
#include "../src/eax4dsp.h"
#include <emmintrin.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int rd(FILE *f, void *p, size_t n) { return fread(p, 1, n, f) == n; }

typedef struct { const char *name; void *st; void (*init)(void *, uint32_t); void (*props)(void *, const uint32_t *);
                 void (*process)(void *, float *const ch[2], uint32_t); } fx_api;

static float U2F(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }

static fx_distortion g_dist;
static void d_init(void *s, uint32_t r) { fxd_init(s, r); }
static void d_props(void *s, const uint32_t *p)
{ fxd_edge(s, U2F(p[0])); fxd_gain(s, (int32_t)p[1]); fxd_cutoff(s, U2F(p[2])); fxd_eq(s, U2F(p[3]), ((fx_distortion *)s)->bandwidth);
  fxd_eq(s, U2F(p[3]), U2F(p[4])); }
static void d_proc(void *s, float *const ch[2], uint32_t n) { fxd_process(s, ch[0], n); }

static fx_ringmod g_ring;
static void r_init(void *s, uint32_t r) { fxr_init(s, r); }
static void r_props(void *s, const uint32_t *p) { fxr_freq(s, U2F(p[0])); fxr_highpass(s, U2F(p[1])); fxr_waveform(s, p[2]); }
static void r_proc(void *s, float *const ch[2], uint32_t n) { fxr_process(s, ch[0], n); }

static fx_fshift g_fsh;
static void f_init(void *s, uint32_t r) { fxf_init(s, r); g_fsh.alchemy_bug = 1; }
static void f_props(void *s, const uint32_t *p) { fxf_freq(s, U2F(p[0])); fxf_dir(s, p[1], p[2]); }
static void f_proc(void *s, float *const ch[2], uint32_t n) { fxf_process(s, ch[0], NULL, n); }

static fx_agc g_agc;
static void a_init(void *s, uint32_t r) { fxa_init(s, r); g_agc.alchemy_bug = 1; }
static void a_props(void *s, const uint32_t *p) { fxa_onoff(s, p[0] != 0); }
static void a_proc(void *s, float *const ch[2], uint32_t n) { fxa_process(s, ch[0], n); }

static fx_eq g_eq;
static void e_init(void *s, uint32_t r) { fxe_init(s, r); }
static void e_props(void *s, const uint32_t *p)
{
    uint32_t d = p[10];
    if (d & 1) fxe_gain(s, 0, (int32_t)p[0]);
    if (d & 2) fxe_freq(s, 0, U2F(p[1]));
    if (d & 4) fxe_gain(s, 1, (int32_t)p[2]);
    if (d & 8) fxe_freq(s, 1, U2F(p[3]));
    if (d & 16) fxe_width(s, 1, U2F(p[4]));
    if (d & 32) fxe_gain(s, 2, (int32_t)p[5]);
    if (d & 64) fxe_freq(s, 2, U2F(p[6]));
    if (d & 128) fxe_width(s, 2, U2F(p[7]));
    if (d & 256) fxe_gain(s, 3, (int32_t)p[8]);
    if (d & 512) fxe_freq(s, 3, U2F(p[9]));
}
static void e_proc(void *s, float *const ch[2], uint32_t n) { fxe_process(s, ch[0], n); }

static fx_autowah g_aw;
static void w_init(void *s, uint32_t r) { fxw_init(s, r); }
static void w_props(void *s, const uint32_t *p)
{
    if (p[4] & 1) fxw_attack(s, U2F(p[0]));
    if (p[4] & 2) fxw_release(s, U2F(p[1]));
    if (p[4] & 4) fxw_resonance(s, (int32_t)p[2]);
    if (p[4] & 8) fxw_peak(s, (int32_t)p[3]);
}
static void w_proc(void *s, float *const ch[2], uint32_t n) { fxw_process(s, ch[0], n); }

static fx_echo g_echo;
static void o_init(void *s, uint32_t r) { fxo_free(s); fxo_init(s, r); }
static void o_props(void *s, const uint32_t *p)
{
    if (p[5] & 1) fxo_delay(s, U2F(p[0]));
    if (p[5] & 2) fxo_lrdelay(s, U2F(p[1]));
    if (p[5] & 4) fxo_damping(s, U2F(p[2]));
    if (p[5] & 8) fxo_feedback(s, U2F(p[3]));
    if (p[5] & 16) fxo_spread(s, U2F(p[4]));
}
static void o_proc(void *s, float *const ch[2], uint32_t n) { fxo_process(s, ch, n); }

static fx_chorus g_ch;
static void c_init(void *s, uint32_t r) { fxc_init(s, r); }
static void c_props(void *s, const uint32_t *p)
{
    if (p[6] & 1) fxc_waveform(s, p[0]);
    if (p[6] & 2) fxc_phase(s, (int32_t)p[1]);
    if (p[6] & 4) fxc_rate(s, U2F(p[2]));
    if (p[6] & 8) fxc_depth(s, U2F(p[3]));
    if (p[6] & 16) fxc_feedback(s, U2F(p[4]));
    if (p[6] & 32) fxc_delay(s, U2F(p[5]));
}
static void c_proc(void *s, float *const ch[2], uint32_t n) { fxc_process(s, ch, n); }

static fx_flanger g_fl;
static void l_init(void *s, uint32_t r) { fxl_init(s, r); }
static void l_props(void *s, const uint32_t *p)
{
    if (p[6] & 1) fxl_waveform(s, p[0]);
    if (p[6] & 2) fxl_phase(s, (int32_t)p[1]);
    if (p[6] & 4) fxl_rate(s, U2F(p[2]));
    if (p[6] & 8) fxl_depth(s, U2F(p[3]));
    if (p[6] & 16) fxl_feedback(s, U2F(p[4]));
    if (p[6] & 32) fxl_delay(s, U2F(p[5]));
}
static void l_proc(void *s, float *const ch[2], uint32_t n) { fxl_process(s, ch[0], NULL, n); }

static fx_pshift g_ps;
static void p_init(void *s, uint32_t r) { fxp_init(s, r, 1); }
static void p_props(void *s, const uint32_t *p)
{
    fx_pshift *x = s;
    fxp_set(s, p[2] & 1 ? (int32_t)p[0] : x->semis, p[2] & 2 ? (int32_t)p[1] : x->cents);
}
static void p_proc(void *s, float *const ch[2], uint32_t n) { fxp_process(s, ch[0], n); }

static fx_vmorph g_vm;
static void v_init(void *s, uint32_t r) { fxv_init(s, r, 1); fxv_reset(s); }
static void v_props(void *s, const uint32_t *p)
{
    if (p[6] & 1) fxv_phoneme_a(s, p[0]);
    if (p[6] & 2) fxv_coarse_a(s, (int32_t)p[1]);
    if (p[6] & 4) fxv_phoneme_b(s, p[2]);
    if (p[6] & 8) fxv_coarse_b(s, (int32_t)p[3]);
    if (p[6] & 16) fxv_waveform(s, p[4]);
    if (p[6] & 32) fxv_rate(s, U2F(p[5]));
}
static void v_proc(void *s, float *const ch[2], uint32_t n) { fxv_process(s, ch[0], n); }

/* ---- --self */
static float frand(void) { return (float)rand() / (float)RAND_MAX - 0.5f; }
static uint32_t F2U(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
#define SELF_BLOCK 700

/* what a slot does with the effects: with the fixes they play what was set from their first sound, and both sides'
 * properties; without, as ALchemy, they start with the sound (measured: tests/eaxprobe.c, fx) */
static double level(const float *x, int n) { double e = 0; for (int i = 0; i < n; i++) e += (double)x[i] * x[i]; return e / n; }
static int self_slot(void)
{
    enum { N = 480 };
    int bad = 0;
    for (int fixes = 0; fixes < 2; fixes++) {
        static float in[N], silence[N];
        const float *side[2] = { NULL, NULL };
        eax4dsp_fixes = fixes;
#define RUN(u, x, times) do { for (int t_ = 0; t_ < (times); t_++) sides = eax4fx_unit_process(u, x, side, N); } while (0)
        int sides = 0;
        for (int i = 0; i < N; i++) in[i] = 0.25f * sinf((float)i * 0.1308997f);       /* 1000 Hz, whole in a block */
        /* a distortion set before its first sound: what it plays with that and with its defaults */
        uint32_t p[16] = { 0 };
        double lv[3];
        for (int k = 0; k < 3; k++) {
            eax4fx_unit *u = eax4fx_unit_new(EAX4FX_DISTORTION, 48000);
            p[0] = F2U(0.2f); p[1] = (uint32_t)-2600; p[2] = F2U(8000); p[3] = p[4] = F2U(3600);
            if (k == 1) p[1] = 0;
            eax4fx_unit_props(u, p);
            eax4fx_unit_feed(u, 1);
            RUN(u, in, 100);
            if (k == 2) { p[1] = 0; eax4fx_unit_props(u, p); RUN(u, in, 300); }        /* (set while it is heard) */
            lv[k] = level(side[0], N);
            if (sides != 1 || side[0] != side[1]) { printf("FAIL distortion: %d sides\n", sides); bad++; }
            eax4fx_unit_free(u);
        }
        const double set = 10 * log10(lv[1] / lv[0]), later = 10 * log10(lv[2] / lv[0]);
        if (fabs(later - 26.0) > 1.0 || fabs(set - (fixes ? 26.0 : 0.0)) > 1.0) {
            printf("FAIL distortion, 26 dB more, fixes %d: %.1f dB set before the sound, %.1f after\n", fixes, set, later); bad++;
        }
        /* a frequency shifter's right side, and a flanger's: theirs with the fixes, the left one's without */
        eax4fx_unit *u = eax4fx_unit_new(EAX4FX_FREQSHIFTER, 48000);
        p[0] = F2U(200); p[1] = 2; p[2] = 1;
        eax4fx_unit_props(u, p); eax4fx_unit_feed(u, 1); RUN(u, in, 3);
        if (sides != 1 + fixes || memcmp(side[0], in, sizeof(in)) || !memcmp(side[1], in, sizeof(in)) != !fixes) {
            printf("FAIL frequency shifter, left off, fixes %d\n", fixes); bad++;
        }
        eax4fx_unit_free(u);
        for (int late = 0; late < 2; late++) {
            u = eax4fx_unit_new(EAX4FX_FLANGER, 48000);
            p[0] = 1; p[1] = 0; p[2] = F2U(5); p[3] = F2U(1); p[4] = F2U(-0.5f); p[5] = F2U(0.002f);
            if (late) { eax4fx_unit_props(u, p); eax4fx_unit_feed(u, 1); RUN(u, in, 50); }
            const float last = late ? side[1][N - 1] : 0.0f;
            p[1] = 180;
            eax4fx_unit_props(u, p); eax4fx_unit_feed(u, 1); RUN(u, in, 1);
            if (late && fabsf(side[1][0] - last) > 0.1f) { printf("FAIL flanger: a jump of %g\n", side[1][0] - last); bad++; }
            RUN(u, in, 50);
            if (sides != 1 + fixes) { printf("FAIL flanger with a phase, fixes %d: %d sides\n", fixes, sides); bad++; }
            eax4fx_unit_free(u);
        }
        /* an echo when its sounds have ended: it goes on, with the fixes off for 43 dB of it, and starts empty again */
        u = eax4fx_unit_new(EAX4FX_ECHO, 48000);
        p[0] = p[1] = F2U(0.1f); p[2] = p[3] = F2U(0.5f); p[4] = F2U(-1.0f);
        eax4fx_unit_props(u, p); eax4fx_unit_feed(u, 1); RUN(u, in, 100);
        eax4fx_unit_feed(u, 0);
        int blocks = 0;
        while (blocks < 1000) { RUN(u, silence, 1); if (!sides) break; blocks++; }
        if (fixes ? blocks != 1000 : blocks != 103) { printf("FAIL echo: a tail of %d blocks, fixes %d\n", blocks, fixes); bad++; }
        eax4fx_unit_feed(u, 1); RUN(u, silence, 1);
        if (sides != 2 || (!fixes && level(side[0], N) != 0.0)) { printf("FAIL echo: not empty when it starts again\n"); bad++; }
        eax4fx_unit_free(u);
        /* (nothing sent yet: ALchemy's plays nothing) */
        u = eax4fx_unit_new(EAX4FX_CHORUS, 48000);
        RUN(u, silence, 1);
        if (sides != (fixes ? 2 : 0)) { printf("FAIL chorus with no sound, fixes %d: %d sides\n", fixes, sides); bad++; }
        eax4fx_unit_free(u);
    }
    return bad;
}

/* a chorus with nothing in it, which only moves its LFOs, against one that is worked out all the same */
static int self_chorus(void)
{
    static const uint32_t rates[] = { 8000, 48000, 384000 };
    const unsigned csr = _mm_getcsr();
    _mm_setcsr(csr | 0x8040);               /* (as the render thread: the feedback runs out to 0) */
    int bad = 0;
    for (int r = 0; r < 3; r++) for (int tri = 0; tri < 2; tri++) {
        static fx_chorus a, b;
        fxc_init(&a, rates[r]); fxc_init(&b, rates[r]);
        fxc_waveform(&a, (uint32_t)tri); fxc_waveform(&b, (uint32_t)tri);
        int differ = 0, idle = 0;
        for (int k = 0; k < 6000; k++) {
            static float ca[2][SELF_BLOCK], cb[2][SELF_BLOCK];
            float *pa[2] = { ca[0], ca[1] }, *pb[2] = { cb[0], cb[1] };
            const int n = 1 + rand() % SELF_BLOCK;
            for (int i = 0; i < n; i++) ca[0][i] = cb[0][i] = k % 3000 < 20 ? frand() : 0.0f;
            if (k == 2900) { fxc_delay(&a, 0.005f); fxc_delay(&b, 0.005f); fxc_feedback(&a, -0.5f); fxc_feedback(&b, -0.5f); }
            idle += a.zeros >= a.len;
            b.zeros = 0;
            fxc_process(&a, pa, (uint32_t)n); fxc_process(&b, pb, (uint32_t)n);
            for (int i = 0; i < n; i++) if (ca[0][i] != cb[0][i] || ca[1][i] != cb[1][i]) { differ++; break; }
        }
        if (differ || a.osc[0].phase != b.osc[0].phase || a.osc[1].phase != b.osc[1].phase || a.wp != b.wp || idle < 1000) {
            printf("FAIL idle chorus at %u Hz: %d blocks differ, idle in %d\n", rates[r], differ, idle);
            bad++;
        }
        fxc_free(&a); fxc_free(&b);
    }
    _mm_setcsr(csr);
    return bad;
}

/* the fixes: a new pitch is taken at once, without a jump; a distortion band as wide as the rate leaves no offset
 * (but for the effect's own, of 1e-8 into its shaper) */
static int self_fixes(void)
{
    int bad = 0;
    static float l[48000];
    static const struct { int semis, cents, to; } pt[] = { { 0, 1, 12 }, { 0, -1, -12 }, { 0, 0, 7 }, { 0, 0, -7 } };
    for (int k = 0; k < 4; k++) {
        static fx_pshift p;
        fxp_init(&p, 48000, 0);
        fxp_set(&p, pt[k].semis, pt[k].cents);
        p.rate = p.rate_new; p.win_inc = p.win_new;         /* (as a slot starts it) */
        for (int i = 0; i < 48000; i++) l[i] = sinf((float)i * 0.0261799f);        /* 200 Hz */
        fxp_process(&p, l, 48000);
        const float last = l[47999];
        fxp_set(&p, pt[k].to, 0);
        for (int i = 0; i < 48000; i++) l[i] = sinf((float)i * 0.0261799f);
        fxp_process(&p, l, 48000);
        float jump = fabsf(l[0] - last);
        for (int i = 1; i < 48000; i++) if (fabsf(l[i] - l[i - 1]) > jump) jump = fabsf(l[i] - l[i - 1]);
        if (p.rate != p.rate_new || jump > 0.06f) {
            printf("FAIL pitch from %+d cents to %+d semitones: %s, largest step %.3f\n", pt[k].cents, pt[k].to,
                   p.rate != p.rate_new ? "not taken in a second" : "taken", jump);
            bad++;
        }
    }
    for (int k = 0; k < 2; k++) {
        const uint32_t rate = k ? 48000 : 44100;
        fxd_init(&g_dist, rate);
        fxd_eq(&g_dist, 1000.0f, 24000.0f);
        for (int i = 0; i < 48000; i++) l[i] = frand();
        fxd_process(&g_dist, l, 48000);
        double heard = 0;
        for (int i = 24000; i < 48000; i++) heard += (double)l[i] * l[i];
        memset(l, 0, sizeof(l));
        fxd_process(&g_dist, l, 48000);
        if (!(fabsf(l[47999]) < 2e-3f) || !(heard > 1.0)) {
            printf("FAIL distortion, bandwidth 24000 at %u Hz: %g left after a second, energy %g\n", rate, l[47999], heard);
            bad++;
        }
    }
    return bad;
}

static int self_test(void)
{
    int bad = self_slot();
    eax4dsp_fixes = 1;
    bad += self_chorus();
    bad += self_fixes();
    if (!bad) printf("test_fx --self: all passed\n");
    return bad != 0;
}

static int slot_test(const char *name, const char *file)
{
    static const struct { const char *name; int type; } fx[] = {
        { "distortion", EAX4FX_DISTORTION }, { "ringmod", EAX4FX_RINGMODULATOR }, { "fshift", EAX4FX_FREQSHIFTER },
        { "agc", EAX4FX_AGCCOMPRESSOR }, { "eq", EAX4FX_EQUALIZER }, { "autowah", EAX4FX_AUTOWAH }, { "echo", EAX4FX_ECHO },
        { "chorus", EAX4FX_CHORUS }, { "flanger", EAX4FX_FLANGER }, { "pshift", EAX4FX_PITCHSHIFTER }, { "vmorph", EAX4FX_VOCALMORPHER } };
    static float in[4096], want[2][4096];
    static const float none[4096];
    int k = 0, cases = 0, blocks = 0, bad = 0;
    while (k < 11 && strcmp(fx[k].name, name)) k++;
    FILE *f = fopen(file, "rb");
    if (k == 11 || !f) { fprintf(stderr, "no effect %s or no %s\n", name, file); return 2; }
    eax4dsp_fixes = 0;
    eax4fx_unit *u = NULL;
    double e = 0, all = 0, worst = 1e9;
    for (uint32_t kind, n; rd(f, &kind, 4) && rd(f, &n, 4); ) {
        if (kind == 0) {
            if (all > 0) worst = fmin(worst, 10 * log10(all / (e + 1e-30)));
            e = all = 0; cases++;
            eax4fx_unit_free(u);
            u = eax4fx_unit_new(fx[k].type, n);
        } else if (kind == 1) {
            uint32_t p[16] = { n };
            rd(f, p + 1, 60);
            eax4fx_unit_props(u, p);
        } else if (kind == 3) eax4fx_unit_feed(u, n == 3);
        else {
            rd(f, in, 4 * n); rd(f, want[0], 4 * n); rd(f, want[1], 4 * n);
            const float *side[2] = { none, none };
            if (!eax4fx_unit_process(u, in, side, n)) bad++;
            double b = 0;
            for (int c = 0; c < 2; c++) for (uint32_t i = 0; i < n; i++) {
                const double d = (double)side[c][i] - want[c][i];
                b += d * d; all += (double)want[c][i] * want[c][i];
            }
            if (getenv("FXDBG") && b > 1e-9) printf("  case %d block %d: %g\n", cases, blocks, b);
            e += b; blocks++;
        }
    }
    if (all > 0) worst = fmin(worst, 10 * log10(all / (e + 1e-30)));
    eax4fx_unit_free(u);
    fclose(f);
    bad |= !(worst > 60);
    printf("%s in a slot: %d cases, %d blocks: worst case %.1f dB%s\n", name, cases, blocks, worst, bad ? "  <-- BAD" : "");
    return bad != 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--self")) return self_test();
    if (argc == 4 && !strcmp(argv[1], "--slot")) return slot_test(argv[2], argv[3]);
    if (argc < 3) { fprintf(stderr, "usage: test_fx effect file\n"); return 2; }
    fx_api fx[] = { { "distortion", &g_dist, d_init, d_props, d_proc },
                    { "ringmod", &g_ring, r_init, r_props, r_proc },
                    { "fshift", &g_fsh, f_init, f_props, f_proc },
                    { "agc", &g_agc, a_init, a_props, a_proc },
                    { "eq", &g_eq, e_init, e_props, e_proc },
                    { "autowah", &g_aw, w_init, w_props, w_proc },
                    { "echo", &g_echo, o_init, o_props, o_proc },
                    { "chorus", &g_ch, c_init, c_props, c_proc },
                    { "flanger", &g_fl, l_init, l_props, l_proc },
                    { "pshift", &g_ps, p_init, p_props, p_proc },
                    { "vmorph", &g_vm, v_init, v_props, v_proc } };
    eax4dsp_fixes = 0;      /* ALchemy's behaviour (the bugs fixed with fixes on are compared as ALchemy's too) */
    fx_api *a = NULL;
    for (size_t i = 0; i < sizeof(fx) / sizeof(fx[0]); i++) if (!strcmp(fx[i].name, argv[1])) a = &fx[i];
    if (!a) { fprintf(stderr, "unknown effect\n"); return 2; }
    FILE *f = fopen(argv[2], "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", argv[2]); return 2; }
    uint32_t kind; double eref = 0, eerr = 0, worst = 1e9; int cases = 0, blocks = 0;
    double ce = 0, cr = 0; int nfirst = 0;
    static float in[2][4096], want[2][4096];
    while (rd(f, &kind, 4)) {
        if (kind == 0) {
            uint32_t rate; rd(f, &rate, 4);
            if (cases && cr > 0) { double s = 10 * log10(cr / (ce + 1e-30)); if (s < worst) worst = s; }
            ce = cr = 0; cases++;
            a->init(a->st, rate);
        } else if (kind == 1) {
            uint32_t p[16]; rd(f, p, 64); a->props(a->st, p);
        } else {
            uint32_t n; rd(f, &n, 4);
            rd(f, in[0], 4 * n); rd(f, want[0], 4 * n); rd(f, want[1], 4 * n);
            const int stereo = a->process == c_proc || a->process == o_proc;
            float *ch[2] = { in[0], stereo ? in[1] : NULL };        /* (a slot's bus has one channel) */
            float keep[2][8]; memcpy(keep[0], in[0], 32); memcpy(keep[1], in[1], 32);
            a->process(a->st, ch, n);
            if (!stereo) memcpy(in[1], in[0], 4 * n);
            if (getenv("FXDBG") && blocks < atoi(getenv("FXDBG")))
                for (int i = 0; i < 4; i++) printf("  blk %d i %d in %g -> got %g want %g\n", blocks, i, keep[0][i], in[0][i], want[0][i]);
            for (int c = 0; c < 2; c++) for (uint32_t i = 0; i < n; i++) {
                double d = (double)in[c][i] - want[c][i];
                eref += (double)want[c][i] * want[c][i]; eerr += d * d;
                cr += (double)want[c][i] * want[c][i]; ce += d * d;
            }
            if (getenv("FXFIRST")) {
                int shown = 0;
                for (uint32_t i = 0; i < n && shown < 3; i++) if (in[0][i] != want[0][i] || in[1][i] != want[1][i]) {
                    printf("  case %d blk %d i %u: got %.9g %.9g want %.9g %.9g\n", cases, blocks, i, in[0][i], in[1][i], want[0][i], want[1][i]);
                    shown++;
                }
                if (shown && atoi(getenv("FXFIRST")) <= ++nfirst) exit(1);
            }
            blocks++;
        }
    }
    if (cr > 0) { double s = 10 * log10(cr / (ce + 1e-30)); if (s < worst) worst = s; }
    double snr = 10 * log10(eref / (eerr + 1e-30));
    printf("%s: %d cases, %d blocks: SNR %.1f dB (worst case %.1f dB)%s\n", a->name, cases, blocks, snr, worst,
           worst < 60 ? "  <-- BAD" : "");
    return worst < 60;
}
