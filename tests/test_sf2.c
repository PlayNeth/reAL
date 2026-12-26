/* test_sf2 <bank.sf2|.dls> <script.txt> <out.wav> [rate]: renders a MIDI script ("ms status d1 d2" per line) with
 * reDM's synth, every instrument of the bank downloaded (SF2 banks go through the DLS conversion)
 * test_sf2 --self: made-up SoundFonts: a small one converts, one whose zones multiply into billions is refused at once */
#include "../src/music/dmdls.h"
#include "../src/music/msynth.h"
#include "../src/music/sf2dls.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static msynth *g_syn;
static int s_dl(void *c, const void *b, uint32_t n, void **h) { int r = msynth_download(g_syn, b, n, h); if (r < 0) fprintf(stderr, "synth refused download (%d)\n", r); return r; }
static void s_ul(void *c, void *h) { msynth_unload(g_syn, h); }
static void put16(FILE *f, int v) { fputc(v & 255, f); fputc((v >> 8) & 255, f); }
static void put32(FILE *f, uint32_t v) { put16(f, v & 0xffff); put16(f, v >> 16); }
/* one preset of n zones, each naming one instrument of n zones on one sample: n * n regions */
static void *make_sf2(uint32_t n, size_t *size)
{
    uint8_t *f = calloc(1, 512 + 16 * (size_t)n), *p = f;
#define T(s) (memcpy(p, s, 4), p += 4)
#define U(x) do { const uint32_t v_ = (uint32_t)(x); memcpy(p, &v_, 4); p += 4; } while (0)
#define H(x) do { const uint16_t v_ = (uint16_t)(x); memcpy(p, &v_, 2); p += 2; } while (0)
    T("RIFF"); U(0); T("sfbk");
    T("LIST"); U(76); T("sdta"); T("smpl"); U(64); p += 64;
    T("LIST"); uint8_t *ps = p; U(0); T("pdta");
    T("phdr"); U(76); p += 24; H(0); p += 12; p += 24; H(n); p += 12;
    for (int k = 0; k < 2; k++) {               /* the preset's zones, then the instrument's */
        if (k) { T("inst"); U(44); p += 20; H(0); p += 20; H(n); }
        T(k ? "ibag" : "pbag"); U(4 * (n + 1)); for (uint32_t i = 0; i <= n; i++) { H(i); H(0); }
        T(k ? "igen" : "pgen"); U(4 * n); for (uint32_t i = 0; i < n; i++) { H(k ? 53 : 41); H(0); }
    }
    T("shdr"); U(92); p += 20; U(0); U(32); U(0); U(0); U(22050); p += 6; p += 46;
    *size = (size_t)(p - f);
    const uint32_t ld = (uint32_t)(p - ps - 4), rs = (uint32_t)(*size - 8);
    memcpy(ps, &ld, 4); memcpy(f + 4, &rs, 4);
    return f;
}
static int self_test(void)
{
    int fails = 0, ni = 0;
    size_t n, dn = 0;
    void *f = make_sf2(4, &n), *d = sf2_to_dls(f, n, &dn, &ni);
    dm_collection *c = d ? dls_load(d, dn, 1) : NULL;
    if (!c || ni != 1 || dls_count(c) != 1) { printf("FAIL sf2: a small font does not convert\n"); fails++; }
    dls_release(c); free(d); free(f);
    f = make_sf2(60000, &n);
    const clock_t t0 = clock();
    dn = 1;
    d = sf2_to_dls(f, n, &dn, &ni);
    if (d || dn) { printf("FAIL sf2: 3.6 billion zone pairs not refused (size %zu)\n", dn); fails++; }
    if (clock() - t0 > 20 * CLOCKS_PER_SEC) { printf("FAIL sf2: refusing them took too long\n"); fails++; }
    free(d); free(f);
    if (!fails) printf("test_sf2 --self: all passed\n");
    return fails != 0;
}
int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--self")) return self_test();
    if (argc < 4) return 2;
    uint32_t rate = argc > 4 ? atoi(argv[4]) : 44100;
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc(n);
    if (fread(b, 1, n, f) != (size_t)n) return 1;
    fclose(f);
    dm_collection *c;
    if (!memcmp(b + 8, "sfbk", 4)) {
        size_t dn; int ni;
        void *d = sf2_to_dls(b, n, &dn, &ni);
        if (!d) { fprintf(stderr, "not a soundfont\n"); return 1; }
        fprintf(stderr, "%d presets -> %zu bytes of DLS\n", ni, dn);
        if (getenv("DLS_OUT")) { FILE *o = fopen(getenv("DLS_OUT"), "wb"); fwrite(d, 1, dn, o); fclose(o); }
        c = dls_load(d, dn, 1);
        free(d);
    } else c = dls_load(b, n, 1);
    if (!c) { fprintf(stderr, "cannot load\n"); return 1; }
    g_syn = msynth_new(rate, 64, 1, 1);
    msynth_set_fixes(g_syn, MS_FIX_DEFAULT_ARTIC);     /* (mkdls writes no articulation: the default one, as reDM gives it) */
    msynth_set_gain(g_syn, 0);
    dls_sink sk = { s_dl, s_ul };
    dls_port *port = dls_port_new(&sk, NULL);
    int ok = 0;
    for (int i = 0; i < dls_count(c); i++) {
        uint32_t patch; int hr;
        dls_enum(c, i, &patch, NULL);
        if (dls_port_download(port, c, patch, 0, 0, NULL, 0, &hr)) ok++;
        else fprintf(stderr, "instrument %08x failed %08x\n", patch, hr);
    }
    fprintf(stderr, "%d / %d instruments downloaded\n", ok, dls_count(c));
    FILE *s = fopen(argv[2], "r");
    int ms, st, d1, d2, end = 0;
    while (fscanf(s, "%d %x %x %x", &ms, &st, &d1, &d2) == 4) {
        uint8_t m[3] = { (uint8_t)st, (uint8_t)d1, (uint8_t)d2 };
        msynth_midi(g_syn, (int64_t)ms * rate / 1000, m, (st & 0xe0) == 0xc0 ? 2 : 3, 1);
        if (ms > end) end = ms;
    }
    fclose(s);
    uint32_t frames = (uint32_t)((int64_t)(end + 1500) * rate / 1000);
    int16_t *pcm = calloc(frames * 2, 2);
    /* the DirectX 8 multi-bus path reAL's host reads, in sink-sized pieces (dry left / right; reverb not mixed) */
    msynth_seek(g_syn, 0);
    for (uint32_t at = 0; at < frames; at += 256) {
        uint32_t n = frames - at < 256 ? frames - at : 256;
        int16_t l[256], r[256], v[256], *bufs[3] = { l, r, v };
        static const uint32_t ids[3] = { 0, 1, 0x40 }, fn[3] = { 0, 1, 0x40 };
        static const int32_t pitch[3] = { 0, 0, 0 };
        memset(l, 0, sizeof(l)); memset(r, 0, sizeof(r)); memset(v, 0, sizeof(v));
        msynth_read(g_syn, bufs, ids, fn, pitch, 3, n);
        for (uint32_t i = 0; i < n; i++) { pcm[2 * (at + i)] = l[i]; pcm[2 * (at + i) + 1] = r[i]; }
    }
    FILE *o = fopen(argv[3], "wb");
    fwrite("RIFF", 1, 4, o); put32(o, 36 + frames * 4); fwrite("WAVEfmt ", 1, 8, o); put32(o, 16); put16(o, 1); put16(o, 2);
    put32(o, rate); put32(o, rate * 4); put16(o, 4); put16(o, 16); fwrite("data", 1, 4, o); put32(o, frames * 4);
    fwrite(pcm, 4, frames, o);
    fclose(o);
    return 0;
}
