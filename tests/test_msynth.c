/* test_msynth <downloads.bin> <script> <reference.wav> [out.wav]
 * Replays a dmgt session (tools/dmgt: the download buffers Microsoft's dmusic.dll handed its synth, and the MIDI
 * script) through msynth and compares with what Microsoft's synth rendered. */
#include "../src/music/msynth.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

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

static int self_test(void)
{
    int fails = 0;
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
    msynth_stop_voice(s, 14 * 512, 1);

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
