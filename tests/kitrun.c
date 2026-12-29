/* kitrun - runs the lines of tools/alchemy-kit's list one after another on Windows, without anyone having to look after it
 *   kitrun.exe <list> <results folder>
 *   kitrun.exe rec <file.wav>          only records what the default output plays, until Enter is pressed
 * A line: name | folder | seconds | needs | command.  The command runs in the folder, its output goes to <results>\<name>.txt
 * and it is ended after that many seconds; no crash dialogue comes up.  "rec" in needs: what the default output plays
 * meanwhile is recorded to <results>\<name>.wav (WASAPI loopback, 16-bit stereo at the output's rate; on Windows XP, which
 * has none, what its recording device gives, "Stereo Mix" picked there: 44.1 kHz).  Any other word in
 * needs is a file: the line is left out when the folder doesn't have it.  # begins a remark, @ a line to show. */
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

DEFINE_GUID(KR_CLSID_MMDeviceEnumerator, 0xBCDE0395, 0xE52F, 0x467C, 0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E);
DEFINE_GUID(KR_IID_IMMDeviceEnumerator,  0xA95664D2, 0x9614, 0x4F35, 0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6);
DEFINE_GUID(KR_IID_IAudioClient,         0x1CB9AD4C, 0xDBFA, 0x4C32, 0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2);
DEFINE_GUID(KR_IID_IAudioCaptureClient,  0xC8ADBD64, 0xE71E, 0x48A0, 0xA4, 0xDE, 0x18, 0x5C, 0x39, 0x5C, 0xD3, 0x17);
DEFINE_GUID(KR_IID_IAudioRenderClient,   0xF294ACFC, 0x3146, 0x4483, 0xA7, 0xBF, 0xAD, 0xDC, 0xA7, 0xC2, 0x60, 0xE2);
DEFINE_GUID(KR_SUBTYPE_FLOAT,            0x00000003, 0x0000, 0x0010, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71);

/* ------------------------------------------------------------------ the recording */
static struct {
    IAudioClient *in, *out;             /* (out plays silence: a loopback gives nothing while nothing plays) */
    IAudioCaptureClient *cap;
    IAudioRenderClient *ren;
    WAVEFORMATEX *wf;
    UINT32 size;
    int flt;
    FILE *f;
    DWORD frames;
} r;
static void put_header(void)
{
    const DWORD n = r.frames * 4, rate = r.wf->nSamplesPerSec;
    const DWORD h[11] = { 0x46464952, 36 + n, 0x45564157, 0x20746d66, 16, 0x00020001, rate, rate * 4, 0x00100004, 0x61746164, n };
    fseek(r.f, 0, SEEK_SET);
    fwrite(h, 4, 11, r.f);
}
static const char *rec_open(const char *file)
{
    IMMDeviceEnumerator *en = NULL;
    IMMDevice *dev = NULL;
    memset(&r, 0, sizeof(r));
    if (FAILED(CoCreateInstance(&KR_CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &KR_IID_IMMDeviceEnumerator, (void **)&en))) return "no device enumerator";
    if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev))) return "no output";
    if (FAILED(IMMDevice_Activate(dev, &KR_IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)&r.out)) ||
        FAILED(IMMDevice_Activate(dev, &KR_IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)&r.in)) ||
        FAILED(IAudioClient_GetMixFormat(r.in, &r.wf))) return "no audio client";
    if (FAILED(IAudioClient_Initialize(r.out, AUDCLNT_SHAREMODE_SHARED, 0, 2000000, 0, r.wf, NULL)) ||
        FAILED(IAudioClient_GetService(r.out, &KR_IID_IAudioRenderClient, (void **)&r.ren)) ||
        FAILED(IAudioClient_GetBufferSize(r.out, &r.size))) return "the output does not open";
    if (FAILED(IAudioClient_Initialize(r.in, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 10000000, 0, r.wf, NULL)) ||
        FAILED(IAudioClient_GetService(r.in, &KR_IID_IAudioCaptureClient, (void **)&r.cap))) return "no loopback";
    r.flt = r.wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT ||
            (r.wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE && IsEqualGUID(&((WAVEFORMATEXTENSIBLE *)r.wf)->SubFormat, &KR_SUBTYPE_FLOAT));
    if (!r.flt && r.wf->wBitsPerSample != 16) return "a format not known here";
    if (!(r.f = fopen(file, "wb"))) return "the recording cannot be written";
    put_header();
    IAudioClient_Start(r.out);
    IAudioClient_Start(r.in);
    return NULL;
}
static void rec_step(void)
{
    UINT32 pad = 0, n;
    BYTE *d;
    DWORD fl;
    if (SUCCEEDED(IAudioClient_GetCurrentPadding(r.out, &pad)) && pad < r.size && SUCCEEDED(IAudioRenderClient_GetBuffer(r.ren, r.size - pad, &d)))
        IAudioRenderClient_ReleaseBuffer(r.ren, r.size - pad, AUDCLNT_BUFFERFLAGS_SILENT);
    while (SUCCEEDED(IAudioCaptureClient_GetNextPacketSize(r.cap, &n)) && n) {
        if (FAILED(IAudioCaptureClient_GetBuffer(r.cap, &d, &n, &fl, NULL, NULL))) break;
        for (UINT32 i = 0; i < n; i++) {
            short s[2] = { 0, 0 };
            for (int c = 0; c < 2 && !(fl & AUDCLNT_BUFFERFLAGS_SILENT); c++) {
                const UINT32 k = i * r.wf->nChannels + (r.wf->nChannels > 1 ? c : 0);
                float v = r.flt ? ((float *)d)[k] * 32767.0f : ((short *)d)[k];
                s[c] = (short)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            }
            fwrite(s, 4, 1, r.f);
        }
        r.frames += n;
        IAudioCaptureClient_ReleaseBuffer(r.cap, n);
    }
}
static void rec_close(void)
{
    if (r.f) { rec_step(); put_header(); fclose(r.f); }
    if (r.in) { IAudioClient_Stop(r.in); IAudioClient_Release(r.in); }
    if (r.out) { IAudioClient_Stop(r.out); IAudioClient_Release(r.out); }
    if (r.cap) IAudioCaptureClient_Release(r.cap);
    if (r.ren) IAudioRenderClient_Release(r.ren);
    memset(&r, 0, sizeof(r));
}

/* the same from the recording device waveIn has by default, for a Windows without WASAPI */
enum { WB = 16, WLEN = 4410 * 4 };
static struct { HWAVEIN h; WAVEHDR hd[WB]; char b[WB][WLEN]; int at; FILE *f; DWORD bytes; } wi;
static void wi_header(void)
{
    const DWORD h[11] = { 0x46464952, 36 + wi.bytes, 0x45564157, 0x20746d66, 16, 0x00020001, 44100, 44100 * 4, 0x00100004, 0x61746164, wi.bytes };
    fseek(wi.f, 0, SEEK_SET);
    fwrite(h, 4, 11, wi.f);
}
static const char *wi_open(const char *file)
{
    static const WAVEFORMATEX wf = { WAVE_FORMAT_PCM, 2, 44100, 44100 * 4, 4, 16, 0 };
    memset(&wi, 0, sizeof(wi));
    if (waveInOpen(&wi.h, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL)) { wi.h = NULL; return "no recording device"; }
    if (!(wi.f = fopen(file, "wb"))) return "the recording cannot be written";
    wi_header();
    for (int i = 0; i < WB; i++) {
        wi.hd[i].lpData = wi.b[i]; wi.hd[i].dwBufferLength = WLEN;
        waveInPrepareHeader(wi.h, &wi.hd[i], sizeof(WAVEHDR));
        waveInAddBuffer(wi.h, &wi.hd[i], sizeof(WAVEHDR));
    }
    waveInStart(wi.h);
    return NULL;
}
static void wi_step(int again)
{
    for (int n = 0; n < WB && (wi.hd[wi.at].dwFlags & WHDR_DONE); n++, wi.at = (wi.at + 1) % WB) {
        WAVEHDR *h = &wi.hd[wi.at];
        fwrite(h->lpData, 1, h->dwBytesRecorded, wi.f);
        wi.bytes += h->dwBytesRecorded;
        h->dwFlags &= ~WHDR_DONE;
        h->dwBytesRecorded = 0;
        if (again) waveInAddBuffer(wi.h, h, sizeof(WAVEHDR));
    }
}
static void wi_close(void)
{
    if (wi.h) {
        waveInReset(wi.h);
        if (wi.f) wi_step(0);
        for (int i = 0; i < WB; i++) if (wi.hd[i].dwFlags & WHDR_PREPARED) waveInUnprepareHeader(wi.h, &wi.hd[i], sizeof(WAVEHDR));
        waveInClose(wi.h);
    }
    if (wi.f) { wi_header(); fclose(wi.f); }
    memset(&wi, 0, sizeof(wi));
}

/* ------------------------------------------------------------------ the lines */
static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t') s++;
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
    return s;
}
static int split(char *line, char *f[5])
{
    int n = 0;
    for (char *p = line; n < 5; p++) {
        f[n++] = p;
        if (n == 5 || !(p = strchr(p, '|'))) break;
        *p = 0;
    }
    for (int i = 0; i < n; i++) f[i] = trim(f[i]);
    return n == 5;
}
static int missing(const char *folder, const char *needs, char *what, int *rec)
{
    char b[512], path[MAX_PATH];
    snprintf(b, sizeof(b), "%s", needs);
    *rec = 0;
    for (char *w = strtok(b, " "); w; w = strtok(NULL, " ")) {
        if (!strcmp(w, "rec")) { *rec = 1; continue; }
        snprintf(path, sizeof(path), "%s\\%s", folder, w);
        if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) { strcpy(what, w); return 1; }
    }
    return 0;
}
static DWORD run(const char *folder, const char *cmd, const char *out, DWORD seconds, int rec, int *ended)
{
    char line[1024], exe[MAX_PATH], full[MAX_PATH];
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    DWORD code = 0xffffffff;
    HANDLE h = CreateFileA(out, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, 0, NULL);
    snprintf(exe, sizeof(exe), "%s\\%.*s", folder, (int)strcspn(cmd, " "), cmd);
    GetFullPathNameA(exe, sizeof(full), full, NULL);
    snprintf(line, sizeof(line), "%s", cmd);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = h;
    si.hStdError = h;
    si.hStdInput = NULL;
    HANDLE job = CreateJobObjectA(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;
    memset(&li, 0, sizeof(li));
    li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof(li));
    *ended = 0;
    /* (sharing this console: DirectMusic asks for the window in front) */
    if (CreateProcessA(full, line, NULL, NULL, TRUE, CREATE_SUSPENDED, NULL, folder, &si, &pi)) {
        AssignProcessToJobObject(job, pi.hProcess);
        ResumeThread(pi.hThread);
        const DWORD t0 = GetTickCount();
        while (WaitForSingleObject(pi.hProcess, 20) == WAIT_TIMEOUT) {
            if (rec == 1) rec_step(); else if (rec) wi_step(1);
            if (GetTickCount() - t0 > seconds * 1000) { TerminateJobObject(job, 0xdead); *ended = 1; WaitForSingleObject(pi.hProcess, 5000); break; }
        }
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    } else {
        code = GetLastError();
        *ended = 2;
    }
    CloseHandle(job);
    CloseHandle(h);
    return code;
}

static DWORD WINAPI enter(void *done) { (void)getchar(); SetEvent(done); return 0; }
static int only_record(const char *file)
{
    HANDLE done = CreateEventA(NULL, TRUE, FALSE, NULL);
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    const char *why = rec_open(file);
    if (why) { printf("no recording: %s\n", why); return 1; }
    printf("Recording what this PC plays (%lu Hz) into %s.  Press Enter to stop.\n", r.wf->nSamplesPerSec, file);
    fflush(stdout);
    CloseHandle(CreateThread(NULL, 0, enter, done, 0, NULL));
    while (WaitForSingleObject(done, 50) == WAIT_TIMEOUT) rec_step();
    const DWORD secs = r.frames / r.wf->nSamplesPerSec;
    rec_close();
    printf("%lu seconds recorded\n", secs);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "rec")) return only_record(argv[2]);
    static char lines[256][512];
    int n = 0, total = 0, k = 0;
    FILE *f = argc > 2 ? fopen(argv[1], "r") : NULL;
    if (!f) { printf("kitrun <list> <results folder>\n"); return 2; }
    while (n < 256 && fgets(lines[n], sizeof(lines[n]), f)) {
        const char c = *trim(lines[n]);
        if (!c || c == '#') continue;
        if (c != '@') total++;
        n++;
    }
    fclose(f);
    setvbuf(stdout, NULL, _IONBF, 0);
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    CreateDirectoryA(argv[2], NULL);
    char path[MAX_PATH];
    snprintf(path, sizeof(path), "%s\\summary.txt", argv[2]);
    FILE *s = fopen(path, "a");
    if (!s) { printf("cannot write to %s\n", argv[2]); return 2; }
    for (int i = 0; i < n; i++) {
        char *c[5], what[MAX_PATH], *line = trim(lines[i]);
        int rec, ended;
        if (*line == '@') { printf("%s\n", trim(line + 1)); continue; }
        k++;
        if (!split(line, c)) { printf("[%d/%d] a line not understood\n", k, total); continue; }
        printf("[%d/%d] %s ... ", k, total, c[0]);
        if (missing(c[1], c[3], what, &rec)) {
            printf("left out (no %s)\n", what);
            fprintf(s, "%s: left out, no %s\n", c[0], what);
            continue;
        }
        const char *why = NULL;
        snprintf(path, sizeof(path), "%s\\%s.wav", argv[2], c[0]);
        if (rec && (why = getenv("KITRUN_WAVEIN") ? "no device enumerator" : rec_open(path))) {   /* (to try XP's way elsewhere) */
            rec_close();
            rec = 2;
            if (!strcmp(why, "no device enumerator")) why = wi_open(path);      /* (Windows XP) */
            if (why) { wi_close(); rec = 0; }
        }
        snprintf(path, sizeof(path), "%s\\%s.txt", argv[2], c[0]);
        const DWORD t0 = GetTickCount(), code = run(c[1], c[4], path, (DWORD)atoi(c[2]), rec, &ended);
        if (rec == 1) rec_close(); else if (rec) wi_close();
        const DWORD t = (GetTickCount() - t0 + 500) / 1000;
        const char *how = ended == 2 ? "did not start" : ended ? "stopped, took too long" : code ? "ended early" : "done";
        printf("%s (%lu s)\n", how, t);
        fprintf(s, "%s: %s, %lu s, code %lx%s%s\n", c[0], how, t, code, why ? ", not recorded: " : "", why ? why : "");
        fflush(s);
    }
    fclose(s);
    return 0;
}
