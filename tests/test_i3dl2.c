/* test_i3dl2 - the I3DL2 reverb's SSE2 kernels against the original's code as i3dl2.inc has it (x87, instruction for
 * instruction): the output and the whole state (every delay line, the object) bit for bit, for each format, quality
 * and preset, over rates, uneven blocks, silence, loud input and parameters changed as it plays.
 * test_i3dl2 [seed]; `test_i3dl2 bench` times both.  Built with -DI3DL2_REFERENCE. */
#include "../src/i3dl2.c"
#include <stdio.h>
#include <time.h>

static uint32_t s_r = 1;
static uint32_t rnd(void) { s_r ^= s_r << 13; s_r ^= s_r >> 17; s_r ^= s_r << 5; return s_r; }
static float frnd(float a, float b) { return a + (b - a) * (float)(rnd() & 0xffffff) / 16777216.0f; }
static double now(void) { return (double)clock() / CLOCKS_PER_SEC; }

static const struct { unsigned tag, bits; } s_fmt[3] = { { 1, 8 }, { 1, 16 }, { 3, 32 } };
static void fill(uint8_t *b, unsigned f, uint32_t n, int kind)
{
    for (uint32_t i = 0; i < n; i++) {
        float v = kind == 0 ? 0.0f : kind == 1 ? frnd(-1, 1) : kind == 2 ? frnd(-0.05f, 0.05f) : kind == 4 ? frnd(-1, 1) : i % 97 ? 0.0f : 0.999f;
        if (f == 0) b[i] = (uint8_t)(128 + (int)(v * 127));
        else if (f == 1) ((int16_t *)b)[i] = (int16_t)(v * 32767);
        else if (kind < 4) ((float *)b)[i] = v * 32767.0f;      /* (float samples: the effect works at 16-bit scale) */
        else {                                                  /* the odd ones among them */
            static const uint32_t odd[] = { 0x7fc00000u, 0xffc00001u, 0x7f800000u, 0xff800000u, 0x00000001u, 0x80012345u, 0x7f7fffffu, 0x7149f2cau };
            if (i % 61) ((float *)b)[i] = v * 1e-38f; else memcpy(b + 4 * i, &odd[rnd() % 8], 4);
        }
    }
}
/* the same bytes, or as floats the same but for which NaN (the x87 and SSE2 keep different ones of two) */
static int same_f(const void *a, const void *b, uint32_t n)
{
    if (!memcmp(a, b, n)) return 1;
    for (uint32_t i = 0; i + 4 <= n; i += 4) {
        uint32_t x, y;
        memcpy(&x, (const uint8_t *)a + i, 4); memcpy(&y, (const uint8_t *)b + i, 4);
        if (x != y && !((x & 0x7fffffffu) > 0x7f800000u && (y & 0x7fffffffu) > 0x7f800000u)) return 0;
    }
    return 1;
}
static int same(i3dl2 *a, i3dl2 *b)
{
    /* the arena but for the stack below the object's end (the reference's own) */
    if (a->size != b->size || a->top != b->top) return 0;
    uint32_t lo = A_OBJ - I3_BASE + OBJ_SIZE, hi = A_HEAP - I3_BASE;
    return same_f(a->m.mem, b->m.mem, lo) && same_f(a->m.mem + hi, b->m.mem + hi, a->size - hi);
}

int main(int argc, char **argv)
{
    static uint8_t p[2][4096 * 8], src[4096 * 8];
    if (argc > 1 && !strcmp(argv[1], "bench")) {
        for (int q = 0; q < 4; q++) {
            double t[2];
            for (int k = 0; k < 2; k++) {
                i3dl2 *r = i3dl2_new(k ? 0 : I3DL2_REF_KERNELS);
                i3dl2_set_quality(r, q);
                i3dl2_set_format(r, 1, 2, 48000, 16);
                t[k] = 1e9;
                s_r = 1;
                fill(src, 1, 960, 2);
                for (int pass = 0; pass < 5; pass++) {
                    const double t0 = now();
                    for (int i = 0; i < 400; i++) { memcpy(p[0], src, 960 * 2); i3dl2_process(r, p[0], 480); }
                    const double at = now() - t0;
                    if (at < t[k]) t[k] = at;
                }
                i3dl2_free(r);
            }
            printf("quality %d, 16-bit stereo 48 kHz: %.1f -> %.1f us per 10 ms (%.1fx)\n", q, t[0] / 400 * 1e6, t[1] / 400 * 1e6, t[0] / t[1]);
        }
        return 0;
    }
    if (argc > 1) s_r = (uint32_t)atoi(argv[1]) * 2654435761u | 1;
    static const unsigned rates[] = { 48000, 44100, 22050, 11025, 8000, 96000, 1000 };
    int fails = 0, cases = 0;
    uint64_t frames = 0;
    for (unsigned f = 0; f < 3; f++) for (unsigned ch = 1; ch <= 2; ch++) for (int q = 0; q < 4; q++) for (int k = 0; k < 18; k++) {
        const int plain = k >= 14;              /* the original as it is (but for the lines it never leaves), or odd floats */
        const uint32_t fixes = I3DL2_FIX_RING | (plain && k < 16 ? 0 : I3DL2_FIX_HFROOT | I3DL2_FIX_SETQUALITY);
        const unsigned rate = k < 7 ? 48000 : k < 14 ? rates[k - 7] : k & 1 ? 22050 : 48000;
        i3dl2 *r[2];
        for (int i = 0; i < 2; i++) {
            r[i] = i3dl2_new(fixes | (i ? 0 : I3DL2_REF_KERNELS));
            i3dl2_set_quality(r[i], q);
            i3dl2_set_preset(r[i], (uint32_t)(k * 4 + q + (int)f + 5 * (int)ch) % 30);
            i3dl2_set_format(r[i], s_fmt[f].tag, ch, rate, s_fmt[f].bits);
        }
        int bad = 0;
        for (int b = 0; b < 60 && !bad; b++) {
            const uint32_t n = b % 5 == 4 ? 1 + rnd() % 40 : 1 + rnd() % 1500, bytes = n * ch * s_fmt[f].bits / 8;
            if (((k >= 5 && k < 9) || k == 14) && b % 6 == 5) {        /* a parameter moved while it plays */
                static const float lim[13][2] = { { -10000, 0 }, { -10000, 0 }, { 0, 10 }, { 0.1f, 20 }, { 0.1f, 2 }, { -10000, 1000 },
                    { 0, 0.3f }, { -10000, 2000 }, { 0, 0.1f }, { 0, 100 }, { 0, 100 }, { 20, 20000 }, { 0, 3 } };
                const int i = (int)(rnd() % 13);
                const float v = i == 12 ? (float)(rnd() % 4) : frnd(lim[i][0], lim[i][1]);
                i3dl2_set_param(r[0], i, v); i3dl2_set_param(r[1], i, v);
            }
            fill(src, f, n * ch, b >= 40 ? 0 : k >= 16 && b >= 20 && b % 7 == 0 ? 4 : (int)(rnd() % 4));
            for (int i = 0; i < 2; i++) { memcpy(p[i], src, bytes); i3dl2_process(r[i], p[i], n); }
            frames += n;
            if ((f == 2 ? !same_f(p[0], p[1], bytes) : memcmp(p[0], p[1], bytes) != 0) || !same(r[0], r[1])) bad = 1 + b;
        }
        if (bad) { printf("FAIL %u-bit %u ch quality %d case %d (%u Hz): block %d differs\n", s_fmt[f].bits, ch, q, k, rate, bad - 1); fails++; }
        cases++;
        i3dl2_free(r[0]); i3dl2_free(r[1]);
    }
    if (fails) printf("test_i3dl2: %d of %d cases FAILED\n", fails, cases);
    else printf("test_i3dl2: all passed (%d cases, %llu frames bit-exact)\n", cases, (unsigned long long)frames);
    return fails != 0;
}
