/* spkprobe - what a dsound.dll sends to each speaker of a quad, 5.1 or 7.1 output, without having one: the dsound.dll next
 * to it is given an output of this program's own (its IMMDevice::Activate answers with an IAudioClient made here, and the
 * system's GetSpeakerConfig with the layout), and every sample it writes there is measured.
 *   spkprobe.exe <quad|51|71>            pink noise from a mono 3D buffer all around, at elevations and distances; then
 *                                        2D buffers of 1, 2, 4, 6 and 8 channels, one channel at a time
 *   spkprobe.exe <stereo|quad|51|71> eax 3D disabled with EAX: what occlusion and the direct path's HF do to a mono, a
 *                                        stereo and a 6-channel 3D buffer; then an EAX 4 reverb loaded either way
 * Each line: the case, then each speaker's level in all, below 500 Hz and above 4 kHz (dB full scale; -200 silence).
 * tools/alchemy-kit's run10.bat runs it under ALchemy; tools/spkcmp.py compares two outputs. */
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
#define MAXCH 8

static int s_ch;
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
    float cap[LOOP][MAXCH];             /* the measurement */
    UINT32 capn;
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
    w->Format.nSamplesPerSec = RATE;
    w->Format.wBitsPerSample = 32;
    w->Format.nBlockAlign = (WORD)(4 * s_ch);
    w->Format.nAvgBytesPerSec = RATE * 4 * s_ch;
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
    for (UINT32 k = 0; k < n && o.capturing && o.capn < LOOP; k++, o.capn++)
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
static void measure(const char *what)
{
    EnterCriticalSection(&o.cs);
    o.capn = 0;
    o.capturing = 1;
    LeaveCriticalSection(&o.cs);
    for (int k = 0; k < 400 && o.capn < LOOP; k++) Sleep(5);
    o.capturing = 0;
    P("%-44s", what);
    if (o.capn < LOOP) {
        P(" NOTHING WRITTEN (%u frames)\n%s\n", o.capn, o.inits ? "the output was opened, and then nothing came" :
          "the output made here was never opened: this dsound.dll went another way (ALchemy: it may have given up and left "
          "everything to Windows' own)");
        ExitProcess(4);
    }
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
static void around(void)
{
    char w[80];
    IDirectSoundBuffer *b = noise(1, 0, 0, DSBCAPS_CTRL3D);
    IDirectSound3DBuffer *d = NULL;
    if (!b) return;
    IDirectSoundBuffer_QueryInterface(b, &IID_IDirectSound3DBuffer, (void **)&d);
    if (!d) return;
    IDirectSoundBuffer_Play(b, 0, 0, DSBPLAY_LOOPING);
    for (int az = 0; az < 360; az += 15) {
        place(d, az, 0, 1);
        snprintf(w, sizeof(w), "3D azimuth %d", az > 180 ? az - 360 : az);
        play(b, w);
    }
    static const int el[] = { 30, 60, 90, -30, -60 };
    for (unsigned k = 0; k < sizeof(el) / sizeof(el[0]); k++) for (int az = 0; az < 360; az += el[k] == 90 ? 360 : 45) {
        place(d, az, el[k], 1);
        snprintf(w, sizeof(w), "3D azimuth %d elevation %d", az > 180 ? az - 360 : az, el[k]);
        play(b, w);
    }
    static const double r[] = { 4, 0.4, 0.2, 0.05, 0 };
    for (unsigned k = 0; k < sizeof(r) / sizeof(r[0]); k++) for (int az = 0; az < 360; az += r[k] == 0 ? 360 : 90) {
        place(d, az, 0, r[k]);
        snprintf(w, sizeof(w), "3D azimuth %d distance %g", az > 180 ? az - 360 : az, r[k]);
        play(b, w);
    }
    place(d, 0, 0, 1);
    IDirectSound3DBuffer_SetMode(d, DS3DMODE_DISABLE, DS3D_IMMEDIATE);
    play(b, "3D disabled");
    IDirectSound3DBuffer_Release(d);
    IDirectSoundBuffer_Release(b);
    static const struct { int n; DWORD mask; } f[] = { { 1, 0 }, { 2, 0 }, { 4, 0x33 }, { 6, 0x3f }, { 6, 0x60f }, { 8, 0x63f }, { 8, 0xff } };
    for (unsigned k = 0; k < sizeof(f) / sizeof(f[0]); k++) for (int c = 0; c < f[k].n; c++) {
        if (!(b = noise(f[k].n, f[k].mask, c, 0))) break;
        snprintf(w, sizeof(w), "2D %d channels (%lx), channel %d", f[k].n, f[k].mask, c);
        play(b, w);
        IDirectSoundBuffer_Release(b);
    }
}

/* EAX 2's buffer properties, as games set them */
DEFINE_GUID(SP_EAX20_BUFFER, 0x0306A6A7, 0xB224, 0x11D2, 0x99, 0xE5, 0x00, 0x00, 0xE8, 0xD8, 0xC7, 0x22);
DEFINE_GUID(SP_EAX20_LISTENER, 0x0306A6A8, 0xB224, 0x11D2, 0x99, 0xE5, 0x00, 0x00, 0xE8, 0xD8, 0xC7, 0x22);
enum { B_DIRECT = 2, B_DIRECTHF, B_ROOM, B_ROOMHF, B_ROLLOFF, B_OBSTRUCTION, B_OBSTRUCTIONLF, B_OCCLUSION, L_ROOM = 2 };
static void eax_disabled(void)
{
    static const struct { int n; DWORD mask; } f[] = { { 1, 0 }, { 2, 0 }, { 6, 0x3f } };
    static const struct { DWORD prop; LONG v; const char *name; } set[] = {
        { 0, 0, "nothing" }, { B_DIRECTHF, -4000, "direct HF -40 dB" }, { B_OBSTRUCTION, -4000, "obstruction -40 dB" },
        { B_OCCLUSION, -4000, "occlusion -40 dB" }, { B_DIRECT, -2000, "direct -20 dB" },
    };
    for (unsigned k = 0; k < sizeof(f) / sizeof(f[0]); k++) {
        IDirectSoundBuffer *b = noise(f[k].n, f[k].mask, -1, DSBCAPS_CTRL3D);
        IDirectSound3DBuffer *d = NULL;
        IKsPropertySet *ks = NULL;
        char w[80];
        if (!b) continue;
        IDirectSoundBuffer_QueryInterface(b, &IID_IDirectSound3DBuffer, (void **)&d);
        IDirectSoundBuffer_QueryInterface(b, &IID_IKsPropertySet, (void **)&ks);
        if (!d || !ks) { P("no 3D or no property set on %d channels\n", f[k].n); continue; }
        LONG room = -10000, r2 = -10000;            /* (the reverb silent: only the direct path is wanted) */
        HRESULT h1 = IKsPropertySet_Set(ks, &SP_EAX20_LISTENER, L_ROOM, NULL, 0, &room, 4);
        HRESULT h2 = IKsPropertySet_Set(ks, &SP_EAX20_BUFFER, B_ROOM, NULL, 0, &r2, 4);
        P("%d channels: the listener's room %08lx, the buffer's %08lx\n", f[k].n, h1, h2);
        for (int off = 0; off < 2; off++) {
            IDirectSound3DBuffer_SetMode(d, off ? DS3DMODE_DISABLE : DS3DMODE_NORMAL, DS3D_IMMEDIATE);
            place(d, 0, 0, 1);
            for (unsigned p = 0; p < sizeof(set) / sizeof(set[0]); p++) {
                HRESULT hr = DS_OK;
                LONG zero = 0;
                if (set[p].prop) hr = IKsPropertySet_Set(ks, &SP_EAX20_BUFFER, set[p].prop, NULL, 0, (void *)&set[p].v, 4);
                snprintf(w, sizeof(w), "%d ch, 3D %s, %s%s", f[k].n, off ? "off" : "on", set[p].name, FAILED(hr) ? " (refused)" : "");
                play(b, w);
                if (set[p].prop) IKsPropertySet_Set(ks, &SP_EAX20_BUFFER, set[p].prop, NULL, 0, &zero, 4);
            }
        }
        IDirectSoundBuffer_Stop(b);
        IKsPropertySet_Release(ks);
        IDirectSound3DBuffer_Release(d);
        IDirectSoundBuffer_Release(b);
    }
}

/* EAX 4: a reverb put in a free slot, by LOADEFFECT and by the slot's ALLPARAMETERS (which leaves its properties zeroed):
 * what it is heard as, and after each property set on it since */
DEFINE_GUID(SP_EAX4_SLOT3,  0xefff08ea, 0xc7d8, 0x44ab, 0x93, 0xad, 0x6d, 0xbd, 0x5f, 0x91, 0x00, 0x64);
DEFINE_GUID(SP_EAX4_SOURCE, 0x1b86b823, 0x22df, 0x4eae, 0x8b, 0x3c, 0x12, 0x78, 0xce, 0x54, 0x42, 0x27);
DEFINE_GUID(SP_EAX4_REVERB, 0x0cf95c8f, 0xa3cc, 0x4849, 0xb0, 0xb6, 0x83, 0x2e, 0xcc, 0x18, 0x22, 0xdf);
enum { SLOT_ALL = 0x10001, SLOT_LOAD, S_DIRECT = 5, S_SENDPARAMS = 23, S_ACTIVE = 27, R_ROOM = 5, R_DECAY = 8, R_REFLECTIONS = 11, R_REVERB = 14,
       R_HFREF = 22, R_LFREF };
static void readback(IKsPropertySet *ks)
{
    DWORD w[28], n = 0;
    memset(w, 0, sizeof(w));
    HRESULT hr = IKsPropertySet_Get(ks, &SP_EAX4_SLOT3, 1, NULL, 0, w, sizeof(w), &n);
    P("   its properties %08lx, %lu bytes:", hr, n);
    for (int i = 0; i < 28; i++) P(" %lx", w[i]);
    P("\n");
}
static void slots(void)
{
    IDirectSoundBuffer *b = noise(1, 0, 0, DSBCAPS_CTRL3D);
    IDirectSound3DBuffer *d = NULL;
    IKsPropertySet *ks = NULL;
    if (!b) return;
    IDirectSoundBuffer_QueryInterface(b, &IID_IDirectSound3DBuffer, (void **)&d);
    IDirectSoundBuffer_QueryInterface(b, &IID_IKsPropertySet, (void **)&ks);
    if (!d || !ks) return;
    place(d, 0, 0, 1);
    const GUID none = { 0 };
    const struct { GUID g; LONG room, hf; } send = { SP_EAX4_SLOT3, 0, 0 };
    const GUID active[2] = { SP_EAX4_SLOT3, { 0 } };
    const LONG off = -10000;
#define SET(set, id, v) IKsPropertySet_Set(ks, &(set), id, NULL, 0, (void *)&(v), sizeof(v))
    for (int all = 0; all < 2; all++) {
        const struct { GUID g; LONG volume, lock; DWORD flags; } sp = { SP_EAX4_REVERB, 0, 1, 1 };
        P("slot 3 emptied %08lx\n", SET(SP_EAX4_SLOT3, SLOT_LOAD, none));
        if (all) P("a reverb by ALLPARAMETERS %08lx\n", SET(SP_EAX4_SLOT3, SLOT_ALL, sp));
        else P("a reverb by LOADEFFECT %08lx\n", SET(SP_EAX4_SLOT3, SLOT_LOAD, SP_EAX4_REVERB));
        P("source: active %08lx, send %08lx, direct off %08lx\n", SET(SP_EAX4_SOURCE, S_ACTIVE, active),
          SET(SP_EAX4_SOURCE, S_SENDPARAMS, send), SET(SP_EAX4_SOURCE, S_DIRECT, off));
        readback(ks);
        IDirectSoundBuffer_Play(b, 0, 0, DSBPLAY_LOOPING);
        Sleep(1500);
        play(b, all ? "reverb by ALLPARAMETERS" : "reverb by LOADEFFECT");
        static const struct { DWORD id; int f; float fv; LONG iv; const char *name; } set[] = {
            { R_ROOM, 0, 0, -600, "room -600" }, { R_DECAY, 1, 1.5f, 0, "decay 1.5" }, { R_REFLECTIONS, 0, 0, -1000, "reflections -1000" },
            { R_REVERB, 0, 0, 200, "reverb 200" }, { R_HFREF, 1, 5000, 0, "HF reference 5000" }, { R_LFREF, 1, 250, 0, "LF reference 250" },
        };
        for (unsigned k = 0; k < sizeof(set) / sizeof(set[0]); k++) {
            char w[80];
            HRESULT hr = set[k].f ? SET(SP_EAX4_SLOT3, set[k].id, set[k].fv) : SET(SP_EAX4_SLOT3, set[k].id, set[k].iv);
            Sleep(1200);
            snprintf(w, sizeof(w), "  then %s%s", set[k].name, FAILED(hr) ? " (refused)" : "");
            play(b, w);
        }
        readback(ks);
        IDirectSoundBuffer_Stop(b);
        Sleep(300);
    }
}

static DWORD WINAPI watchdog(LPVOID p) { Sleep(300000); P("TIMEOUT\n"); ExitProcess(3); return 0; }

int main(int argc, char **argv)
{
    static const struct { const char *name; int ch; DWORD mask, config; const char *n[MAXCH]; } lay[] = {
        { "stereo", 2, 0x3, DSSPEAKER_STEREO, { "FL", "FR" } },
        { "quad", 4, 0x33, DSSPEAKER_QUAD, { "FL", "FR", "BL", "BR" } },
        { "51", 6, 0x3f, 6, { "FL", "FR", "FC", "LF", "BL", "BR" } },
        { "71", 8, 0x63f, 8, { "FL", "FR", "FC", "LF", "BL", "BR", "SL", "SR" } },
    };
    int k = 0;
    while (k < 4 && (argc < 2 || strcmp(argv[1], lay[k].name))) k++;
    if (k == 4) { P("spkprobe <stereo|quad|51|71> [eax]\n"); return 2; }
    s_ch = lay[k].ch; s_mask = lay[k].mask; s_config = lay[k].config;
    memcpy(s_names, lay[k].n, sizeof(s_names));
    CreateThread(NULL, 0, watchdog, NULL, 0, NULL);
    CoInitialize(NULL);
    s_trace = getenv("SPK_TRACE") != NULL;
    P("spkprobe %s\n", lay[k].name);
    if (!setup()) return 1;
    HRESULT (WINAPI *create)(LPCGUID, IDirectSound8 **, IUnknown *) = (void *)GetProcAddress(s_tested, "DirectSoundCreate8");
    HRESULT hr = create ? create(NULL, &s_ds, NULL) : E_FAIL;
    if (FAILED(hr)) { P("DirectSoundCreate8 %08lx\n", hr); return 1; }
    IDirectSound8_SetCooperativeLevel(s_ds, GetDesktopWindow(), DSSCL_PRIORITY);
    DWORD sc = 0;
    IDirectSound8_GetSpeakerConfig(s_ds, &sc);
    P("speaker config %08lx\n", sc);
    DSBUFFERDESC pd = { sizeof(pd), DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D, 0, 0, NULL, { 0 } };
    IDirectSoundBuffer *prim = NULL;
    IDirectSound8_CreateSoundBuffer(s_ds, &pd, &prim, NULL);
    if (argc > 2 && !strcmp(argv[2], "eax")) { eax_disabled(); slots(); } else around();
    P("END\n");
    ExitProcess(0);
}
