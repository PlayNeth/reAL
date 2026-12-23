/* listen: hear HRTF sets, CMSS-3D, or builds or settings of reAL against each other: the same sound in all of them,
 * switched while it plays.
 *
 * HRTF: a sound that moves around the listener.  What there is to hear (nine at most):
 *   - every folder beside listen.exe that has a dsound.dll, named as the folder.  reAL reads the dsound.ini beside its
 *     DLL (settings as in reAL.ini), so the folders can hold different builds, or one build with different settings;
 *   - with no such folder, the dsound.dll beside listen.exe or up to two folders above it (a release's, from its tools
 *     folder), with its built-in HRTF set and without one;
 *   - every .sofa file beside listen.exe, those named on the command line, and those added with "Add SOFA..." or
 *     dropped on the window, each on the newest reAL of the above.
 * CMSS-3D ("/cmss" on the command line starts with it): stereo sound, as a game's music is, with it off, on, and at its
 * strongest, on that newest reAL.
 *
 * reAL reads its settings once, when it is loaded, so each of these is a copy of the DLL of its own, in a folder with
 * its dsound.ini under %TEMP%\reAL-listen.  There must be no reAL.ini beside listen.exe: it would hold for all of them.
 *
 *   1-9, Space        the version heard; the next one
 *   mouse on the map  puts the sound there; the wheel moves it up and down
 *   blind test        the names hidden and shuffled anew each round, "I like this one" counts; what was liked how often
 *                     is shown after ten rounds, or when it is switched off
 *
 * All versions play all the time, all but one silent, so switching has no gap. */
#define COBJMACROS
#define INITGUID
#define WINVER 0x0601
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <dsound.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RATE 48000
#define MAXV 9
#define ROUNDS 10
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef HRESULT (WINAPI *create8_t)(LPCGUID, LPDIRECTSOUND8 *, LPUNKNOWN);
typedef struct {
    char name[64], dll[MAX_PATH], log[MAX_PATH];
    IDirectSound8 *ds;
    IDirectSoundBuffer *primary, *buf;
    IDirectSound3DBuffer *b3d;
    int likes;
} version;

static version s_v[MAXV];
static int s_nv, s_cur, s_playing = 1;
static int s_cmss;                                      /* the mode; what the other one has: */
static version s_vother[MAXV];
static int s_nvother, s_soundother;
static char s_warning[160];                             /* said for as long as there is nothing newer to say */
static HWND s_modes[2], s_sounds[6], s_moves[6];
static int s_blind, s_round, s_order[MAXV];             /* a blind test's button -> version */
static HWND s_wnd, s_vbtn[MAXV], s_like, s_blindbox, s_result, s_status, s_play;
static HFONT s_font, s_bold;
static int s_dpi = 96;
static short *s_pcm;
static DWORD s_frames, s_rate = RATE, s_ch = 1;
static HWND s_add;

/* where the sound is: degrees clockwise from ahead, degrees up, metres */
static double s_az, s_el, s_dist = 1.5, s_t;
static int s_move, s_sound;
static DWORD s_last;

enum { ID_VER = 100, ID_LIKE = 120, ID_BLIND, ID_PLAY, ID_ADD, ID_MODE = 130, ID_SOUND = 200, ID_MOVE = 300 };
static const char *const SOUNDS[] = { "Helicopter (bass)", "Footsteps", "Gunshots", "Noise", "Music box", "My own WAV..." };
static const char *const STEREO[] = { "Music", "Rain and thunder", NULL, NULL, NULL, "My own WAV..." };
static const char *const MOVES[] = { "Around me", "Over my head and under", "Past me, left to right", "Up and down in front",
                                     "Front, then behind", "Stay where I click" };
#define COUNT(a) ((int)(sizeof(a) / sizeof(*(a))))
static int px(int x) { return MulDiv(x, s_dpi, 96); }

/* ---- the sounds: loops of four seconds, the stereo ones of eight ---- */
static unsigned s_seed = 1;
static double noise(void) { s_seed = s_seed * 1664525u + 1013904223u; return (int)s_seed / 2147483648.0; }

/* n frames of ch channels, taken over */
static void finish(double *x, DWORD n, DWORD ch)
{
    double peak = 1e-9;
    for (DWORD i = 0; i < n * ch; i++) if (fabs(x[i]) > peak) peak = fabs(x[i]);
    free(s_pcm);
    s_pcm = malloc((size_t)n * ch * 2);
    s_frames = n;
    s_ch = ch;
    for (DWORD i = 0; s_pcm && i < n * ch; i++) s_pcm[i] = (short)(x[i] / peak * 26000);
    free(x);
}

/* noise with every octave about as loud, its ends meeting; added to x[i * step] */
static void pink(double *x, DWORD n, DWORD step, double level)
{
    double b0 = 0, b1 = 0, b2 = 0;
    const DWORD f = RATE / 10;
    double *y = malloc((n + f) * sizeof(double));
    if (!y) return;
    for (DWORD i = 0; i < n + f; i++) {
        const double w = noise();
        b0 = 0.99765 * b0 + w * 0.0990460; b1 = 0.96300 * b1 + w * 0.2965164; b2 = 0.57000 * b2 + w * 1.0526913;
        y[i] = b0 + b1 + b2 + w * 0.1848;
    }
    for (DWORD i = 0; i < n; i++) {
        const double g = (double)i / f;
        x[i * step] += level * (i < f ? sqrt(g) * y[i] + sqrt(1 - g) * y[n + i] : y[i]);
    }
    free(y);
}

static double pluck(double f, double t)
{
    return (1 - exp(-t * 900)) * exp(-t * 5) * (sin(2 * M_PI * f * t) + 0.5 * exp(-t * 6) * sin(2 * M_PI * 2.76 * f * t)
                                                + 0.35 * exp(-t * 14) * sin(2 * M_PI * 5.4 * f * t));
}
static double bass(double f, double t)
{
    return 1.1 * (1 - exp(-t * 200)) * exp(-t * 3.5) * (sin(2 * M_PI * f * t) + 0.3 * sin(4 * M_PI * f * t));
}
static const int s_note[16] = { 72, 76, 79, 84, 83, 79, 76, 74, 72, 77, 81, 84, 79, 76, 74, 71 };
static double hertz(int note) { return 440 * pow(2, (note - 69) / 12.0); }
static double bass_hertz(int step) { return hertz(step < 8 ? 36 : step < 12 ? 41 : 43); }

/* stereo loops, for CMSS-3D: something in the middle, something to either side, something all around */
static void synth_stereo(int kind)
{
    const DWORD n = 8 * RATE;
    double *x = calloc(n * 2, sizeof(double)), lp = 0;
    if (!x) return;
    s_seed = 1;
    if (kind == 0) {        /* melody in the middle, chords left and right in turn, echoes that cross over, a wide hiss */
        for (int s = 0; s < 32; s++) {
            const double f = hertz(s_note[s & 15]), g = hertz(s_note[(s + 5) & 15] - 12), b = bass_hertz(s & 15);
            for (DWORD i = 0; i < RATE * 9 / 10; i++) {
                const double t = (double)i / RATE, m = pluck(f, t);
                const double c = s & 1 ? 0.7 * pluck(g, t) : 0, o = s % 4 ? 0 : bass(b, t);
                const DWORD at = s * (n / 32) + i;
                const int side = s >> 1 & 1;
                x[at % n * 2] += m + o; x[at % n * 2 + 1] += m + o;
                x[at % n * 2 + side] += c;
                for (int e = 1; e <= 3; e++)
                    x[(at + e * (RATE * 23 / 100)) % n * 2 + ((e + side) & 1)] += pow(0.5, e) * (0.6 * m + c);
            }
        }
        pink(x, n, 2, 0.02); pink(x + 1, n, 2, 0.02);
    } else {                /* rain unlike left and right, drops here and there, thunder rolling across */
        pink(x, n, 2, 0.25); pink(x + 1, n, 2, 0.25);
        for (int d = 0; d < 260; d++) {
            const DWORD at = (DWORD)((noise() * 0.5 + 0.5) * (n - RATE / 20));
            const double p = noise() * 0.5 + 0.5, f = 2500 + 2000 * noise(), a = 0.8 + 0.6 * noise();
            for (DWORD i = 0; i < RATE / 20; i++) {
                const double t = (double)i / RATE, v = a * exp(-t * 180) * sin(2 * M_PI * f * t);
                x[(at + i) * 2] += v * sqrt(1 - p); x[(at + i) * 2 + 1] += v * sqrt(p);
            }
        }
        for (DWORD i = 0; i < 5 * RATE; i++) {
            const double t = (double)i / RATE, p = t / 5;
            lp += 0.012 * (noise() - lp);
            const double v = 60 * lp * (1 - exp(-t * 12)) * exp(-t * 0.9) * (0.7 + 0.3 * sin(2 * M_PI * 1.7 * t));
            x[(RATE + i) * 2] += v * sqrt(1 - p); x[(RATE + i) * 2 + 1] += v * sqrt(p);
        }
    }
    finish(x, n, 2);
}

static void synth(int kind)
{
    const DWORD n = 4 * RATE;
    double *x = calloc(n, sizeof(double)), lp = 0;
    if (!x) return;
    s_seed = 1;
    if (kind == 0) {                /* rotor: eleven thumps a second, 44 to 88 Hz with a rush of air */
        for (DWORD i = 0; i < n; i++) {
            const double t = (double)i / RATE, ph = fmod(t * 11.0, 1.0), e = exp(-ph * 7.0);
            lp += 0.12 * (noise() - lp);
            x[i] = e * (1.2 * sin(2 * M_PI * 55 * t) + 0.8 * sin(2 * M_PI * 88 * t)) + (0.25 + 1.4 * e) * lp + 0.03 * noise();
        }
    } else if (kind == 1) {         /* eight steps: a heel's thump and a scrape */
        for (int s = 0; s < 8; s++) for (DWORD i = 0; i < RATE / 3; i++) {
            const double t = (double)i / RATE, u = t - 0.055;
            lp += 0.25 * (noise() - lp);
            double v = 0.9 * exp(-t * 45) * sin(2 * M_PI * (75 + 60 * exp(-t * 60)) * t) + 0.8 * exp(-t * 90) * lp;
            if (u > 0) v += 0.45 * exp(-u * 28) * (1 - exp(-u * 300)) * noise();
            x[s * (n / 8) + i] += v * (s & 1 ? 0.85 : 1.0);
        }
    } else if (kind == 2) {         /* shots: one, one, three */
        static const double at[] = { 0.0, 1.0, 2.0, 2.16, 2.32 };
        for (int s = 0; s < 5; s++) for (DWORD i = 0; i < RATE * 6 / 10; i++) {
            const DWORD p = (DWORD)(at[s] * RATE) + i;
            const double t = (double)i / RATE, w = noise();
            lp += 0.08 * (w - lp);
            x[p] += exp(-t * 60) * w + 2.5 * exp(-t * 12) * lp + 0.8 * exp(-t * 30) * sin(2 * M_PI * 90 * t);
        }
    } else if (kind == 3) pink(x, n, 1, 1.0);
    else for (int k = 0; k < 16; k++)       /* plucked notes over a bass */
        for (DWORD i = 0; i < RATE * 9 / 10; i++) {
            const double t = (double)i / RATE;
            x[(k * (n / 16) + i) % n] += pluck(hertz(s_note[k]), t) + (k % 4 ? 0 : bass(bass_hertz(k), t));
        }
    finish(x, n, 1);
}

/* a PCM or float WAV, up to two minutes: all its channels mixed into one, or for CMSS-3D its first two */
static int load_wav(const wchar_t *path, DWORD *rate)
{
    FILE *f = _wfopen(path, L"rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    const long end = ftell(f);              /* (no chunk goes past it, whatever its size says: a streamed one says ~0) */
    rewind(f);
    unsigned char h[12], *d = NULL;
    WAVEFORMATEXTENSIBLE w;
    DWORD len = 0;
    int ok = 0;
    memset(&w, 0, sizeof(w));
    if (fread(h, 1, 12, f) == 12 && !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4))
        while (fread(h, 1, 8, f) == 8) {
            const DWORD left = (DWORD)(end - ftell(f));
            DWORD n = *(DWORD *)(h + 4);
            if (n > left) { if (memcmp(h, "data", 4)) break; n = left; }
            if (!memcmp(h, "fmt ", 4)) {
                const DWORD k = n < sizeof(w) ? n : sizeof(w);
                if (fread(&w, 1, k, f) != k) break;
                fseek(f, (long)(n - k + (n & 1)), SEEK_CUR);
            } else if (!memcmp(h, "data", 4)) {
                if (!w.Format.nBlockAlign) break;
                const DWORD most = w.Format.nSamplesPerSec < 400000 ? w.Format.nSamplesPerSec * 120 : 0;
                if (n / w.Format.nBlockAlign > most) n = most * w.Format.nBlockAlign;
                d = malloc(n + 1);
                len = d ? (DWORD)fread(d, 1, n, f) : 0;
                break;
            } else if (fseek(f, (long)(n + (n & 1)), SEEK_CUR)) break;
        }
    fclose(f);
    const int tag = w.Format.wFormatTag == WAVE_FORMAT_EXTENSIBLE ? w.SubFormat.Data1 : w.Format.wFormatTag;
    const int ch = w.Format.nChannels, by = w.Format.wBitsPerSample / 8;
    if (d && ch && by && by <= 4 && ch * by == w.Format.nBlockAlign && (tag == 1 || (tag == 3 && by == 4)) &&
        w.Format.nSamplesPerSec >= 4000 && w.Format.nSamplesPerSec <= 200000 && len / w.Format.nBlockAlign > 1000) {
        const DWORD n = len / w.Format.nBlockAlign;
        const int out = s_cmss ? 2 : 1;
        double *x = calloc((size_t)n * out, sizeof(double));
        for (DWORD i = 0; x && i < n; i++)
            for (int c = 0; c < (s_cmss ? 2 : ch); c++) {
                double *to = x + (size_t)i * out + (s_cmss ? c : 0);
                const unsigned char *p = d + (size_t)i * w.Format.nBlockAlign + (c < ch ? c : 0) * by;
                if (tag == 3) { float v; memcpy(&v, p, 4); if (v == v && fabsf(v) < 100) *to += v; }
                else if (by == 1) *to += (p[0] - 128) / 128.0;
                else { int v = 0; memcpy((char *)&v + 4 - by, p, by); *to += v / 2147483648.0; }
            }
        if (x) { finish(x, n, (DWORD)out); *rate = w.Format.nSamplesPerSec; ok = 1; }
    }
    free(d);
    return ok;
}

/* ---- the versions ---- */
static void place(void)
{
    const double a = s_az * M_PI / 180, e = s_el * M_PI / 180;
    for (int i = 0; i < s_nv; i++)
        if (s_v[i].b3d)
            IDirectSound3DBuffer_SetPosition(s_v[i].b3d, (float)(s_dist * cos(e) * sin(a)), (float)(s_dist * sin(e)),
                                             (float)(s_dist * cos(e) * cos(a)), DS3D_IMMEDIATE);
}

static void hear(void)
{
    for (int i = 0; i < s_nv; i++)
        if (s_v[i].buf) IDirectSoundBuffer_SetVolume(s_v[i].buf, s_playing && i == s_order[s_cur] ? 0 : DSBVOLUME_MIN);
}

static void start(DWORD rate)
{
    s_rate = rate;
    WAVEFORMATEX wf = { WAVE_FORMAT_PCM, (WORD)s_ch, rate, rate * 2 * s_ch, (WORD)(2 * s_ch), 16, 0 };
    DSBUFFERDESC d = { sizeof(d), (s_cmss ? 0 : DSBCAPS_CTRL3D) | DSBCAPS_CTRLVOLUME | DSBCAPS_GLOBALFOCUS | DSBCAPS_GETCURRENTPOSITION2,
                       s_frames * 2 * s_ch, 0, &wf, { 0, 0, 0, { 0 } } };
    if (!s_pcm) return;
    for (int i = 0; i < s_nv; i++) {
        version *v = &s_v[i];
        void *p; DWORD n;
        if (v->b3d) IDirectSound3DBuffer_Release(v->b3d);
        if (v->buf) IDirectSoundBuffer_Release(v->buf);
        v->b3d = NULL; v->buf = NULL;
        if (FAILED(IDirectSound8_CreateSoundBuffer(v->ds, &d, &v->buf, NULL))) { v->buf = NULL; continue; }
        if (!s_cmss) IDirectSoundBuffer_QueryInterface(v->buf, &IID_IDirectSound3DBuffer, (void **)&v->b3d);
        if (v->b3d) IDirectSound3DBuffer_SetMinDistance(v->b3d, 1.0f, DS3D_IMMEDIATE);
        if (SUCCEEDED(IDirectSoundBuffer_Lock(v->buf, 0, 0, &p, &n, NULL, NULL, DSBLOCK_ENTIREBUFFER))) {
            memcpy(p, s_pcm, n);
            IDirectSoundBuffer_Unlock(v->buf, p, n, NULL, 0);
        }
    }
    place();
    hear();
    for (int i = 0; i < s_nv; i++) {
        char t[120];
        if (s_v[i].buf && SUCCEEDED(IDirectSoundBuffer_Play(s_v[i].buf, 0, 0, DSBPLAY_LOOPING))) continue;
        snprintf(t, sizeof(t), "%s could not play this sound.", s_v[i].name);
        SetWindowTextA(s_result, t);
    }
}

/* a path in the system's code page, by its short names where it can't be written in it; 0 where there are none */
static int narrow(const wchar_t *path, char *out)
{
    wchar_t brief[MAX_PATH];
    for (int k = 0; k < 2; k++) {
        BOOL lost = FALSE;
        if (k && !GetShortPathNameW(path, brief, MAX_PATH)) break;
        if (WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, k ? brief : path, -1, out, MAX_PATH, NULL,
                                GetACP() == CP_UTF8 ? NULL : &lost) && !lost) return 1;
    }
    out[0] = 0;
    return 0;
}

static int same_file(const char *a, const char *b)
{
    char x[MAX_PATH] = "", y[MAX_PATH] = "";
    return !lstrcmpiA(a, b) || (GetShortPathNameA(a, x, MAX_PATH) && GetShortPathNameA(b, y, MAX_PATH) && !lstrcmpiA(x, y));
}

/* starts the reAL at this path as one more version; else 0, and why */
static int add_version(const char *path, const char *name, char *why, size_t whylen)
{
    version *v = &s_v[s_nv];
    char got[MAX_PATH] = "";
    if (s_nv == MAXV) { snprintf(why, whylen, "There is room for %d only.", MAXV); return 0; }
    memset(v, 0, sizeof(*v));
    HMODULE m = LoadLibraryA(path);
    create8_t create = m ? (create8_t)(void *)GetProcAddress(m, "DirectSoundCreate8") : NULL;
    if (m) GetModuleFileNameA(m, got, MAX_PATH);
    else { snprintf(why, whylen, "%s did not load (error %lu).", name, GetLastError()); return 0; }
    HRESULT hr = create ? create(NULL, &v->ds, NULL) : E_FAIL;
    if (FAILED(hr)) { snprintf(why, whylen, "%s did not start (%08lx).", name, (unsigned long)hr); return 0; }
    if (!same_file(got, path)) {            /* (Windows gave another DLL of that name) */
        snprintf(why, whylen, "%s was not used: Windows loaded %s.", name, got);
        IDirectSound8_Release(v->ds);
        return 0;
    }
    snprintf(v->name, sizeof(v->name), "%.60s", name);
    lstrcpynA(v->dll, path, MAX_PATH);
    IDirectSound8_SetCooperativeLevel(v->ds, s_wnd, DSSCL_PRIORITY);
    DSBUFFERDESC d = { sizeof(d), DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D, 0, 0, NULL, { 0, 0, 0, { 0 } } };
    IDirectSound8_CreateSoundBuffer(v->ds, &d, &v->primary, NULL);
    s_nv++;
    return 1;
}

static void drop_version(int i)
{
    version *v = &s_v[i];
    if (v->b3d) IDirectSound3DBuffer_Release(v->b3d);
    if (v->buf) { IDirectSoundBuffer_Stop(v->buf); IDirectSoundBuffer_Release(v->buf); }
    if (v->primary) IDirectSoundBuffer_Release(v->primary);
    IDirectSound8_Release(v->ds);
    for (s_nv--; i < s_nv; i++) s_v[i] = s_v[i + 1];
}

/* a reAL's version, from the mark in its DLL ("reAL-version:3.1.0"): 3001000; 1 for one from before the mark, which
 * names its reAL.ini; 0 for another DLL (the tracer's, say) */
static int dll_version(const char *path)
{
    static const char mark[] = "reAL-version:";
    int found = 0, a, b, c;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    char *d = n > 0 && n < 100000000 ? malloc(n + 1) : NULL;
    rewind(f);
    if (d && fread(d, 1, n, f) == (size_t)n) {
        d[n] = 0;
        for (long i = 0; found < 2 && i + 32 < n; i++) {
            if (d[i] != 'r') continue;
            if (!memcmp(d + i, "reAL.ini", 8)) found = 1;
            if (!memcmp(d + i, mark, sizeof(mark) - 1) && sscanf(d + i + sizeof(mark) - 1, "%d.%d.%d", &a, &b, &c) == 3)
                found = a * 1000000 + b * 1000 + c;
        }
    }
    free(d);
    fclose(f);
    return found;
}

/* %TEMP%\reAL-listen\, and what is left there of earlier runs away (a DLL stays loaded until its process ends) */
static int temp_dir(char *out, int clean)
{
    char path[MAX_PATH * 2];
    wchar_t temp[MAX_PATH];
    WIN32_FIND_DATAA fd;
    const DWORD len = GetTempPathW(MAX_PATH, temp);
    if (!len || len >= MAX_PATH || !narrow(temp, out) || strlen(out) > MAX_PATH - 80) return 0;
    lstrcatA(out, "reAL-listen\\");
    CreateDirectoryA(out, NULL);
    if (!clean) return 1;
    snprintf(path, sizeof(path), "%s*", out);
    HANDLE h = FindFirstFileA(path, &fd);
    if (h == INVALID_HANDLE_VALUE) return 1;
    do {
        /* (named <process>-<number>: those of a process still there are its own) */
        const DWORD pid = strtoul(fd.cFileName, NULL, 10);
        if (!pid) continue;
        if (pid != GetCurrentProcessId()) {
            HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, pid);
            const int there = p ? WaitForSingleObject(p, 0) == WAIT_TIMEOUT : GetLastError() == ERROR_ACCESS_DENIED;
            if (p) CloseHandle(p);
            if (there) continue;
        }
        WIN32_FIND_DATAA in;
        snprintf(path, sizeof(path), "%s%s\\*.dll", out, fd.cFileName);
        HANDLE k = FindFirstFileA(path, &in);
        int used = 0;
        if (k != INVALID_HANDLE_VALUE) {
            snprintf(path, sizeof(path), "%s%s\\%s", out, fd.cFileName, in.cFileName);
            used = !DeleteFileA(path);
            FindClose(k);
        }
        if (used) continue;
        static const char *const files[] = { "dsound.ini", "reAL.log", "hrtf.sofa" };
        for (int i = 0; i < COUNT(files); i++) {
            snprintf(path, sizeof(path), "%s%s\\%s", out, fd.cFileName, files[i]);
            DeleteFileA(path);
        }
        snprintf(path, sizeof(path), "%s%s", out, fd.cFileName);
        RemoveDirectoryA(path);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return 1;
}

/* one more version: a copy of the reAL at `from` in a folder of its own, with these settings; `file`: for hrtf= */
static int add_copy(const char *from, const char *name, const char *settings, const wchar_t *file, char *why,
                    size_t whylen)
{
    static int n;
    char dir[MAX_PATH], path[MAX_PATH + 32], ansi[MAX_PATH] = "";
    if (s_nv == MAXV) { snprintf(why, whylen, "There is room for %d only.", MAXV); return 0; }
    if (!temp_dir(dir, 0)) { snprintf(why, whylen, "The folder for temporary files can't be used."); return 0; }
    snprintf(dir + strlen(dir), sizeof(dir) - strlen(dir), "%lu-%d\\", GetCurrentProcessId(), ++n);
    CreateDirectoryA(dir, NULL);
    /* (reAL reads the path in the system's code page: one that can't be written in it goes by a copy) */
    if (file && (!narrow(file, ansi) || strpbrk(ansi, ";#\""))) {
        wchar_t to[MAX_PATH];
        snprintf(ansi, sizeof(ansi), "%.240shrtf.sofa", dir);
        MultiByteToWideChar(CP_ACP, 0, ansi, -1, to, MAX_PATH);
        if (!CopyFileW(file, to, FALSE)) { snprintf(why, whylen, "%s could not be copied (error %lu).", name, GetLastError()); return 0; }
    }
    snprintf(path, sizeof(path), "%sdsound.ini", dir);
    FILE *f = fopen(path, "w");
    if (f) {
        fprintf(f, "[default]\nenabled=true\n%s%s\nlog=1\nlogfile=%sreAL.log\n",
                file ? "cmss=off\nhrtf=" : "", file ? ansi : settings, dir);
        fclose(f);
    }
    /* (a name of its own: Wine takes a second dsound.dll for the first) */
    snprintf(path, sizeof(path), "%sreAL-%d.dll", dir, n);
    if (!f || !CopyFileA(from, path, FALSE)) {
        snprintf(why, whylen, "Nothing can be written to %s (error %lu).", dir, GetLastError());
        return 0;
    }
    if (!add_version(path, name, why, whylen)) return 0;
    if (file) snprintf(s_v[s_nv - 1].log, MAX_PATH, "%.240sreAL.log", dir);
    return 1;
}

/* the newest reAL among the versions */
static void newest(char *from)
{
    int best = 0;
    from[0] = 0;
    for (int i = 0; i < s_nv; i++) {
        const int v = dll_version(s_v[i].dll);
        if (v > best || !from[0]) { best = v; lstrcpynA(from, s_v[i].dll, MAX_PATH); }
    }
}

/* one more version with this SOFA file (or reAL_hrtf.bin) as its HRTF set, on the newest reAL there is; what reAL said of
 * the file is in its log once it plays (sofa_said) */
static int add_sofa(const wchar_t *file, char *why, size_t whylen)
{
    char name[MAX_PATH * 2] = "", from[MAX_PATH] = "";
    wchar_t full[MAX_PATH];
    newest(from);
    const DWORD n = GetFullPathNameW(file, MAX_PATH, full, NULL);
    if (!n || n >= MAX_PATH) { snprintf(why, whylen, "That file's path is too long."); return 0; }
    const wchar_t *base = wcsrchr(full, L'\\');
    WideCharToMultiByte(CP_ACP, 0, base ? base + 1 : full, -1, name, sizeof(name), NULL, NULL);
    if (strrchr(name, '.')) *strrchr(name, '.') = 0;
    name[60] = 0;
    return add_copy(from, name, NULL, full, why, whylen);
}

/* the files named on the command line (reALcfg gives the one its HRTF setting names) */
static void add_args(char *why, size_t whylen)
{
    int n = 0;
    LPWSTR *a = CommandLineToArgvW(GetCommandLineW(), &n);
    for (int i = 1; a && i < n && s_nv; i++)
        if (a[i][0] != L'/') add_sofa(a[i], why, whylen);
    LocalFree(a);
}

/* what reAL's log says of a version's file, once it has started: 1 where it is used */
static int sofa_said(const version *v, char *said, size_t len)
{
    char line[1200];
    int used = 0;
    FILE *f = fopen(v->log, "r");
    snprintf(said, len, "%s: reAL said nothing of it.", v->name);
    while (f && fgets(line, sizeof(line), f)) {
        char *h = strstr(line, "] HRTF: "), *e;
        if (!h || strstr(h, "not loaded, using")) continue;
        h[strcspn(h, "\r\n")] = 0;
        if ((e = strstr(h, " directions in ")) != NULL) {
            while (e > h && e[-1] != '(' && e[-1] != ' ') e--;
            snprintf(said, len, "Added %s: %.*s", v->name, (int)strcspn(e, ")"), e);
            used = 1;
        } else {
            e = strrchr(h, '\\');                   /* ("path\name.sofa: why") */
            snprintf(said, len, "Not used: %.300s", e ? e + 1 : h + 8);
        }
    }
    if (f) fclose(f);
    return used;
}

static void find_versions(char *why, size_t whylen)
{
    char dir[MAX_PATH] = "", path[MAX_PATH + 80];
    wchar_t wdir[MAX_PATH], wpath[MAX_PATH * 2];
    WIN32_FIND_DATAA fd;
    WIN32_FIND_DATAW fw;
    temp_dir(path, 1);
    GetModuleFileNameW(NULL, wdir, MAX_PATH);
    *(wcsrchr(wdir, L'\\') + 1) = 0;
    if (!narrow(wdir, dir)) {
        snprintf(why, whylen, "The path of listen.exe's folder has letters this Windows' code page can't write. Move it elsewhere.");
        return;
    }
    snprintf(path, sizeof(path), "%sreAL.ini", dir);
    if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES)
        snprintf(s_warning, sizeof(s_warning),
                 "There is a reAL.ini beside listen.exe: it holds for every version, so they may all sound the same.");
    snprintf(path, sizeof(path), "%s*", dir);
    HANDLE h = FindFirstFileA(path, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.') continue;
        snprintf(path, sizeof(path), "%s%.60s\\dsound.dll", dir, fd.cFileName);
        if (dll_version(path)) add_version(path, fd.cFileName, why, whylen);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    /* (in the order of their names, whatever the disk gives) */
    for (int i = 0; i < s_nv; i++) for (int j = i + 1; j < s_nv; j++)
        if (lstrcmpiA(s_v[j].name, s_v[i].name) < 0) { version t = s_v[i]; s_v[i] = s_v[j]; s_v[j] = t; }
    for (int up = 0; !s_nv && up < 3; up++) {
        snprintf(path, sizeof(path), "%s%sdsound.dll", dir, up == 0 ? "" : up == 1 ? "..\\" : "..\\..\\");
        if (!dll_version(path)) continue;           /* (not reAL's) */
        add_copy(path, "Built-in HRTF", "cmss=off\nhrtf=builtin", NULL, why, whylen);
        add_copy(path, "No HRTF", "cmss=off\nhrtf=off", NULL, why, whylen);
    }
    lstrcpyW(wpath, wdir); lstrcatW(wpath, L"*.sofa");
    h = s_nv ? FindFirstFileW(wpath, &fw) : INVALID_HANDLE_VALUE;
    if (h == INVALID_HANDLE_VALUE) return;
    do { lstrcpyW(wpath, wdir); lstrcatW(wpath, fw.cFileName); add_sofa(wpath, why, whylen); } while (FindNextFileW(h, &fw));
    FindClose(h);
}

/* ---- the window ---- */
#define DOWN 30             /* the row the modes are in */
static RECT map_rect(void) { RECT r = { px(16), px(16 + DOWN), px(316), px(316 + DOWN) }; return r; }

static void labels(void)
{
    char s[160];
    for (int i = 0; i < s_nv; i++) {
        if (s_blind) snprintf(s, sizeof(s), "%s&%d:  Version %c", i == s_cur ? "> " : "", i + 1, 'A' + i);
        else {
            char esc[64];                   /* (a long name cut for the button; & doubled, or it underlines) */
            int k = 0;
            for (const char *c = s_v[i].name; *c && k < 22; c++) { if (*c == '&') esc[k++] = '&'; esc[k++] = *c; }
            lstrcpyA(esc + k, strlen(s_v[i].name) > 22 ? "..." : "");
            snprintf(s, sizeof(s), "%s&%d:  %s", i == s_cur ? "> " : "", i + 1, esc);
        }
        SetWindowTextA(s_vbtn[i], s);
        SendMessageA(s_vbtn[i], WM_SETFONT, (WPARAM)(i == s_cur ? s_bold : s_font), TRUE);
    }
    ShowWindow(s_like, s_blind ? SW_SHOW : SW_HIDE);
    if (s_blind) snprintf(s, sizeof(s), "Round %d of %d. Switch as often as you like, then pick the one you like best.", s_round + 1, ROUNDS);
    else snprintf(s, sizeof(s), "Now hearing: %s", s_nv ? s_v[s_order[s_cur]].name : "nothing");
    SetWindowTextA(s_status, s);
}

static void shuffle(void)
{
    for (int i = 0; i < s_nv; i++) s_order[i] = i;
    for (int i = s_nv - 1; s_blind && i > 0; i--) {
        const int j = rand() % (i + 1), t = s_order[i];
        s_order[i] = s_order[j]; s_order[j] = t;
    }
}

static void results(void)
{
    char s[600] = "";
    if (!s_round) return;
    snprintf(s, sizeof(s), "Blind test, %d round%s:", s_round, s_round == 1 ? "" : "s");
    for (int i = 0; i < s_nv; i++) snprintf(s + strlen(s), sizeof(s) - strlen(s), "   %.24s: %d", s_v[i].name, s_v[i].likes);
    SetWindowTextA(s_result, s);
}

static void blind(int on)
{
    if (s_blind && !on) results();
    s_blind = on;
    Button_SetCheck(s_blindbox, on ? BST_CHECKED : BST_UNCHECKED);
    if (on) { s_round = 0; for (int i = 0; i < s_nv; i++) s_v[i].likes = 0; SetWindowTextA(s_result, ""); }
    s_cur = 0;
    shuffle(); hear(); labels();
}

static void choose(int i) { if (i >= 0 && i < s_nv) { s_cur = i; hear(); labels(); } }

static int own_wav(const wchar_t *path)
{
    DWORD rate;
    const int k = COUNT(SOUNDS) - 1, ok = load_wav(path, &rate);
    if (ok) { s_sound = k; start(rate); }
    else MessageBoxA(s_wnd, "That file can't be used: it has to be a WAV of uncompressed sound (8 to 32 bits), and not an "
                     "empty or a huge one.", "listen", MB_ICONINFORMATION);
    CheckRadioButton(s_wnd, ID_SOUND, ID_SOUND + k, ID_SOUND + s_sound);
    return ok;
}

static void choose_sound(int k)
{
    if (k == COUNT(SOUNDS) - 1) {
        wchar_t path[MAX_PATH] = L"";
        OPENFILENAMEW o = { .lStructSize = sizeof(o), .hwndOwner = s_wnd, .lpstrFilter = L"WAV files\0*.wav\0", .lpstrFile = path,
                            .nMaxFile = MAX_PATH, .Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR };
        if (GetOpenFileNameW(&o)) own_wav(path);
        else CheckRadioButton(s_wnd, ID_SOUND, ID_SOUND + k, ID_SOUND + s_sound);
        return;
    }
    s_sound = k;
    if (s_cmss) synth_stereo(k); else synth(k);
    start(RATE);
}

static void choose_move(int k)
{
    s_move = k; s_t = 0; s_dist = 1.5;
    if (k != COUNT(MOVES) - 1) s_el = 0;
    CheckRadioButton(s_wnd, ID_MOVE, ID_MOVE + COUNT(MOVES) - 1, ID_MOVE + k);
}

static void step(void)
{
    const DWORD now = timeGetTime();
    const double dt = (now - s_last) / 1000.0;
    s_last = now;
    if (s_cmss) return;
    if (s_playing) s_t += dt < 0.2 ? dt : 0.2;
    switch (s_move) {
    case 0: s_az = fmod(s_t * 45, 360); s_el = 0; s_dist = 1.5; break;
    case 1: {
        const double a = fmod(s_t * 45, 360);                   /* ahead, above, behind, below */
        s_el = a <= 90 ? a : a <= 270 ? 180 - a : a - 360;
        s_az = a > 90 && a < 270 ? 180 : 0; s_dist = 1.5; break; }
    case 2: {
        const double p = fmod(s_t, 8) / 4, x = 6 * (p < 1 ? 2 * p - 1 : 3 - 2 * p), z = 1.0;
        s_az = fmod(atan2(x, z) * 180 / M_PI + 360, 360); s_el = 0; s_dist = sqrt(x * x + z * z); break; }
    case 3: s_az = 0; s_el = 80 * sin(s_t * 2 * M_PI / 6); s_dist = 1.5; break;
    case 4: s_az = fmod(s_t, 6) < 3 ? 0 : 180; s_el = 0; s_dist = 1.5; break;
    default: break;
    }
    place();
    RECT r = map_rect(); r.right += px(40); r.bottom += px(34);
    InvalidateRect(s_wnd, &r, FALSE);
}

static void paint(HDC dc)
{
    const RECT r = map_rect();
    const int w = r.right - r.left, cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2, m = w / 2 - px(14);
    RECT all = { 0, r.top, r.right + px(40), r.bottom + px(34) };
    char s[80];
    FillRect(dc, &all, GetSysColorBrush(COLOR_BTNFACE));
    SelectObject(dc, s_font);
    SetBkMode(dc, TRANSPARENT);
    HBRUSH white = CreateSolidBrush(RGB(250, 251, 253)), head = CreateSolidBrush(RGB(90, 100, 115));
    HBRUSH dot = CreateSolidBrush(RGB(215, 70, 40));
    HPEN line = CreatePen(PS_SOLID, 1, RGB(190, 196, 206));
    HGDIOBJ ob = SelectObject(dc, white), op = SelectObject(dc, line);
    Ellipse(dc, cx - m, cy - m, cx + m, cy + m);
    SelectObject(dc, GetStockObject(NULL_BRUSH));
    Ellipse(dc, cx - m / 2, cy - m / 2, cx + m / 2, cy + m / 2);
    SelectObject(dc, head); SelectObject(dc, GetStockObject(NULL_PEN));
    Ellipse(dc, cx - px(13), cy - px(15), cx + px(13), cy + px(15));
    POINT nose[3] = { { cx - px(5), cy - px(13) }, { cx + px(5), cy - px(13) }, { cx, cy - px(22) } };
    Polygon(dc, nose, 3);
    SetTextColor(dc, RGB(110, 118, 130)); SetTextAlign(dc, TA_CENTER | TA_TOP);
    TextOutA(dc, cx, cy - m + px(5), "ahead", 5);
    TextOutA(dc, cx, cy + m - px(20), "behind", 6);
    if (s_cmss) {                                       /* (two speakers; nothing to move) */
        const int dx = m / 2, dy = (int)(m * 0.866), q = px(8);
        SelectObject(dc, dot);
        Ellipse(dc, cx - dx - q, cy - dy - q, cx - dx + q, cy - dy + q);
        Ellipse(dc, cx + dx - q, cy - dy - q, cx + dx + q, cy - dy + q);
        SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
        TextOutA(dc, cx, r.bottom + px(8), "Stereo: CMSS-3D spreads it out around you", 41);
        SelectObject(dc, ob); SelectObject(dc, op);
        DeleteObject(white); DeleteObject(head); DeleteObject(dot); DeleteObject(line);
        return;
    }
    /* (three metres at the edge; seen from above, a sound overhead is over the head) */
    const double d = s_dist < 3 ? s_dist : 3, h = d * cos(s_el * M_PI / 180) / 3 * m, a = s_az * M_PI / 180;
    const int x = cx + (int)(h * sin(a)), y = cy - (int)(h * cos(a)), q = px(8);
    SelectObject(dc, dot);
    Ellipse(dc, x - q, y - q, x + q, y + q);
    /* its height */
    const int bx = r.right + px(16), by = cy - (int)(s_el / 90 * m);
    SelectObject(dc, line);
    MoveToEx(dc, bx, cy - m, NULL); LineTo(dc, bx, cy + m);
    MoveToEx(dc, bx - px(5), cy, NULL); LineTo(dc, bx + px(6), cy);
    SelectObject(dc, GetStockObject(NULL_PEN));
    Ellipse(dc, bx - q * 3 / 4, by - q * 3 / 4, bx + q * 3 / 4, by + q * 3 / 4);
    const int az = (int)(s_az + 0.5) % 360, el = (int)floor(s_el + 0.5);
    snprintf(s, sizeof(s), az % 180 ? "%d\xb0 %s, %d\xb0 %s, %.1f m" : "%.0d%s, %d\xb0 %s, %.1f m",
             az % 180 == 0 ? 0 : az > 180 ? 360 - az : az, az == 0 ? "ahead" : az == 180 ? "behind" : az > 180 ? "left" : "right",
             abs(el), el < 0 ? "below" : "above", s_dist);
    SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
    TextOutA(dc, cx, r.bottom + px(8), s, (int)strlen(s));
    SelectObject(dc, ob); SelectObject(dc, op);
    DeleteObject(white); DeleteObject(head); DeleteObject(dot); DeleteObject(line);
}

static HWND control(const char *cls, const char *text, DWORD style, int x, int y, int w, int h, int id);
static void choose_sound(int k);

/* the buttons, one for each version, and the window as high as they need */
static void layout(void)
{
    const int top = 356 + DOWN, below = top + 24 + (s_nv + 2) / 3 * 42;
    RECT r = { 0, 0, px(700), px(below + 136) }, work, at_now;
    AdjustWindowRect(&r, (DWORD)GetWindowLongA(s_wnd, GWL_STYLE), FALSE);
    SetWindowPos(s_wnd, NULL, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
    if (GetWindowRect(s_wnd, &at_now) && SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0) && at_now.bottom > work.bottom &&
        at_now.top < work.bottom && at_now.top > work.top)              /* (grown past the screen's edge) */
        SetWindowPos(s_wnd, NULL, at_now.left, max(work.top, at_now.top - (at_now.bottom - work.bottom)), 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER);
    for (int i = 0; i < MAXV; i++) {
        if (i < s_nv && !s_vbtn[i]) {
            s_vbtn[i] = control("BUTTON", "", BS_PUSHBUTTON | WS_TABSTOP, 16 + i % 3 * 224, top + 24 + i / 3 * 42, 216, 36, ID_VER + i);
            SetWindowPos(s_vbtn[i], i ? s_vbtn[i - 1] : s_status, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);     /* (for Tab) */
        }
        if (i >= s_nv && s_vbtn[i]) { DestroyWindow(s_vbtn[i]); s_vbtn[i] = NULL; }
    }
    const struct { HWND h; int x, y; } at[] = { { s_status, 16, 8 }, { s_blindbox, 16, 36 }, { s_like, 226, 36 }, { s_add, 426, 36 },
                                                { s_play, 584, 36 }, { s_result, 16, 78 } };
    for (int i = 0; i < COUNT(at); i++) SetWindowPos(at[i].h, NULL, px(at[i].x), px(below + at[i].y), 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    InvalidateRect(s_wnd, NULL, TRUE);
}

/* versions from `first` on have just started: those whose file reAL would not have go again; the last one's word, or the
 * last trouble, below, after `why` */
static void check_added(int first, const char *why)
{
    char said[600], line[600] = "";
    int trouble = 0;
    for (int i = first; i < s_nv; i++) {
        if (!s_v[i].log[0]) continue;
        const int ok = sofa_said(&s_v[i], said, sizeof(said));
        if (!ok || !trouble) lstrcpyA(line, said);
        if (!ok) { drop_version(i--); trouble = 1; }
    }
    char all[1300];
    snprintf(all, sizeof(all), "%s%s%s", why, why[0] && line[0] ? "  " : "", line);
    if (all[0]) SetWindowTextA(s_result, all);
}

static void add_files(const wchar_t *const *files, int n)
{
    const int first = s_nv;
    char why[600] = "";
    const HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
    if (s_blind) blind(0);
    for (int i = 0; i < n; i++) add_sofa(files[i], why, sizeof(why));
    if (why[0]) SetWindowTextA(s_result, why);
    if (s_nv > first) {
        start(s_rate);                      /* (all again, so that they stay together) */
        check_added(first, why);
        shuffle();
        s_cur = s_nv > first ? s_nv - 1 : s_cur;
        hear();
        layout();
        labels();
    }
    SetCursor(old);
}

static void ask_sofa(void)
{
    static wchar_t buf[32768], path[MAX_PATH * 2];
    const wchar_t *one = path;
    buf[0] = 0;
    OPENFILENAMEW o = { .lStructSize = sizeof(o), .hwndOwner = s_wnd, .lpstrFilter = L"HRTF sets (*.sofa, *.bin)\0*.sofa;*.bin\0",
                        .lpstrFile = buf, .nMaxFile = 32768, .lpstrTitle = L"Add an HRTF set",
                        .Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR | OFN_ALLOWMULTISELECT | OFN_EXPLORER };
    if (!GetOpenFileNameW(&o)) return;
    const wchar_t *f = buf + lstrlenW(buf) + 1;
    if (!*f) { lstrcpynW(path, buf, MAX_PATH * 2); add_files(&one, 1); return; }
    static wchar_t many[MAXV][MAX_PATH * 2];         /* (the folder, then the names) */
    const wchar_t *list[MAXV];
    int n = 0;
    for (; *f && n < MAXV; f += lstrlenW(f) + 1) {
        _snwprintf(many[n], MAX_PATH * 2 - 1, L"%ls%ls%ls", buf, buf[lstrlenW(buf) - 1] == L'\\' ? L"" : L"\\", f);
        list[n] = many[n]; n++;
    }
    add_files(list, n);
}

static void swap_mode(void)
{
    version t[MAXV];
    int k;
    for (int i = 0; i < s_nv; i++) if (s_v[i].buf) IDirectSoundBuffer_Stop(s_v[i].buf);
    memcpy(t, s_v, sizeof(t)); memcpy(s_v, s_vother, sizeof(t)); memcpy(s_vother, t, sizeof(t));
    k = s_nv; s_nv = s_nvother; s_nvother = k;
    k = s_sound; s_sound = s_soundother; s_soundother = k;
    s_cmss = !s_cmss;
}

/* HRTF or CMSS-3D: each keeps its own versions, the other's stay loaded and silent */
static void set_mode(int cmss)
{
    if (cmss != s_cmss) {
        char from[MAX_PATH], why[600] = "";
        if (s_blind) blind(0);
        SetWindowTextA(s_result, s_warning);
        newest(from);
        swap_mode();
        if (cmss && !s_nv) {
            add_copy(from, "CMSS-3D off", "cmss=off", NULL, why, sizeof(why));
            add_copy(from, "CMSS-3D on", "cmss=on\ncmssintensity=0", NULL, why, sizeof(why));
            add_copy(from, "CMSS-3D strongest", "cmss=on\ncmssintensity=-100", NULL, why, sizeof(why));
            if (why[0]) SetWindowTextA(s_result, why);
            if (!s_nv) {                    /* (no room for them: back) */
                swap_mode();
                cmss = 0;
            }
        }
        for (int i = 0; i < COUNT(SOUNDS); i++) {
            const char *name = cmss ? STEREO[i] : SOUNDS[i];
            if (name) SetWindowTextA(s_sounds[i], name);
            ShowWindow(s_sounds[i], name ? SW_SHOW : SW_HIDE);
        }
        for (int i = 0; i < COUNT(MOVES); i++) EnableWindow(s_moves[i], !cmss);
        ShowWindow(s_add, cmss ? SW_HIDE : SW_SHOW);
        if (s_sound == COUNT(SOUNDS) - 1) s_sound = 0;          /* (a WAV is loaded for one mode) */
        s_cur = 0;
        shuffle();
        CheckRadioButton(s_wnd, ID_SOUND, ID_SOUND + COUNT(SOUNDS) - 1, ID_SOUND + s_sound);
        choose_sound(s_sound);
        layout();
        labels();
    }
    CheckRadioButton(s_wnd, ID_MODE, ID_MODE + 1, ID_MODE + s_cmss);
}

static void put_at(int x, int y)
{
    const RECT r = map_rect();
    const double m = (r.right - r.left) / 2 - px(14), dx = (x - (r.left + r.right) / 2) / m, dy = ((r.top + r.bottom) / 2 - y) / m;
    double d = 3 * sqrt(dx * dx + dy * dy);
    if (s_move != COUNT(MOVES) - 1) choose_move(COUNT(MOVES) - 1);
    if (d > 0.05) s_az = fmod(atan2(dx, dy) * 180 / M_PI + 360, 360);
    s_dist = d > 3 ? 3 : d < 0.3 ? 0.3 : d;
}

static HWND control(const char *cls, const char *text, DWORD style, int x, int y, int w, int h, int id)
{
    HWND c = CreateWindowExA(0, cls, text, WS_CHILD | WS_VISIBLE | style, px(x), px(y), px(w), px(h), s_wnd, (HMENU)(INT_PTR)id, NULL, NULL);
    SendMessageA(c, WM_SETFONT, (WPARAM)s_font, TRUE);
    return c;
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_TIMER: step(); return 0;
    case WM_DROPFILES: {
        static wchar_t path[MAXV][MAX_PATH];
        const wchar_t *list[MAXV];
        const HDROP d = (HDROP)w;
        const UINT all = DragQueryFileW(d, 0xffffffff, NULL, 0);
        int n = 0;
        for (UINT i = 0; i < all && n < MAXV; i++) {
            if (!DragQueryFileW(d, i, path[n], MAX_PATH)) continue;
            const wchar_t *ext = wcsrchr(path[n], L'.');
            if (ext && !lstrcmpiW(ext, L".wav")) own_wav(path[n]);
            else { list[n] = path[n]; n++; }
        }
        DragFinish(d);
        if (n) { if (s_cmss) set_mode(0); add_files(list, n); }
        return 0; }
    case WM_ERASEBKGND: {
        RECT c, k = map_rect();
        GetClientRect(h, &c);
        const int dc = SaveDC((HDC)w);              /* (WM_PAINT gets the same DC: it must not keep the map left out) */
        ExcludeClipRect((HDC)w, 0, k.top, k.right + px(40), k.bottom + px(34));
        FillRect((HDC)w, &c, GetSysColorBrush(COLOR_BTNFACE));
        RestoreDC((HDC)w, dc);
        return 1; }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        const RECT k = map_rect();
        const int cw = k.right + px(40), ch = k.bottom + px(34);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bm = CreateCompatibleBitmap(dc, cw, ch);
        HGDIOBJ old = SelectObject(mem, bm);
        paint(mem);
        BitBlt(dc, 0, k.top, cw, ch - k.top, mem, 0, k.top, SRCCOPY);
        SelectObject(mem, old); DeleteObject(bm); DeleteDC(mem);
        EndPaint(h, &ps);
        return 0; }
    case WM_LBUTTONDOWN: {
        const RECT k = map_rect();
        const POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        SetFocus(h);
        if (PtInRect(&k, p) && !s_cmss) { SetCapture(h); put_at(p.x, p.y); }
        return 0; }
    case WM_MOUSEMOVE: if (GetCapture() == h) put_at(GET_X_LPARAM(l), GET_Y_LPARAM(l)); return 0;
    case WM_LBUTTONUP: if (GetCapture() == h) ReleaseCapture(); return 0;
    case WM_MOUSEWHEEL: {
        if (s_cmss) return 0;
        const double e = s_el + (GET_WHEEL_DELTA_WPARAM(w) > 0 ? 15 : -15);
        if (s_move != COUNT(MOVES) - 1) choose_move(COUNT(MOVES) - 1);
        s_el = e > 90 ? 90 : e < -90 ? -90 : e;
        return 0; }
    case WM_COMMAND: {
        const int id = LOWORD(w);
        if (HIWORD(w) != BN_CLICKED) return 0;
        if (id >= ID_VER && id < ID_VER + MAXV) choose(id - ID_VER);
        else if (id >= ID_SOUND && id < ID_SOUND + COUNT(SOUNDS)) choose_sound(id - ID_SOUND);
        else if (id == ID_MODE || id == ID_MODE + 1) set_mode(id - ID_MODE);
        else if (id >= ID_MOVE && id < ID_MOVE + COUNT(MOVES)) choose_move(id - ID_MOVE);
        else if (id == ID_BLIND) blind(!s_blind);
        else if (id == ID_ADD) ask_sofa();
        else if (id == ID_PLAY) { s_playing = !s_playing; SetWindowTextA(s_play, s_playing ? "&Pause" : "&Play"); hear(); }
        else if (id == ID_LIKE && s_blind) {
            s_v[s_order[s_cur]].likes++;
            if (++s_round >= ROUNDS) blind(0); else { s_cur = 0; shuffle(); hear(); labels(); }
        }
        return 0; }
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

static void drop_all(void)
{
    while (s_nv) drop_version(s_nv - 1);
    memcpy(s_v, s_vother, sizeof(s_v));
    s_nv = s_nvother;
    while (s_nv) drop_version(s_nv - 1);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    (void)prev; (void)cmd;
    char dir[MAX_PATH], why[600] = "";
    SetProcessDPIAware();
    HDC sc = GetDC(NULL); s_dpi = GetDeviceCaps(sc, LOGPIXELSY); ReleaseDC(NULL, sc);
    RECT work;                                  /* (smaller where the window with nine versions would not fit) */
    if (SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0)) while (s_dpi > 72 && px(710) > work.bottom - work.top) s_dpi--;
    GetSystemDirectoryA(dir, MAX_PATH);         /* (shell32's own manifest: buttons as the system draws them) */
    ACTCTXA ac = { sizeof(ac), ACTCTX_FLAG_RESOURCE_NAME_VALID | ACTCTX_FLAG_ASSEMBLY_DIRECTORY_VALID, "shell32.dll", 0, 0,
                   dir, (LPCSTR)124, NULL, NULL };
    ULONG_PTR cookie;
    HANDLE ctx = CreateActCtxA(&ac);
    if (ctx != INVALID_HANDLE_VALUE) ActivateActCtx(ctx, &cookie);
    LoadLibraryA("comctl32.dll");
    CoInitialize(NULL);
    srand(GetTickCount());
    s_font = CreateFontA(-px(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, ANSI_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    s_bold = CreateFontA(-px(13), 0, 0, 0, FW_BOLD, 0, 0, 0, ANSI_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    WNDCLASSA wc = { 0, proc, 0, 0, inst, LoadIcon(NULL, IDI_APPLICATION), LoadCursor(NULL, IDC_ARROW), NULL, NULL, "reAL_listen" };
    RegisterClassA(&wc);
    const DWORD st = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    s_wnd = CreateWindowA("reAL_listen", "reAL: listen and compare", st, CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, NULL, NULL, inst, NULL);
    find_versions(why, sizeof(why));
    add_args(why, sizeof(why));
    if (!s_nv) {
        MessageBoxA(NULL, why[0] ? why : "There is no reAL to play with: listen.exe needs reAL's dsound.dll beside it, in the folder above, or "
                    "in folders beside it.  If this is a zip, unpack it first.", "listen", MB_ICONINFORMATION);
        return 1;
    }
    control("STATIC", "Compare:", SS_LEFT, 16, 14, 70, 20, -1);
    s_modes[0] = control("BUTTON", "&HRTF (sounds around me)", BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, 86, 10, 200, 24, ID_MODE);
    s_modes[1] = control("BUTTON", "&CMSS-3D (stereo music)", BS_AUTORADIOBUTTON, 296, 10, 200, 24, ID_MODE + 1);
    control("BUTTON", "Sound", BS_GROUPBOX, 366, 10 + DOWN, 318, 118, -1);
    for (int i = 0; i < COUNT(SOUNDS); i++)
        s_sounds[i] = control("BUTTON", SOUNDS[i], BS_AUTORADIOBUTTON | (i ? 0 : WS_GROUP | WS_TABSTOP),
                              380 + i / 3 * 150, 32 + DOWN + i % 3 * 28, 146, 24, ID_SOUND + i);
    control("BUTTON", "Movement", BS_GROUPBOX, 366, 136 + DOWN, 318, 200, -1);
    for (int i = 0; i < COUNT(MOVES); i++)
        s_moves[i] = control("BUTTON", MOVES[i], BS_AUTORADIOBUTTON | (i ? 0 : WS_GROUP | WS_TABSTOP),
                             380, 158 + DOWN + i * 28, 290, 24, ID_MOVE + i);
    control("STATIC", "Which one to hear (keys 1, 2, 3... or Space for the next):", SS_LEFT | WS_GROUP, 16, 356 + DOWN, 660, 20, -1);
    s_status = control("STATIC", "", SS_LEFT | SS_NOPREFIX, 0, 0, 668, 20, -1);
    s_blindbox = control("BUTTON", "&Blind test (names hidden)", BS_CHECKBOX | WS_TABSTOP, 0, 0, 204, 30, ID_BLIND);
    s_like = control("BUTTON", "I &like this one", BS_PUSHBUTTON | WS_TABSTOP, 0, 0, 180, 30, ID_LIKE);
    s_add = control("BUTTON", "&Add SOFA...", BS_PUSHBUTTON | WS_TABSTOP, 0, 0, 140, 30, ID_ADD);
    s_play = control("BUTTON", "&Pause", BS_PUSHBUTTON | WS_TABSTOP, 0, 0, 100, 30, ID_PLAY);
    s_result = control("STATIC", "", SS_LEFT | SS_NOPREFIX, 0, 0, 668, 52, -1);
    CheckRadioButton(s_wnd, ID_SOUND, ID_SOUND + COUNT(SOUNDS) - 1, ID_SOUND);
    shuffle();
    choose_move(0);
    choose_sound(0);
    check_added(0, why[0] ? why : s_warning);
    shuffle();
    layout();
    labels();
    DragAcceptFiles(s_wnd, TRUE);
    set_mode(strstr(GetCommandLineA(), " /cmss") != NULL);
    timeBeginPeriod(1);
    s_last = timeGetTime();
    SetTimer(s_wnd, 1, 15, NULL);
    ShowWindow(s_wnd, show);
    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && GetForegroundWindow() == s_wnd) {
            if (msg.wParam >= '1' && msg.wParam < (WPARAM)('1' + s_nv)) { choose((int)msg.wParam - '1'); continue; }
            if (msg.wParam == VK_SPACE) { if (s_nv) choose((s_cur + 1) % s_nv); continue; }
        }
        if (msg.message == WM_KEYUP && msg.wParam == VK_SPACE) continue;
        if (!IsDialogMessageA(s_wnd, &msg)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
    }
    drop_all();
    return 0;
}
