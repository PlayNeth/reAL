/* clocktest api: dmime's tracks' AddNotificationType, GetParam with no pointer and GetParamEx / SetParamEx, each
 * class made on its own.
 * clocktest <dir> clockseg|clockcfg: tracks playing in clock time (tools/sty/cases.py clocktracks), for
 * tests/comcmp.sh. The segment plays as a primary one; a tool in the performance's graph notes each message the
 * tracks send (its type, its time from the segment's start to 10 ms, whether it is held to reference time, its
 * value); then the performance's tempo is asked for at times in the segment (through the segment state's
 * GetParam), and the messages are printed in the order of their times. */
#define COBJMACROS
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dsound.h>
#include <dmusici.h>
#include <dmusicf.h>

typedef struct { IDirectMusicTool8 iface; LONG ref; } tool;
typedef struct { REFERENCE_TIME rt; DWORD type, flags, value; } entry;
static entry logv[512];
static int nlog;
static CRITICAL_SECTION cs;

static HRESULT WINAPI t_qi(IDirectMusicTool8 *i, REFIID r, void **o)
{
    if (IsEqualIID(r, &IID_IUnknown) || IsEqualIID(r, &IID_IDirectMusicTool) || IsEqualIID(r, &IID_IDirectMusicTool8)) {
        *o = i; return S_OK;
    }
    *o = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI t_addref(IDirectMusicTool8 *i) { return 2; }
static ULONG WINAPI t_release(IDirectMusicTool8 *i) { return 1; }
static HRESULT WINAPI t_init(IDirectMusicTool8 *i, IDirectMusicGraph *g) { return S_OK; }
static HRESULT WINAPI t_deliv(IDirectMusicTool8 *i, DWORD *d) { *d = DMUS_PMSGF_TOOL_IMMEDIATE; return S_OK; }
static HRESULT WINAPI t_nt(IDirectMusicTool8 *i, DWORD *n) { return E_NOTIMPL; }
static HRESULT WINAPI t_types(IDirectMusicTool8 *i, DWORD **a, DWORD n) { return E_NOTIMPL; }
static HRESULT WINAPI t_process(IDirectMusicTool8 *i, IDirectMusicPerformance *p, DMUS_PMSG *m)
{
    DWORD v = 0;
    switch (m->dwType) {
    case DMUS_PMSGT_NOTE: v = ((DMUS_NOTE_PMSG *)m)->bMidiValue | ((DMUS_NOTE_PMSG *)m)->mtDuration << 8; break;
    case DMUS_PMSGT_MIDI: v = ((DMUS_MIDI_PMSG *)m)->bStatus | ((DMUS_MIDI_PMSG *)m)->bByte1 << 8; break;
    case DMUS_PMSGT_CURVE: v = ((DMUS_CURVE_PMSG *)m)->bCCData | ((DMUS_CURVE_PMSG *)m)->nEndValue << 8; break;
    case DMUS_PMSGT_TEMPO: v = (DWORD)(((DMUS_TEMPO_PMSG *)m)->dblTempo * 10); break;
    case DMUS_PMSGT_LYRIC: v = ((DMUS_LYRIC_PMSG *)m)->wszString[0]; break;
    default: v = 0;
    }
    /* (a curve is noted when first sent, not at each step the output tool sends it again: those depend on when the
     * transport ran) */
    const int step = m->dwType == DMUS_PMSGT_CURVE && ((DMUS_CURVE_PMSG *)m)->mtOriginalStart;
    if ((m->dwType <= DMUS_PMSGT_SYSEX || m->dwType == DMUS_PMSGT_TEMPO || m->dwType == DMUS_PMSGT_CURVE ||
         m->dwType == DMUS_PMSGT_LYRIC) && !step) {
        EnterCriticalSection(&cs);
        if (nlog < 512) { entry *e = &logv[nlog++]; e->rt = m->rtTime; e->type = m->dwType; e->flags = m->dwFlags; e->value = v; }
        LeaveCriticalSection(&cs);
    }
    if (!m->pGraph || FAILED(IDirectMusicGraph_StampPMsg(m->pGraph, m))) return DMUS_S_FREE;
    return DMUS_S_REQUEUE;
}
static HRESULT WINAPI t_flush(IDirectMusicTool8 *i, IDirectMusicPerformance *p, DMUS_PMSG *m, REFERENCE_TIME rt) { return S_OK; }
static HRESULT WINAPI t_clone(IDirectMusicTool8 *i, IDirectMusicTool **o) { return E_NOTIMPL; }
static IDirectMusicTool8Vtbl t_vtbl = { t_qi, t_addref, t_release, t_init, t_deliv, t_nt, t_types, t_process, t_flush, t_clone };
static tool the_tool = { { &t_vtbl }, 1 };

static const CLSID segtrig = { 0xbae4d665, 0x4ea1, 0x11d3, { 0x8b, 0xda, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xb6 } };
static int bytime(const void *a, const void *b)
{
    const entry *x = a, *y = b;
    long tx = (long)(x->rt / 100000), ty = (long)(y->rt / 100000);       /* (to 10 ms) */
    if (tx != ty) return tx < ty ? -1 : 1;
    if (x->type != y->type) return x->type < y->type ? -1 : 1;
    return x->value < y->value ? -1 : x->value > y->value;
}
int main(int argc, char **argv)
{
    void *volatile keep = (void *)DirectSoundCreate; (void)keep;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 2) { printf("clocktest api | <dir> clockseg|clockcfg\n"); return 1; }
    InitializeCriticalSection(&cs);
    CoInitialize(NULL);
    if (!strcmp(argv[1], "api")) {
        static const struct { const CLSID *c; const char *n; } tr[] = {
            { &CLSID_DirectMusicTempoTrack, "tempo" }, { &CLSID_DirectMusicSeqTrack, "sequence" },
            { &CLSID_DirectMusicSysExTrack, "sysex" }, { &CLSID_DirectMusicTimeSigTrack, "time signature" },
            { &CLSID_DirectMusicMarkerTrack, "marker" }, { &CLSID_DirectMusicLyricsTrack, "lyrics" },
            { &CLSID_DirectMusicWaveTrack, "wave" }, { &segtrig, "segment trigger" },
            { &CLSID_DirectMusicParamControlTrack, "parameter control" },
        };
        for (size_t k = 0; k < sizeof(tr) / sizeof(*tr); k++) {
            IDirectMusicTrack *t = NULL;
            IDirectMusicTrack8 *t8 = NULL;
            HRESULT h = CoCreateInstance(tr[k].c, NULL, CLSCTX_INPROC, &IID_IDirectMusicTrack, (void **)&t);
            printf("%s: create %08lx\n", tr[k].n, h);
            if (!t) continue;
            printf("  AddNotificationType(segment) %08lx\n", IDirectMusicTrack_AddNotificationType(t, &GUID_NOTIFICATION_SEGMENT));
            printf("  RemoveNotificationType(measure) %08lx\n", IDirectMusicTrack_RemoveNotificationType(t, &GUID_NOTIFICATION_MEASUREANDBEAT));
            MUSIC_TIME mn = 77;
            printf("  GetParam(tempo, no pointer) %08lx\n", IDirectMusicTrack_GetParam(t, &GUID_TempoParam, 0, &mn, NULL));
            printf("  GetParam(time signature, no pointer) %08lx\n", IDirectMusicTrack_GetParam(t, &GUID_TimeSignature, 0, &mn, NULL));
            IDirectMusicTrack_QueryInterface(t, &IID_IDirectMusicTrack8, (void **)&t8);
            if (t8) {
                DMUS_TEMPO_PARAM tp;
                REFERENCE_TIME rn = 77;
                h = IDirectMusicTrack8_GetParamEx(t8, &GUID_TempoParam, 5000000, &rn, &tp, NULL, DMUS_TRACK_PARAMF_CLOCK);
                printf("  GetParamEx(tempo, clock) %08lx next %ld\n", h, SUCCEEDED(h) || rn == 77 ? (long)rn : -1);   /* (dmime's: what its stack held) */
                rn = 77;
                h = IDirectMusicTrack8_GetParamEx(t8, &GUID_DisableTempo, 0, &rn, NULL, NULL, 0);
                printf("  GetParamEx(disable tempo) %08lx next %ld\n", h, SUCCEEDED(h) || rn == 77 ? (long)rn : -1);
                printf("  SetParamEx(disable tempo, clock) %08lx\n", IDirectMusicTrack8_SetParamEx(t8, &GUID_DisableTempo, 5000000, NULL, NULL, DMUS_TRACK_PARAMF_CLOCK));
                IDirectMusicTrack8_Release(t8);
            } else printf("  no IDirectMusicTrack8\n");
            IDirectMusicTrack_Release(t);
        }
        printf("done\n");
        return 0;
    }
    if (argc < 3) return 1;
    IDirectMusicLoader8 *loader = NULL; IDirectMusicPerformance8 *perf = NULL; IDirectMusicSegment8 *seg = NULL;
    IDirectMusicGraph *graph = NULL;
    CoCreateInstance(&CLSID_DirectMusicLoader, NULL, CLSCTX_INPROC, &IID_IDirectMusicLoader8, (void **)&loader);
    CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, &IID_IDirectMusicPerformance8, (void **)&perf);
    HRESULT hr = IDirectMusicPerformance8_InitAudio(perf, NULL, NULL, NULL, DMUS_APATH_DYNAMIC_STEREO, 16, DMUS_AUDIOF_ALL, NULL);
    printf("InitAudio %08lx\n", hr);
    CoCreateInstance(&CLSID_DirectMusicGraph, NULL, CLSCTX_INPROC, &IID_IDirectMusicGraph, (void **)&graph);
    IDirectMusicGraph_InsertTool(graph, (IDirectMusicTool *)&the_tool.iface, NULL, 0, 0);
    IDirectMusicPerformance8_SetGraph(perf, graph);
    WCHAR dir[MAX_PATH], file[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, argv[1], -1, dir, MAX_PATH);
    MultiByteToWideChar(CP_ACP, 0, argv[2], -1, file, MAX_PATH - 4);
    wcscat(file, L".sgt");
    IDirectMusicLoader8_SetSearchDirectory(loader, &GUID_DirectMusicAllTypes, dir, FALSE);
    hr = IDirectMusicLoader8_LoadObjectFromFile(loader, &CLSID_DirectMusicSegment, &IID_IDirectMusicSegment8, file, (void **)&seg);
    printf("load %08lx\n", hr);
    if (FAILED(hr)) return 1;
    IDirectMusicPerformance8_AddNotificationType(perf, &GUID_NOTIFICATION_SEGMENT);
    REFERENCE_TIME t0 = 0; IDirectMusicPerformance8_GetTime(perf, &t0, NULL);
    IDirectMusicSegmentState *st = NULL;
    hr = IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg, NULL, NULL, DMUS_SEGF_REFTIME, t0 + 5000000, &st, NULL, NULL);
    printf("play %08lx\n", hr);
    REFERENCE_TIME start = 0; MUSIC_TIME mstart = 0;
    for (DWORD tick = GetTickCount(); GetTickCount() - tick < 3000;) {
        Sleep(10);
        DMUS_NOTIFICATION_PMSG *m = NULL;
        while (IDirectMusicPerformance8_GetNotificationPMsg(perf, &m) == S_OK && m) {
            if (m->dwNotificationOption == DMUS_NOTIFICATION_SEGSTART && !start) { start = m->rtTime; mstart = m->mtTime; }
            IDirectMusicPerformance8_FreePMsg(perf, (DMUS_PMSG *)m); m = NULL;
        }
        if (start && GetTickCount() - tick > 1300) break;
    }
    printf("started: %s\n", start ? "yes" : "no");
    /* the tempo through the segment state (it is still playing: 1.3 s into its 2 s, or its 8 bars) */
    static const MUSIC_TIME at[] = { 0, 100, 700, 1000 };
    for (int k = 0; k < 4; k++) {
        DMUS_TEMPO_PARAM tp = { 0, 0 };
        MUSIC_TIME next = -1;
        hr = IDirectMusicPerformance8_GetParam(perf, &GUID_TempoParam, 0xffffffff, 0, mstart + at[k], &next, &tp);
        printf("tempo at %ld: %08lx %.1f, next %ld\n", (long)at[k], hr, tp.dblTempo, (long)next);
    }
    Sleep(1500);
    IDirectMusicPerformance8_Stop(perf, NULL, NULL, 0, 0);
    Sleep(200);
    EnterCriticalSection(&cs);
    qsort(logv, nlog, sizeof(*logv), bytime);
    static const char *names[] = { "midi", "note", "sysex", "?", "tempo", "curve" };
    for (int k = 0; k < nlog; k++) {
        const entry *e = &logv[k];
        long ms = (long)((e->rt - start) / 10000);
        printf("%-5s at %ld0 ms, flags %lx, %lx\n", e->type <= 5 ? names[e->type] : "lyric", (ms + 5) / 10,
               e->flags & (DMUS_PMSGF_REFTIME | DMUS_PMSGF_MUSICTIME | DMUS_PMSGF_LOCKTOREFTIME), e->value);
    }
    LeaveCriticalSection(&cs);
    IDirectMusicPerformance8_CloseDown(perf);
    printf("done\n");
    return 0;
}
