/* An a3d.dll as games of A3D 1.x come with one: with no Aureal card it gives plain DirectSound (tests/a3d.sh).
 * i686-w64-mingw32-clang -shared -o build/a3dstub.dll tests/a3dstub.c tests/a3dstub.def -ldsound */
#include <windows.h>
#include <dsound.h>

HRESULT WINAPI A3dCreate(GUID *dev, IDirectSound **out, IUnknown *outer)
{
    HMODULE h = LoadLibraryA("dsound.dll");
    HRESULT (WINAPI *create)(LPCGUID, LPDIRECTSOUND *, LPUNKNOWN) = h ? (void *)GetProcAddress(h, "DirectSoundCreate") : NULL;
    return create ? create(dev, out, outer) : DSERR_NODRIVER;
}
