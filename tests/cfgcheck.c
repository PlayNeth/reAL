/* cfgcheck - the configurator's window looked over in every language: every page is laid out for screens of several scales and
 * for several fonts, and each control measured.  Says what is cut off, on top of something else, outside the window or its box.
 *   cfgcheck.exe [status.txt] [only=<language>] [font=<file>] [shots]
 * status.txt: the status line's texts, one a line (tests/cfglang.py status), tried with paths and names in them.  shots: a picture
 * of each page in the first of the settings, <language>-<page>.bmp.  tests/cfgcheck.sh runs it.
 *
 * And every field is filled, saved, read again and emptied, on all pages, and with another language picked before saving.
 *
 * What went wrong in the past and is looked for: "(all games)" cut short in a larger font (2.3.0), a fourth column off the
 * window's edge (2.2.4), labels under their fields, and texts that grew.  It is reALcfg.c itself, with the screen, the font and
 * Windows' language made up.  Selawik is Microsoft's free font with Segoe UI's widths (font=: from a file). */
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <stdio.h>
static const struct trial { const char *what; int dpi, font; const WCHAR *face; int w, h; } s_trial[] = {
    { "as Windows XP or Wine", 96, 11, L"Tahoma", 1024, 738 }, { "Segoe UI's widths, 100%", 96, 12, L"Selawik", 1366, 728 },
    { "125%", 120, 15, L"Selawik", 1920, 1040 }, { "150%", 144, 18, L"Selawik", 1920, 1040 }, { "200%", 192, 24, L"Selawik", 3840, 2080 },
    { "a wide font", 96, 12, L"DejaVu Sans", 1920, 1040 }, { "text made larger", 96, 16, L"Selawik", 1920, 1040 },
    { "a small screen at 150%", 144, 18, L"Selawik", 1366, 728 },
};
#define NTRIAL (int)(sizeof(s_trial) / sizeof(*s_trial))
static const struct trial *s_t = s_trial;
static LANGID s_ui = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
static BOOL WINAPI made_up_spi(UINT a, UINT b, void *p, UINT d)
{
    if (!SystemParametersInfoW(a, b, p, d)) return FALSE;
    if (a == SPI_GETNONCLIENTMETRICS) {
        LOGFONTW *f = &((NONCLIENTMETRICSW *)p)->lfMessageFont;
        f->lfHeight = -s_t->font; f->lfWidth = 0;
        lstrcpyW(f->lfFaceName, s_t->face);
    }
    return TRUE;
}
static BOOL WINAPI made_up_screen(HMONITOR m, MONITORINFO *i) { (void)m; i->rcWork = i->rcMonitor = (RECT){ 0, 0, s_t->w, s_t->h }; return TRUE; }
static int WINAPI made_up_caps(HDC dc, int i) { return i == LOGPIXELSX ? s_t->dpi : GetDeviceCaps(dc, i); }
static LANGID WINAPI made_up_lang(void) { return s_ui; }
#undef SystemParametersInfoW
#define SystemParametersInfoW made_up_spi
#define GetDeviceCaps made_up_caps
#undef GetMonitorInfoW
#define GetMonitorInfoW made_up_screen
#define GetUserDefaultUILanguage made_up_lang
#define wWinMain configurator
#include "../config/reALcfg.c"
#undef GetDeviceCaps
#undef GetUserDefaultUILanguage

static int s_bad, s_seen;
static void out(const WCHAR *t) { char b[1600]; WideCharToMultiByte(CP_UTF8, 0, t, -1, b, sizeof(b), NULL, NULL); fputs(b, stdout); }
static void bad(int page, int game, const char *what, const WCHAR *t, int is, int room)
{
    static const char *const pages[] = { "", "Games", "Sound", "reDM", "reAL" };
    if (++s_bad > 400) return;
    printf("%ls, %s, %s%s: %s: \"", s_langs[s_lang].code, s_t->what, pages[page], page == PAGE_GAMES ? game ? " with a game" : " without one" : "", what);
    out(t);
    if (room) printf("\" (%d, room for %d)\n", is, room); else printf("\"\n");
}
static SIZE extent(HDC dc, const WCHAR *t) { SIZE z = { 0, 0 }; GetTextExtentPoint32W(dc, t, lstrlenW(t), &z); return z; }
/* the lines t takes in `width`, and its height; `word`: the widest word */
static int height_in(HDC dc, const WCHAR *t, int width, int *widest_)
{
    RECT r = { 0, 0, width, 0 };
    DrawTextW(dc, t, -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    *widest_ = r.right;
    return r.bottom;
}
static void look(int page, int game)
{
    RECT client, r[256];
    WCHAR t[1200], cls[32];
    HDC dc = GetDC(s_wnd);
    HFONT old = SelectObject(dc, s_font);
    GetClientRect(s_wnd, &client);
    const int line = extent(dc, L"Ag").cy;
    for (int i = 0; i < s_nctl; i++) {
        HWND c = s_ctl[i].h;
        SetRectEmpty(&r[i]);
        if (!(GetWindowLongW(c, GWL_STYLE) & WS_VISIBLE)) continue;
        s_seen++;
        GetWindowRect(c, &r[i]);
        MapWindowPoints(NULL, s_wnd, (POINT *)&r[i], 2);
        if (r[i].left > r[i].right) { const LONG x = r[i].left; r[i].left = r[i].right; r[i].right = x; }      /* (mirrored) */
        GetClassNameW(c, cls, 32);
        const DWORD kind = (DWORD)GetWindowLongW(c, GWL_STYLE) & BS_TYPEMASK;
        const int box = !lstrcmpiW(cls, L"BUTTON") && kind == BS_GROUPBOX, w = r[i].right - r[i].left, h = r[i].bottom - r[i].top;
        GetWindowTextW(c, t, 1200);
        if (r[i].left < 0 || r[i].top < 0 || r[i].right > client.right || r[i].bottom > client.bottom) bad(page, game, "outside the window", t[0] ? t : cls, r[i].right, client.right);
        if (!lstrcmpiW(cls, L"STATIC")) {
            int wide;
            if (c == s_gnotes || c == s_status) continue;                       /* (what is in them varies: below) */
            const int need = height_in(dc, t, w, &wide);
            if (need > h || wide > w) bad(page, game, "cut off", t, need > h ? need : wide, need > h ? h : w);
        } else if (box) {
            if (extent(dc, t).cx + S(20) > w) bad(page, game, "cut off", t, extent(dc, t).cx, w);
        } else if (!lstrcmpiW(cls, L"BUTTON")) {
            const int need = extent(dc, t).cx + (kind == BS_AUTOCHECKBOX ? MulDiv(13, s_dpi, 96) + 6 : S(10));
            if (need > w) bad(page, game, "cut off", t, need, w);
            if (line > h) bad(page, game, "too low", t, line, h);
        } else if (!lstrcmpiW(cls, L"COMBOBOX")) {
            const LRESULT n = SendMessageW(c, CB_GETCOUNT, 0, 0);
            for (LRESULT k = 0; k < n; k++) {
                SendMessageW(c, CB_GETLBTEXT, (WPARAM)k, (LPARAM)t);
                const int need = extent(dc, t).cx + MulDiv(17, s_dpi, 96) + 10;
                if (need > w) bad(page, game, "a choice cut off", t, need, w);
            }
        } else if (!lstrcmpiW(cls, L"EDIT")) {
            const WCHAR *cue = page == PAGE_GAMES ? tr(AS_ALL) : NULL;
            for (int k = 0; k < NSET; k++) if (s_set[k].ctl == c && s_set[k].cue) cue = tr(s_set[k].cue);
            if (cue && extent(dc, cue).cx + 10 > w) bad(page, game, "a field's hint cut off", cue, extent(dc, cue).cx + 10, w);
            if (w < S(40)) bad(page, game, "too narrow a field", cls, w, S(40));
        } else if (c == s_tab) {
            RECT q;
            SendMessageW(c, TCM_GETITEMRECT, NPAGES - 1, (LPARAM)&q);
            if (q.right > w) bad(page, game, "tabs past the edge", L"", q.right, w);
        } else if (c == s_list) {
            for (int k = 0; k < 3; k++) {
                LVCOLUMNW col = { .mask = LVCF_TEXT, .pszText = t, .cchTextMax = 200 };
                ListView_GetColumn(c, k, &col);
                if (extent(dc, t).cx + 12 > ListView_GetColumnWidth(c, k)) bad(page, game, "a column's head cut off", t, extent(dc, t).cx, ListView_GetColumnWidth(c, k));
            }
            static const WCHAR *const states[] = { L"game not found", L"another dsound.dll", L"not installed" };
            for (int k = 0; k < 3; k++) if (extent(dc, tr(states[k])).cx + 12 > ListView_GetColumnWidth(c, 1)) bad(page, game, "a state cut off", tr(states[k]), extent(dc, tr(states[k])).cx, ListView_GetColumnWidth(c, 1));
            WCHAR here[64];
            fmt(here, 64, tr(L" (here: %ls)"), L"10.10.10");
            fmt(t, 200, L"reAL %ls%ls%ls", tr(L"before 2.0"), tr(L", with winmm.dll"), here);
            if (extent(dc, t).cx + 12 > ListView_GetColumnWidth(c, 1)) bad(page, game, "a state cut off", t, extent(dc, t).cx + 12, ListView_GetColumnWidth(c, 1));
        }
        for (int k = 0; k < i; k++) {           /* on top of another?  (a group box holds others) */
            RECT x;
            if (IsRectEmpty(&r[k]) || !IntersectRect(&x, &r[i], &r[k]) || x.right - x.left < 2 || x.bottom - x.top < 2) continue;   /* (a dot: rounding) */
            WCHAR o[1200];
            GetClassNameW(s_ctl[k].h, cls, 32);
            const int kbox = !lstrcmpiW(cls, L"BUTTON") && ((DWORD)GetWindowLongW(s_ctl[k].h, GWL_STYLE) & BS_TYPEMASK) == BS_GROUPBOX;
            GetWindowTextW(s_ctl[k].h, o, 1200);
            if (box || kbox) {                  /* (in it whole, and below its title) */
                const RECT *b = box ? &r[i] : &r[k], *in = box ? &r[k] : &r[i];
                if (box && kbox) bad(page, game, "two boxes on each other", o, 0, 0);
                else if (in->left <= b->left || in->right >= b->right || in->bottom >= b->bottom || in->top < b->top + line / 2) bad(page, game, "over its box's edge", box ? o : t, 0, 0);
            } else { lstrcatW(o, L"\" and \""); lstrcatW(o, t); bad(page, game, "on top of each other", o, 0, 0); }
        }
    }
    /* the top: the name, what this runs on, and the languages */
    SelectObject(dc, s_logo);
    const int logo = extent(dc, L"re").cx + extent(dc, L"AL").cx;
    SelectObject(dc, s_font);
    const int end = S(40) + logo + extent(dc, tr(running())).cx, start = S(s_wide - 12 - langbox_width());
    if (end > start) bad(page, game, "under the languages", tr(running()), end, start);
    /* the lines whose text varies: two lines each */
    int wide;
    if (page == PAGE_GAMES && game) {
        WCHAR keys[200];
        const int room = S(s_wide - 24 - 40 - button_width(KNOWN_LABEL, 0));
        fmt(keys, 200, L"log=2, buffers=6 (%ls); buffers=8 (dsound.ini)", tr(L"its reAL.ini, outside [default]"));
        fmt(t, 1200, L"%ls. ", tr(L"MIDI in XP mode always uses Microsoft's gm.dls"));
        fmt(t + lstrlenW(t), 900, tr(L"Also for this game: %ls"), keys);
        if (height_in(dc, t, room, &wide) > S(36)) bad(page, game, "the notes take more than two lines", t, height_in(dc, t, room, &wide), S(36));
        fmt(t, 1200, tr(L"What %ls needs otherwise than the rest"), L"UnrealTournament.exe");
        if (extent(dc, t).cx + S(20) > S(s_wide - 24)) bad(page, game, "cut off", t, extent(dc, t).cx, S(s_wide - 24));
    }
    if (page == PAGE_REDM && extent(dc, tr(L"MIDI in XP mode always uses Microsoft's gm.dls")).cx > S(s_wide - 64 - button_width(L"Save", 100)))
        bad(page, game, "the note cut off", tr(L"MIDI in XP mode always uses Microsoft's gm.dls"), 0, 0);
    SelectObject(dc, old);
    ReleaseDC(s_wnd, dc);
}

/* the status line's texts with the longest of what goes into them */
static WCHAR s_says[200][300];
static int s_nsays;
static void read_status(const char *file)
{
    FILE *f = fopen(file, "rb");
    char b[900];
    while (f && s_nsays < 200 && fgets(b, sizeof(b), f)) {
        b[strcspn(b, "\r\n")] = 0;
        if (b[0]) MultiByteToWideChar(CP_UTF8, 0, b, -1, s_says[s_nsays++], 300);
    }
    if (f) fclose(f);
}
static void look_status(void)
{
    static const WCHAR path[] = L"C:\\Program Files (x86)\\Need for Speed III Hot Pursuit\\reAL.ini";
    RECT r;
    HDC dc = GetDC(s_wnd);
    HFONT old = SelectObject(dc, s_font);
    GetClientRect(s_status, &r);
    for (int i = 0; i < s_nsays; i++) {
        /* (each %ls a path the first time, then a short thing) */
        const WCHAR *f = tr(s_says[i]);
        WCHAR t[1200];
        int at = 0, n = 0, wide;
        for (; *f && at < 1000; ) {
            if (f[0] == L'%' && f[1] == L'%') { t[at++] = L'%'; f += 2; }
            else if (f[0] == L'%') {
                const int text = f[1] == L'l' && f[2] == L's';
                const WCHAR *v = !text ? L"1155" : n++ ? L"game.exe" : path;
                lstrcpyW(t + at, v); at += lstrlenW(v);
                f += text || f[1] == L'l' ? 3 : 2;
            } else t[at++] = *f++;
        }
        t[at] = 0;
        const int h = height_in(dc, t, r.right, &wide);
        if (h > r.bottom) bad(s_page, 1, "the status line is too long", t, h, r.bottom);
    }
    SelectObject(dc, old);
    ReleaseDC(s_wnd, dc);
}
static void picture(const char *name)
{
    RECT r;
    GetClientRect(s_wnd, &r);
    HDC dc = GetDC(s_wnd), m = CreateCompatibleDC(dc);
    BITMAPINFO bi = { .bmiHeader = { .biSize = sizeof(BITMAPINFOHEADER), .biWidth = r.right, .biHeight = -r.bottom, .biPlanes = 1, .biBitCount = 32 } };
    void *bits;
    HBITMAP b = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0), old = SelectObject(m, b);
    SetLayout(dc, 0);                           /* (a mirrored window as it is seen) */
    BitBlt(m, 0, 0, r.right, r.bottom, dc, 0, 0, SRCCOPY);
    GdiFlush();
    BITMAPFILEHEADER h = { 0x4d42, 0, 0, 0, sizeof(h) + sizeof(BITMAPINFOHEADER) };
    h.bfSize = h.bfOffBits + (DWORD)(r.right * r.bottom * 4);
    FILE *f = fopen(name, "wb");
    if (f) { fwrite(&h, sizeof(h), 1, f); fwrite(&bi.bmiHeader, sizeof(BITMAPINFOHEADER), 1, f); fwrite(bits, 4, (size_t)(r.right * r.bottom), f); fclose(f); }
    SelectObject(m, old); DeleteObject(b); DeleteDC(m); ReleaseDC(s_wnd, dc);
}
/* ---- the fields: what is put in comes back from the file, and what is as without the file is not in it */
static int s_fields;
static void field_bad(const char *what, const WCHAR *key, const WCHAR *is, const WCHAR *want)
{ s_bad++; printf("%ls: %s: \"%ls\", should be \"%ls\"\n", key, what, is, want); }
static void other_value(HWND c, int type, const WCHAR *options, const WCHAR *key, const WCHAR *not_, WCHAR *v)
{
    if (type == T_CHECK) { lstrcpyW(v, truth(not_) ? L"false" : L"true"); SendMessageW(c, BM_SETCHECK, truth(v) ? BST_CHECKED : BST_UNCHECKED, 0); return; }
    if (options) { for (const WCHAR *o = options; *o; o += lstrlenW(o) + 1) if (lstrcmpW(o, not_)) lstrcpyW(v, o); combo_set(c, v, type == T_COMBO); return; }
    lstrcpyW(v, L"C:\\Some Folder\\file.x");
    for (size_t k = 0; k < sizeof(s_range) / sizeof(*s_range); k++) if (!lstrcmpW(s_range[k].key, key)) fmt(v, MAX_PATH, L"%d", s_range[k].hi);
    SetWindowTextW(c, v);
}
static void shown_as(HWND c, int type, WCHAR *v)
{
    if (type == T_CHECK) lstrcpyW(v, SendMessageW(c, BM_GETCHECK, 0, 0) == BST_CHECKED ? L"true" : L"false"); else GetWindowTextW(c, v, MAX_PATH);
}
static void fields(void)
{
    WCHAR want[NSET][MAX_PATH], v[MAX_PATH], ini[MAX_PATH];
    DeleteFileW(s_ini);
    settings_load();
    for (int round = 0; round < 2; round++) {           /* (once in English, once with the language changed before they are saved) */
        for (int i = 0; i < NSET; i++) other_value(s_set[i].ctl, s_set[i].type, s_set[i].options, s_set[i].key, s_set[i].def, want[i]);
        if (round) {
            relang(LANG_RU); relang(LANG_AR);
            for (int i = 0; i < NSET; i++) { shown_as(s_set[i].ctl, s_set[i].type, v); if (lstrcmpW(v, want[i])) field_bad("after another language was picked", s_set[i].key, v, want[i]); }
        }
        settings_save();
        for (int i = 0; i < NSET; i++) {
            s_fields++;
            if (!ini_get_in(s_ini, L"default", s_set[i].key, v) || lstrcmpW(v, want[i])) field_bad("in the file", s_set[i].key, v, want[i]);
            shown_as(s_set[i].ctl, s_set[i].type, v);
            if (lstrcmpW(v, want[i])) field_bad("shown again", s_set[i].key, v, want[i]);
        }
        for (int i = 0; i < NSET; i++)                  /* back to reAL's own: out of the file */
            if (s_set[i].type == T_CHECK) SendMessageW(s_set[i].ctl, BM_SETCHECK, truth(s_set[i].def) ? BST_CHECKED : BST_UNCHECKED, 0);
            else if (s_set[i].options) combo_set(s_set[i].ctl, s_set[i].def, s_set[i].type == T_COMBO); else SetWindowTextW(s_set[i].ctl, L"");
        settings_save();
        for (int i = 0; i < NSET; i++) if (ini_get_in(s_ini, L"default", s_set[i].key, v)) field_bad("still in the file", s_set[i].key, v, L"");
    }
    ini_path(ini);                                      /* (the list of games is the window's, not read again from a file that may be gone) */
    WritePrivateProfileStringW(L"games", NULL, NULL, ini);
    const int games = s_ngames;
    relang(LANG_DE);
    if (s_ngames != games || !games || ListView_GetItemCount(s_list) != games) { s_bad++; printf("the list of games is lost with another language\n"); }
    relang(LANG_EN);
    if (s_lang != LANG_EN || SendMessageW(s_langbox, CB_GETCURSEL, 0, 0) != LANG_EN) { s_bad++; printf("the language is not back\n"); }
    ini_path(ini);
    if (GetPrivateProfileStringW(L"reALcfg", L"language", L"", v, 16, ini)) field_bad("Windows' own language is not followed any more", L"language", v, L"");
    /* a number out of its limits, and one that is none: nothing is written */
    for (size_t k = 0; k < sizeof(s_range) / sizeof(*s_range); k++) for (int w = 0; w < 3; w++) {
        const int i = set_index(s_range[k].key);
        fmt(v, 32, w == 2 ? L"loud" : L"%d", w ? s_range[k].hi + 1 : s_range[k].lo - 1);
        SetWindowTextW(s_set[i].ctl, v);
        settings_save();
        if (ini_get_in(s_ini, L"default", s_set[i].key, v)) field_bad("taken though reAL would not", s_set[i].key, v, L"");
        settings_load();
    }
    /* one game's: each choice of each, in its folder and in the user's file */
    WCHAR gone[MAX_PATH];
    const WCHAR *section;
    game_load(0);
    for (int place = 0; place < 2; place++) for (int i = 0; i < NGSET; i++) {
        const WCHAR *o = s_gset[i].options, *one = o;
        do {
            s_fields++;
            if (o) { lstrcpyW(want[0], one); combo_set(s_gset[i].ctl, one, 0); one += lstrlenW(one) + 1; }
            else other_value(s_gset[i].ctl, T_EDIT, NULL, s_gset[i].key, L"", want[0]);
            SendMessageW(s_where, CB_SETCURSEL, (WPARAM)place, 0);
            game_save(0);
            game_place(0, place, ini, &section);
            if (!ini_get_in(ini, section, s_gset[i].key, v) || lstrcmpW(v, want[0])) field_bad("a game's, in the file", s_gset[i].key, v, want[0]);
            game_load(0);
            GetWindowTextW(s_gset[i].ctl, v, MAX_PATH);
            if (lstrcmpW(v, want[0])) field_bad("a game's, shown again", s_gset[i].key, v, want[0]);
        } while (o && *one);
        if (o) SendMessageW(s_gset[i].ctl, CB_SETCURSEL, 0, 0); else SetWindowTextW(s_gset[i].ctl, L"");
        game_save(0);
        if (ini_get_in(ini, section, s_gset[i].key, v)) field_bad("a game's, still in the file", s_gset[i].key, v, L"");
    }
    game_ini(0, gone); DeleteFileW(gone); DeleteFileW(s_ini);
}
static void pump(void) { MSG m; while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } }

int main(int argc, char **argv)
{
    const char *only = NULL;
    int shots = 0, widest_ = 0;
    for (int i = 1; i < argc; i++)
        if (!strncmp(argv[i], "only=", 5)) only = argv[i] + 5;
        else if (!strncmp(argv[i], "font=", 5)) { if (!AddFontResourceExA(argv[i] + 5, FR_PRIVATE, NULL)) printf("no font in %s\n", argv[i] + 5); }
        else if (!strcmp(argv[i], "shots")) shots = 1;
        else read_status(argv[i]);
    setvbuf(stdout, NULL, _IONBF, 0);
    /* (the user's files in a folder here: the one this runs in is made for it) */
    WCHAR app[MAX_PATH];
    GetCurrentDirectoryW(MAX_PATH - 8, app);
    lstrcatW(app, L"\\app");
    CreateDirectoryW(app, NULL);
    SetEnvironmentVariableW(L"APPDATA", app);
    HDC screen = GetDC(NULL);
    for (int k = 0; k < NTRIAL; k++) {
        LOGFONTW q = { .lfCharSet = DEFAULT_CHARSET };
        int there = 0;
        lstrcpyW(q.lfFaceName, s_trial[k].face);
        EnumFontFamiliesExW(screen, &q, font_there, (LPARAM)&there, 0);
        if (!there && (!k || lstrcmpW(s_trial[k].face, s_trial[k - 1].face))) printf("without %ls (another stands for it)\n", s_trial[k].face);
    }
    ReleaseDC(NULL, screen);
    if (GetSystemMetrics(SM_CXSCREEN) < 2400) printf("the screen is too small for this: its largest windows would be cut\n");
    /* Windows' language is followed: Taiwan's Chinese is not mainland China's, and one there is not is English */
    static const struct { LANGID id; int is; } own[] = { { MAKELANGID(LANG_PORTUGUESE, SUBLANG_PORTUGUESE_BRAZILIAN), LANG_PT }, { MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED), LANG_ZH_CN },
        { MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_TRADITIONAL), LANG_ZH_TW }, { MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_HONGKONG), LANG_ZH_TW }, { MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SINGAPORE), LANG_ZH_CN },
        { MAKELANGID(LANG_ARABIC, SUBLANG_ARABIC_EGYPT), LANG_AR }, { MAKELANGID(LANG_FINNISH, SUBLANG_DEFAULT), LANG_EN }, { MAKELANGID(LANG_GERMAN, SUBLANG_GERMAN_AUSTRIAN), LANG_DE } };
    for (int i = 0; i < (int)(sizeof(own) / sizeof(*own)); i++) { s_ui = own[i].id; if (windows_lang() != own[i].is) { printf("Windows' language %x gives %ls\n", own[i].id, s_langs[windows_lang()].code); s_bad++; } }
    s_ui = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
    WCHAR self[MAX_PATH];
    GetModuleFileNameW(NULL, self, MAX_PATH);
    for (int l = 0; l < NLANG; l++) {
        char code[16];
        WideCharToMultiByte(CP_ACP, 0, s_langs[l].code, -1, code, 16, NULL, NULL);
        if (only && strcmp(only, code)) continue;
        for (int k = 0; k < NTRIAL; k++) for (int wine = 0; wine < 2; wine++) {
            s_t = &s_trial[k];
            s_page = PAGE_GAMES;
            s_dark = 0;
            find_out(GetModuleHandleW(NULL));
            s_lang = l; s_wine = wine;
            WCHAR ini[MAX_PATH];                /* (a game to pick) */
            ini_path(ini);
            WritePrivateProfileStringW(L"games", L"game0", self, ini);
            games_load();
            HWND w = open_window();
            if (!w) { printf("no window\n"); return 1; }
            if (shots && !k && wine) { ShowWindow(w, SW_SHOW); SetForegroundWindow(w); }
            for (int page = PAGE_GAMES; page <= NPAGES; page++) for (int game = 1; game >= (page == PAGE_GAMES ? 0 : 1); game--) {
                go_page(page);
                if (page == PAGE_GAMES) game_load(game ? 0 : -1);
                look(page, game);
                if (shots && !k && wine) {
                    char name[60];
                    RedrawWindow(w, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
                    for (int j = 0; j < 20; j++) { pump(); Sleep(10); }
                    sprintf(name, "%s-%d%s.bmp", code, page, game ? "" : "n"); picture(name);
                }
            }
            look_status();
            if (s_wide > widest_) widest_ = s_wide;
            if (!wine && k < 2) printf("%s, %s: %d wide\n", code, s_t->what, s_wide);
            DestroyWindow(w);
            pump();
            s_nctl = 0;
        }
    }
    if (!only) {
        s_t = &s_trial[0]; s_page = PAGE_GAMES;
        find_out(GetModuleHandleW(NULL));
        s_lang = LANG_EN;
        HWND w = open_window();
        fields();
        DestroyWindow(w); pump(); s_nctl = 0;
        printf("cfgcheck: %d values put in, saved and read again\n", s_fields);
    }
    printf("cfgcheck: %d controls looked at, the widest window %d%s\n", s_seen, widest_, s_bad ? "" : ": all passed");
    if (s_bad) printf("cfgcheck: %d wrong\n", s_bad);
    return s_bad != 0;
}
