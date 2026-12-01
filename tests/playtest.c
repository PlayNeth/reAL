/* playtest <mode>: PlaySegmentEx, Stop and the segment state against dmime, for tests/comcmp.sh:
 *   before     the performance's methods before Init: what they answer, and what is kept for after it
 *   past       a start time in the past; an audiopath that isn't active
 *   reps       the state's GetRepeats against the segment's, before and after SetRepeats
 *   queue      a primary segment queued once the one before is all prepared
 *   stopdef    Stop with DMUS_SEGF_DEFAULT on a segment with a default resolution of a measure
 *   pathstop   StopEx on an audiopath with a state playing on it, and on an idle one
 *   pathfrom   PlaySegmentEx with an audiopath as pFrom
 *   stopmsg    a DMUS_PMSGT_STOP the application sends, for the segment and for a state; one with KILL_ME
 *   params     InitAudio's DMUS_AUDIOPARAMS: what it writes back and answers
 *   usepath    a segment with its own audiopath configuration (cases.py segpath, in the folder given after it):
 *              GetAudioPathConfig, a clone's, and DMUS_SEGF_USE_AUDIOPATH; a segment whose configuration fails */
#define COBJMACROS
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <dsound.h>
#include <dmusici.h>

static IDirectMusicPerformance8 *perf;
static REFERENCE_TIME first;
static int notime;          /* (for what happens when the test asks, not at a time the music sets) */
/* the segment notifications of the next `wait` ms, timed from the first start seen, to the nearest 100 ms */
static void watch(DWORD wait, long upto)
{
    for (DWORD tick = GetTickCount(); GetTickCount() - tick < wait;) {
        Sleep(10);
        DMUS_NOTIFICATION_PMSG *m = NULL;
        while (IDirectMusicPerformance8_GetNotificationPMsg(perf, &m) == S_OK && m) {
            static const char *nm[] = { "start", "end", "almost end", "loop", "abort" };
            if (m->dwNotificationOption == DMUS_NOTIFICATION_SEGSTART && !first) first = m->rtTime;
            long ms = (long)((m->rtTime - first) / 10000);
            if (m->dwNotificationOption != DMUS_NOTIFICATION_SEGALMOSTEND && ms < upto) {
                if (notime) printf("%s\n", m->dwNotificationOption < 5 ? nm[m->dwNotificationOption] : "?");
                else printf("%s at %ld00 ms\n", m->dwNotificationOption < 5 ? nm[m->dwNotificationOption] : "?", (ms + 50) / 100);
            }
            IDirectMusicPerformance8_FreePMsg(perf, (DMUS_PMSG *)m); m = NULL;
        }
    }
}
static IDirectMusicSegment8 *empty_segment(MUSIC_TIME len)
{
    IDirectMusicSegment8 *s = NULL;
    CoCreateInstance(&CLSID_DirectMusicSegment, NULL, CLSCTX_INPROC, &IID_IDirectMusicSegment8, (void **)&s);
    IDirectMusicSegment8_SetLength(s, len);
    return s;
}
static void before(void)
{
    REFERENCE_TIME rt = 1; MUSIC_TIME mt = 1; DWORD d = 1, g = 1, c = 1;
    IDirectMusicPort *port = (IDirectMusicPort *)0x1;
    IDirectMusicSegment8 *seg = empty_segment(768);
    HANDLE ev = CreateEventA(NULL, FALSE, FALSE, NULL);
    printf("GetTime %08lx\n", IDirectMusicPerformance8_GetTime(perf, &rt, &mt));
    printf("GetLatencyTime %08lx\n", IDirectMusicPerformance8_GetLatencyTime(perf, &rt));
    printf("GetQueueTime %08lx\n", IDirectMusicPerformance8_GetQueueTime(perf, &rt));
    printf("MusicToReferenceTime %08lx\n", IDirectMusicPerformance8_MusicToReferenceTime(perf, 0, &rt));
    printf("ReferenceToMusicTime %08lx\n", IDirectMusicPerformance8_ReferenceToMusicTime(perf, 0, &mt));
    printf("PlaySegmentEx %08lx\n", IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg, NULL, NULL, 0, 0, NULL, NULL, NULL));
    printf("PlaySegment %08lx\n", IDirectMusicPerformance8_PlaySegment(perf, (IDirectMusicSegment *)seg, 0, 0, NULL));
    printf("Stop %08lx\n", IDirectMusicPerformance8_Stop(perf, NULL, NULL, 0, 0));
    printf("Invalidate %08lx\n", IDirectMusicPerformance8_Invalidate(perf, 0, 0));
    printf("IsPlaying %08lx\n", IDirectMusicPerformance8_IsPlaying(perf, (IDirectMusicSegment *)seg, NULL));
    printf("IsPlaying(NULL, NULL) %08lx\n", IDirectMusicPerformance8_IsPlaying(perf, NULL, NULL));
    printf("PChannelInfo %08lx\n", IDirectMusicPerformance8_PChannelInfo(perf, 0, &port, &g, &c));
    printf("GetBumperLength %08lx\n", IDirectMusicPerformance8_GetBumperLength(perf, &d));
    printf("GetPrepareTime %08lx\n", IDirectMusicPerformance8_GetPrepareTime(perf, &d));
    printf("GetResolvedTime %08lx\n", IDirectMusicPerformance8_GetResolvedTime(perf, 0, &rt, 0));
    printf("SetNotificationHandle %08lx\n", IDirectMusicPerformance8_SetNotificationHandle(perf, ev, 0));
    printf("AddNotificationType %08lx\n", IDirectMusicPerformance8_AddNotificationType(perf, &GUID_NOTIFICATION_SEGMENT));
    printf("AddNotificationType again %08lx\n", IDirectMusicPerformance8_AddNotificationType(perf, &GUID_NOTIFICATION_SEGMENT));
    printf("RemoveNotificationType(performance) %08lx\n", IDirectMusicPerformance8_RemoveNotificationType(perf, &GUID_NOTIFICATION_PERFORMANCE));
    printf("InitAudio %08lx\n", IDirectMusicPerformance8_InitAudio(perf, NULL, NULL, NULL, DMUS_APATH_DYNAMIC_STEREO, 1, DMUS_AUDIOF_ALL, NULL));
    /* the handle and the type from before Init: is the event set and the notification there? */
    REFERENCE_TIME t0 = 0; IDirectMusicPerformance8_GetTime(perf, &t0, NULL);
    printf("play %08lx\n", IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg, NULL, NULL, DMUS_SEGF_REFTIME, t0 + 3000000, NULL, NULL, NULL));
    printf("event %s\n", WaitForSingleObject(ev, 1500) == WAIT_OBJECT_0 ? "set" : "not set");
    DMUS_NOTIFICATION_PMSG *m = NULL;
    HRESULT hr = IDirectMusicPerformance8_GetNotificationPMsg(perf, &m);
    printf("GetNotificationPMsg %08lx option %ld\n", hr, m ? (long)m->dwNotificationOption : -1);
    if (m) IDirectMusicPerformance8_FreePMsg(perf, (DMUS_PMSG *)m);
    IDirectMusicSegment8_Release(seg);
}
int main(int argc, char **argv)
{
    void *volatile keep = (void *)DirectSoundCreate; (void)keep;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 2) { printf("playtest before|past|reps|queue|stopdef|pathstop|pathfrom\n"); return 1; }
    const char *mode = argv[1];
    CoInitialize(NULL);
    CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, &IID_IDirectMusicPerformance8, (void **)&perf);
    if (!strcmp(mode, "before")) { before(); IDirectMusicPerformance8_CloseDown(perf); printf("done\n"); return 0; }
    if (!strcmp(mode, "params")) {
        static const struct { DWORD valid, feats, voices, rate; BOOL now; } cs[] = {
            { 0, 0, 0, 0, TRUE }, { DMUS_AUDIOPARAMS_SAMPLERATE, 0, 0, 44100, TRUE }, { DMUS_AUDIOPARAMS_SAMPLERATE, 0, 0, 8000, TRUE },
            { DMUS_AUDIOPARAMS_SAMPLERATE, 0, 0, 200000, TRUE }, { DMUS_AUDIOPARAMS_SAMPLERATE, 0, 0, 0, TRUE },
            { DMUS_AUDIOPARAMS_VOICES, 0, 32, 0, TRUE }, { DMUS_AUDIOPARAMS_FEATURES, DMUS_AUDIOF_3D, 0, 0, TRUE },
            { DMUS_AUDIOPARAMS_SAMPLERATE | DMUS_AUDIOPARAMS_VOICES, 0, 100, 8000, FALSE }, { 0xf, 0x3f, 64, 22050, TRUE },
        };
        for (int k = 0; k < (int)(sizeof(cs) / sizeof(*cs)); k++) {
            IDirectMusicPerformance8 *q = NULL;
            CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, &IID_IDirectMusicPerformance8, (void **)&q);
            DMUS_AUDIOPARAMS ap;
            memset(&ap, 0, sizeof(ap));
            ap.dwSize = sizeof(ap); ap.fInitNow = cs[k].now; ap.dwValidData = cs[k].valid; ap.dwFeatures = cs[k].feats;
            ap.dwVoices = cs[k].voices; ap.dwSampleRate = cs[k].rate;
            if (cs[k].valid & DMUS_AUDIOPARAMS_DEFAULTSYNTH) ap.clsidDefaultSynth = CLSID_DirectMusicSynth;
            HRESULT h = IDirectMusicPerformance8_InitAudio(q, NULL, NULL, NULL, DMUS_APATH_DYNAMIC_STEREO, 16, DMUS_AUDIOF_ALL, &ap);
            printf("case %d: %08lx valid %lx features %lx voices %lu rate %lu synth %08lx\n", k, h, ap.dwValidData, ap.dwFeatures,
                   ap.dwVoices, ap.dwSampleRate, ap.clsidDefaultSynth.Data1);
            IDirectMusicPerformance8_CloseDown(q);
            IDirectMusicPerformance8_Release(q);
        }
        printf("done\n");
        return 0;
    }
    HRESULT hr = IDirectMusicPerformance8_InitAudio(perf, NULL, NULL, NULL, DMUS_APATH_DYNAMIC_STEREO, 1, DMUS_AUDIOF_ALL, NULL);
    printf("InitAudio %08lx\n", hr);
    IDirectMusicPerformance8_AddNotificationType(perf, &GUID_NOTIFICATION_SEGMENT);
    IDirectMusicAudioPath *path = NULL, *idle = NULL;
    IDirectMusicPerformance8_CreateStandardAudioPath(perf, DMUS_APATH_DYNAMIC_MONO, 1, TRUE, &path);
    IDirectMusicPerformance8_CreateStandardAudioPath(perf, DMUS_APATH_DYNAMIC_MONO, 1, TRUE, &idle);
    /* bells1.sgt (comcmp.sh puts it beside the test), twice: music that plays for as long as its length says */
    IDirectMusicLoader8 *loader = NULL;
    IDirectMusicSegment8 *seg = NULL, *seg2 = NULL;
    WCHAR wdir[MAX_PATH]; GetCurrentDirectoryW(MAX_PATH, wdir);
    CoCreateInstance(&CLSID_DirectMusicLoader, NULL, CLSCTX_INPROC, &IID_IDirectMusicLoader8, (void **)&loader);
    IDirectMusicLoader8_SetSearchDirectory(loader, &GUID_DirectMusicAllTypes, wdir, FALSE);
    hr = IDirectMusicLoader8_LoadObjectFromFile(loader, &CLSID_DirectMusicSegment, &IID_IDirectMusicSegment8, L"bells1.sgt", (void **)&seg);
    printf("load %08lx\n", hr);
    if (FAILED(hr)) return 1;
    IDirectMusicSegment8_Clone(seg, 0, 0, (IDirectMusicSegment **)&seg2);
    IDirectMusicSegment8_Download(seg, (IUnknown *)perf);
    IDirectMusicSegment8_SetRepeats(seg, 0); IDirectMusicSegment8_SetRepeats(seg2, 0);
    IDirectMusicSegment8_SetLoopPoints(seg, 0, 0); IDirectMusicSegment8_SetLoopPoints(seg2, 0, 0);
    IDirectMusicSegmentState *st = NULL, *st2 = NULL;
    MUSIC_TIME len = 0; IDirectMusicSegment8_GetLength(seg, &len);
    printf("length %ld\n", (long)len);
    REFERENCE_TIME t0 = 0; IDirectMusicPerformance8_GetTime(perf, &t0, NULL);
    if (!strcmp(mode, "past")) {
        printf("2 s ago, reference time %08lx\n", IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg, NULL, NULL, DMUS_SEGF_REFTIME, t0 - 20000000, NULL, NULL, NULL));
        MUSIC_TIME now = 0; IDirectMusicPerformance8_GetTime(perf, NULL, &now);
        printf("tick 1 %08lx\n", IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg, NULL, NULL, 0, now > 4000 ? now - 4000 : 1, NULL, NULL, NULL));
        printf("2 s ago, aligned %08lx\n", IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg, NULL, NULL, DMUS_SEGF_REFTIME | DMUS_SEGF_ALIGN | DMUS_SEGF_BEAT, t0 - 20000000, NULL, NULL, NULL));
        printf("Activate(FALSE) %08lx\n", IDirectMusicAudioPath_Activate(idle, FALSE));
        printf("on an inactive path %08lx\n", IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg2, NULL, NULL, DMUS_SEGF_SECONDARY, 0, NULL, NULL, (IUnknown *)idle));
    } else if (!strcmp(mode, "reps")) {
        static const DWORD reps[] = { 0, 3, DMUS_SEG_REPEAT_INFINITE };
        for (int k = 0; k < 3; k++) {
            DWORD r = 99, r2 = 99;
            IDirectMusicSegment8_SetRepeats(seg, reps[k]);
            hr = IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg, NULL, NULL, DMUS_SEGF_SECONDARY, 0, &st, NULL, (IUnknown *)path);
            printf("play with %lx repeats %08lx\n", reps[k], hr);
            hr = IDirectMusicSegmentState_GetRepeats(st, &r);
            IDirectMusicSegment8_SetRepeats(seg, 1);
            IDirectMusicSegmentState_GetRepeats(st, &r2);
            printf("  state's %08lx %lx, after SetRepeats(1) %lx\n", hr, r, r2);
            IDirectMusicPerformance8_StopEx(perf, (IUnknown *)st, 0, 0);
            IDirectMusicSegmentState_Release(st); st = NULL;
        }
        IDirectMusicSegment8_SetLoopPoints(seg, 100, 200);
        IDirectMusicSegment8_SetRepeats(seg, DMUS_SEG_REPEAT_INFINITE);
        IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg, NULL, NULL, DMUS_SEGF_SECONDARY, 0, &st, NULL, (IUnknown *)path);
        DWORD r = 99; IDirectMusicSegmentState_GetRepeats(st, &r);
        printf("endless with a loop of 100 ticks: state's %lx\n", r);
    } else if (!strcmp(mode, "queue")) {
        /* the first plays two beats; the second is queued when the first is all prepared; a third at once */
        IDirectMusicSegment8_SetLength(seg, 768 * 2); IDirectMusicSegment8_SetLength(seg2, 768 * 2);
        hr = IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg, NULL, NULL, DMUS_SEGF_REFTIME, t0 + 5000000, &st, NULL, NULL);
        printf("play %08lx\n", hr);
        {   /* (until its "almost end", which comes once it is prepared to its end) */
            int almost = 0;
            for (DWORD tick = GetTickCount(); !almost && GetTickCount() - tick < 4000;) {
                DMUS_NOTIFICATION_PMSG *m = NULL;
                Sleep(5);
                while (IDirectMusicPerformance8_GetNotificationPMsg(perf, &m) == S_OK && m) {
                    if (m->dwNotificationOption == DMUS_NOTIFICATION_SEGSTART && !first) first = m->rtTime;
                    if (m->dwNotificationOption == DMUS_NOTIFICATION_SEGALMOSTEND) almost = 1;
                    IDirectMusicPerformance8_FreePMsg(perf, (DMUS_PMSG *)m); m = NULL;
                }
            }
            printf("almost at its end: %d\n", almost);
        }
        hr = IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg2, NULL, NULL, DMUS_SEGF_QUEUE, 0, &st2, NULL, NULL);
        printf("queue the second %08lx\n", hr);
        hr = IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg, NULL, NULL, DMUS_SEGF_QUEUE, 0, NULL, NULL, NULL);
        printf("queue a third %08lx\n", hr);
        watch(3500, 5000);
    } else if (!strcmp(mode, "stopdef")) {
        IDirectMusicSegment8_SetDefaultResolution(seg, DMUS_SEGF_MEASURE);
        hr = IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg, NULL, NULL, DMUS_SEGF_REFTIME, t0 + 5000000, &st, NULL, NULL);
        printf("play %08lx\n", hr);
        watch(900, 9000);
        printf("Stop(segment, default) %08lx\n", IDirectMusicPerformance8_Stop(perf, (IDirectMusicSegment *)seg, NULL, 0, DMUS_SEGF_DEFAULT));
        watch(2500, 9000);
        hr = IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg, NULL, NULL, DMUS_SEGF_REFTIME, 0, &st2, NULL, NULL);
        first = 0;
        watch(900, 9000);
        printf("Stop(state, default) %08lx\n", IDirectMusicPerformance8_Stop(perf, NULL, st2, 0, DMUS_SEGF_DEFAULT));
        watch(2500, 9000);
    } else if (!strcmp(mode, "stopmsg")) {
        for (int k = 0; k < 2; k++) {
            first = 0;
            hr = IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg, NULL, NULL, DMUS_SEGF_REFTIME, 0, &st, NULL, NULL);
            printf("play %08lx\n", hr);
            watch(400, 9000);
            MUSIC_TIME now = 0; IDirectMusicSegmentState_GetStartTime(st, &now);     /* (a second after its start) */
            DMUS_PMSG *m = NULL;
            IDirectMusicPerformance8_AllocPMsg(perf, sizeof(DMUS_PMSG), &m);
            m->dwType = DMUS_PMSGT_STOP; m->dwFlags = DMUS_PMSGF_MUSICTIME; m->mtTime = now + 768 * 2;
            m->punkUser = k ? (IUnknown *)st : (IUnknown *)seg;
            IUnknown_AddRef(m->punkUser);
            printf("stop for the %s %08lx\n", k ? "state" : "segment", IDirectMusicPerformance8_SendPMsg(perf, m));
            watch(2500, 9000);
            printf("playing %08lx\n", IDirectMusicPerformance8_IsPlaying(perf, NULL, st));
            IDirectMusicPerformance8_Stop(perf, NULL, NULL, 0, 0);
            IDirectMusicSegmentState_Release(st); st = NULL;
            watch(300, -1000000);   /* (what the Stop sends, not printed) */
        }
        DMUS_PMSG *m = NULL;
        IDirectMusicPerformance8_AllocPMsg(perf, sizeof(DMUS_PMSG), &m);
        m->dwType = DMUS_PMSGT_USER; m->dwPChannel = 0xfffffff0;    /* DMUS_PCHANNEL_KILL_ME */ m->dwFlags = DMUS_PMSGF_REFTIME;
        printf("kill me %08lx\n", IDirectMusicPerformance8_SendPMsg(perf, m));
    } else if (!strcmp(mode, "usepath")) {
        IDirectMusicSegment8 *sp = NULL, *bad = NULL, *cl = NULL;
        WCHAR d2[MAX_PATH];
        MultiByteToWideChar(CP_ACP, 0, argc > 2 ? argv[2] : ".", -1, d2, MAX_PATH);
        IDirectMusicLoader8_SetSearchDirectory(loader, &GUID_DirectMusicAllTypes, d2, FALSE);
        hr = IDirectMusicLoader8_LoadObjectFromFile(loader, &CLSID_DirectMusicSegment, &IID_IDirectMusicSegment8, L"segpath.sgt", (void **)&sp);
        printf("load segpath %08lx\n", hr);
        hr = IDirectMusicLoader8_LoadObjectFromFile(loader, &CLSID_DirectMusicSegment, &IID_IDirectMusicSegment8, L"segpathbad.sgt", (void **)&bad);
        printf("load segpathbad %08lx\n", hr);
        if (!sp) return 1;
        IUnknown *c = NULL;
        hr = IDirectMusicSegment8_GetAudioPathConfig(sp, &c);
        printf("GetAudioPathConfig %08lx %s\n", hr, c ? "object" : "null");
        if (c) {
            IDirectMusicObject *o = NULL;
            printf("  is an object %08lx\n", IUnknown_QueryInterface(c, &IID_IDirectMusicObject, (void **)&o));
            if (o) IDirectMusicObject_Release(o);
            IUnknown_Release(c); c = NULL;
        }
        IDirectMusicSegment8_Clone(sp, 0, 0, (IDirectMusicSegment **)&cl);
        hr = cl ? IDirectMusicSegment8_GetAudioPathConfig(cl, &c) : E_FAIL;
        printf("clone's %08lx %s\n", hr, c ? "object" : "null");
        if (c) IUnknown_Release(c);
        c = NULL;
        hr = IDirectMusicSegment8_GetAudioPathConfig(seg, &c);
        printf("bells1's %08lx\n", hr);
        hr = IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg, NULL, NULL, DMUS_SEGF_SECONDARY | DMUS_SEGF_USE_AUDIOPATH, 0, NULL, NULL, NULL);
        printf("bells1 with DMUS_SEGF_USE_AUDIOPATH %08lx\n", hr);
        hr = IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)sp, NULL, NULL, DMUS_SEGF_USE_AUDIOPATH | DMUS_SEGF_REFTIME, t0 + 5000000, &st, NULL, NULL);
        printf("segpath with DMUS_SEGF_USE_AUDIOPATH %08lx\n", hr);
        IDirectMusicSegmentState_Release(st); st = NULL;        /* (the state's path is the state's, kept while it plays) */
        notime = 1;
        watch(3500, 9000);      /* (its end comes 2.5 s in) */
        if (cl) IDirectMusicSegment8_Release(cl);
        IDirectMusicSegment8_Release(sp);
        if (bad) IDirectMusicSegment8_Release(bad);
    } else if (!strcmp(mode, "pathstop") || !strcmp(mode, "pathfrom")) {
        notime = 1;
        hr = IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg, NULL, NULL, DMUS_SEGF_SECONDARY | DMUS_SEGF_REFTIME, t0 + 5000000, &st, NULL, (IUnknown *)path);
        printf("play on the path %08lx\n", hr);
        watch(900, 9000);
        if (!strcmp(mode, "pathstop")) {
            printf("StopEx(idle path) %08lx\n", IDirectMusicPerformance8_StopEx(perf, (IUnknown *)idle, 0, 0));
            watch(300, 9000);
            printf("StopEx(path) %08lx\n", IDirectMusicPerformance8_StopEx(perf, (IUnknown *)path, 0, 0));
            watch(600, 9000);
            printf("StopEx(path) again %08lx\n", IDirectMusicPerformance8_StopEx(perf, (IUnknown *)path, 0, 0));
        } else {
            hr = IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg2, NULL, NULL, DMUS_SEGF_SECONDARY, 0, &st2, (IUnknown *)path, (IUnknown *)idle);
            printf("play another with the path as pFrom %08lx\n", hr);
            watch(600, 9000);
            printf("first still playing %08lx, second %08lx\n", IDirectMusicPerformance8_IsPlaying(perf, NULL, st), IDirectMusicPerformance8_IsPlaying(perf, NULL, st2));
        }
    }
    IDirectMusicPerformance8_Stop(perf, NULL, NULL, 0, 0);
    Sleep(200);
    IDirectMusicPerformance8_CloseDown(perf);
    printf("done\n");
    return 0;
}
