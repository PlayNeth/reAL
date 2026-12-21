/* vertest - a segment made or loaded as IDirectMusicSegment (DirectX 6) stays one: Segment::InitPlay works on it, and
 * is E_NOTIMPL once something has asked it for IDirectMusicSegment2 or 8.  Played by its IDirectMusicObject; and
 * loaded, then found again by another segment's trigger track (trig.sgt and trgA.sgt, trgB.sgt of tools/sty/cases.py,
 * in the current folder).  Prints the same under Microsoft's DirectMusic: tests/comcmp.sh vertest.exe */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <dsound.h>
#include <dmusici.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define P(...) do { printf(__VA_ARGS__); fflush(stdout); } while (0)

static IDirectMusicPerformance8 *s_pf;
static void initplay(const char *what, IDirectMusicSegment *s)
{
    IDirectMusicSegmentState *st = NULL;
    HRESULT hr = IDirectMusicSegment_InitPlay(s, &st, (IDirectMusicPerformance *)s_pf, 0);
    P("%s: InitPlay %08lx state %s\n", what, hr, st ? "set" : "NULL");
    if (st) IDirectMusicSegmentState_Release(st);
}

int main(void)
{
    LoadLibraryA("dsound.dll");            /* (nothing here imports it, and it is what brings reDM in) */
    CoInitialize(NULL);
    HRESULT hr = CoCreateInstance(&CLSID_DirectMusicPerformance, NULL, CLSCTX_INPROC, &IID_IDirectMusicPerformance8, (void **)&s_pf);
    if (FAILED(hr)) { P("no DirectMusic performance %08lx\n", hr); return 1; }
    hr = IDirectMusicPerformance8_InitAudio(s_pf, NULL, NULL, NULL, DMUS_APATH_DYNAMIC_STEREO, 16, DMUS_AUDIOF_ALL, NULL);
    P("InitAudio %08lx\n", hr);
    if (FAILED(hr)) return 1;

    IDirectMusicSegment *s = NULL;
    IUnknown *o = NULL;
    CoCreateInstance(&CLSID_DirectMusicSegment, NULL, CLSCTX_INPROC, &IID_IDirectMusicSegment, (void **)&s);
    if (!s) { P("no segment\n"); return 1; }
    IDirectMusicSegment_SetLength(s, 768);
    initplay("made", s);
    IDirectMusicSegment_QueryInterface(s, &IID_IDirectMusicObject, (void **)&o);
    P("PlaySegmentEx by its IDirectMusicObject %08lx\n",
      IDirectMusicPerformance8_PlaySegmentEx(s_pf, o, NULL, NULL, 0, 0, NULL, NULL, NULL));
    initplay("after it", s);
    if (o) IUnknown_Release(o);
    IDirectMusicSegment_QueryInterface(s, &IID_IDirectMusicSegment8, (void **)&o);
    initplay("asked for IDirectMusicSegment8", s);

    IDirectMusicLoader8 *l = NULL;
    IDirectMusicSegment *a = NULL, *t = NULL;
    WCHAR dir[MAX_PATH];
    GetCurrentDirectoryW(MAX_PATH, dir);
    CoCreateInstance(&CLSID_DirectMusicLoader, NULL, CLSCTX_INPROC, &IID_IDirectMusicLoader8, (void **)&l);
    if (!l) { P("no loader\n"); return 1; }
    IDirectMusicLoader8_SetSearchDirectory(l, &GUID_DirectMusicAllTypes, dir, FALSE);
    DMUS_OBJECTDESC d;                      /* (as the track's reference names it, so the loader has one object for both) */
    memset(&d, 0, sizeof(d));
    d.dwSize = sizeof(d); d.dwValidData = DMUS_OBJ_CLASS | DMUS_OBJ_FILENAME; d.guidClass = CLSID_DirectMusicSegment;
    wcscpy(d.wszFileName, L"trgA.sgt");
    P("load trgA.sgt %08lx\n", IDirectMusicLoader8_GetObject(l, &d, &IID_IDirectMusicSegment, (void **)&a));
    if (!a) return 1;
    initplay("trgA", a);
    P("load trig.sgt %08lx\n", IDirectMusicLoader8_LoadObjectFromFile(l, &CLSID_DirectMusicSegment, &IID_IDirectMusicSegment, L"trig.sgt", (void **)&t));
    if (!t) return 1;
    initplay("trgA, once trig.sgt is loaded", a);
    P("play trig.sgt %08lx\n", IDirectMusicPerformance8_PlaySegmentEx(s_pf, (IUnknown *)t, NULL, NULL, 0, 0, NULL, NULL, NULL));
    Sleep(1500);
    initplay("trgA, once trig.sgt has played it", a);
    IDirectMusicPerformance8_CloseDown(s_pf);
    P("done\n");
    return 0;
}
