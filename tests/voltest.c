/* voltest - reAL's own checks (nothing to compare with):
 *   the primary's GetStatus as soon as the last buffer is stopped, while CMSS-3D's tail still drains (reAL.ini:
 *   cmss=on);
 *   midiOutSetVolume's two sides on the synth and its reverb (reAL.ini: midi=on, midireverb=on; a gm.dls): with the
 *   right side at 0 nothing comes out of it, and at 0 on both sides what still rings stops too (REDM_DUMP);
 *   the mixer calls with a waveOut handle, against the same with the first device (waveout=on and reAL's winmm.dll).
 * Next to dsound.dll and winmm.dll, WINEDLLOVERRIDES=dsound,winmm=n,b under Wine.  Exit code: the checks failed. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int s_fail;
#define CHECK(c, ...) do { int ok_ = (c); printf("%s: ", ok_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); printf("\n"); \
                           fflush(stdout); s_fail += !ok_; } while (0)

static void primary(void)
{
    IDirectSound8 *ds = NULL;
    IDirectSoundBuffer *pb = NULL, *sb = NULL;
    WAVEFORMATEX f = { WAVE_FORMAT_PCM, 2, 44100, 176400, 4, 16, 0 };
    DSBUFFERDESC p, q;
    if (FAILED(DirectSoundCreate8(NULL, &ds, NULL))) { CHECK(0, "DirectSoundCreate8"); return; }
    IDirectSound8_SetCooperativeLevel(ds, GetDesktopWindow(), DSSCL_PRIORITY);
    memset(&p, 0, sizeof(p)); p.dwSize = sizeof(p); p.dwFlags = DSBCAPS_PRIMARYBUFFER;
    memset(&q, 0, sizeof(q)); q.dwSize = sizeof(q); q.dwFlags = DSBCAPS_GLOBALFOCUS; q.dwBufferBytes = 176400; q.lpwfxFormat = &f;
    IDirectSound8_CreateSoundBuffer(ds, &p, &pb, NULL);
    IDirectSound8_CreateSoundBuffer(ds, &q, &sb, NULL);
    if (!pb || !sb) { CHECK(0, "CreateSoundBuffer"); return; }
    void *m; DWORD n;
    if (SUCCEEDED(IDirectSoundBuffer_Lock(sb, 0, 0, &m, &n, NULL, NULL, DSBLOCK_ENTIREBUFFER))) {
        for (DWORD i = 0; i < n / 2; i++) ((short *)m)[i] = (short)(3000 * sin(i * 0.03));
        IDirectSoundBuffer_Unlock(sb, m, n, NULL, 0);
    }
    DWORD idle = 9, on = 9, off = 9;
    IDirectSoundBuffer_GetStatus(pb, &idle);
    IDirectSoundBuffer_Play(sb, 0, 0, DSBPLAY_LOOPING);
    Sleep(200);
    IDirectSoundBuffer_GetStatus(pb, &on);
    IDirectSoundBuffer_Stop(sb);
    IDirectSoundBuffer_GetStatus(pb, &off);
    CHECK(idle == 0 && on == (DSBSTATUS_PLAYING | DSBSTATUS_LOOPING) && off == 0,
          "primary status: idle %lx, playing %lx, just stopped %lx", idle, on, off);
    IDirectSound8_Release(ds);
}

static void midi(void)
{
    static const char dump[] = "voltest.raw";
    HMIDIOUT h;
    DeleteFileA(dump);
    SetEnvironmentVariableA("REDM_DUMP", dump);
    if (midiOutOpen(&h, MIDI_MAPPER, 0, 0, CALLBACK_NULL)) { CHECK(0, "midiOutOpen"); return; }
    midiOutSetVolume(h, 0x0000ffff);
    midiOutShortMsg(h, 0x7f5bb0);           /* the reverb send, the volume, a note */
    midiOutShortMsg(h, 0x7f07b0);
    midiOutShortMsg(h, 0x7f3c90);
    Sleep(1000);
    midiOutSetVolume(h, 0);
    Sleep(1000);
    midiOutClose(h);
    Sleep(200);
    FILE *f = fopen(dump, "rb");
    if (!f) { CHECK(0, "no dump (midi=on in reAL.ini?)"); return; }
    static short v[1 << 20];
    size_t n = fread(v, 4, sizeof(v) / 4, f);
    fclose(f);
    int pl = 0, pr = 0, tail = 0;
    size_t last = 0;
    for (size_t i = 0; i < n; i++) {
        if (abs(v[2 * i]) > pl) pl = abs(v[2 * i]);
        if (abs(v[2 * i + 1]) > pr) pr = abs(v[2 * i + 1]);
        if (v[2 * i] || v[2 * i + 1]) last = i;
    }
    for (size_t i = n > 11025 ? n - 11025 : 0; i < n; i++) if (abs(v[2 * i]) > tail) tail = abs(v[2 * i]);
    CHECK(pl > 1000 && pr == 0, "one side: peaks %d and %d", pl, pr);
    CHECK(tail == 0, "both at 0: peak %d at the end (the last sound %u of %u)", tail, (unsigned)last, (unsigned)n);
}

static void mixer(void)
{
    HWAVEOUT w;
    WAVEFORMATEX f = { WAVE_FORMAT_PCM, 1, 22050, 44100, 2, 16, 0 };
    if (waveOutOpen(&w, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL)) { CHECK(0, "waveOutOpen"); return; }
    MIXERLINEA a, b;
    memset(&a, 0, sizeof(a)); a.cbStruct = sizeof(a);
    b = a;
    UINT ia = 99, ib = 99;
    MMRESULT r1 = mixerGetID((HMIXEROBJ)w, &ia, MIXER_OBJECTF_HWAVEOUT), r2 = mixerGetID((HMIXEROBJ)0, &ib, MIXER_OBJECTF_WAVEOUT);
    CHECK(r1 == r2 && ia == ib, "mixerGetID: %u id %u, by device %u id %u", r1, ia, r2, ib);
    r1 = mixerGetLineInfoA((HMIXEROBJ)w, &a, MIXER_OBJECTF_HWAVEOUT | MIXER_GETLINEINFOF_DESTINATION);
    r2 = mixerGetLineInfoA((HMIXEROBJ)0, &b, MIXER_OBJECTF_WAVEOUT | MIXER_GETLINEINFOF_DESTINATION);
    CHECK(r1 == r2 && !memcmp(&a, &b, sizeof(a)), "mixerGetLineInfo: %u line %08lx, by device %u line %08lx",
          r1, a.dwLineID, r2, b.dwLineID);
    waveOutClose(w);
}

int main(void)
{
    primary();
    midi();
    mixer();
    printf(s_fail ? "voltest: %d FAILED\n" : "voltest: all passed\n", s_fail);
    return s_fail;
}
