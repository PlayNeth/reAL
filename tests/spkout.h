/* spkout.h - an output of a test program's own for the dsound.dll next to it, with every sample it writes measured: used by
 * spkprobe.c, eaxprobe.c and dsprobe.c.  The dsound.dll's IMMDevice::Activate answers with an IAudioClient made here, and the
 * system's GetSpeakerConfig (which ALchemy asks) with the layout: setup().  A level line: the case, then each speaker's
 * level in all, below 500 Hz and above 4 kHz (dB full scale; -200 silence); tools/spkcmp.py compares them. */
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <mmreg.h>
#include <dsound.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

DEFINE_GUID(SP_CLSID_MMDeviceEnumerator, 0xBCDE0395, 0xE52F, 0x467C, 0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E);
DEFINE_GUID(SP_IID_IMMDeviceEnumerator,  0xA95664D2, 0x9614, 0x4F35, 0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6);
DEFINE_GUID(SP_IID_IAudioClient,         0x1CB9AD4C, 0xDBFA, 0x4C32, 0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2);
DEFINE_GUID(SP_IID_IAudioRenderClient,   0xF294ACFC, 0x3146, 0x4483, 0xA7, 0xBF, 0xAD, 0xDC, 0xA7, 0xC2, 0x60, 0xE2);
DEFINE_GUID(SP_SUBTYPE_FLOAT,            0x00000003, 0x0000, 0x0010, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71);
DEFINE_GUID(SP_SUBTYPE_PCM,              0x00000001, 0x0000, 0x0010, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71);

#define P(...) do { printf(__VA_ARGS__); fflush(stdout); } while (0)
#define RATE 48000
#define T(...) do { if (s_trace) P(__VA_ARGS__); } while (0)       /* SPK_TRACE=1: what is asked of the output */
static int s_trace;
#define LOOP (RATE / 4)                 /* the noise's length: measured over exactly one, so it always reads the same */
#ifndef CAPTURE
#define CAPTURE LOOP                    /* the longest measurement, in frames */
#endif
#define MAXCH 8

static int s_ch, s_rate = RATE;        /* the output's channels and rate */
static DWORD s_mask, s_config;
static const char *s_names[MAXCH];
static HMODULE s_tested;

/* ------------------------------------------------------------------ the output */
static struct {
    IAudioClient client;
    IAudioRenderClient render;
    CRITICAL_SECTION cs;
    WAVEFORMATEXTENSIBLE wf;
    HANDLE event, thread;
    volatile LONG running;
    LARGE_INTEGER t0, f;
    UINT32 size, asked;
    INT64 written;                      /* frames, since Start */
    BYTE *buf;
    float cap[CAPTURE][MAXCH];          /* the measurement */
    UINT32 capn, want;
    int capturing;
    LONG inits;
} o;

static int is_float(const WAVEFORMATEX *f)
{
    return f->wFormatTag == WAVE_FORMAT_IEEE_FLOAT ||
           (f->wFormatTag == WAVE_FORMAT_EXTENSIBLE && IsEqualGUID(&((const WAVEFORMATEXTENSIBLE *)f)->SubFormat, &SP_SUBTYPE_FLOAT));
}
static INT64 played(void)
{
    LARGE_INTEGER t;
    if (!o.running) return 0;
    QueryPerformanceCounter(&t);
    return (INT64)((double)(t.QuadPart - o.t0.QuadPart) * o.wf.Format.nSamplesPerSec / (double)o.f.QuadPart);
}
static UINT32 padding(void)
{
    if (!o.running) return (UINT32)o.written;
    INT64 p = o.written - played();
    if (p < 0) {                        /* it ran dry: time goes on from here */
        QueryPerformanceCounter(&o.t0);
        o.written = p = 0;
    }
    return (UINT32)p;
}
static HRESULT WINAPI ac_QueryInterface(IAudioClient *i, REFIID r, void **p)
{
    T("  ac_QueryInterface\n");
    *p = IsEqualGUID(r, &IID_IUnknown) || IsEqualGUID(r, &SP_IID_IAudioClient) ? i : NULL;
    return *p ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI ac_AddRef(IAudioClient *i) { return 2; }
static ULONG WINAPI ac_Release(IAudioClient *i) { return 1; }
static HRESULT WINAPI ac_Initialize(IAudioClient *i, AUDCLNT_SHAREMODE m, DWORD fl, REFERENCE_TIME d, REFERENCE_TIME per, const WAVEFORMATEX *f, LPCGUID g)
{
    T("  ac_Initialize\n");
    EnterCriticalSection(&o.cs);
    memset(&o.wf, 0, sizeof(o.wf));
    memcpy(&o.wf, f, f->wFormatTag == WAVE_FORMAT_EXTENSIBLE ? sizeof(o.wf) : sizeof(WAVEFORMATEX));
    o.size = (UINT32)(d * f->nSamplesPerSec / 10000000);
    if (o.size < f->nSamplesPerSec / 50) o.size = f->nSamplesPerSec / 50;
    free(o.buf);
    o.buf = calloc(o.size, f->nBlockAlign);
    o.written = 0;
    o.running = 0;
    LeaveCriticalSection(&o.cs);
    if (!o.inits++) P("output opened: %u ch, %lu Hz, %u bit%s, mask %lx, %u frames, flags %lx\n", f->nChannels, f->nSamplesPerSec,
                      f->wBitsPerSample, is_float(f) ? " float" : "", f->wFormatTag == WAVE_FORMAT_EXTENSIBLE ? o.wf.dwChannelMask : 0, o.size, fl);
    return S_OK;
}
static HRESULT WINAPI ac_GetBufferSize(IAudioClient *i, UINT32 *n) { *n = o.size; return S_OK; }
static HRESULT WINAPI ac_GetStreamLatency(IAudioClient *i, REFERENCE_TIME *t) { *t = 100000; return S_OK; }
static HRESULT WINAPI ac_GetCurrentPadding(IAudioClient *i, UINT32 *n)
{
    EnterCriticalSection(&o.cs);
    *n = padding();
    LeaveCriticalSection(&o.cs);
    return S_OK;
}
static void mix_format(WAVEFORMATEXTENSIBLE *w)
{
    memset(w, 0, sizeof(*w));
    w->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    w->Format.nChannels = (WORD)s_ch;
    w->Format.nSamplesPerSec = s_rate;
    w->Format.wBitsPerSample = 32;
    w->Format.nBlockAlign = (WORD)(4 * s_ch);
    w->Format.nAvgBytesPerSec = s_rate * 4 * s_ch;
    w->Format.cbSize = 22;
    w->Samples.wValidBitsPerSample = 32;
    w->dwChannelMask = s_mask;
    w->SubFormat = SP_SUBTYPE_FLOAT;
}
static HRESULT WINAPI ac_IsFormatSupported(IAudioClient *i, AUDCLNT_SHAREMODE m, const WAVEFORMATEX *f, WAVEFORMATEX **c)
{
    T("  ac_IsFormatSupported\n");
    if (c) *c = NULL;
    return S_OK;
}
static HRESULT WINAPI ac_GetMixFormat(IAudioClient *i, WAVEFORMATEX **f)
{
    T("  ac_GetMixFormat\n");
    if (!(*f = CoTaskMemAlloc(sizeof(WAVEFORMATEXTENSIBLE)))) return E_OUTOFMEMORY;
    mix_format((WAVEFORMATEXTENSIBLE *)*f);
    return S_OK;
}
static HRESULT WINAPI ac_GetDevicePeriod(IAudioClient *i, REFERENCE_TIME *d, REFERENCE_TIME *m)
{
    T("  ac_GetDevicePeriod\n");
    if (d) *d = 100000;
    if (m) *m = 30000;
    return S_OK;
}
static HRESULT WINAPI ac_Start(IAudioClient *i)
{
    T("  ac_Start\n");
    EnterCriticalSection(&o.cs);
    QueryPerformanceCounter(&o.t0);
    o.running = 1;
    LeaveCriticalSection(&o.cs);
    return S_OK;
}
static HRESULT WINAPI ac_Stop(IAudioClient *i) { o.running = 0; return S_OK; }
static HRESULT WINAPI ac_Reset(IAudioClient *i) { o.written = 0; return S_OK; }
static HRESULT WINAPI ac_SetEventHandle(IAudioClient *i, HANDLE h) { o.event = h; return S_OK; }
static HRESULT WINAPI ac_GetService(IAudioClient *i, REFIID r, void **p)
{
    T("  ac_GetService\n");
    *p = IsEqualGUID(r, &SP_IID_IAudioRenderClient) ? &o.render : NULL;
    if (!*p) P("GetService: an interface not made here\n");
    return *p ? S_OK : E_NOINTERFACE;
}
static const IAudioClientVtbl s_acv = {
    ac_QueryInterface, ac_AddRef, ac_Release, ac_Initialize, ac_GetBufferSize, ac_GetStreamLatency, ac_GetCurrentPadding,
    ac_IsFormatSupported, ac_GetMixFormat, ac_GetDevicePeriod, ac_Start, ac_Stop, ac_Reset, ac_SetEventHandle, ac_GetService,
};
static HRESULT WINAPI rc_QueryInterface(IAudioRenderClient *i, REFIID r, void **p)
{
    T("  rc_QueryInterface\n");
    *p = IsEqualGUID(r, &IID_IUnknown) || IsEqualGUID(r, &SP_IID_IAudioRenderClient) ? i : NULL;
    return *p ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI rc_AddRef(IAudioRenderClient *i) { return 2; }
static ULONG WINAPI rc_Release(IAudioRenderClient *i) { return 1; }
static HRESULT WINAPI rc_GetBuffer(IAudioRenderClient *i, UINT32 n, BYTE **p)
{
    if (n > o.size) return AUDCLNT_E_BUFFER_TOO_LARGE;
    o.asked = n;
    *p = o.buf;
    return S_OK;
}
static HRESULT WINAPI rc_ReleaseBuffer(IAudioRenderClient *i, UINT32 n, DWORD fl)
{
    EnterCriticalSection(&o.cs);
    const WAVEFORMATEX *f = &o.wf.Format;
    const int flt = is_float(f);
    padding();
    o.written += n;
    for (UINT32 k = 0; k < n && o.capturing && o.capn < o.want; k++, o.capn++)
        for (int c = 0; c < f->nChannels && c < MAXCH; c++) {
            const BYTE *s = o.buf + k * f->nBlockAlign + c * (f->wBitsPerSample / 8);
            o.cap[o.capn][c] = (fl & AUDCLNT_BUFFERFLAGS_SILENT) ? 0.0f : flt ? *(const float *)s :
                               f->wBitsPerSample == 16 ? *(const short *)s / 32768.0f : (float)(*(const int *)s / 2147483648.0);
        }
    LeaveCriticalSection(&o.cs);
    return S_OK;
}
static const IAudioRenderClientVtbl s_rcv = { rc_QueryInterface, rc_AddRef, rc_Release, rc_GetBuffer, rc_ReleaseBuffer };
static DWORD WINAPI ticker(LPVOID p)
{
    for (;;) { Sleep(5); if (o.running && o.event) SetEvent(o.event); }
    return 0;
}

/* ------------------------------------------------------------------ giving it to the dsound.dll tested */
static int from_tested(void *ret)
{
    HMODULE m = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, ret, &m);
    return m && m == s_tested;
}
static void *patch(void **slot, void *fn)
{
    DWORD old;
    void *was = *slot;
    VirtualProtect(slot, sizeof(*slot), PAGE_EXECUTE_READWRITE, &old);
    *slot = fn;
    VirtualProtect(slot, sizeof(*slot), old, &old);
    return was;
}
static HRESULT (WINAPI *s_activate)(IMMDevice *, REFIID, DWORD, PROPVARIANT *, void **);
static HRESULT WINAPI my_Activate(IMMDevice *d, REFIID r, DWORD ctx, PROPVARIANT *pv, void **p)
{
    if (IsEqualGUID(r, &SP_IID_IAudioClient) && from_tested(__builtin_return_address(0))) { T("  Activate\n"); *p = &o.client; return S_OK; }
    return s_activate(d, r, ctx, pv, p);
}
static HRESULT WINAPI my_GetSpeakerConfig(void *i, DWORD *c) { T("  the system's GetSpeakerConfig\n"); *c = s_config; return DS_OK; }

static int setup(void)
{
    o.client.lpVtbl = (IAudioClientVtbl *)&s_acv;
    o.render.lpVtbl = (IAudioRenderClientVtbl *)&s_rcv;
    InitializeCriticalSection(&o.cs);
    QueryPerformanceFrequency(&o.f);
    IMMDeviceEnumerator *en = NULL;
    IMMDevice *dev = NULL;
    HRESULT hr = CoCreateInstance(&SP_CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &SP_IID_IMMDeviceEnumerator, (void **)&en);
    if (SUCCEEDED(hr)) hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev);
    if (FAILED(hr)) { P("no sound output at all: %08lx\n", hr); return 0; }
    s_activate = patch((void **)&dev->lpVtbl->Activate, my_Activate);       /* (dev and en are kept, for the vtable's sake) */
    /* the system's dsound.dll, which ALchemy asks for the speakers */
    char path[MAX_PATH];
    GetSystemDirectoryA(path, sizeof(path));
    strcat(path, "\\dsound.dll");
    HMODULE m = LoadLibraryA(path);
    HRESULT (WINAPI *c1)(LPCGUID, IDirectSound **, IUnknown *) = m ? (void *)GetProcAddress(m, "DirectSoundCreate") : NULL;
    HRESULT (WINAPI *c8)(LPCGUID, IDirectSound8 **, IUnknown *) = m ? (void *)GetProcAddress(m, "DirectSoundCreate8") : NULL;
    IDirectSound *d1 = NULL;
    IDirectSound8 *d8 = NULL;
    HRESULT h1 = c1 ? c1(NULL, &d1, NULL) : E_FAIL, h8 = c8 ? c8(NULL, &d8, NULL) : E_FAIL;
    if (d1) patch((void **)&d1->lpVtbl->GetSpeakerConfig, my_GetSpeakerConfig);
    if (d8 && (void *)d8->lpVtbl != (void *)(d1 ? d1->lpVtbl : NULL)) patch((void **)&d8->lpVtbl->GetSpeakerConfig, my_GetSpeakerConfig);
    P("system dsound %s: %08lx %08lx\n", path, h1, h8);
    s_tested = LoadLibraryA(".\\dsound.dll");
    if (!s_tested) { P("no dsound.dll next to this program\n"); return 0; }
    if (s_tested == m) { P("the dsound.dll next to this program was not taken, but the system's\n"); return 0; }
    CreateThread(NULL, 0, ticker, NULL, 0, NULL);
    return 1;
}

/* ------------------------------------------------------------------ the measurements */
static IDirectSound8 *s_ds;
static double db(double ms) { return ms > 1e-20 ? 10.0 * log10(ms) : -200.0; }
static void capture(UINT32 frames)      /* the next so many written, from now */
{
    EnterCriticalSection(&o.cs);
    o.capn = 0;
    o.want = frames < CAPTURE ? frames : CAPTURE;
    o.capturing = 1;
    LeaveCriticalSection(&o.cs);
}
static void captured(const char *what)  /* all of them there; the case's name printed */
{
    for (UINT32 k = 0; k < 400 + o.want / 48 && o.capn < o.want; k++) Sleep(5);
    o.capturing = 0;
    P("%-44s", what);
    if (o.capn < o.want) {
        P(" NOTHING WRITTEN (%u frames)\n%s\n", o.capn, o.inits ? "the output was opened, and then nothing came" :
          "the output made here was never opened: this dsound.dll went another way (ALchemy: it may have given up and left "
          "everything to Windows' own)");
        ExitProcess(4);
    }
}
static void measure(const char *what)
{
    capture(LOOP);
    captured(what);
    const double a5 = 1.0 - exp(-2.0 * 3.14159265358979 * 500.0 / RATE), a4 = 1.0 - exp(-2.0 * 3.14159265358979 * 4000.0 / RATE);
    for (int c = 0; c < s_ch; c++) {
        double l1 = 0, l2 = 0, h1 = 0, h2 = 0, all = 0, lo = 0, hi = 0;
        for (int turn = 0; turn < 2; turn++)            /* (twice round: the first settles the filters) */
            for (int i = 0; i < LOOP; i++) {
                const double x = o.cap[i][c];
                l1 += a5 * (x - l1); l2 += a5 * (l1 - l2);
                h1 += a4 * (x - h1); h2 += a4 * (h1 - h2);
                if (!turn) continue;
                all += x * x; lo += l2 * l2; hi += (x - h2) * (x - h2);
            }
        P(" %s %6.1f %6.1f %6.1f", s_names[c], db(all / LOOP), db(lo / LOOP), db(hi / LOOP));
    }
    P("\n");
}

/* pink noise in one channel of n (only < 0: another in each), looping every quarter of a second */
static IDirectSoundBuffer *noise(int n, DWORD mask, int only, DWORD flags)
{
    WAVEFORMATEXTENSIBLE f;
    memset(&f, 0, sizeof(f));
    f.Format.wFormatTag = n > 2 ? WAVE_FORMAT_EXTENSIBLE : WAVE_FORMAT_PCM;
    f.Format.nChannels = (WORD)n;
    f.Format.nSamplesPerSec = RATE;
    f.Format.wBitsPerSample = 16;
    f.Format.nBlockAlign = (WORD)(2 * n);
    f.Format.nAvgBytesPerSec = RATE * 2 * n;
    f.Format.cbSize = n > 2 ? 22 : 0;
    f.Samples.wValidBitsPerSample = 16;
    f.dwChannelMask = mask;
    f.SubFormat = SP_SUBTYPE_PCM;
    DSBUFFERDESC bd = { sizeof(bd), flags | DSBCAPS_CTRLVOLUME | DSBCAPS_GLOBALFOCUS | DSBCAPS_LOCSOFTWARE, LOOP * 2 * n, 0, &f.Format, { 0 } };
    IDirectSoundBuffer *b = NULL;
    HRESULT hr = IDirectSound8_CreateSoundBuffer(s_ds, &bd, &b, NULL);
    if (!b) { P("CreateSoundBuffer(%d ch, flags %lx) %08lx\n", n, bd.dwFlags, hr); return NULL; }
    void *p; DWORD len;
    if (FAILED(IDirectSoundBuffer_Lock(b, 0, 0, &p, &len, NULL, NULL, DSBLOCK_ENTIREBUFFER))) return b;
    short *s = p;
    memset(p, 0, len);
    for (int c = 0; c < n; c++) {
        unsigned seed = 12345 + 7919 * (only < 0 ? c : 0);
        double b0 = 0, b1 = 0, b2 = 0;
        if (only >= 0 && c != only) continue;
        for (int i = 0; i < LOOP; i++) {
            seed = seed * 1103515245u + 12345u;
            const double w = ((seed >> 8) & 0xffff) / 32768.0 - 1.0;
            b0 = 0.99765 * b0 + w * 0.0990460; b1 = 0.96300 * b1 + w * 0.2965164; b2 = 0.57000 * b2 + w * 1.0526913;
            double v = (b0 + b1 + b2 + w * 0.1848) * 0.05;
            s[i * n + c] = (short)((v > 0.99 ? 0.99 : v < -0.99 ? -0.99 : v) * 32767.0);
        }
    }
    IDirectSoundBuffer_Unlock(b, p, len, NULL, 0);
    return b;
}
static void play(IDirectSoundBuffer *b, const char *what)
{
    IDirectSoundBuffer_Play(b, 0, 0, DSBPLAY_LOOPING);
    Sleep(400);
    measure(what);
}
static void place(IDirectSound3DBuffer *d, double az, double el, double r)
{
    const double k = 3.14159265358979 / 180.0;
    IDirectSound3DBuffer_SetPosition(d, (float)(sin(az * k) * cos(el * k) * r), (float)(sin(el * k) * r),
                                     (float)(cos(az * k) * cos(el * k) * r), DS3D_IMMEDIATE);
}

/* ------------------------------------------------------------------ the start */
static int layout(const char *name)     /* one of these */
{
    static const struct { const char *name; int ch; DWORD mask, config; const char *n[MAXCH]; } lay[] = {
        { "stereo", 2, 0x3, DSSPEAKER_STEREO, { "FL", "FR" } },
        { "phones", 2, 0x3, DSSPEAKER_HEADPHONE, { "FL", "FR" } },
        { "mono", 1, 0x4, DSSPEAKER_MONO, { "FC" } },
        { "surround", 4, 0x107, DSSPEAKER_SURROUND, { "FL", "FR", "FC", "BC" } },
        { "51side", 6, 0x60f, 9, { "FL", "FR", "FC", "LF", "SL", "SR" } },
        { "71wide", 8, 0xff, 7, { "FL", "FR", "FC", "LF", "BL", "BR", "S6", "S7" } },
        { "quad", 4, 0x33, DSSPEAKER_QUAD, { "FL", "FR", "BL", "BR" } },
        { "51", 6, 0x3f, 6, { "FL", "FR", "FC", "LF", "BL", "BR" } },
        { "71", 8, 0x63f, 8, { "FL", "FR", "FC", "LF", "BL", "BR", "SL", "SR" } },
    };
    int k = 0;
    const int n = sizeof(lay) / sizeof(lay[0]);
    while (k < n && strcmp(name, lay[k].name)) k++;
    if (k == n) return 0;
    s_ch = lay[k].ch; s_mask = lay[k].mask; s_config = lay[k].config;
    memcpy(s_names, lay[k].n, sizeof(s_names));
    return 1;
}
static DWORD WINAPI watchdog(LPVOID s) { Sleep((DWORD)(DWORD_PTR)s * 1000); P("TIMEOUT\n"); ExitProcess(3); return 0; }
static int begin(int seconds)           /* the DirectSound object of the dsound.dll tested; ended after so long */
{
    CreateThread(NULL, 0, watchdog, (void *)(DWORD_PTR)seconds, 0, NULL);
    CoInitialize(NULL);
    s_trace = getenv("SPK_TRACE") != NULL;
    if (!setup()) return 0;
    HRESULT (WINAPI *create)(LPCGUID, IDirectSound8 **, IUnknown *) = (void *)GetProcAddress(s_tested, "DirectSoundCreate8");
    HRESULT hr = create ? create(NULL, &s_ds, NULL) : E_FAIL;
    if (FAILED(hr)) { P("DirectSoundCreate8 %08lx\n", hr); return 0; }
    IDirectSound8_SetCooperativeLevel(s_ds, GetDesktopWindow(), DSSCL_PRIORITY);
    return 1;
}
