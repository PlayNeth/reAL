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
 *   a3dtest.exe about                          which Windows and which of Aureal's DLLs this is
 *   a3dtest.exe quick                          a noise from the right three ways, the first two by the card's own 3D
 *   a3dtest.exe record                         sounds to be recorded, a minute (tools/a3d-kit)
 *   a3dtest.exe echoes | echoes2               whether there are any, and clicks with some, to be recorded as well:
 *                                              with the a3dapi.dll beside this, with the one registered
 *   a3dtest.exe angles                        echoes from all round, of several walls, coming and going: to be recorded too
 *   a3dtest.exe switch                        a source that goes from 3D to native and back while it is locked, copied and played, and
 *                                              the DLL's registering itself under Aureal's name (reAL's only)
 *   a3dtest.exe manual                        what the SDK's manual says and none of the others tries; the second half to be
 *                                              recorded ("manual quiet": only the answers)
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
DEFINE_GUID(I_A3d5, 0x9ae07221, 0x8ac4, 0x11d3, 0xb6, 0xaa, 0x00, 0x60, 0x08, 0x79, 0xf3, 0xee);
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

#include "a3dcall.h"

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
static BOOL g_nocoop;
static const char *g_dll;
static WAVEFORMATEX g_f = { WAVE_FORMAT_PCM, 1, 22050, 44100, 2, 16, 0 };

static BOOL g_system;                   /* the one registered, whatever is beside this */
static HRESULT open_a3d(const char *dll, REFIID iid, void **out)
{
    if (!dll) {
        /* the one beside this, as a game has it (tools/a3d-kit), before the one registered */
        if (g_system || GetFileAttributesA("a3dapi.dll") == INVALID_FILE_ATTRIBUTES)
            return CoCreateInstance(&C_A3dApi, NULL, CLSCTX_INPROC_SERVER, iid, out);
        dll = "a3dapi.dll";
        static BOOL told;
        char path[MAX_PATH] = "";
        GetModuleFileNameA(LoadLibraryA(dll), path, MAX_PATH);
        if (!told) printf("with %s\n", path);
        told = TRUE;
    }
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
static DWORD g_features = 0xc2;
static BOOL walls_on(DWORD left)
{
    CALL(g_root, ROOT_Init, P(NULL), D(g_features), D(0));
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

/* ---- to be recorded: tools/a3d-kit/look.py knows this order */
static short *lock_all(void *s, DWORD *n)
{
    void *p = NULL;
    *n = 0;
    return SUCCEEDED((HRESULT)CALL(s, SRC_Lock, D(0), D(0), P(&p), P(n), P(NULL), P(NULL), D(2))) ? p : NULL;
}
/* 48000 Hz mono, `ms` long: 0 a click 10 ms in, 1 noise (the same each time) */
static void *sound(int noise, int ms)       /* noise (1), a click (0) or one every 50 ms (2) */
{
    static WAVEFORMATEX f = { WAVE_FORMAT_PCM, 1, 48000, 96000, 2, 16, 0 };
    void *s = NULL;
    DWORD n, x = 1;
    if (FAILED((HRESULT)CALL(g_root, ROOT_NewSource, D(0), P(&s))) || !s) return NULL;
    CALL(s, SRC_SetWaveFormat, P(&f)); CALL(s, SRC_AllocateWaveData, D(ms * 96));
    short *p = lock_all(s, &n);
    if (!p) { CALL(s, 2); return NULL; }
    for (DWORD k = 0; k < n / 2; k++) {
        x = x * 1664525u + 1013904223u;
        p[k] = noise == 2 ? (k % 2400 == 480 ? 30000 : 0) : noise ? (short)((int)(x >> 16) - 32768) / 4 : k == (ms > 1000 ? 28800 : 480) ? 30000 : 0;
    }
    CALL(s, SRC_Unlock, P(p), D(n), P(NULL), D(0));
    return s;
}
/* started now, left to end and a quiet moment after it */
static void once(void *s, int ms, const char *what)
{
    printf("%6lu %s\n", GetTickCount(), what); fflush(stdout);
    CALL(s, SRC_Rewind); CALL(s, SRC_Play, D(0));
    const DWORD t0 = GetTickCount();
    do { CALL(g_root, ROOT_Flush); Sleep(20); } while (GetTickCount() - t0 < (DWORD)ms);
    CALL(s, SRC_Stop); CALL(g_root, ROOT_Flush);
}
/* noise from the right, three ways: on the card in 3D, so again but muted in the background, and in software */
static void three_ways(IDirectSound *ds)
{
    WAVEFORMATEX f = { WAVE_FORMAT_PCM, 1, 48000, 96000, 2, 16, 0 };
    DSBUFFERDESC d = { .dwSize = sizeof(DSBUFFERDESC1), .dwBufferBytes = 96000, .lpwfxFormat = &f };
    IDirectSoundBuffer *b;
    HRESULT hr;
    static const DWORD kind[][2] = { { 0, DSBCAPS_CTRL3D | DSBCAPS_GLOBALFOCUS }, { 0, DSBCAPS_CTRL3D }, { 0, DSBCAPS_CTRL3D | DSBCAPS_LOCSOFTWARE | DSBCAPS_GLOBALFOCUS } };
    for (int k = 0; k < 3; k++) {             /* (which of these is silent says where the sound is lost) */
        IDirectSound3DBuffer *b3 = NULL;
        void *p; DWORD n, x = 1, at = 0;
        DSBCAPS c = { .dwSize = sizeof(c) };
        b = NULL; d.dwFlags = kind[k][1];
        hr = IDirectSound_CreateSoundBuffer(ds, &d, &b, NULL);
        if (FAILED(hr) || !b) { printf("DirectSound3D, flags %lx: %08lx\n", d.dwFlags, hr); continue; }
        if (SUCCEEDED(IDirectSoundBuffer_Lock(b, 0, 0, &p, &n, NULL, NULL, DSBLOCK_ENTIREBUFFER))) {
            for (DWORD j = 0; j < n / 2; j++) { x = x * 1664525u + 1013904223u; ((short *)p)[j] = (short)((int)(x >> 16) - 32768) / 4; }
            IDirectSoundBuffer_Unlock(b, p, n, NULL, 0);
        }
        IDirectSoundBuffer_QueryInterface(b, &IID_IDirectSound3DBuffer, (void **)&b3);
        if (b3) { IDirectSound3DBuffer_SetPosition(b3, 1, 0, 0, DS3D_IMMEDIATE); IDirectSound3DBuffer_Release(b3); }
        IDirectSoundBuffer_GetCaps(b, &c);
        printf("%6lu DirectSound3D right, flags %lx\n", GetTickCount(), c.dwFlags); fflush(stdout);
        IDirectSoundBuffer_Play(b, 0, 0, 0); Sleep(500); IDirectSoundBuffer_GetCurrentPosition(b, &at, NULL);
        printf("  at byte %lu after 0.5 s\n", at); fflush(stdout);
        Sleep(1000); IDirectSoundBuffer_Release(b);
    }
}
static void quick(void)
{
    IDirectSound *ds = NULL;
    HRESULT (WINAPI *create)(GUID *, IDirectSound **, IUnknown *) = (void *)GetProcAddress(LoadLibraryA("dsound.dll"), "DirectSoundCreate");
    if (!create || FAILED(create(NULL, &ds, NULL))) { printf("no DirectSound\n"); return; }
    IDirectSound_SetCooperativeLevel(ds, g_w, DSSCL_PRIORITY);
    three_ways(ds);
    IDirectSound_Release(ds);
}
static void record(void)
{
    /* DirectSound alone: 10 s of 1000 Hz with nothing missing in it says that the recording is whole */
    IDirectSound *ds = NULL;
    IDirectSoundBuffer *b = NULL;
    WAVEFORMATEX f = { WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0 };
    DSBUFFERDESC d = { .dwSize = sizeof(DSBUFFERDESC1), .dwFlags = DSBCAPS_GLOBALFOCUS, .dwBufferBytes = 192000, .lpwfxFormat = &f };
    /* (by name: with dsound.dll among its imports this program would have it loaded from the start, see `galaxy`) */
    HRESULT (WINAPI *create)(GUID *, IDirectSound **, IUnknown *) = (void *)GetProcAddress(LoadLibraryA("dsound.dll"), "DirectSoundCreate");
    HRESULT hr = create ? create(NULL, &ds, NULL) : E_FAIL;
    if (SUCCEEDED(hr)) IDirectSound_SetCooperativeLevel(ds, g_w, DSSCL_PRIORITY);
    if (SUCCEEDED(hr)) hr = IDirectSound_CreateSoundBuffer(ds, &d, &b, NULL);
    printf("DirectSound %08lx\n", hr);
    if (SUCCEEDED(hr)) {
        void *p; DWORD n;
        if (SUCCEEDED(IDirectSoundBuffer_Lock(b, 0, 0, &p, &n, NULL, NULL, DSBLOCK_ENTIREBUFFER))) {
            for (DWORD k = 0; k < n / 4; k++)
                ((short *)p)[2 * k] = ((short *)p)[2 * k + 1] = (short)(8000 * sin(k * 6.283185307 / 48));
            IDirectSoundBuffer_Unlock(b, p, n, NULL, 0);
        }
        printf("%6lu tone\n", GetTickCount()); fflush(stdout);
        IDirectSoundBuffer_Play(b, 0, 0, DSBPLAY_LOOPING);
        Sleep(10000);
        IDirectSoundBuffer_Stop(b); IDirectSoundBuffer_Release(b);
    }
    Sleep(1000);
    if (ds) three_ways(ds);
    if (ds) IDirectSound_Release(ds);
    Sleep(500);

    g_features = 0x4c2;                             /* (0x400: not muted either while another program is in front) */
    if (!walls_on(1)) return;
    CALL(g_geom, GEOM_Enable, D(2));
    CALL(g_root, ROOT_SetMaxReflectionDelayTime, F(2));
    /* headphones, whatever the control panel has (and that again at the end) */
    DWORD om[3] = { 0, 0, 0 };
    CALL(g_root, ROOT_GetOutputMode, P(&om[0]), P(&om[1]), P(&om[2]));
    printf("output mode %lu %lu %lu, to headphones %08lx\n", om[0], om[1], om[2], CALL(g_root, ROOT_SetOutputMode, D(1), D(1), D(1)));
    void *q = source(8000, 1);                      /* 22050 Hz, over and over */
    if (q) {
        DWORD at = 0;
        CALL(q, SRC_SetPosition3f, F(1), F(0), F(0)); CALL(q, SRC_Play, D(1));
        printf("%6lu loop, right\n", GetTickCount()); fflush(stdout);
        for (int k = 0; k < 75; k++) { CALL(g_root, ROOT_Flush); Sleep(20); }
        CALL(q, SRC_GetWavePosition, P(&at));
        printf("  heard %.4f, at byte %lu, the window %s\n", audible(q), at, in_front() ? "in front" : "NOT in front"); fflush(stdout);
        CALL(q, SRC_Stop); CALL(q, 2); Sleep(300);
    }
    void *c = sound(0, 100), *s = sound(1, 1000);
    if (!c || !s) { printf("no source\n"); return; }
    CALL(c, SRC_SetDistanceModelScale, F(0));
    at(c, 0, 0, 1);
    for (int k = 0; k < 6; k++) once(c, 500, "click ahead");
    static const struct { const char *n; float x, y, z; } to[] = { { "ahead", 0, 0, 1 }, { "right", 1, 0, 0 }, { "behind", 0, 0, -1 }, { "left", -1, 0, 0 },
        { "above", 0, 1, 0 }, { "right ahead", 0.7071f, 0, 0.7071f } };
    for (int k = 0; k < 6; k++) { at(s, to[k].x, to[k].y, to[k].z); once(s, 1500, to[k].n); }
    for (int k = 2; k <= 32; k *= 4) { char t[24]; sprintf(t, "%d away", k); at(s, 0, 0, k); once(s, 1500, t); }
    /* through a wall, and off one: 102.15 further, 0.3 s */
    void *w = material(0.2f, 0.75f);
    CALL(s, SRC_SetDistanceModelScale, F(0));
    at(s, 0.3f, 0.2f, 10); once(s, 1500, "10 away, no distance");
    CALL(g_geom, GEOM_BindMaterial, P(w)); square(5, 4, 4); once(s, 1500, "through a wall"); CALL(g_root, ROOT_Clear);
    panel(51.573f, 0, 0, 0, 200, 4);
    for (int k = 0; k < 4; k++) once(c, 1000, "click, a wall on the right");
    CALL(g_root, ROOT_Clear); panel(-51.573f, 0, 0, 0, 200, 4);
    for (int k = 0; k < 4; k++) once(c, 1000, "click, a wall on the left");
    CALL(g_root, ROOT_Clear);
    for (int k = 0; k < 3; k++) once(c, 500, "click ahead");
    CALL(w, 2); CALL(c, 2); CALL(s, 2);
    CALL(g_root, ROOT_SetOutputMode, D(om[0]), D(om[1]), D(om[2]));
}
/* ---- what the echoes need: whether there are any, by DLL and by what Init is asked for, then the echoes themselves */
static void close_a3d(void)
{
    if (g_geom) CALL(g_geom, 2);
    if (g_lst) CALL(g_lst, 2);
    if (g_root) CALL(g_root, 2);
    g_geom = g_lst = g_root = NULL;
}
static void features(void)
{
    static const DWORD ask[] = { 2, 0x42, 0xc2, 0x482, 0x4c2 };
    for (int k = 0; k < 5; k++) {
        DWORD c[16] = { 36 };
        HRESULT hr = open_a3d(NULL, &I_A3d4, &g_root);
        if (!k) {                       /* (one of the two per run: a second DLL of the same name could be the first again) */
            char path[MAX_PATH] = "none";
            HMODULE h = GetModuleHandleA("a3dapi.dll");
            if (h) GetModuleFileNameA(h, path, MAX_PATH);
            printf("%s: %s\n", g_system ? "registered" : "beside", path);
        }
        printf("asked for %lx: made %08lx", ask[k], hr);
        if (SUCCEEDED(hr) && g_root) {
            hr = CALL(g_root, ROOT_Init, P(NULL), D(ask[k]), D(0));
            CALL(g_root, ROOT_SetCooperativeLevel, P(g_w), D(1));
            printf(", Init %08lx, reflections %ld, occlusions %ld, caps", hr, CALL(g_root, ROOT_IsFeatureAvailable, D(2)), CALL(g_root, ROOT_IsFeatureAvailable, D(0x40)));
            CALL(g_root, ROOT_GetHardwareCaps, P(c));
            for (int j = 0; j < 9; j++) printf(" %lx", c[j]);
        }
        printf("\n"); fflush(stdout);
        close_a3d();
    }
}
/* a click 600 ms into 1.2 s of silence: an echo's own voice fades in, and has to be there before it */
static void *g_mat;
static void back(void *c, const char *what) { char t[80]; sprintf(t, "echo, %s", what); once(c, 1500, t); }
static void wall(float x, float y, float z, int across)
{
    CALL(g_root, ROOT_Clear); CALL(g_geom, GEOM_BindMaterial, P(g_mat)); panel(x, y, z, across, 200, 4);
}
static void echoes(void)
{
    static const float eq[] = { 1, 0.98f, 0.95f, 0.9f, 0.85f, 0.8f, 0.75f, 0.7f, 0.6f, 0.5f, 0.4f, 0.3f, 0.2f, 0.1f, 0 },
        far_[] = { 1, 1.25f, 1.5f, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 99 };
    static const float refl[][2] = { { 1, 1 }, { 0.5f, 0.5f }, { 1, 0.75f }, { 1, 0.5f }, { 1, 0.25f }, { 1, 0.1f }, { 1, 0 } };
    static const struct { float x, y, z; int across; const char *n; } to[] = { { -5, 0, 0, 0, "left" }, { 0, 0, -5, 2, "behind" },
        { 0, 0, 5, 2, "ahead" }, { 0, 5, 0, 1, "above" }, { 2, 0, 0, 0, "right, 2" }, { 10, 0, 0, 0, "right, 10" }, { 30, 0, 0, 0, "right, 30" }, { 51.573f, 0, 0, 0, "right, 51.573" } };
    char t[64];
    g_features = 0x4c2;
    if (FAILED(open_a3d(NULL, &I_A3d4, &g_root)) || !g_root || !walls_on(1)) { printf("not made\n"); close_a3d(); return; }
    const DWORD there = CALL(g_root, ROOT_IsFeatureAvailable, D(2));
    printf("reflections %ld\n", there); fflush(stdout);
    CALL(g_root, ROOT_SetOutputMode, D(1), D(1), D(1));
    CALL(g_geom, GEOM_Enable, D(2)); CALL(g_root, ROOT_SetMaxReflectionDelayTime, F(2));
    void *c = sound(0, 1200), *s = sound(1, 500);
    if (!c || !s) { printf("no source\n"); close_a3d(); return; }
    /* the tone by Eq and by distance, which walls set as well */
    CALL(s, SRC_SetDistanceModelScale, F(0)); at(s, 0, 0, 1);
    for (int k = 0; k < 15; k++) { CALL(s, SRC_SetEq, F(eq[k])); sprintf(t, "Eq %.2f", eq[k]); once(s, 800, t); }
    CALL(s, SRC_SetEq, F(1)); CALL(s, SRC_SetDistanceModelScale, F(1));
    for (int k = 0; k < 15; k++) { at(s, 0, 0, far_[k]); sprintf(t, "%g ahead", far_[k]); once(s, 800, t); }
    if (there) {
        at(c, 0, 0, 1);
        CALL(g_geom, GEOM_NewMaterial, P(&g_mat)); CALL(g_mat, MAT_SetTransmittance, F(0), F(0));
        for (int k = 0; k < 7; k++) {
            CALL(g_mat, MAT_SetReflectance, F(refl[k][0]), F(refl[k][1])); wall(5, 0, 0, 0);
            sprintf(t, "a wall 5 to the right that gives back %g %g", refl[k][0], refl[k][1]); back(c, t);
        }
        CALL(g_mat, MAT_SetReflectance, F(1), F(1));
        for (int k = 0; k < 8; k++) { wall(to[k].x, to[k].y, to[k].z, to[k].across); back(c, to[k].n); }
        wall(5, 0, 0, 0);
        at(c, 0, 0, 4); back(c, "right, 5, the sound 4 ahead"); at(c, 4, 0, 0); back(c, "right, 5, the sound 4 to the right");
        at(c, -4, 0, 0); back(c, "right, 5, the sound 4 to the left"); at(c, 0, 0, 1);
        CALL(g_geom, GEOM_SetReflectionGainScale, F(0.5f)); back(c, "right, 5, half as loud"); CALL(g_geom, GEOM_SetReflectionGainScale, F(1));
        CALL(g_geom, GEOM_SetReflectionDelayScale, F(2)); back(c, "right, 5, twice as late"); CALL(g_geom, GEOM_SetReflectionDelayScale, F(1));
        CALL(c, SRC_SetEq, F(0.5f)); back(c, "right, 5, Eq 0.5"); CALL(c, SRC_SetEq, F(1));
        CALL(g_root, ROOT_Clear); CALL(g_geom, GEOM_BindMaterial, P(g_mat)); panel(5, 0, 0, 0, 200, 4); panel(-8, 0, 0, 0, 200, 4); panel(0, 0, -12, 2, 200, 4);
        back(c, "right 5, left 8, behind 12");
        CALL(g_mat, 2);
    }
    CALL(c, 2); CALL(s, 2); close_a3d();
}
/* a wall that puts the echo of the sound at 0 0 1 `az` round (0 ahead, 90 right), `el` up and `far_` away */
static void wall_for(float az, float el, float far_)
{
    const float d = 0.017453293f, i[3] = { far_ * cosf(el * d) * sinf(az * d), far_ * sinf(el * d), far_ * cosf(el * d) * cosf(az * d) };
    float n[3] = { i[0], i[1], i[2] - 1 }, u[3], v[3];
    const float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    for (int k = 0; k < 3; k++) n[k] /= l;
    if (fabsf(n[1]) < 0.9f) { u[0] = n[2]; u[1] = 0; u[2] = -n[0]; } else { u[0] = 1; u[1] = u[2] = 0; }
    const float un = u[0] * n[0] + u[1] * n[1] + u[2] * n[2];
    for (int k = 0; k < 3; k++) u[k] -= un * n[k];
    const float ul = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
    for (int k = 0; k < 3; k++) u[k] /= ul;
    v[0] = n[1] * u[2] - n[2] * u[1]; v[1] = n[2] * u[0] - n[0] * u[2]; v[2] = n[0] * u[1] - n[1] * u[0];
    CALL(g_geom, GEOM_Begin, D(4));
    for (int k = 0; k < 4; k++) {
        const float a = k == 1 || k == 2 ? 100 : -100, b = k > 1 ? 100 : -100;
        CALL(g_geom, GEOM_Vertex3f, F(i[0] / 2 + a * u[0] + b * v[0]), F(i[1] / 2 + a * u[1] + b * v[1]), F((i[2] + 1) / 2 + a * u[2] + b * v[2]));
    }
    CALL(g_geom, GEOM_End);
}
/* a click every 50 ms, and what changes meanwhile at 500, 1200 and 1900 ms */
static void fade(void *c, const char *what, void (*set)(int step))
{
    static const DWORD when[] = { 500, 1200, 1900 };
    int step = 0;
    set(0);
    for (DWORD t0 = GetTickCount(); GetTickCount() - t0 < 300;) { CALL(g_root, ROOT_Flush); Sleep(20); }
    printf("%6lu fade, %s\n", GetTickCount(), what); fflush(stdout);
    CALL(c, SRC_Rewind); CALL(c, SRC_Play, D(1));
    const DWORD t0 = GetTickCount();
    while (GetTickCount() - t0 < 2700) {
        if (step < 3 && GetTickCount() - t0 >= when[step]) set(++step);
        CALL(g_root, ROOT_Flush); Sleep(10);
    }
    CALL(c, SRC_Stop); CALL(g_root, ROOT_Flush); Sleep(400);
}
static void clear_wall(void) { CALL(g_root, ROOT_Clear); CALL(g_geom, GEOM_BindMaterial, P(g_mat)); }
static void one_wall(int step) { clear_wall(); if (step == 1 || step == 2) wall_for(step == 1 ? 90 : -90, 0, 6); }      /* comes, goes over to the left, goes */
static void same_wall(int step) { clear_wall(); CALL(g_geom, GEOM_Tag, D(7)); if (step == 1 || step == 2) wall_for(step == 1 ? 90 : -90, 0, 6); }
static void treble(int step) { CALL(g_mat, MAT_SetReflectance, F(1), F(step == 1 ? 0.25f : 1)); clear_wall(); wall_for(90, 0, 6); }
static void between(int step) { clear_wall(); if (step & 1) panel(0, 0, 0.5f, 2, 50, 4); }                             /* the sound itself */
static void angles(void)
{
    static const float way[][3] = { { 0, 0, 3 }, { 15, 0, 3 }, { 30, 0, 3 }, { 45, 0, 3 }, { 60, 0, 3 }, { 75, 0, 3 }, { 90, 0, 3 }, { 105, 0, 3 }, { 120, 0, 3 },
        { 135, 0, 3 }, { 150, 0, 3 }, { 165, 0, 3 }, { 180, 0, 3 }, { -45, 0, 3 }, { -90, 0, 3 }, { -135, 0, 3 }, { 0, 45, 3 }, { 0, 80, 3 }, { 0, -45, 3 },
        { 90, 30, 3 }, { 90, 60, 3 }, { 90, -45, 3 }, { 90, 0, 1.75f }, { 90, 0, 6 }, { 90, 0, 12 }, { 90, 0, 24 }, { 0, 0, 12 }, { 0, 0, 24 } };
    char t[64];
    g_features = 0x4c2;
    if (FAILED(open_a3d(NULL, &I_A3d4, &g_root)) || !g_root || !walls_on(1)) { printf("not made\n"); close_a3d(); return; }
    printf("reflections %ld\n", CALL(g_root, ROOT_IsFeatureAvailable, D(2))); fflush(stdout);
    CALL(g_root, ROOT_SetOutputMode, D(1), D(1), D(1));
    CALL(g_geom, GEOM_Enable, D(2)); CALL(g_root, ROOT_SetMaxReflectionDelayTime, F(2));
    void *c = sound(0, 1200), *m = sound(2, 1000);
    if (!c || !m) { printf("no source\n"); close_a3d(); return; }
    CALL(g_geom, GEOM_NewMaterial, P(&g_mat));
    CALL(g_mat, MAT_SetReflectance, F(1), F(1)); CALL(g_mat, MAT_SetTransmittance, F(0), F(0));
    at(c, 0, 0, 1); at(m, 0, 0, 1);
    clear_wall(); back(c, "none");
    for (int k = 0; k < (int)(sizeof(way) / sizeof(way[0])); k++) {
        clear_wall(); wall_for(way[k][0], way[k][1], way[k][2]);
        sprintf(t, "%g round, %g up, %g away", way[k][0], way[k][1], way[k][2]); back(c, t);
    }
    for (int k = 0; k < 2; k++) {                   /* three walls, told apart by a Tag or not */
        clear_wall();
        for (int j = 0; j < 3; j++) { CALL(g_geom, GEOM_Tag, D(k ? 11 + j : 0)); wall_for(j ? j == 1 ? -90 : 180 : 90, 0, 3 + 2 * j); }
        CALL(g_geom, GEOM_Tag, D(0));
        back(c, k ? "three walls with a Tag" : "three walls without");
    }
    fade(m, "a wall comes right, goes left, goes", one_wall);
    fade(m, "the same with a Tag", same_wall);
    CALL(g_geom, GEOM_Tag, D(0));
    fade(m, "a wall's treble less, back", treble);
    CALL(g_mat, MAT_SetReflectance, F(0), F(0)); CALL(g_mat, MAT_SetTransmittance, F(0.2f), F(0.75f));
    fade(m, "a wall between, none, one", between);
    CALL(g_mat, 2); CALL(c, 2); CALL(m, 2); close_a3d();
}
/* ---- what the manual says */
static float number(void *o, int m) { float v = -9; CALL(o, m, P(&v)); return v; }
static void flushes(int ms) { for (const DWORD t0 = GetTickCount(); GetTickCount() - t0 < (DWORD)ms; Sleep(10)) CALL(g_root, ROOT_Flush); }
/* how long until each event comes, up to `ms`; -1 not at all */
static void wait_for(const char *what, HANDLE *ev, int n, int ms)
{
    int at_[4] = { -1, -1, -1, -1 };
    const DWORD t0 = GetTickCount();
    while (GetTickCount() - t0 < (DWORD)ms) {
        for (int k = 0; k < n; k++) if (at_[k] < 0 && WaitForSingleObject(ev[k], 0) == WAIT_OBJECT_0) at_[k] = GetTickCount() - t0;
        CALL(g_root, ROOT_Flush); Sleep(5);
    }
    printf("  %s:", what);
    for (int k = 0; k < n; k++) if (at_[k] < 0) printf(" never"); else printf(" %d", (at_[k] + 50) / 100);
    printf(" (tenths of a second)\n"); fflush(stdout);
}
static void manual_answers(void)
{
    void *s, *q = NULL, *m = NULL, *u = NULL;
    float a, b, v[2] = { 0.5f, 0.25f }, three[3] = { 1, 1, 1 }; DWORD n = 99, st = 99;
    HRESULT hr;
    printf("-- the root\n");
    hr = CALL(g_root, 0, P(&I_A3d5), P(&u)); printf("  IA3d5: %08lx\n", hr);
    if (SUCCEEDED(hr) && u) CALL(u, 2);
    DW(g_root, ROOT_GetNumFallbackSources); T(g_root, ROOT_SetNumFallbackSources, D(65)); DW(g_root, ROOT_GetNumFallbackSources);
    FL(g_root, ROOT_GetHFAbsorbFactor, 1); T(g_root, ROOT_SetHFAbsorbFactor, F(3)); FL(g_root, ROOT_GetHFAbsorbFactor, 1); T(g_root, ROOT_SetHFAbsorbFactor, F(1));
    T(g_root, ROOT_SetResourceManagerMode, D(1)); DW(g_root, ROOT_GetResourceManagerMode); T(g_root, ROOT_RegisterVersion, D(20));

    printf("-- a source\n");
    s = sound(1, 1000);
    if (!s) { printf("none\n"); return; }
    FL(s, SRC_GetCone, 3); FL(s, SRC_GetPriority, 1); DW(s, SRC_GetRenderMode); DW(s, SRC_GetType);
    T(s, SRC_SetDopplerScale, F(-1)); FL(s, SRC_GetDopplerScale, 1); CALL(s, SRC_SetDopplerScale, F(1));
    T(s, SRC_Play, D(5)); T(s, SRC_SetCone, F(0), F(0), F(0)); FL(s, SRC_GetCone, 3); T(s, SRC_SetCone, F(90), F(60), F(0.5f)); FL(s, SRC_GetCone, 3); CALL(s, SRC_SetCone, F(0), F(0), F(1));
    printf("  pan of a 3D source: %08lx", CALL(s, SRC_SetPanValues, D(2), P(v))); a = b = -1; { float w[2] = { -1, -1 }; CALL(s, SRC_GetPanValues, D(2), P(w)); a = w[0]; b = w[1]; } printf(", reads %g %g\n", a, b);
    v[0] = v[1] = 1; CALL(s, SRC_SetPanValues, D(2), P(v)); printf("  one channel %08lx, three %08lx\n", CALL(s, SRC_SetPanValues, D(1), P(v)), CALL(s, SRC_SetPanValues, D(3), P(three)));
    CALL(s, SRC_GetMinMaxDistance, P(&a), P(&b), P(&n)); printf("  distance %g %g %lu", a, b, n);
    CALL(g_root, ROOT_SetUnitsPerMeter, F(10)); CALL(s, SRC_GetMinMaxDistance, P(&a), P(&b), P(&n)); printf(", with 10 to the metre %g %g %lu", a, b, n);
    CALL(s, SRC_SetMinMaxDistance, F(3), F(70), D(0)); CALL(g_root, ROOT_SetUnitsPerMeter, F(1)); CALL(s, SRC_GetMinMaxDistance, P(&a), P(&b), P(&n)); printf(", 3 70 set, then 1 to the metre: %g %g %lu\n", a, b, n);
    CALL(s, SRC_SetMinMaxDistance, F(1), F(5000), D(0));

    printf("-- audibility and occlusion, of one behind a wall\n");
    CALL(g_geom, GEOM_NewMaterial, P(&m)); CALL(m, MAT_SetTransmittance, F(0.2f), F(0.75f)); CALL(g_geom, GEOM_BindMaterial, P(m));
    at(s, 0.3f, 0.2f, 10); square(5, 4, 4);
#define HOW(what) do { CALL(s, SRC_GetStatus, P(&st)); printf("  %s: %.3f %.3f, status %lx\n", what, number(s, SRC_GetAudibility), number(s, SRC_GetOcclusionFactor), st); fflush(stdout); } while (0)
    HOW("not played"); flushes(100); HOW("not played, after a Flush"); CALL(s, SRC_Play, D(1)); HOW("Play, no Flush yet"); flushes(700); HOW("playing");
    CALL(s, SRC_Stop); HOW("Stop, no Flush yet"); flushes(100); HOW("stopped"); CALL(s, SRC_Rewind); CALL(s, SRC_Play, D(0)); flushes(1500); HOW("played to its end");
    CALL(g_root, ROOT_Clear);

    printf("-- render modes\n");
    at(s, 1, 0, 0);
    static const DWORD rm[] = { 0x2c, 0x20, 0, 0x21, 1, 0xd, 0xc };
    for (int k = 0; k < 7; k++) {
        hr = CALL(s, SRC_SetRenderMode, D(rm[k])); CALL(s, SRC_GetRenderMode, P(&n)); printf("  %lx: %08lx, reads %lx", rm[k], hr, n);
        printf(", then SetPosition %08lx, SetEq %08lx, SetPanValues %08lx, SetGain %08lx\n", CALL(s, SRC_SetPosition3f, F(1), F(0), F(0)), CALL(s, SRC_SetEq, F(1)), CALL(s, SRC_SetPanValues, D(2), P(v)), CALL(s, SRC_SetGain, F(1)));
    }

    printf("-- events\n");
    HANDLE ev[4];
    for (int k = 0; k < 4; k++) ev[k] = CreateEventA(NULL, FALSE, FALSE, NULL);
    printf("  set %08lx, the end %08lx, beyond it %08lx\n", CALL(s, SRC_SetWaveEvent, D(28800), P(ev[0])), CALL(s, SRC_SetWaveEvent, D(0xffffffff), P(ev[1])), CALL(s, SRC_SetWaveEvent, D(200000), P(ev[2])));
    CALL(s, SRC_Rewind); CALL(s, SRC_Play, D(0)); wait_for("once: at 0.3 s, the end, beyond", ev, 3, 1600);
    CALL(s, SRC_Rewind); CALL(s, SRC_Play, D(1)); wait_for("looping", ev, 3, 1600);
    printf("  set while it plays, at 0.6 s: %08lx\n", CALL(s, SRC_SetWaveEvent, D(57600), P(ev[3]))); wait_for("and then: at 0.3 s, the end, beyond, 0.6 s", ev, 4, 1200);
    CALL(s, SRC_Stop); wait_for("Stop", ev, 4, 300);
    printf("  the same place again %08lx, none %08lx\n", CALL(s, SRC_SetWaveEvent, D(28800), P(ev[3])), CALL(s, SRC_SetWaveEvent, D(57600), P(NULL)));
    CALL(s, SRC_Rewind); CALL(s, SRC_Play, D(0)); wait_for("at 0.3 s first, the end, beyond, at 0.3 s now", ev, 4, 1600);
    hr = CALL(g_root, ROOT_DuplicateSource, P(s), P(&q)); printf("  a copy %08lx\n", hr);
    if (SUCCEEDED(hr) && q) { CALL(q, SRC_Play, D(0)); wait_for("the copy's", ev, 4, 1600); CALL(q, 2); }
    printf("  cleared %08lx\n", CALL(s, SRC_ClearWaveEvents)); CALL(s, SRC_Rewind); CALL(s, SRC_Play, D(0)); wait_for("none left", ev, 4, 1600);
    for (int k = 0; k < 4; k++) CloseHandle(ev[k]);

    printf("-- materials\n");
    for (int k = -1; k < 26; k++) {
        float g[4] = { -1, -1, -1, -1 };
        if (k >= 0) { hr = CALL(m, MAT_SelectPreset, D(k)); if (k < 2 || SUCCEEDED(hr)) printf("  preset %d: %08lx,", k, hr); }
        CALL(m, MAT_GetReflectance, P(&g[0]), P(&g[1])); CALL(m, MAT_GetTransmittance, P(&g[2]), P(&g[3]));
        if (k < 2 || SUCCEEDED(hr)) printf("  back %g %g, through %g %g\n", g[0], g[1], g[2], g[3]);
    }
    n = 99; hr = CALL(m, MAT_GetClosestPreset, P(&n)); printf("  the closest %08lx %lu\n", hr, n);
    u = NULL; hr = CALL(m, MAT_Duplicate, P(&u)); printf("  a copy %08lx\n", hr); if (SUCCEEDED(hr) && u) CALL(u, 2);
    CALL(m, 2); CALL(s, 2);
}
static void manual_sounds(void)
{
    void *s = sound(1, 500), *c = sound(0, 1200), *l = NULL, *e = NULL;
    float half[2] = { 1, 0.5f }, one[2] = { 1, 1 };
    if (!s || !c) { printf("no source\n"); return; }
    /* where it is, how loud, how dull: each against the first */
#define HEAR(what) once(s, 800, what)
    at(s, 0, 0, 1); HEAR("1 ahead");
    CALL(s, SRC_SetOrientation6f, F(0), F(0), F(1), F(0), F(1), F(0));
    CALL(s, SRC_SetCone, F(60), F(90), F(0.1f)); HEAR("facing away, a cone of 60 90 0.1");
    CALL(s, SRC_SetCone, F(0), F(0), F(0.1f)); HEAR("facing away, a cone of 0 0 0.1");
    CALL(s, SRC_SetCone, F(0), F(1), F(0.1f)); HEAR("facing away, a cone of 0 1 0.1"); CALL(s, SRC_SetCone, F(0), F(0), F(1));
    at(s, 8, 0, 0); HEAR("8 to the right");
    CALL(s, SRC_SetEq, F(0.3f)); HEAR("8 to the right, Eq 0.3"); CALL(s, SRC_SetEq, F(1));
    CALL(s, SRC_SetRenderMode, D(1)); HEAR("mono, 8 to the right"); CALL(s, SRC_SetEq, F(0.3f)); HEAR("mono, 8 to the right, Eq 0.3"); CALL(s, SRC_SetEq, F(1));
    CALL(g_root, ROOT_SetEq, F(0.3f)); HEAR("mono, 8 to the right, all of it Eq 0.3"); CALL(g_root, ROOT_SetEq, F(1));
    CALL(s, SRC_SetRenderMode, D(0x20)); HEAR("native from 3D"); CALL(s, SRC_SetEq, F(0.3f)); HEAR("native from 3D, Eq 0.3"); CALL(s, SRC_SetEq, F(1));
    CALL(g_root, ROOT_SetEq, F(0.3f)); HEAR("native from 3D, all of it Eq 0.3"); CALL(g_root, ROOT_SetEq, F(1));
    CALL(s, SRC_SetPanValues, D(2), P(half)); HEAR("native from 3D, pan 1 0.5"); CALL(s, SRC_SetPanValues, D(2), P(one));
    CALL(s, SRC_SetRenderMode, D(0xc)); HEAR("3D again, 8 to the right");
    void *t = NULL; short *p; DWORD n, x = 1; WAVEFORMATEX f = { WAVE_FORMAT_PCM, 1, 48000, 96000, 2, 16, 0 };
    CALL(g_root, ROOT_NewSource, D(1), P(&t));
    if (t) {
        CALL(t, SRC_SetWaveFormat, P(&f)); CALL(t, SRC_AllocateWaveData, D(48000));
        p = lock_all(t, &n);
        if (p) { for (DWORD k = 0; k < n / 2; k++) { x = x * 1664525u + 1013904223u; p[k] = (short)((int)(x >> 16) - 32768) / 4; } CALL(t, SRC_Unlock, P(p), D(n), P(NULL), D(0)); }
        at(t, 8, 0, 0); once(t, 800, "made native, 8 to the right"); CALL(t, SRC_SetRenderMode, D(0xc)); once(t, 800, "3D from native, 8 to the right"); CALL(t, 2);
    }
    f.nChannels = 2; f.nBlockAlign = 4; f.nAvgBytesPerSec = 192000; t = NULL; x = 1;
    CALL(g_root, ROOT_NewSource, D(0), P(&t));
    if (t) {                                        /* noise on the left, nothing on the right */
        CALL(t, SRC_SetWaveFormat, P(&f)); printf("  stereo: %08lx\n", CALL(t, SRC_AllocateWaveData, D(96000)));
        p = lock_all(t, &n);
        if (p) { for (DWORD k = 0; k < n / 4; k++) { x = x * 1664525u + 1013904223u; p[2 * k] = (short)((int)(x >> 16) - 32768) / 4; p[2 * k + 1] = 0; } CALL(t, SRC_Unlock, P(p), D(n), P(NULL), D(0)); }
        at(t, 0, 0, 1); once(t, 800, "stereo, only its left, 1 ahead"); CALL(t, SRC_SetRenderMode, D(0x20)); once(t, 800, "stereo, only its left, native"); CALL(t, 2);
    }
    at(s, 8, 0, 0);
    CALL(g_root, ROOT_SetHFAbsorbFactor, F(3)); HEAR("8 to the right, absorb 3"); CALL(g_root, ROOT_SetHFAbsorbFactor, F(1));
    CALL(g_root, ROOT_SetUnitsPerMeter, F(10)); HEAR("8 to the right, 10 to the metre");
    static const float near_[] = { 0.05f, 0.1f, 0.3f, 0.6f, 0.8f };
    char w[64];
    for (int k = 0; k < 5; k++) { at(s, near_[k], 0, 0); sprintf(w, "%g to the right, 10 to the metre", near_[k]); HEAR(w); }
    CALL(g_root, ROOT_SetUnitsPerMeter, F(1));
    static const float nearer[] = { 0.02f, 0.03f, 0.06f, 0.08f };
    for (int k = 0; k < 4; k++) { at(s, nearer[k], 0, 0); sprintf(w, "%g to the right", nearer[k]); HEAR(w); }

    /* what a wall lets through, and what a list keeps of a material */
    void *thin = NULL, *thick = NULL;
    CALL(g_geom, GEOM_NewMaterial, P(&thin)); CALL(thin, MAT_SetTransmittance, F(0.5f), F(1)); CALL(thin, MAT_SetReflectance, F(1), F(1));
    CALL(g_geom, GEOM_NewMaterial, P(&thick)); CALL(thick, MAT_SetTransmittance, F(0.5f), F(0)); CALL(thick, MAT_SetReflectance, F(1), F(0));
    CALL(s, SRC_SetDistanceModelScale, F(0)); at(s, 0.3f, 0.2f, 10); HEAR("10 ahead, no distance");
#define WALL(what) do { flushes(700); HEAR(what); CALL(g_root, ROOT_Clear); } while (0)
    CALL(g_geom, GEOM_BindMaterial, P(thin)); square(5, 4, 4); WALL("through a wall of 0.5 1");
    CALL(g_geom, GEOM_BindMaterial, P(thick)); square(5, 4, 4); WALL("through a wall of 0.5 0");
    CALL(g_geom, GEOM_NewList, P(&l));
    if (l) {
        CALL(g_geom, GEOM_BindMaterial, P(thin)); CALL(l, LIST_Begin); square(5, 4, 4); CALL(l, LIST_End);
        CALL(g_geom, GEOM_BindMaterial, P(thin)); CALL(l, LIST_Call); WALL("a list, 0.5 1 bound as it was made and as it is called");
        CALL(g_geom, GEOM_BindMaterial, P(thick)); CALL(l, LIST_Call); WALL("a list, 0.5 1 bound as it was made, 0.5 0 as it is called");
        CALL(l, 2);
    }
    CALL(g_geom, GEOM_BindMaterial, P(thin)); CALL(g_geom, GEOM_SetPolygonBloatFactor, F(4)); panel(3, 0, 5, 2, 1, 4); WALL("a wall beside the way, bloat 4");
    CALL(g_geom, GEOM_SetPolygonBloatFactor, F(1)); panel(3, 0, 5, 2, 1, 4); WALL("a wall beside the way, bloat 1");

    /* echoes: of a mono source, of one that is not to have any, without a Tag */
    at(c, 0, 0, 1);
    CALL(g_geom, GEOM_NewMaterial, P(&e)); CALL(e, MAT_SetReflectance, F(1), F(1)); CALL(e, MAT_SetTransmittance, F(0), F(0));
    static const struct { DWORD mode; const char *n; } em[] = { { 0xc, "3D" }, { 0xd, "mono" }, { 0x2c, "native" }, { 8, "3D without them" }, { 0xc, "3D again" } };
    for (int k = 0; k < 5; k++) {
        CALL(c, SRC_SetRenderMode, D(em[k].mode)); CALL(g_root, ROOT_Clear); CALL(g_geom, GEOM_BindMaterial, P(e)); wall_for(90, 0, 6); back(c, em[k].n);
    }
    CALL(c, SRC_SetGain, F(0.5f)); back(c, "3D, its gain 0.5"); CALL(c, SRC_SetGain, F(1));
    CALL(c, SRC_SetCone, F(60), F(90), F(0.1f)); CALL(c, SRC_SetOrientation6f, F(0), F(0), F(1), F(0), F(1), F(0)); back(c, "3D, a cone of 60 90 0.1 that faces away");
    CALL(c, SRC_SetCone, F(0), F(0), F(1));
    /* "geometric reverb will automatically be enabled for any title that uses reflections" (3.0's manual): a tail after the six echoes? */
    CALL(e, MAT_SetReflectance, F(0.9f), F(0.9f));
    for (int k = 0; k < 2; k++) {
        static const float half_[2][3] = { { 5, 2, 5 }, { 25, 10, 25 } };
        CALL(g_root, ROOT_Clear); CALL(g_geom, GEOM_BindMaterial, P(e));
        for (int j = 0; j < 6; j++) panel(j / 2 ? 0 : half_[k][0] * (j & 1 ? 1 : -1), j / 2 == 1 ? half_[k][1] * (j & 1 ? 1 : -1) : 0, j / 2 == 2 ? half_[k][2] * (j & 1 ? 1 : -1) : 0, j / 2, 60, 4);
        flushes(1000); back(c, k ? "a room of 50 20 50" : "a room of 10 4 10"); flushes(1000);
    }
    CALL(e, 2); CALL(thin, 2); CALL(thick, 2); CALL(s, 2); CALL(c, 2);
}
static void manual(BOOL quiet)
{
    g_features = 0x4c2;
    if (FAILED(open_a3d(NULL, &I_A3d4, &g_root)) || !g_root || !walls_on(1)) { printf("not made\n"); close_a3d(); return; }
    CALL(g_geom, GEOM_Enable, D(2)); CALL(g_root, ROOT_SetMaxReflectionDelayTime, F(2)); CALL(g_root, ROOT_SetOutputMode, D(1), D(1), D(1));
    manual_answers();
    if (!quiet) { printf("-- to be heard\n"); manual_sounds(); }
    close_a3d();
}
#define SAY(what, is) do { const BOOL y_ = (is); printf("  %s: %s\n", what, y_ ? "yes" : "NO"); bad += !y_; } while (0)
/* 3D to native and back: the same data all along, whoever has it, and a sound that ends once */
static void switched(void)
{
    int bad = 0;
    if (!walls_on(1)) { printf("not made\n"); return; }
    void *s = sound(1, 500), *copy = NULL;
    DWORD n = 0, m = 0;
    short *p = s ? lock_all(s, &n) : NULL;
    if (!p) { printf("no source\n"); return; }
    CALL(s, SRC_SetRenderMode, D(0x20)); CALL(g_root, ROOT_Flush);
    void *others[8];
    for (int k = 0; k < 8; k++) { others[k] = malloc(n); memset(others[k], 0, n); }     /* (that would take the place of what was let go) */
    for (DWORD k = 0; k < n / 2; k++) p[k] = (short)k;
    int hurt = 0;
    for (int k = 0; k < 8; k++) { for (DWORD j = 0; j < n; j += 2) hurt |= ((char *)others[k])[j]; free(others[k]); }
    CALL(s, SRC_Unlock, P(p), D(n), P(NULL), D(0));
    short *q = lock_all(s, &m);
    int same = q && m == n;
    for (DWORD k = 0; same && k < n / 2; k++) same = q[k] == (short)k;
    if (q) CALL(s, SRC_Unlock, P(q), D(m), P(NULL), D(0));
    SAY("written while it is locked and switched, and there", same && !hurt);

    CALL(g_root, ROOT_DuplicateSource, P(s), P(&copy));
    CALL(s, SRC_SetRenderMode, D(0xc)); CALL(g_root, ROOT_Flush);
    if ((p = lock_all(s, &n))) { p[100] = 12345; CALL(s, SRC_Unlock, P(p), D(n), P(NULL), D(0)); }
    q = copy ? lock_all(copy, &m) : NULL;
    SAY("a copy goes on sharing its data", q && q[100] == 12345);
    if (q) CALL(copy, SRC_Unlock, P(q), D(m), P(NULL), D(0));
    if (copy) CALL(copy, 2);
    CALL(s, 2);

    HANDLE end = CreateEventA(NULL, FALSE, FALSE, NULL);
    int twice = 0, never = 0;
    s = sound(1, 50);
    CALL(s, SRC_SetWaveEvent, D(0xffffffff), P(end));
    for (int k = 0; k < 60; k++) {              /* (switched at every Flush, up to and past its end) */
        int ends = 0;
        CALL(s, SRC_Rewind); CALL(s, SRC_Play, D(0));
        const DWORD t0 = GetTickCount();
        for (int j = 0; GetTickCount() - t0 < 150; j++) { CALL(s, SRC_SetRenderMode, D(j & 1 ? 0xc : 0x20)); CALL(g_root, ROOT_Flush); ends += WaitForSingleObject(end, 1) == WAIT_OBJECT_0; }
        twice += ends > 1; never += !ends;
    }
    if (twice || never) printf("  (of 60: %d ended twice, %d never)\n", twice, never);
    SAY("a sound switched all the time ends once", !twice && !never);
    CALL(s, 2);
    /* and its events come, those just before the end of a mix (10 ms) too: what is heard of a sound at another rate than
     * the output's is a little behind what is mixed */
    static WAVEFORMATEX low = { WAVE_FORMAT_PCM, 1, 22050, 44100, 2, 16, 0 };
    HANDLE mark[9];
    int lost = 0;
    s = NULL;
    CALL(g_root, ROOT_NewSource, D(0), P(&s)); CALL(s, SRC_SetWaveFormat, P(&low)); CALL(s, SRC_AllocateWaveData, D(4410));
    for (int k = 0; k < 9; k++) { mark[k] = CreateEventA(NULL, TRUE, FALSE, NULL); CALL(s, SRC_SetWaveEvent, D(2 * (441 * (k + 1) / 2 - 5)), P(mark[k])); }
    for (int k = 0; k < 20; k++) {
        CALL(s, SRC_Rewind); CALL(s, SRC_Play, D(0)); CALL(g_root, ROOT_Flush);
        const DWORD t0 = GetTickCount();
        for (int j = 0; GetTickCount() - t0 < 220; j++) { CALL(s, SRC_SetRenderMode, D(j & 1 ? 0xc : 0x20)); CALL(g_root, ROOT_Flush); Sleep(5); }
        for (int j = 0; j < 9; j++) { lost += WaitForSingleObject(mark[j], 0) != WAIT_OBJECT_0; ResetEvent(mark[j]); }
    }
    if (lost) printf("  (of 180: %d never came)\n", lost);
    SAY("and its events come", !lost);
    for (int k = 0; k < 9; k++) CloseHandle(mark[k]);
    CALL(s, 2); CloseHandle(end);

    /* as the SDK's A3dInitialize has both of Aureal's DLLs do: DirectMusic's classes are not to become theirs */
    static const char loader[] = "CLSID\\{D2AC2892-B39B-11D1-8704-00600893B1BD}\\InprocServer32";
    char was[MAX_PATH] = "", is[MAX_PATH] = "";
    LONG l = sizeof(was);
    RegQueryValueA(HKEY_CLASSES_ROOT, loader, was, &l);
    CopyFileA("dsound.dll", "a3dapi.dll", FALSE);
    HMODULE h = LoadLibraryA("a3dapi.dll");
    HRESULT (WINAPI *reg)(void) = h ? (void *)GetProcAddress(h, "DllRegisterServer") : NULL;
    const HRESULT hr = reg ? reg() : E_FAIL;
    l = sizeof(is);
    RegQueryValueA(HKEY_CLASSES_ROOT, loader, is, &l);
    SAY("registered as a3dapi.dll, DirectMusic is as it was", hr == S_OK && !strcmp(was, is));
    if (strcmp(was, is)) RegSetValueA(HKEY_CLASSES_ROOT, loader, REG_SZ, was, 0);
    printf("%s\n", bad ? "FAILED" : "ok");
}
static void about(void)
{
    static const char *const names[] = { "a3d.dll", "a3dapi.dll", "dsound.dll", "ddraw.dll", "a3dapi.dll" };
    OSVERSIONINFOA v = { .dwOSVersionInfoSize = sizeof(v) };
    SYSTEM_INFO si;
    char dir[MAX_PATH], path[MAX_PATH + 16];
    GetVersionExA(&v); GetSystemInfo(&si); GetSystemDirectoryA(dir, MAX_PATH);
    printf("Windows %lu.%lu.%lu %s, platform %lu, processor %lu level %u revision %x\n", v.dwMajorVersion, v.dwMinorVersion,
           v.dwBuildNumber & 0xffff, v.szCSDVersion, v.dwPlatformId, si.dwProcessorType, si.wProcessorLevel, si.wProcessorRevision);
    for (int k = 0; k < 5; k++) {              /* (the last: the one here) */
        VS_FIXEDFILEINFO *fi = NULL; UINT len = 0; DWORD h;
        sprintf(path, "%s\\%s", k == 4 ? "." : dir, names[k]);
        const DWORD n = GetFileVersionInfoSizeA(path, &h);
        void *m = n ? malloc(n) : NULL;
        if (m && GetFileVersionInfoA(path, 0, n, m) && VerQueryValueA(m, "\\", (void **)&fi, &len) && fi)
            printf("%s %u.%u.%u.%u\n", path, HIWORD(fi->dwFileVersionMS), LOWORD(fi->dwFileVersionMS), HIWORD(fi->dwFileVersionLS), LOWORD(fi->dwFileVersionLS));
        else printf("%s: none (%lu)\n", path, GetLastError());
        free(m);
    }
    static const char *const cls[] = { "CLSID\\{D8F1EEE0-F634-11cf-8700-00A0245D918B}\\InprocServer32", "CLSID\\{92FA2C24-253C-11D2-90FB-006008A1F441}\\InprocServer32" };
    for (int k = 0; k < 2; k++) {
        LONG n = sizeof(path);
        printf("registered for A3D %d: %s\n", k + 1, RegQueryValueA(HKEY_CLASSES_ROOT, cls[k], path, &n) ? "nothing" : path);
    }
    for (int k = 0; k < 32; k++) {              /* Windows 98's sound drivers */
        static const char *const what[] = { "DriverDesc", "ProviderName", "DriverVersion", "DriverDate", "InfPath", "Driver" };
        HKEY h1;
        sprintf(path, "System\\CurrentControlSet\\Services\\Class\\MEDIA\\%04d", k);
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &h1)) continue;
        printf("driver %04d:", k);
        for (int j = 0; j < 6; j++) {
            char v[200] = ""; DWORD n = sizeof(v) - 1, type = 0;
            if (!RegQueryValueExA(h1, what[j], NULL, &type, (BYTE *)v, &n) && type == REG_SZ) printf(" %s %s;", what[j], v);
        }
        printf("\n");
        RegCloseKey(h1);
    }
    WIN32_FIND_DATAA fd;
    sprintf(path, "%s\\au*.*", dir);
    HANDLE ff = FindFirstFileA(path, &fd);
    if (ff != INVALID_HANDLE_VALUE) {
        do {
            SYSTEMTIME t;
            FileTimeToSystemTime(&fd.ftLastWriteTime, &t);
            printf("  %s %lu bytes, %04u-%02u-%02u\n", fd.cFileName, fd.nFileSizeLow, t.wYear, t.wMonth, t.wDay);
        } while (FindNextFileA(ff, &fd));
        FindClose(ff);
    }
    for (UINT k = 0; k < waveOutGetNumDevs(); k++) {
        WAVEOUTCAPSA c;
        if (!waveOutGetDevCapsA(k, &c, sizeof(c))) printf("wave output %u: %s, %u.%u\n", k, c.szPname, HIBYTE(c.vDriverVersion), LOBYTE(c.vDriverVersion));
    }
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
    HANDLE t[2] = { thread(releaser, NULL), thread(releaser, NULL) };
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
    argc = output_to(argc, argv);
    const BOOL gal = argc > 1 && !strcmp(argv[1], "galaxy");
    const BOOL sing = argc > 1 && !strcmp(argv[1], "play");
    g_nocoop = argc > 1 && !strcmp(argv[argc - 1], "nocoop");
    const BOOL refl = argc > 1 && !strcmp(argv[1], "reflect"), click = argc > 1 && !strcmp(argv[1], "echo");
    const BOOL turn = argc > 1 && !strcmp(argv[1], "switch"), two = turn || (argc > 1 && !strcmp(argv[1], "beside")), echo2 = argc > 1 && !strncmp(argv[1], "echoes", 6), echo3 = argc > 1 && !strcmp(argv[1], "angles"), man = argc > 1 && !strcmp(argv[1], "manual"), rec = echo2 || echo3 || man || (argc > 1 && !strcmp(argv[1], "record"));
    if (argc > 1 && !strcmp(argv[1], "about")) { about(); return 0; }
    if (argc > 1 && !strcmp(argv[1], "quick")) { s_seen = TRUE; open_window(); come_to_front(); quick(); fflush(stdout); ExitProcess(0); }
    BOOL walls = FALSE;
    for (int k = 1; k < argc; k++) walls |= !strcmp(argv[k], "occlude");
    const char *dll = argc > 1 + g_nocoop + walls && !sing && !refl && !click && !two && !rec ? argv[1] : NULL;
    g_dll = dll;
    CoInitialize(NULL);
    CloseHandle(thread(watchdog, (void *)(ULONG_PTR)(rec ? 300000 : 60000)));
    if (gal) timeGetTime();                     /* (winmm.dll imported, as the game's) */
    else if (!dll) LoadLibraryA("dsound.dll");
    const BOOL quiet = man && argc > 2 && !strcmp(argv[2], "quiet");
    s_seen = rec && !quiet;
    open_window();
    if (rec && !quiet) come_to_front();
    if (man) { manual(quiet); printf("done\n"); fflush(stdout); ExitProcess(0); }
    if (echo3) { angles(); printf("done\n"); fflush(stdout); ExitProcess(0); }
    if (echo2) {
        g_system = argv[1][6] != 0;
        if (!g_system && GetFileAttributesA("a3dapi.dll") == INVALID_FILE_ATTRIBUTES) { printf("no a3dapi.dll beside this\n"); fflush(stdout); ExitProcess(0); }
        features(); echoes(); printf("done\n"); fflush(stdout); ExitProcess(0); }
    if (gal) galaxy();
    if (argc > 1 && !strcmp(argv[1], "stress")) stress(argc > 2 ? atoi(argv[2]) : 300);
    HRESULT hr = open_a3d(dll, &I_A3d4, &g_root);
    printf("made %08lx\n", hr);
    if (FAILED(hr) || !g_root) { fflush(stdout); ExitProcess(1); }     /* (a plain return never ended on Windows 98) */
    if (sing) play(argc > 2 ? atoi(argv[2]) : 8); else if (walls) occlude(); else if (refl) reflect(); else if (click) echo(); else if (turn) switched(); else if (two) beside(); else if (rec) record(); else compare();
    if (g_geom) CALL(g_geom, 2);
    if (g_lst) CALL(g_lst, 2);
    printf("released %ld\n", CALL(g_root, 2));
    if (!sing && !walls && !refl && !click && !two && !rec) { orient(dll, 0); orient(dll, 1); }
    printf("done\n");
    fflush(stdout);
    ExitProcess(0);
}
