/* waveloop <repeats|inf> [loop]: a 0.5 s WAV loaded as a segment and played with repeats, as a game loops its music
 * (7 Wonders of the Ancient World): the segment's notifications say when each pass starts and when it ends.
 * Compared with Microsoft's by comcmp.sh. */
#define COBJMACROS
#include <windows.h>
#include <dmusici.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <dsound.h>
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
    hr = IDirectMusicLoader8_LoadObjectFromFile(loader, &CLSID_DirectMusicSegment, &IID_IDirectMusicSegment8, L"wl.wav", (void **)&seg);
    printf("load %08lx\n", hr); if (FAILED(hr)) return 1;
    MUSIC_TIME len = 0, ls = -1, le = -1; DWORD rep = 99;
    IDirectMusicSegment8_GetLength(seg, &len); IDirectMusicSegment8_GetLoopPoints(seg, &ls, &le); IDirectMusicSegment8_GetRepeats(seg, &rep);
    printf("loaded: length %ld loop %ld..%ld repeats %lu\n", (long)len, (long)ls, (long)le, rep);
    hr = IDirectMusicSegment8_Download(seg, (IUnknown *)perf); printf("download %08lx\n", hr);
    DWORD want = argc > 1 && !strcmp(argv[1], "inf") ? DMUS_SEG_REPEAT_INFINITE : argc > 1 ? (DWORD)atoi(argv[1]) : 0;
    hr = IDirectMusicSegment8_SetRepeats(seg, want);
    printf("SetRepeats(%lx) %08lx\n", want, hr);
    if (argc > 2) { hr = IDirectMusicSegment8_SetLoopPoints(seg, 0, len); printf("SetLoopPoints(0, len) %08lx\n", hr); }
    IDirectMusicSegment8_GetLength(seg, &len); IDirectMusicSegment8_GetLoopPoints(seg, &ls, &le); IDirectMusicSegment8_GetRepeats(seg, &rep);
    printf("now: length %ld loop %ld..%ld repeats %lx\n", (long)len, (long)ls, (long)le, rep);
    IDirectMusicAudioPath *path = NULL;
    hr = IDirectMusicPerformance8_CreateStandardAudioPath(perf, DMUS_APATH_DYNAMIC_MONO, 1, TRUE, &path); printf("path %08lx\n", hr);
    hr = IDirectMusicPerformance8_AddNotificationType(perf, &GUID_NOTIFICATION_SEGMENT); printf("notify %08lx\n", hr);
    IDirectMusicSegmentState *st = NULL;
    REFERENCE_TIME t0 = 0; IDirectMusicPerformance8_GetTime(perf, &t0, NULL);
    hr = IDirectMusicPerformance8_PlaySegmentEx(perf, (IUnknown *)seg, NULL, NULL, DMUS_SEGF_SECONDARY | DMUS_SEGF_REFTIME, t0 + 10000000, &st, NULL, (IUnknown *)path);
    printf("play %08lx\n", hr);
    /* the segment's notifications up to 3.25 s after its start: what, and when, to the nearest 100 ms.  (Waited for
     * 1 s longer than that, and counted by their own times, so a late delivery doesn't change the list.) */
    REFERENCE_TIME rt0 = t0 + 10000000, first = 0;
    for (DWORD tick = GetTickCount(); GetTickCount() - tick < 5250;) {     /* (the start is 1 s in) */
        Sleep(10);
        DMUS_NOTIFICATION_PMSG *m = NULL;
        while (IDirectMusicPerformance8_GetNotificationPMsg(perf, &m) == S_OK && m) {
            static const char *nm[] = { "start", "end", "almost end", "loop", "abort" };
            if (m->dwNotificationOption == DMUS_NOTIFICATION_SEGSTART) first = m->rtTime;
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
