/* dmcheck - which of Microsoft's DirectMusic this Windows has: for each of its classes the DLL that is registered, whether
 * the file is there and its version, and whether an object can be made; then whether its audio starts and what is loaded by
 * then.  Shown, and written to dmcheck.txt beside it.  Not to be run beside reAL's dsound.dll: it says so if it is */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <dmusici.h>
#include <dmplugin.h>
#include <stdio.h>
#include <string.h>

static FILE *f;
#define P(...) do { printf(__VA_ARGS__); if (f) fprintf(f, __VA_ARGS__); } while (0)
static void version(const char *path, char *out)
{
    DWORD z, n = GetFileVersionInfoSizeA(path, &z);
    VS_FIXEDFILEINFO *v;
    UINT len;
    void *b = n ? malloc(n) : NULL;
    strcpy(out, "?");
    if (b && GetFileVersionInfoA(path, 0, n, b) && VerQueryValueA(b, "\\", (void **)&v, &len))
        sprintf(out, "%u.%u.%u.%u", HIWORD(v->dwFileVersionMS), LOWORD(v->dwFileVersionMS), HIWORD(v->dwFileVersionLS), LOWORD(v->dwFileVersionLS));
    free(b);
}
static void cls(const char *name, const GUID *g)
{
    char key[128], raw[MAX_PATH] = "", path[MAX_PATH] = "", found[MAX_PATH] = "", ver[64] = "";
    LONG n = sizeof(raw);
    IUnknown *u = NULL;
    snprintf(key, sizeof(key), "CLSID\\{%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}\\InprocServer32", g->Data1, g->Data2, g->Data3,
             g->Data4[0], g->Data4[1], g->Data4[2], g->Data4[3], g->Data4[4], g->Data4[5], g->Data4[6], g->Data4[7]);
    const LONG e = RegQueryValueA(HKEY_CLASSES_ROOT, key, raw, &n);
    ExpandEnvironmentStringsA(raw, path, sizeof(path));
    const int there = !e && SearchPathA(NULL, path, NULL, sizeof(found), found, NULL);
    if (there) version(found, ver);
    HRESULT hr = CoCreateInstance(g, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&u);
    P("  %-26s made %08lx   %s%s%s\n", name, hr, e ? "not registered" : there ? found : raw, e ? "" : there ? " " : "  <-- the file is not there", ver);
    if (u) IUnknown_Release(u);
}
int main(void)
{
    static const char *const dll[] = { "dmusic", "dmsynth", "dmime", "dmstyle", "dmcompos", "dmband", "dmloader", "dmscript", "dswave", "dsdmo", "dsound" };
    char path[MAX_PATH], ver[64];
    OSVERSIONINFOA os = { sizeof(os) };
    f = fopen("dmcheck.txt", "w");
    CoInitialize(NULL);
    GetVersionExA(&os);
    P("Windows %lu.%lu.%lu %s\n", os.dwMajorVersion, os.dwMinorVersion, os.dwBuildNumber, os.szCSDVersion);
    P("classes:\n");
#define C(x) cls(#x, &CLSID_DirectMusic##x)
    cls("DirectMusic", &CLSID_DirectMusic);
    C(Loader); C(Performance); C(Segment); C(Collection); C(Synth); C(SynthSink); C(Band); C(BandTrack); C(Style); C(StyleTrack); C(Composer);
    C(ChordTrack); C(SeqTrack); C(TempoTrack); C(TimeSigTrack); C(WaveTrack); C(ParamControlTrack); C(Container); C(Script); C(AudioPathConfig);
    P("DLLs, loaded by name:\n");
    for (unsigned i = 0; i < sizeof(dll) / sizeof(*dll); i++) {
        snprintf(path, sizeof(path), "%s.dll", dll[i]);
        HMODULE m = LoadLibraryA(path);
        const DWORD e = GetLastError();
        if (!m) { P("  %-10s error %lu\n", dll[i], e); continue; }
        GetModuleFileNameA(m, path, MAX_PATH);
        version(path, ver);
        P("  %-10s %s %s%s\n", dll[i], path, ver, GetProcAddress(m, "reAL_winmm_bind") ? "  <-- this is reAL: move dmcheck.exe to another folder" : "");
    }
    IDirectMusicPerformance8 *p = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectMusicPerformance8, (void **)&p);
    P("a performance %08lx\n", hr);
    if (p) {
        hr = IDirectMusicPerformance8_InitAudio(p, NULL, NULL, GetDesktopWindow(), DMUS_APATH_SHARED_STEREOPLUSREVERB, 64, DMUS_AUDIOF_ALL, NULL);
        P("its audio (InitAudio) %08lx%s\n", hr, SUCCEEDED(hr) ? ": DirectMusic works here" : "");
        if (SUCCEEDED(hr)) IDirectMusicPerformance8_CloseDown(p);
        IDirectMusicPerformance8_Release(p);
    }
    P("done\n");
    if (f) fclose(f);
    printf("\nWritten to dmcheck.txt. Press Enter to close.\n");
    getchar();
    return 0;
}
