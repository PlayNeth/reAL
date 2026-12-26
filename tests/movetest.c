/* movetest - the output follows the default device while a sound plays (with the fixes; ALchemy's stays on its own).
 *
 *   movetest          lists the output devices, the default one first
 *   movetest <n>...   plays a tone and makes device n of that list the default, as Wine keeps it (HKCU\Software\Wine\
 *                     Drivers\winepulse.drv, DefaultOutput), one after the other, two seconds each
 *
 * What to look at: reAL.log ("moved to the new default device"), and each device's recording.  tests/move.sh runs it. */
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <mmdeviceapi.h>
#include <dsound.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

DEFINE_GUID(M_CLSID, 0xBCDE0395, 0xE52F, 0x467C, 0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E);
DEFINE_GUID(M_IID, 0xA95664D2, 0x9614, 0x4F35, 0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6);
static WCHAR s_id[16][200];

int main(int argc, char **argv)
{
    IMMDeviceEnumerator *e;
    IMMDeviceCollection *c;
    IMMDevice *d;
    LPWSTR id;
    UINT n = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(CoCreateInstance(&M_CLSID, NULL, CLSCTX_INPROC_SERVER, &M_IID, (void **)&e))) return 1;
    if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(e, eRender, eConsole, &d)) || FAILED(IMMDevice_GetId(d, &id))) return 1;
    lstrcpynW(s_id[0], id, 200);
    IMMDeviceEnumerator_EnumAudioEndpoints(e, eRender, DEVICE_STATE_ACTIVE, &c);
    IMMDeviceCollection_GetCount(c, &n);
    int k = 1;
    for (UINT i = 0; i < n && k < 16; i++) {
        if (FAILED(IMMDeviceCollection_Item(c, i, &d)) || FAILED(IMMDevice_GetId(d, &id))) continue;
        if (lstrcmpW(id, s_id[0])) lstrcpynW(s_id[k++], id, 200);
    }
    if (argc < 2) { for (int i = 0; i < k; i++) printf("%d %ls\n", i, s_id[i]); return 0; }

    IDirectSound *ds;
    IDirectSoundBuffer *b;
    WAVEFORMATEX wf = { WAVE_FORMAT_PCM, 1, 44100, 88200, 2, 16, 0 };
    DSBUFFERDESC bd = { sizeof(bd), DSBCAPS_GLOBALFOCUS, 88200, 0, &wf, { 0 } };
    short *p;
    DWORD len, pos = 0, last = 0, still = 0;
    if (FAILED(DirectSoundCreate(NULL, &ds, NULL))) return 1;
    IDirectSound_SetCooperativeLevel(ds, GetDesktopWindow(), DSSCL_PRIORITY);
    if (FAILED(IDirectSound_CreateSoundBuffer(ds, &bd, &b, NULL))) return 1;
    IDirectSoundBuffer_Lock(b, 0, 0, (void **)&p, &len, NULL, NULL, DSBLOCK_ENTIREBUFFER);
    for (DWORD i = 0; i < len / 2; i++) p[i] = (short)(8000 * sin(6.283185307 * 441 * i / 44100));
    IDirectSoundBuffer_Unlock(b, p, len, NULL, 0);
    IDirectSoundBuffer_Play(b, 0, 0, DSBPLAY_LOOPING);
    for (int a = 0; a < argc; a++) {
        if (a) {
            const int to = atoi(argv[a]);
            const int g = to >= 0 && to < k;
            HKEY key;
            if (!g || RegCreateKeyW(HKEY_CURRENT_USER, L"Software\\Wine\\Drivers\\winepulse.drv", &key)) return 1;
            RegSetValueExW(key, L"DefaultOutput", 0, REG_SZ, (const BYTE *)s_id[to], (lstrlenW(s_id[to]) + 1) * sizeof(WCHAR));
            RegCloseKey(key);
            printf("default: %d\n", to);
        }
        for (int i = 0; i < 100; i++) {     /* (the longest the position stood still) */
            Sleep(20);
            IDirectSoundBuffer_GetCurrentPosition(b, &pos, NULL);
            still = pos == last ? still + 20 : 0;
            last = pos;
            if (still > 400) { printf("the position stands still\n"); return 1; }
        }
    }
    IDirectSoundBuffer_Release(b);
    IDirectSound_Release(ds);
    printf("done\n");
    return 0;
}
