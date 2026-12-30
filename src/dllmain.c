/* reAL - DLL entry points / exports */
#include "real.h"
#include "a3d.h"
#include "music/dmcom.h"
#include <olectl.h>
#include <dmusici.h>
#include <string.h>
#include <stdio.h>

HMODULE g_self;
static HMODULE s_real;
static INIT_ONCE s_real_once = INIT_ONCE_STATIC_INIT;

/* {5245414C-0001-4C41-8000-436F6D704154}  "REAL" ... */
const GUID RL_DEVICE_GUID = { 0x5245414C, 0x0001, 0x4C41, { 0x80, 0x00, 0x43, 0x6F, 0x6D, 0x70, 0x41, 0x54 } };

static BOOL CALLBACK load_real(PINIT_ONCE once, PVOID param, PVOID *ctx)
{
    (void)once; (void)param; (void)ctx;
    char path[MAX_PATH + 16];
    HMODULE h = NULL;
    if (g_cfg.real_dsound[0]) {
        h = LoadLibraryA(g_cfg.real_dsound);
    } else {
        UINT n = GetSystemDirectoryA(path, MAX_PATH);
        if (n && n < MAX_PATH) {
            lstrcatA(path, "\\dsound.dll");
            h = LoadLibraryA(path);
        }
    }
    if (h == g_self) {
        /* We *are* the system dsound (global install). There is nothing to forward to. */
        FreeLibrary(h);
        h = NULL;
        LOG_INFO("real dsound: none (reAL is installed as the system dsound.dll; capture unavailable, "
                 "set realdsound= to a builtin/original copy to enable it)");
    } else {
        LOG_INFO("real dsound: %p", (void *)h);
    }
    s_real = h;
    return TRUE;
}

HMODULE rl_real_dsound(void)
{
    InitOnceExecuteOnce(&s_real_once, load_real, NULL, NULL);
    return s_real;
}

#define REAL_PROC(name) (rl_real_dsound() ? (void *)GetProcAddress(rl_real_dsound(), name) : NULL)

/* ---------------------------------------------------------------- COM hooks: DirectMusic (reDM) and A3D
 * DirectMusic is a set of COM servers, so a game gets it from CoCreateInstance (or CoCreateInstanceEx /
 * CoGetClassObject).  With redm or a3d enabled those functions are hot-patched in ole32/combase themselves, so every
 * caller is covered (protected executables, dynamic lookups, other DLLs), and the DirectMusic classes reAL
 * implements (loader, performance, segment, DirectMusic) are created in place; everything else goes on to COM. */
typedef HRESULT (WINAPI *cocreate_fn)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID *);
typedef HRESULT (WINAPI *cocreateex_fn)(REFCLSID, IUnknown *, DWORD, COSERVERINFO *, DWORD, MULTI_QI *);
typedef HRESULT (WINAPI *cogetclass_fn)(REFCLSID, DWORD, COSERVERINFO *, REFIID, LPVOID *);
static cocreate_fn s_cocreate;
static cocreateex_fn s_cocreateex;
static cogetclass_fn s_cogetclass;

/* what reAL answers in COM's place: DirectMusic (redm), A3D (a3d), and with A3D DirectSound too: a game that opens
 * sound through COM alone (Unreal) would get the system's */
static BOOL s_from_start;       /* loaded with the program itself (its import) */
static BOOL s_a3d_late;         /* the game looked for A3D without reAL: see DllGetClassObject */
static BOOL com_handles(REFCLSID clsid)
{
    if (!clsid) return FALSE;
    if (g_cfg.music && rm_handles(clsid)) return TRUE;
    return g_cfg.a3d && !s_a3d_late && (rl_a3d_handles(clsid) || rl_a3d1_handles(clsid) || IsEqualCLSID(clsid, &CLSID_DirectSound) || IsEqualCLSID(clsid, &CLSID_DirectSound8));
}
static HRESULT com_create(REFCLSID clsid, REFIID riid, void **out)
{
    if (g_cfg.music && rm_handles(clsid)) return rm_create(clsid, riid, out);
    if (rl_a3d_handles(clsid)) return rl_a3d_create(riid, out);
    if (rl_a3d1_handles(clsid)) return rl_a3d1_create(riid, out);
    return rl_dsound_create(riid, out, IsEqualCLSID(clsid, &CLSID_DirectSound8));
}

static HRESULT WINAPI hook_cocreate(REFCLSID clsid, LPUNKNOWN outer, DWORD ctx, REFIID riid, LPVOID *out)
{
    if (com_handles(clsid)) {
        char gb[64];
        LOG_CALL("CoCreateInstance(%s): reAL", rl_guid_str(clsid, gb));
        if (!out) return E_POINTER;     /* (these two answers are reAL's: a fault before; Microsoft's not measured) */
        *out = NULL;
        if (outer) return CLASS_E_NOAGGREGATION;
        return com_create(clsid, riid, out);
    }
    return s_cocreate(clsid, outer, ctx, riid, out);
}

static HRESULT WINAPI hook_cocreateex(REFCLSID clsid, IUnknown *outer, DWORD ctx, COSERVERINFO *si, DWORD n, MULTI_QI *qi)
{
    if (com_handles(clsid) && n && qi) {
        char gb[64];
        LOG_CALL("CoCreateInstanceEx(%s): reAL", rl_guid_str(clsid, gb));
        if (outer) return CLASS_E_NOAGGREGATION;
        IUnknown *u = NULL;
        HRESULT hr = com_create(clsid, &IID_IUnknown, (void **)&u);
        DWORD ok = 0;
        for (DWORD i = 0; i < n; i++) {
            qi[i].pItf = NULL;
            qi[i].hr = FAILED(hr) ? hr : IUnknown_QueryInterface(u, qi[i].pIID, (void **)&qi[i].pItf);
            if (SUCCEEDED(qi[i].hr)) ok++;
        }
        if (u) IUnknown_Release(u);
        if (FAILED(hr)) return hr;
        return ok == n ? S_OK : ok ? CO_S_NOTALLINTERFACES : E_NOINTERFACE;
    }
    return s_cocreateex(clsid, outer, ctx, si, n, qi);
}

/* class factory for CoGetClassObject */
typedef struct { IClassFactory iface; CLSID clsid; LONG refs; } rm_factory;
static HRESULT WINAPI rmf_qi(IClassFactory *i, REFIID riid, void **out)
{
    if (!out) return E_POINTER;
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IClassFactory)) { *out = i; i->lpVtbl->AddRef(i); return S_OK; }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI rmf_addref(IClassFactory *i) { return InterlockedIncrement(&((rm_factory *)i)->refs); }
static ULONG WINAPI rmf_release(IClassFactory *i)
{
    LONG r = InterlockedDecrement(&((rm_factory *)i)->refs);
    if (!r) HeapFree(GetProcessHeap(), 0, i);
    return r;
}
static HRESULT WINAPI rmf_create(IClassFactory *i, IUnknown *outer, REFIID riid, void **out)
{
    if (!out) return E_POINTER;     /* (these two answers are reAL's: a fault before; Microsoft's not measured) */
    *out = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    return com_create(&((rm_factory *)i)->clsid, riid, out);
}
static HRESULT WINAPI rmf_lock(IClassFactory *i, BOOL l) { return S_OK; }
static IClassFactoryVtbl rmf_vtbl = { rmf_qi, rmf_addref, rmf_release, rmf_create, rmf_lock };

static HRESULT WINAPI hook_cogetclass(REFCLSID clsid, DWORD ctx, COSERVERINFO *si, REFIID riid, LPVOID *out)
{
    if (com_handles(clsid)) {
        char gb[64];
        LOG_CALL("CoGetClassObject(%s): reAL", rl_guid_str(clsid, gb));
        if (!out) return E_POINTER;     /* (these two answers are reAL's: a fault before; Microsoft's not measured) */
        *out = NULL;
        rm_factory *f = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*f));
        if (!f) return E_OUTOFMEMORY;
        f->iface.lpVtbl = &rmf_vtbl;
        f->clsid = *clsid;
        f->refs = 1;
        HRESULT hr = rmf_qi(&f->iface, riid, out);
        rmf_release(&f->iface);
        return hr;
    }
    return s_cogetclass(clsid, ctx, si, riid, out);
}

/* follow import thunks / jump stubs to the function body */
static BYTE *resolve_code(BYTE *p)
{
    for (int i = 0; i < 4 && p; i++) {
        if (p[0] == 0xE9) p = p + 5 + *(INT32 *)(p + 1);
        else if (p[0] == 0xEB) p = p + 2 + (signed char)p[1];
        else if (p[0] == 0xFF && p[1] == 0x25) p = **(BYTE ***)(p + 2);
        else break;
    }
    return p;
}

/* length of one instruction among those that start ordinary x86 function prologues; 0 = unknown */
static int insn_len(const BYTE *p)
{
    switch (p[0]) {
    case 0x50: case 0x51: case 0x52: case 0x53: case 0x55: case 0x56: case 0x57: return 1;   /* push reg */
    case 0x6A: return 2;                                                                    /* push imm8 */
    case 0x68: return 5;                                                                    /* push imm32 */
    case 0x8B: case 0x89: case 0x33: case 0x31:                                             /* mov/xor r,r/m */
        if ((p[1] & 0xC0) == 0xC0) return 2;
        if ((p[1] & 0xC7) == 0x45 || (p[1] & 0xC7) == 0x44) return (p[1] & 7) == 4 ? 4 : 3; /* [ebp+d8] / [esp+d8] */
        return 0;
    case 0x83: if ((p[1] & 0xC0) == 0xC0) return 3; return 0;                                 /* op r, imm8 */
    case 0x81: if ((p[1] & 0xC0) == 0xC0) return 6; return 0;                                 /* op r, imm32 */
    case 0xB8: case 0xB9: case 0xBA: return 5;                                              /* mov r, imm32 */
    case 0xF6:                                                                              /* test r/m8, imm8 */
        if ((p[1] & 0x38) != 0) return 0;
        if ((p[1] & 0xC0) == 0xC0) return 3;
        if (p[1] == 0x05) return 7;                                     /* [abs32]: Wine's midiOutCachePatches */
        return 0;
    case 0x8D:                                                                              /* lea r, [r+d8] */
        if ((p[1] & 0xC0) == 0x40) return (p[1] & 7) == 4 ? 4 : 3;
        return 0;
    default: return 0;
    }
}

/* 32 bytes for a trampoline: the hooks share one page (a VirtualAlloc each reserved 64 KB of address space for 32
 * bytes, and a failed patch kept its block) */
static BYTE *trampoline(void)
{
    static BYTE *page;
    static LONG used;
    if (!page) {
        BYTE *pg = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (!pg) return NULL;
        if (InterlockedCompareExchangePointer((void **)&page, pg, NULL)) VirtualFree(pg, 0, MEM_RELEASE);
    }
    LONG k = InterlockedIncrement(&used) - 1;
    return k < 4096 / 32 ? page + 32 * k : NULL;
}

/* patch fn so that it jumps to repl; *orig (and the return value) is a pointer that runs the original.  *orig is
 * set before the jump goes live: another thread may call fn, and so repl, at once */
void *rl_hotpatch(void *fn, void *repl, const char *name, void **orig)
{
    BYTE *p = resolve_code(fn);
    DWORD old;
    if (!p) return NULL;
    if (p[0] == 0x8B && p[1] == 0xFF) {             /* mov edi,edi with 5 bytes of padding before: hot-patch point */
        int pad = 1;
        for (int i = 1; i <= 5; i++) if (p[-i] != 0x90 && p[-i] != 0xCC) pad = 0;
        if (pad && VirtualProtect(p - 5, 7, PAGE_EXECUTE_READWRITE, &old)) {
            *(void *volatile *)orig = p + 2;
            p[-5] = 0xE9;
            *(INT32 *)(p - 4) = (INT32)((BYTE *)repl - p);
            *(volatile WORD *)p = 0xF9EB;           /* jmp short -7 */
            VirtualProtect(p - 5, 7, old, &old);
            FlushInstructionCache(GetCurrentProcess(), p - 5, 7);
            LOG_INFO("hooked %s (hot-patch at %p)", name, (void *)p);
            return p + 2;
        }
    }
    /* generic: move whole prologue instructions (>= 5 bytes) into a trampoline */
    int len = 0;
    while (len < 5) { int n = insn_len(p + len); if (!n) break; len += n; }
    if (len < 5) {
        LOG_INFO("cannot hook %s: unknown prologue %02x %02x %02x %02x %02x %02x", name, p[0], p[1], p[2], p[3], p[4], p[5]);
        return NULL;
    }
    if (!VirtualProtect(p, len, PAGE_EXECUTE_READWRITE, &old)) return NULL;
    BYTE *t = trampoline();
    if (!t) { VirtualProtect(p, len, old, &old); return NULL; }
    memcpy(t, p, len);
    t[len] = 0xE9;
    *(INT32 *)(t + len + 1) = (INT32)((p + len) - (t + len + 5));
    FlushInstructionCache(GetCurrentProcess(), t, 32);
    *(void *volatile *)orig = t;
    /* (a thread that comes in meanwhile must not jump by half a distance: it turns on the spot, on a jump to itself, until
     * the jump's first two bytes go in at once, last) */
    volatile BYTE *v = p;
    const DWORD dist = (DWORD)((BYTE *)repl - (p + 5));
    *(volatile WORD *)v = 0xFEEB;
    for (int i = 2; i < len; i++) v[i] = i < 5 ? (BYTE)(dist >> 8 * (i - 1)) : 0x90;
    *(volatile WORD *)v = (WORD)(0xE9 | (dist & 0xff) << 8);
    VirtualProtect(p, len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, len);
    LOG_INFO("hooked %s (trampoline, %d bytes)", name, len);
    return t;
}

static volatile LONG s_com_done;
static LONG s_com_reported;

static void com_hook_once(int can_load)
{
    static HANDLE mine;
    if (!mine) {   /* only one copy of reAL in a process hooks COM */
        char name[64];
        snprintf(name, sizeof(name), "Local\\reAL.music.%lu", (unsigned long)GetCurrentProcessId());
        HANDLE m = CreateMutexA(NULL, FALSE, name);
        if (m && GetLastError() == ERROR_ALREADY_EXISTS) {
            CloseHandle(m);
            s_com_done = 1;
            LOG_INFO("COM: another reAL in this process already serves DirectMusic and A3D");
            return;
        }
        mine = m;
        /* reDM's threads, objects and COM hooks live in this module: games that FreeLibrary dsound.dll when
         * they release DirectSound (Midnight Club II does) must not unload it under them */
        HMODULE pin;
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, (LPCSTR)com_hook_once, &pin))
            LOG_INFO("COM: cannot pin reAL in memory (%lu)", GetLastError());
        rl_a3d1_watch();
    }
    HMODULE ole = GetModuleHandleA("ole32.dll");
    if (!ole && can_load) ole = LoadLibraryA("ole32.dll");
    if (!ole) {
        if (!s_com_reported) { s_com_reported = 1; LOG_INFO("COM: ole32 not loaded yet, hooking later"); }
        return;
    }
    s_com_done = 1;
    void *a = (void *)GetProcAddress(ole, "CoCreateInstance");
    void *b = (void *)GetProcAddress(ole, "CoCreateInstanceEx");
    void *c = (void *)GetProcAddress(ole, "CoGetClassObject");
    if (a) rl_hotpatch(a, (void *)hook_cocreate, "CoCreateInstance", (void **)&s_cocreate);
    if (b) rl_hotpatch(b, (void *)hook_cocreateex, "CoCreateInstanceEx", (void **)&s_cocreateex);
    if (c) rl_hotpatch(c, (void *)hook_cogetclass, "CoGetClassObject", (void **)&s_cogetclass);
    if (!s_cocreate) LOG_INFO("COM: CoCreateInstance not hooked; DirectMusic (and A3D) stay with Windows");
}

/* called at load (ole32 already mapped) and again from DirectSoundCreate, where ole32 can be loaded */
static void rl_com_hook(int can_load)
{
    static SRWLOCK lock = SRWLOCK_INIT;
    if (!g_cfg.enabled || !(g_cfg.music || g_cfg.a3d) || s_com_done) return;
    /* two threads creating DirectSound at once must not hot-patch twice (the second patch would hook our
     * own hook and recurse) */
    AcquireSRWLockExclusive(&lock);
    if (s_com_done) { ReleaseSRWLockExclusive(&lock); return; }
    com_hook_once(can_load);
    ReleaseSRWLockExclusive(&lock);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = inst;
        s_from_start = reserved != NULL;
        DisableThreadLibraryCalls(inst);
        rl_config_load();
        rl_refused_install();
        rl_com_hook(0);
        rl_midi_hook(0);
    } else if (reason == DLL_PROCESS_DETACH) {
        rl_refused_summary(reserved != NULL);
        rl_log_shutdown(reserved != NULL);
    }
    return TRUE;
}


/* ---------------------------------------------------------------- playback */

HRESULT WINAPI DirectSoundCreate(LPCGUID guid, LPDIRECTSOUND *out, LPUNKNOWN outer)
{
    char gb[64];
    LOG_CALL("DirectSoundCreate(%s)", rl_guid_str(guid, gb));
    rl_com_hook(1);
    rl_midi_hook(1);
    if (!g_cfg.enabled) {
        HRESULT (WINAPI *fn)(LPCGUID, LPDIRECTSOUND *, LPUNKNOWN) = REAL_PROC("DirectSoundCreate");
        return fn ? fn(guid, out, outer) : DSERR_NODRIVER;
    }
    if (!out) return DSERR_INVALIDPARAM;
    *out = NULL;
    if (outer) return DSERR_NOAGGREGATION;
    IDirectSound *ds;
    HRESULT hr = rl_dsound_create(&IID_IDirectSound, (void **)&ds, FALSE);
    if (FAILED(hr)) return hr;
    hr = IDirectSound_Initialize(ds, guid);
    if (FAILED(hr)) { IDirectSound_Release(ds); return hr; }
    *out = ds;
    return DS_OK;
}

HRESULT WINAPI DirectSoundCreate8(LPCGUID guid, LPDIRECTSOUND8 *out, LPUNKNOWN outer)
{
    char gb[64];
    LOG_CALL("DirectSoundCreate8(%s)", rl_guid_str(guid, gb));
    rl_com_hook(1);
    rl_midi_hook(1);
    if (!g_cfg.enabled) {
        HRESULT (WINAPI *fn)(LPCGUID, LPDIRECTSOUND8 *, LPUNKNOWN) = REAL_PROC("DirectSoundCreate8");
        return fn ? fn(guid, out, outer) : DSERR_NODRIVER;
    }
    if (!out) return DSERR_INVALIDPARAM;
    *out = NULL;
    if (outer) return DSERR_NOAGGREGATION;
    IDirectSound8 *ds;
    HRESULT hr = rl_dsound_create(&IID_IDirectSound8, (void **)&ds, TRUE);
    if (FAILED(hr)) return hr;
    hr = IDirectSound8_Initialize(ds, guid);
    if (FAILED(hr)) { IDirectSound8_Release(ds); return hr; }
    *out = ds;
    return DS_OK;
}

/* a3d.dll's one function, exported for a copy of reAL under that name (and see rl_a3d1_watch): 1 where there is A3D, and
 * DirectSound with DirectSound's answer where there is none */
HRESULT WINAPI A3dCreate(LPGUID dev, LPDIRECTSOUND *out, LPUNKNOWN outer)
{
    if (!g_cfg.enabled || !g_cfg.a3d) return DirectSoundCreate(dev, out, NULL);
    LOG_CALL("A3dCreate");
    rl_com_hook(1);
    rl_midi_hook(1);
    if (!out) return E_INVALIDARG;
    *out = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    IDirectSound *ds;
    HRESULT hr = rl_a3d1_create(&IID_IDirectSound, (void **)&ds);
    if (FAILED(hr)) return hr;
    if (FAILED(IDirectSound_Initialize(ds, dev))) { IDirectSound_Release(ds); return DirectSoundCreate(dev, out, NULL); }
    *out = ds;
    return 1;
}

static const char  DEV_DESC_A[] = "reAL (Creative ALchemy compatible)";
static const WCHAR DEV_DESC_W[] = L"reAL (Creative ALchemy compatible)";

HRESULT WINAPI DirectSoundEnumerateA(LPDSENUMCALLBACKA cb, LPVOID ctx)
{
    LOG_CALL("DirectSoundEnumerateA");
    if (!g_cfg.enabled) {
        HRESULT (WINAPI *fn)(LPDSENUMCALLBACKA, LPVOID) = REAL_PROC("DirectSoundEnumerateA");
        return fn ? fn(cb, ctx) : DSERR_NODRIVER;
    }
    if (!cb) return DSERR_INVALIDPARAM;
    if (cb(NULL, "Primary Sound Driver", "", ctx))
        cb((LPGUID)&RL_DEVICE_GUID, DEV_DESC_A, "dsound.dll", ctx);
    return DS_OK;
}

HRESULT WINAPI DirectSoundEnumerateW(LPDSENUMCALLBACKW cb, LPVOID ctx)
{
    LOG_CALL("DirectSoundEnumerateW");
    if (!g_cfg.enabled) {
        HRESULT (WINAPI *fn)(LPDSENUMCALLBACKW, LPVOID) = REAL_PROC("DirectSoundEnumerateW");
        return fn ? fn(cb, ctx) : DSERR_NODRIVER;
    }
    if (!cb) return DSERR_INVALIDPARAM;
    if (cb(NULL, L"Primary Sound Driver", L"", ctx))
        cb((LPGUID)&RL_DEVICE_GUID, DEV_DESC_W, L"dsound.dll", ctx);
    return DS_OK;
}

/* ---------------------------------------------------------------- capture: forwarded */

HRESULT WINAPI DirectSoundCaptureCreate(LPCGUID guid, LPDIRECTSOUNDCAPTURE *out, LPUNKNOWN outer)
{
    HRESULT (WINAPI *fn)(LPCGUID, LPDIRECTSOUNDCAPTURE *, LPUNKNOWN) = REAL_PROC("DirectSoundCaptureCreate");
    if (out) *out = NULL;
    return fn ? fn(guid, out, outer) : DSERR_NODRIVER;
}

HRESULT WINAPI DirectSoundCaptureCreate8(LPCGUID guid, LPDIRECTSOUNDCAPTURE8 *out, LPUNKNOWN outer)
{
    HRESULT (WINAPI *fn)(LPCGUID, LPDIRECTSOUNDCAPTURE8 *, LPUNKNOWN) = REAL_PROC("DirectSoundCaptureCreate8");
    if (out) *out = NULL;
    return fn ? fn(guid, out, outer) : DSERR_NODRIVER;
}

HRESULT WINAPI DirectSoundCaptureEnumerateA(LPDSENUMCALLBACKA cb, LPVOID ctx)
{
    HRESULT (WINAPI *fn)(LPDSENUMCALLBACKA, LPVOID) = REAL_PROC("DirectSoundCaptureEnumerateA");
    return fn ? fn(cb, ctx) : DS_OK; /* no capture devices */
}

HRESULT WINAPI DirectSoundCaptureEnumerateW(LPDSENUMCALLBACKW cb, LPVOID ctx)
{
    HRESULT (WINAPI *fn)(LPDSENUMCALLBACKW, LPVOID) = REAL_PROC("DirectSoundCaptureEnumerateW");
    return fn ? fn(cb, ctx) : DS_OK;
}

HRESULT WINAPI DirectSoundFullDuplexCreate(LPCGUID cap_dev, LPCGUID ren_dev, LPCDSCBUFFERDESC cdesc,
    LPCDSBUFFERDESC rdesc, HWND hwnd, DWORD level, LPDIRECTSOUNDFULLDUPLEX *fd,
    LPDIRECTSOUNDCAPTUREBUFFER8 *cbuf, LPDIRECTSOUNDBUFFER8 *rbuf, LPUNKNOWN outer)
{
    HRESULT (WINAPI *fn)(LPCGUID, LPCGUID, LPCDSCBUFFERDESC, LPCDSBUFFERDESC, HWND, DWORD,
        LPDIRECTSOUNDFULLDUPLEX *, LPDIRECTSOUNDCAPTUREBUFFER8 *, LPDIRECTSOUNDBUFFER8 *, LPUNKNOWN)
        = REAL_PROC("DirectSoundFullDuplexCreate");
    return fn ? fn(cap_dev, ren_dev, cdesc, rdesc, hwnd, level, fd, cbuf, rbuf, outer) : DSERR_NODRIVER;
}

HRESULT WINAPI GetDeviceID(LPCGUID src, LPGUID dst)
{
    if (!dst) return DSERR_INVALIDPARAM;
    /* only the default playback aliases and reAL's own GUID map here; other GUIDs may be capture devices */
    if (g_cfg.enabled && (!src || IsEqualGUID(src, &GUID_NULL) || IsEqualGUID(src, &DSDEVID_DefaultPlayback) ||
                          IsEqualGUID(src, &DSDEVID_DefaultVoicePlayback) || IsEqualGUID(src, &RL_DEVICE_GUID))) {
        *dst = RL_DEVICE_GUID; return DS_OK;
    }
    HRESULT (WINAPI *fn)(LPCGUID, LPGUID) = REAL_PROC("GetDeviceID");
    return fn ? fn(src, dst) : DSERR_NODRIVER;
}

/* ---------------------------------------------------------------- COM class factory */

typedef struct { IClassFactory IClassFactory_iface; BOOL ds8; } rl_factory;

static HRESULT WINAPI cf_QueryInterface(IClassFactory *iface, REFIID riid, void **out)
{
    if (!out) return E_POINTER;
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IClassFactory)) {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI cf_AddRef(IClassFactory *iface) { (void)iface; return 2; }
static ULONG WINAPI cf_Release(IClassFactory *iface) { (void)iface; return 1; }
static HRESULT WINAPI cf_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID riid, void **out)
{
    rl_factory *f = impl_from(iface, rl_factory, IClassFactory_iface);
    if (!out) return E_POINTER;     /* (these two answers are reAL's: a fault before; Microsoft's not measured) */
    *out = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    return rl_dsound_create(riid, out, f->ds8);
}
static HRESULT WINAPI cf_LockServer(IClassFactory *iface, BOOL lock) { (void)iface; (void)lock; return S_OK; }

static IClassFactoryVtbl cf_vtbl = { cf_QueryInterface, cf_AddRef, cf_Release, cf_CreateInstance, cf_LockServer };
static rl_factory s_cf_ds  = { { &cf_vtbl }, FALSE };
static rl_factory s_cf_ds8 = { { &cf_vtbl }, TRUE };

/* ---------------------------------------------------------------- reDM as a registered COM server
 * A game that creates DirectMusic before anything loads dsound.dll (or never loads it from its own folder) is out of
 * reach of the COM hooks.  For those, a copy of reAL (reDM.dll) can be registered as the DirectMusic classes'
 * server with regsvr32; it then serves them where music is enabled for the game, and elsewhere hands the request to
 * the server that was registered before it (normally Windows' dmloader/dmime/dmusic), so other programs are unaffected. */
static const CLSID s_CLSID_DirectSoundWave = { 0x8a667154, 0xf9cb, 0x11d2, { 0xad, 0x8a, 0x00, 0x60, 0xb0, 0x57, 0x5a, 0xbc } };
static const CLSID s_CLSID_DirectMusicStyle = { 0xd2ac288a, 0xb39b, 0x11d1, { 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd } };
static const CLSID s_CLSID_DirectMusicBand = { 0x79ba9e00, 0xb6ee, 0x11d1, { 0x86, 0xbe, 0x00, 0xc0, 0x4f, 0xbf, 0x8f, 0xef } };
static const CLSID s_CLSID_DirectMusicChordMap = { 0xd2ac288f, 0xb39b, 0x11d1, { 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd } };
static const CLSID s_CLSID_DirectMusicComposer = { 0xd2ac2890, 0xb39b, 0x11d1, { 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd } };
static const struct { const CLSID *clsid; const char *dll; } s_music_classes[] = {
    { &CLSID_DirectMusicLoader, "dmloader.dll" },
    { &CLSID_DirectMusicPerformance, "dmime.dll" },
    { &CLSID_DirectMusicSegment, "dmime.dll" },
    { &CLSID_DirectMusicGraph, "dmime.dll" },
    { &CLSID_DirectMusic, "dmusic.dll" },
    { &s_CLSID_DirectSoundWave, "dswave.dll" },
    { &s_CLSID_DirectMusicStyle, "dmstyle.dll" },
    { &s_CLSID_DirectMusicBand, "dmband.dll" },
    { &s_CLSID_DirectMusicChordMap, "dmcompos.dll" },
    { &s_CLSID_DirectMusicComposer, "dmcompos.dll" },
    { &CLSID_DirectMusicScript, "dmscript.dll" },
};
#define MUSIC_PREV "reAL.previous"

static void clsid_key(const CLSID *c, char *out, size_t n)
{
    snprintf(out, n, "CLSID\\{%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}\\InprocServer32",
             (unsigned long)c->Data1, c->Data2, c->Data3, c->Data4[0], c->Data4[1], c->Data4[2], c->Data4[3],
             c->Data4[4], c->Data4[5], c->Data4[6], c->Data4[7]);
}

static BOOL reg_get(HKEY k, const char *name, char *out, DWORD n)
{
    DWORD type, sz = n - 1;
    if (RegQueryValueExA(k, name, NULL, &type, (BYTE *)out, &sz) != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) return FALSE;
    out[sz < n ? sz : n - 1] = 0;
    return out[0] != 0;
}

/* the server registered before reAL (or Windows' own) */
static HRESULT music_forward(REFCLSID clsid, REFIID riid, LPVOID *out)
{
    char key[128], path[MAX_PATH], self[MAX_PATH];
    const char *dll = NULL;
    for (size_t i = 0; i < sizeof(s_music_classes) / sizeof(s_music_classes[0]); i++)
        if (IsEqualCLSID(clsid, s_music_classes[i].clsid)) dll = s_music_classes[i].dll;
    if (!dll) return CLASS_E_CLASSNOTAVAILABLE;
    GetModuleFileNameA(g_self, self, MAX_PATH);
    self[MAX_PATH - 1] = 0;             /* (no terminator on Windows XP when cut) */
    path[0] = 0;
    HKEY k;
    clsid_key(clsid, key, sizeof(key));
    if (RegOpenKeyExA(HKEY_CLASSES_ROOT, key, 0, KEY_READ, &k) == ERROR_SUCCESS) {
        if (!reg_get(k, MUSIC_PREV, path, sizeof(path)) || !_stricmp(path, self)) path[0] = 0;
        RegCloseKey(k);
    }
    if (!path[0]) {
        UINT n = GetSystemDirectoryA(path, MAX_PATH - 16);
        if (!n || n >= MAX_PATH - 16) return CLASS_E_CLASSNOTAVAILABLE;
        lstrcatA(path, "\\");
        lstrcatA(path, dll);
    }
    HMODULE h = LoadLibraryA(path);
    HRESULT (WINAPI *fn)(REFCLSID, REFIID, LPVOID *) = h ? (void *)GetProcAddress(h, "DllGetClassObject") : NULL;
    LOG_INFO("music: DirectMusic class handed to %s (%s)", path, fn ? "ok" : "not loadable");
    return fn ? fn(clsid, riid, out) : CLASS_E_CLASSNOTAVAILABLE;
}

/* a copy of reAL under the name of one of Aureal's DLLs: the SDK's A3dInitialize has a3d.dll and a3dapi.dll register
 * themselves, and that is not to make them DirectMusic's.  There is nothing for them to do: a game has written A3D's classes
 * itself, or gets them from the reAL that is in the process */
static BOOL as_aureals(void)
{
    char self[MAX_PATH];
    GetModuleFileNameA(g_self, self, MAX_PATH);
    self[MAX_PATH - 1] = 0;
    const char *n = strrchr(self, '\\');
    n = n ? n + 1 : self;
    return !_stricmp(n, "a3d.dll") || !_stricmp(n, "a3dapi.dll");
}
HRESULT WINAPI DllRegisterServer(void)
{
    char self[MAX_PATH], key[128], cur[MAX_PATH], prev[MAX_PATH];
    if (as_aureals()) return S_OK;
    GetModuleFileNameA(g_self, self, MAX_PATH);
    self[MAX_PATH - 1] = 0;
    for (size_t i = 0; i < sizeof(s_music_classes) / sizeof(s_music_classes[0]); i++) {
        HKEY k;
        clsid_key(s_music_classes[i].clsid, key, sizeof(key));
        if (RegCreateKeyExA(HKEY_CLASSES_ROOT, key, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &k, NULL) != ERROR_SUCCESS)
            return SELFREG_E_CLASS;
        if (!reg_get(k, MUSIC_PREV, prev, sizeof(prev))) {      /* first registration: remember what was there */
            if (!reg_get(k, NULL, cur, sizeof(cur)) || !_stricmp(cur, self)) {
                UINT n = GetSystemDirectoryA(cur, MAX_PATH - 16);
                cur[n < MAX_PATH - 16 ? n : 0] = 0;
                lstrcatA(cur, "\\");
                lstrcatA(cur, s_music_classes[i].dll);
            }
            RegSetValueExA(k, MUSIC_PREV, 0, REG_SZ, (const BYTE *)cur, lstrlenA(cur) + 1);
        }
        RegSetValueExA(k, NULL, 0, REG_SZ, (const BYTE *)self, lstrlenA(self) + 1);
        RegSetValueExA(k, "ThreadingModel", 0, REG_SZ, (const BYTE *)"Both", 5);
        RegCloseKey(k);
    }
    LOG_INFO("music: registered %s as the DirectMusic loader/performance/segment/DirectMusic server", self);
    return S_OK;
}

HRESULT WINAPI DllUnregisterServer(void)
{
    char key[128], prev[MAX_PATH];
    if (as_aureals()) return S_OK;
    for (size_t i = 0; i < sizeof(s_music_classes) / sizeof(s_music_classes[0]); i++) {
        HKEY k;
        clsid_key(s_music_classes[i].clsid, key, sizeof(key));
        if (RegOpenKeyExA(HKEY_CLASSES_ROOT, key, 0, KEY_READ | KEY_WRITE, &k) != ERROR_SUCCESS) continue;
        if (reg_get(k, MUSIC_PREV, prev, sizeof(prev))) {
            RegSetValueExA(k, NULL, 0, REG_SZ, (const BYTE *)prev, lstrlenA(prev) + 1);
            RegDeleteValueA(k, MUSIC_PREV);
        }
        RegCloseKey(k);
    }
    LOG_INFO("music: DirectMusic servers restored");
    return S_OK;
}

HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID riid, LPVOID *out)
{
    char gb[64];
    LOG_CALL("DllGetClassObject(%s)", rl_guid_str(clsid, gb));
    if (clsid && rm_handles(clsid)) {         /* reached only through a regsvr32 registration (see above) */
        if (!out) return E_POINTER;     /* (these two answers are reAL's: a fault before; Microsoft's not measured) */
        *out = NULL;
        if (!g_cfg.enabled || !g_cfg.music) return music_forward(clsid, riid, out);
        rl_com_hook(1);                     /* from here on the COM hooks serve the game directly */
        return hook_cogetclass(clsid, CLSCTX_INPROC_SERVER, NULL, riid, out);
    }
    /* Under the name of Aureal's own DLLs, for a program that loads nothing else of reAL's (a copy as a3dapi.dll or a3d.dll) */
    if (g_cfg.enabled && com_handles(clsid) && (rl_a3d_handles(clsid) || rl_a3d1_handles(clsid))) {
        rl_com_hook(1);
        rl_midi_hook(1);
        return hook_cogetclass(clsid, CLSCTX_INPROC_SERVER, NULL, riid, out);
    }
    /* DirectSound's private device-enumeration class: ALchemy does not offer it (CLASS_E_CLASSNOTAVAILABLE).
     * Forwarding it hands games the real dsound's device GUIDs instead of reAL's */
    static const CLSID clsid_private = { 0x11ab3ec0, 0x25ec, 0x11d1, { 0xa4, 0xd8, 0x00, 0xc0, 0x4f, 0xc2, 0x8a, 0xca } };
    if (g_cfg.enabled && clsid && IsEqualCLSID(clsid, &clsid_private)) {
        if (out) *out = NULL;
        return CLASS_E_CLASSNOTAVAILABLE;
    }
    if (!g_cfg.enabled || !clsid ||
        (!IsEqualCLSID(clsid, &CLSID_DirectSound) && !IsEqualCLSID(clsid, &CLSID_DirectSound8))) {
        HRESULT (WINAPI *fn)(REFCLSID, REFIID, LPVOID *) = REAL_PROC("DllGetClassObject");
        if (out) *out = NULL;
        return fn ? fn(clsid, riid, out) : CLASS_E_CLASSNOTAVAILABLE;
    }
    /* Here through the registry, past the COM hooks: reAL was not in the process when the game made DirectSound, and so
     * not either if it asked for A3D before, as such a game does.  It has settled on something else by now; an A3D that
     * turned up when it looks again would be half used (Unreal: every A3D sound silent).  So none this time */
    if (g_cfg.a3d && !s_a3d_late && !s_from_start) {
        s_a3d_late = TRUE;
        LOG_INFO("A3D: reAL was loaded after the game could look for it, so not offered this time (reAL's winmm.dll next to the game loads it in time)");
    }
    if (!out) return E_POINTER;     /* (these two answers are reAL's: a fault before; Microsoft's not measured) */
    rl_factory *f = IsEqualCLSID(clsid, &CLSID_DirectSound8) ? &s_cf_ds8 : &s_cf_ds;
    if (!riid) { *out = NULL; return E_INVALIDARG; }
    return cf_QueryInterface(&f->IClassFactory_iface, riid, out);
}

HRESULT WINAPI DllCanUnloadNow(void)
{
    return S_FALSE;
}
