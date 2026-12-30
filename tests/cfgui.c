/* cfgui - reALcfg.exe's Games page used as a person would: made-up games in a folder of its own, the buttons pressed, and
 * what is in the files after.  Everything (%APPDATA% too) is in <folder>, which is made; reALcfg.exe, dsound.dll and
 * winmm.dll are taken from this program's own.
 *   cfgui.exe <folder> [stay]      stay: the window is left open at the end, to be looked at
 * Installing isn't tried under Wine unless in a prefix that may be changed (it sets the game's overrides there): "install". */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <string.h>

enum { ID_LIST = 100, ID_INSTALL = 103, ID_UNINSTALL, ID_WINMM, ID_SAVEGAME = 111, ID_STATUS = 113, ID_WHERE = 116, ID_KNOWN, ID_GAME0 = 400 };
enum { G_REDM, G_MIDI, G_MIDISYNTH, G_MIDIREVERB, G_WAVEOUT, G_A3D, G_A3DREFL, G_SPEAKERS, G_HRTF, G_RESAMPLER, G_OUTRATE, G_LATENCY, G_BUFFERS };  /* reALcfg.c's s_gset */
static int fails;
static char s_dir[MAX_PATH];
static HWND w;
#define CHECK(c, ...) do { printf(c ? "PASS " : "FAIL "); if (!(c)) fails++; printf(__VA_ARGS__); printf("\n"); fflush(stdout); } while (0)
static char *path(const char *f) { static char b[4][MAX_PATH]; static int k; k = (k + 1) & 3; snprintf(b[k], MAX_PATH, "%s\\%s", s_dir, f); return b[k]; }
static void make_dir(const char *f) { CreateDirectoryA(path(f), NULL); }
static const char *key(const char *file, const char *section, const char *k)
{
    static char b[4][64]; static int n; n = (n + 1) & 3;
    GetPrivateProfileStringA(section, k, "-", b[n], 64, path(file));
    return b[n];
}
static HWND ctl(int id) { return GetDlgItem(w, id); }
static void press(int id) { SendMessageA(ctl(id), BM_CLICK, 0, 0); }
static void pick(int id, const char *v)
{
    const LRESULT at = SendMessageA(ctl(id), CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)v);
    if (at == CB_ERR) { CHECK(0, "control %d has \"%s\"", id, v); return; }
    SendMessageA(ctl(id), CB_SETCURSEL, at, 0);
    SendMessageA(w, WM_COMMAND, MAKEWPARAM(id, CBN_SELCHANGE), (LPARAM)ctl(id));
}
static const char *shown(int id)
{
    static char b[4][256]; static int n; n = (n + 1) & 3;
    b[n][0] = 0;
    SendMessageA(ctl(id), WM_GETTEXT, 256, (LPARAM)b[n]);
    return b[n];
}
static void game(int n)         /* the n-th game of the list, picked with the keyboard */
{
    SendMessageA(ctl(ID_LIST), WM_KEYDOWN, VK_HOME, 0);
    for (int i = 0; i < n; i++) SendMessageA(ctl(ID_LIST), WM_KEYDOWN, VK_DOWN, 0);
}
static void copy(const char *from, const char *to) { if (!CopyFileA(from, path(to), FALSE)) CHECK(0, "%s copied (%lu)", from, GetLastError()); }
static void text(const char *file, const char *t) { FILE *f = fopen(path(file), "wb"); if (f) { fputs(t, f); fclose(f); } }

int main(int argc, char **argv)
{
    char self[MAX_PATH], here[MAX_PATH], b[2 * MAX_PATH];
    if (argc < 2) { printf("cfgui <folder> [stay | install]\n"); return 2; }
    GetFullPathNameA(argv[1], MAX_PATH, s_dir, NULL);
    CreateDirectoryA(s_dir, NULL);
    GetModuleFileNameA(NULL, self, MAX_PATH);
    lstrcpyA(here, self); *strrchr(here, '\\') = 0;
    static const char *const dirs[] = { "cfg", "app", "app\\reAL", "nerf", "unreal", "ut", "plain", "other", "sam", "mc2", "ut99" };
    for (unsigned i = 0; i < sizeof(dirs) / sizeof(*dirs); i++) make_dir(dirs[i]);
    static const char *const own[] = { "reALcfg.exe", "dsound.dll", "winmm.dll" };
    for (int i = 0; i < 3; i++) { snprintf(b, sizeof(b), "%s\\%s", here, own[i]); char to[64]; snprintf(to, 64, "cfg\\%s", own[i]); copy(b, to); }
    static const char *const exes[] = { "nerf\\NERF.EXE", "unreal\\Unreal.exe", "ut\\Unreal.exe", "plain\\game.exe", "other\\game.exe", "sam\\anything.exe", "mc2\\mc2.exe", "ut99\\UnrealTournament.exe" };
    snprintf(b, sizeof(b), "%s", path("app\\reAL\\reALcfg.ini"));
    DeleteFileA(b);
    WritePrivateProfileStringA("reALcfg", "language", "en", b);         /* (the texts below are the English ones) */
    for (int i = 0; i < (int)(sizeof(exes) / sizeof(*exes)); i++) { char k[16]; snprintf(k, 16, "game%d", i); copy(self, exes[i]); WritePrivateProfileStringA("games", k, path(exes[i]), b); }
    text("unreal\\Galaxy.dll", ""); text("ut99\\Galaxy.dll", ""); text("sam\\PAJAMA2.HE0", "");
    text("app\\reAL\\reAL.ini", "[default]\r\nresampler=bright\r\n[game.exe]\r\nlatency=40\r\nlog=1\r\n");
    text("other\\reAL.ini", "[default]\r\nhrtf=off\r\nlog=2\r\n");

    SetEnvironmentVariableA("APPDATA", path("app"));
    STARTUPINFOA si = { .cb = sizeof(si) };
    PROCESS_INFORMATION pi;
    snprintf(b, sizeof(b), "\"%s\"", path("cfg\\reALcfg.exe"));
    if (!CreateProcessA(NULL, b, NULL, NULL, FALSE, 0, NULL, path("cfg"), &si, &pi)) { CHECK(0, "reALcfg started"); return 1; }
    for (int i = 0; i < 200 && !w; i++) {        /* (its own, not one that was open already) */
        DWORD pid = 0;
        for (HWND h = NULL; !w && (h = FindWindowExA(NULL, h, "reALcfg", NULL)); ) if (GetWindowThreadProcessId(h, &pid) && pid == pi.dwProcessId) w = h;
        Sleep(50);
    }
    CHECK(w != NULL, "its window is there");
    if (!w) return 1;
    for (int i = 0; i < 200 && !(ctl(ID_STATUS) && shown(ID_STATUS)[0]); i++) Sleep(50);   /* (said once all is made) */
#define NERF "nerf\\reAL.ini"
#define USER "app\\reAL\\reAL.ini"
#define IS(a, want, what) do { const char *g_ = a; CHECK(!strcmp(g_, want), "%s: %s", what, g_); } while (0)

    game(0);
    CHECK(IsWindowVisible(ctl(ID_KNOWN)), "Nerf is known");
    IS(shown(ID_WHERE), "its folder", "a game with nothing yet is kept in");
    press(ID_KNOWN);
    IS(shown(ID_GAME0 + G_A3D), "true", "filled in, A3D");
    IS(shown(ID_GAME0 + G_RESAMPLER), "linear", "filled in, resampler");
    CHECK(SendMessageA(ctl(ID_WINMM), BM_GETCHECK, 0, 0) == BST_CHECKED, "filled in, winmm.dll");
    printf("  %s\n", shown(ID_STATUS));
    IS(key(NERF, "default", "a3d"), "-", "nothing written yet");
    press(ID_SAVEGAME);
    IS(key(NERF, "default", "a3d"), "true", "saved, A3D");
    IS(key(NERF, "default", "resampler"), "linear", "saved, resampler");
    IS(key(NERF, "default", "redm"), "-", "saved, what is as for all games");

    pick(ID_WHERE, "your settings");
    press(ID_SAVEGAME);
    IS(key(USER, "NERF.EXE", "a3d"), "true", "moved to the user's file");
    IS(key(USER, "NERF.EXE", "resampler"), "linear", "moved to the user's file");
    IS(key(NERF, "default", "a3d"), "-", "and out of the folder's");
    IS(key(USER, "default", "resampler"), "bright", "the settings for every game are as they were");
    game(3); game(0);
    IS(shown(ID_WHERE), "your settings", "looked at again, it is kept in");
    IS(shown(ID_GAME0 + G_RESAMPLER), "linear", "looked at again, resampler");
    pick(ID_WHERE, "its folder");
    press(ID_SAVEGAME);
    IS(key(NERF, "default", "a3d"), "true", "moved back");
    IS(key(USER, "NERF.EXE", "a3d"), "-", "and out of the user's");
    pick(ID_GAME0 + G_A3D, "(all games)"); pick(ID_GAME0 + G_RESAMPLER, "(all games)");
    press(ID_SAVEGAME);
    IS(key(NERF, "default", "a3d"), "-", "back to as all games are");

    game(1);
    CHECK(IsWindowVisible(ctl(ID_KNOWN)), "Unreal is known");
    game(2);
    CHECK(!IsWindowVisible(ctl(ID_KNOWN)), "an Unreal.exe without Galaxy.dll is not");
    game(5);
    CHECK(IsWindowVisible(ctl(ID_KNOWN)), "Pajama Sam 2 is known by its data");
    press(ID_KNOWN);
    CHECK(SendMessageA(ctl(ID_WINMM), BM_GETCHECK, 0, 0) == BST_CHECKED, "and needs winmm.dll alone");
    printf("  %s\n", shown(ID_STATUS));
    game(6);
    CHECK(IsWindowVisible(ctl(ID_KNOWN)), "Midnight Club 2 is known");
    press(ID_KNOWN);
    CHECK(SendMessageA(ctl(ID_WINMM), BM_GETCHECK, 0, 0) != BST_CHECKED, "and needs no winmm.dll");
    printf("  %s\n", shown(ID_STATUS));
    press(ID_SAVEGAME);
    IS(key("mc2\\reAL.ini", "default", "redm"), "true", "saved, reDM");
    IS(key("mc2\\reAL.ini", "default", "a3d"), "-", "and no A3D");
    IS(key("mc2\\reAL.ini", "default", "resampler"), "-", "nor another resampler");
    game(7);
    CHECK(IsWindowVisible(ctl(ID_KNOWN)), "Unreal Tournament is known");
    press(ID_KNOWN);
    IS(shown(ID_GAME0 + G_A3D), "true", "filled in, A3D");
    CHECK(SendMessageA(ctl(ID_WINMM), BM_GETCHECK, 0, 0) == BST_CHECKED, "filled in, winmm.dll");
    printf("  %s\n", shown(ID_STATUS));

    /* a section written by hand, for two games of one name */
    game(3);
    CHECK(!IsWindowVisible(ctl(ID_KNOWN)), "game.exe is not known");
    IS(shown(ID_WHERE), "your settings", "a section by hand: kept in");
    IS(shown(ID_GAME0 + G_LATENCY), "40", "a section by hand: latency");
    SendMessageA(ctl(ID_GAME0 + G_LATENCY), WM_SETTEXT, 0, (LPARAM)"9999");
    press(ID_SAVEGAME);
    IS(key(USER, "game.exe", "latency"), "40", "a number out of range is not saved");
    SendMessageA(ctl(ID_GAME0 + G_LATENCY), WM_SETTEXT, 0, (LPARAM)"60");
    press(ID_SAVEGAME);
    IS(key(USER, "game.exe", "latency"), "60", "one in range is");
    IS(key(USER, "game.exe", "log"), "1", "a key the page has no field for stays");
    CHECK(strstr(shown(ID_STATUS), "this name") != NULL, "it says the section holds for the other game of the name");
    printf("  %s\n", shown(ID_STATUS));
    game(4);                    /* (something in its folder, and the section) */
    IS(shown(ID_WHERE), "its folder", "with both, it is kept in");
    IS(shown(ID_GAME0 + G_HRTF), "off", "with both, the folder's");
    IS(shown(ID_GAME0 + G_LATENCY), "60", "with both, the section's");
    press(ID_SAVEGAME);
    IS(key("other\\reAL.ini", "default", "latency"), "60", "saved in its folder");
    IS(key(USER, "game.exe", "latency"), "60", "the section the other game of the name uses is left");
    printf("  %s\n", shown(ID_STATUS));
    text("plain\\reAL.ini", "latency=80\r\n");      /* (outside [default]: read after the user's file) */
    text("plain\\dsound.ini", "Buffers=4\r\nDuration=25\r\n");
    game(3);
    SendMessageA(ctl(ID_GAME0 + G_BUFFERS), WM_SETTEXT, 0, (LPARAM)"8");
    press(ID_SAVEGAME);
    CHECK(strstr(shown(ID_STATUS), "Buffers=4 in its dsound.ini") != NULL && !strstr(shown(ID_STATUS), "Duration"), "and ALchemy's file, of the keys set here");
    CHECK(strstr(shown(ID_STATUS), "latency=80 in its reAL.ini") != NULL, "it says what goes before the user's");
    printf("  %s\n", shown(ID_STATUS));

    if (argc > 2 && !strcmp(argv[2], "install")) {
        game(0);
        press(ID_KNOWN); press(ID_SAVEGAME); press(ID_INSTALL);
        printf("  %s\n", shown(ID_STATUS));
        CHECK(GetFileAttributesA(path("nerf\\dsound.dll")) != INVALID_FILE_ATTRIBUTES && GetFileAttributesA(path("nerf\\winmm.dll")) != INVALID_FILE_ATTRIBUTES, "both DLLs installed");
        press(ID_UNINSTALL);
        CHECK(GetFileAttributesA(path("nerf\\dsound.dll")) == INVALID_FILE_ATTRIBUTES && GetFileAttributesA(path("nerf\\winmm.dll")) == INVALID_FILE_ATTRIBUTES, "and gone again");
    }
    printf("== %d failure(s)\n", fails); fflush(stdout);
    game(0);
    if (argc > 2 && !strcmp(argv[2], "stay")) return fails != 0;
    PostMessageA(w, WM_CLOSE, 0, 0);
    if (WaitForSingleObject(pi.hProcess, 5000)) TerminateProcess(pi.hProcess, 1);
    return fails != 0;
}
