/* wineexit - Wine's own fall as a process ends while it plays, without reAL or DirectSound: silence through WASAPI from
 * four threads, then the end of the process.  About one run in 240 ends with exit code 1 and, on stderr,
 *   Fatal glibc error: ../nptl/pthread_mutex_lock.c (__pthread_mutex_cond_lock_full): assertion failed: ... FUTEX_OWNER_DIED
 * (Wine 9 with PulseAudio), and now and then one doesn't end at all.  tests/lib.sh's wine_fell knows
 * the first by that line.  To see whether another Wine still does it:
 *   for i in $(seq 1000); do wine wineexit.exe || echo fell; done */
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <stdio.h>
#include <stdlib.h>

static DWORD WINAPI play(void *p)
{
    IMMDeviceEnumerator *e; IMMDevice *d; IAudioClient *c; IAudioRenderClient *r; WAVEFORMATEX *f; UINT32 n, pad; BYTE *b;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&e)) return 1;
    if (IMMDeviceEnumerator_GetDefaultAudioEndpoint(e, eRender, eConsole, &d)) return 1;
    IMMDevice_Activate(d, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&c);
    IAudioClient_GetMixFormat(c, &f);
    HANDLE ev = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (IAudioClient_Initialize(c, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 200000, 0, f, NULL)) return 1;
    IAudioClient_SetEventHandle(c, ev); IAudioClient_GetBufferSize(c, &n);
    IAudioClient_GetService(c, &IID_IAudioRenderClient, (void **)&r);
    IAudioClient_Start(c); InterlockedIncrement((LONG *)p);
    for (;;) { if (WaitForSingleObject(ev, 5) == WAIT_FAILED) break; IAudioClient_GetCurrentPadding(c, &pad);
        if (n > pad && !IAudioRenderClient_GetBuffer(r, n - pad, &b)) IAudioRenderClient_ReleaseBuffer(r, n - pad, AUDCLNT_BUFFERFLAGS_SILENT); }
    return 0;
}
int main(void) { static LONG on; for (int i = 0; i < 4; i++) CreateThread(NULL, 0, play, &on, 0, NULL);
    for (int i = 0; i < 300 && on < 4; i++) Sleep(10);
    Sleep(60 + GetTickCount() % 23); printf("ok %ld\n", on); fflush(stdout); return 0; }
