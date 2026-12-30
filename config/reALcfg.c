/* reALcfg - reAL's configurator.
 *
 * What ALchemy's program does for ALchemy.  Plain Win32, one exe with nothing beside it but the DLLs it installs;
 * it runs on Windows and under Wine.
 *
 * Games: a list of games; reAL's dsound.dll (and winmm.dll) put into a game's folder and taken out again (under
 * Wine the game's DLL overrides are set as well); and what the game needs otherwise than the rest, kept in the
 * reAL.ini of its folder ([default]) or, where that can't be written, in a [game.exe] section of the user's own.  For
 * the games it knows (s_known) it can fill in what they are known to need.
 * Sound, reDM, reAL: reAL's settings for every game, kept in the user's own %APPDATA%\reAL\reAL.ini; and the two
 * COM registrations, both of the DLLs beside this program (DirectSound made through COM pointed at reAL; reDM as
 * DirectMusic's server).
 *
 * Languages: Windows' own, or the one picked at the top (kept in reALcfg.ini).  The texts here are English; lang.h has the
 * others, by the English one.  Whole sentences, never pieces put together: other languages order them differently.  The
 * window is as wide as the longest texts need.
 *
 * Colours are the system's throughout (a dark scheme under Wine is followed; the visual styles, which would draw
 * light controls on it, are then left off), the widths come from the system's font, and every size is scaled to
 * the screen's dots per inch as the program starts (a second screen of another scale is Windows' to stretch). */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <uxtheme.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "lang.h"

#define MAXGAMES 64
/* the wordmark's marine blue, and the lighter one that reads on a dark ground */
#define BLUE       RGB(0x0B, 0x5C, 0x8E)
#define BLUE_LIGHT RGB(0x4F, 0xA8, 0xDB)
enum { ID_LIST = 100, ID_ADD, ID_REMOVE, ID_INSTALL, ID_UNINSTALL, ID_WINMM, ID_REG, ID_UNREG, ID_COM, ID_UNCOM, ID_SAVE, ID_SAVEGAME,
       ID_LISTEN, ID_STATUS, ID_GROUP, ID_TAB, ID_WHERE, ID_KNOWN, ID_LANG, ID_SET0 = 200, ID_BROWSE0 = 300, ID_GAME0 = 400 };
#define WM_RELANG (WM_APP + 1)          /* another language was picked: everything made again */
enum { PAGE_GAMES = 1, PAGE_SOUND, PAGE_REDM, PAGE_REAL, NPAGES = PAGE_REAL };

static HINSTANCE s_inst;
static HWND s_wnd, s_list, s_status, s_gamebox, s_tab, s_focus, s_xpnote, s_gnotes, s_where, s_knownb, s_langbox;
static WCHAR s_gxp[128], s_gelse[1100];   /* the Games page's two notes, shown together in s_gnotes (two lines) */
/* every control: the page it is on (0: all) and when it shows (0: always; 1: with a game picked; 2: with none) */
static struct { HWND h; int page, when; } s_ctl[256];
static int s_nctl, s_page = PAGE_GAMES, s_mk_page, s_mk_when;
static int s_dpi = 96;                  /* the screen's dots per inch: sizes below are for 96 and go through S() */
static int s_sysdpi = 96;               /* (what the system's font is made for: the screen's dots per inch, or more where the
                                         * font is larger than the layout was drawn for; s_dpi is less where the screen is small) */
#define S(v) MulDiv((v), s_dpi, 96)
#define WIDE 800                        /* the window's width in those sizes, for English; more where the texts are longer */
#define HIGH 564
static int s_wide = WIDE;
static int s_wine;
static int s_lang;                      /* lang.h's LANG_ */
static const WCHAR *tr(const WCHAR *en)
{
    if (s_lang == LANG_EN) return en;
    int i = 0;
    while (i < NTEXT && wcscmp(s_text[i][LANG_EN], en)) i++;
    if (i == NTEXT) return en;          /* (values, names and paths come by here too) */
    if (!s_wine || !s_langs[s_lang].rtl) return s_text[i][s_lang];
    /* (Windows writes from right to left in a mirrored window; Wine mirrors it and writes from left to right: told in the text) */
    static WCHAR b[8][400];
    static int k;
    k = (k + 1) & 7;
    _snwprintf(b[k], 399, L"\x202b%ls\x202c", s_text[i][s_lang]);
    return b[k];
}
static int s_dark;                      /* the system's colours are light on dark (a dark scheme, under Wine as a rule) */
static HFONT s_font, s_logo;
static WCHAR s_dir[MAX_PATH];           /* where the configurator is, and the DLLs it installs */
static WCHAR s_appdir[MAX_PATH];        /* %APPDATA%\reAL: the user's settings for every game (reAL.ini) and the list of games */
static WCHAR s_ini[MAX_PATH];
static WCHAR s_base[MAX_PATH];          /* %WINDIR%\reAL.ini, which reAL reads before the user's */
static WCHAR s_version[32];             /* the configurator's own */
static WCHAR s_here[32];                /* the reAL beside it, which Install puts in ("" not known) */
static WCHAR s_games[MAXGAMES][MAX_PATH];
static int s_ngames;
static int s_cut;                       /* a path did not fit (fmt) since this was last cleared */
static int s_homeless;                  /* no %APPDATA% to keep the user's files in */

/* reAL's settings, for every game: keys of the [default] section of s_ini.  One left empty, or as it is without the
 * user's file, is taken out of the file */
enum { T_CHECK, T_LIST, T_COMBO, T_EDIT, T_PATH };  /* a checkbox; a list of values; the same with room to type; a number or text; a file */
typedef struct setting {
    int page, type;
    const WCHAR *key, *label;
    const WCHAR *options;               /* T_LIST, T_COMBO: the values, \0 between them */
    const WCHAR *def;                   /* what reAL does without the key */
    const WCHAR *filter;                /* a Browse button: the file dialog's filter */
    const WCHAR *cue;                   /* T_PATH: what an empty field means */
    HWND ctl;
} setting;
static setting s_set[] = {
    { PAGE_SOUND, T_LIST,  L"speakers",  L"Speakers", L"auto\0stereo\0headphones\0quad\0" L"5.1\0" L"7.1\0", L"auto", NULL, NULL, NULL },
    { PAGE_SOUND, T_COMBO, L"hrtf",      L"HRTF (headphones)", L"auto\0builtin\0off\0", L"auto", L"HRTF sets (*.bin;*.sofa)\0*.bin;*.sofa\0All files\0*.*\0", NULL, NULL },
    { PAGE_SOUND, T_LIST,  L"resampler", L"Resampler (MIDI music: always sinc)", L"sinc\0bright\0linear\0alchemy\0", L"sinc", NULL, NULL, NULL },
    { PAGE_SOUND, T_COMBO, L"outrate",   L"Output rate", L"device\0game\0" L"44100\0" L"48000\0", L"device", NULL, NULL, NULL },
    { PAGE_SOUND, T_LIST,  L"outbits",   L"Output bits", L"device\0" L"16\0", L"device", NULL, NULL, NULL },
    { PAGE_SOUND, T_EDIT,  L"latency",   L"Output buffer, ms (0 to 500, 0: auto)", NULL, L"0", NULL, NULL, NULL },
    { PAGE_SOUND, T_EDIT,  L"maxvoicecount", L"Voices at once (16 to 1024)", NULL, L"128", NULL, NULL, NULL },
    { PAGE_SOUND, T_LIST,  L"waveout",   L"waveOut through reAL", L"true\0pcm\0false\0", L"true", NULL, NULL, NULL },
    { PAGE_SOUND, T_CHECK, L"cmss",      L"CMSS-3D (stereo sound spread over the speakers)", NULL, L"false", NULL, NULL, NULL },
    { PAGE_SOUND, T_EDIT,  L"cmssintensity", L"CMSS-3D intensity (-100 to 99)", NULL, L"0", NULL, NULL, NULL },
    { PAGE_SOUND, T_EDIT,  L"a3dreflections", L"A3D's reflections, % (0 to 200)", NULL, L"100", NULL, NULL, NULL },
    { PAGE_SOUND, T_CHECK, L"a3d",       L"Aureal A3D (1.x and 2.0)", NULL, L"false", NULL, NULL, NULL },

    { PAGE_REDM,  T_CHECK, L"redm",      L"Play DirectMusic with reDM", NULL, L"false", NULL, NULL, NULL },
    { PAGE_REDM, T_CHECK, L"midi",      L"Play Windows MIDI (midiOut, MCI) with reDM", NULL, L"false", NULL, NULL, NULL },
    { PAGE_REDM, T_CHECK, L"midireverb", L"Reverb on MIDI music", NULL, L"false", NULL, NULL, NULL },
    { PAGE_REDM, T_LIST,  L"midisynth", L"MIDI sounds as Windows'", L"vista\0xp\0", L"vista", NULL, NULL, NULL },
    { PAGE_REDM, T_CHECK, L"disabledirectmusic", L"Refuse DirectMusic's private interfaces (DisableDirectMusic)", NULL, L"false", NULL, NULL, NULL },
    { PAGE_REDM, T_PATH,  L"gmdls",     L"Instruments (DLS or SoundFont)", NULL, L"", L"Instrument sets (*.dls;*.sf2)\0*.dls;*.sf2\0All files\0*.*\0",
      L"gm.dls, Windows' own", NULL },
    { PAGE_REDM, T_CHECK, L"miditrace", L"Log every MIDI and MCI call the game makes", NULL, L"false", NULL, NULL, NULL },
    { PAGE_REDM, T_COMBO, L"midirate",  L"MIDI synthesizer rate", L"22050\0auto\0" L"44100\0" L"48000\0", L"22050", NULL, NULL, NULL },

    { PAGE_REAL,  T_CHECK, L"enabled",   L"reAL enabled (off: the system's DirectSound)", NULL, L"true", NULL, NULL, NULL },
    { PAGE_REAL,  T_CHECK, L"fixes",     L"Fix what ALchemy and Microsoft's DirectSound get wrong", NULL, L"true", NULL, NULL, NULL },
    { PAGE_REAL,  T_CHECK, L"dither",    L"Dither 16-bit output", NULL, L"true", NULL, NULL, NULL },
    { PAGE_REAL,  T_LIST,  L"log",       L"Log level (0 off, 1 info, 2 calls, 3 all)", L"0\0" L"1\0" L"2\0" L"3\0", L"0", NULL, NULL, NULL },
    { PAGE_REAL,  T_EDIT,  L"logfile",   L"Log file", NULL, L"", NULL, L"reAL.log, beside the game", NULL },
    { PAGE_REAL,  T_CHECK, L"log3d",     L"Log 3D calls", NULL, L"false", NULL, NULL, NULL },
    { PAGE_REAL,  T_CHECK, L"logeax",    L"Log EAX calls", NULL, L"false", NULL, NULL, NULL },
    { PAGE_REAL,  T_EDIT,  L"buffers",   L"ALchemy's Buffers (2 to 64)", NULL, L"4", NULL, NULL, NULL },
    { PAGE_REAL,  T_EDIT,  L"duration",  L"ALchemy's Duration, ms (5 to 500)", NULL, L"25", NULL, NULL, NULL },
    { PAGE_REAL,  T_PATH,  L"realdsound", L"System dsound.dll to pass to", NULL, L"", L"dsound.dll\0*.dll\0", L"the system's own", NULL },
};
#define NSET (int)(sizeof(s_set) / sizeof(*s_set))

/* what a game needs otherwise than the rest: keys of the [default] section of the reAL.ini in its folder, which
 * reAL reads after the user's.  The first choice of each leaves the key out; a number (no options: typed) left empty
 * does */
#define AS_ALL L"(all games)"
static struct gameset { const WCHAR *key, *label, *options; HWND ctl; } s_gset[] = {
    { L"redm",      L"DirectMusic with reDM", L"true\0false\0", NULL },
    { L"midi",      L"Windows MIDI with reDM", L"true\0false\0", NULL },
    { L"midisynth", L"MIDI sounds as Windows'", L"vista\0xp\0", NULL },
    { L"midireverb", L"Reverb on MIDI music", L"true\0false\0", NULL },
    { L"waveout",   L"waveOut through reAL", L"true\0pcm\0false\0", NULL },
    { L"a3d",       L"Aureal A3D (1.x and 2.0)", L"true\0false\0", NULL },
    { L"a3dreflections", L"A3D's reflections, %", NULL, NULL },
    { L"speakers",  L"Speakers", L"auto\0stereo\0headphones\0quad\0" L"5.1\0" L"7.1\0", NULL },
    { L"hrtf",      L"HRTF (headphones)", L"auto\0builtin\0off\0", NULL },
    { L"resampler", L"Resampler", L"sinc\0bright\0linear\0alchemy\0", NULL },
    { L"outrate",   L"Output rate", L"device\0game\0" L"44100\0" L"48000\0", NULL },
    { L"latency",   L"Output buffer, ms", NULL, NULL },
    { L"buffers",   L"ALchemy's Buffers", NULL, NULL },
    { L"duration",  L"ALchemy's Duration", NULL, NULL },
    { L"fixes",     L"reAL's fixes", L"true\0false\0", NULL },
    { L"enabled",   L"reAL enabled", L"true\0false\0", NULL },
};
#define NGSET (int)(sizeof(s_gset) / sizeof(*s_gset))
#define WHERES L"its folder\0your settings\0"        /* (IN_FOLDER, IN_USER) */
#define KNOWN_LABEL L"Fill in what it needs"
#define GROWS 6         /* the Games page's rows: three columns of them, the last place the save button's */
_Static_assert(NGSET <= 3 * GROWS - 2, "the Games page has no room for another setting");    /* (and "Kept in") */

/* games known to need something, each as it was found with the game itself.  Known by its exe's name, and by a file beside
 * it where the name alone says too little (exe NULL: by the file alone) */
static const struct known {
    const WCHAR *exe, *beside, *title;
    const WCHAR *set;                   /* "key\0value\0..." of s_gset's */
    int winmm;
    const WCHAR *note;
} s_known[] = {
    { L"mc2.exe", NULL, L"Midnight Club 2", L"redm\0true\0", 0,
      L"its music and ambience, which are DirectMusic's; its EAX needs nothing set" },
    { L"nerf.exe", NULL, L"Nerf Arena Blast", L"a3d\0true\0resampler\0linear\0", 1,
      L"its A3D sound, and the treble its 11 kHz sounds lack with sinc" },
    { L"unreal.exe", L"Galaxy.dll", L"Unreal", L"a3d\0true\0", 1,
      L"its A3D sound, with Use3dHardware=True in Unreal.ini" },
    { L"UnrealTournament.exe", L"Galaxy.dll", L"Unreal Tournament", L"a3d\0true\0", 1,
      L"its A3D sound, with Use3dHardware=True in UnrealTournament.ini" },
    { NULL, L"PAJAMA2.HE0", L"Pajama Sam 2", L"", 1, L"it plays through waveOut" },
};

/* (always ended, whatever the length) */
static void fmt(WCHAR *out, size_t n, const WCHAR *f, ...)
{
    va_list ap;
    va_start(ap, f);
    const int len = _vsnwprintf(out, n, f, ap);
    va_end(ap);
    if (len < 0 || (size_t)len >= n) s_cut = 1;
    out[n - 1] = 0;
}
static void status(const WCHAR *f, ...)      /* (f: English) */
{
    WCHAR b[600];
    va_list ap;
    va_start(ap, f);
    _vsnwprintf(b, 600, tr(f), ap);
    va_end(ap);
    b[599] = 0;
    SetWindowTextW(s_status, b);
}
/* "error 5" as the user needs it */
static const WCHAR *why(DWORD e)
{
    static WCHAR b[160];
    if (e == ERROR_ACCESS_DENIED) return tr(L"access denied: is the game running, or does its folder need the configurator run as administrator?");
    if (e == ERROR_SHARING_VIOLATION) return tr(L"the file is in use: is the game running?");
    fmt(b, 160, tr(L"error %lu"), e);
    return b;
}

static void folder_of(const WCHAR *exe, WCHAR *out)
{
    lstrcpynW(out, exe, MAX_PATH);
    WCHAR *s = wcsrchr(out, L'\\');
    if (s) *s = 0;
}
static const WCHAR *name_of(const WCHAR *exe)
{
    const WCHAR *s = wcsrchr(exe, L'\\');
    return s ? s + 1 : exe;
}
static int exists(const WCHAR *p) { return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }

/* reAL reads its ini files in the system's code page: can the text be written in it without loss?  (UTF-8 as the
 * code page loses nothing, and its conversion takes neither the flag nor the question) */
static int plain(const WCHAR *t)
{
    BOOL lost = FALSE;
    char b[4 * MAX_PATH];
    if (!*t || GetACP() == CP_UTF8) return 1;
    return WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, t, -1, b, sizeof(b), NULL, &lost) && !lost;
}

/* a 32-bit x86 program?  (reAL is 32-bit: its DLLs in a 64-bit game's folder would only stop the game from
 * starting.)  0: a program of another kind (64-bit, as a rule); -1: not a program at all, or unreadable */
static int is_32bit(const WCHAR *exe)
{
    BYTE h[0x40], pe[6];
    DWORD got = 0;
    int r = -1;
    HANDLE f = CreateFileW(exe, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return -1;
    if (ReadFile(f, h, sizeof(h), &got, NULL) && got == sizeof(h) && h[0] == 'M' && h[1] == 'Z' &&
        SetFilePointer(f, (LONG)(h[0x3c] | h[0x3d] << 8 | h[0x3e] << 16 | (DWORD)h[0x3f] << 24), NULL, FILE_BEGIN) != INVALID_SET_FILE_POINTER &&
        ReadFile(f, pe, sizeof(pe), &got, NULL) && got == sizeof(pe) && pe[0] == 'P' && pe[1] == 'E' && !pe[2] && !pe[3])
        r = (pe[4] | pe[5] << 8) == 0x014c;
    CloseHandle(f);
    return r;
}

/* the configurator's own version, from its version resource ("2.0.0").  0: it has none */
static int version_of(const WCHAR *path, WCHAR *out, size_t n)
{
    DWORD zero, size = GetFileVersionInfoSizeW(path, &zero);
    void *b = size ? HeapAlloc(GetProcessHeap(), 0, size) : NULL;
    VS_FIXEDFILEINFO *v;
    UINT len;
    int ok = 0;
    if (b && GetFileVersionInfoW(path, 0, size, b) && VerQueryValueW(b, L"\\", (void **)&v, &len) && len >= sizeof(*v)) {
        fmt(out, n, L"%u.%u.%u", HIWORD(v->dwFileVersionMS), LOWORD(v->dwFileVersionMS), HIWORD(v->dwFileVersionLS));
        ok = 1;
    }
    if (b) HeapFree(GetProcessHeap(), 0, b);
    return ok;
}

/* one look at a file for reAL's marks: is it one of reAL's DLLs?  (Both carry "reAL_winmm_bind", the one exporting
 * it, the other asking for it; a dsound.dll from before 1.7.1 has only "reAL.ini", as install.sh knows it by.)  And
 * which reAL it is ("2.0.0", into `ver` if given; "" for one from before 2.0, which does not say: not from its
 * version resource, as Wine answers for a file named dsound.dll with its own DLL's) */
static int real_info(const WCHAR *path, WCHAR *ver, size_t n)
{
    static const char bind[] = "reAL_winmm_bind", ini[] = "reAL.ini", tag[] = "reAL-version:";
    if (ver && n) ver[0] = 0;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    DWORD size = GetFileSize(f, NULL), got = 0;
    int real = 0, tagged = 0;
    char *b = size && size < (16u << 20) ? HeapAlloc(GetProcessHeap(), 0, size) : NULL;    /* (reAL's are 2 MB) */
    if (b && ReadFile(f, b, size, &got, NULL))
        for (DWORD i = 0; i < got && !(real && (tagged || !ver)); i++) {
            if (b[i] != 'r') continue;
            const DWORD left = got - i;
            if (!real && ((left >= sizeof(bind) - 1 && !memcmp(b + i, bind, sizeof(bind) - 1)) ||
                          (left >= sizeof(ini) - 1 && !memcmp(b + i, ini, sizeof(ini) - 1)))) real = 1;
            if (ver && !tagged && left >= sizeof(tag) - 1 && !memcmp(b + i, tag, sizeof(tag) - 1)) {
                tagged = 1;
                size_t k = 0;
                for (DWORD at = i + sizeof(tag) - 1; at < got && b[at] && k + 1 < n; at++, k++) {
                    const char c = b[at];
                    ver[k] = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '-' ? (WCHAR)c : L'?';
                }
                ver[k] = 0;
            }
        }
    if (b) HeapFree(GetProcessHeap(), 0, b);
    CloseHandle(f);
    if (!real && ver && n) ver[0] = 0;
    return real;
}
static int is_real(const WCHAR *path) { return real_info(path, NULL, 0); }

/* ------------------------------------------------------------------ the list of games */
/* (the list is the configurator's own file, beside the user's reAL.ini; made as UTF-16, which the profile functions
 * then keep, so that a game's path can hold any letters) */
static void ini_path(WCHAR *out)
{
    fmt(out, MAX_PATH, L"%ls\\reALcfg.ini", s_appdir);
    if (exists(out)) return;
    CreateDirectoryW(s_appdir, NULL);
    HANDLE f = CreateFileW(out, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD put;
    WriteFile(f, "\xff\xfe", 2, &put, NULL);
    CloseHandle(f);
}
static void games_load(void)
{
    WCHAR ini[MAX_PATH], key[16];
    ini_path(ini);
    s_ngames = 0;
    for (int i = 0; i < MAXGAMES; i++) {
        fmt(key, 16, L"game%d", i);
        if (!GetPrivateProfileStringW(L"games", key, L"", s_games[s_ngames], MAX_PATH, ini)) break;
        s_ngames++;
    }
}
static void games_save(void)
{
    WCHAR ini[MAX_PATH], key[16];
    ini_path(ini);
    WritePrivateProfileStringW(L"games", NULL, NULL, ini);
    for (int i = 0; i < s_ngames; i++) {
        fmt(key, 16, L"game%d", i);
        WritePrivateProfileStringW(L"games", key, s_games[i], ini);
    }
}
static const WCHAR *state_of(const WCHAR *exe)
{
    static WCHAR b[128];
    WCHAR dir[MAX_PATH], ds[MAX_PATH], mm[MAX_PATH], v[32];
    folder_of(exe, dir);
    fmt(ds, MAX_PATH, L"%ls\\dsound.dll", dir);
    fmt(mm, MAX_PATH, L"%ls\\winmm.dll", dir);
    if (!exists(exe)) return tr(L"game not found");
    if (real_info(ds, v, 32)) {
        if (!v[0]) lstrcpynW(v, tr(L"before 2.0"), 32);
        /* (another than the one beside the configurator: Install puts that one in) */
        const int other = s_here[0] && lstrcmpW(v, s_here);
        WCHAR here[64] = L"";
        if (other) fmt(here, 64, tr(L" (here: %ls)"), s_here);
        fmt(b, 128, L"reAL %ls%ls%ls", v, is_real(mm) ? tr(L", with winmm.dll") : L"", here);
        return b;
    }
    return tr(exists(ds) ? L"another dsound.dll" : L"not installed");
}
static void list_fill(int select)
{
    ListView_DeleteAllItems(s_list);
    for (int i = 0; i < s_ngames; i++) {
        WCHAR dir[MAX_PATH];
        folder_of(s_games[i], dir);
        LVITEMW it = { .mask = LVIF_TEXT, .iItem = i, .pszText = (WCHAR *)name_of(s_games[i]) };
        ListView_InsertItem(s_list, &it);
        ListView_SetItemText(s_list, i, 1, (WCHAR *)state_of(s_games[i]));
        ListView_SetItemText(s_list, i, 2, dir);
    }
    if (select >= 0 && select < s_ngames) ListView_SetItemState(s_list, select, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
}
static int selected(void) { return ListView_GetNextItem(s_list, -1, LVNI_SELECTED); }

/* the game of s_known this one is, or -1 */
static int known_as(int g)
{
    if (g < 0) return -1;
    WCHAR dir[MAX_PATH], file[MAX_PATH];
    folder_of(s_games[g], dir);
    for (int k = 0; k < (int)(sizeof(s_known) / sizeof(*s_known)); k++) {
        if (s_known[k].exe && lstrcmpiW(s_known[k].exe, name_of(s_games[g]))) continue;
        if (s_known[k].beside) {
            s_cut = 0;
            fmt(file, MAX_PATH, L"%ls\\%ls", dir, s_known[k].beside);
            if (s_cut || !exists(file)) continue;
        }
        return k;
    }
    return -1;
}
/* ------------------------------------------------------------------ settings */
/* what shows: the page's controls, and of those the ones for a game picked or for none (a hint in their place) */
static void show_page(int g)
{
    for (int i = 0; i < s_nctl; i++) {
        const int on = (!s_ctl[i].page || s_ctl[i].page == s_page) &&
                       (!s_ctl[i].when || (s_ctl[i].when == 1 ? g >= 0 : g < 0));
        ShowWindow(s_ctl[i].h, on && (s_ctl[i].h != s_knownb || known_as(g) >= 0) ? SW_SHOW : SW_HIDE);
    }
}
static void fill(HWND combo, const WCHAR *options)       /* (values stay as they are; WHERES are words) */
{
    for (const WCHAR *o = options; *o; o += lstrlenW(o) + 1) SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)tr(o));
}
static int truth(const WCHAR *v) { return !lstrcmpiW(v, L"true") || !lstrcmpiW(v, L"1") || !lstrcmpiW(v, L"yes") || !lstrcmpiW(v, L"on"); }
/* a value into a combo: its entry picked, or (not one of the list's) typed in or added */
static void combo_set(HWND c, const WCHAR *v, int typed)
{
    LRESULT at = SendMessageW(c, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)v);
    if (at == CB_ERR && typed) { SetWindowTextW(c, v); return; }
    if (at == CB_ERR) at = SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)v);
    SendMessageW(c, CB_SETCURSEL, (WPARAM)at, 0);
}

/* a key of a file's section; 0: it is not there (an empty value is: reAL takes "gmdls=" as none).
 * (Through Windows' profile functions, which for a hand-written file do not read quite as reAL does: of a key
 * written twice they take the first and reAL the last, and they take quotes off a value.) */
static int ini_get_in(const WCHAR *ini, const WCHAR *section, const WCHAR *key, WCHAR *v)
{
    GetPrivateProfileStringW(section, key, L"\x01", v, MAX_PATH, ini);
    if (v[0] != 1) return 1;
    v[0] = 0;
    return 0;
}
/* the same, with reDM's switch under its name before 2.0 as well (reAL takes whichever comes last; the newer name
 * is taken here, should a file have both) */
static int ini_get_old_in(const WCHAR *ini, const WCHAR *section, const WCHAR *key, WCHAR *v)
{
    return ini_get_in(ini, section, key, v) || (!lstrcmpW(key, L"redm") && ini_get_in(ini, section, L"music", v));
}
static int ini_get_old(const WCHAR *ini, const WCHAR *key, WCHAR *v) { return ini_get_old_in(ini, L"default", key, v); }
/* a key set, or (v NULL) taken out; with redm, the old name goes */
static int ini_put_in(const WCHAR *ini, const WCHAR *section, const WCHAR *key, const WCHAR *v)
{
    if (!lstrcmpW(key, L"redm")) WritePrivateProfileStringW(section, L"music", NULL, ini);
    return WritePrivateProfileStringW(section, key, v, ini) != 0;
}
static int ini_put(const WCHAR *ini, const WCHAR *key, const WCHAR *v) { return ini_put_in(ini, L"default", key, v); }
/* a typed value as it goes into a file: no quotes around it (reAL would take them for part of it) */
static void unquote(WCHAR *v)
{
    const int n = lstrlenW(v);
    if (n >= 2 && v[0] == L'"' && v[n - 1] == L'"') { memmove(v, v + 1, (size_t)(n - 2) * sizeof(WCHAR)); v[n - 2] = 0; }
}

/* the settings for every game.  Under the user's file lies the machine's (%WINDIR%\reAL.ini, which install.sh writes
 * in a Wine prefix): what a key is there, or reAL's own default, is what holds without the user's, so that is what
 * shows for a key the user's file has not, and a key set to just that (or emptied) is not kept in it */
static void base_value(const setting *s, WCHAR *v)
{
    if (!ini_get_old(s_base, s->key, v)) lstrcpynW(v, s->def, MAX_PATH);
}
/* midisynth=xp's note, at the foot of the reDM page's box and of the game's: its MIDI takes only Microsoft's gm.dls
 * (reAL passes over another) */
static int set_index(const WCHAR *key)
{
    for (int i = 0; i < NSET; i++) if (!lstrcmpW(s_set[i].key, key)) return i;
    return -1;
}
static int gset_index(const WCHAR *key)
{
    for (int i = 0; i < NGSET; i++) if (!lstrcmpW(s_gset[i].key, key)) return i;
    return -1;
}
/* a combo's entry picked (in a change notice the edit field still shows the last); "" for none */
static void combo_pick(HWND combo, WCHAR *v, int n)
{
    v[0] = 0;
    const LRESULT at = combo ? SendMessageW(combo, CB_GETCURSEL, 0, 0) : CB_ERR;
    if (at != CB_ERR && SendMessageW(combo, CB_GETLBTEXTLEN, (WPARAM)at, 0) < n) SendMessageW(combo, CB_GETLBTEXT, (WPARAM)at, (LPARAM)v);
}
/* the Games page's notes, the XP one first, run together in two lines (what does not fit is cut off) */
static void gnotes_show(void)
{
    WCHAR b[1200];
    const WCHAR *stop = s_lang == LANG_JA || s_lang == LANG_ZH_CN || s_lang == LANG_ZH_TW ? L"\x3002" : L". ";
    fmt(b, 1200, L"%ls%ls%ls", s_gxp, s_gxp[0] && s_gelse[0] ? stop : L"", s_gelse);
    if (s_gnotes) SetWindowTextW(s_gnotes, b);
}
/* both notes: the game's "(all games)" is what the reDM page has */
static void xpnote_update(void)
{
    WCHAR all[16], game[16];
    HWND const own = s_gset[gset_index(L"midisynth")].ctl;
    combo_pick(s_set[set_index(L"midisynth")].ctl, all, 16);
    combo_pick(own, game, 16);
    if (SendMessageW(own, CB_GETCURSEL, 0, 0) <= 0) lstrcpyW(game, all);
    const WCHAR *const note = tr(L"MIDI in XP mode always uses Microsoft's gm.dls");
    if (s_xpnote) SetWindowTextW(s_xpnote, !lstrcmpiW(all, L"xp") ? note : L"");
    lstrcpynW(s_gxp, !lstrcmpiW(game, L"xp") ? note : L"", 128);
    gnotes_show();
}
static void settings_load(void)
{
    WCHAR v[MAX_PATH];
    for (int i = 0; i < NSET; i++) {
        setting *s = &s_set[i];
        if (!ini_get_old(s_ini, s->key, v)) base_value(s, v);
        if (s->type == T_CHECK) SendMessageW(s->ctl, BM_SETCHECK, truth(v) ? BST_CHECKED : BST_UNCHECKED, 0);
        else if (s->type == T_LIST || s->type == T_COMBO) {
            SendMessageW(s->ctl, CB_RESETCONTENT, 0, 0);
            fill(s->ctl, s->options);
            combo_set(s->ctl, v, s->type == T_COMBO);
        } else SetWindowTextW(s->ctl, v);
    }
    xpnote_update();
}
/* what reAL takes for a typed value (it clamps a number out of range and reads a word it doesn't know as 0, which
 * the field would not say): NULL, or why not.  Numbers as reAL's config.c reads them */
static const struct { const WCHAR *key, *words; int lo, hi; } s_range[] = {
    { L"latency", NULL, 0, 500 }, { L"maxvoicecount", NULL, 16, 1024 }, { L"cmssintensity", NULL, -100, 99 },
    { L"buffers", NULL, 2, 64 }, { L"duration", NULL, 5, 500 }, { L"a3dreflections", NULL, 0, 200 },
    { L"outrate", L"device\0game\0", 8000, 192000 }, { L"midirate", L"auto\0", 11025, 48000 },
};
static const WCHAR *bad_value(const WCHAR *key, const WCHAR *v)
{
    static WCHAR b[160];
    for (size_t r = 0; r < sizeof(s_range) / sizeof(*s_range); r++) {
        if (lstrcmpW(s_range[r].key, key)) continue;
        for (const WCHAR *w = s_range[r].words; w && *w; w += lstrlenW(w) + 1) if (!lstrcmpiW(v, w)) return NULL;
        const WCHAR *d = v + (*v == L'-');
        int ok = *d != 0;
        for (; *d; d++) if (*d < L'0' || *d > L'9') ok = 0;
        const long n = ok && lstrlenW(v) < 9 ? wcstol(v, NULL, 10) : 0;
        if (ok && lstrlenW(v) < 9 && n >= s_range[r].lo && n <= s_range[r].hi) return NULL;
        WCHAR words[48] = L"";      /* ("device, game") */
        for (const WCHAR *w = s_range[r].words; w && *w; w += lstrlenW(w) + 1) {
            if (words[0]) lstrcatW(words, L", ");
            lstrcatW(words, w);
        }
        if (words[0]) fmt(b, 160, tr(L"%ls or a whole number from %d to %d"), words, s_range[r].lo, s_range[r].hi);
        else fmt(b, 160, tr(L"a whole number from %d to %d"), s_range[r].lo, s_range[r].hi);
        return b;
    }
    return NULL;
}
/* a typed field's value as it goes into the file: without the spaces round it (reAL trims them) or quotes */
static void field_value(HWND ctl, WCHAR *v)
{
    GetWindowTextW(ctl, v, MAX_PATH);
    WCHAR *a = v;
    while (*a == L' ' || *a == L'\t') a++;
    int n = lstrlenW(a);
    while (n && (a[n - 1] == L' ' || a[n - 1] == L'\t')) n--;
    memmove(v, a, (size_t)n * sizeof(WCHAR));
    v[n] = 0;
    unquote(v);
}
static void go_page(int page)
{
    s_page = page;
    SendMessageW(s_tab, TCM_SETCURSEL, (WPARAM)(page - 1), 0);
    show_page(selected());
}
static void settings_save(void)
{
    WCHAR v[MAX_PATH], base[MAX_PATH], had[MAX_PATH];
    if (s_homeless) { status(L"There is no %%APPDATA%% folder to keep settings for every game in: nothing saved"); return; }
    CreateDirectoryW(s_appdir, NULL);
    for (int i = 0; i < NSET; i++) {
        setting *s = &s_set[i];
        if (s->type == T_CHECK) continue;
        field_value(s->ctl, v);
        if (!plain(v)) {
            go_page(s->page);
            SetFocus(s->ctl);
            status(L"\"%ls\" has letters this Windows' code page cannot write, and reAL would not find it: nothing saved", v);
            return;
        }
        /* (only a value typed here: one a file has already, which reAL clamps or reads as it always has, is let be) */
        if (!ini_get_old(s_ini, s->key, had)) base_value(s, had);
        const WCHAR *why_not = v[0] && lstrcmpiW(v, had) ? bad_value(s->key, v) : NULL;
        if (why_not) {
            go_page(s->page);
            SetFocus(s->ctl);
            status(L"%ls: \"%ls\" is not %ls: nothing saved", tr(s->label), v, why_not);
            return;
        }
    }
    DWORD err = 0;
    for (int i = 0; i < NSET && !err; i++) {
        setting *s = &s_set[i];
        if (s->type == T_CHECK) lstrcpyW(v, SendMessageW(s->ctl, BM_GETCHECK, 0, 0) == BST_CHECKED ? L"true" : L"false");
        else field_value(s->ctl, v);
        base_value(s, base);
        const int same = !v[0] || (s->type == T_CHECK ? truth(v) == truth(base) : !lstrcmpiW(v, base));
        if (same && !ini_get_old(s_ini, s->key, had)) continue;
        if (!ini_put(s_ini, s->key, same ? NULL : v)) err = GetLastError() ? GetLastError() : ERROR_WRITE_FAULT;
    }
    if (err) status(L"Could not write %ls (%ls)", s_ini, why(err));
    else status(L"Saved for every game: %ls", s_ini);
    settings_load();        /* (an emptied field shows what holds now) */
}
/* a file dialog's filter, "what\0*.x\0..." with each "what" in the language */
static const WCHAR *filter_in(const WCHAR *f)
{
    static WCHAR b[300];
    size_t at = 0;
    for (int k = 0; *f; f += lstrlenW(f) + 1, k++) {
        const WCHAR *t = k & 1 ? f : tr(f);
        if (at + (size_t)lstrlenW(t) + 2 > 300) break;
        lstrcpyW(b + at, t);
        at += (size_t)lstrlenW(t) + 1;
    }
    b[at] = 0;
    return b;
}
static void browse(int i)
{
    setting *s = &s_set[i];
    WCHAR file[MAX_PATH] = L"";
    OPENFILENAMEW o = { .lStructSize = sizeof(o), .hwndOwner = s_wnd, .lpstrFilter = filter_in(s->filter), .lpstrFile = file, .nMaxFile = MAX_PATH,
                        .lpstrTitle = tr(s->label), .Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR };
    if (!GetOpenFileNameW(&o)) return;
    SetWindowTextW(s->ctl, file);
    if (!plain(file)) status(L"That path has letters this Windows' code page cannot write: reAL would not find the file. Move or rename it.");
}

/* the HRTF sets by ear: listen.exe, from the tools folder beside this program (or from beside it), which plays the reAL
 * beside this program with its built-in set and without one, and the file the field names; CMSS-3D is a click away in it */
static void listen_open(void)
{
    WCHAR exe[MAX_PATH], v[MAX_PATH], args[MAX_PATH + 4] = L"";
    s_cut = 0;
    fmt(exe, MAX_PATH, L"%ls\\tools\\listen.exe", s_dir);
    if (!exists(exe)) fmt(exe, MAX_PATH, L"%ls\\listen.exe", s_dir);
    if (s_cut || !exists(exe)) {
        status(L"listen.exe is not in the tools folder beside this program: it comes with reAL's release");
        return;
    }
    GetWindowTextW(s_set[set_index(L"hrtf")].ctl, v, MAX_PATH);
    if (wcschr(v, L'\\') && !wcschr(v, L'"') && exists(v)) fmt(args, MAX_PATH + 4, L"\"%ls\"", v);
    SHELLEXECUTEINFOW x = { .cbSize = sizeof(x), .fMask = SEE_MASK_FLAG_NO_UI, .hwnd = s_wnd, .lpVerb = L"open", .lpFile = exe,
                            .lpParameters = args[0] ? args : NULL, .lpDirectory = s_dir, .nShow = SW_SHOWNORMAL };
    if (!ShellExecuteExW(&x)) status(L"Could not start %ls (%ls)", exe, why(GetLastError()));
    else status(L"listen.exe plays the HRTF sets (use headphones) and CMSS-3D. Pick what you like here, then Save.");
}

/* what the picked game has otherwise */
static int game_ini(int g, WCHAR *ini)
{
    WCHAR dir[MAX_PATH];
    s_cut = 0;
    folder_of(s_games[g], dir);
    fmt(ini, MAX_PATH, L"%ls\\reAL.ini", dir);
    return !s_cut;
}
/* the box says whether this game has reAL's winmm.dll */
static void refresh_winmm(int g)
{
    WCHAR dir[MAX_PATH], mm[MAX_PATH];
    folder_of(s_games[g], dir);
    fmt(mm, MAX_PATH, L"%ls\\winmm.dll", dir);
    CheckDlgButton(s_wnd, ID_WINMM, is_real(mm) ? BST_CHECKED : BST_UNCHECKED);
}
/* the keys of an ini file that reAL takes for game `exe`, read as its config.c reads them (in the system's code page,
 * every section of a name): those outside any section (KEYS_FLAT), in [default] (KEYS_DEFAULT), in [exe]
 * (KEYS_EXE), as "k=v, k=v" into `out`.  Keys reAL accepts and does nothing with (ALchemy's) are left out, and with
 * KEYS_UNSHOWN those the Games page has a field for; with KEYS_FILLED only those whose field there is filled in */
enum { KEYS_FLAT = 1, KEYS_DEFAULT = 2, KEYS_EXE = 4, KEYS_UNSHOWN = 8, KEYS_FILLED = 16 };
static int field_filled(int i)
{
    if (s_gset[i].options) return SendMessageW(s_gset[i].ctl, CB_GETCURSEL, 0, 0) > 0;
    return GetWindowTextLengthW(s_gset[i].ctl) > 0;
}
static void ini_keys(const WCHAR *path, const WCHAR *exe, int which, WCHAR *out, size_t n)
{
    static const char *const idle[] = { "disablenativeal", "logdirectsoundtiminginfo", "logstarvation", "preset", "regpath",
                                        "gamepath", "subdir", "rootdirinstalloption" };
    char ex[MAX_PATH];
    out[0] = 0;
    if (!WideCharToMultiByte(CP_ACP, 0, exe, -1, ex, MAX_PATH, NULL, NULL)) return;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD size = GetFileSize(f, NULL), got = 0;
    char *b = size && size < (1u << 20) ? HeapAlloc(GetProcessHeap(), 0, size + 1) : NULL;
    if (b && ReadFile(f, b, size, &got, NULL)) {
        b[got] = 0;
        int active = which & KEYS_FLAT;
        size_t len = 0;
        for (char *line = strncmp(b, "\xEF\xBB\xBF", 3) ? b : b + 3, *next; line && *line; line = next) {     /* (a UTF-8 mark) */
            next = strpbrk(line, "\r\n");
            if (next) *next++ = 0;
            while (*line == ' ' || *line == '\t') line++;
            char *e = line + strlen(line);
            while (e > line && (e[-1] == ' ' || e[-1] == '\t')) *--e = 0;
            if (!*line || *line == ';' || *line == '#') continue;
            if (*line == '[') {
                char *c = strchr(line, ']');
                if (c) *c = 0;
                active = ((which & KEYS_DEFAULT) && !_stricmp(line + 1, "default")) || ((which & KEYS_EXE) && !_stricmp(line + 1, ex));
                continue;
            }
            char *eq = strchr(line, '=');
            if (!active || !eq) continue;
            char key[64];
            lstrcpynA(key, line, (int)(eq - line + 1 < (int)sizeof(key) ? eq - line + 1 : (int)sizeof(key)));
            for (char *t = key + strlen(key); t > key && (t[-1] == ' ' || t[-1] == '\t'); ) *--t = 0;
            int skip = 0;
            for (size_t k = 0; k < sizeof(idle) / sizeof(*idle); k++) if (!_stricmp(key, idle[k])) skip = 1;
            WCHAR wk[64];
            if ((which & KEYS_UNSHOWN) && MultiByteToWideChar(CP_ACP, 0, key, -1, wk, 64)) {
                skip |= !lstrcmpiW(wk, L"music");
                for (int k = 0; k < NGSET; k++) skip |= !lstrcmpiW(wk, s_gset[k].key);
            }
            if ((which & KEYS_FILLED) && MultiByteToWideChar(CP_ACP, 0, key, -1, wk, 64)) {
                int filled = 0;
                for (int k = 0; k < NGSET; k++)
                    filled |= (!lstrcmpiW(wk, s_gset[k].key) || (!lstrcmpiW(wk, L"music") && !lstrcmpW(s_gset[k].key, L"redm"))) && field_filled(k);
                skip |= !filled;
            }
            WCHAR w[300];
            if (skip || !MultiByteToWideChar(CP_ACP, 0, line, -1, w, 300)) continue;
            const size_t wl = (size_t)lstrlenW(w);
            if (len + (len ? 2 : 0) + wl + 1 > n) continue;
            if (len) { lstrcatW(out, L", "); len += 2; }
            lstrcatW(out, w);
            len += wl;
        }
    }
    if (b) HeapFree(GetProcessHeap(), 0, b);
    CloseHandle(f);
}
/* what reAL takes for this game from elsewhere than the page shows (read-only): a [game.exe] section of the machine's
 * file, and what the page has no field for in the user's; the keys of the game's own reAL.ini outside its [default] (outside any section, or in a
 * [game.exe] section); and, when reAL is installed in the game's folder, the dsound.ini beside it (ALchemy's file,
 * which reAL reads beside its own DLL: keys outside sections, [default] and [game.exe]).  "" for nothing */
static void game_elsewhere(int g)
{
    WCHAR dir[MAX_PATH], gini[MAX_PATH], dsini[MAX_PATH], ds[MAX_PATH], where[MAX_PATH + 80], out[1024] = L"", keys[600];
    s_gelse[0] = 0;
    if (g < 0) { gnotes_show(); return; }
    const WCHAR *exe = name_of(s_games[g]);
    folder_of(s_games[g], dir);
    fmt(gini, MAX_PATH, L"%ls\\reAL.ini", dir);
    fmt(dsini, MAX_PATH, L"%ls\\dsound.ini", dir);
    fmt(ds, MAX_PATH, L"%ls\\dsound.dll", dir);
    size_t at = 0;
    for (int k = 0; k < 4; k++) {
        static const int which[4] = { KEYS_EXE, KEYS_EXE | KEYS_UNSHOWN, KEYS_FLAT | KEYS_EXE, KEYS_FLAT | KEYS_DEFAULT | KEYS_EXE };
        const WCHAR *file = k == 0 ? s_base : k == 1 ? s_ini : k == 2 ? gini : dsini;
        if (!exists(file) || (k == 3 && !is_real(ds))) continue;
        ini_keys(file, exe, which[k], keys, 600);
        if (!keys[0]) continue;
        if (k < 2) fmt(where, MAX_PATH + 80, tr(k ? L"[%ls] in your reAL.ini" : L"[%ls] in Windows' reAL.ini"), exe);
        else lstrcpynW(where, k == 2 ? tr(L"its reAL.ini, outside [default]") : L"dsound.ini", MAX_PATH + 80);
        WCHAR part[MAX_PATH + 700];
        fmt(part, MAX_PATH + 700, L"%ls%ls (%ls)", at ? L"; " : L"", keys, where);
        if (at + (size_t)lstrlenW(part) < 1024) { lstrcatW(out, part); at += (size_t)lstrlenW(part); }
    }
    if (out[0]) fmt(s_gelse, 1100, tr(L"Also for this game: %ls"), out);
    gnotes_show();
}
/* where a game's settings are: the [default] section of the reAL.ini in its folder, or the [game.exe] section of the
 * user's.  reAL reads the first after the second, so what is there wins; saving keeps them in one place alone */
enum { IN_FOLDER, IN_USER };
static void game_place(int g, int where, WCHAR *ini, const WCHAR **section)
{
    if (where == IN_USER) lstrcpyW(ini, s_ini); else game_ini(g, ini);
    *section = where == IN_USER ? name_of(s_games[g]) : L"default";
}
/* can the exe's name be a section reAL finds?  (It compares names in the system's code page, 127 characters at most) */
static int can_be_section(const WCHAR *exe) { return plain(exe) && !wcschr(exe, L']') && lstrlenW(exe) < 100; }
static int can_write_in(const WCHAR *dir)
{
    HANDLE h = CreateFileW(dir, FILE_ADD_FILE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    CloseHandle(h);
    if (!s_wine) return 1;
    /* (Wine opens a folder it cannot write in all the same: a file there, gone as it is closed) */
    WCHAR file[MAX_PATH];
    s_cut = 0;
    fmt(file, MAX_PATH, L"%ls\\reALcfg.tmp", dir);
    h = s_cut ? INVALID_HANDLE_VALUE : CreateFileW(file, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_EXISTS;
    CloseHandle(h);
    return 1;
}
/* do the page's settings, kept in the user's file, lose to what the game's folder has for the same keys?  (reAL reads
 * dsound.ini beside its DLL, and the folder's reAL.ini outside [default], after the user's.)  "k=v (where)" or "" */
static void folder_wins(int g, WCHAR *out, size_t n)
{
    WCHAR dir[MAX_PATH], file[MAX_PATH], ds[MAX_PATH], keys[160] = L"", one[240] = L"", two[240] = L"";
    const WCHAR *exe = name_of(s_games[g]);
    folder_of(s_games[g], dir);
    s_cut = 0;
    fmt(file, MAX_PATH, L"%ls\\reAL.ini", dir);
    if (!s_cut) ini_keys(file, exe, KEYS_FLAT | KEYS_EXE | KEYS_FILLED, keys, 160);
    if (keys[0]) fmt(one, 240, tr(L"%ls in its reAL.ini"), keys);
    fmt(file, MAX_PATH, L"%ls\\dsound.ini", dir);
    fmt(ds, MAX_PATH, L"%ls\\dsound.dll", dir);
    keys[0] = 0;
    if (!s_cut) ini_keys(file, exe, KEYS_FLAT | KEYS_DEFAULT | KEYS_EXE | KEYS_FILLED, keys, 160);
    if (keys[0]) fmt(two, 240, tr(is_real(ds) ? L"%ls in its dsound.ini" : L"%ls in its dsound.ini (once reAL is installed there)"), keys);
    if (one[0] && two[0]) fmt(out, n, tr(L"%ls and %ls"), one, two);
    else fmt(out, n, L"%ls", one[0] ? one : two);
}
/* what a known game needs put into the page's fields (saved and installed as anything else is) */
static void known_fill(int g)
{
    const int k = known_as(g);
    if (k < 0) return;
    for (const WCHAR *s = s_known[k].set; *s; ) {
        const WCHAR *v = s + lstrlenW(s) + 1;
        const int i = gset_index(s);
        if (i >= 0 && s_gset[i].options) combo_set(s_gset[i].ctl, v, 0);
        else if (i >= 0) SetWindowTextW(s_gset[i].ctl, v);
        s = v + lstrlenW(v) + 1;
    }
    if (s_known[k].winmm) CheckDlgButton(s_wnd, ID_WINMM, BST_CHECKED);
    xpnote_update();
    status(!s_known[k].set[0] ? L"Filled in for %ls (%ls). Now Install reAL, with winmm.dll." :
           s_known[k].winmm ? L"Filled in for %ls (%ls). Now Save for this game, and Install reAL, with winmm.dll."
                            : L"Filled in for %ls (%ls). Now Save for this game, and Install reAL.", s_known[k].title, tr(s_known[k].note));
}
static void game_load(int g)
{
    WCHAR fini[MAX_PATH], v[MAX_PATH], title[MAX_PATH + 100], dir[MAX_PATH];
    const WCHAR *fs, *us = g < 0 ? NULL : name_of(s_games[g]);
    show_page(g);
    if (g < 0) { SetWindowTextW(s_gamebox, tr(L"What a game needs otherwise than the rest")); return; }
    game_place(g, IN_FOLDER, fini, &fs);
    fmt(title, MAX_PATH + 100, tr(L"What %ls needs otherwise than the rest"), name_of(s_games[g]));
    SetWindowTextW(s_gamebox, title);
    int in_folder = 0, in_user = 0;
    for (int i = 0; i < NGSET; i++) {
        int has = ini_get_old_in(fini, fs, s_gset[i].key, v) && v[0];
        in_folder |= has;
        if (!has) in_user |= has = ini_get_old_in(s_ini, us, s_gset[i].key, v) && v[0];
        if (!s_gset[i].options) { SetWindowTextW(s_gset[i].ctl, has ? v : L""); continue; }
        SendMessageW(s_gset[i].ctl, CB_RESETCONTENT, 0, 0);
        SendMessageW(s_gset[i].ctl, CB_ADDSTRING, 0, (LPARAM)tr(AS_ALL));
        fill(s_gset[i].ctl, s_gset[i].options);
        if (has) combo_set(s_gset[i].ctl, v, 0); else SendMessageW(s_gset[i].ctl, CB_SETCURSEL, 0, 0);
    }
    /* (where they are now; for a game with none, its folder if that can be written) */
    const int user = !s_homeless && can_be_section(us);
    folder_of(s_games[g], dir);
    SendMessageW(s_where, CB_SETCURSEL, user && !in_folder && (in_user || !can_write_in(dir)) ? IN_USER : IN_FOLDER, 0);
    EnableWindow(s_where, user);
    xpnote_update();
    game_elsewhere(g);
    refresh_winmm(g);
}
static void game_save(int g)
{
    WCHAR ini[MAX_PATH], other[MAX_PATH], v[MAX_PATH], had[MAX_PATH];
    const WCHAR *section, *osection;
    if (g < 0) return;
    if (!game_ini(g, ini)) { status(L"The game's folder has too long a name"); return; }
    const int where = SendMessageW(s_where, CB_GETCURSEL, 0, 0) == IN_USER ? IN_USER : IN_FOLDER;
    game_place(g, where, ini, &section);
    game_place(g, !where, other, &osection);
    int any = 0;
    DWORD err = 0;
    for (int i = 0; i < NGSET; i++) {      /* (a number reAL would not take as typed: nothing saved) */
        if (s_gset[i].options) continue;
        field_value(s_gset[i].ctl, v);
        if (!ini_get_old_in(ini, section, s_gset[i].key, had) && !ini_get_old_in(other, osection, s_gset[i].key, had)) had[0] = 0;
        const WCHAR *why_not = v[0] && lstrcmpiW(v, had) ? bad_value(s_gset[i].key, v) : NULL;
        if (why_not) {
            SetFocus(s_gset[i].ctl);
            status(L"%ls: \"%ls\" is not %ls: nothing saved", tr(s_gset[i].label), v, why_not);
            return;
        }
    }
    if (where == IN_USER) CreateDirectoryW(s_appdir, NULL);
    for (int i = 0; i < NGSET && !err; i++) {
        int all;
        if (s_gset[i].options) {
            all = SendMessageW(s_gset[i].ctl, CB_GETCURSEL, 0, 0) == 0;
            GetWindowTextW(s_gset[i].ctl, v, MAX_PATH);
        } else {
            field_value(s_gset[i].ctl, v);
            all = !v[0];
        }
        any |= !all;
        /* (nothing of its own to take out: the file is left as it is, or unmade) */
        if (all && !ini_get_old_in(ini, section, s_gset[i].key, had)) continue;
        if (!ini_put_in(ini, section, s_gset[i].key, all ? NULL : v)) err = GetLastError() ? GetLastError() : ERROR_WRITE_FAULT;
    }
    int same = 0;                       /* (a section goes by the exe's name alone: is it another game's of the list too?) */
    for (int i = 0; i < s_ngames; i++) same |= i != g && !lstrcmpiW(name_of(s_games[i]), name_of(s_games[g]));
    /* (and out of the other place, once they are all in this one; but not out of a section another game may need) */
    DWORD left = 0;
    int shared = 0;
    for (int i = 0; i < NGSET && same && where == IN_FOLDER; i++) shared |= ini_get_old_in(other, osection, s_gset[i].key, had);
    for (int i = 0; i < NGSET && !err && !left && !shared; i++)
        if (ini_get_old_in(other, osection, s_gset[i].key, had) && !ini_put_in(other, osection, s_gset[i].key, NULL)) left = GetLastError() ? GetLastError() : ERROR_WRITE_FAULT;
    WCHAR wins[520] = L"";
    if (any && where == IN_USER) folder_wins(g, wins, 520);
    if (err) status(where == IN_FOLDER && IsWindowEnabled(s_where) ? L"Could not write %ls (%ls). Or keep them in your settings." : L"Could not write %ls (%ls)", ini, why(err));
    else if (left) status(where == IN_USER ? L"Saved, but the old ones could not be taken out, and go before these (%ls): %ls"
                                           : L"Saved, but the old ones could not be taken out (%ls): %ls", why(left), other);
    else if (shared) status(L"Saved %ls. What [%ls] has in your settings is left, as another game of the list has that name: it holds where this game has \"%ls\".",
                            ini, osection, tr(AS_ALL));
    else if (wins[0]) status(same ? L"Saved in your settings (for every game of the list with this exe name), but %ls goes before them: take it out there, or keep these in its folder"
                                  : L"Saved in your settings, but %ls goes before them: take it out there, or keep these in its folder", wins);
    else if (any && where == IN_USER && same) status(L"Saved %ls, for every game of the list whose exe has this name", ini);
    else if (where == IN_USER && same) status(L"None of these is set for [%ls] in your settings now, for every game of the list with this exe name", name_of(s_games[g]));
    else if (any) status(L"Saved %ls", ini);
    else status(L"%ls is as all games are", name_of(s_games[g]));
    game_elsewhere(g);
}

/* ------------------------------------------------------------------ installing */
static const WCHAR *const s_dll[2] = { L"dsound", L"winmm" };

/* is reAL's `dll` in the folder of another game of the list whose exe has the same name as this one's? */
static int shared_name(int g, const WCHAR *dll)
{
    WCHAR dir[MAX_PATH], path[MAX_PATH];
    for (int i = 0; i < s_ngames; i++) {
        if (i == g || lstrcmpiW(name_of(s_games[i]), name_of(s_games[g]))) continue;
        folder_of(s_games[i], dir);
        fmt(path, MAX_PATH, L"%ls\\%ls.dll", dir, dll);
        if (is_real(path)) return 1;
    }
    return 0;
}
/* a registry key with nothing in it removed (never one that holds a value or a key: RegDeleteKey would take the
 * values with it) */
static void drop_if_empty(const WCHAR *key)
{
    HKEY k;
    DWORD values = 1, subkeys = 1;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_QUERY_VALUE, &k)) return;
    const LONG e = RegQueryInfoKeyW(k, NULL, NULL, NULL, &subkeys, NULL, NULL, &values, NULL, NULL, NULL, NULL);
    RegCloseKey(k);
    if (!e && !values && !subkeys) RegDeleteKeyW(HKEY_CURRENT_USER, key);
}
/* under Wine: the game loads a DLL from its folder only with an override, which is kept by the exe's name alone.
 * One that is there already (the user's, or install.sh's) is left as it is and stays when reAL goes; one made here
 * is noted in the configurator's file and goes with reAL, unless it has been changed since or another game of the
 * same name still needs it.  Setting: 1 if one was there already that may keep reAL from loading (`was`: it) */
static int wine_override(int g, const WCHAR *dll, int on, WCHAR *was)
{
    static const WCHAR ours_is[] = L"native,builtin";
    WCHAR key[MAX_PATH + 64], note[MAX_PATH + 16], ini[MAX_PATH], v[64] = L"";
    DWORD size = sizeof(v) - sizeof(WCHAR), type = 0;
    HKEY k;
    int other = 0;
    if (!s_wine) return 0;
    ini_path(ini);
    fmt(key, MAX_PATH + 64, L"Software\\Wine\\AppDefaults\\%ls\\DllOverrides", name_of(s_games[g]));
    fmt(note, MAX_PATH + 16, L"%ls|%ls", name_of(s_games[g]), dll);
    if (on) {
        if (RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, NULL, 0, KEY_SET_VALUE | KEY_QUERY_VALUE, NULL, &k, NULL)) return 0;
        const LONG e = RegQueryValueExW(k, dll, NULL, &type, (BYTE *)v, &size);
        if (e == ERROR_FILE_NOT_FOUND) {
            RegSetValueExW(k, dll, 0, REG_SZ, (const BYTE *)ours_is, sizeof(ours_is));
            WritePrivateProfileStringW(L"overrides", note, L"1", ini);
        } else if (e || type != REG_SZ || (lstrcmpiW(v, ours_is) && lstrcmpiW(v, L"native"))) {
            other = 1;
            if (was) lstrcpynW(was, e || type != REG_SZ ? L"?" : v, 64);
        }
        RegCloseKey(k);
        return other;
    }
    if (!GetPrivateProfileIntW(L"overrides", note, 0, ini) || shared_name(g, dll)) return 0;
    WritePrivateProfileStringW(L"overrides", note, NULL, ini);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_SET_VALUE | KEY_QUERY_VALUE, &k)) return 0;
    /* (still as it was made: changed since, it is the user's) */
    if (!RegQueryValueExW(k, dll, NULL, &type, (BYTE *)v, &size) && type == REG_SZ && !lstrcmpiW(v, ours_is)) RegDeleteValueW(k, dll);
    RegCloseKey(k);
    drop_if_empty(key);
    fmt(key, MAX_PATH + 64, L"Software\\Wine\\AppDefaults\\%ls", name_of(s_games[g]));
    drop_if_empty(key);
    return 0;
}

/* a file that may be read-only (games off a CD) made writable, to be written over or removed */
static void unlock(const WCHAR *path)
{
    const DWORD a = GetFileAttributesW(path);
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_READONLY)) SetFileAttributesW(path, a & ~FILE_ATTRIBUTE_READONLY);
}

static void install(int g, int with_winmm)
{
    WCHAR dir[MAX_PATH], src[2][MAX_PATH], dst[2][MAX_PATH], bak[2][MAX_PATH], was[64] = L"";
    int todo[2], blocked = 0;
    if (g < 0) return;
    folder_of(s_games[g], dir);
    const int bits = is_32bit(s_games[g]);
    if (bits < 0) { status(L"%ls is not there, or is not a program", s_games[g]); return; }
    if (!bits) { status(L"%ls is not a 32-bit program (64-bit, as a rule). reAL is 32-bit: its DLLs would only keep the game from starting.", name_of(s_games[g])); return; }
    if (!lstrcmpiW(dir, s_dir)) { status(L"%ls is in the configurator's own folder: reAL's DLLs are beside it already", name_of(s_games[g])); return; }
    /* (everything looked at before anything is touched.  A winmm.dll of reAL's that the game has already is brought
     * up to date with dsound.dll, box or no box: the two go together) */
    s_cut = 0;
    for (int d = 0; d < 2; d++) {
        fmt(src[d], MAX_PATH, L"%ls\\%ls.dll", s_dir, s_dll[d]);
        fmt(dst[d], MAX_PATH, L"%ls\\%ls.dll", dir, s_dll[d]);
        fmt(bak[d], MAX_PATH, L"%ls.reAL-backup", dst[d]);
        todo[d] = d == 0 || with_winmm || is_real(dst[d]);
        if (!todo[d]) continue;
        if (s_cut) { status(L"The game's folder has too long a name"); return; }
        if (!is_real(src[d])) { status(L"reAL's %ls.dll is not beside the configurator (%ls)", s_dll[d], src[d]); return; }
        if (exists(dst[d]) && !is_real(dst[d]) && exists(bak[d])) {
            status(L"%ls.dll and %ls.dll.reAL-backup in %ls are both the game's own: remove one, the configurator will not choose", s_dll[d], s_dll[d], dir);
            return;
        }
    }
    for (int d = 0; d < 2; d++) {
        if (!todo[d]) continue;
        /* (a DLL of someone else's there is kept, to be put back; and put back at once if reAL's cannot be copied) */
        const int foreign = exists(dst[d]) && !is_real(dst[d]);
        if (foreign && !MoveFileW(dst[d], bak[d])) { status(L"Could not set aside the game's own %ls.dll (%ls)", s_dll[d], why(GetLastError())); return; }
        unlock(dst[d]);
        if (!CopyFileW(src[d], dst[d], FALSE)) {
            const DWORD err = GetLastError();
            if (foreign) MoveFileW(bak[d], dst[d]);
            status(L"Could not copy %ls.dll (%ls) to %ls", s_dll[d], why(err), dir);
            return;
        }
        if (wine_override(g, s_dll[d], 1, was)) blocked = d + 1;
    }
    if (blocked) status(L"Installed in %ls, but Wine has %ls=%ls set for %ls already: left as it is, and reAL may not load", dir, s_dll[blocked - 1], was, name_of(s_games[g]));
    else status(s_wine ? L"Installed in %ls (with Wine's overrides for the game)" : L"Installed in %ls", dir);
}

static void uninstall(int g)
{
    WCHAR dir[MAX_PATH], dst[MAX_PATH], bak[MAX_PATH];
    int removed = 0, back = 0;
    if (g < 0) return;
    folder_of(s_games[g], dir);
    for (int d = 0; d < 2; d++) {
        s_cut = 0;
        fmt(dst, MAX_PATH, L"%ls\\%ls.dll", dir, s_dll[d]);
        fmt(bak, MAX_PATH, L"%ls.reAL-backup", dst);
        if (s_cut) { status(L"The game's folder has too long a name"); return; }
        if (is_real(dst)) {
            unlock(dst);
            if (!DeleteFileW(dst)) { status(L"Could not remove %ls.dll (%ls) from %ls", s_dll[d], why(GetLastError()), dir); return; }
            wine_override(g, s_dll[d], 0, NULL);
            removed++;
        }
        /* (the game's own, set aside: back in its place, also where an install was cut short) */
        if (!exists(dst) && exists(bak)) {
            if (!MoveFileW(bak, dst)) { status(L"Could not put the game's own %ls.dll back (%ls): it is %ls", s_dll[d], why(GetLastError()), bak); return; }
            back++;
        }
    }
    if (!removed && !back) status(L"reAL is not installed in %ls", dir);
    else status(back ? L"Removed from %ls (its settings are left); the game's own DLL is back" : L"Removed from %ls (its settings are left)", dir);
}

/* reDM as DirectMusic's server, for a game that creates DirectMusic before it loads dsound.dll: a copy of
 * dsound.dll under the name reDM.dll registers itself, through regsvr32 (in a process of its own: reAL's DLL would
 * make itself at home in this one), which on Windows is started with the administrator's rights the machine's
 * classes need.  Its exit code says how it went */
static void redm_register(int on)
{
    WCHAR dll[MAX_PATH], redm[MAX_PATH], args[MAX_PATH + 16];
    s_cut = 0;
    fmt(dll, MAX_PATH, L"%ls\\dsound.dll", s_dir);
    fmt(redm, MAX_PATH, L"%ls\\reDM.dll", s_dir);
    fmt(args, MAX_PATH + 16, L"%ls\"%ls\"", on ? L"" : L"/u ", redm);
    if (s_cut) { status(L"The configurator's folder has too long a name"); return; }
    if (on) {
        if (!is_real(dll)) { status(L"reAL's dsound.dll is not beside the configurator"); return; }
        unlock(redm);
        if (!CopyFileW(dll, redm, FALSE)) { status(L"Could not make reDM.dll (%ls) in %ls", why(GetLastError()), s_dir); return; }
    } else if (!exists(redm)) { status(L"There is no reDM.dll beside the configurator: nothing was registered from here"); return; }
    /* (seen, and not silent: Windows asks for the rights by regsvr32's name, and it says itself how it went.  A program
     * that starts another out of sight with those rights is what virus scanners look for) */
    SHELLEXECUTEINFOW x = { .cbSize = sizeof(x), .fMask = SEE_MASK_NOCLOSEPROCESS, .hwnd = s_wnd, .lpVerb = s_wine ? L"open" : L"runas",
                            .lpFile = L"regsvr32.exe", .lpParameters = args, .nShow = SW_SHOWNORMAL };
    if (!s_wine) status(L"Windows asks for the administrator's rights, then regsvr32 says how it went...");
    if (!ShellExecuteExW(&x) || !x.hProcess) {
        status(GetLastError() == ERROR_CANCELLED ? L"Not done: the administrator's rights were not given" : L"Could not start regsvr32");
        return;
    }
    DWORD code = 1;
    EnableWindow(s_wnd, FALSE);         /* (its message is up until it is answered: this window goes on being drawn) */
    while (MsgWaitForMultipleObjects(1, &x.hProcess, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1) {
        MSG m;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) { PostQuitMessage((int)m.wParam); CloseHandle(x.hProcess); return; }
            TranslateMessage(&m); DispatchMessageW(&m);
        }
    }
    EnableWindow(s_wnd, TRUE);
    SetForegroundWindow(s_wnd);
    GetExitCodeProcess(x.hProcess, &code);
    CloseHandle(x.hProcess);
    if (code) status(on ? L"regsvr32 could not register reDM.dll (it gave %lu)" : L"regsvr32 could not unregister reDM.dll (it gave %lu)", code);
    else status(on ? L"%ls is DirectMusic's server now (register again after putting a newer reAL here)"
                   : L"DirectMusic's server is what it was before %ls", redm);
}

/* DirectSound made through COM (CoCreateInstance; Hot Wheels: Beat That!, for one) loads Windows' own dsound.dll
 * and never sees the one beside the game.  The two classes pointed at the reAL beside this program, for this Windows
 * user: what tools/dsound-com-redirect.reg does by hand.  It holds for every 32-bit program of the user's that does
 * the same (few do), not for programs run as administrator, and not under Wine, whose COM ignores per-user classes.
 * (This program is 32-bit: Windows keeps these keys under Wow6432Node for it, where 32-bit games look.) */
static const WCHAR *const s_clsid[2] = { L"{3901CC3F-84B5-4FA4-BA35-AA8172B8A09B}", L"{47D4D946-62E8-11CF-93BC-444553540000}" };
static void com_redirect(int on)
{
    WCHAR dll[MAX_PATH], key[160], sub[200], now[MAX_PATH], kept[MAX_PATH] = L"";
    if (s_wine) { status(L"Not under Wine: its COM ignores per-user classes (the game's DLL override does the work there)"); return; }
    s_cut = 0;
    fmt(dll, MAX_PATH, L"%ls\\dsound.dll", s_dir);
    if (s_cut) { status(L"The configurator's folder has too long a name"); return; }
    if (on && !is_real(dll)) { status(L"reAL's dsound.dll is not beside the configurator"); return; }
    LONG err = 0;
    int left = 0, gone = 0;
    for (int c = 0; c < 2; c++) {
        fmt(key, 160, L"Software\\Classes\\CLSID\\%ls", s_clsid[c]);
        fmt(sub, 200, L"%ls\\InprocServer32", key);
        if (!on) {
            /* (only what points at a reAL, or at a file that is gone: someone else's redirect is theirs, and so is
             * one that cannot be made out) */
            DWORD size = sizeof(now);
            now[0] = 0;
            const LONG got = RegGetValueW(HKEY_CURRENT_USER, sub, NULL, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, NULL, now, &size);
            if (got == ERROR_FILE_NOT_FOUND) continue;
            const int full = !got && now[0] && now[1] == L':' && now[2] == L'\\';
            if (!(full && (is_real(now) || !exists(now)))) {
                left = 1;
                lstrcpynW(kept, got ? tr(L"something that cannot be read") : now, MAX_PATH);
                continue;
            }
            const LONG e = RegDeleteTreeW(HKEY_CURRENT_USER, key);
            if (e && e != ERROR_FILE_NOT_FOUND) err = e; else gone = 1;
            continue;
        }
        static const WCHAR *const name[2] = { L"DirectSound 8 (redirected to reAL)", L"DirectSound (redirected to reAL)" };
        HKEY k, in;
        LONG e = RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, NULL, 0, KEY_WRITE, NULL, &k, NULL);
        if (!e) {
            RegSetValueExW(k, NULL, 0, REG_SZ, (const BYTE *)name[c], (lstrlenW(name[c]) + 1) * sizeof(WCHAR));
            e = RegCreateKeyExW(k, L"InprocServer32", 0, NULL, 0, KEY_WRITE, NULL, &in, NULL);
            if (!e) {
                e = RegSetValueExW(in, NULL, 0, REG_SZ, (const BYTE *)dll, (lstrlenW(dll) + 1) * sizeof(WCHAR));
                RegSetValueExW(in, L"ThreadingModel", 0, REG_SZ, (const BYTE *)L"Both", sizeof(L"Both"));
                RegCloseKey(in);
            }
            RegCloseKey(k);
        }
        if (e) err = e;
    }
    if (err) status(L"The registry would not have it (error %ld)", err);
    else if (left) status(gone ? L"DirectSound through COM points at %ls, which is not reAL's: left alone (the other class was reAL's and is undone)"
                               : L"DirectSound through COM points at %ls, which is not reAL's: left alone", kept);
    else if (on) status(L"DirectSound through COM now comes from %ls, for this Windows user (undo it before moving or removing that folder)", dll);
    else status(L"DirectSound through COM is Windows' own again");
}

static void add_game(void)
{
    WCHAR file[MAX_PATH] = L"";
    OPENFILENAMEW o = { .lStructSize = sizeof(o), .hwndOwner = s_wnd, .lpstrFilter = filter_in(L"Games (*.exe)\0*.exe\0All files\0*.*\0"),
                        .lpstrFile = file, .nMaxFile = MAX_PATH, .lpstrTitle = tr(L"Pick the game's exe"),
                        .Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR };
    if (!GetOpenFileNameW(&o)) return;
    for (int i = 0; i < s_ngames; i++) if (!lstrcmpiW(s_games[i], file)) { list_fill(i); return; }
    if (s_ngames == MAXGAMES) { status(L"The list is full"); return; }
    if (is_32bit(file) == 0) { status(L"%ls is not a 32-bit program (64-bit, as a rule): reAL is 32-bit and cannot serve it", name_of(file)); return; }
    lstrcpynW(s_games[s_ngames++], file, MAX_PATH);
    games_save();
    list_fill(s_ngames - 1);
}

/* ------------------------------------------------------------------ the window */
/* (text: English) */
static HWND make(const WCHAR *cls, const WCHAR *text, DWORD style, int x, int y, int w, int h, int id)
{
    const int edged = !lstrcmpW(cls, WC_LISTVIEWW) || !lstrcmpW(cls, L"EDIT");
    HWND c = CreateWindowExW(edged ? WS_EX_CLIENTEDGE : 0, cls, tr(text), WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h),
                             s_wnd, (HMENU)(INT_PTR)id, s_inst, NULL);
    SendMessageW(c, WM_SETFONT, (WPARAM)s_font, TRUE);
    if (s_dark) SetWindowTheme(c, L"", L"");        /* (see wWinMain) */
    if (s_nctl < (int)(sizeof(s_ctl) / sizeof(*s_ctl))) { s_ctl[s_nctl].h = c; s_ctl[s_nctl].page = s_mk_page; s_ctl[s_nctl++].when = s_mk_when; }
    return c;
}
/* of an English text, in the language and in the layout's units, as make() takes them */
static int text_width(const WCHAR *t)
{
    t = tr(t);
    HDC dc = GetDC(s_wnd);
    HFONT old = SelectObject(dc, s_font);
    SIZE z = { 0, 0 };
    GetTextExtentPoint32W(dc, t, lstrlenW(t), &z);
    SelectObject(dc, old);
    ReleaseDC(s_wnd, dc);
    return MulDiv(z.cx, 96, s_dpi) + 1;
}
static int larger(int a, int b) { return a > b ? a : b; }
static int button_width(const WCHAR *t, int least) { return larger(text_width(t) + 24, least); }
static int widest(const WCHAR *options)
{
    int w = 0;
    for (const WCHAR *o = options; o && *o; o += lstrlenW(o) + 1) w = larger(w, text_width(o));
    return w;
}

#define TOP 114         /* where a page starts, under the tabs */
#define ROW 30

/* what is said at the foot of the pages of settings, and above the reAL page's */
#define EVERY_GAME L"These settings are for every game. What one game needs otherwise is on the Games page."
#define SELDOM L"Seldom touched. Without the fixes reAL behaves as ALchemy and Microsoft's DirectSound do, which is for comparing with them."
#define COM_DS L"DirectSound made through COM, from the reAL beside this program:"
#define COM_DM L"DirectMusic made before dsound.dll is loaded (reDM.dll):"
#define WINDOWS_ONLY L"(Windows only)"
#define WITH_WINMM L"with winmm.dll (waveOut, MIDI and A3D games)"
#define SAVE_GAME L"Save for this game"
#define LISTEN L"Listen and compare..."
#define CHECKBOX 26                     /* (the box and the gap after it) */
#define ARROW 34                        /* a drop-down's, and its margins */
static const struct { const WCHAR *t; int id, least, gap; } s_gbutton[4] = {     /* the row under the list */
    { L"Add game...", ID_ADD, 96, 6 }, { L"Remove from list", ID_REMOVE, 120, 22 }, { L"Install reAL", ID_INSTALL, 100, 6 }, { L"Uninstall", ID_UNINSTALL, 84, 12 } };

/* the Games page's columns: each as wide as its labels and its widest choice need in the system's font (one wider than
 * Segoe UI, as Tahoma or Wine's, still shows "(all games)" whole).  Their widths together */
enum { GCOLS = (NGSET + GROWS - 1) / GROWS, GGAP = 12 };
static int game_columns(int *lw, int *fw)
{
    int used = GGAP * (GCOLS - 1);
    for (int c = 0; c < GCOLS; c++) lw[c] = fw[c] = 0;
    for (int i = 0; i < NGSET; i++) {
        const int c = i / GROWS;
        lw[c] = larger(lw[c], text_width(s_gset[i].label) + 10);
        fw[c] = larger(fw[c], text_width(AS_ALL) + (s_gset[i].options ? ARROW : 14));
        if (s_gset[i].options) fw[c] = larger(fw[c], widest(s_gset[i].options) + ARROW);
    }
    lw[GCOLS - 1] = larger(lw[GCOLS - 1], text_width(L"Kept in") + 10);
    fw[GCOLS - 1] = larger(fw[GCOLS - 1], widest(WHERES) + ARROW);
    for (int c = 0; c < GCOLS; c++) used += lw[c] + fw[c];
    return used;
}
/* a page of settings: rows in each of its two columns (the checkboxes after the rest), its labels' width in each (one long
 * label leaves the other column's fields alone), and how wide each has to be */
static void page_columns(int page, int *rows, int labelw[2], int need[2])
{
    int n = page == PAGE_SOUND, k = 0, field[2] = { 0, 0 };     /* (the button under HRTF has a row) */
    for (int i = 0; i < NSET; i++) n += s_set[i].page == page;
    *rows = (n + 1) / 2;
    labelw[0] = labelw[1] = need[0] = need[1] = 0;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < NSET; i++) {
            const setting *t = &s_set[i];
            if (t->page != page || (t->type == T_CHECK) != pass) continue;
            const int c = k++ / *rows & 1;
            if (pass) { need[c] = larger(need[c], text_width(t->label) + CHECKBOX); continue; }
            labelw[c] = larger(labelw[c], text_width(t->label) + 10);
            int f = t->options ? widest(t->options) + ARROW : 80;
            if (t->cue) f = larger(f, text_width(t->cue) + 14);
            f += t->filter ? 34 : 0;
            if (!lstrcmpW(t->key, L"hrtf")) { f = larger(f, button_width(LISTEN, 0)); k++; }
            field[c] = larger(field[c], f);
        }
    for (int c = 0; c < 2; c++) need[c] = larger(need[c], labelw[c] + field[c]);
}
static const WCHAR *running(void) { return s_wine ? L"Running under Wine: installing also sets the game's DLL overrides" : L"Running on Windows"; }
#define PGAP 16                         /* between a page's two columns */
static int langbox_width(void) { int w = 0; for (int i = 0; i < NLANG; i++) w = larger(w, text_width(s_langs[i].name)); return w + ARROW; }
/* the window's width, for the longest texts there are in the language */
static int width_needed(void)
{
    int w = WIDE, row = 24 + text_width(WITH_WINMM) + CHECKBOX, lw[GCOLS], fw[GCOLS], labelw[2], need[2], rows;
    for (int i = 0; i < 4; i++) row += button_width(s_gbutton[i].t, s_gbutton[i].least) + s_gbutton[i].gap;
    w = larger(w, row);
    w = larger(w, game_columns(lw, fw) + 56);
    for (int page = PAGE_SOUND; page <= PAGE_REAL; page++) {
        page_columns(page, &rows, labelw, need);
        w = larger(w, need[0] + need[1] + PGAP + 56);
    }
    w = larger(w, text_width(EVERY_GAME) + 24);
    w = larger(w, text_width(SELDOM) + 56);
    const int com = larger(button_width(L"Redirect", 84), button_width(L"Register", 84)) + larger(button_width(L"Undo", 84), button_width(L"Unregister", 84)) + 6;
    w = larger(w, larger(text_width(COM_DS) + (s_wine ? text_width(WINDOWS_ONLY) + 10 : 0), text_width(COM_DM)) + 12 + com + 56);
    return larger(w, 150 + text_width(running()) + langbox_width() + 24);
}

/* the language Windows is in, of those there are, or English */
static int windows_lang(void)
{
    const LANGID own = GetUserDefaultUILanguage();
    const int sub = SUBLANGID(own);
    if (PRIMARYLANGID(own) == LANG_CHINESE)
        return sub == SUBLANG_CHINESE_TRADITIONAL || sub == SUBLANG_CHINESE_HONGKONG || sub == SUBLANG_CHINESE_MACAU ? LANG_ZH_TW : LANG_ZH_CN;
    for (int i = 0; i < NLANG; i++) if (PRIMARYLANGID(own) == s_langs[i].id) return i;
    return LANG_EN;
}
/* the font of the language's own letters where the system's has them only from a font it falls back on (another East Asian
 * one, perhaps, which draws some of them differently) */
static int CALLBACK font_there(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD type, LPARAM p) { (void)lf; (void)tm; (void)type; *(int *)p = 1; return 0; }
static void font_for_language(LOGFONTW *lf)
{
    const WCHAR *const own = s_wine ? s_langs[s_lang].wine : windows_lang() == s_lang ? NULL : s_langs[s_lang].fonts;
    if (!own) return;
    HDC dc = GetDC(NULL);
    for (const WCHAR *f = own; *f; f += lstrlenW(f) + 1) {
        LOGFONTW q = { .lfCharSet = DEFAULT_CHARSET };
        int there = 0;
        lstrcpynW(q.lfFaceName, f, LF_FACESIZE);
        EnumFontFamiliesExW(dc, &q, font_there, (LPARAM)&there, 0);
        if (there) { lstrcpynW(lf->lfFaceName, f, LF_FACESIZE); lf->lfCharSet = DEFAULT_CHARSET; break; }
    }
    ReleaseDC(NULL, dc);
}
static void make_fonts(void)
{
    NONCLIENTMETRICSW m = { .cbSize = sizeof(m) };
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(m), &m, 0);
    LOGFONTW lf = m.lfMessageFont;
    lf.lfHeight = MulDiv(lf.lfHeight, s_dpi, s_sysdpi);
    LOGFONTW logo = lf;
    font_for_language(&lf);
    if (s_font) DeleteObject(s_font);
    s_font = CreateFontIndirectW(&lf);
    logo.lfHeight = -S(44); logo.lfWeight = FW_BOLD;
    if (s_logo) DeleteObject(s_logo);
    s_logo = CreateFontIndirectW(&logo);
}
/* the window as large as its contents need.  (It cannot be resized: on a screen too small for it at this scale, a smaller
 * scale that fits) */
static void size_window(void)
{
    RECT area = { 0, 0, 0, 0 }, r, now;
    MONITORINFO on = { .cbSize = sizeof(on) };                  /* (the screen the window is on) */
    if (GetMonitorInfoW(MonitorFromWindow(s_wnd, MONITOR_DEFAULTTONEAREST), &on)) area = on.rcWork;
    for (s_dpi = s_sysdpi; ; s_dpi = s_dpi - 12 < 96 ? 96 : s_dpi - 12) {
        make_fonts();
        s_wide = width_needed();
        r = (RECT){ 0, 0, S(s_wide), S(HIGH) };
        AdjustWindowRectEx(&r, (DWORD)GetWindowLongW(s_wnd, GWL_STYLE), FALSE, (DWORD)GetWindowLongW(s_wnd, GWL_EXSTYLE));
        if (s_dpi <= 96 || area.bottom <= area.top || (r.bottom - r.top <= area.bottom - area.top && r.right - r.left <= area.right - area.left)) break;
    }
    /* (where it is, but whole on the screen where it grew) */
    GetWindowRect(s_wnd, &now);
    const int w = r.right - r.left, h = r.bottom - r.top;
    if (area.right > area.left && now.left + w > area.right) now.left = larger(area.right - w, area.left);
    if (area.bottom > area.top && now.top + h > area.bottom) now.top = larger(area.bottom - h, area.top);
    SetWindowPos(s_wnd, NULL, now.left, now.top, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
}

static void create(void)
{
    size_window();
    const int inner = s_wide - 24, boxed = s_wide - 56;         /* a page's width; that within its group box */

    /* the tabs are a strip; each page's controls lie under it */
    s_mk_page = 0; s_mk_when = 0;
    s_tab = make(WC_TABCONTROLW, L"", WS_TABSTOP | TCS_FOCUSNEVER, 12, 80, inner, 24, ID_TAB);
    static const WCHAR *const tabs[NPAGES] = { L"Games", L"Sound", L"reDM", L"reAL" };
    for (int i = 0; i < NPAGES; i++) {
        TCITEMW t = { .mask = TCIF_TEXT, .pszText = (WCHAR *)tr(tabs[i]) };
        SendMessageW(s_tab, TCM_INSERTITEMW, i, (LPARAM)&t);
    }

    /* Games: the list, installing, and the picked game's own settings */
    s_mk_page = PAGE_GAMES;
    s_list = make(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_TABSTOP, 12, TOP, inner, 102, ID_LIST);
    /* (Wine's second buffer is not mirrored with the window: its letters come out turned round) */
    ListView_SetExtendedListViewStyle(s_list, LVS_EX_FULLROWSELECT | (s_wine && s_langs[s_lang].rtl ? 0 : LVS_EX_DOUBLEBUFFER));
    WCHAR longest[128];
    fmt(longest, 128, tr(L" (here: %ls)"), L"10.10.10");
    const int state = larger(270, text_width(L"reAL ") + text_width(L"before 2.0") + text_width(L", with winmm.dll") + text_width(longest) + 16);
    const struct { const WCHAR *t; int w; } col[3] = { { L"Game", 150 }, { L"reAL", state }, { L"Folder", inner - 180 - state } };
    for (int i = 0; i < 3; i++) {
        LVCOLUMNW c = { .mask = LVCF_TEXT | LVCF_WIDTH, .pszText = (WCHAR *)tr(col[i].t), .cx = S(col[i].w) };
        ListView_InsertColumn(s_list, i, &c);
    }
    int bx = 12;
    for (int i = 0; i < 4; i++) {
        const int w = button_width(s_gbutton[i].t, s_gbutton[i].least);
        make(L"BUTTON", s_gbutton[i].t, WS_TABSTOP, bx, 224, w, 28, s_gbutton[i].id);
        bx += w + s_gbutton[i].gap;
    }
    /* (reAL's winmm.dll also brings reAL into a MIDI game that never loads dsound.dll: its first winmm call does) */
    make(L"BUTTON", WITH_WINMM, WS_TABSTOP | BS_AUTOCHECKBOX, bx, 228, text_width(WITH_WINMM) + CHECKBOX, 20, ID_WINMM);
    s_gamebox = make(L"BUTTON", L"", BS_GROUPBOX, 12, 262, inner, 252, ID_GROUP);
    s_mk_when = 2;
    make(L"STATIC", L"Add a game and pick it in the list. What it needs otherwise than the other games shows here; the settings for "
         L"all games are on the other pages.", SS_LEFT, 28, 288, boxed, 36, -1);
    s_mk_when = 1;
    {
        int lw[GCOLS], fw[GCOLS], gx[GCOLS];
        const int used = game_columns(lw, fw);
        for (int c = 0, x = 28; c < GCOLS; c++) {
            fw[c] += (boxed - used) / GCOLS;        /* (what is left over is shared among the fields) */
            gx[c] = x;
            x += lw[c] + fw[c] + GGAP;
        }
        for (int i = 0; i < NGSET; i++) {
            /* (GROWS to a column, and "Save for this game" takes the last column's empty foot) */
            const int c = i / GROWS, x = gx[c], y = 286 + (i % GROWS) * ROW;
            make(L"STATIC", s_gset[i].label, SS_LEFT, x, y + 4, lw[c], 18, -1);
            if (!s_gset[i].options) {
                s_gset[i].ctl = make(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, x + lw[c], y, fw[c], 23, ID_GAME0 + i);
                SendMessageW(s_gset[i].ctl, EM_SETCUEBANNER, TRUE, (LPARAM)tr(AS_ALL));
                continue;
            }
            s_gset[i].ctl = make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, x + lw[c], y, fw[c], 200, ID_GAME0 + i);
            SendMessageW(s_gset[i].ctl, CB_ADDSTRING, 0, (LPARAM)tr(AS_ALL));
            fill(s_gset[i].ctl, s_gset[i].options);
        }
        /* (above the save button, in the last column) */
        const int wc = GCOLS - 1, wy = 286 + (GROWS - 2) * ROW;
        make(L"STATIC", L"Kept in", SS_LEFT, gx[wc], wy + 4, lw[wc], 18, -1);
        s_where = make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, gx[wc] + lw[wc], wy, fw[wc], 200, ID_WHERE);
        fill(s_where, WHERES);
        const int sw = button_width(SAVE_GAME, 130), kw = button_width(KNOWN_LABEL, 0), right = s_wide - 24;
        make(L"BUTTON", SAVE_GAME, WS_TABSTOP, right - sw, 286 + (GROWS - 1) * ROW - 2, sw, 28, ID_SAVEGAME);
        /* (and under it, for a game known to need something) */
        s_gnotes = make(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 28, 286 + GROWS * ROW + 4, right - 40 - kw, 36, -1);
        s_knownb = make(L"BUTTON", KNOWN_LABEL, WS_TABSTOP, right - kw, 286 + GROWS * ROW + 6, kw, 28, ID_KNOWN);
    }

    /* Sound, reDM, reAL: the settings for every game, a row each in two columns, as wide as the labels are */
    s_mk_when = 0;
    for (int page = PAGE_SOUND; page <= PAGE_REAL; page++) {
        s_mk_page = page;
        int rows, labelw[2], width[2], k = 0, top = TOP + 26;
        page_columns(page, &rows, labelw, width);
        /* (halves, or as much more for the one that needs it) */
        const int height = 26 + rows * ROW + 46 + (page == PAGE_REAL ? 22 : 0), half = (boxed - PGAP) / 2;
        if (width[0] <= half && width[1] <= half) width[0] = half;
        else if (width[1] > half) width[0] = boxed - PGAP - width[1];
        width[1] = boxed - PGAP - width[0];
        make(L"BUTTON", L"", BS_GROUPBOX, 12, TOP, inner, height, -1);
        /* (said once, at the foot of each of these pages, and not in every box) */
        make(L"STATIC", EVERY_GAME, SS_LEFT, 12, 496, inner, 18, -1);
        if (page == PAGE_REAL) {
            make(L"STATIC", SELDOM, SS_LEFT, 28, top - 2, boxed, 18, -1);
            top += 22;
        }
        for (int pass = 0; pass < 2; pass++)
            for (int i = 0; i < NSET; i++) {
                setting *s = &s_set[i];
                if (s->page != page || (s->type == T_CHECK) != pass) continue;
                const int c = k / rows & 1, lw = labelw[c], x = c ? 28 + width[0] + PGAP : 28, y = top + (k % rows) * ROW,
                          cw = width[c] - lw - (s->filter ? 34 : 0);
                k++;
                if (s->type == T_CHECK) {
                    s->ctl = make(L"BUTTON", s->label, WS_TABSTOP | BS_AUTOCHECKBOX, x, y + 2, width[c], 20, ID_SET0 + i);
                    continue;
                }
                make(L"STATIC", s->label, SS_LEFT, x, y + 4, lw, 18, -1);
                if (s->type == T_LIST || s->type == T_COMBO) {
                    s->ctl = make(L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | (s->type == T_LIST ? CBS_DROPDOWNLIST : CBS_DROPDOWN | CBS_AUTOHSCROLL),
                                  x + lw, y, cw, 200, ID_SET0 + i);
                    fill(s->ctl, s->options);
                } else {
                    s->ctl = make(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, x + lw, y, cw, 23, ID_SET0 + i);
                    if (s->cue) SendMessageW(s->ctl, EM_SETCUEBANNER, TRUE, (LPARAM)tr(s->cue));
                }
                if (s->filter) make(L"BUTTON", L"...", WS_TABSTOP, x + lw + cw + 4, y - 1, 30, 25, ID_BROWSE0 + i);
                if (!lstrcmpW(s->key, L"hrtf")) {
                    make(L"BUTTON", LISTEN, WS_TABSTOP, x + lw, y + ROW - 1, cw + 34, 25, ID_LISTEN);
                    k++;
                }
            }
        const int sw = button_width(L"Save", 100);
        make(L"BUTTON", L"Save", WS_TABSTOP, s_wide - 24 - sw, TOP + height - 40, sw, 28, ID_SAVE);
        if (page == PAGE_REDM) s_xpnote = make(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 28, TOP + height - 34, boxed - sw - 8, 18, -1);

        if (page != PAGE_REAL) continue;
        /* the two COM registrations (the user's, whichever the game), their buttons after the longer of the labels */
        const int lw = larger(text_width(COM_DS), text_width(COM_DM)) + 12, y = TOP + height + 8,
                  b1 = larger(button_width(L"Redirect", 84), button_width(L"Register", 84)), b2 = larger(button_width(L"Undo", 84), button_width(L"Unregister", 84));
        make(L"BUTTON", L"Registered with Windows", BS_GROUPBOX, 12, y, inner, 96, -1);
        make(L"STATIC", COM_DS, SS_LEFT, 28, y + 28, lw, 18, -1);
        EnableWindow(make(L"BUTTON", L"Redirect", WS_TABSTOP, 28 + lw, y + 22, b1, 28, ID_COM), !s_wine);
        EnableWindow(make(L"BUTTON", L"Undo", WS_TABSTOP, 34 + lw + b1, y + 22, b2, 28, ID_UNCOM), !s_wine);
        if (s_wine) make(L"STATIC", WINDOWS_ONLY, SS_LEFT, 44 + lw + b1 + b2, y + 28, text_width(WINDOWS_ONLY) + 2, 18, -1);
        make(L"STATIC", COM_DM, SS_LEFT, 28, y + 60, lw, 18, -1);
        make(L"BUTTON", L"Register", WS_TABSTOP, 28 + lw, y + 54, b1, 28, ID_REG);
        make(L"BUTTON", L"Unregister", WS_TABSTOP, 34 + lw + b1, y + 54, b2, 28, ID_UNREG);
    }
    s_mk_page = 0;
    s_status = make(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 12, 520, inner, 36, ID_STATUS);    /* (two lines) */
    /* the languages, each by its own name: at the top of every page, to be found by someone who cannot read this one */
    const int box = langbox_width();
    s_langbox = make(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, s_wide - 12 - box, 24, box, 300, ID_LANG);
    for (int i = 0; i < NLANG; i++) SendMessageW(s_langbox, CB_ADDSTRING, 0, (LPARAM)s_langs[i].name);
    SendMessageW(s_langbox, CB_SETCURSEL, (WPARAM)s_lang, 0);

    SendMessageW(s_tab, TCM_SETCURSEL, (WPARAM)(s_page - 1), 0);
    WCHAR here[MAX_PATH];
    fmt(here, MAX_PATH, L"%ls\\dsound.dll", s_dir);
    real_info(here, s_here, 32);
    list_fill(s_ngames ? 0 : -1);
    settings_load();
    game_load(selected());
    status(L"The DLLs installed are the ones beside this program: %ls", s_dir);
}

/* ------------------------------------------------------------------ languages */
static void lang_load(void)
{
    WCHAR ini[MAX_PATH], v[16];
    ini_path(ini);
    GetPrivateProfileStringW(L"reALcfg", L"language", L"", v, 16, ini);
    s_lang = windows_lang();
    for (int i = 0; i < NLANG; i++) if (!lstrcmpiW(v, s_langs[i].code)) s_lang = i;
}
/* everything made again in another language, as it was: the page, the game picked, and what was changed and not saved */
static void relang(int lang)
{
    static WCHAR kept[NSET + NGSET][MAX_PATH];
    WCHAR ini[MAX_PATH];
    if (lang < 0 || lang >= NLANG || lang == s_lang) return;
    const int g = selected(), winmm = IsDlgButtonChecked(s_wnd, ID_WINMM), where = (int)SendMessageW(s_where, CB_GETCURSEL, 0, 0);
    LRESULT pick[NSET + NGSET];
    for (int i = 0; i < NSET + NGSET; i++) {
        HWND c = i < NSET ? s_set[i].ctl : s_gset[i - NSET].ctl;
        const WCHAR *o = i < NSET ? s_set[i].options : s_gset[i - NSET].options;
        pick[i] = i < NSET && s_set[i].type == T_CHECK ? SendMessageW(c, BM_GETCHECK, 0, 0) : o ? SendMessageW(c, CB_GETCURSEL, 0, 0) : CB_ERR;
        GetWindowTextW(c, kept[i], MAX_PATH);
    }
    /* (Windows' own language: nothing kept, so that it goes on being followed) */
    ini_path(ini);
    WritePrivateProfileStringW(L"reALcfg", L"language", lang == windows_lang() ? NULL : s_langs[lang].code, ini);
    s_lang = lang;
    RECT was;
    GetWindowRect(s_wnd, &was);
    SendMessageW(s_wnd, WM_SETREDRAW, FALSE, 0);
    while (s_nctl) DestroyWindow(s_ctl[--s_nctl].h);
    s_focus = NULL;
    const LONG ex = GetWindowLongW(s_wnd, GWL_EXSTYLE);
    SetWindowLongW(s_wnd, GWL_EXSTYLE, s_langs[lang].rtl ? ex | WS_EX_LAYOUTRTL : ex & ~WS_EX_LAYOUTRTL);
    SetWindowTextW(s_wnd, tr(L"reAL Configurator"));
    create();
    if (g > 0) ListView_SetItemState(s_list, g, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    for (int i = 0; i < NSET + (g >= 0 ? NGSET : 0); i++) {
        HWND c = i < NSET ? s_set[i].ctl : s_gset[i - NSET].ctl;
        if (i < NSET && s_set[i].type == T_CHECK) SendMessageW(c, BM_SETCHECK, (WPARAM)pick[i], 0);
        else if (i >= NSET && pick[i] == 0) SendMessageW(c, CB_SETCURSEL, 0, 0);        /* ("(all games)", whatever it is called) */
        else if (pick[i] != CB_ERR) combo_set(c, kept[i], 0);
        else SetWindowTextW(c, kept[i]);
    }
    if (g >= 0) { CheckDlgButton(s_wnd, ID_WINMM, (UINT)winmm); SendMessageW(s_where, CB_SETCURSEL, (WPARAM)where, 0); }
    xpnote_update();
    SendMessageW(s_wnd, WM_SETREDRAW, TRUE, 0);
    RedrawWindow(s_wnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    RedrawWindow(NULL, &was, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);      /* (what a narrower window leaves free) */
    SetFocus(s_langbox);
}

/* the header: the wordmark (re in ink, AL in marine blue, a bar under it) and what this is */
static void paint(HWND w)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(w, &ps);
    RECT band = { 0, 0, S(s_wide), S(72) };
    const COLORREF ink = GetSysColor(COLOR_WINDOWTEXT), accent = s_dark ? BLUE_LIGHT : BLUE;
    HBRUSH blue = CreateSolidBrush(accent);
    FillRect(dc, &band, GetSysColorBrush(COLOR_WINDOW));
    SetBkMode(dc, TRANSPARENT);
    HFONT old = SelectObject(dc, s_logo);
    SIZE re, al;
    GetTextExtentPoint32W(dc, L"re", 2, &re);
    GetTextExtentPoint32W(dc, L"AL", 2, &al);
    /* (in a mirrored window the wordmark is on the right, but itself not turned round: "re" is measured from the right) */
    const int rtl = s_langs[s_lang].rtl, x = S(16), end = x + re.cx + al.cx;
    SetTextColor(dc, ink);
    TextOutW(dc, rtl ? x + al.cx : x, S(4), L"re", 2);
    SetTextColor(dc, accent);
    TextOutW(dc, rtl ? x : x + re.cx, S(4), L"AL", 2);
    RECT bar = { x, S(60), end, S(64) };
    FillRect(dc, &bar, blue);
    SelectObject(dc, s_font);
    SetTextColor(dc, ink);
    WCHAR what[96];
    fmt(what, 96, tr(L"Configurator %ls"), s_version);
    const WCHAR *where = tr(running());
    TextOutW(dc, end + S(24), S(20), what, lstrlenW(what));
    TextOutW(dc, end + S(24), S(40), where, lstrlenW(where));
    SelectObject(dc, old);
    DeleteObject(blue);
    EndPaint(w, &ps);
}

static LRESULT CALLBACK proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: s_wnd = w; create(); return 0;
    case WM_PAINT: paint(w); return 0;
    case WM_RELANG: relang((int)wp); return 0;
    case WM_NOTIFY:
        if (((NMHDR *)lp)->idFrom == ID_TAB && ((NMHDR *)lp)->code == TCN_SELCHANGE) {
            s_page = (int)SendMessageW(s_tab, TCM_GETCURSEL, 0, 0) + 1;
            show_page(selected());
            if (!IsWindowVisible(GetFocus())) SetFocus(s_tab);      /* (the keyboard not left on a page that is gone) */
            return 0;
        }
        if (((NMHDR *)lp)->idFrom == ID_LIST && ((NMHDR *)lp)->code == LVN_ITEMCHANGED &&
            (((NMLISTVIEW *)lp)->uChanged & LVIF_STATE)) game_load(selected());
        return 0;
    case WM_COMMAND: {
        const int g = selected(), id = LOWORD(wp);
        if (id == ID_LANG) {            /* (posted: the box that says so goes too) */
            if (HIWORD(wp) == CBN_SELENDOK) PostMessageW(w, WM_RELANG, (WPARAM)SendMessageW(s_langbox, CB_GETCURSEL, 0, 0), 0);
            return 0;
        }
        if (id >= ID_BROWSE0 && id < ID_BROWSE0 + NSET) { browse(id - ID_BROWSE0); return 0; }
        if (HIWORD(wp) == CBN_SELCHANGE && (id == ID_SET0 + set_index(L"midisynth") || id == ID_GAME0 + gset_index(L"midisynth"))) {
            xpnote_update();
            return 0;
        }
        switch (id) {
        case ID_ADD: add_game(); break;
        case ID_LISTEN: listen_open(); break;
        case ID_REMOVE:
            if (g < 0) break;
            memmove(s_games[g], s_games[g + 1], (size_t)(s_ngames - g - 1) * sizeof(s_games[0]));
            s_ngames--;
            games_save();
            list_fill(g < s_ngames ? g : s_ngames - 1);
            game_load(selected());
            status(L"Taken off the list (nothing in the game's folder was touched)");
            break;
        case ID_INSTALL:
            if (g < 0) { status(L"Pick a game first"); break; }
            install(g, IsDlgButtonChecked(w, ID_WINMM) == BST_CHECKED);
            ListView_SetItemText(s_list, g, 1, (WCHAR *)state_of(s_games[g]));
            refresh_winmm(g);
            game_elsewhere(g);          /* (dsound.ini counts beside reAL's DLL alone) */
            break;
        case ID_UNINSTALL:
            if (g < 0) { status(L"Pick a game first"); break; }
            uninstall(g);
            ListView_SetItemText(s_list, g, 1, (WCHAR *)state_of(s_games[g]));
            refresh_winmm(g);
            game_elsewhere(g);          /* (dsound.ini counts beside reAL's DLL alone) */
            break;
        case ID_SAVE: settings_save(); break;
        case ID_SAVEGAME: game_save(g); break;
        case ID_KNOWN: known_fill(g); break;
        case ID_REG: redm_register(1); break;
        case ID_UNREG: redm_register(0); break;
        case ID_COM: com_redirect(1); break;
        case ID_UNCOM: com_redirect(0); break;
        }
        return 0;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        SetBkMode((HDC)wp, TRANSPARENT);
        SetTextColor((HDC)wp, GetSysColor(COLOR_BTNTEXT));
        return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
    case WM_SYSCOLORCHANGE:
        for (int i = 0; i < s_nctl; i++) SendMessageW(s_ctl[i].h, WM_SYSCOLORCHANGE, wp, lp);
        InvalidateRect(w, NULL, TRUE);
        return 0;
    /* (the control that had the keyboard has it again when the window comes back) */
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) s_focus = GetFocus();
        else if (!HIWORD(wp) && s_focus && IsWindowVisible(s_focus)) { SetFocus(s_focus); return 0; }
        break;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

/* where things are, what this runs on, the screen's scale and the language */
static void find_out(HINSTANCE inst)
{
    s_inst = inst;
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES | ICC_TAB_CLASSES };
    InitCommonControlsEx(&icc);
    GetModuleFileNameW(NULL, s_dir, MAX_PATH);
    s_dir[MAX_PATH - 1] = 0;
    WCHAR *s = wcsrchr(s_dir, L'\\');
    if (s) *s = 0;
    WCHAR appdata[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    /* (without one the list of games is kept beside the program, and settings for every game cannot be) */
    if (n && n < MAX_PATH - 24) fmt(s_appdir, MAX_PATH, L"%ls\\reAL", appdata);
    else { lstrcpynW(s_appdir, s_dir, MAX_PATH); s_homeless = 1; }
    fmt(s_ini, MAX_PATH, L"%ls\\reAL.ini", s_appdir);
    WCHAR win[MAX_PATH] = L"", self[MAX_PATH];
    GetWindowsDirectoryW(win, MAX_PATH - 12);
    fmt(s_base, MAX_PATH, L"%ls\\reAL.ini", win);
    GetModuleFileNameW(NULL, self, MAX_PATH);
    self[MAX_PATH - 1] = 0;
    if (!version_of(self, s_version, 32)) s_version[0] = 0;
    s_wine = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != NULL;
    const COLORREF face = GetSysColor(COLOR_BTNFACE);
    s_dark = GetRValue(face) * 3 + GetGValue(face) * 6 + GetBValue(face) < 1280;       /* (half of full brightness) */
    /* (a dark colour scheme: the visual styles would draw light controls on it; the plain ones follow the colours) */
    if (s_dark) SetThemeAppProperties(STAP_ALLOW_NONCLIENT);

    /* (the manifest says the program sizes itself for the screen's scale: Windows then does not stretch it, blurred) */
    HDC screen = GetDC(NULL);
    s_dpi = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(NULL, screen);
    if (s_dpi < 96) s_dpi = 96;
    /* (the layout is drawn for a font 11 dots high at 96 dots per inch, Tahoma 8 as Windows XP and Wine have it.  A
     * larger one, Segoe UI 9 or a text size set larger, makes the whole window larger with it, so that every label
     * and field keeps its room) */
    NONCLIENTMETRICSW nm = { .cbSize = sizeof(nm) };
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(nm), &nm, 0)) {
        /* (a positive height is the cell's, about 5/4 of the character's; one no larger than the layout's font at
         * this scale, rounded as Windows rounds it, leaves the scale as it is) */
        const LONG lh = nm.lfMessageFont.lfHeight;
        const int h = lh < 0 ? (lh < -1000 ? 1000 : (int)-lh) : lh > 1000 ? 800 : (int)(lh * 4 + 2) / 5;
        if (h > MulDiv(11, s_dpi, 96)) s_dpi = MulDiv(h, 96, 11);
    }
    s_sysdpi = s_dpi;
    lang_load();
    games_load();
}
static HWND open_window(void)
{
    WNDCLASSW wc = { .lpfnWndProc = proc, .hInstance = s_inst, .hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW),
                     .hIcon = LoadIconW(s_inst, MAKEINTRESOURCEW(1)),
                     .hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1), .lpszClassName = L"reALcfg" };
    RegisterClassW(&wc);
    return CreateWindowExW(s_langs[s_lang].rtl ? WS_EX_LAYOUTRTL : 0, L"reALcfg", tr(L"reAL Configurator"),
                           WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, CW_USEDEFAULT, CW_USEDEFAULT, S(WIDE), S(HIGH), NULL, NULL, s_inst, NULL);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show)
{
    (void)prev;
    /* (/sound, /redm, /real: to open on that page) */
    if (cmd && !lstrcmpiW(cmd, L"/sound")) s_page = PAGE_SOUND;
    else if (cmd && !lstrcmpiW(cmd, L"/redm")) s_page = PAGE_REDM;
    else if (cmd && !lstrcmpiW(cmd, L"/real")) s_page = PAGE_REAL;
    find_out(inst);
    HWND w = open_window();
    if (!w) return 1;
    ShowWindow(w, show);
    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        if (IsDialogMessageW(w, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
