/* speedtest [nofixes] - how fast a sound plays at the ends of SetFrequency's range, the write cursor's lead there, and what a
 * duplicate takes of the pan: with the fixes as Windows does, and with fixes=false as ALchemy (docs/HISTORY.md, "DirectSound
 * as it is heard under ALchemy").  Listed for both in tests/expected/dsreg.txt */
#define COBJMACROS
#include <windows.h>
#include <dsound.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    const int raw = argc > 1 && !strcmp(argv[1], "nofixes");
    static const struct { DWORD own, set, fixed, alchemy; } c[] = {
        { 11025, 11025, 11025, 11025 }, { 11025, 30000, 30000, 30000 }, { 22050, 0, 22050, 2205 }, { 44100, 1000, 1000, 4410 },
        { 11025, 200000, 200000, 110250 } };
    IDirectSound *ds = NULL;
    int bad = 0;
    LARGE_INTEGER f, a, b;
    QueryPerformanceFrequency(&f);
    if (FAILED(DirectSoundCreate(NULL, &ds, NULL))) { printf("no DirectSound\n"); return 1; }
    IDirectSound_SetCooperativeLevel(ds, GetDesktopWindow(), DSSCL_NORMAL);
    for (unsigned i = 0; i < sizeof(c) / sizeof(*c); i++) {
        WAVEFORMATEX w = { WAVE_FORMAT_PCM, 1, c[i].own, c[i].own, 1, 8, 0 };
        DSBUFFERDESC d = { .dwSize = sizeof(d), .dwFlags = DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRLPAN | DSBCAPS_GLOBALFOCUS | DSBCAPS_GETCURRENTPOSITION2,
                           .dwBufferBytes = 400000, .lpwfxFormat = &w };
        IDirectSoundBuffer *s = NULL, *t = NULL;
        DWORD p0, p1, wr;
        if (FAILED(IDirectSound_CreateSoundBuffer(ds, &d, &s, NULL))) { printf("no buffer\n"); return 1; }
        IDirectSoundBuffer_Play(s, 0, 0, DSBPLAY_LOOPING);
        IDirectSoundBuffer_SetFrequency(s, c[i].set);
        Sleep(300);
        const double want = raw ? c[i].alchemy : c[i].fixed;
        double hz = 0, lead = 0;
        int ok = 0;
        for (int k = 0; k < 6 && !ok; k++) {    /* (more than once: Wine's output can run slow for a second as it starts) */
            IDirectSoundBuffer_GetCurrentPosition(s, &p0, NULL); QueryPerformanceCounter(&a);
            Sleep(1000);
            IDirectSoundBuffer_GetCurrentPosition(s, &p1, &wr); QueryPerformanceCounter(&b);
            hz = (double)((p1 + 400000 - p0) % 400000) * (double)f.QuadPart / (double)(b.QuadPart - a.QuadPart);
            lead = (double)((wr + 400000 - p1) % 400000) / want;
            ok = hz > want * 0.85 && hz < want * 1.15 && lead > 0.014 && lead < 0.1;
        }
        printf("%s %lu Hz set to %lu: plays at %.0f, not %.0f; the write cursor %.0f ms ahead\n", ok ? "ok  " : "FAIL", c[i].own, c[i].set, hz, want, 1000 * lead);
        bad += !ok;
        if (!i) {
            LONG pan = 1;
            IDirectSoundBuffer_SetPan(s, -3000);
            const HRESULT hr = IDirectSound_DuplicateSoundBuffer(ds, s, &t);
            if (t) IDirectSoundBuffer_GetPan(t, &pan);
            const int same = SUCCEEDED(hr) && (raw ? pan == 0 : pan == -3000);
            printf("%s a duplicate of one at -3000: %08lx, pan %ld\n", same ? "ok  " : "FAIL", hr, pan);
            bad += !same;
            if (t) IDirectSoundBuffer_Release(t);
        }
        IDirectSoundBuffer_Release(s);
    }
    IDirectSound_Release(ds);
    printf("== %d failure(s)\n", bad);
    return bad != 0;
}
