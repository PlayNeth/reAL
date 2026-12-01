/* edgetest: the performance's answers outside the usual order and to bad arguments, printed for tests/comcmp.sh to
 * compare with Microsoft's dmime:
 *   edgetest init      Init / InitAudio: a window handle that isn't a window, bad pointers (7730f1b0, 7730f6d1)
 *   edgetest ports     AddPort / RemovePort / AssignPChannel(Block) / PChannelInfo before Init, after it and after
 *                      CloseDown, unknown ports, the block number's bound, ports past eight (B9, B12, B13)
 *   edgetest ptrs      GetTime, Get/SetGraph, GetPrepareTime, GetBumperLength, ClonePMsg with bad pointers (B14)
 *   edgetest sendpmsg  SendPMsg of messages smaller than their type, and an application's wave message (B8)
 *   edgetest otherpath PlaySegmentEx on another performance's audiopath (7730d58a)
 *   edgetest retired   a segment state the performance has let go of: StampPMsg and GetObjectInPath (77316457) */
#define COBJMACROS
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <dmusici.h>

static IDirectMusicPerformance8 *newperf(void)
{
    IDirectMusicPerformance8 *p = NULL;
    CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectMusicPerformance8, (void **)&p);
    return p;
}
static void done(IDirectMusicPerformance8 *p) { IDirectMusicPerformance8_CloseDown(p); IDirectMusicPerformance8_Release(p); }
#define BAD ((void *)1)

static void init(void)
{
    IDirectMusicPerformance8 *p = newperf();
    IDirectMusic *dm = NULL;
    IDirectSound *ds = NULL;
    printf("Init(not a window) %08lx\n", IDirectMusicPerformance8_Init(p, NULL, NULL, (HWND)0x1234));
    printf("Init(bad IDirectMusic **) %08lx\n", IDirectMusicPerformance8_Init(p, BAD, NULL, NULL));
    printf("InitAudio(not a window) %08lx\n", IDirectMusicPerformance8_InitAudio(p, NULL, NULL, (HWND)0x1234, DMUS_APATH_DYNAMIC_STEREO, 1, DMUS_AUDIOF_ALL, NULL));
    printf("InitAudio(bad IDirectMusic **) %08lx\n", IDirectMusicPerformance8_InitAudio(p, BAD, NULL, NULL, DMUS_APATH_DYNAMIC_STEREO, 1, DMUS_AUDIOF_ALL, NULL));
    printf("InitAudio(bad IDirectSound **) %08lx\n", IDirectMusicPerformance8_InitAudio(p, NULL, BAD, NULL, DMUS_APATH_DYNAMIC_STEREO, 1, DMUS_AUDIOF_ALL, NULL));
    printf("InitAudio(IDirectSound ** to NULL) %08lx", IDirectMusicPerformance8_InitAudio(p, &dm, &ds, NULL, DMUS_APATH_DYNAMIC_STEREO, 1, DMUS_AUDIOF_ALL, NULL));
    printf(" dm %s ds %s\n", dm ? "set" : "null", ds ? "set" : "null");
    if (dm) IDirectMusic_Release(dm);
    if (ds) IDirectSound_Release(ds);
    printf("Init(not a window) once inited %08lx\n", IDirectMusicPerformance8_Init(p, NULL, NULL, (HWND)0x1234));
    printf("Init once inited %08lx\n", IDirectMusicPerformance8_Init(p, NULL, NULL, NULL));
    done(p);
}

static void info(IDirectMusicPerformance8 *p, DWORD pch, const char *what)
{
    IDirectMusicPort *port = NULL; DWORD g = 0xdead, c = 0xdead;
    HRESULT hr = IDirectMusicPerformance8_PChannelInfo(p, pch, &port, &g, &c);
    printf("  PChannelInfo(%lu) %s %08lx port %s group %lu channel %lu\n", pch, what, hr, port ? "set" : "none", g, c);
    if (port) IDirectMusicPort_Release(port);
}
static void ports(void)
{
    IDirectMusicPerformance8 *p = newperf();
    IDirectMusic8 *dm = NULL;
    IDirectMusicPort *port = NULL, *more[10] = { 0 };
    CoCreateInstance(&CLSID_DirectMusic, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectMusic8, (void **)&dm);
    IDirectMusic8_SetDirectSound(dm, NULL, NULL);
    DMUS_PORTPARAMS8 pp;
    memset(&pp, 0, sizeof(pp)); pp.dwSize = sizeof(pp);
    printf("CreatePort %08lx\n", IDirectMusic8_CreatePort(dm, &GUID_NULL, &pp, &port, NULL));
    printf("before Init:\n");
    printf("  RemovePort(unknown) %08lx\n", IDirectMusicPerformance8_RemovePort(p, port));
    printf("  AssignPChannel(unknown port) %08lx\n", IDirectMusicPerformance8_AssignPChannel(p, 0, port, 1, 0));
    printf("  AssignPChannelBlock(unknown port) %08lx\n", IDirectMusicPerformance8_AssignPChannelBlock(p, 0, port, 1));
    info(p, 0, "before Init");
    printf("  AddPort %08lx\n", IDirectMusicPerformance8_AddPort(p, port));
    printf("  Init after AddPort %08lx\n", IDirectMusicPerformance8_Init(p, NULL, NULL, NULL));
    done(p);
    p = newperf();
    printf("  AssignPChannel(NULL port) %08lx\n", IDirectMusicPerformance8_AssignPChannel(p, 0, NULL, 1, 0));
    printf("  InitAudio after AssignPChannel %08lx\n", IDirectMusicPerformance8_InitAudio(p, NULL, NULL, NULL, DMUS_APATH_DYNAMIC_STEREO, 1, DMUS_AUDIOF_ALL, NULL));
    done(p);
    p = newperf();
    printf("after Init:\n");
    printf("  Init %08lx\n", IDirectMusicPerformance8_Init(p, (IDirectMusic **)&dm, NULL, NULL));
    printf("  RemovePort(unknown) %08lx\n", IDirectMusicPerformance8_RemovePort(p, port));
    printf("  AssignPChannelBlock(unknown port) %08lx\n", IDirectMusicPerformance8_AssignPChannelBlock(p, 0, port, 1));
    printf("  AddPort %08lx\n", IDirectMusicPerformance8_AddPort(p, port));
    static const DWORD blocks[] = { 0x0ffffffc, 0x0ffffffd, 0x0ffffffe, 0x0fffffff, 0x10000000, 0xfffffffe };
    for (int k = 0; k < 6; k++) printf("  AssignPChannelBlock(%lx) %08lx\n", blocks[k], IDirectMusicPerformance8_AssignPChannelBlock(p, blocks[k], port, 1));
    info(p, 0xffffffd0, "of block ffffffd");
    int n = 0;
    for (int k = 0; k < 10; k++) {
        if (FAILED(IDirectMusic8_CreatePort(dm, &GUID_NULL, &pp, &more[k], NULL))) break;
        HRESULT hr = IDirectMusicPerformance8_AddPort(p, more[k]);
        printf("  AddPort(%d more) %08lx\n", k + 1, hr);
        n++;
    }
    IDirectMusicPerformance8_CloseDown(p);
    printf("after CloseDown:\n");
    info(p, 0, "after CloseDown");
    printf("  RemovePort %08lx\n", IDirectMusicPerformance8_RemovePort(p, port));
    printf("  AssignPChannel %08lx\n", IDirectMusicPerformance8_AssignPChannel(p, 0, port, 1, 0));
    IDirectMusicPerformance8_Release(p);
    for (int k = 0; k < n; k++) IDirectMusicPort_Release(more[k]);
    IDirectMusicPort_Release(port);
    IDirectMusic8_Release(dm);
}

static void ptrs(void)
{
    IDirectMusicPerformance8 *p = newperf();
    printf("before Init:\n");
    for (int k = 0; k < 2; k++) {
        printf("  GetTime(bad, NULL) %08lx\n", IDirectMusicPerformance8_GetTime(p, BAD, NULL));
        printf("  GetTime(NULL, bad) %08lx\n", IDirectMusicPerformance8_GetTime(p, NULL, BAD));
        printf("  GetGraph(bad) %08lx\n", IDirectMusicPerformance8_GetGraph(p, BAD));
        printf("  SetGraph(bad) %08lx\n", IDirectMusicPerformance8_SetGraph(p, BAD));
        printf("  GetPrepareTime(bad) %08lx\n", IDirectMusicPerformance8_GetPrepareTime(p, BAD));
        printf("  GetBumperLength(bad) %08lx\n", IDirectMusicPerformance8_GetBumperLength(p, BAD));
        DMUS_PMSG *m = NULL;
        if (k && SUCCEEDED(IDirectMusicPerformance8_AllocPMsg(p, sizeof(DMUS_PMSG), &m))) {
            /* (ClonePMsg with a bad pointer either way crashes in dmime: not tried) */
            IDirectMusicPerformance8_FreePMsg(p, m);
        }
        if (!k) {
            printf("  InitAudio %08lx\n", IDirectMusicPerformance8_InitAudio(p, NULL, NULL, NULL, DMUS_APATH_DYNAMIC_STEREO, 1, DMUS_AUDIOF_ALL, NULL));
            printf("after Init:\n");
        }
    }
    done(p);
}

static void sendpmsg(void)
{
    IDirectMusicPerformance8 *p = newperf();
    printf("InitAudio %08lx\n", IDirectMusicPerformance8_InitAudio(p, NULL, NULL, NULL, DMUS_APATH_DYNAMIC_STEREO, 16, DMUS_AUDIOF_ALL, NULL));
    REFERENCE_TIME now = 0;
    IDirectMusicPerformance8_GetTime(p, &now, NULL);
    static const struct { DWORD type, size; const char *what; } c[] = {
        { DMUS_PMSGT_NOTE, sizeof(DMUS_PMSG), "note, header only" },
        { DMUS_PMSGT_NOTE, sizeof(DMUS_NOTE_PMSG), "note" },
        { DMUS_PMSGT_MIDI, sizeof(DMUS_PMSG), "MIDI, header only" },
        { DMUS_PMSGT_CURVE, sizeof(DMUS_PMSG), "curve, header only" },
        { DMUS_PMSGT_TEMPO, sizeof(DMUS_PMSG), "tempo, header only" },
        { DMUS_PMSGT_PATCH, sizeof(DMUS_PMSG), "patch, header only" },
        { DMUS_PMSGT_TRANSPOSE, sizeof(DMUS_PMSG), "transpose, header only" },
        { DMUS_PMSGT_TIMESIG, sizeof(DMUS_PMSG), "time signature, header only" },
        { DMUS_PMSGT_NOTIFICATION, sizeof(DMUS_PMSG), "notification, header only" },
        { DMUS_PMSGT_CHANNEL_PRIORITY, sizeof(DMUS_PMSG), "channel priority, header only" },
        { DMUS_PMSGT_WAVE, sizeof(DMUS_WAVE_PMSG), "wave" },
        { DMUS_PMSGT_WAVE, sizeof(DMUS_PMSG), "wave, header only" },
        { DMUS_PMSGT_SYSEX, sizeof(DMUS_PMSG), "sysex, header only" },
    };
    for (int k = 0; k < (int)(sizeof(c) / sizeof(c[0])); k++) {
        DMUS_PMSG *m = NULL;
        HRESULT hr = IDirectMusicPerformance8_AllocPMsg(p, c[k].size, &m);
        if (FAILED(hr)) { printf("%s: AllocPMsg %08lx\n", c[k].what, hr); continue; }
        m->dwType = c[k].type; m->dwFlags = DMUS_PMSGF_REFTIME; m->rtTime = now + 2000000; m->dwPChannel = 0;
        hr = IDirectMusicPerformance8_SendPMsg(p, m);
        printf("%s: SendPMsg %08lx\n", c[k].what, hr);
        if (FAILED(hr)) IDirectMusicPerformance8_FreePMsg(p, m);
    }
    Sleep(600);
    done(p);
}

static void otherpath(void)
{
    IDirectMusicPerformance8 *p = newperf(), *q = newperf();
    IDirectMusicAudioPath *a = NULL, *b = NULL;
    IDirectMusicSegment8 *s = NULL;
    printf("InitAudio %08lx\n", IDirectMusicPerformance8_InitAudio(p, NULL, NULL, NULL, DMUS_APATH_DYNAMIC_STEREO, 16, DMUS_AUDIOF_ALL, NULL));
    printf("InitAudio(second) %08lx\n", IDirectMusicPerformance8_InitAudio(q, NULL, NULL, NULL, DMUS_APATH_DYNAMIC_STEREO, 16, DMUS_AUDIOF_ALL, NULL));
    printf("CreateStandardAudioPath %08lx\n", IDirectMusicPerformance8_CreateStandardAudioPath(p, DMUS_APATH_DYNAMIC_STEREO, 16, TRUE, &a));
    printf("CreateStandardAudioPath(second) %08lx\n", IDirectMusicPerformance8_CreateStandardAudioPath(q, DMUS_APATH_DYNAMIC_STEREO, 16, TRUE, &b));
    CoCreateInstance(&CLSID_DirectMusicSegment, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectMusicSegment8, (void **)&s);
    IDirectMusicSegment8_SetLength(s, 768);
    printf("PlaySegmentEx(its own path) %08lx\n", IDirectMusicPerformance8_PlaySegmentEx(p, (IUnknown *)s, NULL, NULL, DMUS_SEGF_SECONDARY, 0, NULL, NULL, (IUnknown *)a));
    printf("PlaySegmentEx(the other's path) %08lx\n", IDirectMusicPerformance8_PlaySegmentEx(p, (IUnknown *)s, NULL, NULL, DMUS_SEGF_SECONDARY, 0, NULL, NULL, (IUnknown *)b));
    printf("StopEx(the other's path) %08lx\n", IDirectMusicPerformance8_StopEx(p, (IUnknown *)b, 0, 0));
    Sleep(300);
    IDirectMusicSegment8_Release(s);
    if (a) IDirectMusicAudioPath_Release(a);
    if (b) IDirectMusicAudioPath_Release(b);
    done(p); done(q);
}

static void retired(void)
{
    IDirectMusicPerformance8 *p = newperf();
    IDirectMusicSegment8 *s = NULL;
    IDirectMusicSegmentState *st = NULL;
    printf("InitAudio %08lx\n", IDirectMusicPerformance8_InitAudio(p, NULL, NULL, NULL, DMUS_APATH_DYNAMIC_STEREO, 16, DMUS_AUDIOF_ALL, NULL));
    CoCreateInstance(&CLSID_DirectMusicSegment, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectMusicSegment8, (void **)&s);
    IDirectMusicSegment8_SetLength(s, 192);
    for (int k = 0; k < 2; k++) {
        if (k) {
            printf("PlaySegmentEx %08lx\n", IDirectMusicPerformance8_PlaySegmentEx(p, (IUnknown *)s, NULL, NULL, 0, 0, &st, NULL, NULL));
            Sleep(3000);        /* (well past its end: let go of) */
            printf("IsPlaying %08lx\n", IDirectMusicPerformance8_IsPlaying(p, NULL, st));
        } else {
            printf("PlaySegmentEx %08lx\n", IDirectMusicPerformance8_PlaySegmentEx(p, (IUnknown *)s, NULL, NULL, 0, 0, &st, NULL, NULL));
            printf("while playing:\n");
        }
        if (!st) continue;
        IDirectMusicGraph *g = NULL;
        printf("  QueryInterface(graph) %08lx\n", IDirectMusicSegmentState_QueryInterface(st, &IID_IDirectMusicGraph, (void **)&g));
        if (g) {
            DMUS_PMSG *m = NULL;
            IDirectMusicPerformance8_AllocPMsg(p, sizeof(DMUS_PMSG), &m);
            if (m) {
                printf("  StampPMsg %08lx\n", IDirectMusicGraph_StampPMsg(g, m));
                IDirectMusicPerformance8_FreePMsg(p, m);
            }
            IDirectMusicGraph_Release(g);
        }
        IDirectMusicSegmentState8 *s8 = NULL;
        IDirectMusicSegmentState_QueryInterface(st, &IID_IDirectMusicSegmentState8, (void **)&s8);
        static const struct { DWORD stage; const GUID *iid; const char *what; } c[] = {
            { DMUS_PATH_SEGMENT, &IID_IDirectMusicSegment, "segment" },
            { DMUS_PATH_PERFORMANCE, &IID_IDirectMusicPerformance, "performance" },
            { DMUS_PATH_PERFORMANCE_GRAPH, &IID_IDirectMusicGraph, "performance graph" },
            { DMUS_PATH_SEGMENT_GRAPH, &IID_IDirectMusicGraph, "segment graph" },
            { DMUS_PATH_AUDIOPATH, &IID_IDirectMusicAudioPath, "audiopath" },
        };
        for (int j = 0; s8 && j < 5; j++) {
            IUnknown *o = NULL;
            HRESULT hr = IDirectMusicSegmentState8_GetObjectInPath(s8, 0, c[j].stage, 0, &GUID_All_Objects, 0, c[j].iid, (void **)&o);
            printf("  GetObjectInPath(%s) %08lx\n", c[j].what, hr);
            if (o) IUnknown_Release(o);
        }
        if (s8) IDirectMusicSegmentState8_Release(s8);
        if (!k) { IDirectMusicPerformance8_Stop(p, NULL, NULL, 0, 0); Sleep(300); IDirectMusicSegmentState_Release(st); st = NULL; }
    }
    if (st) IDirectMusicSegmentState_Release(st);
    IDirectMusicSegment8_Release(s);
    done(p);
}

int main(int argc, char **argv)
{
    void *volatile keep = (void *)LoadLibraryA("dsound.dll"); (void)keep;
    setvbuf(stdout, NULL, _IONBF, 0);
    CoInitialize(NULL);
    if (argc < 2) { printf("edgetest init|ports|ptrs|sendpmsg|otherpath|retired\n"); return 1; }
    if (!strcmp(argv[1], "init")) init();
    else if (!strcmp(argv[1], "ports")) ports();
    else if (!strcmp(argv[1], "ptrs")) ptrs();
    else if (!strcmp(argv[1], "sendpmsg")) sendpmsg();
    else if (!strcmp(argv[1], "otherpath")) otherpath();
    else if (!strcmp(argv[1], "retired")) retired();
    printf("done\n");
    return 0;
}
