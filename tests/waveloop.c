/* waveloop <repeats|inf> [loop|part|start|after|self] | clock [<repeats|inf> [start end]]: a 0.5 s WAV loaded as a segment and
 * played with repeats, as a game loops its music (7 Wonders of the Ancient World): the segment's notifications say
 * when each pass starts and when it ends.
 * With clock, the same wave in a segment file whose length and loop are in clock time (DMUS_SEGIOF_CLOCKTIME).
 * Compared with Microsoft's by comcmp.sh. */
#define COBJMACROS
#include <windows.h>
#include <dmusici.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <dsound.h>
/* RIFF writing: a chunk or list is opened, filled and closed (its size patched in) */
static long ck_open(FILE *f, const char *id, const char *type)
{
    fwrite(id, 1, 4, f); long at = ftell(f); unsigned z = 0; fwrite(&z, 4, 1, f);
    if (type) fwrite(type, 1, 4, f);
    return at;
}
static void ck_close(FILE *f, long at)
{
    long end = ftell(f); unsigned sz = (unsigned)(end - at - 4);
    fseek(f, at, SEEK_SET); fwrite(&sz, 4, 1, f); fseek(f, end, SEEK_SET);
    if (sz & 1) fputc(0, f);
}
/* wl.sgt: a segment in clock time (DMUS_SEGIOF_REFLENGTH | DMUS_SEGIOF_CLOCKTIME), 0.5 s long, with one wave track
 * that plays in clock time and has wl.wav at its start; the loop in ms (0, 0: none set) */
static void write_clock_segment(unsigned repeats, int loop0, int loop1)
{
    FILE *f = fopen("wl.sgt", "wb");
    if (!f) { printf("wl.sgt can't be written\n"); exit(1); }
    long riff = ck_open(f, "RIFF", "DMSG");
    { long c = ck_open(f, "segh", NULL);
      unsigned h[6] = { repeats, 1, 0, 0, 0, 0 }, fl[2] = { 3, 0 };
      long long rt[4] = { 5000000, loop0 * 10000ll, loop1 * 10000ll, 0 };
      fwrite(h, 4, 6, f); fwrite(&rt[0], 8, 1, f); fwrite(fl, 4, 2, f); fwrite(&rt[1], 8, 3, f);
      ck_close(f, c); }
    long trkl = ck_open(f, "LIST", "trkl"), dmtk = ck_open(f, "RIFF", "DMTK");
    { long c = ck_open(f, "trkh", NULL);
      static const unsigned char wavetrack[16] = { 0x61,0x64,0xd3,0xee,0xa5,0x9e,0xd3,0x11,0x9b,0xd1,0x00,0x80,0xc7,0x15,0x0a,0x74 };
      unsigned v[3] = { 0, 1, 0 };
      fwrite(wavetrack, 1, 16, f); fwrite(v, 4, 3, f); fwrite("wavt", 1, 4, f);
      ck_close(f, c); }
    { long c = ck_open(f, "trkx", NULL); unsigned v[2] = { 0x10 | 0x20 | 0x40, 0 };   /* play, notify, in clock time */
      fwrite(v, 4, 2, f); ck_close(f, c); }
    long wavt = ck_open(f, "LIST", "wavt");
    { long c = ck_open(f, "wath", NULL); unsigned v[2] = { 0, 0 }; fwrite(v, 4, 2, f); ck_close(f, c); }
    long wavp = ck_open(f, "LIST", "wavp");
    { long c = ck_open(f, "waph", NULL); unsigned v[6] = { 0, 0xffffffff, 0, 0, 0, 0 }; fwrite(v, 4, 6, f); ck_close(f, c); }
    long wavi = ck_open(f, "LIST", "wavi"), wave = ck_open(f, "LIST", "wave");
    { long c = ck_open(f, "waih", NULL);
      unsigned a[4] = { 0, 0, 0xffffffff, 0 }, b[6] = { 0, 0, 0, 0, 0, 0 };   /* (volume, pitch, variations, padding) */
      long long rt[4] = { 0, 0, 0, 5000000 };         /* rtTime, rtStartOffset, rtReserved, rtDuration */
      fwrite(a, 4, 4, f); fwrite(rt, 8, 4, f); fwrite(b, 4, 6, f);
      ck_close(f, c); }
    long dmrf = ck_open(f, "LIST", "DMRF");
    { long c = ck_open(f, "refh", NULL);
      static const unsigned char dswave[16] = { 0x54,0x71,0x66,0x8a,0xcb,0xf9,0xd2,0x11,0xad,0x8a,0x00,0x60,0xb0,0x57,0x5a,0xbc };
      unsigned valid = 0x12;         /* DMUS_OBJ_CLASS | DMUS_OBJ_FILENAME */
      fwrite(dswave, 1, 16, f); fwrite(&valid, 4, 1, f); ck_close(f, c); }
    { long c = ck_open(f, "file", NULL); fwrite(L"wl.wav", 2, 7, f); ck_close(f, c); }
    ck_close(f, dmrf); ck_close(f, wave); ck_close(f, wavi); ck_close(f, wavp); ck_close(f, wavt); ck_close(f, dmtk);
    ck_close(f, trkl); ck_close(f, riff);
    fclose(f);
}

int main(int argc, char **argv)
{
    void *volatile keep = (void *)DirectSoundCreate; (void)keep;
    setvbuf(stdout, NULL, _IONBF, 0);
    /* the wave: 0.5 s, a tone fading out, so each start is plain in a recording */
    { FILE *f = fopen("wl.wav", "wb"); int n = 11025; unsigned sz = n * 2, r = 22050, br = 44100, sub = 16, tot = 36 + sz;
      unsigned short fmt = 1, ch = 1, ba = 2, bits = 16;
      fwrite("RIFF", 1, 4, f); fwrite(&tot, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&sub, 4, 1, f); fwrite(&fmt, 2, 1, f); fwrite(&ch, 2, 1, f);
      fwrite(&r, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&sz, 4, 1, f);
      for (int i = 0; i < n; i++) { short s = (short)(12000.0 * sin(i * 6.2831853 * 880 / 22050) * (1.0 - (double)i / n)); fwrite(&s, 2, 1, f); }
      fclose(f); }
    WCHAR wdir[MAX_PATH]; GetCurrentDirectoryW(MAX_PATH, wdir);
    CoInitialize(NULL);
    IDirectMusicLoader8 *loader = NULL; IDirectMusicPerformance8 *perf = NULL; IDirectMusicSegment8 *seg = NULL;
    CoCreateInstance(&CLSID_DirectMusicLoader, NULL, CLSCTX_INPROC, &IID_IDirectMusicLoader8, (void **)&loader);
    CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, &IID_IDirectMusicPerformance8, (void **)&perf);
    HRESULT hr = IDirectMusicPerformance8_InitAudio(perf, NULL, NULL, NULL, DMUS_APATH_DYNAMIC_STEREO, 1, DMUS_AUDIOF_ALL, NULL);
    printf("InitAudio %08lx\n", hr);
    IDirectMusicLoader8_SetSearchDirectory(loader, &GUID_DirectMusicAllTypes, wdir, FALSE);
    const int clock = argc > 1 && !strcmp(argv[1], "clock");        /* clock [<repeats|inf> [loop start, end in ms]] */
    if (clock) {
        write_clock_segment(argc < 3 ? 0 : !strcmp(argv[2], "inf") ? DMUS_SEG_REPEAT_INFINITE : (unsigned)atoi(argv[2]),
                            argc > 4 ? atoi(argv[3]) : 0, argc > 4 ? atoi(argv[4]) : 0);
        argc = 1;       /* (the file has the repeats and the loop) */
    }
    hr = IDirectMusicLoader8_LoadObjectFromFile(loader, &CLSID_DirectMusicSegment, &IID_IDirectMusicSegment8,
                                                clock ? L"wl.sgt" : L"wl.wav", (void **)&seg);
    printf("load %08lx\n", hr); if (FAILED(hr)) return 1;
    MUSIC_TIME len = 0, ls = -1, le = -1; DWORD rep = 99;
    IDirectMusicSegment8_GetLength(seg, &len); IDirectMusicSegment8_GetLoopPoints(seg, &ls, &le); IDirectMusicSegment8_GetRepeats(seg, &rep);
    printf("loaded: length %ld loop %ld..%ld repeats %lu\n", (long)len, (long)ls, (long)le, rep);
    hr = IDirectMusicSegment8_Download(seg, (IUnknown *)perf); printf("download %08lx\n", hr);
    DWORD want = argc > 1 && !strcmp(argv[1], "inf") ? DMUS_SEG_REPEAT_INFINITE : argc > 1 ? (DWORD)atoi(argv[1]) : 0;
    if (!clock) {
        hr = IDirectMusicSegment8_SetRepeats(seg, want);
        printf("SetRepeats(%lx) %08lx\n", want, hr);
    }
    /* loop: the whole length as the loop.  part and start: a length of 768 ticks (the wave's 0.5 s at 120), with
     * its second quarter as the loop, or a start point half way in.  (dmime makes a state's length, start and loop
     * from the segment's clock-time ones when it has a clock-time length, as a WAV's has: these two show what is
     * left of the ones set here) */
    if (argc > 2 && !strcmp(argv[2], "loop")) { hr = IDirectMusicSegment8_SetLoopPoints(seg, 0, len); printf("SetLoopPoints(0, len) %08lx\n", hr); }
    if (argc > 2 && (!strcmp(argv[2], "part") || !strcmp(argv[2], "start"))) { hr = IDirectMusicSegment8_SetLength(seg, 768); printf("SetLength(768) %08lx\n", hr); }
    if (argc > 2 && !strcmp(argv[2], "part")) { hr = IDirectMusicSegment8_SetLoopPoints(seg, 192, 384); printf("SetLoopPoints(192, 384) %08lx\n", hr); }
    if (argc > 2 && !strcmp(argv[2], "start")) { hr = IDirectMusicSegment8_SetStartPoint(seg, 384); printf("SetStartPoint(384) %08lx\n", hr); }
    IDirectMusicSegment8_GetLength(seg, &len); IDirectMusicSegment8_GetLoopPoints(seg, &ls, &le); IDirectMusicSegment8_GetRepeats(seg, &rep);
    printf("now: length %ld loop %ld..%ld repeats %lx\n", (long)len, (long)ls, (long)le, rep);
    IDirectMusicAudioPath *path = NULL;
    hr = IDirectMusicPerformance8_CreateStandardAudioPath(perf, DMUS_APATH_DYNAMIC_MONO, 1, TRUE, &path); printf("path %08lx\n", hr);
    hr = IDirectMusicPerformance8_AddNotificationType(perf, &GUID_NOTIFICATION_SEGMENT); printf("notify %08lx\n", hr);
    IDirectMusicSegmentState *st = NULL;
    REFERENCE_TIME t0 = 0; IDirectMusicPerformance8_GetTime(perf, &t0, NULL);
    hr = IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg, NULL, NULL, DMUS_SEGF_SECONDARY | DMUS_SEGF_REFTIME, t0 + 10000000, &st, NULL, (IUnknown *)path);
    printf("play %08lx\n", hr);
    /* after: the segment again, queued as a secondary one after the state just made (pFrom): it starts at that
     * state's end */
    if (argc > 2 && !strcmp(argv[2], "after")) {
        hr = IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg, NULL, NULL, DMUS_SEGF_SECONDARY | DMUS_SEGF_QUEUE, 0, NULL, (IUnknown *)st, (IUnknown *)path);
        printf("play after it %08lx\n", hr);
    }
    /* self: the segment again as a secondary one, with the segment itself as pFrom: the state before is stopped
     * where the new one starts, and the new one plays */
    if (argc > 2 && !strcmp(argv[2], "self")) {
        hr = IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg, NULL, NULL, DMUS_SEGF_SECONDARY | DMUS_SEGF_REFTIME, t0 + 12000000, NULL, (IUnknown *)seg, (IUnknown *)path);
        printf("play with itself as pFrom %08lx\n", hr);
    }
    /* the segment's notifications up to 3.25 s after its start: what, and when, to the nearest 100 ms.  (Waited for
     * 1 s longer than that, and counted by their own times, so a late delivery doesn't change the list.) */
    REFERENCE_TIME rt0 = t0 + 10000000, first = 0;
    for (DWORD tick = GetTickCount(); GetTickCount() - tick < 5250;) {     /* (the start is 1 s in) */
        Sleep(10);
        DMUS_NOTIFICATION_PMSG *m = NULL;
        while (IDirectMusicPerformance8_GetNotificationPMsg(perf, &m) == S_OK && m) {
            static const char *nm[] = { "start", "end", "almost end", "loop", "abort" };
            if (m->dwNotificationOption == DMUS_NOTIFICATION_SEGSTART && !first) first = m->rtTime;
            long ms = (long)((m->rtTime - (first ? first : rt0)) / 10000);
            if (m->dwNotificationOption != DMUS_NOTIFICATION_SEGALMOSTEND && ms < 3250)
                printf("%s at %ld00 ms\n", m->dwNotificationOption < 5 ? nm[m->dwNotificationOption] : "?", (ms + 50) / 100);
            IDirectMusicPerformance8_FreePMsg(perf, (DMUS_PMSG *)m); m = NULL;
        }
    }
    IDirectMusicPerformance8_Stop(perf, NULL, NULL, 0, 0);
    Sleep(300);
    IDirectMusicPerformance8_CloseDown(perf);
    return 0;
}
