/* acttest - a DirectMusic port deactivated while it plays and activated again, as a game does that loses the focus.
 *
 *   acttest port    a CreatePort'ed port: a note held, one due while inactive, one due after; IDirectMusicPort::Activate
 *   acttest dm      the same by IDirectMusic::Activate
 *   acttest ctl     as port, for what isn't a note: a volume of 60 and the pedal down before, a volume of 127 due while
 *                   inactive and one of 20 due after
 *   acttest perf6   a segment (a scale, a note each 250 ms, over a held one) on a performance: Init and AddPort(NULL)
 *   acttest own     as perf6, with an IDirectMusic of the application's given to Init
 *   acttest early   as own, with an Activate(FALSE) before AddPort(NULL)
 *   acttest added   as own, with a port of CreatePort's, never activated before the end of the inactive stretch
 *   acttest perf8   the same with InitAudio
 *   acttest wave    as perf8, with a wave of 8 s (note 69's pitch) in place of the notes
 *   acttest stall   a port without a performance: once a second a click (a DirectSound buffer) and a note for 0.4 s later by
 *                   the master clock; something outside stops the output meanwhile (tests/stall.sh)
 *   acttest stall2  the same with a second port, made before the one played on; stall3: with two performances, whose
 *                   GetTime is compared with the master clock too; stall4: with one made after the port
 *   acttest stall5  reAL's own: as stall3, and after some notes DirectMusic's threads are held for 0.33 s while the output
 *                   plays on (and once for 1.3 s), let go in either order: the notes after each stay in time
 *   acttest same    a port without a performance: 60 notes on one key of 0.2 s, each one's end sent apart from the next one's
 *                   start for the same time; the sound is not to have a gap
 *   acttest storm   reAL's own: performances made and let go while two threads switch their IDirectMusic off and on
 *
 * Off after 1.6 s, on after 3.1.  What is heard is to be recorded (tests/acttest.py shows it); the marks are in
 * GetTickCount's time.  Under Microsoft's DLLs and reAL as tests/comcmp.sh does. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <dmusici.h>
#include <dmusicc.h>
#include <dsound.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <tlhelp32.h>

DEFINE_GUID(GUID_NULL_, 0,0,0,0,0,0,0,0,0,0,0);
#define P(...) do { printf(__VA_ARGS__); fflush(stdout); } while (0)
static DWORD s_t0;
static IDirectMusic *dm;
static IDirectMusicPerformance8 *perf;
static IDirectMusicPort *s_port;
static IReferenceClock *s_lat, *s_mast;

static void mark(const char *what, HRESULT hr)
{
    REFERENCE_TIME a = 0, b = 0;
    if (s_lat) IReferenceClock_GetTime(s_lat, &a);
    if (s_mast) IReferenceClock_GetTime(s_mast, &b);
    DMUS_SYNTHSTATS st;
    memset(&st, 0, sizeof(st)); st.dwSize = sizeof(st);
    HRESULT h2 = s_port ? IDirectMusicPort_GetRunningStats(s_port, &st) : E_FAIL;
    P("%6lu ms  %-24s %08lx", GetTickCount() - s_t0, what, hr);
    if (s_lat) P("  latency clock %+ld ms", (long)((a - b) / 10000));
    if (s_port) P("  stats %08lx voices %lu", h2, st.dwVoices);
    P("\n");
}
static void until(DWORD ms) { while (GetTickCount() - s_t0 < ms) Sleep(1); }
static void steps(DWORD to)
{
    DWORD t = GetTickCount() - s_t0;
    while (t + 250 < to) { t += 250; until(t); mark("", 0); }
    until(to);
}

static int build_midi(BYTE *m)
{
    static const BYTE head[] = { 'M','T','h','d',0,0,0,6,0,0,0,1,0,240, 'M','T','r','k',0,0,0,0, 0,0xff,0x51,3,0x07,0xa1,0x20,
                                 0,0xc0,79, 0,0xc1,79, 0,0x91,48,90 };
    int n = sizeof(head);
    memcpy(m, head, n);
    for (int k = 0; k < 28; k++) {      /* (120 a minute, 240 ticks a quarter: 120 ticks are 250 ms) */
        const BYTE e[] = { 0,0x90,60 + k,100, 110,0x80,60 + k,0, 10 };
        memcpy(m + n, e, 8); n += 8;
        m[n++] = 10; m[n++] = 0xb2; m[n++] = 7; m[n++] = 100;     /* (a delta needs an event: a volume on a silent channel) */
    }
    const BYTE tail[] = { 0,0x81,48,0, 0,0xff,0x2f,0 };
    memcpy(m + n, tail, sizeof(tail)); n += sizeof(tail);
    const int len = n - 22;
    m[18] = 0; m[19] = 0; m[20] = (BYTE)(len >> 8); m[21] = (BYTE)len;
    return n;
}

/* a wave file: a sine of 440 Hz, 8 s at 22050 Hz */
static int build_wave(BYTE *w)
{
    const DWORD n = 22050 * 8, len = 44 + n * 2;
    const DWORD hd[11] = { 0x46464952, len - 8, 0x45564157, 0x20746d66, 16, 0x00010001, 22050, 44100, 0x00100002, 0x61746164, n * 2 };
    memcpy(w, hd, 44);
    for (DWORD i = 0; i < n; i++) ((short *)(w + 44))[i] = (short)(8000 * sin(i * 440 * 2 * 3.14159265358979 / 22050));
    return (int)len;
}

static HRESULT activate(int whole, BOOL on)
{
    return whole || !s_port ? IDirectMusic_Activate(dm, on) : IDirectMusicPort_Activate(s_port, on);
}

static void port_test(int whole, int ctl)
{
    CoCreateInstance(&CLSID_DirectMusic, NULL, CLSCTX_INPROC, &IID_IDirectMusic, (void **)&dm);
    if (!dm) return;
    P("SetDirectSound %08lx\n", IDirectMusic_SetDirectSound(dm, NULL, GetDesktopWindow()));
    DMUS_PORTPARAMS7 pp;
    memset(&pp, 0, sizeof(pp)); pp.dwSize = sizeof(pp);
    HRESULT hr = IDirectMusic_CreatePort(dm, &GUID_NULL_, (DMUS_PORTPARAMS *)&pp, &s_port, NULL);
    P("CreatePort %08lx\n", hr);
    if (!s_port) return;
    P("Activate %08lx\n", activate(whole, TRUE));
    IDirectMusicLoader8 *ld = NULL;
    IDirectMusicCollection *c = NULL;
    IDirectMusicInstrument *in = NULL;
    IDirectMusicDownloadedInstrument *di = NULL;
    IDirectMusicBuffer *b = NULL;
    CoCreateInstance(&CLSID_DirectMusicLoader, NULL, CLSCTX_INPROC, &IID_IDirectMusicLoader8, (void **)&ld);
    DMUS_OBJECTDESC od;
    memset(&od, 0, sizeof(od)); od.dwSize = sizeof(od);
    od.guidClass = CLSID_DirectMusicCollection; od.guidObject = GUID_DefaultGMCollection;
    od.dwValidData = DMUS_OBJ_CLASS | DMUS_OBJ_OBJECT;
    P("the GM set %08lx\n", IDirectMusicLoader8_GetObject(ld, &od, &IID_IDirectMusicCollection, (void **)&c));
    if (!c) return;
    P("GetInstrument %08lx\n", IDirectMusicCollection_GetInstrument(c, 79, &in));
    if (in) { IDirectMusicInstrument_SetPatch(in, 0); P("Download %08lx\n", IDirectMusicPort_DownloadInstrument(s_port, in, &di, NULL, 0)); }
    DMUS_BUFFERDESC d;
    memset(&d, 0, sizeof(d)); d.dwSize = sizeof(d); d.cbBuffer = 256;
    IDirectMusic_CreateMusicBuffer(dm, &d, &b, NULL);
    IDirectMusicPort_GetLatencyClock(s_port, &s_lat);
    IDirectMusic_GetMasterClock(dm, NULL, &s_mast);
    REFERENCE_TIME now = 0;
    Sleep(2500);        /* (Microsoft's sink takes its time to start under Wine) */
    IReferenceClock_GetTime(s_mast, &now);
    s_t0 = GetTickCount();
    IDirectMusicBuffer_PackStructured(b, now + 1000000, 1, 0x00643c90);                    /* 60 held from 0.1 s */
    IDirectMusicBuffer_PackStructured(b, now + 22000000, 1, 0x00644390);                   /* 67 due while inactive */
    IDirectMusicBuffer_PackStructured(b, now + 24000000, 1, 0x00004380);
    IDirectMusicBuffer_PackStructured(b, now + 42000000, 1, 0x00644a90);                   /* 74 due after */
    IDirectMusicBuffer_PackStructured(b, now + 48000000, 1, 0x00004a80);
    if (ctl) {
        IDirectMusicBuffer_Flush(b);
        IDirectMusicBuffer_PackStructured(b, now + 500000, 1, 0x003c07b0);
        IDirectMusicBuffer_PackStructured(b, now + 500000, 1, 0x007f40b0);
        IDirectMusicBuffer_PackStructured(b, now + 1000000, 1, 0x00645490);                /* 84 for 0.3 s: the pedal holds it */
        IDirectMusicBuffer_PackStructured(b, now + 4000000, 1, 0x00005480);
        IDirectMusicBuffer_PackStructured(b, now + 22000000, 1, 0x007f07b0);
        IDirectMusicBuffer_PackStructured(b, now + 45000000, 1, 0x001407b0);
    }
    mark("PlayBuffer", IDirectMusicPort_PlayBuffer(s_port, b));
    steps(1600);
    mark("Activate(FALSE)", activate(whole, FALSE));
    IDirectMusicBuffer_Flush(b);
    IDirectMusicBuffer_PackStructured(b, 0, 1, 0x00644f90);                                /* 79, refused */
    mark("PlayBuffer, inactive", IDirectMusicPort_PlayBuffer(s_port, b));
    steps(3100);
    mark("Activate(TRUE)", activate(whole, TRUE));
    IDirectMusicBuffer_Flush(b);
    IReferenceClock_GetTime(s_mast, &now);
    IDirectMusicBuffer_PackStructured(b, now + 3000000, 1, 0x00645490);                    /* 84 for 0.3 s, 0.3 s on */
    IDirectMusicBuffer_PackStructured(b, now + 6000000, 1, 0x00005480);
    mark("PlayBuffer, active", IDirectMusicPort_PlayBuffer(s_port, b));
    steps(12000);        /* (longer than anything queued: does it come late?) */
    IDirectMusicPort_Activate(s_port, FALSE);
    if (di) IDirectMusicPort_UnloadInstrument(s_port, di);
}

static void latency(void)
{
    REFERENCE_TIME l = 0, n = 0;
    HRESULT hr = IDirectMusicPerformance8_GetLatencyTime(perf, &l);
    IDirectMusicPerformance8_GetTime(perf, &n, NULL);
    P("GetLatencyTime %08lx, %+ld ms from now\n", hr, (long)((l - n) / 10000));
}

static void perf_test(int dx8, char how)
{
    HRESULT hr;
    CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, &IID_IDirectMusicPerformance8, (void **)&perf);
    if (how && how != 'w') CoCreateInstance(&CLSID_DirectMusic, NULL, CLSCTX_INPROC, &IID_IDirectMusic, (void **)&dm);
    if (how && dm) IDirectMusic_SetDirectSound(dm, NULL, GetDesktopWindow());
    if (dx8) hr = IDirectMusicPerformance8_InitAudio(perf, &dm, NULL, NULL, DMUS_APATH_SHARED_STEREOPLUSREVERB, 64, DMUS_AUDIOF_ALL, NULL);
    else hr = IDirectMusicPerformance8_Init(perf, &dm, NULL, GetDesktopWindow());
    P("Init %08lx, the IDirectMusic's references %lu\n", hr, dm ? (IDirectMusic_AddRef(dm), IDirectMusic_Release(dm)) : 0);
    if (how == 'e') P("Activate %08lx\n", activate(1, FALSE));
    if (FAILED(hr)) return;
    if (how == 'a') {
        DMUS_PORTPARAMS7 pp;
        memset(&pp, 0, sizeof(pp)); pp.dwSize = sizeof(pp);
        pp.dwValidParams = DMUS_PORTPARAMS_EFFECTS; pp.dwEffectFlags = DMUS_EFFECT_REVERB;
        P("CreatePort %08lx\n", IDirectMusic_CreatePort(dm, &GUID_NULL_, (DMUS_PORTPARAMS *)&pp, &s_port, NULL));
        if (!s_port) return;
        P("AddPort %08lx\n", IDirectMusicPerformance8_AddPort(perf, s_port));
        P("AssignPChannelBlock %08lx\n", IDirectMusicPerformance8_AssignPChannelBlock(perf, 0, s_port, 1));
    } else if (!dx8) P("AddPort %08lx\n", IDirectMusicPerformance8_AddPort(perf, NULL));
    P("PChannelInfo %08lx\n", IDirectMusicPerformance8_PChannelInfo(perf, 0, &s_port, NULL, NULL));
    if (s_port) IDirectMusicPort_GetLatencyClock(s_port, &s_lat);
    IDirectMusic_GetMasterClock(dm, NULL, &s_mast);
    IDirectMusicLoader8 *ld = NULL;
    IDirectMusicSegment8 *seg = NULL;
    IDirectMusicSegmentState *ss = NULL;
    static BYTE m[400000];
    CoCreateInstance(&CLSID_DirectMusicLoader, NULL, CLSCTX_INPROC, &IID_IDirectMusicLoader8, (void **)&ld);
    DMUS_OBJECTDESC od;
    memset(&od, 0, sizeof(od)); od.dwSize = sizeof(od);
    od.guidClass = CLSID_DirectMusicSegment; od.dwValidData = DMUS_OBJ_CLASS | DMUS_OBJ_MEMORY;
    od.pbMemData = m; od.llMemLength = how == 'w' ? build_wave(m) : build_midi(m);
    P("GetObject %08lx\n", IDirectMusicLoader8_GetObject(ld, &od, &IID_IDirectMusicSegment8, (void **)&seg));
    if (!seg) return;
    if (how != 'w') IDirectMusicSegment8_SetParam(seg, &GUID_StandardMIDIFile, 0xffffffff, 0, 0, perf);
    P("Download %08lx\n", IDirectMusicSegment8_SetParam(seg, &GUID_Download, 0xffffffff, 0, 0, perf));
    Sleep(2500);        /* (Microsoft's sink takes its time to start under Wine) */
    s_t0 = GetTickCount();
    mark("PlaySegment", IDirectMusicPerformance8_PlaySegment(perf, (IDirectMusicSegment *)seg, 0, 0, &ss));
    steps(1600);
    mark("Activate(FALSE)", IDirectMusic_Activate(dm, FALSE));
    steps(3100);
    latency();
    mark("playing", IDirectMusicPerformance8_IsPlaying(perf, NULL, ss));
    mark("Activate(TRUE)", IDirectMusic_Activate(dm, TRUE));
    steps(6000);
    mark("playing", IDirectMusicPerformance8_IsPlaying(perf, NULL, ss));
    IDirectMusicPerformance8_Stop(perf, NULL, NULL, 0, 0);
    latency();
    IDirectMusicPerformance8_CloseDown(perf);
    P("after CloseDown its references %lu\n", (IDirectMusic_AddRef(dm), IDirectMusic_Release(dm)));
}

/* dsound.dll's threads that there are several of, a performance's or a port's each (the mixer is one alone) */
typedef LONG (WINAPI *ntqit)(HANDLE, int, void *, ULONG, ULONG *);
static int music_threads(HANDLE *th, int max)
{
    ntqit q = (ntqit)(void *)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQueryInformationThread");
    const BYTE *base = (const BYTE *)GetModuleHandleA("dsound.dll");     /* (from its header: XP's kernel32 has no GetModuleInformation) */
    const DWORD size = base ? ((const IMAGE_NT_HEADERS *)(base + ((const IMAGE_DOS_HEADER *)base)->e_lfanew))->OptionalHeader.SizeOfImage : 0;
    THREADENTRY32 te = { sizeof(te) };
    HANDLE all[64], snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    BYTE *at[64];
    int n = 0, k = 0;
    for (BOOL ok = Thread32First(snap, &te); ok && n < 64; ok = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != GetCurrentProcessId()) continue;
        HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
        BYTE *a = NULL;
        if (t && !q(t, 9, &a, sizeof(a), NULL) && a >= base && a < base + size) {
            all[n] = t; at[n++] = a;
        } else if (t) CloseHandle(t);
    }
    CloseHandle(snap);
    for (int i = 0; i < n; i++) {
        int same = 0;
        for (int j = 0; j < n; j++) same += at[j] == at[i];
        if (same > 1 && k < max) th[k++] = all[i]; else CloseHandle(all[i]);
    }
    return k;
}
static void hold(DWORD ms, int backwards)
{
    HANDLE th[32];
    const int n = music_threads(th, 32);
    for (int i = 0; i < n; i++) SuspendThread(th[i]);
    Sleep(ms);
    for (int i = 0; i < n; i++) { ResumeThread(th[backwards ? n - 1 - i : i]); Sleep(1); }
    for (int i = 0; i < n; i++) CloseHandle(th[i]);
    P("      %d threads held for %lu ms%s\n", n, (unsigned long)ms, backwards ? ", let go backwards" : "");
}

static void stall(int before, int same)
{
    static short clk[2205];
    WAVEFORMATEX wf = { WAVE_FORMAT_PCM, 1, 44100, 88200, 2, 16, 0 };
    DSBUFFERDESC bd = { sizeof(bd), DSBCAPS_GLOBALFOCUS, sizeof(clk), 0, &wf, { 0 } };
    IDirectSound *ds = NULL;
    IDirectSoundBuffer *click = NULL;
    IDirectMusicPerformance8 *perf2 = NULL;
    void *l; DWORD n;
    for (int i = 0; i < 441; i++) clk[i] = (short)(9000 * sin(i * 4000 * 2 * 3.14159265358979 / 44100));
    DirectSoundCreate(NULL, &ds, NULL);
    IDirectSound_SetCooperativeLevel(ds, GetDesktopWindow(), DSSCL_PRIORITY);
    IDirectSound_CreateSoundBuffer(ds, &bd, &click, NULL);
    if (!click) return;
    IDirectSoundBuffer_Lock(click, 0, 0, &l, &n, NULL, NULL, DSBLOCK_ENTIREBUFFER);
    memcpy(l, clk, n);
    IDirectSoundBuffer_Unlock(click, l, n, NULL, 0);
    CoCreateInstance(&CLSID_DirectMusic, NULL, CLSCTX_INPROC, &IID_IDirectMusic, (void **)&dm);
    IDirectMusic_SetDirectSound(dm, NULL, GetDesktopWindow());
    DMUS_PORTPARAMS7 pp;
    IDirectMusicPort *other = NULL;
    memset(&pp, 0, sizeof(pp)); pp.dwSize = sizeof(pp);
    if (before == 1) {
        IDirectMusic_CreatePort(dm, &GUID_NULL_, (DMUS_PORTPARAMS *)&pp, &other, NULL);
        if (other) IDirectMusicPort_Activate(other, TRUE);
        Sleep(500);
    } else if (before == 2 || before == 4) {
        CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, &IID_IDirectMusicPerformance8, (void **)&perf);
        P("Init %08lx\n", IDirectMusicPerformance8_Init(perf, &dm, NULL, GetDesktopWindow()));
        P("AddPort %08lx\n", IDirectMusicPerformance8_AddPort(perf, NULL));
        Sleep(500);
        CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, &IID_IDirectMusicPerformance8, (void **)&perf2);
        P("Init %08lx\n", IDirectMusicPerformance8_Init(perf2, &dm, NULL, GetDesktopWindow()));
        P("AddPort %08lx\n", IDirectMusicPerformance8_AddPort(perf2, NULL));
        Sleep(500);
    }
    memset(&pp, 0, sizeof(pp)); pp.dwSize = sizeof(pp);
    P("CreatePort %08lx\n", IDirectMusic_CreatePort(dm, &GUID_NULL_, (DMUS_PORTPARAMS *)&pp, &s_port, NULL));
    if (!s_port) return;
    IDirectMusicPort_Activate(s_port, TRUE);
    if (before == 3) {
        Sleep(500);
        CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, &IID_IDirectMusicPerformance8, (void **)&perf);
        P("Init %08lx\n", IDirectMusicPerformance8_Init(perf, &dm, NULL, GetDesktopWindow()));
        P("AddPort %08lx\n", IDirectMusicPerformance8_AddPort(perf, s_port));
    }
    IDirectMusicLoader8 *ld = NULL;
    IDirectMusicCollection *c = NULL;
    IDirectMusicInstrument *in = NULL;
    IDirectMusicDownloadedInstrument *di = NULL;
    IDirectMusicBuffer *b = NULL;
    CoCreateInstance(&CLSID_DirectMusicLoader, NULL, CLSCTX_INPROC, &IID_IDirectMusicLoader8, (void **)&ld);
    DMUS_OBJECTDESC od;
    memset(&od, 0, sizeof(od)); od.dwSize = sizeof(od);
    od.guidClass = CLSID_DirectMusicCollection; od.guidObject = GUID_DefaultGMCollection;
    od.dwValidData = DMUS_OBJ_CLASS | DMUS_OBJ_OBJECT;
    IDirectMusicLoader8_GetObject(ld, &od, &IID_IDirectMusicCollection, (void **)&c);
    if (!c) return;
    IDirectMusicCollection_GetInstrument(c, 79, &in);
    if (in) { IDirectMusicInstrument_SetPatch(in, 0); IDirectMusicPort_DownloadInstrument(s_port, in, &di, NULL, 0); }
    DMUS_BUFFERDESC d;
    memset(&d, 0, sizeof(d)); d.dwSize = sizeof(d); d.cbBuffer = 256;
    IDirectMusic_CreateMusicBuffer(dm, &d, &b, NULL);
    IDirectMusicPort_GetLatencyClock(s_port, &s_lat);
    IDirectMusic_GetMasterClock(dm, NULL, &s_mast);
    Sleep(before == 3 ? 300 : 2500);        /* (soon after the performance's clock took over) */
    LARGE_INTEGER f, q0, q;
    REFERENCE_TIME t0 = 0, t, lt;
    QueryPerformanceFrequency(&f);
    P("start\n");
    if (same) {
        IReferenceClock_GetTime(s_mast, &t0);
        t0 += 5000000;
        s_t0 = GetTickCount();
        for (int k = 0; k <= 60; k++) for (int on = 0; on < 2; on++) {
            until(k * 200 + on * 27);
            if (on ? k == 60 : !k) continue;
            IDirectMusicBuffer_Flush(b);
            IDirectMusicBuffer_PackStructured(b, t0 + k * 2000000, 1, on ? 0x00644890 : 0x00004880);
            IDirectMusicPort_PlayBuffer(s_port, b);
        }
        Sleep(1000);
        return;
    }
    s_t0 = GetTickCount();
    for (int k = 0; k < 14; k++) {
        until(k * 1000);
        IReferenceClock_GetTime(s_mast, &t);
        QueryPerformanceCounter(&q);
        IReferenceClock_GetTime(s_lat, &lt);
        if (!k) { t0 = t; q0 = q; }
        IDirectSoundBuffer_SetCurrentPosition(click, 0);
        IDirectSoundBuffer_Play(click, 0, 0, 0);
        IDirectMusicBuffer_Flush(b);
        IDirectMusicBuffer_PackStructured(b, t + 4000000, 1, 0x00644890);
        IDirectMusicBuffer_PackStructured(b, t + 6000000, 1, 0x00004880);
        HRESULT hr = IDirectMusicPort_PlayBuffer(s_port, b);
        P("%2d s  PlayBuffer %08lx  the master clock %+ld ms from the processor's, the latency clock %+ld ms from it\n", k, hr,
          (long)((t - t0) / 10000 - (q.QuadPart - q0.QuadPart) * 1000 / f.QuadPart), (long)((lt - t) / 10000));
        if (perf2) {
            REFERENCE_TIME a = 0, b2 = 0, m = 0;
            IReferenceClock_GetTime(s_mast, &m);
            IDirectMusicPerformance8_GetTime(perf, &a, NULL);
            IDirectMusicPerformance8_GetTime(perf2, &b2, NULL);
            if (before == 2) P("      the performances' %+ld and %+ld ms from it\n", (long)((a - m) / 10000), (long)((b2 - m) / 10000));
        }
        if (before == 4 && k > 1 && k < 10) { until(k * 1000 + 630); hold(330, k & 1); }
        if (before == 4 && k == 10) { until(k * 1000 + 630); hold(1300, 0); }
    }
    Sleep(1000);
}

static volatile LONG s_stop, s_turns;
static DWORD WINAPI switcher(LPVOID p)
{
    DWORD r = GetTickCount() ^ (DWORD)(ULONG_PTR)p;
    CoInitialize(NULL);
    while (!s_stop) {
        r = r * 1103515245 + 12345;
        IDirectMusic_Activate(dm, r >> 16 & 1);
        InterlockedIncrement(&s_turns);
        if (r >> 20 & 1) Sleep(r >> 24 & 7);
    }
    return 0;
}
static void storm(void)
{
    static BYTE m[2048];
    IDirectMusicLoader8 *ld = NULL;
    IDirectMusicSegment8 *seg = NULL;
    CoCreateInstance(&CLSID_DirectMusic, NULL, CLSCTX_INPROC, &IID_IDirectMusic, (void **)&dm);
    CoCreateInstance(&CLSID_DirectMusicLoader, NULL, CLSCTX_INPROC, &IID_IDirectMusicLoader8, (void **)&ld);
    if (!dm || !ld) return;
    IDirectMusic_SetDirectSound(dm, NULL, GetDesktopWindow());
    HANDLE th[2];
    for (int i = 0; i < 2; i++) th[i] = CreateThread(NULL, 0, switcher, (LPVOID)(ULONG_PTR)(i * 77 + 1), 0, NULL);
    int bad = 0;
    for (int k = 0; k < 40; k++) {
        IDirectMusicPerformance8 *pf = NULL;
        IDirectMusicSegmentState *ss = NULL;
        IDirectMusicPort *port = NULL;
        CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, &IID_IDirectMusicPerformance8, (void **)&pf);
        for (int again = 0; again < 1 + (k % 3 == 0); again++) {        /* (some initialised again after CloseDown) */
            HRESULT hr = k & 1 ? IDirectMusicPerformance8_InitAudio(pf, &dm, NULL, NULL, DMUS_APATH_SHARED_STEREOPLUSREVERB, 64, DMUS_AUDIOF_ALL, NULL)
                               : IDirectMusicPerformance8_Init(pf, &dm, NULL, GetDesktopWindow());
            if (FAILED(hr) || (!(k & 1) && FAILED(IDirectMusicPerformance8_AddPort(pf, NULL)))) bad++;
            if (!seg) {
                DMUS_OBJECTDESC od;
                memset(&od, 0, sizeof(od)); od.dwSize = sizeof(od);
                od.guidClass = CLSID_DirectMusicSegment; od.dwValidData = DMUS_OBJ_CLASS | DMUS_OBJ_MEMORY;
                od.pbMemData = m; od.llMemLength = build_midi(m);
                if (FAILED(IDirectMusicLoader8_GetObject(ld, &od, &IID_IDirectMusicSegment8, (void **)&seg))) { bad++; break; }
                IDirectMusicSegment8_SetParam(seg, &GUID_StandardMIDIFile, 0xffffffff, 0, 0, pf);
            }
            IDirectMusicSegment8_SetParam(seg, &GUID_Download, 0xffffffff, 0, 0, pf);
            if (FAILED(IDirectMusicPerformance8_PlaySegment(pf, (IDirectMusicSegment *)seg, 0, 0, &ss))) bad++;
            if (!port) IDirectMusicPerformance8_PChannelInfo(pf, 0, &port, NULL, NULL);
            Sleep(120);
            if (ss) { IDirectMusicSegmentState_Release(ss); ss = NULL; }
            IDirectMusicSegment8_SetParam(seg, &GUID_Unload, 0xffffffff, 0, 0, pf);
            IDirectMusicPerformance8_CloseDown(pf);
        }
        IDirectMusicPerformance8_Release(pf);
        if (port) { IDirectMusicPort_Activate(port, k & 1); IDirectMusicPort_Release(port); }   /* (it outlives the performance) */
    }
    InterlockedExchange(&s_stop, 1);
    P("storm: %d failed, the switchers %s\n", bad, WaitForMultipleObjects(2, th, TRUE, 5000) == WAIT_TIMEOUT ? "stuck" : "ended");
    if (s_turns < 1000) P("storm: only %ld turns\n", (long)s_turns);
}

int main(int argc, char **argv)
{
    const char *k = argc > 1 ? argv[1] : "port";
    IDirectSound *ds = NULL;
    CoInitialize(NULL);
    DirectSoundCreate(NULL, &ds, NULL);         /* (reAL is there from the start; reDM comes with it) */
    if (ds) IDirectSound_SetCooperativeLevel(ds, GetDesktopWindow(), DSSCL_PRIORITY);
    if (!strcmp(k, "port") || !strcmp(k, "dm") || !strcmp(k, "ctl")) port_test(k[0] == 'd', k[0] == 'c');
    else if (!strncmp(k, "stall", 5)) stall(k[5] ? k[5] - '1' : 0, 0);
    else if (!strcmp(k, "same")) stall(0, 1);
    else if (!strcmp(k, "storm")) storm();
    else perf_test(!strcmp(k, "perf8") || !strcmp(k, "wave"), k[0] == 'p' ? 0 : k[0]);
    P("done\n");
    ExitProcess(0);
}
