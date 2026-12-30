/* reAL: Aureal A3D 2.0 (IA3d4), for games that ask COM for it (a3d=on).
 *
 * A3D 2.0 is a COM library of its own (a3dapi.dll) that came with the sound card's drivers.  A game makes CLSID_A3dApi
 * and, where that works, plays its 3D sounds as A3D sources in place of DirectSound3D's: position, velocity, gain,
 * pitch and an "Eq" (0 dull to 1), with the level's walls handed over for occlusion and reflections.  Here a source is
 * one of reAL's own buffers with 3D control, so it goes through the same mixer, HRTF and speaker panning as the rest.
 *
 * Answers as Aureal's a3dapi.dll 3.02 does on Windows 11 without its card (tests/a3dtest.c nocoop) in the root's
 * calls, the listener, the matrices and the geometry's, but for what says that there is a card: here there is one, with
 * occlusion and reflections.  That DLL makes no source there: the sources and the rules below are the re-a3d-api
 * reconstruction's, how they sound since measured with Aureal's own driver (tools/a3d-kit).  What is worked out once a frame, in Flush, is in a3dwalk.c: what is set between two
 * Flushes waits for the second, a Play too; but Stop, a new position in the sound and Play on one that plays (looping or not)
 * act at once.
 *
 * Polygons stay from one Flush to the next until Clear.  A list records them once, to be called after each Clear (as
 * Unreal does, one for each surface of the level). */
#define COBJMACROS
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "real.h"
#include "a3d.h"
#include "a3d_int.h"

#define G(n, a, b, c, d0, d1, d2, d3, d4, d5, d6, d7) \
    static const GUID n = { a, b, c, { d0, d1, d2, d3, d4, d5, d6, d7 } }
G(CLSID_A3dApi_,    0x92fa2c24, 0x253c, 0x11d2, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);
G(IID_A3d3,         0xc398e560, 0xd90b, 0x11d1, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);
G(IID_A3d4,         0xe4c40280, 0xccba, 0x11d2, 0x9d, 0xcf, 0x00, 0x50, 0x04, 0x11, 0x58, 0x2f);
G(IID_A3dGeom,      0xc398e561, 0xd90b, 0x11d1, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);
G(IID_A3dSource,    0xc398e562, 0xd90b, 0x11d1, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);
G(IID_A3dListener,  0xc398e563, 0xd90b, 0x11d1, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);
G(IID_A3dList,      0xc398e564, 0xd90b, 0x11d1, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);
G(IID_A3dMaterial,  0xc398e565, 0xd90b, 0x11d1, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);

#define ERR(n) ((HRESULT)(0x80040000u | (n)))
enum { E_MEMORY = 1, E_OPENFILE = 9, E_CREATEBUF = 10, E_LOCKBUF = 12, E_BADWAVE = 14, E_NODATA = 15, E_STOP = 18, E_NEEDFMT = 19,
       E_NOTSOURCE = 21, E_DUPLICATE = 22, E_NOOUTPUT = 23, E_OUTSIDE = 26, E_NORMAL = 27, E_NOBEGIN = 28, E_BADBEGIN = 29,
       E_UNIMPL = 55, E_NOTREQ = 61, E_NOTSUP = 62, E_BEFOREINIT = 63, E_NATIVE = 65, E_BOXLATE = 67, E_FMTSET = 68, E_NOTIFY = 70,
       E_LISTCLOSED = 72, E_LISTNOTBEGUN = 73, E_CSONCE = 75 };

static const float s_id[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
/* One lock for all of A3D, never deleted: a source may be released on another thread (Unreal's timer does) while its
 * root goes.  Taken before the device's */
static CRITICAL_SECTION s_cs;
static INIT_ONCE s_once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK init_lock(INIT_ONCE *o, void *p, void **c) { (void)o; (void)p; (void)c; InitializeCriticalSection(&s_cs); return TRUE; }
#define ENTER() EnterCriticalSection(&s_cs)
#define LEAVE() LeaveCriticalSection(&s_cs)

/* the Eq's curve, SetEq's of the root and of a source */
static float eq_curve(float e)
{
    float c = e * (3.7264376f + e * (-17.449827f + e * (43.63063f + e * (-52.999165f + e * (27.087683f + e * (0.77741671f - e * 3.7731748f))))));
    return c < 0.0f ? 0.0f : c > 1.0f ? 1.0f : c;
}
static void mul(const float *a, const float *b, float *out)     /* a point goes through a, then b */
{
    float t[16];
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) {
        t[4 * i + j] = 0.0f;
        for (int k = 0; k < 4; k++) t[4 * i + j] += a[4 * i + k] * b[4 * k + j];
    }
    memcpy(out, t, sizeof(t));
}

static a3d_el *el_add(a3d_els *g, DWORD kind)
{
    if (g->n == g->cap) {
        const UINT32 cap = g->cap ? g->cap * 2 : 64;
        a3d_el *e = cap > 0x100000u ? NULL : g->e ? HeapReAlloc(GetProcessHeap(), 0, g->e, cap * sizeof(*e)) : HeapAlloc(GetProcessHeap(), 0, cap * sizeof(*e));
        if (!e) return NULL;
        g->e = e; g->cap = cap;
    }
    a3d_el *e = &g->e[g->n++];
    e->kind = kind;
    return e;
}
static void els_free(a3d_els *g) { if (g->e) HeapFree(GetProcessHeap(), 0, g->e); memset(g, 0, sizeof(*g)); }

/* ---------------------------------------------------------------- sources */
#define S(p) ((a3d_source *)(p))
/* a source's method, under the lock: s and its root (NULL once that is gone) */
#define SB a3d_source *s = S(p_); ENTER(); a3d_root *r = s->root; (void)r
#define SE(x) do { HRESULT h_ = (x); LEAVE(); return h_; } while (0)
#define NATIVE_OK (s->render & RM_NATIVE ? ERR(E_NATIVE) : S_OK)

static void source_quiet(a3d_source *s)     /* its reflections, before the sound is stopped */
{
    rl_buffer *b = rl_buffer_from_iface(s->buf);
    if (!b) return;
    rl_device *dev = rl_buffer_lock(b);
    rl_device_echo_drop(dev, b);
    LeaveCriticalSection(&dev->lock);
}
static void source_free_data(a3d_source *s)
{
    source_quiet(s);
    if (s->buf) IDirectSoundBuffer_Stop(s->buf);
    if (s->b3d) IDirectSound3DBuffer_Release(s->b3d);
    if (s->buf) IDirectSoundBuffer_Release(s->buf);
    s->b3d = NULL; s->buf = NULL;
    s->play = P_IDLE;
    HeapFree(GetProcessHeap(), 0, s->marks);
    s->marks = NULL; s->n_marks = 0;
}
static HRESULT WINAPI src_QueryInterface(void *p_, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_A3dSource)) return E_NOINTERFACE;
    InterlockedIncrement(&S(p_)->ref);
    *out = p_;
    return S_OK;
}
static ULONG WINAPI src_AddRef(void *p_) { return InterlockedIncrement(&S(p_)->ref); }
static ULONG WINAPI src_Release(void *p_)
{
    a3d_source *s = S(p_);
    const LONG n = InterlockedDecrement(&s->ref);
    if (n > 0) return n;
    ENTER();
    if (s->root) for (a3d_source **q = &s->root->sources; *q; q = &(*q)->next) if (*q == s) { *q = s->next; break; }
    source_free_data(s);
    LEAVE();
    HeapFree(GetProcessHeap(), 0, s);
    return 0;
}
/* a buffer just made is A3D's: EAX and DSSCL_WRITEPRIMARY are nothing to it (an A3D sound has no Restore to come back with) */
static void source_mark(a3d_source *s)
{
    rl_buffer *b = rl_buffer_from_iface(s->buf);
    if (!b) return;
    rl_device *dev = rl_buffer_lock(b);
    b->is_a3d = TRUE;
    b->lost = FALSE;
    LeaveCriticalSection(&dev->lock);
}
/* s->size bytes of s->fmt, 3D or native as its mode is now */
static BOOL src_buffer(a3d_root *r, a3d_source *s)
{
    DSBUFFERDESC d;
    memset(&d, 0, sizeof(d));
    d.dwSize = sizeof(d);
    d.dwFlags = DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLPAN | DSBCAPS_CTRLFREQUENCY;
    if (!(s->render & RM_NATIVE)) d.dwFlags = (d.dwFlags & ~DSBCAPS_CTRLPAN) | DSBCAPS_CTRL3D;
    if (!(s->type & 4)) d.dwFlags |= DSBCAPS_STATIC;
    d.dwBufferBytes = s->size;
    d.lpwfxFormat = &s->fmt;
    if (FAILED(IDirectSound_CreateSoundBuffer(r->ds, &d, &s->buf, NULL))) { s->buf = NULL; return FALSE; }
    if (d.dwFlags & DSBCAPS_CTRL3D) IDirectSoundBuffer_QueryInterface(s->buf, &IID_IDirectSound3DBuffer, (void **)&s->b3d);
    s->set_vol = 1; s->set_rate = 0; s->set_pan = 0;
    source_mark(s);
    return TRUE;
}
static HRESULT src_alloc(a3d_root *r, a3d_source *s, INT bytes)
{
    if (bytes < 1) return E_INVALIDARG;
    if (!s->has_fmt || !s->fmt.nSamplesPerSec) return ERR(E_NEEDFMT);
    if (!r || !r->ds) return ERR(E_BEFOREINIT);
    source_free_data(s);
    s->size = (DWORD)bytes;
    s->flat_only = FALSE;
    return src_buffer(r, s) ? S_OK : ERR(E_CREATEBUF);
}
/* "managed sources can be freely switched between native and A3D modes while they are playing" (the SDK): a sound loaded
 * for one gets a buffer of the other kind at the next Flush, goes on where it was, and starts with that Flush's values */
void a3d_source_remake(a3d_root *r, a3d_source *s)
{
    if (!s->buf || s->flat_only || !r->ds || !s->b3d == ((s->render & RM_NATIVE) != 0)) return;
    IDirectSoundBuffer *was = s->buf;
    IDirectSound3DBuffer *was3d = s->b3d;
    void *from = NULL, *to = NULL;
    DWORD n = 0, m = 0, at = 0, st = 0;
    s->b3d = NULL;
    if (!src_buffer(r, s)) {
        s->buf = was; s->b3d = was3d;
        s->flat_only = TRUE;                    /* (not tried again) */
        return;
    }
    if (SUCCEEDED(IDirectSoundBuffer_Lock(was, 0, s->size, &from, &n, NULL, NULL, 0))) {
        if (SUCCEEDED(IDirectSoundBuffer_Lock(s->buf, 0, s->size, &to, &m, NULL, NULL, 0))) {
            memcpy(to, from, n < m ? n : m);
            IDirectSoundBuffer_Unlock(s->buf, to, m, NULL, 0);
        }
        IDirectSoundBuffer_Unlock(was, from, 0, NULL, 0);
    }
    IDirectSoundBuffer_GetStatus(was, &st);
    IDirectSoundBuffer_GetCurrentPosition(was, &at, NULL);
    IDirectSoundBuffer_SetCurrentPosition(s->buf, at < s->size ? at : 0);
    if (s->play == P_PLAYING) s->play = st & DSBSTATUS_PLAYING ? P_PENDING : P_IDLE;
    rl_buffer *b = rl_buffer_from_iface(was);
    if (b) {                                    /* (it is not the sound that ends) */
        rl_device *dev = rl_buffer_lock(b);
        rl_device_echo_drop(dev, b);
        LeaveCriticalSection(&dev->lock);
        rl_buffer_notify(b, 0, NULL, TRUE);
    }
    a3d_echoes_off(s);
    b = rl_buffer_from_iface(s->buf);
    if (b) rl_buffer_notify(b, s->n_marks, s->marks, TRUE);
    IDirectSoundBuffer_Stop(was);
    if (was3d) IDirectSound3DBuffer_Release(was3d);
    IDirectSoundBuffer_Release(was);
}
/* a WAVE file in memory: its format and its data */
static HRESULT src_load(a3d_root *r, a3d_source *s, const BYTE *p, DWORD n)
{
    if (!p || n < 12 || memcmp(p, "RIFF", 4) || memcmp(p + 8, "WAVE", 4)) return ERR(E_BADWAVE);
    const BYTE *data = NULL;
    DWORD len = 0;
    WAVEFORMATEX fmt;
    memset(&fmt, 0, sizeof(fmt));
    for (DWORD at = 12; n - at >= 8; ) {
        DWORD c;
        memcpy(&c, p + at + 4, 4);
        const DWORD room = n - at - 8, use = c < room ? c : room;
        if (!memcmp(p + at, "fmt ", 4) && use >= 16) {
            memcpy(&fmt, p + at + 8, 16);
        } else if (!memcmp(p + at, "data", 4)) { data = p + at + 8; len = use; }
        if (use >= room) break;
        at += 8 + use + (use & 1);      /* (at most n: use < room) */
    }
    if (!data || !fmt.nBlockAlign || fmt.wFormatTag != WAVE_FORMAT_PCM) return ERR(E_BADWAVE);
    len -= len % fmt.nBlockAlign;
    if (!len) return ERR(E_BADWAVE);
    const WAVEFORMATEX old = s->fmt;            /* (kept if the new one is refused) */
    const BOOL had = s->has_fmt;
    s->fmt = fmt; s->has_fmt = TRUE;
    HRESULT hr = src_alloc(r, s, (INT)len);
    if (FAILED(hr)) { if (s->buf) { s->fmt = old; s->has_fmt = had; } return hr; }
    void *q; DWORD m;
    hr = IDirectSoundBuffer_Lock(s->buf, 0, len, &q, &m, NULL, NULL, 0);
    if (FAILED(hr)) return ERR(E_LOCKBUF);
    memcpy(q, data, m);
    IDirectSoundBuffer_Unlock(s->buf, q, m, NULL, 0);
    return S_OK;
}
static HRESULT WINAPI src_LoadWaveFile(void *p_, LPSTR name)
{
    if (!name) return E_POINTER;
    HANDLE f = CreateFileA(name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return ERR(E_OPENFILE);
    const DWORD n = GetFileSize(f, NULL);
    DWORD got = 0;
    BYTE *m = n && n < 0x10000000u ? HeapAlloc(GetProcessHeap(), 0, n) : NULL;
    HRESULT hr = m && ReadFile(f, m, n, &got, NULL) ? S_OK : ERR(E_OPENFILE);
    CloseHandle(f);
    if (SUCCEEDED(hr)) { SB; hr = src_load(r, s, m, got); LEAVE(); }
    if (m) HeapFree(GetProcessHeap(), 0, m);
    return hr;
}
static HRESULT WINAPI src_LoadWaveData(void *p_, LPVOID d, DWORD n) { if (!d) return E_POINTER; SB; SE(src_load(r, s, d, n)); }
static HRESULT WINAPI src_AllocateWaveData(void *p_, INT n) { SB; SE(src_alloc(r, s, n)); }
static HRESULT WINAPI src_FreeWaveData(void *p_)
{
    SB;
    if (!s->buf) SE(ERR(E_NODATA));
    source_free_data(s);
    SE(S_OK);
}
static HRESULT WINAPI src_SetWaveFormat(void *p_, LPVOID f)
{
    if (!f) return E_POINTER;
    SB;
    if (s->buf) SE(ERR(E_FMTSET));
    memcpy(&s->fmt, f, sizeof(s->fmt));
    if (s->fmt.wFormatTag == WAVE_FORMAT_PCM) s->fmt.cbSize = 0;
    s->has_fmt = TRUE;
    SE(S_OK);
}
static HRESULT WINAPI src_GetWaveFormat(void *p_, LPVOID f)
{
    if (!f) return E_POINTER;
    SB;
    if (!s->has_fmt) SE(ERR(E_NEEDFMT));
    memcpy(f, &s->fmt, sizeof(s->fmt));
    SE(S_OK);
}
static HRESULT WINAPI src_GetWaveSize(void *p_) { SB; SE((HRESULT)(s->buf ? s->size : 0)); }
static HRESULT WINAPI src_GetType(void *p_, LPDWORD t) { if (!t) return E_POINTER; *t = S(p_)->type; return S_OK; }
static HRESULT WINAPI src_Lock(void *p_, DWORD at, DWORD n, LPVOID *p1, LPDWORD n1, LPVOID *p2, LPDWORD n2, DWORD fl)
{
    if (!p1 || !n1) return E_POINTER;
    SB;
    if (!s->buf) SE(ERR(E_NODATA));
    if (n > s->size && !(g_cfg.fixes && fl & DSBLOCK_ENTIREBUFFER)) SE(E_INVALIDARG);   /* (Aureal's asks it of a length it does not use) */
    if (fl & DSBLOCK_ENTIREBUFFER) { at = 0; n = s->size; fl &= ~DSBLOCK_ENTIREBUFFER; }
    SE(IDirectSoundBuffer_Lock(s->buf, at, n, p1, n1, p2, n2, fl));
}
static HRESULT WINAPI src_Unlock(void *p_, LPVOID p1, DWORD n1, LPVOID p2, DWORD n2)
{
    SB;
    if (!s->buf) SE(ERR(E_NODATA));
    SE(IDirectSoundBuffer_Unlock(s->buf, p1, n1, p2, n2));
}
static HRESULT WINAPI src_Play(void *p_, INT mode)
{
    SB;
    if (!s->buf) SE(ERR(E_NODATA));
    if (mode != 0 && mode != 1) SE(E_INVALIDARG);
    s->looping = mode;
    if (s->play == P_PLAYING) {                                     /* (looping or not may have changed) */
        DWORD st = 0;
        IDirectSoundBuffer_GetStatus(s->buf, &st);
        if (st & DSBSTATUS_PLAYING) SE(IDirectSoundBuffer_Play(s->buf, 0, 0, mode ? DSBPLAY_LOOPING : 0));
    }
    s->play = P_PENDING;                                            /* (the next Flush starts it) */
    SE(S_OK);
}
static HRESULT WINAPI src_Stop(void *p_)
{
    SB;
    if (!s->buf) SE(ERR(E_NODATA));
    s->play = P_IDLE;
    source_quiet(s);
    SE(FAILED(IDirectSoundBuffer_Stop(s->buf)) ? ERR(E_STOP) : S_OK);
}
static HRESULT WINAPI src_SetWavePosition(void *p_, DWORD at)
{
    SB;
    if (!s->buf) SE(ERR(E_NODATA));
    if (at >= s->size) SE(E_INVALIDARG);
    SE(IDirectSoundBuffer_SetCurrentPosition(s->buf, at));
}
static HRESULT WINAPI src_GetWavePosition(void *p_, LPDWORD at)
{
    if (!at) return E_POINTER;
    SB;
    if (!s->buf) SE(ERR(E_NODATA));
    SE(IDirectSoundBuffer_GetCurrentPosition(s->buf, at, NULL));
}
static HRESULT WINAPI src_Rewind(void *p_) { return src_SetWavePosition(p_, 0); }
/* bytes to a frame: as reAL plays it, whatever nBlockAlign says */
static DWORD frame_bytes(const a3d_source *s)
{
    const DWORD n = s->fmt.wFormatTag == WAVE_FORMAT_PCM ? (DWORD)s->fmt.nChannels * (s->fmt.wBitsPerSample / 8) : s->fmt.nBlockAlign;
    return n ? n : 1;
}
static HRESULT WINAPI src_SetWaveTime(void *p_, float t)
{
    a3d_source *s = S(p_);
    if (!(t >= 0.0f)) return E_INVALIDARG;
    if (!s->buf) return ERR(E_NODATA);
    const double at = (double)t * s->fmt.nSamplesPerSec;
    return at * frame_bytes(s) >= s->size ? E_INVALIDARG : src_SetWavePosition(p_, (DWORD)at * frame_bytes(s));
}
static HRESULT WINAPI src_GetWaveTime(void *p_, float *t)
{
    DWORD at = 0;
    if (!t) return E_POINTER;
    HRESULT hr = src_GetWavePosition(p_, &at);
    if (SUCCEEDED(hr)) *t = (float)((double)(at / frame_bytes(S(p_))) / S(p_)->fmt.nSamplesPerSec);
    return hr;
}
static HRESULT WINAPI src_GetStatus(void *p_, LPDWORD st)
{
    if (!st) return E_POINTER;
    SB;
    *st = 0;
    if (s->play == P_PENDING) *st = ST_WAITING;
    else if (s->play == P_PLAYING && s->buf) {
        DWORD d = 0;
        IDirectSoundBuffer_GetStatus(s->buf, &d);
        if (d & DSBSTATUS_PLAYING) *st = ST_PLAYING | (d & DSBSTATUS_LOOPING ? ST_LOOPING : 0);
    }
    SE(S_OK);
}
/* three floats, set and got both ways */
#define VEC3(IF, T, NAME, FIELD, RET) \
static HRESULT WINAPI IF##_Set##NAME##3f(void *p_, float x, float y, float z) { T *s = T##_(p_); set3(s->FIELD, x, y, z); return RET; } \
static HRESULT WINAPI IF##_Get##NAME##3f(void *p_, float *x, float *y, float *z) \
{ T *s = T##_(p_); if (!x || !y || !z) return E_POINTER; *x = s->FIELD[0]; *y = s->FIELD[1]; *z = s->FIELD[2]; return S_OK; } \
static HRESULT WINAPI IF##_Set##NAME##3fv(void *p_, float *v) { return v ? IF##_Set##NAME##3f(p_, v[0], v[1], v[2]) : E_POINTER; } \
static HRESULT WINAPI IF##_Get##NAME##3fv(void *p_, float *v) { return v ? IF##_Get##NAME##3f(p_, v, v + 1, v + 2) : E_POINTER; }
#define a3d_source_(p) S(p)
VEC3(src, a3d_source, Position, pos, NATIVE_OK)
VEC3(src, a3d_source, Velocity, vel, NATIVE_OK)
/* the angles' vectors: heading about y, pitch about x, roll about z, degrees; at 0 0 0 front is +z left-handed and -z
 * right-handed.  (measured, both: tests/a3dtest.c) */
static void angles(const float *a, float *f, float *u, DWORD left)
{
    const float d = 0.017453293f, ch = cosf(a[0] * d), sh = sinf(a[0] * d), cp = cosf(a[1] * d), sp = sinf(a[1] * d),
                cr = cosf(a[2] * d), sr = sinf(a[2] * d), k = left ? 1.0f : -1.0f;
    set3(f, k * sh * cp, k * -sp, k * ch * cp);
    set3(u, sh * sp * cr - ch * sr, cp * cr, ch * sp * cr + sh * sr);
}
/* and back, for the getters of an orientation given as vectors (or not at all).  Aureal's gives a front along x
 * heading 0, a roll of 90 degrees or more too little, and left-handed the pitch and the roll the other way round than its
 * setter takes them; with the fixes what is read is what sets the same vectors.  (straight ahead reads 360 left-handed) */
static void unangles(const float *f, const float *u, float *a, DWORD left)
{
    const float d = 57.29578f, k = left ? 1.0f : -1.0f, flat = sqrtf(f[0] * f[0] + f[2] * f[2]);
    float h = f[0] != 0.0f || f[2] != 0.0f ? atan2f(k * f[0], k * f[2]) : 0.0f;
    float deg = h * d;
    if (deg < 0.0f || (left && f[0] == 0.0f && f[2] > 0.0f)) deg += 360.0f;
    if (g_cfg.fixes) {
        a[0] = deg;
        a[1] = atan2f(-k * f[1], flat) * d;
        a[2] = atan2f((u[2] * sinf(h) - u[0] * cosf(h)) * flat, u[1]) * d;
        return;
    }
    const float c[3] = { f[1] * u[2] - f[2] * u[1], f[2] * u[0] - f[0] * u[2], f[0] * u[1] - f[1] * u[0] };
    const float side = sqrtf(c[0] * c[0] + c[2] * c[2]);
    a[0] = f[2] != 0.0f ? deg : 0.0f;
    a[1] = flat != 0.0f ? atanf(f[1] / flat) * d : 0.0f;
    a[2] = side != 0.0f ? atanf(c[1] / side) * d : 0.0f;
}
static HRESULT WINAPI src_SetOrientationAngles3f(void *p_, float h, float p, float b)
{ SB; set3(s->ang, h, p, b); s->by_ang = TRUE; angles(s->ang, s->front, s->up, r ? r->cs_hand : 0); SE(NATIVE_OK); }
static HRESULT WINAPI src_GetOrientationAngles3f(void *p_, float *h, float *p, float *b)
{ if (!h || !p || !b) return E_POINTER; SB; if (!s->by_ang) unangles(s->front, s->up, s->ang, r ? r->cs_hand : 0);
  *h = s->ang[0]; *p = s->ang[1]; *b = s->ang[2]; SE(S_OK); }
static HRESULT WINAPI src_SetOrientationAngles3fv(void *p_, float *v) { return v ? src_SetOrientationAngles3f(p_, v[0], v[1], v[2]) : E_POINTER; }
static HRESULT WINAPI src_GetOrientationAngles3fv(void *p_, float *v) { return v ? src_GetOrientationAngles3f(p_, v, v + 1, v + 2) : E_POINTER; }
static HRESULT WINAPI src_SetOrientation6f(void *p_, float a, float b, float c, float d, float e, float f)
{ a3d_source *s = S(p_); s->by_ang = FALSE; set3(s->front, a, b, c); set3(s->up, d, e, f); return NATIVE_OK; }
static HRESULT WINAPI src_GetOrientation6f(void *p_, float *a, float *b, float *c, float *d, float *e, float *f)
{ a3d_source *s = S(p_); if (!a || !b || !c || !d || !e || !f) return E_POINTER;
  *a = s->front[0]; *b = s->front[1]; *c = s->front[2]; *d = s->up[0]; *e = s->up[1]; *f = s->up[2]; return S_OK; }
static HRESULT WINAPI src_SetOrientation6fv(void *p_, float *v) { return v ? src_SetOrientation6f(p_, v[0], v[1], v[2], v[3], v[4], v[5]) : E_POINTER; }
static HRESULT WINAPI src_GetOrientation6fv(void *p_, float *v) { return v ? src_GetOrientation6f(p_, v, v + 1, v + 2, v + 3, v + 4, v + 5) : E_POINTER; }
static HRESULT WINAPI src_SetCone(void *p_, float in, float out, float g)
{
    a3d_source *s = S(p_);
    if (!(g >= 0.0f && g <= 1.0f) || !(in <= out) || !(in >= 0.0f) || !(out <= 180.0f)) return E_INVALIDARG;
    s->cone_in = in; s->cone_out = out; s->cone_gain = g;
    return NATIVE_OK;
}
static HRESULT WINAPI src_GetCone(void *p_, float *in, float *out, float *g)
{ a3d_source *s = S(p_); if (!in || !out || !g) return E_POINTER; *in = s->cone_in; *out = s->cone_out; *g = s->cone_gain; return S_OK; }
static HRESULT WINAPI src_SetMinMaxDistance(void *p_, float mn, float mx, DWORD mode)
{
    a3d_source *s = S(p_);
    s->dmin = mn > 0.000001f ? mn : 0.000001f;
    s->dmax = mx > 0.000001f ? mx : 0.000002f;
    s->dmode = mode;
    s->dist_set = TRUE;
    return NATIVE_OK;
}
static HRESULT WINAPI src_GetMinMaxDistance(void *p_, float *mn, float *mx, LPDWORD mode)
{ a3d_source *s = S(p_); if (!mn || !mx || !mode) return E_POINTER; *mn = s->dmin; *mx = s->dmax; *mode = s->dmode; return S_OK; }
/* one float within a range */
#define NUM(IF, T, NAME, FIELD, LO, HI, RET) \
static HRESULT WINAPI IF##_Set##NAME(void *p_, float v) { T *s = T##_(p_); if (!(v >= (LO) && v <= (HI))) return E_INVALIDARG; s->FIELD = v; return RET; } \
static HRESULT WINAPI IF##_Get##NAME(void *p_, float *v) { if (!v) return E_POINTER; *v = T##_(p_)->FIELD; return S_OK; }
NUM(src, a3d_source, Gain, gain, 0.0f, 1.0f, S_OK)
NUM(src, a3d_source, Pitch, pitch, 0.25f, 4.0f, S_OK)
NUM(src, a3d_source, DopplerScale, doppler, 0.0f, BIG, NATIVE_OK)
NUM(src, a3d_source, DistanceModelScale, dscale, 0.0f, BIG, NATIVE_OK)
NUM(src, a3d_source, Priority, priority, 0.0f, 1.0f, S_OK)
NUM(src, a3d_source, ReflectionDelayScale, rdelay, 0.0f, BIG, NATIVE_OK)
NUM(src, a3d_source, ReflectionGainScale, rgain, 0.0f, BIG, NATIVE_OK)
static HRESULT WINAPI src_SetEq(void *p_, float v)
{ a3d_source *s = S(p_); if (!(v >= 0.0f && v <= 1.0f)) return E_INVALIDARG; s->eq = v; s->eq_curve = eq_curve(v); return NATIVE_OK; }
static HRESULT WINAPI src_GetEq(void *p_, float *v) { if (!v) return E_POINTER; *v = S(p_)->eq; return S_OK; }
static HRESULT WINAPI src_SetRenderMode(void *p_, DWORD m) { S(p_)->render = m; return S_OK; }
static HRESULT WINAPI src_GetRenderMode(void *p_, LPDWORD m) { if (!m) return E_POINTER; *m = S(p_)->render; return S_OK; }
/* of a sound that plays; "if the source is not playing its audibility will be 0.0", and its occlusion factor too (the SDK) */
static HRESULT src_heard(a3d_source *s, const float *is, float *v)
{
    DWORD st = 0;
    if (!v) return E_POINTER;
    ENTER();
    if (s->play == P_PLAYING && s->buf) IDirectSoundBuffer_GetStatus(s->buf, &st);
    *v = st & DSBSTATUS_PLAYING ? *is : 0.0f;
    LEAVE();
    return S_OK;
}
static HRESULT WINAPI src_GetAudibility(void *p_, float *v) { return src_heard(S(p_), &S(p_)->audibility, v); }
static HRESULT WINAPI src_GetOcclusionFactor(void *p_, float *v) { return src_heard(S(p_), &S(p_)->occ_factor, v); }
static HRESULT WINAPI src_SetPanValues(void *p_, DWORD n, float *v)
{ if (!v) return E_POINTER; for (DWORD k = 0; k < n && k < 2; k++) S(p_)->pan[k] = v[k]; return S_OK; }
static HRESULT WINAPI src_GetPanValues(void *p_, DWORD n, float *v)
{ if (!v) return E_POINTER; for (DWORD k = 0; k < n && k < 2; k++) v[k] = S(p_)->pan[k]; return S_OK; }
/* an event for a place in the sound (the last one given for it; none: taken away), or for its end or Stop (0xffffffff) */
static HRESULT src_events(a3d_source *s)
{
    rl_buffer *b = rl_buffer_from_iface(s->buf);
    return b && SUCCEEDED(rl_buffer_notify(b, s->n_marks, s->marks, TRUE)) ? S_OK : ERR(E_NOTIFY);
}
static HRESULT WINAPI src_SetWaveEvent(void *p_, DWORD at, HANDLE ev)
{
    SB;
    if (!s->buf) SE(ERR(E_NODATA));
    DWORD k = 0;
    while (k < s->n_marks && s->marks[k].dwOffset != at) k++;
    if (!ev) {
        if (k == s->n_marks) SE(S_OK);
        s->marks[k] = s->marks[--s->n_marks];
    } else {
        if (k == s->n_marks) {
            const SIZE_T n = (k + 1) * sizeof(*s->marks);
            DSBPOSITIONNOTIFY *m = s->marks ? HeapReAlloc(GetProcessHeap(), 0, s->marks, n) : HeapAlloc(GetProcessHeap(), 0, n);
            if (!m) SE(E_OUTOFMEMORY);
            s->marks = m;
            s->marks[s->n_marks++].dwOffset = at;
        }
        s->marks[k].hEventNotify = ev;
    }
    SE(src_events(s));
}
static HRESULT WINAPI src_ClearWaveEvents(void *p_)
{
    SB;
    if (!s->buf) SE(ERR(E_NODATA));
    s->n_marks = 0;
    SE(src_events(s));
}
static HRESULT WINAPI src_SetTransformMode(void *p_, DWORD m) { if (m >= 2) return E_INVALIDARG; S(p_)->transform = m; return S_OK; }
static HRESULT WINAPI src_GetTransformMode(void *p_, LPDWORD m) { if (!m) return E_POINTER; *m = S(p_)->transform; return S_OK; }

static const void *const src_vtbl[] = {
    (void *)src_QueryInterface, (void *)src_AddRef, (void *)src_Release, (void *)src_LoadWaveFile,
    (void *)src_LoadWaveData, (void *)src_AllocateWaveData, (void *)src_FreeWaveData, (void *)src_SetWaveFormat,
    (void *)src_GetWaveFormat, (void *)src_GetWaveSize, (void *)src_GetType, (void *)src_Lock, (void *)src_Unlock,
    (void *)src_Play, (void *)src_Stop, (void *)src_Rewind, (void *)src_SetWaveTime, (void *)src_GetWaveTime,
    (void *)src_SetWavePosition, (void *)src_GetWavePosition, (void *)src_SetPosition3f, (void *)src_GetPosition3f,
    (void *)src_SetPosition3fv, (void *)src_GetPosition3fv, (void *)src_SetOrientationAngles3f,
    (void *)src_GetOrientationAngles3f, (void *)src_SetOrientationAngles3fv, (void *)src_GetOrientationAngles3fv,
    (void *)src_SetOrientation6f, (void *)src_GetOrientation6f, (void *)src_SetOrientation6fv,
    (void *)src_GetOrientation6fv, (void *)src_SetVelocity3f, (void *)src_GetVelocity3f, (void *)src_SetVelocity3fv,
    (void *)src_GetVelocity3fv, (void *)src_SetCone, (void *)src_GetCone, (void *)src_SetMinMaxDistance,
    (void *)src_GetMinMaxDistance, (void *)src_SetGain, (void *)src_GetGain, (void *)src_SetPitch,
    (void *)src_GetPitch, (void *)src_SetDopplerScale, (void *)src_GetDopplerScale,
    (void *)src_SetDistanceModelScale, (void *)src_GetDistanceModelScale, (void *)src_SetEq, (void *)src_GetEq,
    (void *)src_SetPriority, (void *)src_GetPriority, (void *)src_SetRenderMode, (void *)src_GetRenderMode,
    (void *)src_GetAudibility, (void *)src_GetOcclusionFactor, (void *)src_GetStatus, (void *)src_SetPanValues,
    (void *)src_GetPanValues, (void *)src_SetWaveEvent, (void *)src_ClearWaveEvents, (void *)src_SetTransformMode,
    (void *)src_GetTransformMode, (void *)src_SetReflectionDelayScale, (void *)src_GetReflectionDelayScale,
    (void *)src_SetReflectionGainScale, (void *)src_GetReflectionGainScale,
};

/* ---------------------------------------------------------------- materials and lists */
#define M(p) ((a3d_material *)(p))
static HRESULT WINAPI mat_QueryInterface(void *p_, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_A3dMaterial)) return E_NOINTERFACE;
    InterlockedIncrement(&M(p_)->ref);
    *out = p_;
    return S_OK;
}
static ULONG WINAPI mat_AddRef(void *p_) { return InterlockedIncrement(&M(p_)->ref); }
static ULONG WINAPI mat_Release(void *p_)
{ const LONG n = InterlockedDecrement(&M(p_)->ref); if (n <= 0) HeapFree(GetProcessHeap(), 0, p_); return n > 0 ? n : 0; }
static HRESULT WINAPI mat_Load(void *p_, LPSTR f) { (void)p_; (void)f; return ERR(E_UNIMPL); }
static HRESULT WINAPI mat_Save(void *p_, LPSTR f) { (void)p_; (void)f; return ERR(E_UNIMPL); }
static HRESULT WINAPI mat_UnSerialize(void *p_, LPVOID d, UINT n) { (void)p_; (void)d; (void)n; return ERR(E_UNIMPL); }
static HRESULT WINAPI mat_Serialize(void *p_, LPVOID *d, UINT *n) { (void)p_; (void)d; (void)n; return ERR(E_UNIMPL); }
static HRESULT mat_new(const a3d_material *from, void **out);
static HRESULT WINAPI mat_Duplicate(void *p_, void **out) { return out ? mat_new(M(p_), out) : E_POINTER; }
static HRESULT WINAPI mat_SetNameID(void *p_, LPSTR n) { if (!n) return E_POINTER; lstrcpynA(M(p_)->name, n, 64); return S_OK; }
static HRESULT WINAPI mat_GetNameID(void *p_, LPSTR n, INT c) { if (!n || c < 1) return E_POINTER; lstrcpynA(n, M(p_)->name, c); return S_OK; }
static HRESULT WINAPI mat_SelectPreset(void *p_, DWORD k) { (void)p_; (void)k; return S_OK; }
static HRESULT WINAPI mat_GetClosestPreset(void *p_, LPDWORD k) { (void)p_; if (!k) return E_POINTER; *k = 0; return S_OK; }
#define PAIR(NAME, FIELD) \
static HRESULT WINAPI mat_Set##NAME(void *p_, float g, float h) \
{ if (!(g >= 0.0f && g <= 1.0f && h >= 0.0f && h <= 1.0f)) return E_INVALIDARG; M(p_)->FIELD[0] = g; M(p_)->FIELD[1] = h; M(p_)->FIELD##_hf = eq_curve(h); return S_OK; } \
static HRESULT WINAPI mat_Get##NAME(void *p_, float *g, float *h) \
{ if (!g || !h) return E_POINTER; *g = M(p_)->FIELD[0]; *h = M(p_)->FIELD[1]; return S_OK; }
PAIR(Reflectance, refl)
PAIR(Transmittance, trans)
static const void *const mat_vtbl[] = {
    (void *)mat_QueryInterface, (void *)mat_AddRef, (void *)mat_Release, (void *)mat_Load, (void *)mat_Save,
    (void *)mat_UnSerialize, (void *)mat_Serialize, (void *)mat_Duplicate, (void *)mat_SetNameID,
    (void *)mat_GetNameID, (void *)mat_SelectPreset, (void *)mat_GetClosestPreset, (void *)mat_SetReflectance,
    (void *)mat_GetReflectance, (void *)mat_SetTransmittance, (void *)mat_GetTransmittance,
};
static HRESULT mat_new(const a3d_material *from, void **out)
{
    a3d_material *m = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*m));
    *out = m;
    if (!m) return E_OUTOFMEMORY;
    if (from) *m = *from;
    else m->refl[0] = m->refl_hf = 1.0f;        /* (all of the sound back, none of it through; the getter's 0 is not so) */
    m->vtbl = &mat_vtbl;
    m->ref = 1;
    return S_OK;
}
#define L(p) ((a3d_list *)(p))
static HRESULT WINAPI list_QueryInterface(void *p_, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_A3dList)) return E_NOINTERFACE;
    InterlockedIncrement(&L(p_)->ref);
    *out = p_;
    return S_OK;
}
static ULONG WINAPI list_AddRef(void *p_) { return InterlockedIncrement(&L(p_)->ref); }
static ULONG WINAPI list_Release(void *p_)
{
    a3d_list *l = L(p_);
    const LONG n = InterlockedDecrement(&l->ref);
    if (n > 0) return n;
    ENTER();
    a3d_root *r = l->root;
    if (r) {
        for (a3d_list **q = &r->lists; *q; q = &(*q)->next) if (*q == l) { *q = l->next; break; }
        for (a3d_source *s = r->sources; s; s = s->next) if (s->occ_list == l) s->occ_list = NULL;
        if (l->recording && !--r->recording) r->rec.n = 0;
    }
    els_free(&l->els);
    LEAVE();
    HeapFree(GetProcessHeap(), 0, l);
    return 0;
}
/* emptied: the lists in it let go */
static void els_clear(a3d_els *g)
{
    const UINT32 n = g->n;
    g->n = 0;
    for (UINT32 i = 0; i < n; i++) if (g->e[i].kind == EL_LIST) { g->e[i].list->called = FALSE; list_Release(g->e[i].list); }
}
#define LB a3d_list *l = L(p_); ENTER(); a3d_root *r = l->root
static HRESULT WINAPI list_Begin(void *p_)
{
    LB;
    if (l->ended) SE(ERR(E_LISTCLOSED));
    if (!r || l->failed || l->recording) { l->failed = TRUE; SE(E_FAIL); }
    l->at = r->rec.n;
    l->recording = l->begun = TRUE;
    r->recording++;
    SE(S_OK);
}
/* closed for good; the number of its elements, materials too (Unreal counts on it: it calls lists until it has 500) */
static HRESULT WINAPI list_End(void *p_)
{
    LB;
    if (!l->begun) SE(ERR(E_LISTNOTBEGUN));
    if (l->ended) SE(ERR(E_LISTCLOSED));
    if (!r || !l->recording) SE(E_FAIL);
    const UINT32 n = r->rec.n - l->at;
    if (!l->failed && n && (l->els.e = HeapAlloc(GetProcessHeap(), 0, n * sizeof(a3d_el)))) {
        memcpy(l->els.e, r->rec.e + l->at, n * sizeof(a3d_el));
        l->els.n = l->els.cap = n;
        l->ended = TRUE;
    } else l->failed = TRUE;
    l->recording = FALSE;
    if (!--r->recording) r->rec.n = 0;
    SE(l->failed ? E_FAIL : (HRESULT)n);
}
static HRESULT WINAPI list_Call(void *p_)
{
    LB;
    if (!r || !l->ended) SE(S_OK);
    a3d_el *e = el_add(&r->geo, EL_LIST);
    if (!e) SE(ERR(E_MEMORY));
    e->list = l;
    InterlockedIncrement(&l->ref);
    l->called = TRUE;
    SE((HRESULT)l->els.n);
}
/* (a saving: only the material of a list passed over would tell) */
static HRESULT WINAPI list_EnableBoundingVol(void *p_) { return L(p_)->begun ? ERR(E_BOXLATE) : S_OK; }
static const void *const list_vtbl[] = {
    (void *)list_QueryInterface, (void *)list_AddRef, (void *)list_Release, (void *)list_Begin, (void *)list_End,
    (void *)list_Call, (void *)list_EnableBoundingVol,
};

/* ---------------------------------------------------------------- the root, its listener and geometry (one object) */
#define R(p) ((a3d_root *)(p))
#define RL(p) ((a3d_root *)((char *)(p) - offsetof(a3d_root, vtbl_lst)))
#define RG(p) ((a3d_root *)((char *)(p) - offsetof(a3d_root, vtbl_geom)))
static void root_close(a3d_root *r)
{
    ENTER();
    for (a3d_source *s = r->sources, *n; s; s = n) {        /* (sources the game still holds: without a buffer) */
        n = s->next;
        source_free_data(s);
        s->root = NULL; s->next = NULL;
    }
    r->sources = NULL;
    els_clear(&r->geo);
    for (a3d_list *l = r->lists, *n; l; l = n) { n = l->next; l->root = NULL; l->next = NULL; }
    r->lists = NULL;
    r->recording = 0;
    els_free(&r->geo); els_free(&r->rec);
    if (r->ds) IDirectSound_Release(r->ds);
    r->ds = NULL;
    LEAVE();
}
static ULONG root_release(a3d_root *r)
{
    const LONG n = InterlockedDecrement(&r->ref);
    if (n > 0) return n;
    LOG_INFO("A3D: closed");
    root_close(r);
    HeapFree(GetProcessHeap(), 0, r);
    return 0;
}
static HRESULT root_qi(a3d_root *r, REFIID iid, void **out)
{
    char gb[64];
    if (!out) return E_POINTER;
    if (IsEqualIID(iid, &IID_A3d4)) { r->version = 4; *out = &r->vtbl; }
    else if (IsEqualIID(iid, &IID_A3d3)) { if (r->version < 3) r->version = 3; *out = &r->vtbl; }   /* (the first methods of IA3d4) */
    else if (IsEqualIID(iid, &IID_IUnknown)) *out = &r->vtbl;
    else if (IsEqualIID(iid, &IID_A3dListener)) *out = &r->vtbl_lst;
    else if (IsEqualIID(iid, &IID_A3dGeom)) *out = &r->vtbl_geom;
    else {
        *out = NULL;
        LOG_INFO("A3D: interface %s not offered", rl_guid_str(iid, gb));
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&r->ref);
    return S_OK;
}
static HRESULT WINAPI root_QueryInterface(void *p_, REFIID i, void **o) { return root_qi(R(p_), i, o); }
static ULONG WINAPI root_AddRef(void *p_) { return InterlockedIncrement(&R(p_)->ref); }
static ULONG WINAPI root_Release(void *p_) { return root_release(R(p_)); }
#define READY if (!R(p_)->ds) return ERR(E_BEFOREINIT)
static HRESULT WINAPI root_SetOutputMode(void *p_, DWORD a, DWORD b, DWORD c) { READY; (void)a; (void)b; (void)c; return S_OK; }
static HRESULT WINAPI root_GetOutputMode(void *p_, LPDWORD a, LPDWORD b, LPDWORD c)
{ if (!a || !b || !c) return E_POINTER; READY; *a = 2; *b = 1; *c = 2; return S_OK; }
static HRESULT WINAPI root_SetResourceManagerMode(void *p_, DWORD m) { READY; (void)m; return ERR(E_UNIMPL); }
static HRESULT WINAPI root_GetResourceManagerMode(void *p_, LPDWORD m) { READY; if (!m) return E_POINTER; return ERR(E_UNIMPL); }
static HRESULT WINAPI root_SetHFAbsorbFactor(void *p_, float f) { R(p_)->hf = f; return S_OK; }
static HRESULT WINAPI root_GetHFAbsorbFactor(void *p_, float *f) { if (!f) return E_POINTER; *f = R(p_)->hf; return S_OK; }
static HRESULT WINAPI root_RegisterVersion(void *p_, DWORD v) { READY; (void)v; return S_OK; }
typedef struct { DWORD dwSize, dwFlags, r1, r2, dwOutputChannels, dwMinSampleRate, dwMaxSampleRate, dwMax2DBuffers, dwMax3DBuffers; } caps_hw;
typedef struct { DWORD dwSize, dwVersion, dwFlags, r1, r2, dwOutputChannels, dwMinSampleRate, dwMaxSampleRate, dwMax2DBuffers, dwMax3DBuffers; } caps_sw;
static HRESULT WINAPI root_GetSoftwareCaps(void *p_, caps_sw *c)
{
    if (!c) return E_POINTER;
    READY;
    const DWORD n = c->dwSize;
    memset(c, 0, sizeof(*c));
    c->dwSize = n; c->dwVersion = 20; c->dwFlags = F_DIRECT | F_OCCLUDE; c->dwOutputChannels = 2;     /* (as 3.02's) */
    c->dwMinSampleRate = 6000; c->dwMaxSampleRate = 100000; c->dwMax2DBuffers = c->dwMax3DBuffers = 64;
    return S_OK;
}
static HRESULT WINAPI root_GetHardwareCaps(void *p_, caps_hw *c)
{
    if (!c) return E_POINTER;
    READY;
    const DWORD n = c->dwSize;
    memset(c, 0, sizeof(*c));
    c->dwSize = n; c->dwFlags = F_DIRECT | F_REFLECT | F_OCCLUDE;
    c->dwOutputChannels = 2; c->dwMinSampleRate = 100; c->dwMaxSampleRate = 200000;
    c->dwMax2DBuffers = c->dwMax3DBuffers = (DWORD)g_cfg.max_voices;
    return S_OK;
}
static HRESULT WINAPI root_Clear(void *p_)
{
    a3d_root *r = R(p_);
    ENTER();
    if (r->recording) SE(E_FAIL);
    els_clear(&r->geo);
    memcpy(r->first, r->bound, sizeof(r->first));
    SE(S_OK);
}
static HRESULT WINAPI root_Flush(void *p_)
{
    a3d_root *r = R(p_);
    ENTER();
    if (r->recording) SE(E_FAIL);
    if (r->ds) a3d_frame(r);
    SE(S_OK);
}
static HRESULT WINAPI root_Compat(void *p_, DWORD a, DWORD b) { (void)p_; LOG_CALL("A3D: Compat(%lu, %lu)", a, b); return S_OK; }
static HRESULT WINAPI root_Init(void *p_, GUID *dev, DWORD features, DWORD prefs)
{
    a3d_root *r = R(p_);
    (void)dev;
    HRESULT hr;
    LOG_INFO("A3D: Init, features %#lx, preferences %#lx", features, prefs);
    ENTER();
    if (r->ds) { LEAVE(); return S_OK; }
    hr = rl_dsound_create(&IID_IDirectSound, (void **)&r->ds, FALSE);
    if (SUCCEEDED(hr)) hr = IDirectSound_Initialize(r->ds, NULL);
    if (SUCCEEDED(hr)) {
        IDirectSound_SetCooperativeLevel(r->ds, GetDesktopWindow(), DSSCL_NORMAL);
        r->features = features;
    } else {
        LOG_INFO("A3D: no output (%08lx)", hr);
        root_close(r);
        hr = ERR(E_NOOUTPUT);
    }
    LEAVE();
    return hr;
}
static HRESULT WINAPI root_IsFeatureAvailable(void *p_, DWORD f)
{
    const a3d_root *r = R(p_);
    const BOOL has = (f & r->features & (F_REFLECT | F_OCCLUDE)) != 0;
    if (r->version > 3) return has;                             /* (a BOOL from IA3d4 on) */
    return has ? S_OK : f & r->features ? ERR(E_NOTSUP) : ERR(E_NOTREQ);
}
static HRESULT WINAPI root_NewSource(void *p_, DWORD type, void **out)
{
    a3d_root *r = R(p_);
    READY;
    if (type > 15) return E_INVALIDARG;
    if (!out) return E_POINTER;
    a3d_source *s = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*s));
    *out = s;
    if (!s) return E_OUTOFMEMORY;
    s->vtbl = &src_vtbl;
    s->ref = 1;
    s->type = type;
    s->gain = s->pitch = s->doppler = s->dscale = s->eq = s->eq_curve = s->rdelay = s->rgain = s->pan[0] = s->pan[1] = s->cone_gain = 1.0f;
    s->occ[0] = s->occ[1] = s->occ_to[0] = s->occ_to[1] = 1.0f;
    s->priority = 0.5f;
    s->dmin = r->units; s->dmax = 5000.0f * r->units;
    s->render = type & 1 ? RM_NATIVE : RM_REFLECT | RM_OCCLUDE;
    s->by_ang = TRUE;                           /* (ahead in the game's coordinates: as with Aureal's card; behind up to 3.3.1) */
    set3(s->front, 0.0f, 0.0f, r->cs_hand ? 1.0f : -1.0f);
    set3(s->up, 0.0f, 1.0f, 0.0f);
    memcpy(s->mat, s_id, sizeof(s_id));
    s->root = r;
    ENTER();
    s->next = r->sources;
    r->sources = s;
    LEAVE();
    return S_OK;
}
static HRESULT WINAPI root_DuplicateSource(void *p_, void *from, void **out)
{
    a3d_root *r = R(p_);
    if (!from || !out) return E_POINTER;
    a3d_source *o = S(from), *q;
    ENTER();
    for (q = r->sources; q && q != o; q = q->next) { }
    if (!q) { LEAVE(); return ERR(E_NOTSOURCE); }
    if (!o->buf) { LEAVE(); return ERR(E_NODATA); }
    HRESULT hr = root_NewSource(p_, o->type, out);
    if (SUCCEEDED(hr)) {
        a3d_source *s = *out, *next = s->next;
        *s = *o;
        s->ref = 1; s->next = next; s->play = P_IDLE; s->buf = NULL; s->b3d = NULL; s->set_vol = 1; s->set_rate = 0; s->set_pan = 1;
        s->marks = NULL; s->n_marks = 0;        /* (a copy has no events, the SDK) */
        s->occ[0] = s->occ[1] = s->occ_to[0] = s->occ_to[1] = 1.0f;
        s->occ_rate[0] = s->occ_rate[1] = s->occ_factor = 0.0f; s->occ_list = NULL; s->traces = 0;
        a3d_echoes_off(s); memset(s->wall, 0, sizeof(s->wall)); s->heard[0] = s->heard[1] = 0.0f;
        hr = IDirectSound_DuplicateSoundBuffer(r->ds, o->buf, &s->buf);
        if (SUCCEEDED(hr)) source_mark(s);
        if (SUCCEEDED(hr)) { if (o->b3d) IDirectSoundBuffer_QueryInterface(s->buf, &IID_IDirectSound3DBuffer, (void **)&s->b3d); }
        else { src_Release(s); *out = NULL; hr = ERR(E_DUPLICATE); }
    }
    LEAVE();
    return hr;
}
static HRESULT WINAPI root_SetCooperativeLevel(void *p_, HWND w, DWORD l)
{
    READY;
    if (!w || (l != 1 && l != 3)) return E_INVALIDARG;
    ENTER();
    if (R(p_)->ds) IDirectSound_SetCooperativeLevel(R(p_)->ds, w, l);
    R(p_)->coop = l;
    LEAVE();
    return S_OK;
}
static HRESULT WINAPI root_GetCooperativeLevel(void *p_, LPDWORD l) { if (!l) return E_POINTER; READY; *l = R(p_)->coop; return S_OK; }
static HRESULT WINAPI root_SetCoordinateSystem(void *p_, DWORD c)
{
    a3d_root *r = R(p_);
    if (r->cs_set) return ERR(E_CSONCE);
    if (c > 1) return E_INVALIDARG;
    r->cs_hand = c;
    r->cs_set = TRUE;
    return S_OK;
}
static HRESULT WINAPI root_GetCoordinateSystem(void *p_, LPDWORD c) { if (!c) return E_POINTER; *c = R(p_)->cs_hand; return S_OK; }
#define a3d_root_(p) R(p)
NUM(root, a3d_root, MaxReflectionDelayTime, max_delay, 0.0f, BIG, S_OK)
NUM(root, a3d_root, OutputGain, out_gain, 0.0f, 1.0f, S_OK)
NUM(root, a3d_root, RMPriorityBias, bias, 0.0f, 1.0f, S_OK)
static HRESULT WINAPI root_SetUnitsPerMeter(void *p_, float v)
{
    a3d_root *r = R(p_);
    if (!(v >= 1e-30f && v <= BIG)) return E_INVALIDARG;
    ENTER();
    r->units = v;
    for (a3d_source *s = r->sources; s; s = s->next) if (!s->dist_set) { s->dmin = v; s->dmax = 5000.0f * v; }
    LEAVE();
    return S_OK;
}
static HRESULT WINAPI root_GetUnitsPerMeter(void *p_, float *v) { if (!v) return E_POINTER; *v = R(p_)->units; return S_OK; }
NUM(root, a3d_root, DopplerScale, doppler, 0.0f, BIG, S_OK)
NUM(root, a3d_root, DistanceModelScale, dscale, 0.0f, BIG, S_OK)
static HRESULT WINAPI root_SetNumFallbackSources(void *p_, DWORD n) { READY; R(p_)->fallback = n; return S_OK; }
static HRESULT WINAPI root_GetNumFallbackSources(void *p_, LPDWORD n) { if (!n) return E_POINTER; READY; *n = R(p_)->fallback; return S_OK; }
static HRESULT WINAPI root_DisableViewer(void *p_) { (void)p_; return S_OK; }
static HRESULT WINAPI root_SetEq(void *p_, float v)
{ if (!(v >= 0.0f && v <= 1.0f)) return E_INVALIDARG; R(p_)->eq = v; R(p_)->eq_curve = eq_curve(v); return S_OK; }
static HRESULT WINAPI root_GetEq(void *p_, float *v) { if (!v) return E_POINTER; *v = R(p_)->eq; return S_OK; }
static HRESULT WINAPI root_Shutdown(void *p_) { root_close(R(p_)); return S_OK; }  /* (Aureal's frees the object: a Release after it is safe here) */
static HRESULT WINAPI root_RegisterApp(void *p_, REFIID i) { (void)p_; (void)i; return S_OK; }

static HRESULT WINAPI lst_QueryInterface(void *p_, REFIID i, void **o) { return root_qi(RL(p_), i, o); }
static ULONG WINAPI lst_AddRef(void *p_) { return InterlockedIncrement(&RL(p_)->ref); }
static ULONG WINAPI lst_Release(void *p_) { return root_release(RL(p_)); }
typedef a3d_root a3d_listener;
#define a3d_listener_(p) RL(p)
VEC3(lst, a3d_listener, Position, lpos, S_OK)
VEC3(lst, a3d_listener, Velocity, lvel, S_OK)
static HRESULT WINAPI lst_SetOrientationAngles3f(void *p_, float h, float p, float b)
{ a3d_root *r = RL(p_); set3(r->lang, h, p, b); r->by_ang = TRUE; angles(r->lang, r->lfront, r->lup, r->cs_hand); return S_OK; }
static HRESULT WINAPI lst_GetOrientationAngles3f(void *p_, float *h, float *p, float *b)
{ a3d_root *r = RL(p_); if (!h || !p || !b) return E_POINTER; if (!r->by_ang) unangles(r->lfront, r->lup, r->lang, r->cs_hand);
  *h = r->lang[0]; *p = r->lang[1]; *b = r->lang[2]; return S_OK; }
static HRESULT WINAPI lst_SetOrientationAngles3fv(void *p_, float *v) { return v ? lst_SetOrientationAngles3f(p_, v[0], v[1], v[2]) : E_POINTER; }
static HRESULT WINAPI lst_GetOrientationAngles3fv(void *p_, float *v) { return v ? lst_GetOrientationAngles3f(p_, v, v + 1, v + 2) : E_POINTER; }
static HRESULT WINAPI lst_SetOrientation6f(void *p_, float a, float b, float c, float d, float e, float f)
{ a3d_root *r = RL(p_); r->by_ang = FALSE; set3(r->lfront, a, b, c); set3(r->lup, d, e, f); return S_OK; }
static HRESULT WINAPI lst_GetOrientation6f(void *p_, float *a, float *b, float *c, float *d, float *e, float *f)
{ a3d_root *r = RL(p_); if (!a || !b || !c || !d || !e || !f) return E_POINTER;
  *a = r->lfront[0]; *b = r->lfront[1]; *c = r->lfront[2]; *d = r->lup[0]; *e = r->lup[1]; *f = r->lup[2]; return S_OK; }
static HRESULT WINAPI lst_SetOrientation6fv(void *p_, float *v) { return v ? lst_SetOrientation6f(p_, v[0], v[1], v[2], v[3], v[4], v[5]) : E_POINTER; }
static HRESULT WINAPI lst_GetOrientation6fv(void *p_, float *v) { return v ? lst_GetOrientation6f(p_, v, v + 1, v + 2, v + 3, v + 4, v + 5) : E_POINTER; }

static HRESULT WINAPI geom_QueryInterface(void *p_, REFIID i, void **o) { return root_qi(RG(p_), i, o); }
static ULONG WINAPI geom_AddRef(void *p_) { return InterlockedIncrement(&RG(p_)->ref); }
static ULONG WINAPI geom_Release(void *p_) { return root_release(RG(p_)); }
static HRESULT WINAPI geom_Enable(void *p_, DWORD f)
{ a3d_root *r = RG(p_); LOG_CALL("A3D: geometry %#lx on", f); if (!(f & r->features & (F_REFLECT | F_OCCLUDE))) return ERR(E_NOTSUP); r->enabled |= f; return S_OK; }
static HRESULT WINAPI geom_Disable(void *p_, DWORD f) { LOG_CALL("A3D: geometry %#lx off", f); RG(p_)->enabled &= ~f; return S_OK; }
static BOOL WINAPI geom_IsEnabled(void *p_, DWORD f) { return (RG(p_)->enabled & f) != 0; }
#define a3d_geom_(p) RG(p)
typedef a3d_root a3d_geom;
#define DW(NAME, FIELD) \
static HRESULT WINAPI geom_Set##NAME(void *p_, DWORD v) { RG(p_)->FIELD = v; return S_OK; } \
static HRESULT WINAPI geom_Get##NAME(void *p_, LPDWORD v) { if (!v) return E_POINTER; *v = RG(p_)->FIELD; return S_OK; }
DW(RenderMode, rmode)
#define EVERY(NAME, FIELD) \
static HRESULT WINAPI geom_Set##NAME(void *p_, DWORD v) { if (!v) return E_INVALIDARG; RG(p_)->FIELD = v; return S_OK; } \
static HRESULT WINAPI geom_Get##NAME(void *p_, LPDWORD v) { if (!v) return E_POINTER; *v = RG(p_)->FIELD; return S_OK; }
EVERY(ReflectionUpdateInterval, refl_every)
EVERY(OcclusionUpdateInterval, occl_every)
#define NOTDONE(NAME) \
static HRESULT WINAPI geom_Set##NAME(void *p_, DWORD v) { (void)p_; (void)v; return ERR(E_UNIMPL); } \
static HRESULT WINAPI geom_Get##NAME(void *p_, LPDWORD v) { (void)p_; (void)v; return ERR(E_UNIMPL); }
NOTDONE(OcclusionMode)
NOTDONE(ReflectionMode)
NUM(geom, a3d_geom, ReflectionGainScale, gscale, 0.0f, BIG, S_OK)
NUM(geom, a3d_geom, PolygonBloatFactor, bloat, 0.0f, BIG, S_OK)
static HRESULT WINAPI geom_SetReflectionDelayScale(void *p_, float v) { if (v >= 0.0f) RG(p_)->dlscale = v; return S_OK; }  /* (as Aureal's: no error) */
static HRESULT WINAPI geom_GetReflectionDelayScale(void *p_, float *v) { if (!v) return E_POINTER; *v = RG(p_)->dlscale; return S_OK; }
#define TOP(r) (r)->stack[(r)->depth]
static ULONG WINAPI geom_PushMatrix(void *p_)
{ a3d_root *r = RG(p_); if (r->depth >= DEPTH - 1) return (ULONG)E_FAIL; memcpy(r->stack[r->depth + 1], TOP(r), 64); r->depth++; return S_OK; }
static ULONG WINAPI geom_PopMatrix(void *p_) { a3d_root *r = RG(p_); if (!r->depth) return (ULONG)E_FAIL; r->depth--; return S_OK; }
static HRESULT WINAPI geom_LoadIdentity(void *p_) { memcpy(TOP(RG(p_)), s_id, 64); return S_OK; }
static HRESULT WINAPI geom_LoadMatrix(void *p_, float *m) { if (!m) return E_POINTER; memcpy(TOP(RG(p_)), m, 64); return S_OK; }
static HRESULT WINAPI geom_GetMatrix(void *p_, float *m) { if (!m) return E_POINTER; memcpy(m, TOP(RG(p_)), 64); return S_OK; }
static HRESULT WINAPI geom_MultMatrix(void *p_, float *m) { if (!m) return E_POINTER; mul(m, TOP(RG(p_)), TOP(RG(p_))); return S_OK; }
static HRESULT WINAPI geom_Translate3f(void *p_, float x, float y, float z)
{ float m[16]; memcpy(m, s_id, 64); m[12] = x; m[13] = y; m[14] = z; return geom_MultMatrix(p_, m); }
static HRESULT WINAPI geom_Translate3fv(void *p_, float *v) { return v ? geom_Translate3f(p_, v[0], v[1], v[2]) : E_POINTER; }
static HRESULT WINAPI geom_Rotate3f(void *p_, float a, float x, float y, float z)
{
    const float n = sqrtf(x * x + y * y + z * z), c = cosf(a * 0.017453293f), s = sinf(a * 0.017453293f), k = 1.0f - c;
    if (!(n > 0.0f)) return E_INVALIDARG;
    x /= n; y /= n; z /= n;
    float m[16] = { x * x * k + c, y * x * k + z * s, x * z * k - y * s, 0, x * y * k - z * s, y * y * k + c, y * z * k + x * s, 0,
                    x * z * k + y * s, y * z * k - x * s, z * z * k + c, 0, 0, 0, 0, 1 };
    return geom_MultMatrix(p_, m);
}
static HRESULT WINAPI geom_Rotate3fv(void *p_, float a, float *v) { return v ? geom_Rotate3f(p_, a, v[0], v[1], v[2]) : E_POINTER; }
static HRESULT WINAPI geom_Scale3f(void *p_, float x, float y, float z)
{ float m[16]; memcpy(m, s_id, 64); m[0] = x; m[5] = y; m[10] = z; return geom_MultMatrix(p_, m); }
static HRESULT WINAPI geom_Scale3fv(void *p_, float *v) { return v ? geom_Scale3f(p_, v[0], v[1], v[2]) : E_POINTER; }
static HRESULT WINAPI geom_Begin(void *p_, DWORD m)
{
    a3d_root *r = RG(p_);
    const DWORD k = m & ~EL_SUB;
    r->begin = k >= 2 && k <= 4 ? m : 0xffffffffu;
    if (r->begin == 0xffffffffu) return ERR(E_BADBEGIN);
    r->per = (int)k; r->pflags = 0;
    if (g_cfg.fixes) r->nv = 0;                 /* (Aureal's makes what is left of a polygon part of the next block's first) */
    return S_OK;
}
static HRESULT WINAPI geom_End(void *p_)
{ a3d_root *r = RG(p_); if (r->begin == 0xffffffffu) return ERR(E_NOBEGIN); r->begin = 0xffffffffu; return S_OK; }
static HRESULT WINAPI geom_Vertex3f(void *p_, float x, float y, float z)
{
    a3d_root *r = RG(p_);
    const float v[3] = { x, y, z };
    if (r->begin == 0xffffffffu) return ERR(E_OUTSIDE);
    if (!r->begin) return S_OK;                 /* (before the first Begin: taken, and nothing comes of it) */
    ENTER();
    xform(TOP(r), v, 1.0f, r->v[r->nv]);
    if (++r->nv < r->per) SE(S_OK);
    r->nv = 0;
    /* Aureal's: once off, off for the rest of the block.  For reflections with the fixes too: Nerf Arena Blast gives a
     * wall as one block, its small triangles first, not to reflect, then the two largest, which are to.  There only walls
     * of one or two triangles ever did, and its sounds were set by ear with that: with all of them it is too much */
    if (g_cfg.fixes) r->pflags &= EL_NO_REFLECT;
    if (!(r->rmode & F_OCCLUDE)) r->pflags |= EL_NO_OCCLUDE;
    if (!(r->rmode & F_REFLECT)) r->pflags |= EL_NO_REFLECT;
    a3d_el *e = el_add(r->recording ? &r->rec : &r->geo, r->begin);
    if (!e) SE(ERR(E_MEMORY));
    memcpy(e->p.v, r->v, sizeof(r->v));
    const float a[3] = { r->v[1][0] - r->v[0][0], r->v[1][1] - r->v[0][1], r->v[1][2] - r->v[0][2] };
    const float b[3] = { r->v[2][0] - r->v[0][0], r->v[2][1] - r->v[0][1], r->v[2][2] - r->v[0][2] };
    cross(b, a, e->p.n);                        /* (Normal's is not used) */
    unit(e->p.n);
    e->p.open = r->opening; e->p.open_at = r->open_at; e->p.flags = r->pflags; e->p.tag = r->tag;
    SE(S_OK);
}
static HRESULT WINAPI geom_Vertex3fv(void *p_, float *v) { return v ? geom_Vertex3f(p_, v[0], v[1], v[2]) : E_POINTER; }
static HRESULT WINAPI geom_Normal3f(void *p_, float x, float y, float z)
{ (void)p_; return x == 0.0f && y == 0.0f && z == 0.0f ? ERR(E_NORMAL) : S_OK; }
static HRESULT WINAPI geom_Normal3fv(void *p_, float *v) { return v ? geom_Normal3f(p_, v[0], v[1], v[2]) : E_POINTER; }
static HRESULT WINAPI geom_Tag(void *p_, DWORD t) { RG(p_)->tag = t; return S_OK; }      /* (for the polygons after it: which is which, to the reflections) */
static HRESULT WINAPI geom_SetOpeningFactorf(void *p_, float v) { RG(p_)->opening = v; RG(p_)->open_at = NULL; return S_OK; }
static HRESULT WINAPI geom_SetOpeningFactorfv(void *p_, float *v)      /* (the game's own float, read as it is at each Flush) */
{ if (!v) return E_POINTER; RG(p_)->open_at = v; return S_OK; }
static HRESULT WINAPI geom_NewMaterial(void *p_, void **out) { (void)p_; return out ? mat_new(NULL, out) : E_POINTER; }
static HRESULT WINAPI geom_BindMaterial(void *p_, void *m)     /* (its values as they are now, not the object; NULL is a fault in Aureal's) */
{
    a3d_root *r = RG(p_);
    if (!m) return E_POINTER;
    ENTER();
    a3d_el *e = el_add(r->recording ? &r->rec : &r->geo, EL_MATERIAL);
    if (!e) SE(ERR(E_MEMORY));
    e->mat[0] = M(m)->refl[0]; e->mat[1] = M(m)->refl_hf;
    e->mat[2] = M(m)->trans[0]; e->mat[3] = M(m)->trans_hf;
    if (!r->recording) memcpy(r->bound, e->mat, sizeof(r->bound));
    SE(S_OK);
}
static HRESULT WINAPI geom_NewList(void *p_, void **out)
{
    a3d_root *r = RG(p_);
    if (!out) return E_POINTER;
    a3d_list *l = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*l));
    *out = l;
    if (!l) return ERR(E_MEMORY);
    l->vtbl = &list_vtbl; l->ref = 1; l->root = r;
    ENTER();
    l->next = r->lists; r->lists = l;
    SE(S_OK);
}
static HRESULT WINAPI geom_BindListener(void *p_) { a3d_root *r = RG(p_); ENTER(); memcpy(r->lmat, TOP(r), 64); LEAVE(); return S_OK; }
static HRESULT WINAPI geom_BindSource(void *p_, void *q)
{ a3d_root *r = RG(p_); if (!q) return E_POINTER; ENTER(); memcpy(S(q)->mat, TOP(r), 64); LEAVE(); return S_OK; }
static HRESULT WINAPI geom_NewEnvironment(void *p_, void **out) { (void)p_; if (out) *out = NULL; return ERR(E_UNIMPL); }
static HRESULT WINAPI geom_BindEnvironment(void *p_, void *e) { (void)p_; (void)e; return ERR(E_UNIMPL); }

static const void *const root_vtbl[] = {
    (void *)root_QueryInterface, (void *)root_AddRef, (void *)root_Release, (void *)root_SetOutputMode,
    (void *)root_GetOutputMode, (void *)root_SetResourceManagerMode, (void *)root_GetResourceManagerMode,
    (void *)root_SetHFAbsorbFactor, (void *)root_GetHFAbsorbFactor, (void *)root_RegisterVersion,
    (void *)root_GetSoftwareCaps, (void *)root_GetHardwareCaps, (void *)root_Clear, (void *)root_Flush,
    (void *)root_Compat, (void *)root_Init, (void *)root_IsFeatureAvailable, (void *)root_NewSource,
    (void *)root_DuplicateSource, (void *)root_SetCooperativeLevel, (void *)root_GetCooperativeLevel,
    (void *)root_SetMaxReflectionDelayTime, (void *)root_GetMaxReflectionDelayTime, (void *)root_SetCoordinateSystem,
    (void *)root_GetCoordinateSystem, (void *)root_SetOutputGain, (void *)root_GetOutputGain,
    (void *)root_SetNumFallbackSources, (void *)root_GetNumFallbackSources, (void *)root_SetRMPriorityBias,
    (void *)root_GetRMPriorityBias, (void *)root_DisableViewer, (void *)root_SetUnitsPerMeter,
    (void *)root_GetUnitsPerMeter, (void *)root_SetDopplerScale, (void *)root_GetDopplerScale,
    (void *)root_SetDistanceModelScale, (void *)root_GetDistanceModelScale, (void *)root_SetEq, (void *)root_GetEq,
    (void *)root_Shutdown, (void *)root_RegisterApp,
};
static const void *const lst_vtbl[] = {
    (void *)lst_QueryInterface, (void *)lst_AddRef, (void *)lst_Release, (void *)lst_SetPosition3f,
    (void *)lst_GetPosition3f, (void *)lst_SetPosition3fv, (void *)lst_GetPosition3fv,
    (void *)lst_SetOrientationAngles3f, (void *)lst_GetOrientationAngles3f, (void *)lst_SetOrientationAngles3fv,
    (void *)lst_GetOrientationAngles3fv, (void *)lst_SetOrientation6f, (void *)lst_GetOrientation6f,
    (void *)lst_SetOrientation6fv, (void *)lst_GetOrientation6fv, (void *)lst_SetVelocity3f,
    (void *)lst_GetVelocity3f, (void *)lst_SetVelocity3fv, (void *)lst_GetVelocity3fv,
};
static const void *const geom_vtbl[] = {
    (void *)geom_QueryInterface, (void *)geom_AddRef, (void *)geom_Release, (void *)geom_Enable,
    (void *)geom_Disable, (void *)geom_IsEnabled, (void *)geom_SetOcclusionMode, (void *)geom_GetOcclusionMode,
    (void *)geom_SetReflectionMode, (void *)geom_GetReflectionMode, (void *)geom_SetReflectionGainScale,
    (void *)geom_GetReflectionGainScale, (void *)geom_SetReflectionDelayScale, (void *)geom_GetReflectionDelayScale,
    (void *)geom_PushMatrix, (void *)geom_PopMatrix, (void *)geom_LoadIdentity, (void *)geom_LoadMatrix,
    (void *)geom_GetMatrix, (void *)geom_MultMatrix, (void *)geom_Translate3f, (void *)geom_Translate3fv,
    (void *)geom_Rotate3f, (void *)geom_Rotate3fv, (void *)geom_Scale3f, (void *)geom_Scale3fv, (void *)geom_Begin,
    (void *)geom_End, (void *)geom_Vertex3f, (void *)geom_Vertex3fv, (void *)geom_Normal3f, (void *)geom_Normal3fv,
    (void *)geom_Tag, (void *)geom_SetOpeningFactorf, (void *)geom_SetOpeningFactorfv, (void *)geom_NewMaterial,
    (void *)geom_BindMaterial, (void *)geom_NewList, (void *)geom_BindListener, (void *)geom_BindSource,
    (void *)geom_NewEnvironment, (void *)geom_BindEnvironment, (void *)geom_SetRenderMode,
    (void *)geom_GetRenderMode, (void *)geom_SetPolygonBloatFactor, (void *)geom_GetPolygonBloatFactor,
    (void *)geom_SetReflectionUpdateInterval, (void *)geom_GetReflectionUpdateInterval,
    (void *)geom_SetOcclusionUpdateInterval, (void *)geom_GetOcclusionUpdateInterval,
};

BOOL rl_a3d_handles(REFCLSID clsid) { return g_cfg.a3d && clsid && IsEqualCLSID(clsid, &CLSID_A3dApi_); }

HRESULT rl_a3d_create(REFIID iid, void **out)
{
    char gb[64];
    if (!out) return E_POINTER;
    *out = NULL;
    a3d_root *r = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*r));
    if (!r) return E_OUTOFMEMORY;
    r->vtbl = &root_vtbl; r->vtbl_lst = &lst_vtbl; r->vtbl_geom = &geom_vtbl;
    r->ref = 1;
    InitOnceExecuteOnce(&s_once, init_lock, NULL, NULL);
    r->out_gain = r->units = r->doppler = r->dscale = r->eq = r->eq_curve = r->hf = r->gscale = r->dlscale = 1.0f;
    r->max_delay = 0.3f; r->bias = 0.5f; r->bloat = 1.0f; r->refl_every = 2; r->occl_every = 1; r->coop = 1;
    r->rmode = F_REFLECT | F_OCCLUDE;
    r->bound[0] = r->bound[1] = r->first[0] = r->first[1] = r->walked[0] = r->walked[1] = 1.0f;     /* (nothing goes through) */
    r->lfront[2] = -1.0f; r->lup[1] = 1.0f;
    memcpy(r->stack[0], s_id, 64); memcpy(r->lmat, s_id, 64);
    HRESULT hr = root_qi(r, iid, out);
    LOG_INFO("A3D: made for %s: %s", rl_guid_str(iid, gb), SUCCEEDED(hr) ? "A3D 2.0" : "refused");
    root_release(r);
    return hr;
}
