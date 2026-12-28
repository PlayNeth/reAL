/* A3D 2.0, the same calls to reAL's (src/a3d.c) or to an a3dapi.dll of Aureal's (not in this repository), one line
 * each: run both, compare.
 *
 *   a3dtest.exe [a3dapi.dll] [nocoop] > out.txt    without a name, through COM and the dsound.dll next to it (a3d=on);
 *                                              nocoop leaves SetCooperativeLevel out after Init
 *   a3dtest.exe galaxy                         whether A3D is there from the start, with winmm.dll next to it or not
 *   a3dtest.exe stress [rounds]                sources released on other threads while A3D runs and closes
 *   a3dtest.exe [a3dapi.dll] occlude [nocoop]  lists, and walls between a sound and the listener
 *   a3dtest.exe reflect                        walls that send a sound back (reAL's only: they are read in reAL.log, log=3)
 *   a3dtest.exe echo                           a click in a room, over and over: what an echo sounds like, to be recorded
 *   a3dtest.exe beside                         the game's own DirectSound, and a second A3D object, next to A3D (reAL's only)
 *   a3dtest.exe play [seconds]                 a sound around the listener, as Unreal's Galaxy sets its own up
 *
 * What is not a return value or a getter is read through GetAudibility, a quarter of each ear's gain and half the
 * high frequencies' (1 - damping): the distance, the gains and the Eq all show there. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <mmreg.h>
#include <dsound.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

DEFINE_GUID(C_A3dApi, 0x92fa2c24, 0x253c, 0x11d2, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);
DEFINE_GUID(I_A3d, 0xd8f1eee1, 0xf634, 0x11cf, 0x87, 0x00, 0x00, 0xa0, 0x24, 0x5d, 0x91, 0x8b);
DEFINE_GUID(I_A3d3, 0xc398e560, 0xd90b, 0x11d1, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);
DEFINE_GUID(I_A3d4, 0xe4c40280, 0xccba, 0x11d2, 0x9d, 0xcf, 0x00, 0x50, 0x04, 0x11, 0x58, 0x2f);
DEFINE_GUID(I_Geom, 0xc398e561, 0xd90b, 0x11d1, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);
DEFINE_GUID(I_Listener, 0xc398e563, 0xd90b, 0x11d1, 0x90, 0xfb, 0x00, 0x60, 0x08, 0xa1, 0xf4, 0x41);

/* the methods, by their place in the interface */
enum { ROOT_QueryInterface, ROOT_AddRef, ROOT_Release, ROOT_SetOutputMode, ROOT_GetOutputMode,
       ROOT_SetResourceManagerMode, ROOT_GetResourceManagerMode, ROOT_SetHFAbsorbFactor, ROOT_GetHFAbsorbFactor,
       ROOT_RegisterVersion, ROOT_GetSoftwareCaps, ROOT_GetHardwareCaps, ROOT_Clear, ROOT_Flush, ROOT_Compat,
       ROOT_Init, ROOT_IsFeatureAvailable, ROOT_NewSource, ROOT_DuplicateSource, ROOT_SetCooperativeLevel,
       ROOT_GetCooperativeLevel, ROOT_SetMaxReflectionDelayTime, ROOT_GetMaxReflectionDelayTime,
       ROOT_SetCoordinateSystem, ROOT_GetCoordinateSystem, ROOT_SetOutputGain, ROOT_GetOutputGain,
       ROOT_SetNumFallbackSources, ROOT_GetNumFallbackSources, ROOT_SetRMPriorityBias, ROOT_GetRMPriorityBias,
       ROOT_DisableViewer, ROOT_SetUnitsPerMeter, ROOT_GetUnitsPerMeter, ROOT_SetDopplerScale, ROOT_GetDopplerScale,
       ROOT_SetDistanceModelScale, ROOT_GetDistanceModelScale, ROOT_SetEq, ROOT_GetEq, ROOT_Shutdown,
       ROOT_RegisterApp };
enum { SRC_QueryInterface, SRC_AddRef, SRC_Release, SRC_LoadWaveFile, SRC_LoadWaveData, SRC_AllocateWaveData,
       SRC_FreeWaveData, SRC_SetWaveFormat, SRC_GetWaveFormat, SRC_GetWaveSize, SRC_GetType, SRC_Lock, SRC_Unlock,
       SRC_Play, SRC_Stop, SRC_Rewind, SRC_SetWaveTime, SRC_GetWaveTime, SRC_SetWavePosition, SRC_GetWavePosition,
       SRC_SetPosition3f, SRC_GetPosition3f, SRC_SetPosition3fv, SRC_GetPosition3fv, SRC_SetOrientationAngles3f,
       SRC_GetOrientationAngles3f, SRC_SetOrientationAngles3fv, SRC_GetOrientationAngles3fv, SRC_SetOrientation6f,
       SRC_GetOrientation6f, SRC_SetOrientation6fv, SRC_GetOrientation6fv, SRC_SetVelocity3f, SRC_GetVelocity3f,
       SRC_SetVelocity3fv, SRC_GetVelocity3fv, SRC_SetCone, SRC_GetCone, SRC_SetMinMaxDistance,
       SRC_GetMinMaxDistance, SRC_SetGain, SRC_GetGain, SRC_SetPitch, SRC_GetPitch, SRC_SetDopplerScale,
       SRC_GetDopplerScale, SRC_SetDistanceModelScale, SRC_GetDistanceModelScale, SRC_SetEq, SRC_GetEq,
       SRC_SetPriority, SRC_GetPriority, SRC_SetRenderMode, SRC_GetRenderMode, SRC_GetAudibility,
       SRC_GetOcclusionFactor, SRC_GetStatus, SRC_SetPanValues, SRC_GetPanValues, SRC_SetWaveEvent,
       SRC_ClearWaveEvents, SRC_SetTransformMode, SRC_GetTransformMode, SRC_SetReflectionDelayScale,
       SRC_GetReflectionDelayScale, SRC_SetReflectionGainScale, SRC_GetReflectionGainScale };
enum { LST_QueryInterface, LST_AddRef, LST_Release, LST_SetPosition3f, LST_GetPosition3f, LST_SetPosition3fv,
       LST_GetPosition3fv, LST_SetOrientationAngles3f, LST_GetOrientationAngles3f, LST_SetOrientationAngles3fv,
       LST_GetOrientationAngles3fv, LST_SetOrientation6f, LST_GetOrientation6f, LST_SetOrientation6fv,
       LST_GetOrientation6fv, LST_SetVelocity3f, LST_GetVelocity3f, LST_SetVelocity3fv, LST_GetVelocity3fv };
enum { GEOM_QueryInterface, GEOM_AddRef, GEOM_Release, GEOM_Enable, GEOM_Disable, GEOM_IsEnabled,
       GEOM_SetOcclusionMode, GEOM_GetOcclusionMode, GEOM_SetReflectionMode, GEOM_GetReflectionMode,
       GEOM_SetReflectionGainScale, GEOM_GetReflectionGainScale, GEOM_SetReflectionDelayScale,
       GEOM_GetReflectionDelayScale, GEOM_PushMatrix, GEOM_PopMatrix, GEOM_LoadIdentity, GEOM_LoadMatrix,
       GEOM_GetMatrix, GEOM_MultMatrix, GEOM_Translate3f, GEOM_Translate3fv, GEOM_Rotate3f, GEOM_Rotate3fv,
       GEOM_Scale3f, GEOM_Scale3fv, GEOM_Begin, GEOM_End, GEOM_Vertex3f, GEOM_Vertex3fv, GEOM_Normal3f,
       GEOM_Normal3fv, GEOM_Tag, GEOM_SetOpeningFactorf, GEOM_SetOpeningFactorfv, GEOM_NewMaterial,
       GEOM_BindMaterial, GEOM_NewList, GEOM_BindListener, GEOM_BindSource, GEOM_NewEnvironment,
       GEOM_BindEnvironment, GEOM_SetRenderMode, GEOM_GetRenderMode, GEOM_SetPolygonBloatFactor,
       GEOM_GetPolygonBloatFactor, GEOM_SetReflectionUpdateInterval, GEOM_GetReflectionUpdateInterval,
       GEOM_SetOcclusionUpdateInterval, GEOM_GetOcclusionUpdateInterval };
enum { MAT_QueryInterface, MAT_AddRef, MAT_Release, MAT_Load, MAT_Save, MAT_UnSerialize, MAT_Serialize,
       MAT_Duplicate, MAT_SetNameID, MAT_GetNameID, MAT_SelectPreset, MAT_GetClosestPreset, MAT_SetReflectance,
       MAT_GetReflectance, MAT_SetTransmittance, MAT_GetTransmittance };

enum { LIST_Begin = 3, LIST_End, LIST_Call, LIST_EnableBoundingVol };

/* every argument of A3D's is four bytes */
typedef union { DWORD d; float f; void *p; } arg;
#define F(x) ((arg){ .f = (x) })
#define D(x) ((arg){ .d = (DWORD)(x) })
#define P(x) ((arg){ .p = (void *)(x) })
static DWORD call_raw(void *o, int m, int n, const arg *a)
{
    void *f = (*(void ***)o)[m];
#define A(k) a[k].d
    switch (n) {
    case 0: return ((DWORD (WINAPI *)(void *))f)(o);
    case 1: return ((DWORD (WINAPI *)(void *, DWORD))f)(o, A(0));
    case 2: return ((DWORD (WINAPI *)(void *, DWORD, DWORD))f)(o, A(0), A(1));
    case 3: return ((DWORD (WINAPI *)(void *, DWORD, DWORD, DWORD))f)(o, A(0), A(1), A(2));
    case 4: return ((DWORD (WINAPI *)(void *, DWORD, DWORD, DWORD, DWORD))f)(o, A(0), A(1), A(2), A(3));
    case 5: return ((DWORD (WINAPI *)(void *, DWORD, DWORD, DWORD, DWORD, DWORD))f)(o, A(0), A(1), A(2), A(3), A(4));
    case 6: return ((DWORD (WINAPI *)(void *, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD))f)(o, A(0), A(1), A(2), A(3), A(4), A(5));
    default: return ((DWORD (WINAPI *)(void *, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD))f)(o, A(0), A(1), A(2), A(3), A(4), A(5), A(6));
    }
}
/* a fault inside is an answer as well (Aureal's reads a NULL of its own in GetOutputMode before Init) */
static void *s_jb[5];
static volatile int s_in;
static DWORD s_main;
static DWORD WINAPI watchdog(void *ms)
{
    Sleep((DWORD)(ULONG_PTR)ms);
    printf("\nhung: stopped after %lu s\n", (DWORD)(ULONG_PTR)ms / 1000);
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 3);
    return 0;
}
static LONG WINAPI fault(EXCEPTION_POINTERS *e)
{
    const DWORD c = e->ExceptionRecord->ExceptionCode;
    if (!s_in || GetCurrentThreadId() != s_main || (c != EXCEPTION_ACCESS_VIOLATION && c != EXCEPTION_ILLEGAL_INSTRUCTION &&
        c != EXCEPTION_PRIV_INSTRUCTION && c != EXCEPTION_INT_DIVIDE_BY_ZERO)) return EXCEPTION_CONTINUE_SEARCH;
    s_in = 0;
    __builtin_longjmp(s_jb, 1);
}
static __attribute__((noinline)) DWORD calln(void *o, int m, int n, const arg *a)
{
    if (__builtin_setjmp(s_jb)) return 0xc0000005;
    s_in = 1;
    const DWORD r = call_raw(o, m, n, a);
    s_in = 0;
    return r;
}
#define CALL(o, m, ...) calln(o, m, sizeof((arg[]){ D(0), ##__VA_ARGS__ }) / sizeof(arg) - 1, (arg[]){ D(0), ##__VA_ARGS__ } + 1)
#define T(o, m, ...) do { printf("%s: ", #m " " #__VA_ARGS__); fflush(stdout); printf("%08lx\n", CALL(o, m, ##__VA_ARGS__)); fflush(stdout); } while (0)

static void floats(void *o, int m, const char *name, int n)
{
    float v[6] = { -9, -9, -9, -9, -9, -9 };
    arg a[6];
    for (int k = 0; k < n; k++) a[k].p = &v[k];
    printf("  %s: %08lx", name, calln(o, m, n, a));
    for (int k = 0; k < n; k++) printf(" %.4f", v[k] + 0.0f);
    printf("\n"); fflush(stdout);
}
#define FL(o, m, n) floats(o, m, #m, n)
static void dw(void *o, int m, const char *name)
{
    DWORD v = 0xdead;
    HRESULT hr = CALL(o, m, P(&v));
    printf("  %s: %08lx %lx\n", name, hr, v); fflush(stdout);
}
#define DW(o, m) dw(o, m, #m)

static void *g_root, *g_lst, *g_geom;
static HWND g_w;
static BOOL g_nocoop;
static const char *g_dll;
/* the window, on a thread of its own that answers its messages, as a game's does (Aureal's 3.02 did not come back
 * from SetCooperativeLevel on Windows 11 with one that did not) */
static DWORD WINAPI window(void *ready)
{
    MSG m;
    g_w = CreateWindowA("STATIC", "a3dtest", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    if (!g_w) printf("no window (%lu)\n", GetLastError());
    SetEvent(ready);
    while (GetMessageA(&m, NULL, 0, 0) > 0) DispatchMessageA(&m);
    return 0;
}
static WAVEFORMATEX g_f = { WAVE_FORMAT_PCM, 1, 22050, 44100, 2, 16, 0 };

static HRESULT open_a3d(const char *dll, REFIID iid, void **out)
{
    if (!dll) return CoCreateInstance(&C_A3dApi, NULL, CLSCTX_INPROC_SERVER, iid, out);
    HMODULE h = LoadLibraryA(dll);
    HRESULT (WINAPI *get)(REFCLSID, REFIID, void **) = h ? (void *)GetProcAddress(h, "DllGetClassObject") : NULL;
    IClassFactory *cf = NULL;
    if (!get) { printf("no %s (%lu)\n", dll, GetLastError()); return E_FAIL; }
    HRESULT hr = get(&C_A3dApi, &IID_IClassFactory, (void **)&cf);
    if (FAILED(hr)) return hr;
    hr = IClassFactory_CreateInstance(cf, NULL, iid, out);
    IClassFactory_Release(cf);
    return hr;
}

static void *source(int loud, int secs)
{
    void *s = NULL, *p = NULL;
    DWORD n = 0;
    if (FAILED((HRESULT)CALL(g_root, ROOT_NewSource, D(0), P(&s)))) return NULL;
    CALL(s, SRC_SetWaveFormat, P(&g_f));
    CALL(s, SRC_AllocateWaveData, D(44100 * secs));
    if (SUCCEEDED((HRESULT)CALL(s, SRC_Lock, D(0), D(0), P(&p), P(&n), P(NULL), P(NULL), D(2))) && p) {
        for (DWORD k = 0; k < n / 2; k++)
            ((short *)p)[k] = (short)(loud * (sin(k * 6.2831853 * 440 / 22050) + 0.5 * sin(k * 6.2831853 * 5000 / 22050)));
        CALL(s, SRC_Unlock, P(p), D(n), P(NULL), D(0));
    }
    return s;
}
static float audible(void *s)
{
    float v = -1;
    CALL(g_root, ROOT_Flush);
    CALL(s, SRC_GetAudibility, P(&v));
    return v;
}

static void compare(void)
{
    void *s = NULL, *u = NULL, *m = NULL;
    DWORD a = 9, b = 9, c = 9;

    printf("-- before Init\n");
    T(g_root, ROOT_NewSource, D(0), P(&s));
    T(g_root, ROOT_SetCooperativeLevel, P(g_w), D(1));
    T(g_root, ROOT_GetOutputMode, P(&a), P(&b), P(&c));
    T(g_root, ROOT_IsFeatureAvailable, D(2));
    printf("-- Init\n");
    T(g_root, ROOT_Init, P(NULL), D(0xc2), D(0));
    T(g_root, ROOT_SetCooperativeLevel, P(NULL), D(1));
    T(g_root, ROOT_SetCooperativeLevel, P(g_w), D(7));
    if (!g_nocoop) T(g_root, ROOT_SetCooperativeLevel, P(g_w), D(1));
    DW(g_root, ROOT_GetCooperativeLevel);
    T(g_root, ROOT_GetOutputMode, P(NULL), P(&b), P(&c));
    DW(g_root, ROOT_GetCoordinateSystem);
    T(g_root, ROOT_SetCoordinateSystem, D(2));
    T(g_root, ROOT_SetCoordinateSystem, D(1));
    T(g_root, ROOT_SetCoordinateSystem, D(0));
    DW(g_root, ROOT_GetCoordinateSystem);
    printf("  reflections %ld, occlusions %ld, reverb %ld\n", CALL(g_root, ROOT_IsFeatureAvailable, D(2)),
           CALL(g_root, ROOT_IsFeatureAvailable, D(0x40)), CALL(g_root, ROOT_IsFeatureAvailable, D(0x100)));
    FL(g_root, ROOT_GetMaxReflectionDelayTime, 1);
    FL(g_root, ROOT_GetOutputGain, 1);
    FL(g_root, ROOT_GetUnitsPerMeter, 1);
    FL(g_root, ROOT_GetDopplerScale, 1);
    FL(g_root, ROOT_GetDistanceModelScale, 1);
    FL(g_root, ROOT_GetEq, 1);
    T(g_root, ROOT_SetMaxReflectionDelayTime, F(-1));
    T(g_root, ROOT_SetMaxReflectionDelayTime, F(7));
    T(g_root, ROOT_SetOutputGain, F(1.5f));
    T(g_root, ROOT_SetEq, F(1.5f));
    T(g_root, ROOT_SetUnitsPerMeter, F(0));
    T(g_root, ROOT_SetDopplerScale, F(-1));
    T(g_root, ROOT_SetDistanceModelScale, F(-1));

    for (int k = 0; k < 2; k++) {
        DWORD c[16] = { k ? 36 : 40 };
        printf("  %s caps %08lx:", k ? "hardware" : "software", CALL(g_root, k ? ROOT_GetHardwareCaps : ROOT_GetSoftwareCaps, P(c)));
        for (int j = 0; j < (k ? 9 : 10); j++) printf(" %lx", c[j]);
        printf("\n");
    }

    printf("-- interfaces\n");
    static const struct { const GUID *g; const char *n; } q[] = { { &I_A3d4, "IA3d4" }, { &I_Listener, "IA3dListener" }, { &I_Geom, "IA3dGeom" },
        { &IID_IUnknown, "IUnknown" }, { &IID_IDispatch, "IDispatch" } };
    for (int k = 0; k < 5; k++) {
        HRESULT hr = CALL(g_root, 0, P(q[k].g), P(&u));
        printf("  %s %08lx\n", q[k].n, hr);
        if (SUCCEEDED(hr)) CALL(u, 2);
    }
    CALL(g_root, 0, P(&I_Listener), P(&g_lst));
    CALL(g_root, 0, P(&I_Geom), P(&g_geom));

    printf("-- listener\n");
    FL(g_lst, LST_GetPosition3f, 3);
    FL(g_lst, LST_GetVelocity3f, 3);
    FL(g_lst, LST_GetOrientation6f, 6);
    FL(g_lst, LST_GetOrientationAngles3f, 3);
    static const float ang[][3] = { { 30, 0, 0 }, { 0, 30, 0 }, { 0, 0, 30 }, { 20, 40, 60 }, { -100, 15, 5 } };
    for (int k = 0; k < 5; k++) {
        T(g_lst, LST_SetOrientationAngles3f, F(ang[k][0]), F(ang[k][1]), F(ang[k][2]));
        FL(g_lst, LST_GetOrientation6f, 6);
    }
    T(g_lst, LST_SetOrientation6f, F(0), F(0), F(1), F(0), F(1), F(0));
    FL(g_lst, LST_GetOrientation6f, 6);

    printf("-- a source\n");
    T(g_root, ROOT_NewSource, D(99), P(&s));
    T(g_root, ROOT_NewSource, D(0), P(NULL));
    T(g_root, ROOT_NewSource, D(0), P(&s));
    DW(s, SRC_GetType); DW(s, SRC_GetRenderMode); DW(s, SRC_GetTransformMode); DW(s, SRC_GetStatus);
    FL(s, SRC_GetGain, 1); FL(s, SRC_GetPitch, 1); FL(s, SRC_GetDopplerScale, 1); FL(s, SRC_GetDistanceModelScale, 1);
    FL(s, SRC_GetEq, 1); FL(s, SRC_GetPriority, 1); FL(s, SRC_GetReflectionDelayScale, 1); FL(s, SRC_GetReflectionGainScale, 1);
    FL(s, SRC_GetPosition3f, 3); FL(s, SRC_GetVelocity3f, 3); FL(s, SRC_GetOrientation6f, 6); FL(s, SRC_GetCone, 3);
    float mn = -1, mx = -1;
    printf("  min max: %08lx", CALL(s, SRC_GetMinMaxDistance, P(&mn), P(&mx), P(&a)));
    printf(" %.4f %.4f %lx\n", mn, mx, a);
    T(s, SRC_Play, D(0)); T(s, SRC_Stop); T(s, SRC_Rewind); T(s, SRC_FreeWaveData);
    void *p = NULL; DWORD n = 0;
    T(s, SRC_Lock, D(0), D(4), P(&p), P(&n), P(NULL), P(NULL), D(0));
    T(s, SRC_AllocateWaveData, D(1000));
    T(s, SRC_SetWaveFormat, P(NULL)); T(s, SRC_SetWaveFormat, P(&g_f));
    T(s, SRC_AllocateWaveData, D(0)); T(s, SRC_AllocateWaveData, D(88200));
    T(s, SRC_SetWaveFormat, P(&g_f));
    printf("  size %lx\n", CALL(s, SRC_GetWaveSize));
    T(s, SRC_Lock, D(0), D(99999), P(&p), P(&n), P(NULL), P(NULL), D(0));
    T(s, SRC_Lock, D(0), D(0), P(&p), P(&n), P(NULL), P(NULL), D(2));
    printf("  locked %lu\n", n);
    if (p) memset(p, 0, n);
    T(s, SRC_Unlock, P(p), D(n), P(NULL), D(0));
    T(s, SRC_SetGain, F(1.1f)); T(s, SRC_SetGain, F(-1)); T(s, SRC_SetPitch, F(0.2f)); T(s, SRC_SetPitch, F(4.1f)); T(s, SRC_SetPitch, F(0.25f));
    T(s, SRC_SetPitch, F(1)); T(s, SRC_SetEq, F(2)); T(s, SRC_SetDopplerScale, F(-1)); T(s, SRC_SetDistanceModelScale, F(-1));
    T(s, SRC_SetCone, F(90), F(45), F(0)); T(s, SRC_SetCone, F(0), F(270), F(0)); T(s, SRC_SetTransformMode, D(2)); T(s, SRC_SetPriority, F(2));
    T(s, SRC_SetMinMaxDistance, F(5), F(2), D(0));
    T(s, SRC_Play, D(5)); T(s, SRC_Play, D(1));
    DW(s, SRC_GetStatus);
    T(g_root, ROOT_Flush);
    DW(s, SRC_GetStatus);
    T(s, SRC_Stop);
    DW(s, SRC_GetStatus);
    T(s, SRC_Play, D(0)); T(g_root, ROOT_Flush);
    DW(s, SRC_GetStatus);
    T(s, SRC_SetWavePosition, D(1000)); T(s, SRC_SetWavePosition, D(99999));
    void *d = NULL;
    T(g_root, ROOT_DuplicateSource, P(s), P(NULL)); T(g_root, ROOT_DuplicateSource, P(s), P(&d));
    if (d) { DW(d, SRC_GetStatus); printf("  duplicate freed %ld\n", CALL(d, 2)); }
    T(s, SRC_FreeWaveData); T(s, SRC_Play, D(0));
    printf("  freed %ld\n", CALL(s, 2));

    printf("-- distance, Eq and gain\n");
    s = source(3000, 1);
    CALL(s, SRC_Play, D(1));
    static const float dist[] = { 0.02f, 0.5f, 1, 1.5f, 2, 5, 10, 50, 100, 1000, 6000 };
    static const struct { float mn, mx, sc, api; DWORD mode; } dm[] = { { 1, 5000, 1, 1, 0 }, { 2, 5000, 7, 1, 0 }, { 2, 50, 1, 1, 0 }, { 2, 50, 1, 1, 1 },
        { 4, 1000, 0.5f, 3, 0 }, { 1, 100, 0, 1, 1 } };
    for (int k = 0; k < 6; k++) for (int j = 0; j < 11; j++) {
        CALL(g_root, ROOT_SetDistanceModelScale, F(dm[k].api));
        CALL(s, SRC_SetDistanceModelScale, F(dm[k].sc));
        CALL(s, SRC_SetMinMaxDistance, F(dm[k].mn), F(dm[k].mx), D(dm[k].mode));
        CALL(s, SRC_SetPosition3f, F(0), F(0), F(dist[j]));
        CALL(s, SRC_SetGain, F(1));
        const float all = audible(s);
        CALL(s, SRC_SetGain, F(0));
        const float hf = audible(s);
        printf("  model %d at %g: gain %.4f, high %.4f\n", k, dist[j], 2 * (all - hf), 2 * hf);
    }
    CALL(g_root, ROOT_SetDistanceModelScale, F(1));
    CALL(s, SRC_SetDistanceModelScale, F(1));
    CALL(s, SRC_SetMinMaxDistance, F(1), F(5000), D(0));
    CALL(s, SRC_SetPosition3f, F(0), F(0), F(1));
    for (int k = 0; k <= 10; k++) {
        CALL(s, SRC_SetEq, F(k / 10.0f));
        printf("  Eq %.1f: %.4f", k / 10.0f, 2 * audible(s));
        CALL(g_root, ROOT_SetEq, F(0.5f));
        printf(", the root's 0.5: %.4f\n", 2 * audible(s));
        CALL(g_root, ROOT_SetEq, F(1));
    }
    CALL(s, SRC_SetGain, F(0.5f)); CALL(g_root, ROOT_SetOutputGain, F(0.5f));
    printf("  gain 0.5, output 0.5: %.4f\n", 2 * audible(s) - 1);
    CALL(g_root, ROOT_SetOutputGain, F(1)); CALL(s, SRC_SetGain, F(1));
    CALL(s, SRC_SetCone, F(40), F(120), F(0.25f));
    for (int k = 0; k <= 180; k += 15) {
        CALL(s, SRC_SetOrientation6f, F(sinf(k * 0.0174533f)), F(0), F(-cosf(k * 0.0174533f)), F(0), F(1), F(0));
        printf("  cone, %d degrees off: %.4f\n", k, 2 * audible(s) - 1);
    }
    CALL(s, SRC_SetCone, F(0), F(0), F(1));

    printf("-- matrices\n");
    float mt[16] = { 0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, 0, 10, 0, 0, 1 }, back[16];
    T(g_geom, GEOM_LoadMatrix, P(mt)); T(g_geom, GEOM_BindListener);
    printf("  listener moved 10: %.4f\n", 2 * audible(s));
    T(g_geom, GEOM_BindSource, P(s));
    printf("  the source too: %.4f\n", 2 * audible(s));
    T(g_geom, GEOM_LoadIdentity); T(g_geom, GEOM_BindListener);
    CALL(s, SRC_SetTransformMode, D(1));
    printf("  head-relative: %.4f\n", 2 * audible(s));
    CALL(s, SRC_SetTransformMode, D(0));
    T(g_geom, GEOM_BindSource, P(s)); T(g_geom, GEOM_BindSource, P(NULL));
#define MATRIX(what) do { CALL(g_geom, GEOM_GetMatrix, P(back)); printf("  %s:", what); \
        for (int k = 0; k < 16; k++) printf(" %.4f", back[k] + 0.0001f); printf("\n"); } while (0)
    T(g_geom, GEOM_Translate3f, F(1), F(2), F(3)); MATRIX("moved");
    T(g_geom, GEOM_Rotate3f, F(30), F(0), F(1), F(0)); MATRIX("turned");
    T(g_geom, GEOM_Scale3f, F(2), F(3), F(4)); MATRIX("scaled");
    CALL(g_geom, GEOM_PushMatrix);
    T(g_geom, GEOM_MultMatrix, P(mt)); MATRIX("multiplied");
    CALL(g_geom, GEOM_PopMatrix); MATRIX("popped");
    CALL(g_geom, GEOM_LoadIdentity);

    printf("-- geometry\n");
    DW(g_geom, GEOM_GetOcclusionMode); DW(g_geom, GEOM_GetReflectionMode); DW(g_geom, GEOM_GetRenderMode);
    DW(g_geom, GEOM_GetReflectionUpdateInterval); DW(g_geom, GEOM_GetOcclusionUpdateInterval);
    FL(g_geom, GEOM_GetReflectionGainScale, 1); FL(g_geom, GEOM_GetReflectionDelayScale, 1); FL(g_geom, GEOM_GetPolygonBloatFactor, 1);
    printf("  on: %ld %ld\n", CALL(g_geom, GEOM_IsEnabled, D(2)), CALL(g_geom, GEOM_IsEnabled, D(0x40)));
    T(g_geom, GEOM_Enable, D(0x40)); T(g_geom, GEOM_Enable, D(2)); T(g_geom, GEOM_Enable, D(0x100));
    printf("  on: %ld %ld\n", CALL(g_geom, GEOM_IsEnabled, D(2)) != 0, CALL(g_geom, GEOM_IsEnabled, D(0x40)) != 0);
    T(g_geom, GEOM_SetReflectionGainScale, F(-1)); T(g_geom, GEOM_SetReflectionDelayScale, F(8.5f)); T(g_geom, GEOM_SetPolygonBloatFactor, F(-1));
    T(g_geom, GEOM_Vertex3f, F(0), F(0), F(0)); T(g_geom, GEOM_End); T(g_geom, GEOM_Begin, D(9));
    T(g_geom, GEOM_NewMaterial, P(&m));
    if (m) {
        FL(m, MAT_GetReflectance, 2); FL(m, MAT_GetTransmittance, 2);
        T(m, MAT_SetTransmittance, F(0.2f), F(0.75f)); T(m, MAT_SetReflectance, F(2), F(0)); T(m, MAT_SetReflectance, F(0.85f), F(0.85f));
        FL(m, MAT_GetTransmittance, 2);
        T(g_geom, GEOM_BindMaterial, P(m));
        printf("  material %ld\n", CALL(m, 2));
    }
    CALL(g_root, ROOT_Clear);
    T(g_geom, GEOM_Begin, D(4));
    for (int k = 0; k < 4; k++) CALL(g_geom, GEOM_Vertex3f, F(k & 1 ? 5 : -5), F(k & 2 ? 5 : -5), F(20));
    T(g_geom, GEOM_End);
    T(g_root, ROOT_Flush);
    CALL(s, 2);
}

/* lists of polygons, and what gets through them */
static void square(float z, float half, DWORD mode)     /* across the way at z; mode 3: as a fan of two triangles */
{
    const float c[4][2] = { { -half, -half }, { half, -half }, { half, half }, { -half, half } };
    static const int fan[6] = { 0, 1, 2, 0, 2, 3 };
    CALL(g_geom, GEOM_Begin, D(mode));
    for (int k = 0; k < ((mode & 7) == 3 ? 6 : 4); k++) {
        const int j = (mode & 7) == 3 ? fan[k] : k;
        CALL(g_geom, GEOM_Vertex3f, F(c[j][0]), F(c[j][1]), F(z));
    }
    CALL(g_geom, GEOM_End);
}
static void *material(float lo, float hi)
{
    void *m = NULL;
    CALL(g_geom, GEOM_NewMaterial, P(&m));
    if (m) CALL(m, MAT_SetTransmittance, F(lo), F(hi));
    return m;
}
/* the gain and the high frequencies that get through, for a sound started now */
static void through(void *s, const char *what)
{
    float all, hf, f = -9;
    CALL(s, SRC_Stop); CALL(s, SRC_Play, D(1));
    Sleep(40);                                          /* (a walk every 33 ms at most) */
    CALL(s, SRC_SetGain, F(1)); CALL(g_root, ROOT_Flush); CALL(s, SRC_GetAudibility, P(&all));
    CALL(s, SRC_SetGain, F(0)); CALL(g_root, ROOT_Flush); CALL(s, SRC_GetAudibility, P(&hf));
    CALL(s, SRC_GetOcclusionFactor, P(&f));
    CALL(s, SRC_SetGain, F(1));
    printf("  %s: gain %.4f, high %.4f, factor %.4f\n", what, 2 * (all - hf), 2 * hf, f);
    fflush(stdout);
}
/* g_root's listener and geometry, looking along z (left-handed) or against it */
static BOOL walls_on(DWORD left)
{
    CALL(g_root, ROOT_Init, P(NULL), D(0xc2), D(0));
    if (!g_nocoop) CALL(g_root, ROOT_SetCooperativeLevel, P(g_w), D(1));
    CALL(g_root, ROOT_SetCoordinateSystem, D(left));
    CALL(g_root, 0, P(&I_Listener), P(&g_lst));
    CALL(g_root, 0, P(&I_Geom), P(&g_geom));
    if (!g_geom || !g_lst) { printf("no geometry\n"); return FALSE; }
    CALL(g_geom, GEOM_Enable, D(0x40));
    CALL(g_lst, LST_SetOrientation6f, F(0), F(0), F(left ? 1 : -1), F(0), F(1), F(0));
    return TRUE;
}
static void at(void *s, float x, float y, float z) { CALL(s, SRC_SetPosition3f, F(x), F(y), F(z)); }
static void occlude(void)
{
    void *l[3] = { NULL, NULL, NULL }, *wall, *glass;
    if (!walls_on(1)) return;
    wall = material(0.2f, 0.75f); glass = material(0.6f, 0.9f);

    printf("-- lists\n");
    T(g_geom, GEOM_NewList, P(&l[0]));
    if (!l[0]) return;
    T(l[0], LIST_End); T(l[0], LIST_Call); T(l[0], LIST_EnableBoundingVol); T(l[0], LIST_Begin); T(l[0], LIST_EnableBoundingVol);
    T(g_geom, GEOM_BindMaterial, P(wall));
    T(g_root, ROOT_Clear); T(g_root, ROOT_Flush); T(l[0], LIST_Call);
    square(5, 4, 3);
    CALL(g_geom, GEOM_Begin, D(2)); CALL(g_geom, GEOM_Vertex3f, F(0), F(0), F(0)); CALL(g_geom, GEOM_Vertex3f, F(1), F(0), F(0)); CALL(g_geom, GEOM_End);
    T(l[0], LIST_End); T(l[0], LIST_End); T(l[0], LIST_Begin);
    T(g_root, ROOT_Clear); T(l[0], LIST_Call); T(l[0], LIST_Call);
    CALL(g_geom, GEOM_NewList, P(&l[1])); CALL(g_geom, GEOM_NewList, P(&l[2]));
    if (!l[1] || !l[2]) return;
    T(l[1], LIST_Begin); T(l[1], LIST_End); T(l[1], LIST_Begin); T(l[1], LIST_Call);     /* (nothing in it) */
    printf("  freed %ld\n", CALL(l[1], 2)); l[1] = NULL;
    CALL(g_geom, GEOM_NewList, P(&l[1]));
    T(l[1], LIST_Begin); square(6, 4, 4); T(l[2], LIST_Begin); square(7, 4, 4); T(l[1], LIST_End); square(8, 4, 4); T(l[2], LIST_End);
    T(g_root, ROOT_Clear); T(l[1], LIST_Call); T(g_root, ROOT_Flush);
    printf("  let go while called %ld %ld\n", CALL(l[1], 2), CALL(l[2], 2));
    T(g_root, ROOT_Clear);

    void *s = source(3000, 1);
    if (!s) { CALL(l[0], 2); return; }
    printf("-- walls\n");
    CALL(s, SRC_SetPosition3f, F(0.3f), F(0.2f), F(10)); CALL(s, SRC_SetDistanceModelScale, F(0));
    through(s, "nothing");
    T(l[0], LIST_Call); through(s, "a list's wall");
    CALL(s, SRC_SetPosition3f, F(0.3f), F(0.2f), F(4)); through(s, "in front of it");
    CALL(s, SRC_SetPosition3f, F(20), F(0.2f), F(10)); through(s, "past its edge");
    CALL(s, SRC_SetPosition3f, F(0.3f), F(0.2f), F(-10)); through(s, "behind the listener");
    CALL(s, SRC_SetPosition3f, F(0), F(0), F(10)); through(s, "through the line the two triangles share");
    CALL(g_geom, GEOM_Disable, D(0x40)); through(s, "disabled"); CALL(g_geom, GEOM_Enable, D(0x40));
    CALL(s, SRC_SetRenderMode, D(4)); through(s, "off for the source"); CALL(s, SRC_SetRenderMode, D(12));
    CALL(s, SRC_SetRenderMode, D(13)); through(s, "mono"); CALL(s, SRC_SetRenderMode, D(12));
    /* relative to the head, which looks along x from (0 0 5): the wall is before it at x 5 after a quarter turn */
    CALL(s, SRC_SetTransformMode, D(1)); CALL(s, SRC_SetPosition3f, F(1), F(0.2f), F(10));
    through(s, "relative, wall ahead");
    CALL(g_lst, LST_SetOrientation6f, F(1), F(0), F(0), F(0), F(1), F(0)); through(s, "relative, wall to the left");
    CALL(s, SRC_SetPosition3f, F(-10), F(0.2f), F(1)); through(s, "relative, sound to the left as well");
    CALL(s, SRC_SetPosition3f, F(10), F(0.2f), F(1)); through(s, "relative, sound to the right");
    CALL(g_lst, LST_SetOrientation6f, F(0), F(0), F(1), F(0), F(1), F(0));
    CALL(s, SRC_SetTransformMode, D(0)); CALL(s, SRC_SetPosition3f, F(0.3f), F(0.2f), F(10));
    CALL(g_root, ROOT_Clear); square(5, 4, 4); through(s, "no material since Clear");
    CALL(g_root, ROOT_Clear); CALL(g_geom, GEOM_BindMaterial, P(glass)); square(4, 4, 4); CALL(g_geom, GEOM_BindMaterial, P(wall)); square(5, 4, 4);
    through(s, "glass, then a wall");
    CALL(g_root, ROOT_Clear); CALL(g_geom, GEOM_BindMaterial, P(wall)); square(5, 4, 4); CALL(g_geom, GEOM_BindMaterial, P(glass)); square(4, 4, 4);
    through(s, "a wall, then glass");
    CALL(g_root, ROOT_Clear); CALL(g_geom, GEOM_BindMaterial, P(wall)); CALL(g_geom, GEOM_SetRenderMode, D(2)); square(5, 4, 4); CALL(g_geom, GEOM_SetRenderMode, D(0x42));
    through(s, "a polygon only to reflect");
    CALL(g_geom, GEOM_LoadIdentity); CALL(g_geom, GEOM_Translate3f, F(20), F(0), F(0));
    CALL(g_root, ROOT_Clear); square(5, 4, 4); CALL(g_geom, GEOM_LoadIdentity); through(s, "moved aside by the matrix");
    static float door;
    for (int k = 0; k <= 4; k++) {
        char t[40];
        door = k / 4.0f;
        CALL(g_root, ROOT_Clear); CALL(g_geom, GEOM_SetOpeningFactorfv, P(&door)); square(5, 4, 4); square(5, 1, 0x80000004u);
        sprintf(t, "a door open by %.2f", door); through(s, t);
    }
    door = 0; through(s, "shut without a Clear");
    CALL(s, SRC_SetPosition3f, F(4), F(0.2f), F(10)); through(s, "beside the door");
    CALL(g_geom, GEOM_SetOpeningFactorf, F(1));
    CALL(s, SRC_SetPosition3f, F(0.3f), F(0.2f), F(10)); square(6, 4, 4); square(6, 1, 0x80000003u); door = 1; through(s, "two open doors");
    CALL(g_root, ROOT_Clear); CALL(g_geom, GEOM_BindMaterial, P(wall)); through(s, "cleared");

    /* a wall that comes: from all to a fifth in half a second */
    CALL(g_root, ROOT_Flush); square(5, 4, 4);
    const DWORD t0 = GetTickCount();
    float a = 1, half = 0, end = 0;
    for (;;) {
        Sleep(5);
        const float now = (GetTickCount() - t0) / 1000.0f;
        CALL(g_root, ROOT_Flush); CALL(s, SRC_GetAudibility, P(&a));
        if (now < 0.27f) half = a;
        end = a;
        if (now > 0.8f) break;
    }
    printf("  half way at a quarter of a second: %s, there after: %.4f\n", fabsf(half - 0.7375f) < 0.08f ? "yes" : "no", 2 * end);

    printf("-- order and time\n");
    at(s, 0.3f, 0.2f, 10);
    for (int k = 1; k < 3; k++) {                       /* l[1] glass, l[2] a wall behind it */
        CALL(g_geom, GEOM_NewList, P(&l[k])); CALL(l[k], LIST_Begin);
        CALL(g_geom, GEOM_BindMaterial, P(k == 1 ? glass : wall)); square(5 + k, 4, 4);
        CALL(l[k], LIST_End);
    }
    CALL(g_root, ROOT_Clear); CALL(l[1], LIST_Call); through(s, "a list of glass");
    CALL(g_root, ROOT_Clear); CALL(l[2], LIST_Call); CALL(l[1], LIST_Call); through(s, "a list of wall, then that one");
    CALL(g_root, ROOT_Clear); CALL(g_geom, GEOM_BindMaterial, P(wall));
    CALL(g_geom, GEOM_Begin, D(4)); CALL(g_geom, GEOM_SetRenderMode, D(2));     /* the first off, the second on */
    for (int k = 0; k < 8; k++) {
        CALL(g_geom, GEOM_Vertex3f, F((k + 1) & 2 ? 4 : -4), F(k & 2 ? 4 : -4), F(5));
        if (k == 3) CALL(g_geom, GEOM_SetRenderMode, D(0x42));
    }
    CALL(g_geom, GEOM_End); through(s, "no occlusion, then with it, in one block");
    CALL(g_root, ROOT_Clear); CALL(g_geom, GEOM_Begin, D(4)); CALL(g_geom, GEOM_Vertex3f, F(50), F(50), F(5)); CALL(g_geom, GEOM_End);
    square(5, 4, 4); at(s, -6, 6, 10); through(s, "a vertex too many before it");
    CALL(g_root, ROOT_Clear); CALL(g_geom, GEOM_Begin, D(4));
    static const float kite[4][2] = { { 0, 0 }, { 4, 2 }, { 0, 4 }, { -4, 0 } };
    for (int k = 0; k < 4; k++) CALL(g_geom, GEOM_Vertex3f, F(kite[k][0]), F(kite[k][1]), F(5));
    CALL(g_geom, GEOM_End); at(s, -2, 2, 10); through(s, "a quad's second half, along the axes");
    at(s, 0.3f, 0.2f, 10);
    CALL(g_root, ROOT_Clear); square(5, 4, 4);
    float fa = -9, fb = -9;
    CALL(s, SRC_Stop); CALL(g_root, ROOT_Clear); Sleep(40); CALL(g_root, ROOT_Flush); square(5, 4, 4);
    CALL(s, SRC_Play, D(1)); CALL(g_root, ROOT_Flush); CALL(s, SRC_GetOcclusionFactor, P(&fa));
    printf("  started between two walks: factor %.4f\n", fa);
    CALL(g_root, ROOT_Clear); through(s, "cleared"); square(5, 4, 4);
    CALL(g_root, ROOT_Flush); CALL(s, SRC_GetOcclusionFactor, P(&fa)); Sleep(40); CALL(g_root, ROOT_Flush); CALL(s, SRC_GetOcclusionFactor, P(&fb));
    printf("  playing, a wall: factor %.4f at once, %.4f 40 ms later\n", fa, fb);
    CALL(g_geom, GEOM_SetOcclusionUpdateInterval, D(4));
    CALL(g_root, ROOT_Clear);
    int walks = 0;
    for (int k = 0; k < 8; k++) {                       /* the wall there and gone: how often is it looked for? */
        CALL(s, SRC_GetOcclusionFactor, P(&fa));
        CALL(g_root, ROOT_Clear); if (fa == 0) square(5, 4, 4);
        Sleep(40); CALL(g_root, ROOT_Flush); CALL(s, SRC_GetOcclusionFactor, P(&fb));
        walks += fa != fb;
    }
    printf("  every fourth: %d walks in 8\n", walks);
    CALL(g_geom, GEOM_SetOcclusionUpdateInterval, D(1));
    CALL(g_root, ROOT_Clear); square(5, 4, 4); Sleep(40); CALL(g_root, ROOT_Flush); Sleep(600); CALL(g_root, ROOT_Flush); CALL(g_root, ROOT_Clear);
    /* one long frame and then short ones: the way back takes half a second, or as many frames as the first was a part of it */
    Sleep(250); CALL(g_root, ROOT_Flush); CALL(s, SRC_GetAudibility, P(&fa));
    for (int k = 0; k < 5; k++) { Sleep(5); CALL(g_root, ROOT_Flush); }
    CALL(s, SRC_GetAudibility, P(&fb));
    printf("  after a long frame and five short ones: %s\n", fb > 0.99f ? "there" : fb > fa ? "on the way" : "no further");
    CALL(g_root, ROOT_Clear); square(5, 4, 4);
    float mt[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 20, 1 };
    CALL(g_geom, GEOM_LoadMatrix, P(mt)); CALL(g_geom, GEOM_BindSource, P(s)); CALL(g_geom, GEOM_LoadIdentity);
    CALL(s, SRC_SetTransformMode, D(1)); at(s, 0.3f, 0.2f, 1); through(s, "relative, with a matrix 20 along z");
    CALL(g_root, ROOT_Clear);
    union { DWORD d; float f; } nan = { 0x7fc00000 };
    CALL(g_geom, GEOM_BindSource, P(s)); CALL(s, SRC_SetTransformMode, D(0)); at(s, 0.3f, 0.2f, 10);
    CALL(g_geom, GEOM_SetOpeningFactorf, F(nan.f)); square(5, 4, 4); square(5, 1, 0x80000004u); through(s, "an opening of NaN");
    CALL(g_root, ROOT_Clear);
    CALL(s, 2); for (int k = 0; k < 3; k++) CALL(l[k], 2);
    CALL(wall, 2); CALL(glass, 2); CALL(g_geom, 2); CALL(g_lst, 2);
    printf("released %ld\n", CALL(g_root, 2));

    printf("-- IA3d3, right-handed\n");
    g_root = g_geom = g_lst = NULL;
    if (FAILED(open_a3d(g_dll, &I_A3d3, &g_root)) || !g_root || !walls_on(0)) return;
    s = source(3000, 1); wall = material(0.2f, 0.75f);
    if (!s) return;
    CALL(s, SRC_SetDistanceModelScale, F(0)); at(s, 0.3f, 0.2f, -10);
    CALL(g_geom, GEOM_BindMaterial, P(wall));
    for (int k = 0; k <= 2; k++) {
        char t[40];
        CALL(g_root, ROOT_Clear); CALL(g_geom, GEOM_SetOpeningFactorf, F(k / 2.0f)); square(-5, 4, 4); square(-5, 1, 0x80000004u);
        sprintf(t, "a door of %.2f", k / 2.0f); through(s, t);
    }
    CALL(g_root, ROOT_Clear); square(-5, 4, 4); CALL(s, SRC_SetTransformMode, D(1)); through(s, "relative, wall ahead");
    CALL(g_lst, LST_SetOrientation6f, F(1), F(0), F(0), F(0), F(1), F(0)); through(s, "relative, wall to the left");
    at(s, -10, 0.2f, -1); through(s, "relative, sound to the left as well");
    at(s, 10, 0.2f, -1); through(s, "relative, sound to the right");
    CALL(s, 2); CALL(wall, 2);
}

/* ---- reflections: which there are is read in reAL's log, the last ones before each mark (tests/a3d.sh) */
static void panel(float x, float y, float z, int across, float half, DWORD mode)       /* facing along axis `across` */
{
    CALL(g_geom, GEOM_Begin, D(mode));
    static const int fan[6] = { 0, 1, 2, 0, 2, 3 }, a[4] = { -1, 1, 1, -1 }, b[4] = { -1, -1, 1, 1 };
    for (int k = 0; k < ((mode & 7) == 3 ? 6 : 4); k++) {
        const int j = (mode & 7) == 3 ? fan[k] : k;
        float v[3] = { x, y, z };
        v[(across + 1) % 3] += a[j] * half;
        v[(across + 2) % 3] += b[j] * half;
        CALL(g_geom, GEOM_Vertex3f, F(v[0]), F(v[1]), F(v[2]));
    }
    CALL(g_geom, GEOM_End);
}
static void room(int tags, BOOL backwards)      /* 20 wide, 6 high, 30 long; tags from `tags` on, 0 none */
{
    static const float at_[6][3] = { { -10, 0, 0 }, { 10, 0, 0 }, { 0, -3, 0 }, { 0, 3, 0 }, { 0, 0, -15 }, { 0, 0, 15 } };
    for (int n = 0; n < 6; n++) {
        const int k = backwards ? 5 - n : n;
        if (tags) CALL(g_geom, GEOM_Tag, D(tags + k));
        panel(at_[k][0], at_[k][1], at_[k][2], k / 2, 40, 4);
    }
    CALL(g_geom, GEOM_Tag, D(0));
}
static int s_mark;
static void mirrors(void *s, const char *what, int wait)
{
    CALL(s, SRC_Play, D(1));
    for (int k = 0; k < 6 + wait / 40; k++) { CALL(g_root, ROOT_Flush); Sleep(40); }    /* (a walk every 33 ms, every other one for these: two at least) */
    CALL(g_root, ROOT_Compat, D(4711), D(++s_mark));
    printf("%d %s\n", s_mark, what);
    fflush(stdout);
    CALL(s, SRC_Stop); CALL(g_root, ROOT_Clear);
}
static void reflect(void)
{
    if (!walls_on(1)) return;
    CALL(g_geom, GEOM_Enable, D(2));
    CALL(g_root, ROOT_SetMaxReflectionDelayTime, F(2));
    void *s = source(3000, 1), *half = material(0.2f, 0.75f), *l = NULL;
    if (!s || !half) return;
    CALL(half, MAT_SetReflectance, F(0.5f), F(0.75f));
    at(s, 3, 0, 4);
    mirrors(s, "nothing", 0);
    panel(0, 0, 10, 2, 5, 4); mirrors(s, "a wall ahead", 0);
    panel(0, 0, 10, 2, 5, 3); at(s, 0, 0, 4); mirrors(s, "in two triangles, on their common edge", 0); at(s, 3, 0, 4);
    panel(0, 0, 10, 2, 1, 4); mirrors(s, "too small a wall", 0);
    /* (the line to the image meets z = 10 at x 1.88; with bloat 4 it is looked for at 2.61, with 0.5 at 1.07) */
    panel(3, 0, 10, 2, 0.5f, 4); mirrors(s, "past its edge", 0);
    CALL(g_geom, GEOM_SetPolygonBloatFactor, F(4)); panel(3, 0, 10, 2, 0.5f, 4); mirrors(s, "bloat 4", 0);
    CALL(g_geom, GEOM_SetPolygonBloatFactor, F(0.5f)); panel(0, 0, 10, 2, 1.5f, 4); mirrors(s, "bloat 0.5", 0);
    CALL(g_geom, GEOM_SetPolygonBloatFactor, F(0)); panel(0, 0, 10, 2, 5, 4); mirrors(s, "bloat 0", 0); CALL(g_geom, GEOM_SetPolygonBloatFactor, F(1));
    panel(0, 0, 3, 2, 5, 4); mirrors(s, "a wall between", 0);
    panel(0, 0, 3, 2, 0.5f, 4); panel(-8, 0, 0, 0, 20, 4); mirrors(s, "a wall beside", 0);
    panel(1.5f, 0, 2, 2, 1, 4); panel(-8, 0, 0, 0, 20, 4); mirrors(s, "one in the way, one beside", 1200);
    CALL(g_geom, GEOM_BindMaterial, P(half)); panel(0, 0, 10, 2, 5, 4); mirrors(s, "half of it back", 0);
    CALL(g_geom, GEOM_BindMaterial, P(half)); CALL(g_geom, GEOM_SetReflectionGainScale, F(0.9f)); CALL(s, SRC_SetReflectionGainScale, F(0.5f));
    CALL(g_geom, GEOM_SetReflectionDelayScale, F(8.5f)); CALL(s, SRC_SetReflectionDelayScale, F(2));
    panel(0, 0, 10, 2, 5, 4); mirrors(s, "with the scales", 0);
    CALL(g_root, ROOT_SetMaxReflectionDelayTime, F(0.3f)); panel(0, 0, 10, 2, 5, 4); mirrors(s, "no later than 0.3 s", 0);
    CALL(g_geom, GEOM_SetReflectionGainScale, F(1)); CALL(s, SRC_SetReflectionGainScale, F(1));
    CALL(g_geom, GEOM_SetReflectionDelayScale, F(1)); CALL(s, SRC_SetReflectionDelayScale, F(1));
    CALL(g_geom, GEOM_BindMaterial, P(half));   /* (bound still at the next Clear) */
    CALL(g_geom, GEOM_SetRenderMode, D(0x40)); panel(0, 0, 10, 2, 5, 4); CALL(g_geom, GEOM_SetRenderMode, D(0x42)); mirrors(s, "a polygon only to block", 0);
    panel(0, 0, 10, 2, 5, 4); CALL(g_geom, GEOM_SetOpeningFactorf, F(0.75f)); panel(0, 0, 10, 2, 3, 0x80000004u); CALL(g_geom, GEOM_SetOpeningFactorf, F(0)); mirrors(s, "a door in it, open by 0.75", 0);
    CALL(g_geom, GEOM_Begin, D(4));             /* (as Nerf Arena Blast gives a wall: small parts not to reflect, then large ones) */
    CALL(g_geom, GEOM_SetRenderMode, D(0x40));
    for (int k = 0; k < 8; k++) {
        if (k == 4) CALL(g_geom, GEOM_SetRenderMode, D(0x42));
        CALL(g_geom, GEOM_Vertex3f, F((k < 4 ? 20 : 0) + ((k + 1) & 2 ? 5 : -5)), F(k & 2 ? 5 : -5), F(10));
    }
    CALL(g_geom, GEOM_End); mirrors(s, "one not to reflect and one that is, in a block", 0);
    room(100, FALSE); mirrors(s, "a room", 0);
    room(0, FALSE); mirrors(s, "without tags", 0);
    CALL(s, SRC_Play, D(1));
    room(100, FALSE); for (int k = 0; k < 4; k++) { CALL(g_root, ROOT_Flush); Sleep(40); }
    CALL(g_root, ROOT_Clear); room(100, TRUE); mirrors(s, "given the other way round: each in its place", 0);
    CALL(s, SRC_Play, D(1));
    room(0, FALSE); for (int k = 0; k < 6; k++) { CALL(g_root, ROOT_Flush); Sleep(40); }
    CALL(g_root, ROOT_Clear); at(s, 3.2f, 0, 4.2f); room(0, TRUE); mirrors(s, "the same without tags, the sound moving", 0); at(s, 3, 0, 4);
    for (int k = 0; k < 20; k++) { CALL(g_geom, GEOM_Tag, D(200 + k)); panel(0, 0, 60.0f - 2 * k, 2, 40, 4); }
    mirrors(s, "20 walls, the farthest first", 0);
    CALL(g_geom, GEOM_NewList, P(&l));
    if (l) {
        CALL(l, LIST_Begin); CALL(g_geom, GEOM_Tag, D(5)); panel(0, 0, 10, 2, 5, 4); CALL(l, LIST_End);
        CALL(l, LIST_Call); CALL(l, LIST_Call); mirrors(s, "a list called twice", 0);
    }
    room(100, FALSE); CALL(s, SRC_SetTransformMode, D(1)); CALL(g_lst, LST_SetOrientation6f, F(1), F(0), F(0), F(0), F(1), F(0));
    mirrors(s, "relative to a head that looks to the right", 0);
    CALL(s, SRC_SetTransformMode, D(0)); at(s, 0, 0, 0); room(100, FALSE); mirrors(s, "where the head is", 0);
    CALL(s, SRC_SetMinMaxDistance, F(1), F(15), D(1)); room(100, FALSE); mirrors(s, "not heard past 15", 0);
    CALL(s, SRC_SetRenderMode, D(8)); room(100, FALSE); mirrors(s, "off for the source", 0); CALL(s, SRC_SetRenderMode, D(12));
    CALL(g_geom, GEOM_Disable, D(2)); room(100, FALSE); mirrors(s, "off", 0); CALL(g_geom, GEOM_Enable, D(2));
    at(s, 3, 0, 4); CALL(s, SRC_SetMinMaxDistance, F(1), F(5000), D(0)); CALL(g_root, ROOT_SetEq, F(0.5f)); CALL(s, SRC_SetEq, F(0.7f)); panel(0, 0, 10, 2, 5, 4); mirrors(s, "a dull root, a dull source", 0);
    CALL(g_root, ROOT_SetEq, F(1));
    CALL(s, 2);

    /* a tenth of a second, and its echo half a second later: the status says nothing of that */
    DWORD st = 0;
    s = NULL;
    CALL(g_root, ROOT_NewSource, D(0), P(&s));
    CALL(s, SRC_SetWaveFormat, P(&g_f)); CALL(s, SRC_AllocateWaveData, D(4410));
    CALL(g_root, ROOT_SetMaxReflectionDelayTime, F(2)); CALL(g_geom, GEOM_SetReflectionDelayScale, F(10));
    void *p = NULL; DWORD n = 0;
    CALL(s, SRC_Lock, D(0), D(0), P(&p), P(&n), P(NULL), P(NULL), D(2));
    if (p) { memset(p, 0x20, n); CALL(s, SRC_Unlock, P(p), D(n), P(NULL), D(0)); }
    at(s, 0, 0, 1); panel(10, 0, 0, 0, 40, 4);
    CALL(s, SRC_Play, D(0)); CALL(g_root, ROOT_Flush); Sleep(20); CALL(s, SRC_GetStatus, P(&st)); printf("status %lx", st);
    Sleep(330); CALL(g_root, ROOT_Flush); CALL(s, SRC_GetStatus, P(&st)); printf(", %lx", st);
    Sleep(800); CALL(g_root, ROOT_Flush); CALL(s, SRC_GetStatus, P(&st)); printf(", %lx\n", st);
    CALL(s, 2); CALL(half, 2); if (l) CALL(l, 2);
}
/* one sample, and a wall on the right: its echo 300 ms after it (tests/a3d_echo.py) */
static void echo(void)
{
    if (!walls_on(1)) return;
    CALL(g_geom, GEOM_Enable, D(2));
    void *s = NULL, *p = NULL;
    DWORD n = 0;
    CALL(g_root, ROOT_NewSource, D(0), P(&s));
    CALL(s, SRC_SetWaveFormat, P(&g_f)); CALL(s, SRC_AllocateWaveData, D(6616));
    CALL(s, SRC_Lock, D(0), D(0), P(&p), P(&n), P(NULL), P(NULL), D(2));
    if (p) { memset(p, 0, n); ((short *)p)[20] = 30000; CALL(s, SRC_Unlock, P(p), D(n), P(NULL), D(0)); }
    CALL(s, SRC_SetDistanceModelScale, F(0));
    CALL(g_root, ROOT_SetMaxReflectionDelayTime, F(2));
    at(s, 0, 0, 1); panel(51.573f, 0, 0, 0, 200, 4);    /* sqrt(103.146^2 + 1) - 1 = 102.15 = 0.3 s */
    for (int k = 0; k < 5; k++) {
        CALL(s, SRC_Play, D(0));
        for (int j = 0; j < 100; j++) {
            CALL(g_root, ROOT_Flush); Sleep(20);
            if (k == 2 && j == 2) { CALL(s, SRC_Stop); CALL(s, SRC_Rewind); }     /* (it is 0.15 s long: this one before its end) */
            if (k == 3 && j == 9) CALL(s, SRC_Play, D(0));
            if (k == 4 && j == 9) { CALL(s, 2); s = NULL; }
        }
    }
}
static void play(int secs)
{
    CALL(g_root, ROOT_Init, P(NULL), D(0xc2), D(0));
    CALL(g_root, ROOT_SetCooperativeLevel, P(g_w), D(1));
    CALL(g_root, ROOT_SetCoordinateSystem, D(1));
    CALL(g_root, 0, P(&I_Listener), P(&g_lst));
    CALL(g_root, 0, P(&I_Geom), P(&g_geom));
    CALL(g_lst, LST_SetPosition3f, F(0), F(0), F(0));
    CALL(g_lst, LST_SetOrientation6f, F(0), F(0), F(1), F(0), F(1), F(0));
    void *s = source(9000, 1);
    if (!s) { printf("no source\n"); return; }
    CALL(s, SRC_SetTransformMode, D(1));
    CALL(s, SRC_SetMinMaxDistance, F(2), F(5000), D(0));
    CALL(s, SRC_SetDistanceModelScale, F(1));
    CALL(s, SRC_Play, D(1));
    for (int k = 0; k < secs * 50; k++) {
        const float a = k * 6.2831853f / 200;
        CALL(s, SRC_SetPosition3f, F(3 * sinf(a)), F(0), F(3 * cosf(a)));
        CALL(g_root, ROOT_Flush);
        if (!(k % 50)) printf("%s\n", (const char *[]){ "front", "right", "behind", "left" }[k / 50 % 4]);
        fflush(stdout);
        Sleep(20);
    }
    CALL(s, 2);
}

/* angles into vectors and back, in one of the two coordinate systems */
static void orient(const char *dll, DWORD hand)
{
    void *r = NULL, *l = NULL, *s = NULL;
    static const float ang[][3] = { { 0, 0, 0 }, { 30, 0, 0 }, { 0, 30, 0 }, { 0, 0, 30 }, { 20, 40, 60 }, { -100, 15, 5 }, { 200, -20, 0 } };
    static const float vec[][6] = { { 0, 0, 1, 0, 1, 0 }, { 0, 0, -1, 0, 1, 0 }, { 1, 0, 0, 0, 1, 0 }, { -1, 0, 0, 0, 1, 0 },
        { 0, 0.6f, 0.8f, 0, 0.8f, -0.6f }, { 0.6f, 0, 0.8f, 0, 1, 0 }, { 0, 0, 1, 1, 0, 0 }, { 0, 0, 1, 0, -1, 0 } };
    printf("-- orientation, %s-handed\n", hand ? "left" : "right");
    if (FAILED(open_a3d(dll, &I_A3d4, &r)) || !r) { printf("not made\n"); return; }
    CALL(r, ROOT_Init, P(NULL), D(0xc2), D(0));
    if (!g_nocoop) CALL(r, ROOT_SetCooperativeLevel, P(g_w), D(1));
    CALL(r, ROOT_SetCoordinateSystem, D(hand));
    CALL(r, 0, P(&I_Listener), P(&l));
    CALL(r, ROOT_NewSource, D(0), P(&s));
    if (s) { FL(s, SRC_GetOrientation6f, 6); FL(s, SRC_GetOrientationAngles3f, 3); }
    if (l) {
        FL(l, LST_GetOrientation6f, 6); FL(l, LST_GetOrientationAngles3f, 3);
        for (int k = 0; k < 7; k++) {
            CALL(l, LST_SetOrientationAngles3f, F(ang[k][0]), F(ang[k][1]), F(ang[k][2]));
            FL(l, LST_GetOrientation6f, 6); FL(l, LST_GetOrientationAngles3f, 3);
        }
        for (int k = 0; k < 8; k++) {
            CALL(l, LST_SetOrientation6f, F(vec[k][0]), F(vec[k][1]), F(vec[k][2]), F(vec[k][3]), F(vec[k][4]), F(vec[k][5]));
            FL(l, LST_GetOrientationAngles3f, 3);
        }
        CALL(l, 2);
    }
    if (s) CALL(s, 2);
    CALL(r, 2);
}

/* as Unreal's Galaxy: look for A3D, then DirectSound, let go of both; open them again later and, if A3D was there the
 * first time (and only then), Flush every frame */
static void galaxy(void)
{
    BOOL found[2];
    for (int k = 0; k < 2; k++) {
        IDirectSound *ds = NULL;
        g_root = NULL;
        HRESULT hr = open_a3d(NULL, &I_A3d4, &g_root);
        found[k] = SUCCEEDED(hr) && g_root && SUCCEEDED((HRESULT)CALL(g_root, ROOT_Init, P(NULL), D(0xc2), D(0)));
        printf("%s: A3D %s (%08lx)", k ? "open" : "look", found[k] ? "yes" : "no", hr);
        hr = CoCreateInstance(&CLSID_DirectSound, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectSound, (void **)&ds);
        if (SUCCEEDED(hr)) { hr = IDirectSound_Initialize(ds, NULL); if (!k) IDirectSound_Release(ds); }
        printf(", DirectSound %08lx\n", hr);
        if (!k && g_root) CALL(g_root, 2);
    }
    if (found[1]) {
        DWORD at = 0;
        CALL(g_root, ROOT_SetCooperativeLevel, P(g_w), D(1));
        CALL(g_root, ROOT_SetCoordinateSystem, D(1));
        void *s = source(3000, 1);
        CALL(s, SRC_SetTransformMode, D(1));
        CALL(s, SRC_Play, D(1));
        for (int k = 0; k < 20; k++) { if (found[0]) CALL(g_root, ROOT_Flush); Sleep(20); }
        CALL(s, SRC_GetWavePosition, P(&at));
        printf("the sound %s\n", at ? "plays" : "is silent");
        CALL(s, 2); CALL(g_root, 2);
    }
    printf("%s\n", found[0] == found[1] ? "ok" : "FAILED: A3D turned up late");
    fflush(stdout);
    ExitProcess(found[0] != found[1]);
}

/* the game's DirectSound and A3D, neither in the other's way; and a sound that plays at its own rate whatever its velocity */
static DWORD moved(void *s, int ms)
{
    DWORD a = 0, b = 0;
    CALL(s, SRC_GetWavePosition, P(&a)); Sleep(ms); CALL(s, SRC_GetWavePosition, P(&b));
    return (b + 88200 - a) % 88200;             /* (source(.., 2): 2 s of 44100 bytes) */
}
static void beside(void)
{
    int bad = 0;
#define SAY(what, is) do { const BOOL y_ = (is); printf("  %s: %s\n", what, y_ ? "yes" : "NO"); bad += !y_; } while (0)
    IDirectSound *ds = NULL;
    IDirectSoundBuffer *prim = NULL;
    IDirectSound3DListener *l = NULL;
    DSBUFFERDESC d = { .dwSize = sizeof(d), .dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D };
    if (SUCCEEDED(CoCreateInstance(&CLSID_DirectSound, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectSound, (void **)&ds)) &&
        SUCCEEDED(IDirectSound_Initialize(ds, NULL)) && SUCCEEDED(IDirectSound_CreateSoundBuffer(ds, &d, &prim, NULL)))
        IDirectSoundBuffer_QueryInterface(prim, &IID_IDirectSound3DListener, (void **)&l);
    void *other = NULL, *ol = NULL;
    open_a3d(NULL, &I_A3d4, &other);
    if (!l || !other || !walls_on(1)) { printf("no DirectSound or no A3D\n"); return; }
    CALL(other, ROOT_Init, P(NULL), D(0xc2), D(0));
    CALL(other, 0, P(&I_Listener), P(&ol));

    D3DVECTOR p, f, u;
    IDirectSound3DListener_SetPosition(l, 10, 20, 30, DS3D_IMMEDIATE);
    IDirectSound3DListener_SetOrientation(l, 1, 0, 0, 0, 1, 0, DS3D_IMMEDIATE);
    CALL(g_lst, LST_SetPosition3f, F(1), F(2), F(3));
    void *s = source(1000, 2);
    at(s, 1, 2, 5); CALL(s, SRC_Play, D(1));
    CALL(g_root, ROOT_Flush); CALL(other, ROOT_Flush);
    IDirectSound3DListener_GetPosition(l, &p);
    IDirectSound3DListener_GetOrientation(l, &f, &u);
    SAY("DirectSound's listener stays where it was", p.x == 10 && p.y == 20 && p.z == 30 && f.x == 1 && f.z == 0 && u.y == 1);

    union { DWORD d; float f; } nan = { 0x7fc00000 }, inf = { 0x7f800000 };
    static const char *const what[3] = { "the sound plays at its rate", "with a velocity of NaN too", "and an infinite one" };
    for (int k = 0; k < 3; k++) {
        if (k) CALL(s, SRC_SetVelocity3f, F(k == 1 ? nan.f : inf.f), F(0), F(0));
        CALL(g_root, ROOT_Flush); Sleep(50);
        const DWORD n = moved(s, 300);
        SAY(what[k], n > 6600 && n < 26400);    /* (13230) */
    }
    CALL(s, SRC_SetVelocity3f, F(0), F(0), F(0));
    CALL(s, SRC_SetPitch, F(2)); CALL(g_root, ROOT_Flush); Sleep(50);
    double fast = 0;                    /* bytes a second; more than once: Wine's output can run slow for a second as it starts */
    for (int k = 0; k < 6 && (fast < 75000 || fast > 100000); k++) {
        LARGE_INTEGER hz, t0, t1;
        QueryPerformanceFrequency(&hz); QueryPerformanceCounter(&t0);
        const DWORD n = moved(s, 300);
        QueryPerformanceCounter(&t1);
        fast = (double)n * (double)hz.QuadPart / (double)(t1.QuadPart - t0.QuadPart);
    }
    SAY("at twice its pitch, at twice its rate", fast > 75000 && fast < 100000);    /* (88200) */
    if (bad) printf("  (%.0f bytes a second)\n", fast);
    CALL(s, SRC_SetPitch, F(1));

    /* the game writes the primary buffer itself: its own buffers are lost, A3D's are not */
    IDirectSound_SetCooperativeLevel(ds, g_w, DSSCL_WRITEPRIMARY);
    CALL(g_root, ROOT_Flush);
    SAY("a sound goes on at DSSCL_WRITEPRIMARY", moved(s, 300) > 0);
    void *t = source(1000, 2);
    CALL(t, SRC_Play, D(1)); CALL(g_root, ROOT_Flush); Sleep(50);
    SAY("one made there plays", moved(t, 300) > 0);
    IDirectSound_SetCooperativeLevel(ds, g_w, DSSCL_NORMAL);
    CALL(s, SRC_Stop); CALL(s, SRC_Play, D(1)); CALL(g_root, ROOT_Flush); Sleep(50);
    SAY("and after it", moved(s, 300) > 0);

    CALL(s, 2); CALL(t, 2); CALL(ol, 2); CALL(other, 2);
    IDirectSound3DListener_Release(l); IDirectSoundBuffer_Release(prim); IDirectSound_Release(ds);
    printf("%s\n", bad ? "FAILED" : "ok");
}

/* sources released on another thread while this one flushes and closes, as Unreal's timer thread does */
static void *volatile s_give[64];       /* (sources, and from 48 on lists) */
static volatile LONG s_stop;
static DWORD WINAPI releaser(void *x)
{
    DWORD st;
    (void)x;
    while (!s_stop) for (int k = 0; k < 64; k++) {
        void *s = InterlockedExchangePointer((void *volatile *)&s_give[k], NULL);
        if (s && k >= 48) call_raw(s, 2, 0, NULL);
        else if (s) { call_raw(s, SRC_GetStatus, 1, (arg[]){ P(&st) }); call_raw(s, SRC_Release, 0, NULL); }
    }
    return 0;
}
static void stress(int rounds)
{
    HANDLE t[2] = { CreateThread(NULL, 0, releaser, NULL, 0, NULL), CreateThread(NULL, 0, releaser, NULL, 0, NULL) };
    int made = 0, behind = 0;
    for (int k = 0; k < rounds; k++) {
        void *r = NULL, *s, *g = NULL, *l[4] = { NULL, NULL, NULL, NULL };
        if (FAILED(open_a3d(NULL, &I_A3d4, &r)) || !r) { printf("not made\n"); ExitProcess(1); }
        call_raw(r, ROOT_Init, 3, (arg[]){ P(NULL), D(0xc2), D(0) });
        call_raw(r, 0, 2, (arg[]){ P(&I_Geom), P(&g) });
        call_raw(g, GEOM_Enable, 1, (arg[]){ D(0x42) });
        for (int j = 0; j < 40; j++) {
            if (!(j % 8)) {                     /* walls as well: a list let go while it is called, one never closed */
                const int n = j / 8 % 4;
                if (l[n]) {
                    void *old = InterlockedExchangePointer((void *volatile *)&s_give[48 + n], l[n]);
                    if (old) call_raw(old, 2, 0, NULL);
                }
                call_raw(r, ROOT_Clear, 0, NULL);
                call_raw(g, GEOM_NewList, 1, (arg[]){ P(&l[n]) });
                call_raw(l[n], LIST_Begin, 0, NULL);
                call_raw(g, GEOM_Begin, 1, (arg[]){ D(3) });
                for (int v = 0; v < 300; v++) call_raw(g, GEOM_Vertex3f, 3, (arg[]){ F((v * 7 % 13) - 6), F((v * 5 % 11) - 5), F(v / 3 % 4 ? -1 - v % 3 : -12) });   /* (one in four behind the sounds) */
                call_raw(g, GEOM_End, 0, NULL);
                if (j != 24) { call_raw(l[n], LIST_End, 0, NULL); call_raw(l[n], LIST_Call, 0, NULL); }
            }
            if (j == 28) { call_raw(l[3], 2, 0, NULL); l[3] = NULL; }
            if (FAILED((HRESULT)call_raw(r, ROOT_NewSource, 2, (arg[]){ D(0), P(&s) }))) continue;
            call_raw(s, SRC_SetWaveFormat, 1, (arg[]){ P(&g_f) });
            call_raw(s, SRC_AllocateWaveData, 1, (arg[]){ D(2000) });
            call_raw(s, SRC_SetPosition3f, 3, (arg[]){ F(j % 5 - 2), F(j % 7 - 3), F(-10) });
            call_raw(s, SRC_Play, 1, (arg[]){ D(1) });
            if (rounds < 100 && j % 8 == 7) Sleep(34);          /* (without the fixes a walk only every 33 ms) */
            if (j < 36) call_raw(r, ROOT_Flush, 0, NULL);
            float o = 0;
            call_raw(s, SRC_GetOcclusionFactor, 1, (arg[]){ P(&o) });
            behind += o > 0;
            void *old = InterlockedExchangePointer((void *volatile *)&s_give[j], s);
            if (old) call_raw(old, SRC_Release, 0, NULL);
            made++;
        }
        call_raw(g, 2, 0, NULL);
        call_raw(r, ROOT_Release, 0, NULL);     /* (with the last of them still to be released) */
        for (int n = 0; n < 4; n++) if (l[n]) { call_raw(l[n], LIST_Call, 0, NULL); call_raw(l[n], 2, 0, NULL); }
    }
    Sleep(200);
    s_stop = 1;
    WaitForMultipleObjects(2, t, TRUE, 5000);
    printf("stress: %d roots, %d sources, %d behind a wall\n%s\n", rounds, made, behind, behind > rounds ? "ok" : "no walls in the way");
    fflush(stdout);
    ExitProcess(0);
}

int main(int argc, char **argv)
{
    const BOOL gal = argc > 1 && !strcmp(argv[1], "galaxy");
    const BOOL sing = argc > 1 && !strcmp(argv[1], "play");
    g_nocoop = argc > 1 && !strcmp(argv[argc - 1], "nocoop");
    const BOOL refl = argc > 1 && !strcmp(argv[1], "reflect"), click = argc > 1 && !strcmp(argv[1], "echo");
    const BOOL two = argc > 1 && !strcmp(argv[1], "beside");
    BOOL walls = FALSE;
    for (int k = 1; k < argc; k++) walls |= !strcmp(argv[k], "occlude");
    const char *dll = argc > 1 + g_nocoop + walls && !sing && !refl && !click && !two ? argv[1] : NULL;
    g_dll = dll;
    CoInitialize(NULL);
    s_main = GetCurrentThreadId();
    AddVectoredExceptionHandler(1, fault);
    CloseHandle(CreateThread(NULL, 0, watchdog, (void *)(ULONG_PTR)60000, 0, NULL));
    if (gal) timeGetTime();                     /* (winmm.dll imported, as the game's) */
    else if (!dll) LoadLibraryA("dsound.dll");
    HANDLE ready = CreateEventA(NULL, TRUE, FALSE, NULL);
    CloseHandle(CreateThread(NULL, 0, window, ready, 0, NULL));
    if (WaitForSingleObject(ready, 30000)) printf("the window took too long\n");
    if (gal) galaxy();
    if (argc > 1 && !strcmp(argv[1], "stress")) stress(argc > 2 ? atoi(argv[2]) : 300);
    HRESULT hr = open_a3d(dll, &I_A3d4, &g_root);
    printf("made %08lx\n", hr);
    if (FAILED(hr) || !g_root) return 1;
    if (sing) play(argc > 2 ? atoi(argv[2]) : 8); else if (walls) occlude(); else if (refl) reflect(); else if (click) echo(); else if (two) beside(); else compare();
    if (g_geom) CALL(g_geom, 2);
    if (g_lst) CALL(g_lst, 2);
    printf("released %ld\n", CALL(g_root, 2));
    if (!sing && !walls && !refl && !click && !two) { orient(dll, 0); orient(dll, 1); }
    printf("done\n");
    fflush(stdout);
    ExitProcess(0);
}
