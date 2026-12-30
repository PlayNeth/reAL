/* reAL: Aureal A3D 1.x (a3d.dll), for games that ask for it (a3d=true).
 *
 * A3D 1.x is an IDirectSound of Aureal's: a game makes its buffers and moves them as with DirectSound3D, and the same
 * object has IA3d and IA3d2 beside it, which say how much of the treble the air takes and little else.  So here it is
 * reAL's own IDirectSound, its 3D buffers placed by A3D's rules in place of DirectSound3D's (a3dlaw.c).
 *
 * The answers are Aureal's own driver's (tests/a3d1test_aureal.txt, with tools/a3d-kit).  What differs on purpose: the
 * caps and the speakers are reAL's, and there is no splash screen.
 *
 * A game gets it from COM (dllmain.c) or from _A3dCreate@12 in the a3d.dll that came with the game, which reAL takes
 * over as it is loaded (rl_a3d1_watch). */
#define COBJMACROS
#include <string.h>
#include "real.h"
#include "a3d.h"

#define G(n, a, b, c, d0, d1, d2, d3, d4, d5, d6, d7) \
    static const GUID n = { a, b, c, { d0, d1, d2, d3, d4, d5, d6, d7 } }
G(CLSID_A3d_, 0xd8f1eee0, 0xf634, 0x11cf, 0x87, 0x00, 0x00, 0xa0, 0x24, 0x5d, 0x91, 0x8b);
G(IID_A3d_,   0xd8f1eee1, 0xf634, 0x11cf, 0x87, 0x00, 0x00, 0xa0, 0x24, 0x5d, 0x91, 0x8b);
G(IID_A3d2_,  0xfb80d1e0, 0x98d3, 0x11d1, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);

/* the treble's factor, one for the process as Aureal's */
static volatile float s_absorb = 1.0f;

/* the listener's rolloff (or its Doppler factor) set: the absorption goes with it, deferred or not */
void rl_a3d1_rolloff(float roll) { s_absorb = roll > 0.0f ? roll : 0.0f; }
float rl_a3d1_absorb(void) { return s_absorb; }

/* ---------------------------------------------------------------- IA3d and IA3d2: one table, IA3d's methods first */
#define DS(p) impl_from(p, rl_dsound, a3d1.vtbl)
static HRESULT WINAPI one_QueryInterface(void *p, REFIID iid, void **out) { return IDirectSound8_QueryInterface(&DS(p)->IDirectSound8_iface, iid, out); }
static ULONG WINAPI one_AddRef(void *p) { return IDirectSound8_AddRef(&DS(p)->IDirectSound8_iface); }
static ULONG WINAPI one_Release(void *p) { return IDirectSound8_Release(&DS(p)->IDirectSound8_iface); }
/* what the front and back speakers are (1 headphones, 2 and 3 speakers close together and far apart), and 1 for two of
 * them, 2 for four.  0: the first one, the front's, two.  Kept to be answered: the speakers are Windows' to say */
static HRESULT WINAPI one_SetOutputMode(void *p, DWORD front, DWORD back, DWORD speakers)
{
    LOG_CALL("A3D 1: SetOutputMode(%lu, %lu, %lu)", front, back, speakers);
    if (front > 3 || back > 3 || speakers > 2) return E_INVALIDARG;
    DWORD *m = DS(p)->a3d1.mode;
    m[0] = front ? front : 1; m[1] = back ? back : m[0]; m[2] = speakers ? speakers : 1;
    return S_OK;
}
static HRESULT WINAPI one_GetOutputMode(void *p, LPDWORD front, LPDWORD back, LPDWORD speakers)
{
    if (!front || !back || !speakers) return E_INVALIDARG;
    const DWORD *m = DS(p)->a3d1.mode;
    *front = m[0]; *back = m[1]; *speakers = m[2];
    return S_OK;
}
/* who has the card's voices when there are more sounds than those: nothing to share out here */
static HRESULT WINAPI one_SetResourceManagerMode(void *p, DWORD m)
{
    if (m > 3) return E_INVALIDARG;
    DS(p)->a3d1.manager = m;
    return S_OK;
}
static HRESULT WINAPI one_GetResourceManagerMode(void *p, LPDWORD m) { if (!m) return E_INVALIDARG; *m = DS(p)->a3d1.manager; return S_OK; }
static HRESULT WINAPI one_SetHFAbsorbFactor(void *p, float f)
{
    rl_device *dev = DS(p)->dev;
    LOG_CALL("A3D 1: SetHFAbsorbFactor(%g)", f);
    if (dev) EnterCriticalSection(&dev->lock);
    s_absorb = f > 0.05f ? f : 0.01f;                   /* (heard from the next 3D setting on, as Aureal's) */
    if (dev) { dev->listener_dirty = TRUE; LeaveCriticalSection(&dev->lock); }
    return S_OK;
}
static HRESULT WINAPI one_GetHFAbsorbFactor(void *p, float *f) { (void)p; if (!f) return E_INVALIDARG; *f = s_absorb; return S_OK; }
/* (a game that never says is taken for an older one: rl_a3d1_old) */
static HRESULT WINAPI one_RegisterVersion(void *p, DWORD v)
{
    LOG_CALL("A3D 1: version %lu", v);
    if (v != 10 && v != 12) return E_INVALIDARG;
    DS(p)->a3d1.version = v;
    return S_OK;
}
BOOL rl_a3d1_old(const rl_buffer *b) { return b->is_a3d1 && (!b->owner || !b->owner->a3d1.version); }
/* the caps as Aureal's gives them: the size and, for its software, the version, 13; the rest 0 */
static HRESULT caps(LPDWORD c, DWORD size, DWORD version)
{
    if (!c || !*c) return E_INVALIDARG;
    const DWORD v[5] = { size, version }, n = *c < size ? *c : size;
    memcpy(c, v, n);
    *c = n;
    return S_OK;
}
static HRESULT WINAPI one_GetSoftwareCaps(void *p, LPDWORD c) { (void)p; return caps(c, 20, 13); }
static HRESULT WINAPI one_GetHardwareCaps(void *p, LPDWORD c) { (void)p; return caps(c, 16, 0); }

static const void *const one_vtbl[] = {
    (void *)one_QueryInterface, (void *)one_AddRef, (void *)one_Release, (void *)one_SetOutputMode, (void *)one_GetOutputMode,
    (void *)one_SetResourceManagerMode, (void *)one_GetResourceManagerMode, (void *)one_SetHFAbsorbFactor, (void *)one_GetHFAbsorbFactor,
    (void *)one_RegisterVersion, (void *)one_GetSoftwareCaps, (void *)one_GetHardwareCaps,
};

/* ---------------------------------------------------------------- how a game comes by it */
BOOL rl_a3d1_handles(REFCLSID clsid) { return g_cfg.a3d && clsid && IsEqualCLSID(clsid, &CLSID_A3d_); }

BOOL rl_a3d1_query(rl_dsound *ds, REFIID iid, void **out)
{
    if (!ds->a3d1.vtbl || (!IsEqualIID(iid, &IID_A3d_) && !IsEqualIID(iid, &IID_A3d2_))) return FALSE;
    *out = &ds->a3d1.vtbl;
    return TRUE;
}

HRESULT rl_a3d1_create(REFIID iid, void **out)
{
    char gb[64];
    IDirectSound8 *u;
    if (!out) return E_POINTER;
    *out = NULL;
    HRESULT hr = rl_dsound_create(&IID_IUnknown, (void **)&u, FALSE);
    if (FAILED(hr)) return hr;
    rl_dsound *ds = impl_from(u, rl_dsound, IDirectSound8_iface);
    ds->a3d1.vtbl = one_vtbl;
    ds->a3d1.mode[0] = ds->a3d1.mode[1] = 2; ds->a3d1.mode[2] = 1;
    hr = IDirectSound8_QueryInterface(u, iid, out);
    IDirectSound8_Release(u);
    LOG_INFO("A3D: made for %s: %s", rl_guid_str(iid, gb), SUCCEEDED(hr) ? "A3D 1.x" : "refused");
    return hr;
}

/* The a3d.dll in a game's folder looks for Aureal's driver, finds none and gives DirectSound, so the game never gets to
 * COM's: its A3dCreate is made to jump to reAL's (dllmain.c), now if it is there already, or as it is loaded */
static BYTE *exported(BYTE *m, const char *name)       /* (by hand: within the loader's callback its own functions are not to be called) */
{
    const IMAGE_NT_HEADERS32 *nt = (const IMAGE_NT_HEADERS32 *)(m + ((const IMAGE_DOS_HEADER *)m)->e_lfanew);
    const IMAGE_DATA_DIRECTORY *d = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (!d->VirtualAddress || !d->Size) return NULL;
    const IMAGE_EXPORT_DIRECTORY *e = (const IMAGE_EXPORT_DIRECTORY *)(m + d->VirtualAddress);
    const DWORD *names = (const DWORD *)(m + e->AddressOfNames), *at = (const DWORD *)(m + e->AddressOfFunctions);
    const WORD *ord = (const WORD *)(m + e->AddressOfNameOrdinals);
    for (DWORD k = 0; k < e->NumberOfNames; k++)
        if (!strcmp((const char *)m + names[k], name)) {
            const DWORD a = ord[k] < e->NumberOfFunctions ? at[ord[k]] : 0;
            return a && a - d->VirtualAddress >= d->Size ? m + a : NULL;    /* (within the table: another DLL's name, not code) */
        }
    return NULL;
}
static void take(HMODULE m)
{
    BYTE *f = m == g_self || exported((BYTE *)m, "reAL_winmm_bind") ? NULL : exported((BYTE *)m, "_A3dCreate@12");     /* (not reAL's dsound.dll under that name) */
    DWORD old;
    if (!f || !VirtualProtect(f, 5, PAGE_EXECUTE_READWRITE, &old)) return;
    const DWORD dist = (DWORD)((BYTE *)A3dCreate - (f + 5));
    f[0] = 0xE9;
    memcpy(f + 1, &dist, 4);
    VirtualProtect(f, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), f, 5);
}
typedef struct { USHORT len, max; WCHAR *s; } nt_string;
typedef struct { ULONG flags; const nt_string *path, *name; void *base; ULONG size; } nt_loaded;
static void CALLBACK loaded(ULONG why, const nt_loaded *d, void *x)
{
    static const WCHAR want[] = L"a3d.dll";
    (void)x;
    if (why != 1 || !d->name || d->name->len != 14) return;
    for (int k = 0; k < 7; k++) if (d->name->s[k] != want[k] && (d->name->s[k] | 0x20) != want[k]) return;
    take((HMODULE)d->base);
}
void rl_a3d1_watch(void)
{
    static LONG done;
    void *cookie;
    if (!g_cfg.a3d || InterlockedExchange(&done, 1)) return;
    HMODULE m = GetModuleHandleA("a3d.dll");
    if (m) take(m);
    LONG (NTAPI *notify)(ULONG, void (CALLBACK *)(ULONG, const nt_loaded *, void *), void *, void **) =
        (void *)GetProcAddress(GetModuleHandleA("ntdll.dll"), "LdrRegisterDllNotification");
    if (!notify || notify(0, loaded, NULL, &cookie)) LOG_INFO("A3D: an a3d.dll loaded later will not be taken over");
}
