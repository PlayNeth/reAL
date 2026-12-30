/* rm_acm_decode (src/music/dmacm.c): formats the system's codecs decode are decoded, and those that would make a codec stop or go
 * past its memory are refused.  Run by tests/dlsacm.sh */
#include <windows.h>
#include <mmreg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "../src/music/dmdls.h"

static const struct { WORD tag, ch, block, samples; BOOL good; } s_f[] = {
    { 2, 1, 256, 500, TRUE }, { 2, 1, 70, 128, TRUE }, { 2, 2, 512, 500, TRUE }, { 2, 2, 1024, 1012, TRUE }, { 17, 1, 256, 505, TRUE },
    { 17, 1, 1024, 2041, TRUE }, { 17, 2, 512, 505, TRUE }, { 17, 2, 2048, 2041, TRUE }, { 7, 1, 1, 0, TRUE }, { 7, 2, 2, 0, TRUE },
    { 2, 1, 256, 501, FALSE }, { 2, 2, 512, 502, FALSE }, { 2, 1, 6, 2, FALSE }, { 2, 1, 256, 0, FALSE }, { 2, 0, 256, 500, FALSE }, { 2, 1, 0, 500, FALSE }, { 2, 1, 32785, 27, FALSE },
    { 17, 1, 256, 513, FALSE }, { 17, 1, 1024, 65533, FALSE }, { 17, 2, 516, 509, FALSE }, { 17, 2, 12, 5, FALSE }, { 17, 2, 7, 1, FALSE } };

int main(void)
{
    static const short coef[7][2] = { { 256, 0 }, { 512, -256 }, { 0, 0 }, { 192, 64 }, { 240, 0 }, { 460, -208 }, { 392, -232 } };
    int bad = 0;
    for (int k = 0; k < (int)(sizeof(s_f) / sizeof(s_f[0])); k++) {
        BYTE b[64] = { 0 };
        ADPCMWAVEFORMAT *f = (ADPCMWAVEFORMAT *)b;
        f->wfx.wFormatTag = s_f[k].tag; f->wfx.nChannels = s_f[k].ch; f->wfx.nBlockAlign = s_f[k].block;
        f->wfx.nSamplesPerSec = 22050; f->wfx.wBitsPerSample = s_f[k].tag == 7 ? 8 : 4;
        f->wfx.nAvgBytesPerSec = s_f[k].samples ? 22050u * s_f[k].block / s_f[k].samples : 22050u * s_f[k].block;
        if (s_f[k].tag != 7) { f->wfx.cbSize = s_f[k].tag == 2 ? 32 : 2; f->wSamplesPerBlock = s_f[k].samples; }
        if (s_f[k].tag == 2) { f->wNumCoef = 7; memcpy(f->aCoef, coef, sizeof(coef)); }
        const DWORD n = 20u * (s_f[k].block ? s_f[k].block : 256);
        BYTE *in = calloc(1, n);
        uint8_t *out = NULL; uint32_t len = 0, rate = 0; uint16_t ch = 0, bits = 0;
        const int ok = rm_acm_decode(b, 18u + f->wfx.cbSize, in, n, &out, &len, &ch, &rate, &bits);
        /* (the size too: every block whole) */
        const DWORD want = 20u * (s_f[k].samples ? s_f[k].samples : 1) * s_f[k].ch * 2;
        if (!!ok != s_f[k].good || (ok && len != want)) {
            printf("format %u, %u channels, block %u, %u samples: %s, %lu bytes\n", s_f[k].tag, s_f[k].ch, s_f[k].block, s_f[k].samples, ok ? "decoded" : "refused", (unsigned long)len);
            bad = 1;
        }
        free(in); free(out);
    }
    printf(bad ? "FAILED\n" : "ok\n");
    return bad;
}
