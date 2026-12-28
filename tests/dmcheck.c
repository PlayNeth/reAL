/* dmcheck - which of Microsoft's DirectMusic this Windows has: for each of its classes the DLL that is registered, whether
 * the file is there and its version, and whether an object can be made; then whether its audio starts and what is loaded by
 * then.  Shown, and written to dmcheck.txt beside it.  Not to be run beside reAL's dsound.dll: it says so if it is.
 * A dmtrace.dll (dmtrace/) deleted without `regsvr32 /u` leaves its classes pointing at nothing, and no game's DirectMusic
 * works: found, and undone if the user says so */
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
/* the file a class is registered to is a dmtrace.dll that isn't there */
static int is_left(HKEY classes, const char *name)
{
    char sub[128], val[MAX_PATH] = "";
    DWORD n = sizeof(val) - 1, type = 0;
    HKEY h;
    snprintf(sub, sizeof(sub), "%s\\InprocServer32", name);
    if (RegOpenKeyExA(classes, sub, 0, KEY_READ, &h)) return 0;
    const LONG e = RegQueryValueExA(h, NULL, NULL, &type, (BYTE *)val, &n);
    RegCloseKey(h);
    const char *file = strrchr(val, '\\');
    return !e && type == REG_SZ && file && !_stricmp(file + 1, "dmtrace.dll") && GetFileAttributesA(val) == INVALID_FILE_ATTRIBUTES;
}
/* dmtrace's classes, for this user (its own keys) and for the machine (their DLLs from its backup, for an administrator);
 * how many there are, or with fix how many were undone */
static int left(int fix)
{
    static char name[512][64];
    int n = 0, done = 0;
    HKEY c, bak;
    if (!RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\Classes\\CLSID", 0, KEY_READ | (fix ? KEY_WRITE : 0), &c)) {
        for (DWORD i = 0; n < 512; i++) {
            DWORD l = sizeof(name[0]);
            const LONG e = RegEnumKeyExA(c, i, name[n], &l, NULL, NULL, NULL, NULL);
            if (e == ERROR_MORE_DATA) continue;
            if (e) break;
            if (is_left(c, name[n])) n++;
        }
        for (int i = 0; fix && i < n; i++) {
            char sub[128];
            snprintf(sub, sizeof(sub), "%s\\InprocServer32", name[i]);
            if (!RegDeleteKeyA(c, sub)) { RegDeleteKeyA(c, name[i]); done++; }     /* (the class's key only if no other key is in it; dmtrace puts nothing else there) */
        }
        RegCloseKey(c);
    }
    if (!RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\dmtrace\\Originals", 0, KEY_READ, &bak)) {
        if (!RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\Classes\\CLSID", 0, KEY_READ, &c)) {
            for (DWORD i = 0;; i++) {
                char cls[64], val[MAX_PATH] = "", sub[128];
                DWORD l = sizeof(cls), vl = sizeof(val) - 1;
                HKEY h;
                if (RegEnumValueA(bak, i, cls, &l, NULL, NULL, (BYTE *)val, &vl)) break;
                if (!is_left(c, cls)) continue;
                n++;
                snprintf(sub, sizeof(sub), "%s\\InprocServer32", cls);
                if (fix && !RegOpenKeyExA(c, sub, 0, KEY_WRITE, &h)) {
                    if (!RegSetValueExA(h, NULL, 0, strchr(val, '%') ? REG_EXPAND_SZ : REG_SZ, (const BYTE *)val, (DWORD)strlen(val) + 1)) done++;
                    RegCloseKey(h);
                }
            }
            RegCloseKey(c);
        }
        RegCloseKey(bak);
    }
    return fix ? done : n;
}
int main(void)
{
    static const char *const dll[] = { "dmusic", "dmsynth", "dmime", "dmstyle", "dmcompos", "dmband", "dmloader", "dmscript", "dswave", "dsdmo", "dsound" };
    char path[MAX_PATH], ver[64];
    OSVERSIONINFOW os = { sizeof(os) };
    f = fopen("dmcheck.txt", "w");
    CoInitialize(NULL);
    /* (GetVersionEx calls Windows 8.1 and later 6.2 for a program without a manifest) */
    LONG (WINAPI *ver_of)(OSVERSIONINFOW *) = (void *)GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlGetVersion");
    if (ver_of) ver_of(&os); else GetVersionExW(&os);
    const int lost = left(0);
    if (lost) {
        printf("%d of DirectMusic's classes are registered to a dmtrace.dll (reAL's tracer) that is no longer there, so no\n"
               "DirectMusic works on this PC without reAL. Undo that now? Type y and press Enter: ", lost);
        const int y = getchar();
        while (y != '\n' && y != EOF) { const int x = getchar(); if (x == '\n' || x == EOF) break; }
        const int done = y == 'y' || y == 'Y' ? left(1) : 0;
        P("dmtrace's leftovers: %d classes, %d undone%s\n", lost, done, done < lost && (y == 'y' || y == 'Y') ? " (run it as an administrator for the rest)" : "");
    }
    P("Windows %lu.%lu.%lu %ls\n", os.dwMajorVersion, os.dwMinorVersion, os.dwBuildNumber, os.szCSDVersion);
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
