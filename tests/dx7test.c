/* dx7test - what changes with the interface an application asks the performance for: dmime keeps a version (6 when
 * created, 7 after a QueryInterface for IDirectMusicPerformance2, 8 after one for IDirectMusicPerformance8, each
 * QueryInterface setting it again) and answers DirectX 6/7 applications as DirectX 6/7 did; and the performance after
 * CloseDown; and Segment::InitPlay.  Prints every HRESULT and out-parameter.  Run with tests/comcmp.sh dx7test.exe
 * [6|7|8|qi|noport|stopall|closed|notify|initplay|stdpath|reopen|trackplay [segment files]]; trackplay (each of a segment
 * file's tracks played by the application on Segment::InitPlay's state) only when named. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <dmusici.h>
#include <dmusicc.h>
#include <dsound.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define P(...) do { printf(__VA_ARGS__); fflush(stdout); } while (0)

/* ------------------------------------------------------------------ a tool that notes what reaches it */
typedef struct {
    IDirectMusicTool IDirectMusicTool_iface;
    LONG ref;
    volatile LONG got;
    REFERENCE_TIME rt;
    MUSIC_TIME mt;
    DWORD flags;
} tool;
static tool *tl(IDirectMusicTool *i) { return (tool *)i; }
static HRESULT WINAPI t_qi(IDirectMusicTool *i, REFIID r, void **o)
{
    if (IsEqualIID(r, &IID_IUnknown) || IsEqualIID(r, &IID_IDirectMusicTool)) { *o = i; InterlockedIncrement(&tl(i)->ref); return S_OK; }
    *o = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI t_addref(IDirectMusicTool *i) { return InterlockedIncrement(&tl(i)->ref); }
static ULONG WINAPI t_release(IDirectMusicTool *i) { return InterlockedDecrement(&tl(i)->ref); }    /* (static) */
static HRESULT WINAPI t_init(IDirectMusicTool *i, IDirectMusicGraph *g) { return S_OK; }
static HRESULT WINAPI t_deliv(IDirectMusicTool *i, DWORD *d) { *d = DMUS_PMSGF_TOOL_IMMEDIATE; return S_OK; }
static HRESULT WINAPI t_nt(IDirectMusicTool *i, DWORD *n) { *n = 1; return S_OK; }
static HRESULT WINAPI t_types(IDirectMusicTool *i, DWORD **a, DWORD n) { if (n) (*a)[0] = DMUS_PMSGT_USER; return S_OK; }
static HRESULT WINAPI t_process(IDirectMusicTool *i, IDirectMusicPerformance *p, DMUS_PMSG *m)
{
    tool *t = tl(i);
    if (m->dwType == DMUS_PMSGT_USER && !t->got) { t->rt = m->rtTime; t->mt = m->mtTime; t->flags = m->dwFlags; InterlockedExchange(&t->got, 1); }
    return DMUS_S_FREE;
}
static HRESULT WINAPI t_flush(IDirectMusicTool *i, IDirectMusicPerformance *p, DMUS_PMSG *m, REFERENCE_TIME rt) { return S_OK; }
static IDirectMusicToolVtbl t_vtbl = { t_qi, t_addref, t_release, t_init, t_deliv, t_nt, t_types, t_process, t_flush };
static tool s_tool = { { &t_vtbl }, 1 };

static const GUID *iid_of(int v)
{
    return v == 8 ? &IID_IDirectMusicPerformance8 : v == 7 ? &IID_IDirectMusicPerformance2 : &IID_IDirectMusicPerformance;
}

/* the graph: before Init (DMUS_E_NOT_INIT is DirectX 8's answer), one set, and whether it is the one */
static void graph(IDirectMusicPerformance *pf, IDirectMusicGraph *mine, const char *when)
{
    IDirectMusicGraph *g = NULL;
    HRESULT hr = IDirectMusicPerformance_GetGraph(pf, &g);
    P("  %s: GetGraph %08lx %s\n", when, hr, !g ? "none" : g == mine ? "ours" : "another");
    if (g) IDirectMusicGraph_Release(g);
}
static void timing(IDirectMusicPerformance *pf, const char *when)
{
    DWORD a = 0xdead, b = 0xdead;
    HRESULT h1 = IDirectMusicPerformance_GetPrepareTime(pf, &a), h2 = IDirectMusicPerformance_GetBumperLength(pf, &b);
    P("  %s: GetPrepareTime %08lx %lu GetBumperLength %08lx %lu\n", when, h1, a, h2, b);
}
/* a user message with no time, as REFTIME, MUSICTIME or neither: DirectX 8 stamps "now", the others take it as it is */
static void send_untimed(IDirectMusicPerformance *pf, DWORD flags, const char *what)
{
    IDirectMusicGraph *pg = NULL;
    Sleep(50);                      /* (music time well past 0, as the performance just started) */
    IDirectMusicPerformance_QueryInterface(pf, &IID_IDirectMusicGraph, (void **)&pg);
    DMUS_PMSG *m = NULL;
    HRESULT hr = IDirectMusicPerformance_AllocPMsg(pf, sizeof(DMUS_PMSG), &m);
    if (FAILED(hr) || !m) { P("  %s: AllocPMsg %08lx\n", what, hr); if (pg) IDirectMusicGraph_Release(pg); return; }
    m->dwType = DMUS_PMSGT_USER;
    m->dwFlags = flags;
    m->rtTime = 0; m->mtTime = 0;
    HRESULT sh = pg ? IDirectMusicGraph_StampPMsg(pg, m) : E_FAIL;
    s_tool.got = 0;
    hr = IDirectMusicPerformance_SendPMsg(pf, m);
    if (FAILED(hr)) IDirectMusicPerformance_FreePMsg(pf, m);
    for (int k = 0; k < 100 && !s_tool.got; k++) Sleep(10);
    REFERENCE_TIME now = 0;
    IDirectMusicPerformance_GetTime(pf, &now, NULL);
    P("  %s: StampPMsg %08lx SendPMsg %08lx tool %s", what, sh, hr, s_tool.got ? "got it" : "nothing");
    if (s_tool.got) P(", time %s, mt %s, flags %lx", !s_tool.rt ? "0" : s_tool.rt <= now ? "now" : "later", !s_tool.mt ? "0" : "set",
                      s_tool.flags & (DMUS_PMSGF_REFTIME | DMUS_PMSGF_MUSICTIME));
    P("\n");
    if (pg) IDirectMusicGraph_Release(pg);
}

static void version(int v)
{
    IDirectMusicPerformance *pf = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, iid_of(v), (void **)&pf);
    P("  CoCreateInstance %08lx\n", hr);
    if (!pf) return;
    IDirectMusicGraph *mine = NULL;
    CoCreateInstance(&CLSID_DirectMusicGraph, NULL, CLSCTX_INPROC, &IID_IDirectMusicGraph, (void **)&mine);
    if (mine) IDirectMusicGraph_InsertTool(mine, &s_tool.IDirectMusicTool_iface, NULL, 0, 0);
    graph(pf, mine, "before Init");
    P("  before Init: SetGraph %08lx\n", IDirectMusicPerformance_SetGraph(pf, mine));
    graph(pf, mine, "before Init, set");
    P("  before Init: SetPrepareTime %08lx SetBumperLength %08lx\n", IDirectMusicPerformance_SetPrepareTime(pf, 1500),
      IDirectMusicPerformance_SetBumperLength(pf, 80));
    timing(pf, "before Init");
    IDirectMusic *dm = NULL;
    hr = IDirectMusicPerformance_Init(pf, &dm, NULL, NULL);
    P("  Init %08lx dm %s\n", hr, dm ? "yes" : "none");
    graph(pf, mine, "after Init");
    timing(pf, "after Init");
    P("  SetGraph %08lx\n", IDirectMusicPerformance_SetGraph(pf, mine));
    graph(pf, mine, "set after Init");
    send_untimed(pf, DMUS_PMSGF_REFTIME, "untimed, REFTIME");
    send_untimed(pf, DMUS_PMSGF_MUSICTIME, "untimed, MUSICTIME");
    send_untimed(pf, 0, "untimed, no flag");
    P("  SetPrepareTime %08lx SetBumperLength %08lx\n", IDirectMusicPerformance_SetPrepareTime(pf, 1200),
      IDirectMusicPerformance_SetBumperLength(pf, 70));
    P("  CloseDown %08lx\n", IDirectMusicPerformance_CloseDown(pf));
    graph(pf, mine, "after CloseDown");
    timing(pf, "after CloseDown");
    if (dm) { IDirectMusic_Release(dm); dm = NULL; }
    hr = IDirectMusicPerformance_Init(pf, &dm, NULL, NULL);
    P("  Init again %08lx dm %s\n", hr, dm ? "yes" : "none");
    graph(pf, mine, "after Init again");
    timing(pf, "after Init again");
    P("  CloseDown %08lx\n", IDirectMusicPerformance_CloseDown(pf));
    if (dm) IDirectMusic_Release(dm);
    P("  Release %lu\n", IDirectMusicPerformance_Release(pf));
    if (mine) IDirectMusicGraph_Release(mine);
}

/* each QueryInterface sets the version again: GetGraph before Init tells which */
static void qi(void)
{
    static const struct { const GUID *iid; const char *n; } seq[] = {
        { &IID_IDirectMusicPerformance8, "IDirectMusicPerformance8" }, { &IID_IDirectMusicPerformance2, "IDirectMusicPerformance2" },
        { &IID_IUnknown, "IUnknown" }, { &IID_IDirectMusicPerformance, "IDirectMusicPerformance" },
        { &IID_IDirectMusicPerformance8, "IDirectMusicPerformance8" }, { &IID_IDirectMusicGraph, "IDirectMusicGraph" },
        { &IID_IDirectMusicPerformance2, "IDirectMusicPerformance2" }, { &IID_IDirectMusicTool, "IDirectMusicTool" },
    };
    IDirectMusicPerformance *pf = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, &IID_IDirectMusicPerformance, (void **)&pf);
    P("  CoCreateInstance(IDirectMusicPerformance) %08lx\n", hr);
    if (!pf) return;
    graph(pf, NULL, "as created");
    for (int k = 0; k < (int)(sizeof(seq) / sizeof(seq[0])); k++) {
        IUnknown *u = NULL;
        hr = IDirectMusicPerformance_QueryInterface(pf, seq[k].iid, (void **)&u);
        P("  QueryInterface(%s) %08lx\n", seq[k].n, hr);
        if (u) IUnknown_Release(u);
        graph(pf, NULL, "then");
    }
    P("  Release %lu\n", IDirectMusicPerformance_Release(pf));
}

/* Init without AddPort: no port, so no latency and no PChannels, also once a segment plays */
static void latency(IDirectMusicPerformance *pf, const char *when)
{
    REFERENCE_TIME now = 0, lat = 0;
    IDirectMusicPerformance_GetTime(pf, &now, NULL);
    HRESULT hr = IDirectMusicPerformance_GetLatencyTime(pf, &lat);
    IDirectMusicPort *pp = NULL;
    DWORD g = 0xdead, c = 0xdead;
    HRESULT ph = IDirectMusicPerformance_PChannelInfo(pf, 0, &pp, &g, &c);
    P("  %s: GetLatencyTime %08lx %s, PChannelInfo(0) %08lx port %s group %lx channel %lx\n", when, hr,
      lat - now <= 50000 ? "now" : "ahead", ph, pp ? "yes" : "none", g, c);
    if (pp) IDirectMusicPort_Release(pp);
}
static void noport(int v)
{
    IDirectMusicPerformance *pf = NULL;
    CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, iid_of(v), (void **)&pf);
    if (!pf) { P("  no performance\n"); return; }
    P("  Init %08lx\n", IDirectMusicPerformance_Init(pf, NULL, NULL, NULL));
    latency(pf, "after Init");
    IDirectMusicSegment *seg = NULL;
    CoCreateInstance(&CLSID_DirectMusicSegment, NULL, CLSCTX_INPROC, &IID_IDirectMusicSegment, (void **)&seg);
    if (seg) {
        IDirectMusicSegment_SetLength(seg, DMUS_PPQ * 4);
        IDirectMusicSegmentState *st = NULL;
        P("  PlaySegment %08lx\n", IDirectMusicPerformance_PlaySegment(pf, seg, 0, 0, &st));
        Sleep(300);
        latency(pf, "playing");
        P("  AddPort(NULL) %08lx\n", IDirectMusicPerformance_AddPort(pf, NULL));
        latency(pf, "after AddPort");
        P("  Stop %08lx\n", IDirectMusicPerformance_Stop(pf, NULL, NULL, 0, 0));
        if (st) IDirectMusicSegmentState_Release(st);
        IDirectMusicSegment_Release(seg);
    }
    IDirectMusicPerformance_CloseDown(pf);
    IDirectMusicPerformance_Release(pf);
}

/* Stop of everything sets every PChannel back on its port: All Sound Off, Reset All Controllers (and a GM reset to a
 * DirectX 8 application's ports); a note held through Stop goes */
static DWORD voices(IDirectMusicPort *p)
{
    DMUS_SYNTHSTATS st;
    memset(&st, 0, sizeof(st));
    st.dwSize = sizeof(st);
    IDirectMusicPort_GetRunningStats(p, &st);
    return st.dwVoices;
}
static void send_midi(IDirectMusicPerformance *pf, BYTE status, BYTE b1, BYTE b2)
{
    DMUS_MIDI_PMSG *m = NULL;
    if (FAILED(IDirectMusicPerformance_AllocPMsg(pf, sizeof(*m), (DMUS_PMSG **)&m))) return;
    m->dwType = DMUS_PMSGT_MIDI; m->dwFlags = DMUS_PMSGF_REFTIME; m->rtTime = 0; m->dwPChannel = 0;
    m->bStatus = status; m->bByte1 = b1; m->bByte2 = b2;
    IDirectMusicGraph *pg = NULL;
    IDirectMusicPerformance_QueryInterface(pf, &IID_IDirectMusicGraph, (void **)&pg);
    if (pg) { IDirectMusicGraph_StampPMsg(pg, (DMUS_PMSG *)m); IDirectMusicGraph_Release(pg); }
    if (FAILED(IDirectMusicPerformance_SendPMsg(pf, (DMUS_PMSG *)m))) IDirectMusicPerformance_FreePMsg(pf, (DMUS_PMSG *)m);
}
static void stopall(int v)
{
    IDirectMusicPerformance *pf = NULL;
    CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, iid_of(v), (void **)&pf);
    if (!pf) { P("  no performance\n"); return; }
    P("  Init %08lx AddPort %08lx\n", IDirectMusicPerformance_Init(pf, NULL, NULL, NULL), IDirectMusicPerformance_AddPort(pf, NULL));
    IDirectMusicLoader8 *ld = NULL;
    CoCreateInstance(&CLSID_DirectMusicLoader, NULL, CLSCTX_INPROC, &IID_IDirectMusicLoader8, (void **)&ld);
    IDirectMusicCollection *c = NULL;
    IDirectMusicInstrument *in = NULL;
    IDirectMusicDownloadedInstrument *di = NULL;
    IDirectMusicPort *port = NULL;
    if (ld) {
        WCHAR dir[MAX_PATH];
        GetCurrentDirectoryW(MAX_PATH, dir);
        IDirectMusicLoader8_SetSearchDirectory(ld, &GUID_DirectMusicAllTypes, dir, FALSE);
        IDirectMusicLoader8_LoadObjectFromFile(ld, &CLSID_DirectMusicCollection, &IID_IDirectMusicCollection, L"fe_hard.dls", (void **)&c);
    }
    DWORD patch = 0, g = 0, ch = 0;
    if (c) {
        WCHAR nm[64];
        IDirectMusicCollection_EnumInstrument(c, 0, &patch, nm, 64);
        IDirectMusicCollection_GetInstrument(c, patch, &in);
    }
    if (in) {
        IDirectMusicInstrument_SetPatch(in, 0);
        P("  DownloadInstrument %08lx\n", IDirectMusicPerformance_DownloadInstrument(pf, in, 0, &di, NULL, 0, &port, &g, &ch));
    }
    if (port) {
        send_midi(pf, 0x90, 60, 100);
        Sleep(2500);                /* (the synth's statistics are a second's) */
        P("  note on: %s\n", voices(port) ? "sounding" : "silent");
        P("  Stop %08lx\n", IDirectMusicPerformance_Stop(pf, NULL, NULL, 0, 0));
        Sleep(2500);
        P("  after Stop: %s\n", voices(port) ? "sounding" : "silent");
        send_midi(pf, 0x80, 60, 0);
        Sleep(300);
    }
    if (di && port) IDirectMusicPort_UnloadInstrument(port, di);
    if (di) IDirectMusicDownloadedInstrument_Release(di);
    if (port) IDirectMusicPort_Release(port);
    if (in) IDirectMusicInstrument_Release(in);
    if (c) IDirectMusicCollection_Release(c);
    if (ld) IDirectMusicLoader8_Release(ld);
    IDirectMusicPerformance_CloseDown(pf);
    IDirectMusicPerformance_Release(pf);
}

/* the notifications of a segment played to its end */
static void notify(int v)
{
    IDirectMusicPerformance *pf = NULL;
    CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, iid_of(v), (void **)&pf);
    if (!pf) { P("  no performance\n"); return; }
    HRESULT hr = IDirectMusicPerformance_Init(pf, NULL, NULL, NULL);
    P("  Init %08lx AddPort %08lx\n", hr, IDirectMusicPerformance_AddPort(pf, NULL));
    IDirectMusicSegment *seg = NULL;
    CoCreateInstance(&CLSID_DirectMusicSegment, NULL, CLSCTX_INPROC, &IID_IDirectMusicSegment, (void **)&seg);
    if (!seg) { P("  no segment\n"); IDirectMusicPerformance_Release(pf); return; }
    IDirectMusicSegment_SetLength(seg, DMUS_PPQ * 4);
    HANDLE ev = CreateEventA(NULL, FALSE, FALSE, NULL);
    IDirectMusicPerformance_SetNotificationHandle(pf, ev, 0);
    P("  AddNotificationType segment %08lx performance %08lx\n",
      IDirectMusicPerformance_AddNotificationType(pf, &GUID_NOTIFICATION_SEGMENT),
      IDirectMusicPerformance_AddNotificationType(pf, &GUID_NOTIFICATION_PERFORMANCE));
    IDirectMusicSegmentState *st = NULL;
    hr = IDirectMusicPerformance_PlaySegment(pf, seg, 0, 0, &st);
    P("  PlaySegment %08lx\n", hr);
    DWORD t0 = GetTickCount();
    int stopped = 0, n = 0;
    MUSIC_TIME mt0 = 0;
    if (st) IDirectMusicSegmentState_GetStartTime(st, &mt0);
    char got[32][48];               /* (sorted before printing: the ones at the same time come in either order) */
    while (!stopped && GetTickCount() - t0 < 8000) {
        WaitForSingleObject(ev, 100);
        DMUS_NOTIFICATION_PMSG *m;
        while (IDirectMusicPerformance_GetNotificationPMsg(pf, &m) == S_OK) {
            int perfn = IsEqualGUID(&m->guidNotificationType, &GUID_NOTIFICATION_PERFORMANCE);
            long d = (long)(m->mtTime - mt0);
            if (n < 32) snprintf(got[n], sizeof(got[n]), "%s %lu %s", perfn ? "performance" :
                                 IsEqualGUID(&m->guidNotificationType, &GUID_NOTIFICATION_SEGMENT) ? "segment" : "other",
                                 m->dwNotificationOption, d < 0 ? "before the end" : d ? "after the start" : "at the start");
            if (perfn && m->dwNotificationOption == DMUS_NOTIFICATION_MUSICSTOPPED) stopped = 1;
            IDirectMusicPerformance_FreePMsg(pf, (DMUS_PMSG *)m);
            n++;
        }
    }
    qsort(got, n < 32 ? n : 32, sizeof(got[0]), (int (*)(const void *, const void *))strcmp);
    for (int k = 0; k < n && k < 32; k++) P("  %s\n", got[k]);
    P("  %d notifications%s\n", n, stopped ? "" : ", no MUSICSTOPPED");
    if (st) IDirectMusicSegmentState_Release(st);
    IDirectMusicPerformance_CloseDown(pf);
    IDirectMusicSegment_Release(seg);
    IDirectMusicPerformance_Release(pf);
    CloseHandle(ev);
}

/* every method after CloseDown (dmime's CloseDown leaves the performance uninitialised: some refuse with
 * DMUS_E_NOT_INIT, the others answer as they do) */
static void closed(int audio)
{
    IDirectMusicPerformance8 *pf = NULL;
    CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, &IID_IDirectMusicPerformance8, (void **)&pf);
    if (!pf) { P("  no performance\n"); return; }
    HRESULT hr = audio ? IDirectMusicPerformance8_InitAudio(pf, NULL, NULL, NULL, DMUS_APATH_SHARED_STEREOPLUSREVERB, 16, DMUS_AUDIOF_ALL, NULL)
                       : IDirectMusicPerformance8_Init(pf, NULL, NULL, NULL);
    P("  %s %08lx\n", audio ? "InitAudio" : "Init", hr);
    if (!audio) P("  AddPort(NULL) %08lx\n", IDirectMusicPerformance8_AddPort(pf, NULL));
    IDirectMusicSegment8 *seg = NULL;
    CoCreateInstance(&CLSID_DirectMusicSegment, NULL, CLSCTX_INPROC, &IID_IDirectMusicSegment8, (void **)&seg);
    if (seg) IDirectMusicSegment8_SetLength(seg, DMUS_PPQ * 4);
    IDirectMusicAudioPath *defp = NULL;
    IDirectMusicPerformance8_GetDefaultAudioPath(pf, &defp);
    P("  CloseDown %08lx\n", IDirectMusicPerformance8_CloseDown(pf));
    IDirectMusicSegmentState *st = NULL;
    P("  PlaySegment %08lx\n", IDirectMusicPerformance8_PlaySegment(pf, (IDirectMusicSegment *)seg, 0, 0, &st));
    if (st) { IDirectMusicSegmentState_Release(st); st = NULL; }
    IDirectMusicSegmentState *st8 = NULL;
    P("  PlaySegmentEx %08lx\n", IDirectMusicPerformance8_PlaySegmentEx(pf, (IUnknown *)seg, NULL, NULL, 0, 0, &st8, NULL, NULL));
    if (st8) IDirectMusicSegmentState_Release(st8);
    P("  Stop %08lx\n", IDirectMusicPerformance8_Stop(pf, NULL, NULL, 0, 0));
    P("  StopEx %08lx\n", IDirectMusicPerformance8_StopEx(pf, (IUnknown *)seg, 0, 0));
    P("  GetSegmentState %08lx\n", IDirectMusicPerformance8_GetSegmentState(pf, &st, 0));
    if (st) IDirectMusicSegmentState_Release(st);
    P("  IsPlaying %08lx\n", IDirectMusicPerformance8_IsPlaying(pf, (IDirectMusicSegment *)seg, NULL));
    REFERENCE_TIME rt = 0; MUSIC_TIME mt = 0;
    P("  GetTime %08lx\n", IDirectMusicPerformance8_GetTime(pf, &rt, &mt));
    P("  MusicToReferenceTime %08lx\n", IDirectMusicPerformance8_MusicToReferenceTime(pf, 0, &rt));
    P("  ReferenceToMusicTime %08lx\n", IDirectMusicPerformance8_ReferenceToMusicTime(pf, rt, &mt));
    P("  GetLatencyTime %08lx\n", IDirectMusicPerformance8_GetLatencyTime(pf, &rt));
    P("  GetQueueTime %08lx\n", IDirectMusicPerformance8_GetQueueTime(pf, &rt));
    P("  AdjustTime %08lx\n", IDirectMusicPerformance8_AdjustTime(pf, 0));
    REFERENCE_TIME rr = 0;
    P("  GetResolvedTime %08lx\n", IDirectMusicPerformance8_GetResolvedTime(pf, 0, &rr, 0));
    DMUS_PMSG *m = NULL;
    hr = IDirectMusicPerformance8_AllocPMsg(pf, sizeof(DMUS_PMSG), &m);
    P("  AllocPMsg %08lx\n", hr);
    if (m) {
        m->dwType = DMUS_PMSGT_USER; m->dwFlags = DMUS_PMSGF_REFTIME;
        hr = IDirectMusicPerformance8_SendPMsg(pf, m);
        P("  SendPMsg %08lx\n", hr);
        if (FAILED(hr)) P("  FreePMsg %08lx\n", IDirectMusicPerformance8_FreePMsg(pf, m));
    }
    IDirectMusicGraph *g = NULL;
    P("  GetGraph %08lx\n", IDirectMusicPerformance8_GetGraph(pf, &g));
    if (g) IDirectMusicGraph_Release(g);
    P("  SetGraph(NULL) %08lx\n", IDirectMusicPerformance8_SetGraph(pf, NULL));
    HANDLE ev = CreateEventA(NULL, FALSE, FALSE, NULL);
    P("  SetNotificationHandle %08lx\n", IDirectMusicPerformance8_SetNotificationHandle(pf, ev, 0));
    DMUS_NOTIFICATION_PMSG *nm = NULL;
    P("  GetNotificationPMsg %08lx\n", IDirectMusicPerformance8_GetNotificationPMsg(pf, &nm));
    if (nm) IDirectMusicPerformance8_FreePMsg(pf, (DMUS_PMSG *)nm);
    P("  AddNotificationType %08lx\n", IDirectMusicPerformance8_AddNotificationType(pf, &GUID_NOTIFICATION_SEGMENT));
    P("  RemoveNotificationType %08lx\n", IDirectMusicPerformance8_RemoveNotificationType(pf, &GUID_NOTIFICATION_SEGMENT));
    P("  AddPort(NULL) %08lx\n", IDirectMusicPerformance8_AddPort(pf, NULL));
    P("  RemovePort(NULL) %08lx\n", IDirectMusicPerformance8_RemovePort(pf, NULL));
    IDirectMusicPort *port = NULL; DWORD gr = 0, ch = 0;
    P("  PChannelInfo %08lx\n", IDirectMusicPerformance8_PChannelInfo(pf, 0, &port, &gr, &ch));
    if (port) IDirectMusicPort_Release(port);
    P("  Invalidate %08lx\n", IDirectMusicPerformance8_Invalidate(pf, 0, 0));
    struct { MUSIC_TIME mtTime; double dblTempo; } tp;
    P("  GetParam(tempo) %08lx\n", IDirectMusicPerformance8_GetParam(pf, &GUID_TempoParam, 0xFFFFFFFF, 0, 0, NULL, &tp));
    P("  GetParamEx(tempo) %08lx\n", IDirectMusicPerformance8_GetParamEx(pf, &GUID_TempoParam, 0, 0xFFFFFFFF, 0, 0, NULL, &tp));
    P("  SetParam(mute) %08lx\n", IDirectMusicPerformance8_SetParam(pf, &GUID_MuteParam, 0xFFFFFFFF, 0, 0, NULL));
    long vol = 0;
    P("  SetGlobalParam(volume) %08lx\n", IDirectMusicPerformance8_SetGlobalParam(pf, &GUID_PerfMasterVolume, &vol, sizeof(vol)));
    P("  GetGlobalParam(volume) %08lx\n", IDirectMusicPerformance8_GetGlobalParam(pf, &GUID_PerfMasterVolume, &vol, sizeof(vol)));
    WORD w = 0; BYTE bb = 0;
    DMUS_CHORD_KEY ck; memset(&ck, 0, sizeof(ck));
    P("  MIDIToMusic %08lx\n", IDirectMusicPerformance8_MIDIToMusic(pf, 60, &ck, DMUS_PLAYMODE_FIXED, 0, &w));
    P("  MusicToMIDI %08lx\n", IDirectMusicPerformance8_MusicToMIDI(pf, 60, &ck, DMUS_PLAYMODE_FIXED, 0, &bb));
    DMUS_TIMESIGNATURE ts;              /* (TimeToRhythm divides by the time signature it has: none, on Microsoft's) */
    memset(&ts, 0, sizeof(ts)); ts.bBeatsPerMeasure = 4; ts.bBeat = 4; ts.wGridsPerBeat = 4;
    P("  RhythmToTime %08lx\n", IDirectMusicPerformance8_RhythmToTime(pf, 0, 0, 0, 0, &ts, &mt));
    IDirectMusicAudioPath *ap = NULL;
    P("  CreateStandardAudioPath %08lx\n", IDirectMusicPerformance8_CreateStandardAudioPath(pf, DMUS_APATH_DYNAMIC_STEREO, 16, TRUE, &ap));
    if (ap) IDirectMusicAudioPath_Release(ap);
    IDirectMusicAudioPath *dp = NULL;
    P("  GetDefaultAudioPath %08lx\n", IDirectMusicPerformance8_GetDefaultAudioPath(pf, &dp));
    if (dp) IDirectMusicAudioPath_Release(dp);
    P("  SetDefaultAudioPath(NULL) %08lx\n", IDirectMusicPerformance8_SetDefaultAudioPath(pf, NULL));
    P("  CloseDown again %08lx\n", IDirectMusicPerformance8_CloseDown(pf));
    if (defp) IDirectMusicAudioPath_Release(defp);
    if (seg) IDirectMusicSegment8_Release(seg);
    IDirectMusicPerformance8_Release(pf);
    CloseHandle(ev);
}

static ULONG refs(IUnknown *u) { IUnknown_AddRef(u); return IUnknown_Release(u); }
static void initplay(int init)
{
    IDirectMusicPerformance8 *pf = NULL;
    CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, &IID_IDirectMusicPerformance8, (void **)&pf);
    IDirectMusicSegment *seg = NULL;        /* (a segment asked for as IDirectMusicSegment2 or 8 has no InitPlay) */
    CoCreateInstance(&CLSID_DirectMusicSegment, NULL, CLSCTX_INPROC, &IID_IDirectMusicSegment, (void **)&seg);
    if (!pf || !seg) { P("  no objects\n"); return; }
    if (init) {
        P("  Init %08lx\n", IDirectMusicPerformance8_Init(pf, NULL, NULL, NULL));
        P("  AddPort(NULL) %08lx\n", IDirectMusicPerformance8_AddPort(pf, NULL));
    }
    IDirectMusicSegment_SetLength(seg, DMUS_PPQ * 4);
    IDirectMusicSegment_SetRepeats(seg, 3);
    IDirectMusicSegmentState *st = (IDirectMusicSegmentState *)(ULONG_PTR)1;
    P("  InitPlay(NULL state) %08lx\n", IDirectMusicSegment_InitPlay(seg, NULL, (IDirectMusicPerformance *)pf, 0));
    P("  InitPlay(NULL perf) %08lx", IDirectMusicSegment_InitPlay(seg, &st, NULL, 0));
    P(" state %s\n", st == (IDirectMusicSegmentState *)(ULONG_PTR)1 ? "untouched" : st ? "set" : "NULL");
    st = NULL;
    ULONG pr = refs((IUnknown *)pf), sr = refs((IUnknown *)seg);
    HRESULT hr = IDirectMusicSegment_InitPlay(seg, &st, (IDirectMusicPerformance *)pf, 0x1234);
    P("  InitPlay %08lx state %s, performance refs %+ld, segment refs %+ld\n", hr, st ? "set" : "NULL",
      (long)refs((IUnknown *)pf) - (long)pr, (long)refs((IUnknown *)seg) - (long)sr);
    if (!st) goto out;
    P("  state refs %lu\n", refs((IUnknown *)st));
    IDirectMusicSegmentState8 *st8 = NULL;
    P("  QI(SegmentState8) %08lx\n", IDirectMusicSegmentState_QueryInterface(st, &IID_IDirectMusicSegmentState8, (void **)&st8));
    IDirectMusicGraph *g = NULL;
    hr = IDirectMusicSegmentState_QueryInterface(st, &IID_IDirectMusicGraph, (void **)&g);
    P("  QI(Graph) %08lx\n", hr);
    if (g) IDirectMusicGraph_Release(g);
    DWORD r = 99;
    hr = IDirectMusicSegmentState_GetRepeats(st, &r);
    P("  GetRepeats %08lx %lu\n", hr, r);
    IDirectMusicSegment *gs = NULL;
    hr = IDirectMusicSegmentState_GetSegment(st, &gs);
    P("  GetSegment %08lx %s\n", hr, gs == (IDirectMusicSegment *)seg ? "the segment" : gs ? "another" : "NULL");
    if (gs) IDirectMusicSegment_Release(gs);
    MUSIC_TIME t = 99;
    hr = IDirectMusicSegmentState_GetStartTime(st, &t);
    P("  GetStartTime %08lx %ld\n", hr, (long)t);
    t = 99; hr = IDirectMusicSegmentState_GetSeek(st, &t);
    P("  GetSeek %08lx %ld\n", hr, (long)t);
    t = 99; hr = IDirectMusicSegmentState_GetStartPoint(st, &t);
    P("  GetStartPoint %08lx %ld\n", hr, (long)t);
    if (st8) {
        P("  SetTrackConfig %08lx\n", IDirectMusicSegmentState8_SetTrackConfig(st8, &CLSID_DirectMusicTempoTrack, 1, 0, 0, 0));
        IUnknown *o = NULL;
        hr = IDirectMusicSegmentState8_GetObjectInPath(st8, DMUS_PCHANNEL_ALL, DMUS_PATH_SEGMENT, 0, &GUID_All_Objects, 0, &IID_IUnknown, (void **)&o);
        P("  GetObjectInPath(segment) %08lx %s\n", hr, o ? "set" : "NULL");
        if (o) IUnknown_Release(o);
        o = NULL;
        hr = IDirectMusicSegmentState8_GetObjectInPath(st8, DMUS_PCHANNEL_ALL, DMUS_PATH_PERFORMANCE, 0, &GUID_All_Objects, 0, &IID_IUnknown, (void **)&o);
        P("  GetObjectInPath(performance) %08lx %s\n", hr, o == (IUnknown *)pf ? "the performance" : o ? "another" : "NULL");
        if (o) IUnknown_Release(o);
        IDirectMusicSegmentState8_Release(st8);
    }
    if (init) {
        IDirectMusicGraph *sg = NULL, *pg = NULL;
        IDirectMusicSegmentState_QueryInterface(st, &IID_IDirectMusicGraph, (void **)&sg);
        IDirectMusicPerformance8_QueryInterface(pf, &IID_IDirectMusicGraph, (void **)&pg);
        DMUS_PMSG *m = NULL;
        if (sg && SUCCEEDED(IDirectMusicPerformance8_AllocPMsg(pf, sizeof(DMUS_PMSG), &m))) {
            m->dwType = DMUS_PMSGT_USER; m->dwPChannel = 0;
            hr = IDirectMusicGraph_StampPMsg(sg, m);
            P("  StampPMsg %08lx flags %lx tool %s graph %s\n", hr, m->dwFlags, m->pTool ? "set" : "NULL",
              m->pGraph == sg ? "the state's" : m->pGraph == pg ? "the performance's" : m->pGraph ? "another" : "NULL");
            IDirectMusicPerformance8_FreePMsg(pf, m);
        }
        if (pg) IDirectMusicGraph_Release(pg);
        if (sg) IDirectMusicGraph_Release(sg);
        P("  IsPlaying(state) %08lx\n", IDirectMusicPerformance8_IsPlaying(pf, NULL, st));
        P("  Stop(state) %08lx\n", IDirectMusicPerformance8_Stop(pf, NULL, st, 0, 0));
        P("  StopEx(state) %08lx\n", IDirectMusicPerformance8_StopEx(pf, (IUnknown *)st, 0, 0));
        IDirectMusicSegmentState *ps = NULL;
        IDirectMusicSegment_SetRepeats(seg, 0);
        hr = IDirectMusicPerformance8_PlaySegmentEx(pf, (IUnknown *)seg, NULL, NULL, DMUS_SEGF_SECONDARY, 0, &ps, (IUnknown *)st, NULL);
        P("  PlaySegmentEx(from the state) %08lx\n", hr);
        if (ps) {
            P("  IsPlaying(the played one) %08lx\n", IDirectMusicPerformance8_IsPlaying(pf, NULL, ps));
            IDirectMusicPerformance8_Stop(pf, NULL, NULL, 0, 0);
            IDirectMusicSegmentState_Release(ps);
        }
    }
    P("  state Release %lu\n", IDirectMusicSegmentState_Release(st));
    P("  performance refs %lu\n", refs((IUnknown *)pf));      /* (the segment: still in the one played from the state) */
out:;
    IUnknown *s2 = NULL;
    IDirectMusicSegment_QueryInterface(seg, &IID_IDirectMusicSegment2, (void **)&s2);
    st = NULL;
    hr = IDirectMusicSegment_InitPlay(seg, &st, (IDirectMusicPerformance *)pf, 0);
    P("  InitPlay after QI(Segment2) %08lx state %s\n", hr, st ? "set" : "NULL");
    if (st) IDirectMusicSegmentState_Release(st);
    IDirectMusicSegment *c = NULL;
    hr = IDirectMusicSegment_Clone(seg, 0, 0, &c);
    if (c) {
        st = NULL;
        hr = IDirectMusicSegment_InitPlay(c, &st, (IDirectMusicPerformance *)pf, 0);
        P("  InitPlay on its clone %08lx state %s\n", hr, st ? "set" : "NULL");
        if (st) IDirectMusicSegmentState_Release(st);
        IDirectMusicSegment_Release(c);
    }
    if (s2) IUnknown_Release(s2);
    if (init) IDirectMusicPerformance8_CloseDown(pf);
    IDirectMusicSegment_Release(seg);
    IDirectMusicPerformance8_Release(pf);
}

/* ------------------------------------------------------------------ trackplay: each of a segment file's tracks
 * played by the application on the state Segment::InitPlay gives (InitPlay, Play over the segment, EndPlay), what
 * every call answers and the messages that reach the performance's graph */
typedef struct {
    IDirectMusicTool IDirectMusicTool_iface;
    LONG ref;
    CRITICAL_SECTION cs;
    IUnknown *state;                /* the state the tracks play on: a notification's punkUser compared to it */
    DWORD vid;                      /* the virtual track id played: messages from others (segments it starts) left out */
    int n;
    struct { DWORD type, pch; MUSIC_TIME mt; DWORD a, b, c; } m[512];
} logtool;
static logtool *lt(IDirectMusicTool *i) { return (logtool *)i; }
static HRESULT WINAPI lt_qi(IDirectMusicTool *i, REFIID r, void **o)
{
    if (IsEqualIID(r, &IID_IUnknown) || IsEqualIID(r, &IID_IDirectMusicTool)) { *o = i; InterlockedIncrement(&lt(i)->ref); return S_OK; }
    *o = NULL;
    return E_NOINTERFACE;
}
static ULONG WINAPI lt_addref(IDirectMusicTool *i) { return InterlockedIncrement(&lt(i)->ref); }
static ULONG WINAPI lt_release(IDirectMusicTool *i) { return InterlockedDecrement(&lt(i)->ref); }
static HRESULT WINAPI lt_init(IDirectMusicTool *i, IDirectMusicGraph *g) { return S_OK; }
static HRESULT WINAPI lt_deliv(IDirectMusicTool *i, DWORD *d) { *d = DMUS_PMSGF_TOOL_IMMEDIATE; return S_OK; }
static HRESULT WINAPI lt_nt(IDirectMusicTool *i, DWORD *n) { *n = 0; return S_OK; }
static HRESULT WINAPI lt_types(IDirectMusicTool *i, DWORD **a, DWORD n) { return E_NOTIMPL; }
static HRESULT WINAPI lt_process(IDirectMusicTool *i, IDirectMusicPerformance *p, DMUS_PMSG *m)
{
    logtool *t = lt(i);
    EnterCriticalSection(&t->cs);
    if (t->n < 512 && m->dwVirtualTrackID == t->vid) {
        int k = t->n++;
        t->m[k].type = m->dwType; t->m[k].pch = m->dwPChannel; t->m[k].mt = m->mtTime; t->m[k].a = t->m[k].b = t->m[k].c = 0;
        if (m->dwType == DMUS_PMSGT_SCRIPTLYRIC) t->m[k].mt = 0;       /* (stamped "now" when the routine runs) */
        if (m->dwType == DMUS_PMSGT_NOTE) {
            DMUS_NOTE_PMSG *n = (DMUS_NOTE_PMSG *)m;
            t->m[k].a = n->bMidiValue; t->m[k].b = n->bVelocity; t->m[k].c = (DWORD)n->mtDuration;
        } else if (m->dwType == DMUS_PMSGT_MIDI) {
            DMUS_MIDI_PMSG *n = (DMUS_MIDI_PMSG *)m;
            t->m[k].a = n->bStatus; t->m[k].b = n->bByte1; t->m[k].c = n->bByte2;
        } else if (m->dwType == DMUS_PMSGT_PATCH) {
            DMUS_PATCH_PMSG *n = (DMUS_PATCH_PMSG *)m;
            t->m[k].a = n->byInstrument; t->m[k].b = n->byMSB; t->m[k].c = n->byLSB;
        } else if (m->dwType == DMUS_PMSGT_TEMPO) {
            t->m[k].a = (DWORD)((DMUS_TEMPO_PMSG *)m)->dblTempo;
        } else if (m->dwType == DMUS_PMSGT_TRANSPOSE) {
            t->m[k].a = (DWORD)(LONG)((DMUS_TRANSPOSE_PMSG *)m)->nTranspose;
        } else if (m->dwType == DMUS_PMSGT_NOTIFICATION) {
            DMUS_NOTIFICATION_PMSG *n = (DMUS_NOTIFICATION_PMSG *)m;
            t->m[k].a = !m->punkUser ? 0 : m->punkUser == t->state ? 1 : 2;
            t->m[k].b = n->guidNotificationType.Data1; t->m[k].c = n->dwNotificationOption;
        } else if (m->dwType == DMUS_PMSGT_CURVE) {
            DMUS_CURVE_PMSG *n = (DMUS_CURVE_PMSG *)m;
            t->m[k].a = n->bType; t->m[k].b = n->bCCData; t->m[k].c = (DWORD)n->nEndValue;
        }
    }
    LeaveCriticalSection(&t->cs);
    return DMUS_S_FREE;
}
static HRESULT WINAPI lt_flush(IDirectMusicTool *i, IDirectMusicPerformance *p, DMUS_PMSG *m, REFERENCE_TIME rt) { return DMUS_S_FREE; }
static IDirectMusicToolVtbl lt_vtbl = { lt_qi, lt_addref, lt_release, lt_init, lt_deliv, lt_nt, lt_types, lt_process, lt_flush };
static int cmp_msg(const void *x, const void *y)
{
    const DWORD *a = x, *b = y;     /* (type, pch, mt, a, b, c) */
    if ((LONG)a[2] != (LONG)b[2]) return (LONG)a[2] < (LONG)b[2] ? -1 : 1;
    for (int k = 0; k < 6; k++) if (k != 2 && a[k] != b[k]) return a[k] < b[k] ? -1 : 1;
    return 0;
}

/* time() fixed in dmstyle, dmime and dmcompos (their srand(time(NULL)) seeds), as trktest does; reDM takes REDM_TIME */
#define FIXTIME 1234567
static long __cdecl fixed_time(long *t) { if (t) *t = FIXTIME; return FIXTIME; }
static void patch_import_name(HMODULE m, const char *dll, const char *name, void *fn)
{
    BYTE *base = (BYTE *)m;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dd = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (IMAGE_IMPORT_DESCRIPTOR *d = (void *)(base + dd->VirtualAddress); dd->VirtualAddress && d->Name; d++) {
        if (lstrcmpiA((char *)base + d->Name, dll)) continue;
        IMAGE_THUNK_DATA *on = (void *)(base + d->OriginalFirstThunk);
        void **slot = (void **)(base + d->FirstThunk);
        for (; on->u1.AddressOfData; on++, slot++) {
            if (IMAGE_SNAP_BY_ORDINAL(on->u1.Ordinal)) continue;
            IMAGE_IMPORT_BY_NAME *ibn = (void *)(base + on->u1.AddressOfData);
            if (strcmp((char *)ibn->Name, name)) continue;
            DWORD old;
            VirtualProtect(slot, sizeof(void *), PAGE_READWRITE, &old);
            *slot = fn;
            VirtualProtect(slot, sizeof(void *), old, &old);
        }
    }
}

static void trackplay(int nfiles, char **names)
{
    static const char *const dlls[] = { "dmstyle.dll", "dmime.dll", "dmcompos.dll" };
    for (int k = 0; k < 3; k++) {
        HMODULE m = LoadLibraryA(dlls[k]);
        if (m) patch_import_name(m, "msvcrt.dll", "time", (void *)fixed_time);
    }
    IDirectMusicPerformance8 *pf = NULL;
    IDirectMusicLoader8 *ld = NULL;
    CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, &IID_IDirectMusicPerformance8, (void **)&pf);
    CoCreateInstance(&CLSID_DirectMusicLoader, NULL, CLSCTX_INPROC, &IID_IDirectMusicLoader8, (void **)&ld);
    if (!pf || !ld) { P("  no objects\n"); return; }
    if (getenv("TP_INITAUDIO"))
        P("  InitAudio %08lx\n", IDirectMusicPerformance8_InitAudio(pf, NULL, NULL, NULL, DMUS_APATH_SHARED_STEREOPLUSREVERB, 16, DMUS_AUDIOF_ALL, NULL));
    else {
        P("  Init %08lx\n", IDirectMusicPerformance8_Init(pf, NULL, NULL, NULL));
        P("  AddPort(NULL) %08lx\n", IDirectMusicPerformance8_AddPort(pf, NULL));
        IDirectMusicPerformance8_AssignPChannelBlock(pf, 0, NULL, 1);
    }
    static logtool lg;
    lg.IDirectMusicTool_iface.lpVtbl = &lt_vtbl; lg.ref = 1;
    InitializeCriticalSection(&lg.cs);
    IDirectMusicGraph *g = NULL;
    CoCreateInstance(&CLSID_DirectMusicGraph, NULL, CLSCTX_INPROC, &IID_IDirectMusicGraph, (void **)&g);
    if (g) {
        IDirectMusicGraph_InsertTool(g, &lg.IDirectMusicTool_iface, NULL, 0, 0);
        P("  SetGraph %08lx\n", IDirectMusicPerformance8_SetGraph(pf, g));
    }
    WCHAR dir[MAX_PATH];
    GetCurrentDirectoryW(MAX_PATH, dir);
    IDirectMusicLoader8_SetSearchDirectory(ld, &GUID_DirectMusicAllTypes, dir, FALSE);
    static const GUID *nt[] = { &GUID_NOTIFICATION_MEASUREANDBEAT, &GUID_NOTIFICATION_SEGMENT, &GUID_NOTIFICATION_COMMAND,
                                &GUID_NOTIFICATION_CHORD, &GUID_NOTIFICATION_RECOMPOSE, &GUID_NOTIFICATION_PERFORMANCE };
    for (unsigned k = 0; k < sizeof(nt) / sizeof(nt[0]); k++) IDirectMusicPerformance8_AddNotificationType(pf, nt[k]);
    static char *dflt[] = { "bells1.sgt", "fe_hard_04.sgt" };
    if (!nfiles) { nfiles = 2; names = dflt; }
    for (int f = 0; f < nfiles; f++) {
        IDirectMusicSegment *file = NULL;
        WCHAR wn[MAX_PATH];
        /* ("8:name": the file asked for as IDirectMusicSegment8) */
        int as8 = !strncmp(names[f], "8:", 2);
        MultiByteToWideChar(CP_ACP, 0, names[f] + (as8 ? 2 : 0), -1, wn, MAX_PATH);
        HRESULT hr = IDirectMusicLoader8_LoadObjectFromFile(ld, &CLSID_DirectMusicSegment, as8 ? &IID_IDirectMusicSegment8 : &IID_IDirectMusicSegment,
                                                            wn, (void **)&file);
        P("  %s: load %08lx\n", names[f], hr);
        /* (no srand here: built against msvcrt.dll, it would reseed the rand() dmstyle draws from on Microsoft's
         * side only) */
        if (!file) continue;
        IDirectMusicSegment8 *f8 = NULL;
        IDirectMusicSegment_QueryInterface(file, &IID_IDirectMusicSegment8, (void **)&f8);
        if (f8) P("  Download %08lx\n", IDirectMusicSegment8_Download(f8, (IUnknown *)pf));
        MUSIC_TIME len = 0;
        IDirectMusicSegment_GetLength(file, &len);
        if (len > DMUS_PPQ * 16) len = DMUS_PPQ * 16;
        for (DWORD k = 0; k < 16; k++) {
            IDirectMusicTrack *t = NULL;
            { static const GUID any = { 0 }; hr = IDirectMusicSegment_GetTrack(file, &any, 0xffffffff, k, &t); }
            if (FAILED(hr)) { P("  track %lu: GetTrack %08lx\n", k, hr); break; }
            IPersist *ps = NULL;
            CLSID c = { 0 };
            if (SUCCEEDED(IDirectMusicTrack_QueryInterface(t, &IID_IPersist, (void **)&ps))) { IPersist_GetClassID(ps, &c); IPersist_Release(ps); }
            /* a fresh segment's InitPlay state: no engine state behind it */
            IDirectMusicSegment *seg = NULL;
            CoCreateInstance(&CLSID_DirectMusicSegment, NULL, CLSCTX_INPROC, &IID_IDirectMusicSegment, (void **)&seg);
            IDirectMusicSegmentState *st = NULL;
            if (seg) IDirectMusicSegment_SetLength(seg, len);
            hr = seg ? IDirectMusicSegment_InitPlay(seg, &st, (IDirectMusicPerformance *)pf, 0) : E_FAIL;
            static const struct { const GUID *g; const char *n; } kinds[] = {
                { &CLSID_DirectMusicSeqTrack, "seq" }, { &CLSID_DirectMusicSysExTrack, "sysex" },
                { &CLSID_DirectMusicTempoTrack, "tempo" }, { &CLSID_DirectMusicTimeSigTrack, "timesig" },
                { &CLSID_DirectMusicBandTrack, "band" }, { &CLSID_DirectMusicChordTrack, "chord" },
                { &CLSID_DirectMusicCommandTrack, "command" }, { &CLSID_DirectMusicStyleTrack, "style" },
                { &CLSID_DirectMusicMotifTrack, "motif" }, { &CLSID_DirectMusicSignPostTrack, "signpost" },
                { &CLSID_DirectMusicChordMapTrack, "chordmap" }, { &CLSID_DirectMusicMuteTrack, "mute" },
                { &CLSID_DirectMusicMarkerTrack, "marker" }, { &CLSID_DirectMusicLyricsTrack, "lyrics" },
                { &CLSID_DirectMusicSegmentTriggerTrack, "segtrig" }, { &CLSID_DirectMusicParamControlTrack, "paramctl" },
                { &CLSID_DirectMusicWaveTrack, "wave" }, { &CLSID_DirectMusicScriptTrack, "script" },
                { &CLSID_DirectMusicPatternTrack, "pattern" }, { &CLSID_DirectMusicMelodyFormulationTrack, "melform" },
            };
            const char *kind = "?";
            for (unsigned q = 0; q < sizeof(kinds) / sizeof(kinds[0]); q++)
                for (DWORD j = 0; j < 8; j++) {
                    IDirectMusicTrack *t2 = NULL;
                    if (FAILED(IDirectMusicSegment_GetTrack(file, kinds[q].g, 0xffffffff, j, &t2))) break;
                    IDirectMusicTrack_Release(t2);
                    if (t2 == t) kind = kinds[q].n;
                }
            P("  track %lu %s {%08lx}: state %08lx", k, kind, c.Data1, hr);
            lg.state = (IUnknown *)st;
            if (st) {
                void *d = (void *)(ULONG_PTR)1;
                EnterCriticalSection(&lg.cs); lg.n = 0; lg.vid = k + 1; LeaveCriticalSection(&lg.cs);
                hr = IDirectMusicTrack_InitPlay(t, st, (IDirectMusicPerformance *)pf, &d, k + 1, 0);
                P(" InitPlay %08lx data %s", hr, d == (void *)(ULONG_PTR)1 ? "untouched" : d ? "set" : "NULL");
                if (SUCCEEDED(hr)) {
                    MUSIC_TIME now = 0;
                    IDirectMusicPerformance8_GetTime(pf, NULL, &now);
                    MUSIC_TIME off = now + DMUS_PPQ * 2;
                    HRESULT a = IDirectMusicTrack_Play(t, d, 0, len / 2, off, DMUS_TRACKF_START | DMUS_TRACKF_SEEK, (IDirectMusicPerformance *)pf, st, k + 1);
                    HRESULT b = IDirectMusicTrack_Play(t, d, len / 2, len, off, 0, (IDirectMusicPerformance *)pf, st, k + 1);
                    P(" Play %08lx %08lx", a, b);
                    Sleep(300);
                    P(" EndPlay %08lx", IDirectMusicTrack_EndPlay(t, d));
                    EnterCriticalSection(&lg.cs);
                    int n = lg.n;
                    for (int i = 0; i < n; i++) if (lg.m[i].type != DMUS_PMSGT_SCRIPTLYRIC) lg.m[i].mt -= off;
                    qsort(lg.m, n, sizeof(lg.m[0]), cmp_msg);
                    P(" messages %d\n", n);
                    for (int i = 0; i < n; i++)
                        P("    type %lu pch %lu mt %ld %lu %lu %ld\n", lg.m[i].type, lg.m[i].pch, (long)lg.m[i].mt, lg.m[i].a,
                          lg.m[i].b, (long)lg.m[i].c);
                    lg.n = 0; lg.vid = 0;
                    LeaveCriticalSection(&lg.cs);
                    IDirectMusicPerformance8_Stop(pf, NULL, NULL, 0, 0);       /* (segments the track started) */
                    Sleep(50);
                } else P("\n");
                IDirectMusicSegmentState_Release(st);
            } else P("\n");
            if (seg) IDirectMusicSegment_Release(seg);
            IDirectMusicTrack_Release(t);
        }
        if (f8) { IDirectMusicSegment8_Unload(f8, (IUnknown *)pf); IDirectMusicSegment8_Release(f8); }
        IDirectMusicSegment_Release(file);
    }
    IDirectMusicPerformance8_Stop(pf, NULL, NULL, 0, 0);
    Sleep(100);
    IDirectMusicPerformance8_CloseDown(pf);
    if (g) IDirectMusicGraph_Release(g);
    IDirectMusicLoader8_Release(ld);
    IDirectMusicPerformance8_Release(pf);
}

/* standard audiopaths by how the performance was set up: after Init (no audiopaths), after InitAudio without
 * DMUS_AUDIOF_BUFFERS (dmime then makes them with no buffers) and with it; what each path has at its stages */
static void stdpath_stages(IDirectMusicAudioPath *ap)
{
    static const DWORD st[] = { DMUS_PATH_BUFFER, DMUS_PATH_BUFFER_DMO, DMUS_PATH_PORT, DMUS_PATH_PRIMARY_BUFFER };
    for (int k = 0; k < 4; k++) for (DWORD b = 0; b < 2; b++) {
        IUnknown *u = NULL;
        HRESULT hr = IDirectMusicAudioPath_GetObjectInPath(ap, DMUS_PCHANNEL_ALL, st[k], b, &GUID_All_Objects, 0, &IID_IUnknown, (void **)&u);
        P("    stage %lx buffer %lu: %08lx\n", st[k], b, hr);
        if (u) IUnknown_Release(u);
    }
}
static void stdpath(int how)
{
    static const DWORD types[] = { DMUS_APATH_SHARED_STEREOPLUSREVERB, DMUS_APATH_DYNAMIC_3D, DMUS_APATH_DYNAMIC_MONO,
                                   DMUS_APATH_DYNAMIC_STEREO, 2 };
    IDirectMusicPerformance8 *pf = NULL;
    CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, &IID_IDirectMusicPerformance8, (void **)&pf);
    if (!pf) { P("  no performance\n"); return; }
    HRESULT hr = how == 4 ? S_FALSE : how == 0 ? IDirectMusicPerformance8_Init(pf, NULL, NULL, NULL)
               : IDirectMusicPerformance8_InitAudio(pf, NULL, NULL, NULL, how == 3 ? 0 : DMUS_APATH_SHARED_STEREOPLUSREVERB, 16,
                                                    how & 1 ? DMUS_AUDIOF_3D | DMUS_AUDIOF_ENVIRON : DMUS_AUDIOF_ALL, NULL);
    P("  %s %08lx\n", how == 4 ? "no Init" : how ? "InitAudio" : "Init", hr);
    IDirectMusicAudioPath *dp = NULL;
    P("  GetDefaultAudioPath %08lx\n", IDirectMusicPerformance8_GetDefaultAudioPath(pf, &dp));
    if (dp) { stdpath_stages(dp); IDirectMusicAudioPath_Release(dp); }
    for (int t = 0; t < 5; t++) {
        IDirectMusicAudioPath *ap = NULL;
        HRESULT h2 = IDirectMusicPerformance8_CreateStandardAudioPath(pf, types[t], 16, TRUE, &ap);
        P("  CreateStandardAudioPath(%lu) %08lx%s\n", types[t], h2, ap ? " (a path)" : "");
        if (SUCCEEDED(h2) && ap) { stdpath_stages(ap); IDirectMusicAudioPath_Release(ap); }
    }
    IDirectMusicAudioPath *ap = NULL;
    P("  CreateStandardAudioPath(NULL out) %08lx\n", IDirectMusicPerformance8_CreateStandardAudioPath(pf, DMUS_APATH_DYNAMIC_MONO, 16, TRUE, NULL));
    ap = NULL;
    hr = IDirectMusicPerformance8_CreateStandardAudioPath(pf, DMUS_APATH_DYNAMIC_MONO, 0, TRUE, &ap);
    P("  CreateStandardAudioPath(0 pchannels) %08lx%s\n", hr, ap ? " (a path)" : "");
    if (SUCCEEDED(hr) && ap) IDirectMusicAudioPath_Release(ap);
    ap = NULL;
    P("  SetDefaultAudioPath(NULL) %08lx\n", IDirectMusicPerformance8_SetDefaultAudioPath(pf, NULL));
    {   /* the DirectX 7 way of setting up ports, against audiopaths */
        IDirectMusicPort *port = NULL; DWORD gr = 0, ch = 0;
        IDirectMusicPerformance8_PChannelInfo(pf, 0, &port, &gr, &ch);
        P("  AddPort(NULL) %08lx\n", IDirectMusicPerformance8_AddPort(pf, NULL));
        if (port) {
            P("  AssignPChannelBlock %08lx\n", IDirectMusicPerformance8_AssignPChannelBlock(pf, 0, port, 1));
            P("  AssignPChannel %08lx\n", IDirectMusicPerformance8_AssignPChannel(pf, 0, port, 1, 0));
            IDirectMusicPort_Release(port);
        }
        IDirectMusicAudioPath *d3 = NULL;
        P("  GetDefaultAudioPath %08lx\n", IDirectMusicPerformance8_GetDefaultAudioPath(pf, &d3));
        if (d3) IDirectMusicAudioPath_Release(d3);
    }
    P("  CloseDown %08lx\n", IDirectMusicPerformance8_CloseDown(pf));
    IDirectMusicAudioPath *dp2 = NULL;
    P("  GetDefaultAudioPath %08lx\n", IDirectMusicPerformance8_GetDefaultAudioPath(pf, &dp2));
    if (dp2) IDirectMusicAudioPath_Release(dp2);
    P("  SetDefaultAudioPath(NULL) %08lx\n", IDirectMusicPerformance8_SetDefaultAudioPath(pf, NULL));
    hr = IDirectMusicPerformance8_CreateStandardAudioPath(pf, DMUS_APATH_DYNAMIC_MONO, 16, TRUE, &ap);
    P("  CreateStandardAudioPath(7) %08lx%s\n", hr, ap ? " (a path)" : "");
    if (SUCCEEDED(hr) && ap) IDirectMusicAudioPath_Release(ap);
    IDirectMusicPerformance8_Release(pf);
}

/* ------------------------------------------------------------------ CloseDown and Init again: what is kept */
static DWORD s_opened;              /* when the last Init or InitAudio began */
static void show_state(IDirectMusicPerformance8 *pf, const char *when, MUSIC_TIME before)
{
    REFERENCE_TIME rt = 0; MUSIC_TIME mt = 0;
    HRESULT hr = IDirectMusicPerformance8_GetTime(pf, &rt, &mt);
    /* (from 0 at Init: no more than the time since at 120 a minute; going on from before: that much more) */
    long since = (long)(GetTickCount() - s_opened) * 1536 / 1000 + 100;
    if (before >= 0) P("  %s: GetTime %08lx music time %s\n", when, hr, mt < 0 ? "negative" : mt <= since ? "from 0" : "goes on");
    else P("  %s: GetTime %08lx\n", when, hr);
    float tempo = -1; long vol = 12345; char groove = 99; BOOL ad = 77;
    HRESULT h1 = IDirectMusicPerformance8_GetGlobalParam(pf, &GUID_PerfMasterTempo, &tempo, sizeof(tempo));
    HRESULT h2 = IDirectMusicPerformance8_GetGlobalParam(pf, &GUID_PerfMasterVolume, &vol, sizeof(vol));
    HRESULT h3 = IDirectMusicPerformance8_GetGlobalParam(pf, &GUID_PerfMasterGrooveLevel, &groove, sizeof(groove));
    HRESULT h4 = IDirectMusicPerformance8_GetGlobalParam(pf, &GUID_PerfAutoDownload, &ad, sizeof(ad));
    P("  %s: master tempo %08lx %.2f volume %08lx %ld groove %08lx %d autodownload %08lx %d\n", when, h1, tempo, h2, vol, h3, groove, h4, (int)ad);
    REFERENCE_TIME r0 = 0, r1 = 0;
    h1 = IDirectMusicPerformance8_MusicToReferenceTime(pf, mt + 7680, &r0);
    h2 = IDirectMusicPerformance8_MusicToReferenceTime(pf, mt + 7680 + 768, &r1);
    P("  %s: MusicToReferenceTime %08lx %08lx a beat ahead takes %ld ms\n", when, h1, h2, (long)((r1 - r0) / 10000));
    struct { MUSIC_TIME mtTime; double dblTempo; } tp = { 0, -1 };
    hr = IDirectMusicPerformance8_GetParam(pf, &GUID_TempoParam, 0xffffffff, 0, mt, NULL, &tp);
    P("  %s: GetParam tempo %08lx %.1f\n", when, hr, tp.dblTempo);
    IDirectMusicPort *port = (IDirectMusicPort *)1; DWORD grp = 99, ch = 99;
    hr = IDirectMusicPerformance8_PChannelInfo(pf, 0, &port, &grp, &ch);
    P("  %s: PChannelInfo(0) %08lx port %s group %lu channel %lu\n", when, hr, !port ? "null" : port == (void *)1 ? "untouched" : "yes", grp, ch);
    if (SUCCEEDED(hr) && port && port != (void *)1) IDirectMusicPort_Release(port);
    hr = IDirectMusicPerformance8_PChannelInfo(pf, 20, &port, &grp, &ch);
    P("  %s: PChannelInfo(20) %08lx\n", when, hr);
    if (SUCCEEDED(hr) && port && port != (void *)1) IDirectMusicPort_Release(port);
    IDirectMusicGraph *g = NULL;
    hr = IDirectMusicPerformance8_GetGraph(pf, &g);
    P("  %s: GetGraph %08lx %s\n", when, hr, g ? "one" : "none");
    if (g) IDirectMusicGraph_Release(g);
    IDirectMusicAudioPath *ap = NULL;
    hr = IDirectMusicPerformance8_GetDefaultAudioPath(pf, &ap);
    P("  %s: GetDefaultAudioPath %08lx %s\n", when, hr, ap ? "one" : "none");
    if (ap) IDirectMusicAudioPath_Release(ap);
    IDirectMusicSegmentState *st = (IDirectMusicSegmentState *)1;
    hr = IDirectMusicPerformance8_GetSegmentState(pf, &st, mt);
    P("  %s: GetSegmentState %08lx %s\n", when, hr, !st ? "null" : st == (void *)1 ? "untouched" : "one");
    if (SUCCEEDED(hr) && st && st != (void *)1) IDirectMusicSegmentState_Release(st);
}
/* the notifications waiting, by kind */
static void drain_notes(IDirectMusicPerformance8 *pf, const char *when)
{
    int n = 0, starts = 0, ends = 0;
    HRESULT hr, first = 1;
    DMUS_NOTIFICATION_PMSG *m;
    for (;;) {
        m = NULL;
        hr = IDirectMusicPerformance8_GetNotificationPMsg(pf, &m);
        if (first == 1) first = hr;
        if (hr != S_OK || !m) break;
        n++;
        if (m->dwNotificationOption == DMUS_NOTIFICATION_SEGSTART) starts++;
        if (m->dwNotificationOption == DMUS_NOTIFICATION_SEGEND) ends++;
        IDirectMusicPerformance8_FreePMsg(pf, (DMUS_PMSG *)m);
    }
    P("  %s: GetNotificationPMsg %08lx, %s (start %s, end %s)\n", when, first, n ? "some" : "none", starts ? "yes" : "no", ends ? "yes" : "no");
}
static void send_tempo(IDirectMusicPerformance8 *pf, double t)
{
    DMUS_TEMPO_PMSG *m = NULL;
    if (FAILED(IDirectMusicPerformance8_AllocPMsg(pf, sizeof(*m), (DMUS_PMSG **)&m)) || !m) return;
    m->dwType = DMUS_PMSGT_TEMPO; m->dwFlags = DMUS_PMSGF_REFTIME; m->rtTime = 0; m->dblTempo = t;
    m->dwPChannel = 0; m->dwGroupID = 0xffffffff;
    HRESULT hr = IDirectMusicPerformance8_SendPMsg(pf, (DMUS_PMSG *)m);
    P("  tempo message %08lx\n", hr);
    if (FAILED(hr)) IDirectMusicPerformance8_FreePMsg(pf, (DMUS_PMSG *)m);
}
static HRESULT open_perf(IDirectMusicPerformance8 *pf, int audio, const char *what)
{
    s_opened = GetTickCount();
    HRESULT hr = audio ? IDirectMusicPerformance8_InitAudio(pf, NULL, NULL, NULL, DMUS_APATH_SHARED_STEREOPLUSREVERB, 16, DMUS_AUDIOF_ALL, NULL)
                       : IDirectMusicPerformance8_Init(pf, NULL, NULL, NULL);
    P("  %s: %s %08lx\n", what, audio ? "InitAudio" : "Init", hr);
    if (!audio) {
        P("  %s: AddPort(NULL) %08lx\n", what, IDirectMusicPerformance8_AddPort(pf, NULL));
        P("  %s: AssignPChannelBlock %08lx\n", what, IDirectMusicPerformance8_AssignPChannelBlock(pf, 0, NULL, 1));
    }
    return hr;
}
static void reopen(int audio1, int audio2)
{
    IDirectMusicPerformance8 *pf = NULL;
    CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, &IID_IDirectMusicPerformance8, (void **)&pf);
    if (!pf) { P("  no performance\n"); return; }
    if (FAILED(open_perf(pf, audio1, "first"))) { IDirectMusicPerformance8_Release(pf); return; }
    show_state(pf, "first", -1);
    HANDLE ev = CreateEventA(NULL, FALSE, FALSE, NULL);
    P("  AddNotificationType %08lx SetNotificationHandle %08lx\n", IDirectMusicPerformance8_AddNotificationType(pf, &GUID_NOTIFICATION_SEGMENT),
      IDirectMusicPerformance8_SetNotificationHandle(pf, ev, 0));
    float tempo = 0.5f; long vol = -600; char groove = 5; BOOL ad = TRUE;
    P("  SetGlobalParam tempo %08lx volume %08lx groove %08lx autodownload %08lx\n",
      IDirectMusicPerformance8_SetGlobalParam(pf, &GUID_PerfMasterTempo, &tempo, sizeof(tempo)),
      IDirectMusicPerformance8_SetGlobalParam(pf, &GUID_PerfMasterVolume, &vol, sizeof(vol)),
      IDirectMusicPerformance8_SetGlobalParam(pf, &GUID_PerfMasterGrooveLevel, &groove, sizeof(groove)),
      IDirectMusicPerformance8_SetGlobalParam(pf, &GUID_PerfAutoDownload, &ad, sizeof(ad)));
    IDirectMusicGraph *mine = NULL;
    CoCreateInstance(&CLSID_DirectMusicGraph, NULL, CLSCTX_INPROC, &IID_IDirectMusicGraph, (void **)&mine);
    if (mine) IDirectMusicGraph_InsertTool(mine, &s_tool.IDirectMusicTool_iface, NULL, 0, 0);
    P("  SetGraph %08lx\n", IDirectMusicPerformance8_SetGraph(pf, mine));
    send_tempo(pf, 60.0);
    IDirectMusicSegment8 *seg = NULL;
    CoCreateInstance(&CLSID_DirectMusicSegment, NULL, CLSCTX_INPROC, &IID_IDirectMusicSegment8, (void **)&seg);
    if (seg) { IDirectMusicSegment8_SetLength(seg, DMUS_PPQ * 400); }
    IDirectMusicSegmentState *st = NULL;
    P("  PlaySegment %08lx\n", IDirectMusicPerformance8_PlaySegment(pf, (IDirectMusicSegment *)seg, 0, 0, &st));
    Sleep(6000);
    P("  IsPlaying %08lx\n", IDirectMusicPerformance8_IsPlaying(pf, (IDirectMusicSegment *)seg, NULL));
    show_state(pf, "playing", -1);
    REFERENCE_TIME rt = 0; MUSIC_TIME before = 0;
    IDirectMusicPerformance8_GetTime(pf, &rt, &before);
    P("  CloseDown %08lx\n", IDirectMusicPerformance8_CloseDown(pf));
    P("  closed: IsPlaying %08lx, the state's %08lx\n", IDirectMusicPerformance8_IsPlaying(pf, (IDirectMusicSegment *)seg, NULL),
      IDirectMusicPerformance8_IsPlaying(pf, NULL, st));
    drain_notes(pf, "closed");
    open_perf(pf, audio2, "second");
    show_state(pf, "second", before);
    drain_notes(pf, "second");
    P("  second: IsPlaying %08lx, the state's %08lx\n", IDirectMusicPerformance8_IsPlaying(pf, (IDirectMusicSegment *)seg, NULL),
      IDirectMusicPerformance8_IsPlaying(pf, NULL, st));
    if (st) { IDirectMusicSegmentState_Release(st); st = NULL; }
    /* played again: the notification types asked for before, the handle, the graph */
    ResetEvent(ev);
    IDirectMusicSegment8 *seg2 = NULL;
    CoCreateInstance(&CLSID_DirectMusicSegment, NULL, CLSCTX_INPROC, &IID_IDirectMusicSegment8, (void **)&seg2);
    if (seg2) IDirectMusicSegment8_SetLength(seg2, DMUS_PPQ / 2);
    P("  second: PlaySegment %08lx\n", IDirectMusicPerformance8_PlaySegment(pf, (IDirectMusicSegment *)seg2, 0, 0, NULL));
    DWORD w = WaitForSingleObject(ev, 1500);
    Sleep(1200);
    P("  second: the handle %s\n", w == WAIT_OBJECT_0 ? "signalled" : "not signalled");
    drain_notes(pf, "second, played");
    send_untimed((IDirectMusicPerformance *)pf, DMUS_PMSGF_REFTIME, "second, a user message");
    P("  second: SetGraph(NULL) %08lx\n", IDirectMusicPerformance8_SetGraph(pf, NULL));
    P("  CloseDown %08lx\n", IDirectMusicPerformance8_CloseDown(pf));
    open_perf(pf, audio1, "third");
    show_state(pf, "third", -1);
    P("  third: PlaySegment %08lx\n", IDirectMusicPerformance8_PlaySegment(pf, (IDirectMusicSegment *)seg2, 0, 0, NULL));
    Sleep(300);
    P("  CloseDown %08lx\n", IDirectMusicPerformance8_CloseDown(pf));
    if (seg) IDirectMusicSegment8_Release(seg);
    if (seg2) IDirectMusicSegment8_Release(seg2);
    if (mine) IDirectMusicGraph_Release(mine);
    CloseHandle(ev);
    P("  Release %lu\n", IDirectMusicPerformance8_Release(pf));
}

/* CloseDown and Init again: a created port, an audiopath and a state from before; what is set while closed */
static void reopen_kept(int audio)
{
    IDirectMusicPerformance8 *pf = NULL;
    CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, &IID_IDirectMusicPerformance8, (void **)&pf);
    if (!pf) { P("  no performance\n"); return; }
    IDirectMusic *dm = NULL;
    HRESULT hr = audio ? IDirectMusicPerformance8_InitAudio(pf, &dm, NULL, NULL, DMUS_APATH_SHARED_STEREOPLUSREVERB, 16, DMUS_AUDIOF_ALL, NULL)
                       : IDirectMusicPerformance8_Init(pf, &dm, NULL, NULL);
    P("  %s %08lx dm %s\n", audio ? "InitAudio" : "Init", hr, dm ? "yes" : "none");
    IDirectMusicPort *port = NULL;
    IDirectMusicAudioPath *ap = NULL;
    if (!audio && dm) {
        DMUS_PORTPARAMS8 pp;
        memset(&pp, 0, sizeof(pp));
        pp.dwSize = sizeof(pp);
        hr = IDirectMusic_CreatePort(dm, &CLSID_DirectMusicSynth, (DMUS_PORTPARAMS *)&pp, &port, NULL);
        P("  CreatePort %08lx\n", hr);
        if (port) {
            P("  Activate %08lx", IDirectMusicPort_Activate(port, TRUE));
            P(" AddPort %08lx", IDirectMusicPerformance8_AddPort(pf, port));
            P(" AssignPChannelBlock %08lx\n", IDirectMusicPerformance8_AssignPChannelBlock(pf, 0, port, 1));
        }
    } else if (audio) {
        hr = IDirectMusicPerformance8_CreateStandardAudioPath(pf, DMUS_APATH_DYNAMIC_STEREO, 4, TRUE, &ap);
        P("  CreateStandardAudioPath %08lx\n", hr);
    }
    IDirectMusicPort *q = (IDirectMusicPort *)1; DWORD g = 99, c = 99;
    hr = IDirectMusicPerformance8_PChannelInfo(pf, 3, &q, &g, &c);
    P("  PChannelInfo(3) %08lx %s group %lu channel %lu\n", hr, !q ? "no port" : q == (void *)1 ? "untouched" : q == port ? "the port" : "a port", g, c);
    if (SUCCEEDED(hr) && q && q != (void *)1) IDirectMusicPort_Release(q);
    IDirectMusicSegment8 *seg = NULL;
    CoCreateInstance(&CLSID_DirectMusicSegment, NULL, CLSCTX_INPROC, &IID_IDirectMusicSegment8, (void **)&seg);
    if (seg) IDirectMusicSegment8_SetLength(seg, DMUS_PPQ * 400);
    IDirectMusicSegmentState *st = NULL;
    P("  PlaySegmentEx %08lx\n", IDirectMusicPerformance8_PlaySegmentEx(pf, (IUnknown *)seg, NULL, NULL, 0, 0, &st, NULL, (IUnknown *)ap));
    Sleep(300);
    P("  CloseDown %08lx\n", IDirectMusicPerformance8_CloseDown(pf));
    /* set while closed */
    float tempo = 0.5f; char groove = 7;
    IDirectMusicGraph *mine = NULL;
    CoCreateInstance(&CLSID_DirectMusicGraph, NULL, CLSCTX_INPROC, &IID_IDirectMusicGraph, (void **)&mine);
    if (mine) IDirectMusicGraph_InsertTool(mine, &s_tool.IDirectMusicTool_iface, NULL, 0, 0);
    HANDLE ev = CreateEventA(NULL, FALSE, FALSE, NULL);
    P("  closed: SetGlobalParam tempo %08lx groove %08lx SetGraph %08lx AddNotificationType %08lx SetNotificationHandle %08lx\n",
      IDirectMusicPerformance8_SetGlobalParam(pf, &GUID_PerfMasterTempo, &tempo, sizeof(tempo)),
      IDirectMusicPerformance8_SetGlobalParam(pf, &GUID_PerfMasterGrooveLevel, &groove, sizeof(groove)),
      IDirectMusicPerformance8_SetGraph(pf, mine), IDirectMusicPerformance8_AddNotificationType(pf, &GUID_NOTIFICATION_SEGMENT),
      IDirectMusicPerformance8_SetNotificationHandle(pf, ev, 0));
    if (dm) { IDirectMusic_Release(dm); dm = NULL; }
    hr = audio ? IDirectMusicPerformance8_InitAudio(pf, &dm, NULL, NULL, DMUS_APATH_SHARED_STEREOPLUSREVERB, 16, DMUS_AUDIOF_ALL, NULL)
               : IDirectMusicPerformance8_Init(pf, &dm, NULL, NULL);
    P("  again: %s %08lx dm %s\n", audio ? "InitAudio" : "Init", hr, dm ? "yes" : "none");
    show_state(pf, "again", -1);
    {       /* the notification types and the event asked for while closed */
        IDirectMusicSegment8 *sn = NULL;
        CoCreateInstance(&CLSID_DirectMusicSegment, NULL, CLSCTX_INPROC, &IID_IDirectMusicSegment8, (void **)&sn);
        if (sn) IDirectMusicSegment8_SetLength(sn, DMUS_PPQ / 4);
        ResetEvent(ev);
        P("  again: PlaySegment %08lx", IDirectMusicPerformance8_PlaySegment(pf, (IDirectMusicSegment *)sn, 0, 0, NULL));
        DWORD wn = WaitForSingleObject(ev, 1500);
        Sleep(700);
        P(" the handle %s\n", wn == WAIT_OBJECT_0 ? "signalled" : "not signalled");
        drain_notes(pf, "again, asked for while closed");
        Sleep(2500);
        if (sn) IDirectMusicSegment8_Release(sn);
    }
    if (ap) {       /* the old audiopath as the default one */
        P("  again: SetDefaultAudioPath(the old one) %08lx", IDirectMusicPerformance8_SetDefaultAudioPath(pf, ap));
        IDirectMusicSegment8 *sd = NULL;
        CoCreateInstance(&CLSID_DirectMusicSegment, NULL, CLSCTX_INPROC, &IID_IDirectMusicSegment8, (void **)&sd);
        if (sd) IDirectMusicSegment8_SetLength(sd, DMUS_PPQ / 4);
        P(" PlaySegment %08lx", IDirectMusicPerformance8_PlaySegment(pf, (IDirectMusicSegment *)sd, DMUS_SEGF_SECONDARY, 0, NULL));
        Sleep(3000);                    /* (its notifications taken, so none is left for what follows, and its state
                                         * gone, which held the default path) */
        for (DMUS_NOTIFICATION_PMSG *n = NULL; IDirectMusicPerformance8_GetNotificationPMsg(pf, &n) == S_OK && n; n = NULL)
            IDirectMusicPerformance8_FreePMsg(pf, (DMUS_PMSG *)n);
        P(" SetDefaultAudioPath(NULL) %08lx\n", IDirectMusicPerformance8_SetDefaultAudioPath(pf, NULL));
        if (sd) IDirectMusicSegment8_Release(sd);
    }
    if (port) {
        q = (IDirectMusicPort *)1;
        hr = IDirectMusicPerformance8_PChannelInfo(pf, 3, &q, &g, &c);
        P("  again: PChannelInfo(3) %08lx %s\n", hr, !q ? "no port" : q == (void *)1 ? "untouched" : q == port ? "the port" : "a port");
        if (SUCCEEDED(hr) && q && q != (void *)1) IDirectMusicPort_Release(q);
        P("  again: RemovePort %08lx", IDirectMusicPerformance8_RemovePort(pf, port));
        P(" AddPort %08lx AssignPChannelBlock %08lx", IDirectMusicPerformance8_AddPort(pf, port), IDirectMusicPerformance8_AssignPChannelBlock(pf, 0, port, 1));
        P(" RemovePort %08lx\n", IDirectMusicPerformance8_RemovePort(pf, port));
    } else if (!audio) P("  again: AddPort(NULL) %08lx\n", IDirectMusicPerformance8_AddPort(pf, NULL));
    if (st) {
        MUSIC_TIME t = -5;
        IDirectMusicSegment *sg = (IDirectMusicSegment *)1;
        hr = IDirectMusicSegmentState_GetSegment(st, &sg);
        P("  again: the old state: IsPlaying %08lx GetSegment %08lx", IDirectMusicPerformance8_IsPlaying(pf, NULL, st), hr);
        if (SUCCEEDED(hr) && sg && sg != (void *)1) IDirectMusicSegment_Release(sg);
        P(" GetStartTime %08lx Stop %08lx\n", IDirectMusicSegmentState_GetStartTime(st, &t), IDirectMusicPerformance8_Stop(pf, NULL, st, 0, 0));
        IDirectMusicSegmentState_Release(st);
    }
    IDirectMusicSegment8 *seg2 = NULL;
    CoCreateInstance(&CLSID_DirectMusicSegment, NULL, CLSCTX_INPROC, &IID_IDirectMusicSegment8, (void **)&seg2);
    if (seg2) IDirectMusicSegment8_SetLength(seg2, DMUS_PPQ / 2);
    if (ap) {
        P("  again: the old audiopath: Activate %08lx", IDirectMusicAudioPath_Activate(ap, TRUE));
        P(" PlaySegmentEx %08lx\n", IDirectMusicPerformance8_PlaySegmentEx(pf, (IUnknown *)seg2, NULL, NULL, DMUS_SEGF_SECONDARY, 0, NULL, NULL, (IUnknown *)ap));
    }
    ResetEvent(ev);
    P("  again: PlaySegment %08lx\n", IDirectMusicPerformance8_PlaySegment(pf, (IDirectMusicSegment *)seg2, 0, 0, NULL));
    DWORD w = WaitForSingleObject(ev, 1500);
    Sleep(1200);
    P("  again: the handle %s\n", w == WAIT_OBJECT_0 ? "signalled" : "not signalled");
    drain_notes(pf, "again, played");
    send_untimed((IDirectMusicPerformance *)pf, DMUS_PMSGF_REFTIME, "again, a user message");
    if (ap) P("  the old audiopath: Release %lu\n", IDirectMusicAudioPath_Release(ap));
    P("  CloseDown %08lx\n", IDirectMusicPerformance8_CloseDown(pf));
    if (port) IDirectMusicPort_Release(port);
    if (dm) IDirectMusic_Release(dm);
    if (seg) IDirectMusicSegment8_Release(seg);
    if (seg2) IDirectMusicSegment8_Release(seg2);
    if (mine) IDirectMusicGraph_Release(mine);
    CloseHandle(ev);
    P("  Release %lu\n", IDirectMusicPerformance8_Release(pf));
}

/* CloseDown called by a tool, from the performance's own thread, and Init again afterwards */
typedef struct { IDirectMusicTool IDirectMusicTool_iface; LONG ref; volatile LONG done; HRESULT hr; LONG after; } cdtool;
static HRESULT WINAPI cd_process(IDirectMusicTool *i, IDirectMusicPerformance *p, DMUS_PMSG *m)
{
    cdtool *t = (cdtool *)i;
    if (InterlockedCompareExchange(&t->done, 1, 0) == 0) { t->hr = IDirectMusicPerformance_CloseDown(p); InterlockedExchange(&t->done, 2); }
    else InterlockedIncrement(&t->after);
    return DMUS_S_FREE;
}
static IDirectMusicToolVtbl cd_vtbl = { t_qi, t_addref, t_release, t_init, t_deliv, t_nt, t_types, cd_process, t_flush };
static void reopen_intool(void)
{
    static cdtool ct = { { &cd_vtbl }, 1 };
    IDirectMusicPerformance8 *pf = NULL;
    CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, &IID_IDirectMusicPerformance8, (void **)&pf);
    if (!pf) { P("  no performance\n"); return; }
    P("  InitAudio %08lx\n", IDirectMusicPerformance8_InitAudio(pf, NULL, NULL, NULL, DMUS_APATH_SHARED_STEREOPLUSREVERB, 16, DMUS_AUDIOF_ALL, NULL));
    IDirectMusicGraph *g = NULL;
    CoCreateInstance(&CLSID_DirectMusicGraph, NULL, CLSCTX_INPROC, &IID_IDirectMusicGraph, (void **)&g);
    if (g) IDirectMusicGraph_InsertTool(g, &ct.IDirectMusicTool_iface, NULL, 0, 0);
    P("  SetGraph %08lx\n", IDirectMusicPerformance8_SetGraph(pf, g));
    IDirectMusicGraph *pg = NULL;
    IDirectMusicPerformance8_QueryInterface(pf, &IID_IDirectMusicGraph, (void **)&pg);
    for (int k = 0; k < 3; k++) {
        DMUS_PMSG *m = NULL;
        if (FAILED(IDirectMusicPerformance8_AllocPMsg(pf, sizeof(DMUS_PMSG), &m)) || !m) break;
        m->dwType = DMUS_PMSGT_USER; m->dwFlags = DMUS_PMSGF_REFTIME; m->rtTime = 0;
        if (pg) IDirectMusicGraph_StampPMsg(pg, m);
        if (FAILED(IDirectMusicPerformance8_SendPMsg(pf, m))) IDirectMusicPerformance8_FreePMsg(pf, m);
    }
    if (pg) IDirectMusicGraph_Release(pg);
    for (int k = 0; k < 300 && ct.done != 2; k++) Sleep(10);
    Sleep(300);
    P("  the tool's CloseDown %s %08lx, messages after it: %s\n", ct.done == 2 ? "returned" : "did not return", ct.hr, ct.after ? "some" : "none");
    if (ct.done != 2) return;
    P("  GetTime %08lx\n", IDirectMusicPerformance8_GetTime(pf, NULL, NULL));
    P("  InitAudio again %08lx\n", IDirectMusicPerformance8_InitAudio(pf, NULL, NULL, NULL, DMUS_APATH_SHARED_STEREOPLUSREVERB, 16, DMUS_AUDIOF_ALL, NULL));
    show_state(pf, "again", -1);
    IDirectMusicSegment8 *seg = NULL;
    CoCreateInstance(&CLSID_DirectMusicSegment, NULL, CLSCTX_INPROC, &IID_IDirectMusicSegment8, (void **)&seg);
    if (seg) IDirectMusicSegment8_SetLength(seg, DMUS_PPQ / 2);
    P("  PlaySegment %08lx\n", IDirectMusicPerformance8_PlaySegment(pf, (IDirectMusicSegment *)seg, 0, 0, NULL));
    Sleep(500);
    P("  CloseDown %08lx\n", IDirectMusicPerformance8_CloseDown(pf));
    if (seg) IDirectMusicSegment8_Release(seg);
    if (g) IDirectMusicGraph_Release(g);
    P("  Release %lu\n", IDirectMusicPerformance8_Release(pf));
}


/* CloseDown twice with something set in between; and a state of the default path held through CloseDown and Init */
static void reopen_twice(void)
{
    IDirectMusicPerformance8 *pf = NULL;
    CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, &IID_IDirectMusicPerformance8, (void **)&pf);
    if (!pf) { P("  no performance\n"); return; }
    open_perf(pf, 1, "first");
    IDirectMusicSegment8 *seg = NULL;
    CoCreateInstance(&CLSID_DirectMusicSegment, NULL, CLSCTX_INPROC, &IID_IDirectMusicSegment8, (void **)&seg);
    if (seg) IDirectMusicSegment8_SetLength(seg, DMUS_PPQ * 400);
    IDirectMusicSegmentState *st = NULL;
    IDirectMusicAudioPath *dp = NULL;
    P("  PlaySegment %08lx", IDirectMusicPerformance8_PlaySegment(pf, (IDirectMusicSegment *)seg, 0, 0, &st));
    P(" GetDefaultAudioPath %08lx\n", IDirectMusicPerformance8_GetDefaultAudioPath(pf, &dp));
    Sleep(200);
    P("  CloseDown %08lx\n", IDirectMusicPerformance8_CloseDown(pf));
    float tempo = 0.5f;
    HANDLE ev = CreateEventA(NULL, FALSE, FALSE, NULL);
    P("  closed: SetGlobalParam %08lx AddNotificationType %08lx SetNotificationHandle %08lx\n",
      IDirectMusicPerformance8_SetGlobalParam(pf, &GUID_PerfMasterTempo, &tempo, sizeof(tempo)),
      IDirectMusicPerformance8_AddNotificationType(pf, &GUID_NOTIFICATION_SEGMENT), IDirectMusicPerformance8_SetNotificationHandle(pf, ev, 0));
    P("  CloseDown again %08lx\n", IDirectMusicPerformance8_CloseDown(pf));
    tempo = -1;
    P("  closed twice: GetGlobalParam %08lx %.2f\n", IDirectMusicPerformance8_GetGlobalParam(pf, &GUID_PerfMasterTempo, &tempo, sizeof(tempo)), tempo);
    open_perf(pf, 0, "second");         /* (the state and the old default path still held) */
    show_state(pf, "second", -1);
    IDirectMusicSegment8 *seg2 = NULL;
    CoCreateInstance(&CLSID_DirectMusicSegment, NULL, CLSCTX_INPROC, &IID_IDirectMusicSegment8, (void **)&seg2);
    if (seg2) IDirectMusicSegment8_SetLength(seg2, DMUS_PPQ / 2);
    ResetEvent(ev);
    P("  second: PlaySegment %08lx\n", IDirectMusicPerformance8_PlaySegment(pf, (IDirectMusicSegment *)seg2, 0, 0, NULL));
    DWORD w = WaitForSingleObject(ev, 1500);
    Sleep(1200);
    P("  second: the handle %s\n", w == WAIT_OBJECT_0 ? "signalled" : "not signalled");
    drain_notes(pf, "second, played");
    if (st) IDirectMusicSegmentState_Release(st);
    if (dp) IDirectMusicAudioPath_Release(dp);
    P("  CloseDown %08lx\n", IDirectMusicPerformance8_CloseDown(pf));
    if (seg) IDirectMusicSegment8_Release(seg);
    if (seg2) IDirectMusicSegment8_Release(seg2);
    CloseHandle(ev);
    P("  Release %lu\n", IDirectMusicPerformance8_Release(pf));
}

int main(int argc, char **argv)
{
    const char *only = argc > 1 ? argv[1] : NULL;
    LoadLibraryA("dsound.dll");
    CoInitialize(NULL);
    for (int v = 6; v <= 8; v++) {
        char n[2] = { (char)('0' + v), 0 };
        if (!only || !strcmp(only, n)) { P("as DirectX %d:\n", v); version(v); }
    }
    if (!only || !strcmp(only, "qi")) { P("qi:\n"); qi(); }
    if (!only || !strcmp(only, "noport"))
        for (int v = 6; v <= 8; v += 2) { P("noport, as DirectX %d:\n", v); noport(v); }
    if (!only || !strcmp(only, "stopall"))
        for (int v = 6; v <= 8; v += 2) { P("stopall, as DirectX %d:\n", v); stopall(v); }
    if (!only || !strcmp(only, "closed")) {
        P("closed, after Init:\n"); closed(0);
        P("closed, after InitAudio:\n"); closed(1);
    }
    if (!only || !strcmp(only, "notify"))
        for (int v = 6; v <= 8; v++) { P("notify, as DirectX %d:\n", v); notify(v); }
    if (!only || !strcmp(only, "initplay")) {
        P("initplay, no Init:\n"); initplay(0);
        P("initplay, after Init:\n"); initplay(1);
    }
    if (!only || !strcmp(only, "stdpath")) {
        P("stdpath, after Init:\n"); stdpath(0);
        P("stdpath, InitAudio without buffers:\n"); stdpath(1);
        P("stdpath, InitAudio:\n"); stdpath(2);
        P("stdpath, InitAudio without buffers or a default path:\n"); stdpath(3);
        P("stdpath, no Init:\n"); stdpath(4);
    }
    if (!only || !strcmp(only, "reopen")) {
        P("reopen, Init and Init:\n"); reopen(0, 0);
        P("reopen, Init and InitAudio:\n"); reopen(0, 1);
        P("reopen, InitAudio and Init:\n"); reopen(1, 0);
        P("reopen, InitAudio and InitAudio:\n"); reopen(1, 1);
        P("reopen, a port and what is set while closed, Init:\n"); reopen_kept(0);
        P("reopen, an audiopath and what is set while closed, InitAudio:\n"); reopen_kept(1);
        P("reopen, CloseDown by a tool:\n"); reopen_intool();
        P("reopen, CloseDown twice, and a state held through:\n"); reopen_twice();
    }
    if (only && !strcmp(only, "trackplay")) { P("trackplay:\n"); trackplay(argc - 2, argv + 2); }
    CoUninitialize();
    return 0;
}
