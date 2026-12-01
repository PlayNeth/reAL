/* rmidtest: RIFF MIDI files (RMID) with and without their own DLS collection, loaded as segments and downloaded,
 * printed for tests/comcmp.sh to compare with Microsoft's dmime (77314430: a 'DLS ' form in the file, RIFF or LIST,
 * becomes the segment's collection through GUID_ConnectToDLSCollection).
 *   rmidtest           run next to bells.dls (one instrument, bank LSB 1 program 4, in no GM set), in a prefix
 *                      without gm.dls: only the file's own collection has the instrument its MIDI data asks for */
#define COBJMACROS
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dmusici.h>
#include <dmusicf.h>

typedef struct { BYTE *b; DWORD n, cap; } buf;
static void put(buf *o, const void *p, DWORD n)
{
    if (o->n + n > o->cap) { o->cap = (o->n + n) * 2 + 64; o->b = realloc(o->b, o->cap); }
    memcpy(o->b + o->n, p, n); o->n += n;
}
static void p32(buf *o, DWORD v) { put(o, &v, 4); }
static void pbe32(buf *o, DWORD v) { BYTE b[4] = { v >> 24, v >> 16, v >> 8, v }; put(o, b, 4); }
static void pbe16(buf *o, WORD v) { BYTE b[2] = { v >> 8, v }; put(o, b, 2); }
static void chunk(buf *o, const char *id, const void *p, DWORD n)
{
    put(o, id, 4); p32(o, n); put(o, p, n);
    if (n & 1) put(o, "", 1);
}

/* a type 0 MIDI file: bank LSB 1 (and MSB 0), program 4 on channel 1, then a note */
static void smf(buf *o, int program)
{
    static const BYTE trk0[] = { 0x00, 0xb0, 0x00, 0x00, 0x00, 0xb0, 0x20, 0x01, 0x00, 0xc0, 0x04, 0x00, 0x90, 0x3c, 0x64,
                                 0x60, 0x80, 0x3c, 0x40, 0x00, 0xff, 0x2f, 0x00 };
    BYTE trk[sizeof(trk0)];
    memcpy(trk, trk0, sizeof(trk));
    trk[10] = (BYTE)program;
    put(o, "MThd", 4); pbe32(o, 6); pbe16(o, 0); pbe16(o, 1); pbe16(o, 96);
    put(o, "MTrk", 4); pbe32(o, sizeof(trk)); put(o, trk, sizeof(trk));
}
static BYTE *dls; static DWORD ndls;

/* an RMID: 'data' (a MIDI file or something else), then or before it the DLS form as it is, under LIST, or broken */
enum { NONE, AFTER, BEFORE, LIST, BAD, OTHER, TWO };
static void rmid(buf *o, int form, int mthd, int program)
{
    buf in = { 0 }, m = { 0 };
    if (mthd) smf(&m, program); else put(&m, "not a MIDI file", 15);
    put(&in, "RMID", 4);
    if (form == BEFORE) put(&in, dls, ndls);
    chunk(&in, "data", m.b, m.n);
    if (form == AFTER || form == TWO) put(&in, dls, ndls);
    if (form == TWO) put(&in, dls, ndls);
    if (form == LIST) { put(&in, "LIST", 4); put(&in, dls + 4, ndls - 4); }
    if (form == BAD) { put(&in, "RIFF", 4); p32(&in, 200); put(&in, dls + 8, 200); }   /* (cut short: its lists run past it) */
    if (form == OTHER) { BYTE z[8] = { 'I', 'N', 'F', 'O', 'x', 'x', 'x', 'x' }; chunk(&in, "LIST", z, sizeof(z)); }
    chunk(o, "RIFF", in.b, in.n);
    free(in.b); free(m.b);
}

static IDirectMusicPerformance8 *perf;
static void try_one(const char *what, const BYTE *b, DWORD n)
{
    IDirectMusicSegment8 *s = NULL;
    IPersistStream *ps = NULL;
    IStream *st = NULL;
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, n ? n : 1);
    memcpy(GlobalLock(h), b, n); GlobalUnlock(h);
    CreateStreamOnHGlobal(h, TRUE, &st);
    CoCreateInstance(&CLSID_DirectMusicSegment, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectMusicSegment8, (void **)&s);
    IDirectMusicSegment8_QueryInterface(s, &IID_IPersistStream, (void **)&ps);
    HRESULT hr = IPersistStream_Load(ps, st);
    MUSIC_TIME len = -1;
    IDirectMusicSegment8_GetLength(s, &len);
    int tracks = 0;
    IDirectMusicTrack *t = NULL;
    while (tracks < 20 && SUCCEEDED(IDirectMusicSegment8_GetTrack(s, &GUID_NULL, 0xffffffff, tracks, &t)) && t) {
        IDirectMusicTrack_Release(t); t = NULL; tracks++;
    }
    printf("%s: Load %08lx length %ld tracks %d", what, hr, len, tracks);
    LARGE_INTEGER z = { { 0, 0 } }; ULARGE_INTEGER at = { { 0, 0 } };
    IStream_Seek(st, z, STREAM_SEEK_CUR, &at);
    if (SUCCEEDED(hr)) printf(" stream at %lu of %lu", (DWORD)at.QuadPart, n);    /* (a failed one may have sought past it) */
    if (SUCCEEDED(hr)) {
        HRESULT d = IDirectMusicSegment8_Download(s, (IUnknown *)perf);
        printf(" Download %08lx", d);
        if (SUCCEEDED(d)) printf(" Unload %08lx", IDirectMusicSegment8_Unload(s, (IUnknown *)perf));
    }
    printf("\n");
    IPersistStream_Release(ps); IStream_Release(st); IDirectMusicSegment8_Release(s);
}

int main(int argc, char **argv)
{
    void *volatile keep = (void *)LoadLibraryA("dsound.dll"); (void)keep;
    setvbuf(stdout, NULL, _IONBF, 0);
    FILE *f = fopen("bells.dls", "rb");
    if (!f) { printf("no bells.dls here\n"); return 1; }
    fseek(f, 0, SEEK_END); ndls = (DWORD)ftell(f); fseek(f, 0, SEEK_SET);
    dls = malloc(ndls); fread(dls, 1, ndls, f); fclose(f);
    CoInitialize(NULL);
    CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectMusicPerformance8, (void **)&perf);
    printf("InitAudio %08lx\n", IDirectMusicPerformance8_InitAudio(perf, NULL, NULL, NULL, DMUS_APATH_DYNAMIC_STEREO, 16, DMUS_AUDIOF_ALL, NULL));
    static const struct { const char *what; int form, mthd, program; } c[] = {
        { "RMID without a collection", NONE, 1, 4 },
        { "RMID, its collection after the data", AFTER, 1, 4 },
        { "RMID, its collection before the data", BEFORE, 1, 4 },
        { "RMID, its collection as a LIST", LIST, 1, 4 },
        { "RMID, two collections", TWO, 1, 4 },
        { "RMID, an instrument its collection hasn't", AFTER, 1, 5 },
        { "RMID, a broken collection", BAD, 1, 4 },
        { "RMID, another form after the data", OTHER, 1, 4 },
        { "RMID, data that isn't a MIDI file", NONE, 0, 4 },
        { "RMID, data that isn't a MIDI file, and a collection", AFTER, 0, 4 },
    };
    for (int k = 0; k < (int)(sizeof(c) / sizeof(c[0])); k++) {
        buf o = { 0 };
        rmid(&o, c[k].form, c[k].mthd, c[k].program);
        try_one(c[k].what, o.b, o.n);
        free(o.b);
    }
    static const BYTE empty[12] = { 'R', 'I', 'F', 'F', 0, 0, 0, 0, 'R', 'M', 'I', 'D' };
    try_one("RMID, a header saying nothing in it", empty, sizeof(empty));
    {   /* a chunk claiming more than the file */
        buf m = { 0 }, x = { 0 };
        smf(&m, 4);
        put(&x, "RMID", 4); chunk(&x, "data", m.b, m.n); put(&x, "JUNK", 4); p32(&x, 0xffffffff); put(&x, "abcd", 4);
        buf r = { 0 };
        chunk(&r, "RIFF", x.b, x.n);
        try_one("RMID, a chunk past its end", r.b, r.n);
        free(m.b); free(x.b); free(r.b);
    }
    buf o = { 0 };
    smf(&o, 4);
    try_one("a plain MIDI file", o.b, o.n);
    free(o.b);
    IDirectMusicPerformance8_CloseDown(perf);
    IDirectMusicPerformance8_Release(perf);
    printf("done\n");
    return 0;
}
