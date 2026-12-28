/* test_msynth <downloads.bin> <script> <reference.wav> [out.wav]
 * Replays a dmgt session (tools/dmgt: the download buffers Microsoft's dmusic.dll handed its synth, and the MIDI
 * script) through msynth and compares with what Microsoft's synth rendered. */
#include "../src/music/msynth.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* the same synth without SSE2 (tests/msynth_ref.c) */
msynth *ref_new(uint32_t rate, int voices, int groups, int stereo);
void ref_free(msynth *s);
int ref_download(msynth *s, const void *buf, uint32_t size, void **handle);
void ref_midi(msynth *s, int64_t t, const uint8_t *msg, uint32_t len, uint32_t group);
void ref_read(msynth *s, int16_t **bufs, const uint32_t *busids, const uint32_t *funcs, const int32_t *pitch,
              uint32_t nbuf, uint32_t frames);
void ref_set_fixes(msynth *s, uint32_t fixes);
void ref_set_gain(msynth *s, int32_t mb);

static void *readall(const char *p, long *n)
{
    FILE *f = fopen(p, "rb");
    if (!f) { perror(p); exit(2); }
    fseek(f, 0, SEEK_END); *n = ftell(f); fseek(f, 0, SEEK_SET);
    void *b = malloc(*n + 16);
    if (fread(b, 1, *n, f) != (size_t)*n) exit(2);
    fclose(f);
    return b;
}

/* MS_STATS: the running statistics (voices, lost notes, peak in dB) whenever they change, as dmgt's DMGT_STATS */
static void stats_line(msynth *s, uint32_t pos)
{
    static char last[128];
    msynth_stats st;
    char l[128];
    msynth_get_stats(s, &st);
    long peak = st.peak < 1 ? -96 : (long)(20.0 * log10(st.peak / 32768.0));
    sprintf(l, "00000000 valid 1f voices %u lost %u peak %ld", st.voices, st.lost, peak);
    if (strcmp(l, last)) { printf("stats at %u: %s\n", pos, l); strcpy(last, l); }
}

/* an instrument over the whole keyboard on one looped or one-shot wave of noise, 16 or 8 bits, with the low-pass or not */
enum { NLEN = 6000 };
static int noise_dl(int (*dl)(msynth *, const void *, uint32_t, void **), msynth *s, int bits, int loop, int filter, uint32_t rate)
{
    const uint32_t bytes = NLEN * bits / 8, wsz = 24 + 32 + 4 + bytes;
    uint8_t *b = calloc(1, wsz + 4);
    uint32_t *u = (uint32_t *)b, seed = 1;
    void *h;
    u[0] = 2; u[1] = 7; u[2] = 2; u[3] = wsz; u[4] = 24; u[5] = 56;
    u[8] = 1; *(uint16_t *)(b + 36) = 1; *(uint16_t *)(b + 38) = 1; u[10] = rate; *(uint16_t *)(b + 50) = (uint16_t)bits;
    u[14] = bytes;
    for (uint32_t i = 0; i < bytes; i++) b[60 + i] = (uint8_t)((seed = seed * 1103515245 + 12345) >> 16);
    int r = dl(s, b, wsz, &h);
    free(b);
    /* DMUS_INSTRUMENT, a region, DMUS_ARTICULATION2 and its connections (cutoff, resonance, vibrato) */
    uint32_t a[64] = { 3, 8, 4, 0, 32, 56, 128, 140 };
    uint8_t *q = (uint8_t *)a;
    a[9] = 1; a[10] = 2;
    q[56 + 2] = 127; q[56 + 6] = 127;
    a[14 + 7] = 1; a[14 + 8] = 7; a[14 + 9] = 20; q[56 + 0x28] = 60;
    if (loop) { a[14 + 13] = 1; a[14 + 14] = 16; a[14 + 16] = 100; a[14 + 17] = NLEN - 200; }
    a[32] = 3;
    a[35] = 8; a[36] = filter ? 3 : 1;
    static const uint16_t c[3][3] = { { 9, 0, 3 }, { 0, 0, 0x500 }, { 0, 0, 0x501 } };
    static const int32_t v[3] = { 50 << 16, 7000 << 16, 200 << 16 };
    for (int k = 0; k < 3; k++) { memcpy(a + 37 + 3 * k, c[k], 6); a[39 + 3 * k] = (uint32_t)v[k]; }
    a[3] = 140 + 8 + 12 * a[36];
    return r < 0 ? r : dl(s, a, a[3], &h);
}
static void noise_midi(void (*midi)(msynth *, int64_t, const uint8_t *, uint32_t, uint32_t), msynth *s, int range)
{
    const uint8_t m[][3] = { { 0xb0, 101, 0 }, { 0xb0, 100, 0 }, { 0xb0, 6, (uint8_t)range }, { 0xb0, 10, 30 }, { 0xb0, 91, 90 } };
    for (int k = 0; k < 5; k++) midi(s, 0, m[k], 3, 1);
    for (int k = 0; k < 24; k++) {
        const uint8_t on[3] = { 0x90, (uint8_t)(20 + k * 37 % 108), (uint8_t)(60 + k * 3) }, off[3] = { 0x80, on[1], 0 };
        const uint8_t bend[3] = { 0xe0, 0x7f, (uint8_t)(k * 29 % 128) }, up[3] = { 0xe0, 0x7f, 0x7f };
        midi(s, k * 700, on, 3, 1);
        midi(s, k * 700 + 5000, off, 3, 1);
        midi(s, k * 700 + 350, k % 5 ? bend : up, 3, 1);
    }
}
/* the SSE2 loops against the scalar ones, and steps past 32 bits (a wide bend on high notes: it read before the wave, which
 * the sanitizers see) */
static int sse2_and_steps(void)
{
    static const uint32_t ids[4] = { 0, 1, 0x40, 0x41 };
    static const int32_t pitch[4];
    int fails = 0;
    for (int c = 0; c < 96; c++) {
        const uint32_t nb = 1 + (c & 3), rate = c / 32 == 0 ? 11025 : c / 32 == 1 ? 22050 : 96000;
        const int bits = c & 4 ? 8 : 16, loop = (c >> 3) & 1, filter = (c >> 4) & 1;
        msynth *s = msynth_new(rate, 32, 1, 1), *r = ref_new(rate, 32, 1, 1);
        const uint32_t fixes = c % 5 ? MS_FIX_STEP : 0;
        msynth_set_fixes(s, fixes); ref_set_fixes(r, fixes);
        msynth_set_gain(s, 0); ref_set_gain(r, 0);
        const uint32_t wrate = c % 3 ? 44100 : 96000;
        if (noise_dl(msynth_download, s, bits, loop, filter, wrate) < 0 || noise_dl(ref_download, r, bits, loop, filter, wrate) < 0) fails++;
        noise_midi(msynth_midi, s, c % 7 * 21); noise_midi(ref_midi, r, c % 7 * 21);
        int peak = 0, diff = 0;
        for (int at = 0, n; at < 24000; at += n) {
            int16_t x[4][256], y[4][256], *bx[4] = { x[0], x[1], x[2], x[3] }, *by[4] = { y[0], y[1], y[2], y[3] };
            n = 1 + (at * 7 + c) % 256;
            memset(x, 0, sizeof(x)); memset(y, 0, sizeof(y));
            msynth_read(s, bx, ids, ids, pitch, nb, (uint32_t)n);
            ref_read(r, by, ids, ids, pitch, nb, (uint32_t)n);
            for (uint32_t b = 0; b < nb; b++) for (int i = 0; i < n; i++) if (abs(x[b][i]) > peak) peak = abs(x[b][i]);
            diff |= memcmp(x, y, sizeof(x)) != 0;
        }
        if (diff || peak < 500) { printf("FAIL msynth SSE2 case %d: %s, peak %d\n", c, diff ? "differs" : "same", peak); fails++; }
        msynth_free(s); ref_free(r);
    }
    return fails;
}

/* what a port's Activate uses (dm_host_activate): the peak of n frames of the left bus */
static int peak_of(msynth *s, uint32_t n)
{
    static const uint32_t ids[2] = { 0, 1 };
    static const int32_t pitch[2];
    int peak = 0;
    for (uint32_t k; n; n -= k) {
        int16_t x[2][256], *b[2] = { x[0], x[1] };
        k = n > 256 ? 256 : n;
        memset(x, 0, sizeof(x));
        msynth_read(s, b, ids, ids, pitch, 2, k);
        for (uint32_t i = 0; i < k; i++) if (abs(x[0][i]) > peak) peak = abs(x[0][i]);
    }
    return peak;
}
static int silence_and_delay(void)
{
    const uint8_t on[3] = { 0x90, 60, 120 }, off[3] = { 0x80, 60, 0 }, on2[3] = { 0x90, 72, 120 }, low[3] = { 0xb0, 7, 20 };
    msynth *s = msynth_new(22050, 4, 1, 1);
    int got[7], fails = 0;
    msynth_stats st;
    msynth_set_gain(s, 0);
    if (noise_dl(msynth_download, s, 16, 1, 0, 22050) < 0) fails++;
    /* every voice taken, over and over: each is there again */
    for (int k = 0; k < 20; k++) {
        const int64_t at = k * 1024;
        for (uint8_t i = 0; i < 6; i++) { const uint8_t m[3] = { 0x90, (uint8_t)(40 + i), 120 }; msynth_midi(s, at, m, 3, 1); }
        if (peak_of(s, 512) < 500) fails++;
        msynth_silence(s);
        if (peak_of(s, 512)) fails++;
    }
    msynth_midi(s, 20480, on, 3, 1);
    got[0] = peak_of(s, 23000);
    msynth_get_stats(s, &st);
    if (st.voices != 1) fails++;
    msynth_silence(s);                          /* (43480) */
    msynth_get_stats(s, &st);
    if (st.voices || st.peak) fails++;
    /* muted: the note is lost, the volume taken */
    msynth_mute(s, 1);
    msynth_midi(s, 43580, on, 3, 1);
    msynth_midi(s, 43680, low, 3, 1);
    got[1] = peak_of(s, 2000);
    msynth_mute(s, 0);
    got[2] = peak_of(s, 2000);
    msynth_midi(s, 47480, on2, 3, 1);
    got[3] = peak_of(s, 2000);
    msynth_silence(s);
    /* 10000 samples later: a note and its end, 1000 on and 2000 */
    msynth_midi(s, 50480, on, 3, 1);
    msynth_midi(s, 51480, off, 3, 1);
    msynth_seek(s, 59480);
    msynth_delay(s, 10000);
    got[4] = peak_of(s, 900);
    got[5] = peak_of(s, 1000);
    peak_of(s, 20000);
    got[6] = peak_of(s, 2000);
    if (got[0] < 500 || got[1] || got[2] || got[3] < 10 || got[3] > got[0] / 4 || got[4] || got[5] < 10 || got[6]) fails++;
    if (fails) printf("FAIL msynth silence, mute, delay: peaks %d %d %d %d %d %d %d\n", got[0], got[1], got[2], got[3], got[4], got[5], got[6]);
    msynth_free(s);
    return fails;
}

/* a bank the program isn't in, chosen before its note: Windows' MIDI device plays bank 0's until a GS reset, then nothing,
 * and bank 0's again after a GM or an XG one (tests/banktest.c on Windows 11); a DirectMusic port, nothing at once */
static int banks(void)
{
    static const uint8_t gs[] = { 0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, 0, 0x7f, 0, 0x41, 0xf7 }, gm[] = { 0xf0, 0x7e, 0x7f, 9, 1, 0xf7 },
                         xg[] = { 0xf0, 0x43, 0x10, 0x4c, 0, 0, 0x7e, 0, 0xf7 };
    static const struct { const uint8_t *m; uint32_t len; int heard; } mode[] = {
        { NULL, 0, 1 }, { gm, sizeof(gm), 1 }, { gs, sizeof(gs), 0 }, { gm, sizeof(gm), 1 }, { gs, sizeof(gs), 0 }, { xg, sizeof(xg), 1 } };
    int fails = 0;
    for (int dev = 0; dev < 2; dev++) for (int cc = 0; cc <= 32; cc += 32) {
        msynth *s = msynth_new(22050, 8, 1, 1);
        msynth_set_gain(s, 0); msynth_set_gsbank(s, dev);
        if (noise_dl(msynth_download, s, 16, 1, 0, 22050) < 0) fails++;
        for (int k = 0; k < (dev ? 6 : 1); k++) {
            const uint8_t bank[3] = { 0xb1, (uint8_t)cc, 8 }, prog[2] = { 0xc1, 0 }, on[3] = { 0x91, 60, 120 };
            const int64_t at = k * 4096;
            if (mode[k].m) msynth_midi(s, at + 8, mode[k].m, mode[k].len, 1);
            msynth_midi(s, at + 16, bank, 3, 1); msynth_midi(s, at + 24, prog, 2, 1); msynth_midi(s, at + 32, on, 3, 1);
            const int got = peak_of(s, 2048), want = dev && mode[k].heard;
            if ((got > 200) != want) { printf("FAIL msynth banks: device %d, CC%d, step %d: peak %d\n", dev, cc, k, got); fails++; }
            msynth_silence(s);
            peak_of(s, 2048);
        }
        msynth_free(s);
    }
    return fails;
}

/* msynth_fresh after a song's settings: a note sounds as a new synth's does, sample for sample */
static int fresh(void)
{
    static const uint8_t gs[] = { 0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, 0, 0x7f, 0, 0x41, 0xf7 }, loud[] = { 0xf0, 0x7f, 0x7f, 4, 1, 0, 20, 0xf7 };
    static const uint8_t song[][3] = { { 0xb0, 0, 8 }, { 0xc0, 38, 0 }, { 0xb0, 7, 30 }, { 0xb0, 10, 0 }, { 0xb0, 11, 50 }, { 0xb0, 1, 90 },
        { 0xb0, 101, 0 }, { 0xb0, 100, 0 }, { 0xb0, 6, 24 }, { 0xb0, 100, 1 }, { 0xb0, 6, 20 }, { 0xb0, 100, 2 }, { 0xb0, 6, 70 }, { 0xe0, 0, 100 },
        { 0xb0, 64, 127 }, { 0xb0, 126, 0 }, { 0xd0, 80, 0 }, { 0x90, 50, 100 } };
    static int16_t x[2][2][8000];
    static const uint32_t ids[2] = { 0, 1 };
    static const int32_t pitch[2];
    int fails = 0;
    for (int xp = 0; xp < 2; xp++) {
        for (int k = 0; k < 2; k++) {
            msynth *s = msynth_new(22050, 8, 1, 1);
            msynth_set_gain(s, 0); msynth_set_gsbank(s, 1); msynth_set_xp(s, xp);
            if (noise_dl(msynth_download, s, 16, 1, 0, 22050) < 0) fails++;
            if (k) {
                msynth_midi(s, 10, gs, sizeof(gs), 1); msynth_midi(s, 20, loud, sizeof(loud), 1);
                for (unsigned i = 0; i < sizeof(song) / sizeof(*song); i++) msynth_midi(s, 100 + 10 * i, song[i], 3, 1);
            }
            peak_of(s, 4096);
            if (k) {     /* (and some still to come) */
                for (unsigned i = 0; i < sizeof(song) / sizeof(*song); i++) msynth_midi(s, 4150 + i, song[i], 3, 1);
                msynth_midi(s, 4170, loud, sizeof(loud), 1);
                msynth_fresh(s, 4200);
            }
            peak_of(s, 8192);
            /* (a wheel turned is by the range, and a bank without a GS reset is bank 0's) */
            static const uint8_t next[][3] = { { 0xb0, 0, 8 }, { 0xc0, 0, 0 }, { 0xe0, 0, 90 }, { 0x90, 60, 110 }, { 0x80, 60, 0 } };
            for (int i = 0; i < 5; i++) msynth_midi(s, 12400 + 10 * i + 4000 * (i == 4), next[i], 3, 1);
            for (int at = 0; at < 8000; at += 400) {
                int16_t *b[2] = { x[k][0] + at, x[k][1] + at };
                memset(b[0], 0, 800); memset(b[1], 0, 800);
                msynth_read(s, b, ids, ids, pitch, 2, 400);
            }
            msynth_free(s);
        }
        int peak = 0;
        for (int i = 0; i < 8000; i++) if (abs(x[0][0][i]) > peak) peak = abs(x[0][0][i]);
        if (peak < 500 || memcmp(x[0], x[1], sizeof(x[0]))) { printf("FAIL msynth fresh, xp %d: peak %d, not as a new one's\n", xp, peak); fails++; }
    }
    return fails;
}

static int self_test(void)
{
    int fails = sse2_and_steps() + silence_and_delay() + banks() + fresh();
    /* 1. msynth_set_lr_gain: independent L/R master attenuation on stereo synth */
    msynth *s = msynth_new(44100, 8, 1, 1);
    if (!s) return 1;
    enum { WLEN = 0x90000 }; /* > 2^19 samples to also cover da_rebase negative wrap in MMX */
    uint32_t wbsz = 20 + 4 + (WLEN * 2);
    uint8_t *wb = calloc(1, wbsz + 16);
    uint32_t *wu = (uint32_t *)wb;
    wu[0] = 6; wu[1] = 100; wu[2] = 1; wu[3] = wbsz; wu[4] = 20;
    wu[5] = WLEN * 2;
    int16_t *pcm = (int16_t *)(wb + 24);
    for (uint32_t i = 0; i < WLEN; i++) pcm[i] = (int16_t)(16000.0 * sin(2.0 * 3.14159265358979323846 * 440.0 * i / 44100.0));
    void *hw = NULL, *ha = NULL;
    if (msynth_download(s, wb, wbsz, &hw) < 0) fails++;
    free(wb);

    uint8_t wa[16 + 12 + 20 + 20 + 4];
    memset(wa, 0, sizeof(wa));
    uint32_t *au = (uint32_t *)wa;
    au[0] = 4; au[1] = 200; au[2] = 3; au[3] = sizeof(wa);
    au[4] = 28; au[5] = 48; au[6] = 68;
    au[7] = 0; au[8] = 0; au[9] = 1; au[10] = 0; *(uint16_t *)(wa + 44) = 0; /* 2D stereo */
    *(uint16_t *)(wa + 48) = 1; *(uint16_t *)(wa + 50) = 1;
    *(uint32_t *)(wa + 52) = 44100; *(uint32_t *)(wa + 56) = 88200;
    *(uint16_t *)(wa + 60) = 2; *(uint16_t *)(wa + 62) = 16;
    au[17] = 100;
    if (msynth_download(s, wa, sizeof(wa), &ha) < 0) fails++;

    msynth_set_lr_gain(s, 0, -9600);
    if (msynth_play_voice(s, 0, 1, 1, 0, 200, 0, 0, 0, 0x8ff00 - 0x4000, 0x8ff00) < 0) fails++;
    int16_t buf[512 * 2];
    int32_t max_l = 0, max_r = 0;
    for (int k = 0; k < 4; k++) {
        memset(buf, 0, sizeof(buf));
        msynth_render(s, buf, 512, k * 512);
        for (int i = 0; i < 512; i++) {
            int32_t al = abs(buf[2 * i]), ar = abs(buf[2 * i + 1]);
            if (al > max_l) max_l = al;
            if (ar > max_r) max_r = ar;
        }
    }
    if (max_l < 1000 || max_r != 0) { printf("FAIL msynth L-only: max_l=%d max_r=%d\n", max_l, max_r); fails++; }

    msynth_set_lr_gain(s, -9600, 0);
    max_l = max_r = 0;
    for (int k = 4; k < 14; k++) {
        memset(buf, 0, sizeof(buf));
        msynth_render(s, buf, 512, k * 512);
        if (k >= 11) {
            for (int i = 0; i < 512; i++) {
                int32_t al = abs(buf[2 * i]), ar = abs(buf[2 * i + 1]);
                if (al > max_l) max_l = al;
                if (ar > max_r) max_r = ar;
            }
        }
    }
    if (max_r < 1000 || max_l != 0) { printf("FAIL msynth R-only: max_l=%d max_r=%d\n", max_l, max_r); fails++; }
    /* its stop queued for 4 blocks on, then all of it 4 blocks later (msynth_delay): heard in block 20 still, gone by 25 */
    msynth_stop_voice(s, 18 * 512, 1);
    for (int k = 14; k < 26; k++) {
        memset(buf, 0, sizeof(buf));
        if (k == 15) msynth_delay(s, 4 * 512);
        msynth_render(s, buf, 512, k * 512);
        for (int i = max_r = 0; i < 1024; i++) if (abs(buf[i]) > max_r) max_r = abs(buf[i]);
        if (k == 20 ? max_r < 1000 : k == 25 && max_r) { printf("FAIL msynth a stop delayed: block %d, peak %d\n", k, max_r); fails++; }
    }

    /* 2. MS_FIX_MMX_WRAP: long loop past 2^19 samples matches scalar across wrap without negative OOB read */
    enum { WLEN2 = 0xa0000 };
    uint32_t wb2sz = 20 + 4 + (WLEN2 * 2);
    int16_t sc[12 * 1024], mx[12 * 1024];
    for (int mmx = 0; mmx < 2; mmx++) {
        msynth *t = msynth_new(44100, 8, 1, 1);
        msynth_set_fixes(t, MS_FIX_MMX_WRAP);
        msynth_set_gain(t, 0);
        msynth_set_mmx(t, mmx);
        wb = calloc(1, wb2sz + 16);
        wu = (uint32_t *)wb;
        wu[0] = 6; wu[1] = 100; wu[2] = 1; wu[3] = wb2sz; wu[4] = 20; wu[5] = WLEN2 * 2;
        pcm = (int16_t *)(wb + 24);
        for (uint32_t i = 0; i < WLEN2; i++) pcm[i] = (int16_t)(16000.0 * sin(2.0 * 3.14159265358979323846 * 440.0 * i / 44100.0));
        void *tw = NULL, *ta = NULL;
        if (msynth_download(t, wb, wb2sz, &tw) < 0 || msynth_download(t, wa, sizeof(wa), &ta) < 0) fails++;
        free(wb);
        if (msynth_play_voice(t, 0, 2, 1, 0, 200, 0, 0, 0x8fe00, 0x8fc00, 0x8ff00) < 0) fails++;
        int16_t *dst = mmx ? mx : sc;
        for (int k = 0; k < 12; k++) {
            memset(dst + k * 1024, 0, 2048);
            msynth_render(t, dst + k * 1024, 512, k * 512);
        }
        msynth_free(t);
    }
    int32_t wrap_max = 0, wrap_diff = 0;
    for (int i = 0; i < 12 * 1024; i++) {
        if (abs(mx[i]) > wrap_max) wrap_max = abs(mx[i]);
        if (abs(mx[i] - sc[i]) > wrap_diff) wrap_diff = abs(mx[i] - sc[i]);
    }
    if (wrap_max < 1000 || wrap_diff > 256) { printf("FAIL msynth MMX long loop: wrap_max=%d diff=%d\n", wrap_max, wrap_diff); fails++; }
    msynth_free(s);
    if (!fails) printf("test_msynth --self: all passed\n");
    return fails != 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--self")) return self_test();
    if (argc < 4) { fprintf(stderr, "usage: test_msynth dl.bin script ref.wav [out.wav]\n"); return 2; }
    long n;
    uint8_t *dl = readall(argv[1], &n);
    long wn;
    uint8_t *w = readall(argv[3], &wn);
    uint32_t rate = *(uint32_t *)(w + 24);
    int16_t *ref = (int16_t *)(w + 44);
    uint32_t nch = *(uint16_t *)(w + 22);
    uint32_t frames = *(uint32_t *)(w + 40) / (2 * nch);
    int voices = getenv("MS_VOICES") ? atoi(getenv("MS_VOICES")) : 64;
    msynth *s = msynth_new(rate, voices, 1, 1);
    if (getenv("MS_NOMMX")) msynth_set_mmx(s, 0);
    if (getenv("MS_FIX")) msynth_set_fixes(s, strtoul(getenv("MS_FIX"), NULL, 0));
    msynth_set_gain(s, getenv("MS_GAIN") ? atoi(getenv("MS_GAIN")) : 0);
    int ndl = 0;
    for (long p = 0; p + 8 <= n;) {
        uint32_t tag = *(uint32_t *)(dl + p), sz = *(uint32_t *)(dl + p + 4);
        const uint8_t *q = dl + p + 8;
        if (tag == 0x56504d44) {        /* 'DMPV': PlayVoice(rt, id, group, channel, dlid, pitch, volume, start, loop) */
            int64_t rt; uint64_t st, ls, le;
            memcpy(&rt, q, 8); memcpy(&st, q + 32, 8); memcpy(&ls, q + 40, 8); memcpy(&le, q + 48, 8);
            const uint32_t *u = (const uint32_t *)(q + 8);
            msynth_play_voice(s, rt * rate / 10000000, u[0], u[1], u[2], u[3], (int32_t)u[4], (int32_t)u[5], st, ls, le);
        } else if (tag == 0x56534d44) { /* 'DMSV' */
            int64_t rt; memcpy(&rt, q, 8);
            msynth_stop_voice(s, rt * rate / 10000000, *(const uint32_t *)(q + 8));
        } else {
            void *h;
            int r = msynth_download(s, q, sz, &h);
            if (r < 0) fprintf(stderr, "download %d failed: %d\n", ndl, r);
            ndl++;
        }
        p += 8 + sz;
    }
    FILE *f = fopen(argv[2], "r");
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        unsigned ms, st, d1 = 0, d2 = 0;
        if (line[0] == '#' || sscanf(line, "%u %x %u %u", &ms, &st, &d1, &d2) < 2 || st == 0) continue;
        uint8_t m[3] = { (uint8_t)st, (uint8_t)d1, (uint8_t)d2 };
        int64_t rt = (int64_t)ms * 10000;
        msynth_midi(s, rt * rate / 10000000, m, ((st & 0xf0) == 0xc0 || (st & 0xf0) == 0xd0) ? 2 : 3, 1);
    }
    fclose(f);
    int16_t *out = calloc(frames + 256, 2 * nch);
    const char *bl = getenv("MS_BUSES");
    if (bl) {   /* DirectX 8 sink: one mono buffer per bus (dmgt DMGT_BUSES) */
        uint32_t ids[32], fn[32], nb = 0;
        int32_t pitch[32] = { 0 };
        if (getenv("MS_BUSPITCH"))      /* per-bus pitch offsets (dmgt DMGT_BUSPITCH) */
            for (char *p = getenv("MS_BUSPITCH"), k = 0; *p && k < 32; k++) {
                pitch[(int)k] = strtol(p, &p, 0);
                if (*p == ',') p++; else break;
            }
        for (char *p = (char *)bl; *p && nb < 32;) {
            ids[nb] = strtoul(p, &p, 0);
            fn[nb] = *p == ':' ? strtoul(p + 1, &p, 0) : ids[nb];
            nb++;
            if (*p == ',') p++; else break;
        }
        if (getenv("MS_ASSIGN") && *getenv("MS_ASSIGN"))
            for (char *p = getenv("MS_ASSIGN"); *p;) {
                uint32_t ch = strtoul(p, &p, 0), bi[32], n = 0;
                if (*p == ':') p++;
                while (n < 32) { bi[n++] = strtoul(p, &p, 0); if (*p == ',') p++; else break; }
                msynth_assign_buses(s, 1, ch, bi, n);
                if (*p == ';') p++; else break;
            }
        int16_t *b[32];
        for (uint32_t i = 0; i < nb; i++) b[i] = calloc(256, 2);
        msynth_seek(s, 0);
        for (uint32_t pos = 0; pos < frames; pos += 256) {
            for (uint32_t i = 0; i < nb; i++) memset(b[i], 0, 512);
            msynth_read(s, b, ids, fn, pitch, nb, 256);
            if (getenv("MS_STATS")) stats_line(s, pos + 256);
            for (uint32_t k = 0; k < 256 && pos + k < frames; k++)
                for (uint32_t i = 0; i < nb; i++) out[(pos + k) * nch + i] = b[i][k];
        }
    } else
        for (uint32_t pos = 0; pos < frames; pos += 256) {
            msynth_render(s, out + pos * 2, 256, pos);
            if (getenv("MS_STATS")) stats_line(s, pos + 256);
        }
    long bad = 0, first = -1, maxd = 0;
    double se = 0, sr = 0;
    for (uint32_t i = 0; i < frames * nch; i++) {
        long d = labs((long)out[i] - ref[i]);
        if (d) { bad++; if (first < 0) first = i; }
        if (d > maxd) maxd = d;
        se += (double)d * d; sr += (double)ref[i] * ref[i];
    }
    printf("%u frames, %d downloads: %ld samples differ (first at frame %ld), max diff %ld, ref rms %.1f, err rms %.3f\n",
           frames, ndl, bad, first >= 0 ? first / (long)nch : -1, maxd, sqrt(sr / (frames * (double)nch)), sqrt(se / (frames * (double)nch)));
    if (argc > 4) {
        FILE *o = fopen(argv[4], "wb");
        fwrite(w, 1, 44, o);
        fwrite(out, 2 * nch, frames, o);
        fclose(o);
    }
    msynth_free(s);
    return bad ? 1 : 0;
}
