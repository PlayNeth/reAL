/* test_wavesrev <in.raw> <ref.raw> <rate> <channels> [ingain mix time hfratio] [chunk]: run reAL's Waves reverb
 * port on 16-bit PCM and count samples that differ from dsdmo.dll's output (tools/dmgt: dmgt wavesrev)
 * test_wavesrev --self: when the first echo comes, at rates whose delays outgrow dsdmo's lines too */
#include "../src/music/wavesrev.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the first echo of an impulse, in 1/100 ms */
static int first_echo(wavesrev *w, int rate)
{
    int16_t *z = calloc((size_t)rate, 4);
    int i = 1;
    z[0] = z[1] = 30000;
    wavesrev_set(w, 0, 0, 1000, 0.001f);
    wavesrev_stereo16(w, z, (uint32_t)rate);
    while (i < rate && abs(z[2 * i]) < 200 && abs(z[2 * i + 1]) < 200) i++;
    free(z); wavesrev_free(w);
    return (int)((long long)i * 100000 / rate);
}
static int self_test(void)
{
    static const int rates[] = { 11025, 22050, 44100, 48000, 67000, 67001, 88200, 96000 };
    int fails = 0;
    for (unsigned k = 0; k < sizeof(rates) / sizeof(rates[0]); k++) {
        const int a = first_echo(wavesrev_new((uint32_t)rates[k]), rates[k]), b = first_echo(wavesrev_new_long((uint32_t)rates[k]), rates[k]);
        if (b < 3200 || b > 3280 || (rates[k] <= 67001 ? a != b : a > 1000)) {
            printf("FAIL wavesrev at %d Hz: the first echo after %d.%02d ms, with long lines %d.%02d\n", rates[k], a / 100, a % 100, b / 100, b % 100);
            fails++;
        }
    }
    if (!fails) printf("test_wavesrev --self: all passed\n");
    return fails != 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--self")) return self_test();
    if (argc < 5) return 2;
    FILE *f = fopen(argv[1], "rb"), *g = fopen(argv[2], "rb");
    if (!f || !g) return 1;
    fseek(f, 0, SEEK_END); long n = ftell(f) / 2; fseek(f, 0, SEEK_SET);
    int16_t *a = malloc(n * 2), *r = malloc(n * 2);
    if (fread(a, 2, n, f) != (size_t)n || fread(r, 2, n, g) != (size_t)n) return 1;
    int ch = atoi(argv[4]);
    wavesrev *w = wavesrev_new(atoi(argv[3]));
    if (argc > 8 && wavesrev_set(w, atof(argv[5]), atof(argv[6]), atof(argv[7]), atof(argv[8])) < 0) { fprintf(stderr, "bad params\n"); return 1; }
    long chunk = (argc > 9 ? atol(argv[9]) : 441) * ch;
    for (long o = 0; o < n; o += chunk) {
        long m = n - o < chunk ? n - o : chunk;
        if (ch == 2) wavesrev_stereo16(w, a + o, m / 2); else wavesrev_mono16(w, a + o, m);
    }
    long bad = 0, first = -1; int maxd = 0;
    for (long i = 0; i < n; i++) if (a[i] != r[i]) { bad++; if (first < 0) first = i; int d = abs(a[i] - r[i]); if (d > maxd) maxd = d; }
    printf("%ld samples, %ld differ (first %ld, max diff %d)\n", n, bad, first, maxd);
    return bad != 0;
}
