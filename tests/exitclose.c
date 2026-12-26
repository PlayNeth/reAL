/* exitclose.dll, for "wotest exit": closes the waveOut stream it is given as the process ends, as a sound library's DllMain
 * may: every other thread is gone by then, the one that would send the stream's last callbacks too */
#include <windows.h>
#include <mmsystem.h>
#include <string.h>

static HWAVEOUT s_h;
void WINAPI exitclose_keep(HWAVEOUT h) { s_h = h; }

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(inst);
    if (reason == DLL_PROCESS_DETACH && reserved && s_h) {
        static const char ok[] = "exit: the stream is closed, == 0 failure(s)\r\n", bad[] = "exit: the stream is not closed\r\n";
        DWORD put;
        waveOutReset(s_h);
        const char *m = waveOutClose(s_h) == MMSYSERR_NOERROR ? ok : bad;
        WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), m, (DWORD)strlen(m), &put, NULL);
    }
    return TRUE;
}
