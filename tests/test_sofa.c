/* SOFA files as HRTF sets (src/hrtf_sofa.c, libmysofa's reader in src/sofa).
 *   test_sofa                     files it makes itself: arrays stored in one piece and in chunks, each way HDF5 filters
 *                                 them, and damage that crashed the reader or kept it busy for good
 *   test_sofa file.sofa ...       loads each, checks it is the right way round, prints what it made of it
 *   test_sofa -fuzz file.sofa n seed out.bin
 *                                 n damaged copies of the file (out.bin: the one being tried, kept if it crashes);
 *                                 build with -fsanitize=address,undefined to check the reader
 * libmysofa's tests/ folder has SOFA files of most layouts (CIPIC, ARI, LISTEN, SADIE, FHK, TU Berlin, Mesh2HRTF). */
#include "../src/hrtf.h"
#include "../src/sofa/hrtf/mysofa.h"
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static unsigned char *read_all(const char *path, long *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    *n = ftell(f);
    rewind(f);
    unsigned char *b = malloc(*n ? *n : 1);
    if (b && fread(b, 1, *n, f) != (size_t)*n) { free(b); b = NULL; }
    fclose(f);
    return b;
}
static double energy(const rl_hrtf_filter *f, int ch, uint32_t taps)
{
    double e = 0.0;
    for (uint32_t k = 0; k < taps; k++) e += (double)f->coef[ch][k] * f->coef[ch][k];
    return e;
}

/* the level from 90 to 250 Hz against that around 1 kHz, over all directions: the file's (n a multiple of the rows
 * tried) and the set's */
static double power(const float *h, uint32_t n, double w)
{
    double re = 0.0, im = 0.0;
    for (uint32_t k = 0; k < n; k++) { re += h[k] * cos(w * k); im += h[k] * sin(w * k); }
    return re * re + im * im;
}
static double bass_of(const float *h, uint32_t rows, uint32_t n, uint32_t stride, uint32_t step, double rate)
{
    double lo = 0.0, mid = 0.0;
    for (uint32_t r = 0; r < rows; r += step)
        for (int k = -4; k <= 4; k++) {
            lo += power(h + (size_t)r * stride, n, 2 * M_PI * 150.0 * pow(2, k / 5.5) / rate);
            mid += power(h + (size_t)r * stride, n, 2 * M_PI * 1000.0 * pow(2, k / 12.0) / rate);
        }
    return 10 * log10(lo / mid);
}

static unsigned s_r;
static unsigned rn(unsigned n) { s_r = s_r * 1103515245u + 12345u; return n ? ((s_r >> 8) & 0xffffff) % n : 0; }
static const char *s_out;
static unsigned char *s_cur;
static long s_len;
static void on_alarm(int x)
{
    (void)x;
    FILE *f = fopen(s_out, "wb");
    if (f) { fwrite(s_cur, 1, s_len, f); fclose(f); }
    fprintf(stderr, "HANG: kept in %s\n", s_out);
    _exit(3);
}
static int fuzz(const char *path, int n, unsigned seed, const char *out)
{
    long len;
    unsigned char *b = read_all(path, &len), *d = b ? malloc(len) : NULL;
    if (!d) { printf("%s: cannot read\n", path); return 1; }
    s_r = seed; s_out = out;
    signal(SIGALRM, on_alarm);
    int loaded = 0;
    for (int i = 0; i < n; i++) {
        memcpy(d, b, len);
        long m = len;
        for (int k = 1 + rn(16); k--; ) {
            long p = rn(m);
            switch (rn(7)) {
            case 0: d[p] ^= 1 << rn(8); break;
            case 1: d[p] = (unsigned char)(rn(2) ? 0xff : rn(256)); break;
            case 2: if (p + 4 <= m) {
                        unsigned v = !rn(3) ? 0xffffffffu : !rn(3) ? 0x7fffffffu : rn(65536);
                        memcpy(d + p, &v, 4);
                    }
                    break;
            case 3: if (p + 8 <= m) {
                        unsigned long long v = rn(2) ? ~0ULL : (unsigned long long)rn(1 << 20) << 20;
                        memcpy(d + p, &v, 8);
                    }
                    break;
            case 4: if (p + 2 <= m) d[p] = d[p + 1] = 0; break;
            case 5: { long q = rn(m), c = 1 + rn(64); if (p + c <= m && q + c <= m) memmove(d + p, d + q, c); } break;
            case 6: if (!rn(8)) m = p + 1; break;
            }
        }
        FILE *f = fopen(out, "wb");
        if (f) { fwrite(d, 1, m, f); fclose(f); }
        s_cur = d; s_len = m;
        alarm(30);
        rl_hrtf_set s;
        char why[160];
        if (rl_hrtf_load_sofa(&s, d, (uint32_t)m, 48000, why, sizeof(why))) { loaded++; rl_hrtf_free(&s); }
        alarm(0);
    }
    printf("%s: %d damaged copies, %d still loaded\n", path, n, loaded);
    free(b); free(d);
    return 0;
}

/* ---- files made here: HDF5 as NetCDF writes it, as far as the reader looks (no checksums) ---- */
static unsigned char s_f[1 << 20];
static size_t s_n;
static void u(uint64_t v, int bytes) { while (bytes--) { s_f[s_n++] = (unsigned char)v; v >>= 8; } }
static void str(const char *s, size_t n) { memcpy(s_f + s_n, s, n); s_n += n; }
static void patch(size_t at, uint64_t v, int bytes) { const size_t n = s_n; s_n = at; u(v, bytes); s_n = n; }

static size_t s_head, s_msg;
static size_t head(void) { const size_t at = s_n; str("OHDR\2\2", 6); u(0, 4); s_head = s_n; return at; }
static void head_end(void) { patch(s_head - 4, s_n - s_head, 4); u(0, 4); }
static void msg(int type) { u(type, 1); u(0, 2); u(0, 1); s_msg = s_n; }
static void msg_end(void) { patch(s_msg - 3, (s_n - s_msg) & 0xffff, 2); }
static void space(const uint32_t *dim, int nd)
{
    u(2, 1); u(nd, 1); u(0, 1); u(1, 1);
    for (int i = 0; i < nd; i++) u(dim[i], 8);
}
static void attr(const char *name, const char *value)
{
    msg(12);
    u(3, 2); u(strlen(name) + 1, 2); u(8, 2); u(4, 2); u(0, 1);
    str(name, strlen(name) + 1);
    u(0x13, 4); u(strlen(value), 4);
    space(NULL, 0);
    str(value, strlen(value));
    msg_end();
}

enum { SHUFFLE = 1, DEFLATE = 2, LOOP = 4 };      /* LOOP: a damaged tree, whose root names itself */
/* a chunk of `rows` rows from row r (n doubles a row, 0 past the end), filtered; returns its length */
static uint32_t chunk(const double *v, uint32_t total, uint32_t r, uint32_t rows, uint32_t n, int how)
{
    static unsigned char raw[1 << 16];
    const uint32_t count = rows * n, len = count * 8;
    const size_t at = s_n;
    for (uint32_t k = 0; k < count; k++) {
        const double d = r + k / n < total ? v[(size_t)r * n + k] : 0.0;
        unsigned char b[8];
        memcpy(b, &d, 8);
        for (int i = 0; i < 8; i++) raw[how & SHUFFLE ? i * count + k : k * 8 + i] = b[i];
    }
    if (how & DEFLATE) { u(0x0178, 2); u(1, 1); u(len, 2); u(~len & 0xffff, 2); }      /* (one stored block) */
    str((const char *)raw, len);
    if (how & DEFLATE) u(0, 4);
    return (uint32_t)(s_n - at);
}
/* the chunks and their tree, 64 to a node as HDF5 has it; returns the root */
static size_t tree(const double *v, const uint32_t *dim, int nd, uint32_t rows, int how)
{
    static size_t at[1024], leaf[16];
    static uint32_t len[1024];
    uint32_t n = 1, count = 0, leaves = 0;
    for (int i = 1; i < nd; i++) n *= dim[i];
    for (uint32_t r = 0; r < dim[0]; r += rows) { at[count] = s_n; len[count++] = chunk(v, dim[0], r, rows, n, how); }
    for (uint32_t c = 0; c < count; c += 64) {
        const uint32_t used = count - c < 64 ? count - c : 64;
        leaf[leaves++] = s_n;
        str("TREE", 4); u(1, 1); u(0, 1); u(used, 2); u(~0ULL, 8); u(~0ULL, 8);
        for (uint32_t k = c; k <= c + used; k++) {      /* (the key after the last: the next node's first, or the end) */
            const int end = k == count;
            u(end ? 0 : len[k], 4); u(0, 4); u((uint64_t)k * rows, 8);
            for (int i = 1; i < nd; i++) u(0, 8);
            u(end ? 8 : 0, 8);
            if (k < c + used) u(at[k], 8);
        }
    }
    if (leaves == 1 && !(how & LOOP)) return leaf[0];
    const size_t root = s_n;
    str("TREE", 4); u(1, 1); u(1, 1); u(leaves, 2); u(~0ULL, 8); u(~0ULL, 8);
    for (uint32_t k = 0; k <= leaves; k++) {
        u(0, 8); u((uint64_t)k * 64 * rows, 8);
        for (int i = 1; i < nd; i++) u(0, 8);
        u(k == leaves ? 8 : 0, 8);
        if (k < leaves) u(how & LOOP ? root : leaf[k], 8);
    }
    return root;
}
/* an array of doubles, in one piece (rows 0) or in chunks of so many rows; returns its header */
static size_t array(const double *v, const uint32_t *dim, int nd, uint32_t rows, int how)
{
    size_t n = 8, data = s_n;
    for (int i = 0; i < nd; i++) n *= dim[i];
    if (rows) data = tree(v, dim, nd, rows, how); else str((const char *)v, n);
    const size_t at = head();
    msg(1); space(dim, nd); msg_end();
    msg(3); u(0x3f2011, 4); u(8, 4); u(0, 2); u(64, 2); u(52, 1); u(11, 1); u(0, 1); u(52, 1); u(1023, 4); msg_end();
    if (rows && how & (SHUFFLE | DEFLATE)) {
        msg(11);
        u(2, 1); u(!!(how & SHUFFLE) + !!(how & DEFLATE), 1);
        if (how & SHUFFLE) { u(2, 2); u(1, 2); u(1, 2); u(8, 4); }
        if (how & DEFLATE) { u(1, 2); u(1, 2); u(1, 2); u(5, 4); }
        msg_end();
    }
    msg(8);
    u(3, 1);
    if (rows) { u(2, 1); u(nd + 1, 1); u(data, 8); u(rows, 4); for (int i = 1; i < nd; i++) u(dim[i], 4); u(8, 4); }
    else { u(1, 1); u(data, 8); u(n, 8); }
    msg_end();
    head_end();
    return at;
}
static size_t dimension(uint32_t n)
{
    char name[65];
    snprintf(name, sizeof(name), "This is a netCDF dimension but not a netCDF variable.%10u", n);
    const size_t at = head();
    attr("CLASS", "DIMENSION_SCALE");
    attr("NAME", name);
    head_end();
    return at;
}

/* 72 directions around the head, 32 samples each, Data.IR stored as asked.  nested: a datatype so many lists deep in the
 * root; many: an attribute of 10^12 references there */
static void make(uint32_t rows, int how, int nested, int many)
{
    enum { M = 72, N = 32 };
    static double ir[M * 2 * N], pos[M * 3];
    static const double rate[1] = { 48000.0 }, delay[2] = { 0.0, 0.0 };
    static const char *const names[] = { "I", "C", "R", "E", "N", "M", "SourcePosition", "Data.IR", "Data.SamplingRate",
                                         "Data.Delay" };
    static const uint32_t dims[] = { 1, 3, 2, 1, N, M };
    memset(ir, 0, sizeof(ir));
    for (int m = 0; m < M; m++) {
        const double side = sin(m * 2 * M_PI / M);          /* (counterclockwise: left first) */
        pos[3 * m] = m * 360.0 / M; pos[3 * m + 1] = 0.0; pos[3 * m + 2] = 1.0;
        for (int e = 0; e < 2; e++) {
            const double near = e ? -side : side;
            double *h = ir + (m * 2 + e) * N + 12 - lrint(8 * near);
            for (int k = 0; k < 8; k++) h[k] = (1.0 + 0.6 * near) * pow(-0.4, k);
        }
    }
    s_n = 0;
    str("\x89HDF\r\n\x1a\n\2\10\10", 12);                  /* (the string's own 0: the flags) */
    u(0, 8); u(~0ULL, 8); u(0, 8); u(0, 8); u(0, 4);
    size_t at[10];
    for (int i = 0; i < 6; i++) at[i] = dimension(dims[i]);
    at[6] = array(pos, (const uint32_t[]){ M, 3 }, 2, 0, 0);
    at[7] = array(ir, (const uint32_t[]){ M, 2, N }, 3, rows, how);
    at[8] = array(rate, (const uint32_t[]){ 1 }, 1, 0, 0);
    at[9] = array(delay, (const uint32_t[]){ 1, 2 }, 2, 0, 0);
    /* the root's links, in a fractal heap of one block */
    const size_t block = s_n;
    str("FHDB", 5); u(0, 8); u(0, 4);
    for (int i = 0; i < 10; i++) {
        u(1, 1); u(4, 1); u(0, 8);
        u(strlen(names[i]), 1); str(names[i], strlen(names[i]));
        u(at[i], 8);
    }
    u(0, 16);
    const size_t heap = s_n;
    str("FRHP", 5); u(8, 2); u(0, 2); u(0, 1); u(4096, 4);
    for (int i = 0; i < 12; i++) u(0, 8);
    u(4, 2); u(4096, 8); u(65536, 8); u(32, 2); u(1, 2); u(block, 8); u(0, 2); u(0, 4);
    patch(36, head(), 8);
    attr("Conventions", "SOFA");
    attr("DataType", "FIR");
    if (many) {
        msg(12);
        u(3, 2); u(2, 2); u(8, 2); u(20, 2); u(0, 1);
        str("A", 2);
        u(0x17, 4); u(8, 4);
        space((const uint32_t[]){ 1000000, 1000000 }, 2);
        msg_end();
    }
    if (nested) {
        msg(3);
        for (int i = 0; i < nested; i++) { u(0x19, 4); u(16, 4); }
        u(0x13, 4); u(8, 4);
        msg_end();
    }
    msg(2); u(0, 2); u(heap, 8); u(~0ULL, 8); msg_end();
    head_end();
    patch(28, s_n, 8);
}
static int s_bad;
static void expect(const char *what, const rl_hrtf_set *like, rl_hrtf_set *s)
{
    char why[160] = "";
    alarm(20);
    const int ok = rl_hrtf_load_sofa(s, s_f, (uint32_t)s_n, 48000, why, sizeof(why));
    alarm(0);
    if (!like && !ok) return;
    if (like && ok && s->n_dirs == like->n_dirs && !memcmp(s->dirs, like->dirs, s->n_dirs * sizeof(*s->dirs))) return;
    printf("FAIL: %s: %s\n", what, ok ? like ? "read as something else" : "loaded" : why);
    s_bad++;
}
static int made(void)
{
    rl_hrtf_set one, s;
    char why[160] = "", what[80];
    make(0, 0, 0, 0);
    if (!rl_hrtf_load_sofa(&one, s_f, (uint32_t)s_n, 48000, why, sizeof(why))) {
        printf("FAIL: in one piece: %s\n", why);
        return 1;
    }
    rl_hrtf_filter r;
    rl_hrtf_lookup(&one, 90.0f, 0.0f, &r);
    if (one.n_dirs != 72 || !(r.delay[1] < r.delay[0]) || !(energy(&r, 1, one.taps) > energy(&r, 0, one.taps))) {
        puts("FAIL: the wrong way round");
        s_bad++;
    }
    for (int how = 0; how < 4; how++)
        for (int k = 0; k < 3; k++) {                       /* (72 chunks: two leaves and a node above them) */
            const uint32_t rows = (const uint32_t[]){ 9, 1, 7 }[k];
            make(rows, how, 0, 0);
            snprintf(what, sizeof(what), "chunks of %u,%s%s", rows,
                     how & SHUFFLE ? " shuffled" : "", how & DEFLATE ? " deflated" : "");
            expect(what, &one, &s);
            rl_hrtf_free(&s);
        }
    make(0, 0, 3, 0);
    expect("a type in three lists", &one, &s);
    rl_hrtf_free(&s);
    make(0, 0, 100000, 0);
    expect("a type in 100000 lists", NULL, &s);
    make(0, 0, 0, 1);
    expect("an attribute of 10^12 references", NULL, &s);
    make(1, LOOP, 0, 0);
    expect("a tree whose root names itself", NULL, &s);
    rl_hrtf_free(&one);
    if (s_bad) printf("sofa tests: %d of the files made here FAILED\n", s_bad);
    else puts("sofa tests: the files made here all read as they should");
    return s_bad != 0;
}

int main(int argc, char **argv)
{
    if (argc == 1) return made();
    if (argc > 1 && !strcmp(argv[1], "-fuzz"))
        return argc < 6 ? 2 : fuzz(argv[2], atoi(argv[3]), (unsigned)atoi(argv[4]), argv[5]);
    int fails = 0;
    for (int i = 1; i < argc; i++) {
        long n;
        unsigned char *b = read_all(argv[i], &n);
        const char *name = strrchr(argv[i], '/') ? strrchr(argv[i], '/') + 1 : argv[i];
        if (!b) { printf("%s: cannot read\n", name); fails++; continue; }
        rl_hrtf_set s;
        char why[160] = "";
        int ok = rl_hrtf_load_sofa(&s, b, (uint32_t)n, 48000, why, sizeof(why));
        double was = 0.0;
        int err = 0;
        struct MYSOFA_HRTF *raw = ok ? mysofa_load_data((const char *)b, (size_t)n, &err) : NULL;
        if (raw) was = bass_of(raw->DataIR.values, raw->M * 2, raw->N, raw->N, raw->M > 500 ? 7 : 1, raw->DataSamplingRate.values[0]);
        if (raw) mysofa_free(raw);
        free(b);
        if (!ok) { printf("%-50s not loaded: %s\n", name, why); continue; }
        rl_hrtf_filter l, r, f;
        rl_hrtf_lookup(&s, 270.0f, 0.0f, &l);      /* (reAL's azimuth: clockwise from the front) */
        rl_hrtf_lookup(&s, 90.0f, 0.0f, &r);
        rl_hrtf_lookup(&s, 0.0f, 0.0f, &f);
        double ll = 10 * log10(energy(&l, 0, s.taps) / energy(&l, 1, s.taps));
        double rr = 10 * log10(energy(&r, 1, s.taps) / energy(&r, 0, s.taps));
        /* the near ear louder and sooner on either side (a set of one response everywhere has neither) */
        int flat = fabs(ll) < 0.01 && fabs(rr) < 0.01;
        int good = flat || (ll > 3 && rr > 3 && l.delay[0] < l.delay[1] && r.delay[1] < r.delay[0]);
        /* neighbours on a ring (15 degrees apart or less) at much the same distance: both ears' delay does not jump */
        double jump = 0.0;
        for (uint32_t q = 0; q < s.n_rings; q++)
            for (uint32_t k = 0; s.ring_naz[q] >= 24 && k < s.ring_naz[q]; k++) {
                const rl_hrtf_filter *x = s.dirs + s.ring_first[q] + k, *y = s.dirs + s.ring_first[q] + (k + 1) % s.ring_naz[q];
                double d = 500.0 * fabs(x->delay[0] + x->delay[1] - y->delay[0] - y->delay[1]) / s.rate;
                if (d > jump) jump = d;
            }
        if (jump > 0.45) good = 0;          /* (dtf_nh2's far ear has next to no bass to be timed by: 0.41) */
        const double is = bass_of(s.dirs[0].coef[0], s.n_dirs, s.taps, sizeof(*s.dirs) / sizeof(float), s.n_dirs > 500 ? 3 : 1, s.rate);
        if (fabs(is - was) > 2.0 + 0.6 * fabs(was)) good = 0;     /* (a steep roll-off needs more than 64 taps) */
        if (!good) fails++;
        printf("%-50s %s %u rings (%.0f..%.0f), %u directions; side: %.1f / %.1f dB louder, %.0f / %.0f samples "
               "sooner%s; bass %.1f dB, %.1f in the file; steps to %.2f ms\n", name, good ? "ok  " : "FAIL", s.n_rings, s.ring_el[0], s.ring_el[s.n_rings - 1], s.n_dirs,
               ll, rr, l.delay[1] - l.delay[0], r.delay[0] - r.delay[1], flat ? " (the same response everywhere)" : "", is, was, jump);
        rl_hrtf_free(&s);
    }
    printf(fails ? "sofa tests: %d FAILED\n" : "sofa tests: all passed\n", fails);
    return fails != 0;
}
