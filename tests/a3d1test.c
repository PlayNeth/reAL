/* A3D 1.x (a3d.dll): an IDirectSound of Aureal's with IA3d and IA3d2 beside it.  What it answers, a line each, and what it
 * sounds like, to be recorded: for Windows 98 with Aureal's driver (tools/a3d-kit), and for reAL's (tests/a3d.sh).
 *
 *   a3d1test.exe            the answers
 *   a3d1test.exe record     noise around the listener and away from it, with SetHFAbsorbFactor
 *   a3d1test.exe sides      sounds to the right and the same to the left, short ones: for tests/a3d.sh, which listens to them
 *   a3d1test.exe manual     what the SDK's manual says and none of these tries: levels by the version registered, a rolloff
 *                           below 0.1, muting past the maximum, buffers in software, what happens when the card is full
 *   a3d1test.exe more       the rest, to be recorded too: rolloffs, Doppler, cones, modes, copies, buffers that are not 3D */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <mmreg.h>
#include <dsound.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "a3dcall.h"

DEFINE_GUID(C_A3d, 0xd8f1eee0, 0xf634, 0x11cf, 0x87, 0x00, 0x00, 0xa0, 0x24, 0x5d, 0x91, 0x8b);
DEFINE_GUID(I_A3d, 0xd8f1eee1, 0xf634, 0x11cf, 0x87, 0x00, 0x00, 0xa0, 0x24, 0x5d, 0x91, 0x8b);
DEFINE_GUID(I_A3d2, 0xfb80d1e0, 0x98d3, 0x11d1, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);
DEFINE_GUID(I_A3d3, 0xc398e560, 0xd90b, 0x11d1, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);
DEFINE_GUID(I_A3d4, 0xe4c40280, 0xccba, 0x11d2, 0x9d, 0xcf, 0x00, 0x50, 0x04, 0x11, 0x58, 0x2f);
DEFINE_GUID(I_KsProp, 0x31efac30, 0x515c, 0x11d0, 0xa9, 0xaa, 0x00, 0xaa, 0x00, 0x61, 0xbe, 0x93);
enum { ONE_SetOutputMode = 3, ONE_GetOutputMode, ONE_SetResourceManagerMode, ONE_GetResourceManagerMode, ONE_SetHFAbsorbFactor,
       ONE_GetHFAbsorbFactor, TWO_RegisterVersion, TWO_GetSoftwareCaps, TWO_GetHardwareCaps };

typedef HRESULT (WINAPI *create_t)(GUID *, IDirectSound **, IUnknown *);
static create_t s_create;
/* as the SDK's own A3dCreate does it */
static HRESULT WINAPI through_com(GUID *dev, IDirectSound **ds, IUnknown *outer)
{
    if (!ds) return E_INVALIDARG;
    HRESULT hr = CoCreateInstance(&C_A3d, outer, CLSCTX_INPROC_SERVER, &IID_IDirectSound, (void **)ds);
    if (SUCCEEDED(hr)) hr = IDirectSound_Initialize(*ds, dev);
    return hr;
}
static const struct { const GUID *g; const char *n; } s_if[] = { { &IID_IUnknown, "IUnknown" }, { &IID_IDirectSound, "IDirectSound" }, { &I_A3d, "IA3d" },
    { &I_A3d2, "IA3d2" }, { &I_A3d3, "IA3d3" }, { &I_A3d4, "IA3d4" }, { &IID_IDirectSound3DListener, "IDirectSound3DListener" }, { &I_KsProp, "IKsPropertySet" } };
#define SAY(...) do { printf(__VA_ARGS__); fflush(stdout); } while (0)

static void ask(void *o)
{
    for (int k = 0; k < 8; k++) {
        void *u = NULL;
        const HRESULT hr = (HRESULT)CALL(o, 0, P(s_if[k].g), P(&u));
        SAY("  %s %08lx", s_if[k].n, hr);
        if (SUCCEEDED(hr) && u) { SAY(", %s", u == o ? "the same" : "another"); SAY(", then %ld", CALL(u, 2)); }
        SAY("\n");
    }
}
static void output_mode(void *a)
{
    DWORD m[3] = { 99, 99, 99 };
    SAY("  mode: %08lx", CALL(a, ONE_GetOutputMode, P(&m[0]), P(&m[1]), P(&m[2])));
    SAY(" %lu %lu %lu\n", m[0], m[1], m[2]);
}
static void answers(void)
{
    IDirectSound *ds = NULL;
    void *a = NULL, *two = NULL;
    SAY("-- made through COM\n");
    for (int k = 0; k < 6; k++) {
        void *u = NULL;
        const HRESULT hr = CoCreateInstance(&C_A3d, NULL, CLSCTX_INPROC_SERVER, s_if[k].g, &u);
        SAY("  %s %08lx", s_if[k].n, hr);
        if (SUCCEEDED(hr) && u) SAY(", then %ld", CALL(u, 2));
        SAY("\n");
    }
    SAY("-- A3dCreate\n");
    SAY("  nowhere to put it %08lx\n", s_create(NULL, NULL, NULL));
    HRESULT hr = s_create(NULL, &ds, NULL);
    SAY("  %08lx\n", hr);
    if (FAILED(hr) || !ds) return;
    ask(ds);
    T(ds, 0, P(&I_A3d), P(&a)); T(ds, 0, P(&I_A3d2), P(&two));

    SAY("-- DirectSound's\n");
    DSCAPS c = { .dwSize = sizeof(c) };
    SAY("  caps %08lx", IDirectSound_GetCaps(ds, &c));
    SAY(": flags %lx, rates %lu %lu, primaries %lu, mixing %lu %lu %lu, free %lu %lu %lu, 3D %lu %lu %lu, free %lu %lu %lu\n", c.dwFlags,
        c.dwMinSecondarySampleRate, c.dwMaxSecondarySampleRate, c.dwPrimaryBuffers, c.dwMaxHwMixingAllBuffers, c.dwMaxHwMixingStaticBuffers,
        c.dwMaxHwMixingStreamingBuffers, c.dwFreeHwMixingAllBuffers, c.dwFreeHwMixingStaticBuffers, c.dwFreeHwMixingStreamingBuffers,
        c.dwMaxHw3DAllBuffers, c.dwMaxHw3DStaticBuffers, c.dwMaxHw3DStreamingBuffers, c.dwFreeHw3DAllBuffers, c.dwFreeHw3DStaticBuffers,
        c.dwFreeHw3DStreamingBuffers);
    DWORD sp = 0;
    SAY("  speakers %08lx", IDirectSound_GetSpeakerConfig(ds, &sp)); SAY(" %lx\n", sp);
    SAY("  initialised again %08lx\n", IDirectSound_Initialize(ds, NULL));
    SAY("  cooperative level %08lx\n", IDirectSound_SetCooperativeLevel(ds, g_w, DSSCL_PRIORITY));

    if (a) {
        SAY("-- IA3d\n");
        DWORD was[3] = { 0, 0, 0 };
        CALL(a, ONE_GetOutputMode, P(&was[0]), P(&was[1]), P(&was[2]));
        output_mode(a);
        T(a, ONE_GetOutputMode, P(NULL), P(NULL), P(NULL));
        static const DWORD om[][3] = { { 0, 0, 2 }, { 1, 0, 2 }, { 2, 0, 2 }, { 3, 0, 2 }, { 1, 1, 4 }, { 1, 0, 0 }, { 1, 0, 3 }, { 9, 9, 9 } };
        for (int k = 0; k < 8; k++) {
            SAY("  set to %lu %lu %lu: %08lx\n", om[k][0], om[k][1], om[k][2], CALL(a, ONE_SetOutputMode, D(om[k][0]), D(om[k][1]), D(om[k][2])));
            output_mode(a);
        }
        SAY("  put back: %08lx\n", CALL(a, ONE_SetOutputMode, D(was[0]), D(was[1]), D(was[2])));
        for (int k = -1; k < 6; k++) {
            DWORD v = 99;
            if (k >= 0) SAY("  manager set to %d: %08lx,", k, CALL(a, ONE_SetResourceManagerMode, D(k)));
            SAY("  manager %08lx", CALL(a, ONE_GetResourceManagerMode, P(&v))); SAY(" %lu\n", v);
        }
        static const float hf[] = { 0, -1, 0, 0.01f, 0.05f, 0.06f, 0.5f, 1, 2, 10, 1000, 1 };
        for (int k = 0; k < 12; k++) {
            float v = -9;
            if (k) SAY("  absorb set to %g: %08lx,", hf[k], CALL(a, ONE_SetHFAbsorbFactor, F(hf[k])));
            SAY("  absorb %08lx", CALL(a, ONE_GetHFAbsorbFactor, P(&v))); SAY(" %.5f\n", v);
        }
    }
    if (two) {
        SAY("-- IA3d2\n");
        static const DWORD ver[] = { 0, 10, 12, 20, 30, 40 };
        for (int k = 0; k < 6; k++) SAY("  version %lu: %08lx\n", ver[k], CALL(two, TWO_RegisterVersion, D(ver[k])));
        static const DWORD size[] = { 0, 4, 16, 20, 24, 28, 32, 36, 40, 44, 48, 64 };
        for (int w = 0; w < 2; w++) for (int k = 0; k < 12; k++) {
            DWORD v[24];
            for (int j = 0; j < 24; j++) v[j] = 0xdead;
            v[0] = size[k];
            SAY("  %s caps of %lu: %08lx", w ? "hardware" : "software", size[k], CALL(two, w ? TWO_GetHardwareCaps : TWO_GetSoftwareCaps, P(v)));
            for (int j = 0; j < 16 && v[j] != 0xdead; j++) SAY(" %lx", v[j]);
            SAY("\n");
        }
    }

    SAY("-- buffers\n");
    IDirectSoundBuffer *prim = NULL, *b = NULL, *dup = NULL;
    IDirectSound3DListener *l = NULL;
    IDirectSound3DBuffer *b3 = NULL;
    WAVEFORMATEX f = { WAVE_FORMAT_PCM, 1, 22050, 44100, 2, 16, 0 };
    DSBUFFERDESC d = { .dwSize = sizeof(DSBUFFERDESC1), .dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D };
    hr = IDirectSound_CreateSoundBuffer(ds, &d, &prim, NULL); SAY("  primary %08lx\n", hr);
    if (SUCCEEDED(hr) && prim) {
        ask(prim);
        SAY("  its format %08lx\n", IDirectSoundBuffer_SetFormat(prim, &f));
        IDirectSoundBuffer_QueryInterface(prim, &IID_IDirectSound3DListener, (void **)&l);
        DS3DLISTENER p = { .dwSize = sizeof(p) };
        if (l) SAY("  listener %08lx", IDirectSound3DListener_GetAllParameters(l, &p));
        if (l) SAY(": front %g %g %g, top %g %g %g, metre %g, rolloff %g, Doppler %g\n", p.vOrientFront.x, p.vOrientFront.y, p.vOrientFront.z,
            p.vOrientTop.x, p.vOrientTop.y, p.vOrientTop.z, p.flDistanceFactor, p.flRolloffFactor, p.flDopplerFactor);
    }
    static const DWORD fl[] = { 0, DSBCAPS_CTRL3D, DSBCAPS_CTRL3D | DSBCAPS_LOCHARDWARE, DSBCAPS_CTRL3D | DSBCAPS_LOCSOFTWARE, DSBCAPS_CTRL3D | DSBCAPS_STATIC,
        DSBCAPS_CTRL3D | DSBCAPS_CTRLPAN, DSBCAPS_CTRL3D | DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRLVOLUME };
    for (int st = 1; st <= 2; st++) for (int k = 0; k < 7; k++) {
        DSBCAPS bc = { .dwSize = sizeof(bc) };
        f.nChannels = st; f.nBlockAlign = 2 * st; f.nAvgBytesPerSec = 44100 * st;
        d.dwFlags = fl[k]; d.dwBufferBytes = 44100; d.lpwfxFormat = &f; b = NULL;
        hr = IDirectSound_CreateSoundBuffer(ds, &d, &b, NULL);
        SAY("  %s, flags %lx: %08lx", st == 2 ? "stereo" : "mono", fl[k], hr);
        if (SUCCEEDED(hr) && b) {
            void *u = NULL;
            hr = IDirectSoundBuffer_GetCaps(b, &bc); SAY(", caps %08lx %lx", hr, bc.dwFlags);
            hr = IDirectSoundBuffer_QueryInterface(b, &IID_IDirectSound3DBuffer, &u); SAY(", 3D %08lx", hr);
            if (u) IUnknown_Release((IUnknown *)u);
            IDirectSoundBuffer_Release(b);
        }
        SAY("\n");
    }
    f.nChannels = 1; f.nBlockAlign = 2; f.nAvgBytesPerSec = 44100;
    d.dwFlags = DSBCAPS_CTRL3D | DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRLVOLUME; b = NULL;
    if (SUCCEEDED(IDirectSound_CreateSoundBuffer(ds, &d, &b, NULL)) && b) {
        ask(b);
        IDirectSoundBuffer_QueryInterface(b, &IID_IDirectSound3DBuffer, (void **)&b3);
        DS3DBUFFER p = { .dwSize = sizeof(p) };
        if (b3) SAY("  3D buffer %08lx", IDirectSound3DBuffer_GetAllParameters(b3, &p));
        if (b3) SAY(": cone %lu %lu %ld, distance %g %g, mode %lu\n", p.dwInsideConeAngle, p.dwOutsideConeAngle, p.lConeOutsideVolume, p.flMinDistance, p.flMaxDistance, p.dwMode);
        hr = IDirectSound_DuplicateSoundBuffer(ds, b, &dup); SAY("  duplicate %08lx\n", hr);
        if (SUCCEEDED(hr) && dup) SAY("  let go %ld\n", IDirectSoundBuffer_Release(dup));
        hr = IDirectSoundBuffer_Play(b, 0, 0, DSBPLAY_LOOPING); SAY("  play %08lx\n", hr);
        DWORD st = 0, at = 0;
        Sleep(200);
        IDirectSoundBuffer_GetStatus(b, &st); IDirectSoundBuffer_GetCurrentPosition(b, &at, NULL);
        SAY("  status %lx, %s\n", st, at ? "moving" : "still");
        IDirectSoundBuffer_Stop(b);
        if (b3) SAY("  let go %ld\n", IDirectSound3DBuffer_Release(b3));
        SAY("  let go %ld\n", IDirectSoundBuffer_Release(b));
    }
    if (l) SAY("  let go %ld\n", IDirectSound3DListener_Release(l));
    if (prim) SAY("  let go %ld\n", IDirectSoundBuffer_Release(prim));
    if (two) SAY("  let go %ld\n", CALL(two, 2));
    if (a) SAY("  let go %ld\n", CALL(a, 2));
    SAY("  let go %ld\n", IDirectSound_Release(ds));
}

/* ---- to be recorded: tools/a3d-kit/look.py knows this order */
static void record(void)
{
    IDirectSound *ds = NULL;
    IDirectSoundBuffer *prim = NULL, *b = NULL;
    IDirectSound3DListener *l = NULL;
    IDirectSound3DBuffer *b3 = NULL;
    void *a = NULL, *p; DWORD n, x = 1;
    WAVEFORMATEX f = { WAVE_FORMAT_PCM, 1, 48000, 96000, 2, 16, 0 };
    DSBUFFERDESC d = { .dwSize = sizeof(DSBUFFERDESC1), .dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D };
    if (FAILED(s_create(NULL, &ds, NULL)) || !ds) { SAY("not made\n"); return; }
    IDirectSound_SetCooperativeLevel(ds, g_w, DSSCL_PRIORITY);
    CALL(ds, 0, P(&I_A3d), P(&a));
    if (SUCCEEDED(IDirectSound_CreateSoundBuffer(ds, &d, &prim, NULL))) IDirectSoundBuffer_QueryInterface(prim, &IID_IDirectSound3DListener, (void **)&l);
    d.dwFlags = DSBCAPS_CTRL3D | DSBCAPS_CTRLVOLUME | DSBCAPS_GLOBALFOCUS; d.dwBufferBytes = 96000; d.lpwfxFormat = &f;
    if (SUCCEEDED(IDirectSound_CreateSoundBuffer(ds, &d, &b, NULL))) IDirectSoundBuffer_QueryInterface(b, &IID_IDirectSound3DBuffer, (void **)&b3);
    if (!a || !l || !b3) { SAY("no %s\n", !a ? "IA3d" : !l ? "listener" : "3D buffer"); return; }
    n = 0; p = NULL;                                /* (Aureal's takes no notice of the flag: what it gives for it is told) */
    HRESULT hr = IDirectSoundBuffer_Lock(b, 0, 0, &p, &n, NULL, NULL, DSBLOCK_ENTIREBUFFER);
    SAY("Lock of the entire buffer: %08lx, %lu bytes\n", hr, n);
    if (SUCCEEDED(hr)) IDirectSoundBuffer_Unlock(b, p, 0, NULL, 0);
    hr = IDirectSoundBuffer_Lock(b, 0, 96000, &p, &n, NULL, NULL, 0);
    SAY("Lock of 96000 bytes: %08lx, %lu bytes\n", hr, n);
    if (SUCCEEDED(hr)) {
        for (DWORD k = 0; k < n / 2; k++) { x = x * 1664525u + 1013904223u; ((short *)p)[k] = (short)((int)(x >> 16) - 32768) / 4; }
        IDirectSoundBuffer_Unlock(b, p, n, NULL, 0);
    }
    /* its splash screen has been and gone: A3D mutes while it takes another program to be in front, and is told that none is */
    Sleep(500); come_to_front();
    SendMessageA(g_w, WM_ACTIVATEAPP, FALSE, 0); Sleep(200); SendMessageA(g_w, WM_ACTIVATEAPP, TRUE, 0); Sleep(200);
    IDirectSoundBuffer_Play(prim, 0, 0, DSBPLAY_LOOPING);
    static const char *const step[] = { "as made", "at the right", "with a volume", "with a rolloff of 1", "with an absorption of 1" };
    for (int k = 0; k < 5; k++) {                   /* (where it falls silent, if it does) */
        if (k == 1) IDirectSound3DBuffer_SetPosition(b3, 1, 0, 0, DS3D_IMMEDIATE);
        if (k == 2) IDirectSoundBuffer_SetVolume(b, 0);
        if (k == 3) IDirectSound3DListener_SetRolloffFactor(l, 1, DS3D_IMMEDIATE);
        if (k == 4) CALL(a, ONE_SetHFAbsorbFactor, F(1));
        SAY("%6lu %s\n", GetTickCount(), step[k]);
        IDirectSoundBuffer_SetCurrentPosition(b, 0); IDirectSoundBuffer_Play(b, 0, 0, 0); Sleep(1500);
    }
    DWORD om[3] = { 0, 0, 0 };                      /* headphones: how it tells the ears and the number of speakers, 1 for two */
    CALL(a, ONE_GetOutputMode, P(&om[0]), P(&om[1]), P(&om[2]));
    SAY("output mode %lu %lu %lu, to headphones %08lx\n", om[0], om[1], om[2], CALL(a, ONE_SetOutputMode, D(1), D(1), D(1)));
    static const struct { float x, z, absorb, roll; } to[] = {
        { 0, 1, 1, 1 }, { 1, 0, 1, 1 }, { 0, -1, 1, 1 }, { -1, 0, 1, 1 },
        { 0, 8, 1, 1 }, { 0, 32, 1, 1 }, { 0, 8, 0, 1 }, { 0, 32, 0, 1 }, { 0, 8, 3, 1 }, { 0, 32, 3, 1 },
        { 0, 32, 1, 0 }, { 0, 32, 3, 0 }, { 0, 32, 1, 2 }, { 0, 1, 1, 1 } };
    for (int k = 0; k < 14; k++) {
        IDirectSound3DListener_SetRolloffFactor(l, to[k].roll, DS3D_IMMEDIATE);
        CALL(a, ONE_SetHFAbsorbFactor, F(to[k].absorb));            /* (after the rolloff, which may set it too) */
        IDirectSound3DBuffer_SetPosition(b3, to[k].x, 0, to[k].z, DS3D_IMMEDIATE);
        Sleep(100);
        SAY("%6lu at %g %g, absorb %g, rolloff %g\n", GetTickCount(), to[k].x, to[k].z, to[k].absorb, to[k].roll);
        IDirectSoundBuffer_SetCurrentPosition(b, 0);
        IDirectSoundBuffer_Play(b, 0, 0, 0);
        Sleep(500);
        DWORD at = 0;
        IDirectSoundBuffer_GetCurrentPosition(b, &at, NULL);
        if (!k) SAY("  at byte %lu after 0.5 s, the window %s\n", at, in_front() ? "in front" : "NOT in front");
        Sleep(900);
    }
    CALL(a, ONE_SetOutputMode, D(om[0]), D(om[1]), D(om[2]));
    IDirectSound3DBuffer_Release(b3); IDirectSoundBuffer_Release(b); IDirectSound3DListener_Release(l); IDirectSoundBuffer_Release(prim);
    CALL(a, 2); IDirectSound_Release(ds);
}

/* the rest of it, a second of sound for each: rolloffs, absorptions, distances, Doppler, cones, modes, copies, plain buffers */
static IDirectSound *s_ds;
static IDirectSound3DListener *s_l;
static void *s_a;
static IDirectSoundBuffer *filled(DWORD flags, BOOL tone)
{
    WAVEFORMATEX f = { WAVE_FORMAT_PCM, 1, 48000, 96000, 2, 16, 0 };
    DSBUFFERDESC d = { .dwSize = sizeof(DSBUFFERDESC1), .dwFlags = flags | DSBCAPS_GLOBALFOCUS, .dwBufferBytes = 96000, .lpwfxFormat = &f };
    IDirectSoundBuffer *b = NULL;
    void *p; DWORD n, x = 1;
    const HRESULT hr = IDirectSound_CreateSoundBuffer(s_ds, &d, &b, NULL);
    if (FAILED(hr) || !b) { SAY("buffer with flags %lx: %08lx\n", flags, hr); return NULL; }
    if (SUCCEEDED(IDirectSoundBuffer_Lock(b, 0, 96000, &p, &n, NULL, NULL, 0))) {
        for (DWORD k = 0; k < n / 2; k++) {
            x = x * 1664525u + 1013904223u;
            ((short *)p)[k] = tone ? (short)(8000 * sin(k * 6.283185307 / 48)) : (short)((int)(x >> 16) - 32768) / 4;
        }
        IDirectSoundBuffer_Unlock(b, p, n, NULL, 0);
    }
    return b;
}
static void hear(IDirectSoundBuffer *b, const char *what)
{
    SAY("%6lu %s\n", GetTickCount(), what);
    IDirectSoundBuffer_SetCurrentPosition(b, 0); IDirectSoundBuffer_Play(b, 0, 0, 0); Sleep(1350);
    IDirectSoundBuffer_Stop(b); Sleep(50);
}
static void more(void)
{
    IDirectSoundBuffer *prim = NULL, *b, *tone, *plain, *copy = NULL;
    IDirectSound3DBuffer *b3 = NULL, *t3 = NULL, *c3 = NULL;
    DSBUFFERDESC d = { .dwSize = sizeof(DSBUFFERDESC1), .dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D };
    DWORD om[3] = { 0, 0, 0 };
    char t[80];
    if (FAILED(s_create(NULL, &s_ds, NULL)) || !s_ds) { SAY("not made\n"); return; }
    IDirectSound_SetCooperativeLevel(s_ds, g_w, DSSCL_PRIORITY);
    CALL(s_ds, 0, P(&I_A3d), P(&s_a));
    if (SUCCEEDED(IDirectSound_CreateSoundBuffer(s_ds, &d, &prim, NULL))) IDirectSoundBuffer_QueryInterface(prim, &IID_IDirectSound3DListener, (void **)&s_l);
    b = filled(DSBCAPS_CTRL3D | DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLFREQUENCY, FALSE); tone = filled(DSBCAPS_CTRL3D | DSBCAPS_CTRLVOLUME, TRUE);
    plain = filled(DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLPAN | DSBCAPS_CTRLFREQUENCY, FALSE);
    if (b) IDirectSoundBuffer_QueryInterface(b, &IID_IDirectSound3DBuffer, (void **)&b3);
    if (tone) IDirectSoundBuffer_QueryInterface(tone, &IID_IDirectSound3DBuffer, (void **)&t3);
    if (!s_a || !s_l || !b3 || !t3) { SAY("no %s\n", !s_a ? "IA3d" : !s_l ? "listener" : "3D buffer"); return; }
    Sleep(500); come_to_front();
    IDirectSoundBuffer_Play(prim, 0, 0, DSBPLAY_LOOPING);
    CALL(s_a, ONE_GetOutputMode, P(&om[0]), P(&om[1]), P(&om[2])); CALL(s_a, ONE_SetOutputMode, D(1), D(1), D(1));
#define POS(x, y, z) IDirectSound3DBuffer_SetPosition(b3, x, y, z, DS3D_IMMEDIATE)
#define ROLL(v) IDirectSound3DListener_SetRolloffFactor(s_l, v, DS3D_IMMEDIATE)
#define SOAK(v) CALL(s_a, ONE_SetHFAbsorbFactor, F(v))
    POS(0, 0, 1); ROLL(1); SOAK(1); hear(b, "1 ahead");
    POS(0, 0, 8);
    static const float roll[] = { 0.1f, 0.5f, 0.9f, 1.5f, 3, 10 }, soak[] = { 0.06f, 0.25f, 0.5f, 2, 5, 10 };
    for (int k = 0; k < 6; k++) { ROLL(roll[k]); SOAK(1); sprintf(t, "8 ahead, rolloff %g, then absorb 1", roll[k]); hear(b, t); }
    ROLL(1);
    for (int k = 0; k < 6; k++) { SOAK(soak[k]); sprintf(t, "8 ahead, absorb %g", soak[k]); hear(b, t); }
    for (int k = 0; k < 3; k++) {                   /* does a rolloff set the absorption as well? */
        float v = -1;
        SOAK(1); ROLL(1); SOAK(3); ROLL(k ? k == 1 ? 0.5f : 2 : 1);
        CALL(s_a, ONE_GetHFAbsorbFactor, P(&v)); sprintf(t, "8 ahead, absorb 3, then rolloff %g (reads %g)", k ? k == 1 ? 0.5 : 2.0 : 1.0, v); hear(b, t);
    }
    ROLL(1); SOAK(1);
    IDirectSound3DBuffer_SetMinDistance(b3, 4, DS3D_IMMEDIATE); hear(b, "8 ahead, minimum 4");
    IDirectSound3DBuffer_SetMinDistance(b3, 1, DS3D_IMMEDIATE); IDirectSound3DBuffer_SetMaxDistance(b3, 4, DS3D_IMMEDIATE); hear(b, "8 ahead, maximum 4");
    IDirectSound3DBuffer_SetMaxDistance(b3, 1e9f, DS3D_IMMEDIATE);
    IDirectSound3DListener_SetDistanceFactor(s_l, 2, DS3D_IMMEDIATE); hear(b, "8 ahead, distance factor 2"); IDirectSound3DListener_SetDistanceFactor(s_l, 1, DS3D_IMMEDIATE);
    static const struct { float x, y, z; const char *n; } to[] = { { 0, 1, 0, "1 above" }, { 0, -1, 0, "1 below" }, { 0.7071f, 0, 0.7071f, "1 right ahead" },
        { 0.7071f, 0, -0.7071f, "1 right behind" }, { 0.5f, 0, 0, "0.5 to the right" }, { 0.05f, 0, 0, "0.05 to the right" }, { 0, 0, 0, "at the listener" } };
    for (int k = 0; k < 7; k++) { POS(to[k].x, to[k].y, to[k].z); hear(b, to[k].n); }
    POS(0, 0, 1);
    IDirectSoundBuffer_SetVolume(b, -1000); hear(b, "1 ahead, volume -1000"); IDirectSoundBuffer_SetVolume(b, 0);
    IDirectSoundBuffer_SetFrequency(b, 32000); hear(b, "1 ahead, at 32000 Hz"); IDirectSoundBuffer_SetFrequency(b, 48000);
    IDirectSound3DListener_SetOrientation(s_l, 1, 0, 0, 0, 1, 0, DS3D_IMMEDIATE); hear(b, "1 ahead, the listener turned right");
    IDirectSound3DBuffer_SetMode(b3, DS3DMODE_HEADRELATIVE, DS3D_IMMEDIATE); hear(b, "1 ahead of the head, the listener turned right");
    IDirectSound3DListener_SetOrientation(s_l, 0, 0, 1, 0, 1, 0, DS3D_IMMEDIATE);
    IDirectSound3DBuffer_SetMode(b3, DS3DMODE_DISABLE, DS3D_IMMEDIATE); hear(b, "3D off"); IDirectSound3DBuffer_SetMode(b3, DS3DMODE_NORMAL, DS3D_IMMEDIATE);
    IDirectSound3DBuffer_SetConeAngles(b3, 60, 180, DS3D_IMMEDIATE); IDirectSound3DBuffer_SetConeOutsideVolume(b3, -2000, DS3D_IMMEDIATE);
    static const int turn[] = { 0, 20, 45, 60, 80, 100, 180 };
    for (int k = 0; k < 7; k++) {
        const float a = turn[k] * 0.017453293f;
        IDirectSound3DBuffer_SetConeOrientation(b3, sinf(a), 0, -cosf(a), DS3D_IMMEDIATE); sprintf(t, "1 ahead, a cone turned away by %d", turn[k]); hear(b, t);
    }
    IDirectSound3DBuffer_SetConeOutsideVolume(b3, 0, DS3D_IMMEDIATE);
    static const struct { float vs, vl, dop; } mv[] = { { 0, 0, 1 }, { 50, 0, 1 }, { -50, 0, 1 }, { 0, 50, 1 }, { 50, 0, 3 }, { -300, 0, 1 }, { -500, 0, 1 } };
    IDirectSound3DBuffer_SetPosition(t3, 0, 0, 1, DS3D_IMMEDIATE);
    for (int k = 0; k < 7; k++) {
        IDirectSound3DListener_SetDopplerFactor(s_l, mv[k].dop, DS3D_IMMEDIATE); IDirectSound3DListener_SetVelocity(s_l, 0, 0, mv[k].vl, DS3D_IMMEDIATE);
        IDirectSound3DBuffer_SetVelocity(t3, 0, 0, mv[k].vs, DS3D_IMMEDIATE);
        sprintf(t, "1000 Hz ahead, going %g, the listener %g, Doppler %g", mv[k].vs, mv[k].vl, mv[k].dop); hear(tone, t);
    }
    IDirectSound3DListener_SetDopplerFactor(s_l, 1, DS3D_IMMEDIATE); IDirectSound3DListener_SetVelocity(s_l, 0, 0, 0, DS3D_IMMEDIATE);
    POS(1, 0, 0);
    HRESULT hr = IDirectSound_DuplicateSoundBuffer(s_ds, b, &copy);
    SAY("a copy: %08lx\n", hr);
    if (SUCCEEDED(hr) && copy) {
        hear(copy, "a copy of the one to the right");
        if (SUCCEEDED(IDirectSoundBuffer_QueryInterface(copy, &IID_IDirectSound3DBuffer, (void **)&c3))) {
            IDirectSound3DBuffer_SetPosition(c3, -1, 0, 0, DS3D_IMMEDIATE); hear(copy, "the copy put to the left"); hear(b, "and the one to the right");
            IDirectSound3DBuffer_Release(c3);
        }
        IDirectSoundBuffer_Release(copy);
    }
    if (plain) {
        static const LONG vp[][2] = { { 0, 0 }, { -1000, 0 }, { 0, 1000 }, { 0, -1000 }, { -600, 600 } };
        for (int k = 0; k < 5; k++) {
            const HRESULT h1 = IDirectSoundBuffer_SetPan(plain, vp[k][1]), h2 = IDirectSoundBuffer_SetVolume(plain, vp[k][0]);
            LONG v = 1, q = 1;
            IDirectSoundBuffer_GetVolume(plain, &v); IDirectSoundBuffer_GetPan(plain, &q);
            sprintf(t, "not 3D, pan %ld (%lx), then volume %ld (%lx): read %ld %ld", vp[k][1], h1, vp[k][0], h2, q, v); hear(plain, t);
        }
        hr = IDirectSoundBuffer_SetVolume(plain, 0); hr = IDirectSoundBuffer_SetPan(plain, 1000);
        sprintf(t, "not 3D, volume 0, then pan 1000 (%lx)", hr); hear(plain, t);
        IDirectSoundBuffer_Release(plain);
    }
    CALL(s_a, ONE_SetOutputMode, D(om[0]), D(om[1]), D(om[2]));
    IDirectSound3DBuffer_Release(b3); IDirectSoundBuffer_Release(b); IDirectSound3DBuffer_Release(t3); IDirectSoundBuffer_Release(tone);
    IDirectSound3DListener_Release(s_l); IDirectSoundBuffer_Release(prim); CALL(s_a, 2); IDirectSound_Release(s_ds);
}

/* "RegisterVersion: a program that does not is taken for one of 1.0", which A3D 1.2 treats in another way (the SDK's notes) */
static void manual(void)
{
    static const char *const made[] = { "A3dCreate", "COM, no version", "COM, version 10", "COM, version 12" };
    char t[100];
    for (int way = 0; way < 4; way++) {
        IDirectSoundBuffer *prim = NULL, *b;
        IDirectSound3DBuffer *b3 = NULL;
        DSBUFFERDESC d = { .dwSize = sizeof(DSBUFFERDESC1), .dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D };
        void *two = NULL;
        HRESULT hr;
        s_ds = NULL; s_a = NULL; s_l = NULL;
        if (!way) hr = s_create(NULL, &s_ds, NULL);
        else {                                      /* (as the SDK's own A3dCreate: registered before it is initialised) */
            hr = CoCreateInstance(&C_A3d, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectSound, (void **)&s_ds);
            if (SUCCEEDED(hr) && s_ds && way > 1) {
                CALL(s_ds, 0, P(&I_A3d2), P(&two));
                if (two) { SAY("version: %08lx\n", CALL(two, TWO_RegisterVersion, D(way == 2 ? 10 : 12))); CALL(two, 2); }
            }
            if (SUCCEEDED(hr)) hr = IDirectSound_Initialize(s_ds, NULL);
        }
        SAY("-- %s: %08lx\n", made[way], hr);
        if (FAILED(hr) || !s_ds) continue;
        IDirectSound_SetCooperativeLevel(s_ds, g_w, DSSCL_PRIORITY);
        CALL(s_ds, 0, P(&I_A3d), P(&s_a));
        if (SUCCEEDED(IDirectSound_CreateSoundBuffer(s_ds, &d, &prim, NULL))) IDirectSoundBuffer_QueryInterface(prim, &IID_IDirectSound3DListener, (void **)&s_l);
        b = filled(DSBCAPS_CTRL3D | DSBCAPS_CTRLVOLUME, FALSE);
        if (b) IDirectSoundBuffer_QueryInterface(b, &IID_IDirectSound3DBuffer, (void **)&b3);
        if (!s_a || !s_l || !b3) { SAY("no %s\n", !s_a ? "IA3d" : !s_l ? "listener" : "3D buffer"); return; }
        Sleep(3000); come_to_front();                 /* (its splash screen, each time) */
        IDirectSoundBuffer_Play(prim, 0, 0, DSBPLAY_LOOPING);
        CALL(s_a, ONE_SetOutputMode, D(1), D(1), D(1));
        POS(0, 0, 1); hear(b, "1 ahead");
        POS(0, 0, 8); hear(b, "8 ahead");
        IDirectSound3DBuffer_SetMinDistance(b3, 4, DS3D_IMMEDIATE); hear(b, "8 ahead, minimum 4");
        IDirectSound3DBuffer_SetMinDistance(b3, 0.25f, DS3D_IMMEDIATE); hear(b, "8 ahead, minimum 0.25");
        IDirectSound3DBuffer_SetMinDistance(b3, 4, DS3D_IMMEDIATE);
        IDirectSound3DListener_SetDistanceFactor(s_l, 2, DS3D_IMMEDIATE); hear(b, "8 ahead, minimum 4, distance factor 2");
        IDirectSound3DBuffer_SetMinDistance(b3, 1, DS3D_IMMEDIATE); hear(b, "8 ahead, minimum 1, distance factor 2");
        IDirectSound3DListener_SetDistanceFactor(s_l, 0.25f, DS3D_IMMEDIATE); hear(b, "8 ahead, minimum 1, distance factor 0.25");
        IDirectSound3DListener_SetDistanceFactor(s_l, 1, DS3D_IMMEDIATE);
        if (!way) {
            IDirectSoundBuffer *m = NULL;
            IDirectSound3DBuffer *m3 = NULL;
            POS(0, 0, 32);
            static const float roll[] = { 1, 0.1f, 0.05f, 0.01f, 0 };
            for (int k = 0; k < 5; k++) { ROLL(roll[k]); SOAK(1); sprintf(t, "32 ahead, rolloff %g, then absorb 1", roll[k]); hear(b, t); }
            ROLL(1);
            m = filled(DSBCAPS_CTRL3D | DSBCAPS_CTRLVOLUME | DSBCAPS_MUTE3DATMAXDISTANCE, FALSE);
            if (m && SUCCEEDED(IDirectSoundBuffer_QueryInterface(m, &IID_IDirectSound3DBuffer, (void **)&m3))) {
                IDirectSound3DBuffer_SetPosition(m3, 0, 0, 8, DS3D_IMMEDIATE); IDirectSound3DBuffer_SetMaxDistance(m3, 4, DS3D_IMMEDIATE);
                hear(m, "8 ahead, maximum 4, to be mute there"); IDirectSound3DBuffer_Release(m3);
            }
            if (m) IDirectSoundBuffer_Release(m);
            m = filled(DSBCAPS_CTRL3D | DSBCAPS_CTRLVOLUME | DSBCAPS_LOCSOFTWARE, FALSE); m3 = NULL;
            if (m && SUCCEEDED(IDirectSoundBuffer_QueryInterface(m, &IID_IDirectSound3DBuffer, (void **)&m3))) {
                IDirectSound3DBuffer_SetPosition(m3, 1, 0, 0, DS3D_IMMEDIATE); hear(m, "in software, 1 to the right");
                IDirectSound3DBuffer_SetPosition(m3, 8, 0, 0, DS3D_IMMEDIATE); hear(m, "in software, 8 to the right"); IDirectSound3DBuffer_Release(m3);
            }
            if (m) IDirectSoundBuffer_Release(m);
            m = filled(DSBCAPS_CTRL3D | DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLPAN, FALSE);
            if (m) {
                hr = IDirectSoundBuffer_SetPan(m, -1500); LONG q = 1; IDirectSoundBuffer_GetPan(m, &q);
                sprintf(t, "a 3D buffer, pan -1500 (%lx, reads %ld)", hr, q); hear(m, t);
                if (SUCCEEDED(IDirectSoundBuffer_QueryInterface(m, &IID_IDirectSound3DBuffer, (void **)&m3))) {
                    IDirectSound3DBuffer_SetMode(m3, DS3DMODE_DISABLE, DS3D_IMMEDIATE); hear(m, "the same, its 3D off"); IDirectSound3DBuffer_Release(m3);
                }
                IDirectSoundBuffer_Release(m);
            }
            /* more than the card has, by the manager's mode */
            for (DWORD mode = 0; mode < 4; mode++) {
                static IDirectSoundBuffer *many[140];
                int made_ = 0, plays = 0, still = 0, moves = 0; HRESULT h1 = 0, h2 = 0; DSCAPS c = { .dwSize = sizeof(c) };
                CALL(s_a, ONE_SetResourceManagerMode, D(mode));
                WAVEFORMATEX f = { WAVE_FORMAT_PCM, 1, 22050, 44100, 2, 16, 0 };
                DSBUFFERDESC e = { .dwSize = sizeof(DSBUFFERDESC1), .dwFlags = DSBCAPS_CTRL3D | DSBCAPS_STATIC | DSBCAPS_LOCHARDWARE | DSBCAPS_GLOBALFOCUS, .dwBufferBytes = 22050, .lpwfxFormat = &f };
                IDirectSound_GetCaps(s_ds, &c);
                SAY("  manager %lu: 3D %lu, free %lu;", mode, c.dwMaxHw3DAllBuffers, c.dwFreeHw3DAllBuffers);
                for (; made_ < 140; made_++) {      /* (silent: what is in them is 0) */
                    void *p; DWORD n;
                    if (FAILED(h1 = IDirectSound_CreateSoundBuffer(s_ds, &e, &many[made_], NULL))) break;
                    if (SUCCEEDED(IDirectSoundBuffer_Lock(many[made_], 0, 22050, &p, &n, NULL, NULL, 0))) { memset(p, 0, n); IDirectSoundBuffer_Unlock(many[made_], p, n, NULL, 0); }
                }
                IDirectSound_GetCaps(s_ds, &c);
                SAY(" made %d (then %08lx), free %lu;", made_, h1, c.dwFreeHw3DAllBuffers);
                for (int k = 0; k < made_; k++) { const HRESULT h = IDirectSoundBuffer_Play(many[k], 0, 0, DSBPLAY_LOOPING); if (SUCCEEDED(h)) plays++; else if (!h2) h2 = h; }
                Sleep(200);
                for (int k = 0; k < made_; k++) { DWORD at = 0, st = 0; IDirectSoundBuffer_GetCurrentPosition(many[k], &at, NULL); IDirectSoundBuffer_GetStatus(many[k], &st); moves += at != 0; still += (st & DSBSTATUS_PLAYING) != 0; }
                SAY(" played %d (then %08lx), %d say so, %d move\n", plays, h2, still, moves);
                for (int k = 0; k < made_; k++) { IDirectSoundBuffer_Stop(many[k]); IDirectSoundBuffer_Release(many[k]); }
            }
            CALL(s_a, ONE_SetResourceManagerMode, D(0));
            /* "buffers in A3D are never lost" */
            hr = IDirectSound_SetCooperativeLevel(s_ds, g_w, DSSCL_WRITEPRIMARY);
            DWORD st = 99; IDirectSoundBuffer_GetStatus(b, &st);
            SAY("  to write the primary: %08lx, a buffer's status %lx, play %08lx\n", hr, st, IDirectSoundBuffer_Play(b, 0, 0, 0));
            IDirectSoundBuffer_Stop(b); IDirectSound_SetCooperativeLevel(s_ds, g_w, DSSCL_PRIORITY);
        }
        IDirectSound3DBuffer_Release(b3); IDirectSoundBuffer_Release(b); IDirectSound3DListener_Release(s_l); IDirectSoundBuffer_Release(prim);
        CALL(s_a, 2); IDirectSound_Release(s_ds);
    }
}

/* pairs: what the right ear hears of the first is what the left ear hears of the second.  tests/a3d1_sides.py knows this order */
static void sides(void)
{
    static const struct { float x, z, min, max; int cone; } at[] = { { 0, 1, 1, 1e9f, 0 }, { 0.06f, 0, 0.02f, 1e9f, 0 }, { -0.06f, 0, 0.02f, 1e9f, 0 },
        { 0.02f, 0.01f, 1, 1e9f, 0 }, { -0.02f, 0.01f, 1, 1e9f, 0 }, { 0.05f, 1, 1, 1e9f, 60 }, { -0.05f, 1, 1, 1e9f, -60 }, { 3, 3, 1, 1e9f, 0 },
        { -3, 3, 1, 1e9f, 0 }, { 0, 8, 1, 1e9f, 0 }, { 0, 8, 1, 4, 0 } };
    IDirectSoundBuffer *prim = NULL, *b;
    IDirectSound3DBuffer *b3 = NULL;
    DSBUFFERDESC d = { .dwSize = sizeof(DSBUFFERDESC1), .dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D };
    if (FAILED(s_create(NULL, &s_ds, NULL)) || !s_ds) { SAY("not made\n"); return; }
    IDirectSound_SetCooperativeLevel(s_ds, g_w, DSSCL_PRIORITY);
    IDirectSound_CreateSoundBuffer(s_ds, &d, &prim, NULL);
    b = filled(DSBCAPS_CTRL3D, FALSE);
    if (!b || FAILED(IDirectSoundBuffer_QueryInterface(b, &IID_IDirectSound3DBuffer, (void **)&b3))) { SAY("no 3D buffer\n"); return; }
    IDirectSoundBuffer_Play(prim, 0, 0, DSBPLAY_LOOPING);
    for (int k = 0; k < 11; k++) {
        const float a = at[k].cone * 0.017453293f;
        IDirectSound3DBuffer_SetMinDistance(b3, at[k].min, DS3D_DEFERRED); IDirectSound3DBuffer_SetMaxDistance(b3, at[k].max, DS3D_DEFERRED);
        IDirectSound3DBuffer_SetConeAngles(b3, at[k].cone ? 60 : 360, at[k].cone ? 180 : 360, DS3D_DEFERRED);
        IDirectSound3DBuffer_SetConeOutsideVolume(b3, at[k].cone ? -2000 : 0, DS3D_DEFERRED);
        IDirectSound3DBuffer_SetConeOrientation(b3, sinf(a), 0, -cosf(a), DS3D_DEFERRED);
        IDirectSound3DBuffer_SetPosition(b3, at[k].x, 0, at[k].z, DS3D_IMMEDIATE);
        IDirectSoundBuffer_SetCurrentPosition(b, 0); IDirectSoundBuffer_Play(b, 0, 0, 0); Sleep(500);
        IDirectSoundBuffer_Stop(b); Sleep(400);
    }
}

int main(int argc, char **argv)
{
    argc = output_to(argc, argv);
    CoInitialize(NULL);
    timeGetTime();                              /* (winmm.dll, as a game imports it: reAL's next to it loads reAL) */
    CloseHandle(thread(watchdog, (void *)(ULONG_PTR)180000));
    HMODULE h = LoadLibraryA("a3d.dll");
    SAY("a3d.dll %s", h ? "loads" : "does not load");
    s_create = h ? (create_t)(void *)GetProcAddress(h, "_A3dCreate@12") : NULL;       /* (Aureal's has its name so) */
    if (h && !s_create) s_create = (create_t)(void *)GetProcAddress(h, "A3dCreate");
    SAY(", A3dCreate %s\n", s_create ? "there" : "missing");
    if (!s_create) s_create = through_com;
    const BOOL two = argc > 1 && !strcmp(argv[1], "more"), man = argc > 1 && !strcmp(argv[1], "manual"), rec = two || man || (argc > 1 && !strcmp(argv[1], "record"));
    s_seen = rec;
    open_window();
    if (rec) come_to_front();
    if (argc > 1 && !strcmp(argv[1], "sides")) sides(); else if (man) manual(); else if (two) more(); else if (rec) record(); else answers();
    SAY("done\n");
    ExitProcess(0);
}
