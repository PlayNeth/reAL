/* segtest: the segment object's setters, Clone, descriptor and Load on small files made here, printed for
 * tests/comcmp.sh to compare with Microsoft's dmime:
 *   segtest set       SetLength, SetStartPoint and SetLoopPoints against each other
 *   segtest clone     what a clone keeps of the descriptor
 *   segtest load      Load of forms with and without a header, an unknown form, a short stream, bad track headers,
 *                     an unknown track class; a graph set before a Load; GetAudioPathConfig
 *   segtest desc      ParseDescriptor of the same kinds of data
 *   segtest zombie <dir>  two segments referring to each other (cases.py zombie), let go of by the loader and
 *                     collected, then zombied as the loader does it: what each method answers (77313061) */
#define COBJMACROS
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dmusici.h>
#include <dmusicf.h>

static IDirectMusicSegment8 *newseg(void)
{
    IDirectMusicSegment8 *s = NULL;
    CoCreateInstance(&CLSID_DirectMusicSegment, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectMusicSegment8, (void **)&s);
    return s;
}
static void show(IDirectMusicSegment8 *s, const char *what)
{
    MUSIC_TIME len = -1, st = -1, a = -1, b = -1;
    DWORD rep = 99;
    IDirectMusicSegment8_GetLength(s, &len); IDirectMusicSegment8_GetStartPoint(s, &st);
    IDirectMusicSegment8_GetLoopPoints(s, &a, &b); IDirectMusicSegment8_GetRepeats(s, &rep);
    printf("  %s: length %ld start %ld loop %ld..%ld repeats %lu\n", what, len, st, a, b, rep);
}
static void set(void)
{
    IDirectMusicSegment8 *s = newseg();
    show(s, "new");
    static const MUSIC_TIME lens[] = { 0, -5, 100 };
    for (int k = 0; k < 3; k++) printf("SetLength(%ld) %08lx\n", lens[k], IDirectMusicSegment8_SetLength(s, lens[k]));
    static const MUSIC_TIME sp[] = { -1, 100, 99, 50 };
    for (int k = 0; k < 4; k++) printf("SetStartPoint(%ld) %08lx\n", sp[k], IDirectMusicSegment8_SetStartPoint(s, sp[k]));
    static const MUSIC_TIME l2[] = { 49, 50, 51, 100 };
    for (int k = 0; k < 4; k++) printf("SetLength(%ld) with start 50 %08lx\n", l2[k], IDirectMusicSegment8_SetLength(s, l2[k]));
    show(s, "now");
    static const MUSIC_TIME lp[][2] = { { 60, 80 }, { 30, 30 }, { 0, 0 }, { 80, 60 }, { -1, 50 }, { 10, 101 }, { 0, 100 }, { 100, 100 }, { 60, 80 } };
    for (int k = 0; k < 9; k++) printf("SetLoopPoints(%ld, %ld) %08lx\n", lp[k][0], lp[k][1], IDirectMusicSegment8_SetLoopPoints(s, lp[k][0], lp[k][1]));
    static const MUSIC_TIME l3[] = { 79, 80, 81 };
    for (int k = 0; k < 3; k++) printf("SetLength(%ld) with loop 60..80 %08lx\n", l3[k], IDirectMusicSegment8_SetLength(s, l3[k]));
    show(s, "end");
    printf("SetRepeats %08lx\n", IDirectMusicSegment8_SetRepeats(s, 3));
    printf("SetStartPoint(80) with loop 60..80 %08lx\n", IDirectMusicSegment8_SetStartPoint(s, 80));
    show(s, "end");
    IDirectMusicSegment8_Release(s);
}
static void pdesc(IUnknown *u, const char *what)
{
    IDirectMusicObject *o = NULL;
    DMUS_OBJECTDESC d;
    IUnknown_QueryInterface(u, &IID_IDirectMusicObject, (void **)&o);
    memset(&d, 0, sizeof(d)); d.dwSize = sizeof(d);
    HRESULT hr = IDirectMusicObject_GetDescriptor(o, &d);
    /* (only what the flags say is there: dmime's GetDescriptor copies the rest too, whatever its memory held) */
    printf("  %s: desc %08lx valid %lx name '%ls' category '%ls' file '%ls' version %lx.%lx guid %08lx\n", what, hr, d.dwValidData,
           d.dwValidData & DMUS_OBJ_NAME ? d.wszName : L"", d.dwValidData & DMUS_OBJ_CATEGORY ? d.wszCategory : L"",
           d.dwValidData & DMUS_OBJ_FILENAME ? d.wszFileName : L"", d.dwValidData & DMUS_OBJ_VERSION ? d.vVersion.dwVersionMS : 0,
           d.dwValidData & DMUS_OBJ_VERSION ? d.vVersion.dwVersionLS : 0, d.dwValidData & DMUS_OBJ_OBJECT ? d.guidObject.Data1 : 0);
    IDirectMusicObject_Release(o);
}
static void clone(void)
{
    IDirectMusicSegment8 *s = newseg(), *c = NULL;
    IDirectMusicObject *o = NULL;
    DMUS_OBJECTDESC d;
    pdesc((IUnknown *)s, "new");
    HRESULT hr = IDirectMusicSegment8_Clone(s, 0, 0, (IDirectMusicSegment **)&c);
    printf("clone of a new one %08lx\n", hr);
    if (c) { pdesc((IUnknown *)c, "clone"); IDirectMusicSegment8_Release(c); c = NULL; }
    IDirectMusicSegment8_QueryInterface(s, &IID_IDirectMusicObject, (void **)&o);
    memset(&d, 0, sizeof(d)); d.dwSize = sizeof(d);
    d.dwValidData = DMUS_OBJ_NAME | DMUS_OBJ_OBJECT | DMUS_OBJ_VERSION | DMUS_OBJ_CATEGORY | DMUS_OBJ_FILENAME;
    wcscpy(d.wszName, L"a name"); wcscpy(d.wszCategory, L"a category"); wcscpy(d.wszFileName, L"file.sgt");
    d.guidObject.Data1 = 0x12345678; d.vVersion.dwVersionMS = 3; d.vVersion.dwVersionLS = 4;
    printf("SetDescriptor %08lx\n", IDirectMusicObject_SetDescriptor(o, &d));
    IDirectMusicObject_Release(o);
    pdesc((IUnknown *)s, "set");
    IDirectMusicSegment8_SetLength(s, 1000); IDirectMusicSegment8_SetRepeats(s, 2); IDirectMusicSegment8_SetLoopPoints(s, 100, 600);
    IDirectMusicSegment8_SetStartPoint(s, 50); IDirectMusicSegment8_SetDefaultResolution(s, DMUS_SEGF_BEAT);
    hr = IDirectMusicSegment8_Clone(s, 0, 0, (IDirectMusicSegment **)&c);
    printf("clone %08lx\n", hr);
    if (c) { pdesc((IUnknown *)c, "clone"); show(c, "clone"); IDirectMusicSegment8_Release(c); c = NULL; }
    hr = IDirectMusicSegment8_Clone(s, 200, 400, (IDirectMusicSegment **)&c);
    printf("clone 200..400 %08lx\n", hr);
    if (c) { show(c, "clone"); IDirectMusicSegment8_Release(c); c = NULL; }
    IDirectMusicSegment8_Release(s);
}

/* ---------------------------------------------------------------- files made here */
typedef struct { BYTE b[4096]; DWORD n; } buf;
static void put(buf *f, const void *p, DWORD n) { memcpy(f->b + f->n, p, n); f->n += n; }
static DWORD open_ck(buf *f, const char *id, const char *type)
{
    DWORD z = 0;
    put(f, id, 4); put(f, &z, 4);
    if (type) put(f, type, 4);
    return f->n;
}
static void close_ck(buf *f, DWORD at)
{
    const DWORD type = !memcmp(f->b + at - 12, "RIFF", 4) || !memcmp(f->b + at - 12, "LIST", 4) ? 4 : 0;
    DWORD start = at - type, n = f->n - start;
    if (!type) start = at;
    n = f->n - start;
    memcpy(f->b + start - 4, &n, 4);
    if (n & 1) { BYTE z = 0; put(f, &z, 1); }
}
static void ck(buf *f, const char *id, const void *p, DWORD n) { DWORD a = open_ck(f, id, NULL); put(f, p, n); close_ck(f, a); }
static void segh(buf *f, DWORD len)
{
    DMUS_IO_SEGMENT_HEADER h;
    memset(&h, 0, sizeof(h));
    h.dwRepeats = 1; h.mtLength = (MUSIC_TIME)len; h.mtLoopEnd = 0;
    ck(f, "segh", &h, sizeof(h));
}
static void track(buf *f, const GUID *cls, DWORD ckid, DWORD type, const char *dataid)
{
    DMUS_IO_TRACK_HEADER h;
    memset(&h, 0, sizeof(h));
    h.guidClassID = *cls; h.dwGroup = 1; h.ckid = ckid; h.fccType = type;
    DWORD t = open_ck(f, "RIFF", "DMTK");
    ck(f, "trkh", &h, sizeof(h));
    if (dataid) { DWORD z[2] = { 8, 0 }; ck(f, dataid, z, 8); }
    close_ck(f, t);
}
static IStream *stream_of(const buf *f)
{
    IStream *st = NULL;
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, f->n ? f->n : 1);
    memcpy(GlobalLock(g), f->b, f->n); GlobalUnlock(g);
    CreateStreamOnHGlobal(g, TRUE, &st);
    ULARGE_INTEGER sz; sz.QuadPart = f->n;
    IStream_SetSize(st, sz);
    return st;
}
static const GUID UNKNOWN_CLASS = { 0x8f6d1a10, 0x1600, 0x4000, { 0x80, 0, 0, 0, 0, 0, 0, 0x77 } };
/* the kinds of data: what = 0 header only, 1 no header, 2 an unknown form, 3 three bytes, 4 a track header with
 * neither chunk id nor type, 5 a track of an unknown class, 6 a tempo track and a name, category and version,
 * 7 nothing, 8 a track list with a short header, 9 a lyrics track with no data, 10 twelve bytes that are no form,
 * 11 a MIDI file (one bar of 4/4 at 96 ticks a beat, a note in it), 12 a WAV file with a guid, version and name */
static void make(buf *f, int what)
{
    f->n = 0;
    if (what == 3) { put(f, "RIF", 3); return; }
    if (what == 7) return;
    if (what == 10) { put(f, "abcdefghijkl", 12); return; }
    if (what == 11) {
        static const BYTE mid[] = { 'M','T','h','d', 0,0,0,6, 0,0, 0,1, 0,96, 'M','T','r','k', 0,0,0,13,
                                    0x00, 0x90, 60, 100, 0x60, 0x80, 60, 0, 0x81, 0x40, 0xff, 0x2f, 0 };
        put(f, mid, sizeof(mid));
        return;
    }
    if (what == 12) {
        static const GUID g = { 0x12345678, 9, 10, { 11, 12, 13, 14, 15, 16, 17, 18 } };
        WAVEFORMATEX wf = { WAVE_FORMAT_PCM, 1, 22050, 22050, 1, 8, 0 };
        DWORD v[2] = { 0x00050006, 0x00070008 };
        BYTE pcm[200];
        memset(pcm, 0x80, sizeof(pcm));
        DWORD r = open_ck(f, "RIFF", "WAVE");
        ck(f, "fmt ", &wf, 16);
        ck(f, "guid", &g, 16);
        ck(f, "vers", v, 8);
        DWORD l = open_ck(f, "LIST", "INFO");
        ck(f, "INAM", "wavname", 8);
        close_ck(f, l);
        ck(f, "data", pcm, sizeof(pcm));
        close_ck(f, r);
        return;
    }
    DWORD r = open_ck(f, "RIFF", what == 2 ? "XXXX" : "DMSG");
    if (what != 1) segh(f, 768 * 4);
    if (what == 6) {
        DWORD v[2] = { 0x00010002, 0x00030004 };
        static const GUID g = { 0xabcdef01, 2, 3, { 4, 5, 6, 7, 8, 9, 10, 11 } };
        ck(f, "guid", &g, 16);
        ck(f, "vers", v, 8);
        ck(f, "catg", L"cat", 8);
        DWORD u = open_ck(f, "LIST", "UNFO");
        ck(f, "UNAM", L"named", 12);
        close_ck(f, u);
    }
    if (what >= 4 && what != 7) {
        DWORD l = open_ck(f, "LIST", "trkl");
        if (what == 4) track(f, &CLSID_DirectMusicTempoTrack, 0, 0, "tetr");
        if (what == 5) track(f, &UNKNOWN_CLASS, mmioFOURCC('z', 'z', 'z', 'z'), 0, "zzzz");
        if (what == 5 || what == 6) track(f, &CLSID_DirectMusicTempoTrack, mmioFOURCC('t', 'e', 't', 'r'), 0, "tetr");
        if (what == 8) {
            DWORD t = open_ck(f, "RIFF", "DMTK");
            ck(f, "trkh", &CLSID_DirectMusicTempoTrack, 16);
            close_ck(f, t);
        }
        if (what == 9) track(f, &CLSID_DirectMusicLyricsTrack, 0, mmioFOURCC('l', 'y', 'r', 't'), NULL);
        close_ck(f, l);
    }
    close_ck(f, r);
}
static const char *const kinds[] = { "header only", "no header", "unknown form", "three bytes", "track header without ids",
                                     "unknown track class", "tempo track and descriptor", "empty", "short track header",
                                     "lyrics track without data", "no form", "a MIDI file", "a WAV file" };
static void load(void)
{
    buf f;
    IUnknown *u;
    for (int what = 0; what < 13; what++) {
        IDirectMusicSegment8 *s = newseg();
        IPersistStream *ps = NULL;
        IDirectMusicSegment8_QueryInterface(s, &IID_IPersistStream, (void **)&ps);
        make(&f, what);
        IStream *st = stream_of(&f);
        HRESULT hr = IPersistStream_Load(ps, st);
        printf("load %s: %08lx\n", kinds[what], hr);
        show(s, "after");
        pdesc((IUnknown *)s, "after");
        for (DWORD k = 0; k < 3; k++) {
            IDirectMusicTrack *t = NULL;
            hr = IDirectMusicSegment8_GetTrack(s, &GUID_NULL, 0xffffffff, k, &t);
            printf("  track %lu %08lx\n", k, hr);
            if (t) IDirectMusicTrack_Release(t);
        }
        u = (IUnknown *)0x1;
        hr = IDirectMusicSegment8_GetAudioPathConfig(s, &u);
        printf("  GetAudioPathConfig %08lx %s\n", hr, !u ? "null" : u == (IUnknown *)0x1 ? "untouched" : "object");
        IStream_Release(st);
        IPersistStream_Release(ps);
        IDirectMusicSegment8_Release(s);
    }
    /* a graph set and a length, then a Load: what is left of them, after a good file and after a bad one */
    for (int what = 0; what < 12; what += what == 3 ? 8 : 3) {
        IDirectMusicSegment8 *s = newseg();
        IDirectMusicGraph *g = NULL, *got = NULL;
        IPersistStream *ps = NULL;
        CoCreateInstance(&CLSID_DirectMusicGraph, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectMusicGraph, (void **)&g);
        printf("SetGraph %08lx\n", IDirectMusicSegment8_SetGraph(s, g));
        IDirectMusicSegment8_SetLength(s, 5000); IDirectMusicSegment8_SetRepeats(s, 7);
        make(&f, 6);
        IStream *st = stream_of(&f);
        IDirectMusicSegment8_QueryInterface(s, &IID_IPersistStream, (void **)&ps);
        printf("load a good file %08lx\n", IPersistStream_Load(ps, st));
        IStream_Release(st);
        HRESULT hr = IDirectMusicSegment8_GetGraph(s, &got);
        printf("  GetGraph %08lx %s\n", hr, got ? "object" : "null");
        if (got) { IDirectMusicGraph_Release(got); got = NULL; }
        printf("SetGraph %08lx\n", IDirectMusicSegment8_SetGraph(s, g));
        make(&f, what);
        st = stream_of(&f);
        printf("then load %s %08lx\n", kinds[what], IPersistStream_Load(ps, st));
        IStream_Release(st);
        hr = IDirectMusicSegment8_GetGraph(s, &got);
        printf("  GetGraph %08lx %s\n", hr, got ? "object" : "null");
        if (got) IDirectMusicGraph_Release(got);
        show(s, "after");
        pdesc((IUnknown *)s, "after");
        IDirectMusicTrack *t = NULL;
        hr = IDirectMusicSegment8_GetTrack(s, &GUID_NULL, 0xffffffff, 0, &t);
        printf("  track 0 %08lx\n", hr);
        if (t) IDirectMusicTrack_Release(t);
        IPersistStream_Release(ps);
        IDirectMusicGraph_Release(g);
        IDirectMusicSegment8_Release(s);
    }
    IDirectMusicSegment8 *s = newseg();
    printf("GetAudioPathConfig(NULL) %08lx\n", IDirectMusicSegment8_GetAudioPathConfig(s, NULL));
    IDirectMusicSegment8_Release(s);
    /* the WAV file through the loader: what its descriptor holds then */
    make(&f, 12);
    char tmp[MAX_PATH], path[MAX_PATH];
    GetTempPathA(MAX_PATH, tmp);
    snprintf(path, sizeof(path), "%ssegtest_wav.wav", tmp);
    FILE *o = fopen(path, "wb");
    if (o) { fwrite(f.b, 1, f.n, o); fclose(o); }
    WCHAR wpath[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, MAX_PATH);
    IDirectMusicLoader8 *ld = NULL;
    CoCreateInstance(&CLSID_DirectMusicLoader, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectMusicLoader8, (void **)&ld);
    s = NULL;
    HRESULT hr = ld ? IDirectMusicLoader8_LoadObjectFromFile(ld, &CLSID_DirectMusicSegment, &IID_IDirectMusicSegment8, wpath, (void **)&s) : E_FAIL;
    printf("loader: a WAV file %08lx\n", hr);
    if (s) {
        IDirectMusicObject *ob = NULL;
        DMUS_OBJECTDESC d;
        memset(&d, 0, sizeof(d)); d.dwSize = sizeof(d);
        IDirectMusicSegment8_QueryInterface(s, &IID_IDirectMusicObject, (void **)&ob);
        hr = ob ? IDirectMusicObject_GetDescriptor(ob, &d) : E_FAIL;
        printf("  desc %08lx valid %lx name '%ls' version %lx.%lx guid %08lx\n", hr, d.dwValidData, d.wszName,
               d.vVersion.dwVersionMS, d.vVersion.dwVersionLS, d.guidObject.Data1);
        if (ob) IDirectMusicObject_Release(ob);
        IDirectMusicSegment8_Release(s);
    }
    if (ld) IDirectMusicLoader8_Release(ld);
    DeleteFileA(path);
}
static void desc(void)
{
    buf f;
    for (int what = 0; what < 11; what++) {
        if (what == 4 || what == 5 || what == 8 || what == 9) continue;
        IDirectMusicSegment8 *s = newseg();
        IDirectMusicObject *o = NULL;
        IDirectMusicSegment8_QueryInterface(s, &IID_IDirectMusicObject, (void **)&o);
        make(&f, what);
        for (int size = 0; size < 3; size++) {
            DMUS_OBJECTDESC d;
            IStream *st = stream_of(&f);
            memset(&d, 0, sizeof(d));
            d.dwSize = size == 0 ? sizeof(d) : size == 1 ? 0 : 100;
            d.dwValidData = DMUS_OBJ_URL;
            HRESULT hr = IDirectMusicObject_ParseDescriptor(o, st, &d);
            printf("parse %s, dwSize %s: %08lx size %lu valid %lx name '%ls' category '%ls' version %lx.%lx guid %08lx class %08lx\n", kinds[what],
                   size == 0 ? "right" : size == 1 ? "0" : "100", hr, d.dwSize, d.dwValidData, d.wszName, d.wszCategory,
                   d.vVersion.dwVersionMS, d.vVersion.dwVersionLS, d.guidObject.Data1, d.guidClass.Data1);
            IStream_Release(st);
        }
        IDirectMusicObject_Release(o);
        IDirectMusicSegment8_Release(s);
    }
}
static void zombie(const char *dir)
{
    IDirectMusicLoader8 *l = NULL;
    IDirectMusicSegment8 *a = NULL, *b = NULL;
    WCHAR d[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, dir, -1, d, MAX_PATH);
    CoCreateInstance(&CLSID_DirectMusicLoader, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectMusicLoader8, (void **)&l);
    IDirectMusicLoader8_SetSearchDirectory(l, &GUID_DirectMusicAllTypes, d, FALSE);
    printf("load zA %08lx\n", IDirectMusicLoader8_LoadObjectFromFile(l, &CLSID_DirectMusicSegment, &IID_IDirectMusicSegment8, L"zA.sgt", (void **)&a));
    printf("load zB %08lx\n", IDirectMusicLoader8_LoadObjectFromFile(l, &CLSID_DirectMusicSegment, &IID_IDirectMusicSegment8, L"zB.sgt", (void **)&b));
    if (!a || !b) return;
    show(b, "zB before");
    printf("ReleaseObjectByUnknown(zA) %08lx\n", IDirectMusicLoader8_ReleaseObjectByUnknown(l, (IUnknown *)a));
    IDirectMusicSegment8_Release(a); a = NULL;
    /* (zB's track loaded zA again while zA was still loading: the cache holds that one) */
    printf("load zA again %08lx\n", IDirectMusicLoader8_LoadObjectFromFile(l, &CLSID_DirectMusicSegment, &IID_IDirectMusicSegment8, L"zA.sgt", (void **)&a));
    if (a) {
        printf("ReleaseObjectByUnknown(zA) %08lx\n", IDirectMusicLoader8_ReleaseObjectByUnknown(l, (IUnknown *)a));
        IDirectMusicSegment8_Release(a);
    }
    printf("ReleaseObjectByUnknown(zB) %08lx\n", IDirectMusicLoader8_ReleaseObjectByUnknown(l, (IUnknown *)b));
    IDirectMusicLoader8_CollectGarbage(l);
    printf("collected\n");
    /* (the collection leaves zB alone: the cache's second zA still reaches it.  The loader's call, made directly:
     * IDirectMusicObjectP::Zombie, its fourth method) */
    static const GUID objp = { 0x6a20c217, 0xeb3e, 0x40ec, { 0x9f, 0x3a, 0x92, 0x05, 0x08, 0x70, 0x2b, 0x5e } };
    IUnknown *zp = NULL;
    printf("QueryInterface(IDirectMusicObjectP) %08lx\n", IDirectMusicSegment8_QueryInterface(b, &objp, (void **)&zp));
    if (zp) {
        ((void (WINAPI *)(IUnknown *))(*(void ***)zp)[3])(zp);
        printf("Zombie\n");
        IUnknown_Release(zp);
    }
    MUSIC_TIME t = 5, u = 6; DWORD v = 7;
    IDirectMusicTrack *tr = NULL; IDirectMusicGraph *g = NULL; IUnknown *c = NULL; IDirectMusicSegment *cl = NULL;
    printf("GetLength %08lx\n", IDirectMusicSegment8_GetLength(b, &t));
    printf("SetLength %08lx\n", IDirectMusicSegment8_SetLength(b, 100));
    printf("GetRepeats %08lx\n", IDirectMusicSegment8_GetRepeats(b, &v));
    printf("SetRepeats %08lx\n", IDirectMusicSegment8_SetRepeats(b, 1));
    printf("GetDefaultResolution %08lx\n", IDirectMusicSegment8_GetDefaultResolution(b, &v));
    printf("SetDefaultResolution %08lx\n", IDirectMusicSegment8_SetDefaultResolution(b, 0));
    printf("GetTrack %08lx\n", IDirectMusicSegment8_GetTrack(b, &GUID_NULL, 0xffffffff, 0, &tr));
    if (tr) IDirectMusicTrack_Release(tr), tr = NULL;
    printf("GetGraph %08lx\n", IDirectMusicSegment8_GetGraph(b, &g));
    if (g) IDirectMusicGraph_Release(g), g = NULL;
    printf("SetGraph %08lx\n", IDirectMusicSegment8_SetGraph(b, NULL));
    printf("AddNotificationType %08lx\n", IDirectMusicSegment8_AddNotificationType(b, &GUID_NOTIFICATION_SEGMENT));
    printf("RemoveNotificationType %08lx\n", IDirectMusicSegment8_RemoveNotificationType(b, &GUID_NOTIFICATION_SEGMENT));
    DMUS_TEMPO_PARAM tp;
    printf("GetParam %08lx\n", IDirectMusicSegment8_GetParam(b, &GUID_TempoParam, 0xffffffff, 0, 0, NULL, &tp));
    printf("SetParam %08lx\n", IDirectMusicSegment8_SetParam(b, &GUID_EnableTempo, 0xffffffff, 0, 0, NULL));
    printf("Clone %08lx\n", IDirectMusicSegment8_Clone(b, 0, 0, &cl));
    if (cl) IDirectMusicSegment_Release(cl);
    printf("SetStartPoint %08lx\n", IDirectMusicSegment8_SetStartPoint(b, 0));
    printf("GetStartPoint %08lx\n", IDirectMusicSegment8_GetStartPoint(b, &t));
    printf("SetLoopPoints %08lx\n", IDirectMusicSegment8_SetLoopPoints(b, 0, 0));
    printf("GetLoopPoints %08lx\n", IDirectMusicSegment8_GetLoopPoints(b, &t, &u));
    DWORD pch[1] = { 0 };
    printf("SetPChannelsUsed %08lx\n", IDirectMusicSegment8_SetPChannelsUsed(b, 1, pch));
    printf("SetTrackConfig %08lx\n", IDirectMusicSegment8_SetTrackConfig(b, &GUID_NULL, 0xffffffff, 0, 0, 0));
    printf("GetAudioPathConfig %08lx\n", IDirectMusicSegment8_GetAudioPathConfig(b, &c));
    if (c) IUnknown_Release(c);
    IDirectMusicObject *o = NULL;
    IPersistStream *ps = NULL;
    printf("QueryInterface(object) %08lx\n", IDirectMusicSegment8_QueryInterface(b, &IID_IDirectMusicObject, (void **)&o));
    if (o) {
        DMUS_OBJECTDESC desc;
        memset(&desc, 0, sizeof(desc)); desc.dwSize = sizeof(desc);
        printf("GetDescriptor %08lx\n", IDirectMusicObject_GetDescriptor(o, &desc));
        printf("SetDescriptor %08lx\n", IDirectMusicObject_SetDescriptor(o, &desc));
        IDirectMusicObject_Release(o);
    }
    printf("QueryInterface(persist) %08lx\n", IDirectMusicSegment8_QueryInterface(b, &IID_IPersistStream, (void **)&ps));
    if (ps) {
        CLSID cls;
        ULARGE_INTEGER sz;
        printf("GetClassID %08lx\n", IPersistStream_GetClassID(ps, &cls));
        printf("IsDirty %08lx\n", IPersistStream_IsDirty(ps));
        printf("GetSizeMax %08lx\n", IPersistStream_GetSizeMax(ps, &sz));
        IPersistStream_Release(ps);
    }
    IDirectMusicSegment8_Release(b);
    IDirectMusicLoader8_Release(l);
}
int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    LoadLibraryA("dsound.dll");     /* (reAL's takes DirectMusic's classes over when it is loaded) */
    CoInitialize(NULL);
    if (argc < 2) { printf("segtest set|clone|load|desc|zombie <dir>\n"); return 1; }
    if (!strcmp(argv[1], "set")) set();
    else if (!strcmp(argv[1], "clone")) clone();
    else if (!strcmp(argv[1], "load")) load();
    else if (!strcmp(argv[1], "desc")) desc();
    else if (!strcmp(argv[1], "zombie")) zombie(argc > 2 ? argv[2] : ".");
    printf("done\n");
    return 0;
}
