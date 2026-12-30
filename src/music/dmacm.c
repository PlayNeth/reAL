/* reDM: the decoder for compressed waves, Windows' codecs (msacm32). */
#include <windows.h>
#include <mmreg.h>
#include <msacm.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "dmdls.h"

/* The format of a file as given can stop the program: codecs divide by its block and by the samples in one, and read
 * as many samples as it says from a block, which may not have them (Wine's do, unchecked) */
static BOOL sound(const WAVEFORMATEX *f)
{
    if (!f->nChannels || !f->nSamplesPerSec || !f->nBlockAlign) return FALSE;
    if (f->wFormatTag != WAVE_FORMAT_ADPCM && f->wFormatTag != WAVE_FORMAT_IMA_ADPCM) return TRUE;
    const BOOL ms = f->wFormatTag == WAVE_FORMAT_ADPCM;
    if (f->cbSize < 2) return FALSE;
    const DWORD samples = ((const IMAADPCMWAVEFORMAT *)f)->wSamplesPerBlock, head = (ms ? 7u : 4u) * f->nChannels;      /* (at the same place in both) */
    if (!samples || f->nBlockAlign < head) return FALSE;
    if (!ms && f->nChannels > 1) return samples <= (f->nBlockAlign - head) / head * 8u + 1;     /* (whole groups, 4 bytes to a channel) */
    const DWORD most = (f->nBlockAlign - head) * 2u / f->nChannels + (ms ? 2 : 1);
    return samples <= most && (!ms || most <= 0xffff);          /* (a codec counts a block's samples in 16 bits) */
}

/* compressed waves (dswave decodes through ACM: 6c783750): the whole file to PCM, in the format 'wavu' named or
 * acmFormatSuggest picks; and a DLS collection's (dmdls.c) */
int rm_acm_decode(const uint8_t *wfx, uint32_t wfxlen, const uint8_t *in, uint32_t inlen, uint8_t **out,
                      uint32_t *outlen, uint16_t *ch, uint32_t *rate, uint16_t *bits)
{
    uint32_t need = wfxlen < 18 ? 18 : wfxlen;
    WAVEFORMATEX *src = calloc(1, need + 64);
    if (!src) return 0;
    memcpy(src, wfx, wfxlen);
    if (wfxlen < 18) src->cbSize = 0;
    else if (src->cbSize > wfxlen - 18) src->cbSize = (WORD)(wfxlen - 18);    /* (the codec reads only what the file has) */
    if (!sound(src)) { free(src); return 0; }
    WAVEFORMATEX dst;
    memset(&dst, 0, sizeof(dst));
    dst.wFormatTag = WAVE_FORMAT_PCM;
    if (*ch && !*rate) {                /* (a DLS wave) */
        dst.nChannels = *ch; dst.wBitsPerSample = *bits;
        if (acmFormatSuggest(NULL, src, &dst, sizeof(dst), ACM_FORMATSUGGESTF_WFORMATTAG | ACM_FORMATSUGGESTF_NCHANNELS |
                             ACM_FORMATSUGGESTF_WBITSPERSAMPLE)) { free(src); return 0; }
    } else if (*ch) {
        dst.nChannels = *ch; dst.nSamplesPerSec = *rate; dst.wBitsPerSample = *bits;
        dst.nBlockAlign = (WORD)(dst.nChannels * dst.wBitsPerSample / 8);
        dst.nAvgBytesPerSec = dst.nSamplesPerSec * dst.nBlockAlign;
    } else if (acmFormatSuggest(NULL, src, &dst, sizeof(dst), ACM_FORMATSUGGESTF_WFORMATTAG)) { free(src); return 0; }
    HACMSTREAM has;
    if (acmStreamOpen(&has, NULL, src, &dst, NULL, 0, 0, ACM_STREAMOPENF_NONREALTIME)) { free(src); return 0; }
    DWORD osize = 0;
    if (acmStreamSize(has, inlen, &osize, ACM_STREAMSIZEF_SOURCE) || !osize || osize > 0x7fffffffu - dst.nBlockAlign) {
        acmStreamClose(has, 0); free(src); return 0;    /* (a codec's size near 4 GB wrapped the buffer's below) */
    }
    uint8_t *ib = malloc(inlen ? inlen : 1), *ob = malloc(osize + dst.nBlockAlign);
    if (!ib || !ob) { free(ib); free(ob); acmStreamClose(has, 0); free(src); return 0; }
    memcpy(ib, in, inlen);
    ACMSTREAMHEADER hd;
    memset(&hd, 0, sizeof(hd));
    hd.cbStruct = sizeof(hd); hd.pbSrc = ib; hd.cbSrcLength = inlen; hd.pbDst = ob; hd.cbDstLength = osize;
    int ok = 0;
    if (!acmStreamPrepareHeader(has, &hd, 0)) {
        ok = !acmStreamConvert(has, &hd, ACM_STREAMCONVERTF_BLOCKALIGN | ACM_STREAMCONVERTF_START | ACM_STREAMCONVERTF_END);
        acmStreamUnprepareHeader(has, &hd, 0);
    }
    acmStreamClose(has, 0);
    free(ib); free(src);
    if (!ok) { free(ob); return 0; }
    *out = ob; *outlen = hd.cbDstLengthUsed;
    *ch = dst.nChannels; *rate = dst.nSamplesPerSec; *bits = dst.wBitsPerSample;
    return 1;
}
