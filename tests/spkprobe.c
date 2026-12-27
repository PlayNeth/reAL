/* spkprobe - what a dsound.dll sends to each speaker of a quad, 5.1 or 7.1 output, without having one: the dsound.dll next
 * to it is given an output of this program's own (its IMMDevice::Activate answers with an IAudioClient made here, and the
 * system's GetSpeakerConfig with the layout), and every sample it writes there is measured.
 *   spkprobe.exe <quad|51|71>            pink noise from a mono 3D buffer all around, at elevations and distances; then
 *                                        2D buffers of 1, 2, 4, 6 and 8 channels, one channel at a time
 *   spkprobe.exe <stereo|quad|51|71> eax 3D disabled with EAX: what occlusion and the direct path's HF do to a mono, a
 *                                        stereo and a 6-channel 3D buffer; then an EAX 4 reverb loaded either way
 * Each line: the case, then each speaker's level in all, below 500 Hz and above 4 kHz (dB full scale; -200 silence).
 * tools/alchemy-kit's run10.bat runs it under ALchemy; tools/spkcmp.py compares two outputs. */
#include "spkout.h"

static void around(void)
{
    char w[80];
    IDirectSoundBuffer *b = noise(1, 0, 0, DSBCAPS_CTRL3D);
    IDirectSound3DBuffer *d = NULL;
    if (!b) return;
    IDirectSoundBuffer_QueryInterface(b, &IID_IDirectSound3DBuffer, (void **)&d);
    if (!d) return;
    IDirectSoundBuffer_Play(b, 0, 0, DSBPLAY_LOOPING);
    for (int az = 0; az < 360; az += 15) {
        place(d, az, 0, 1);
        snprintf(w, sizeof(w), "3D azimuth %d", az > 180 ? az - 360 : az);
        play(b, w);
    }
    static const int el[] = { 30, 60, 90, -30, -60 };
    for (unsigned k = 0; k < sizeof(el) / sizeof(el[0]); k++) for (int az = 0; az < 360; az += el[k] == 90 ? 360 : 45) {
        place(d, az, el[k], 1);
        snprintf(w, sizeof(w), "3D azimuth %d elevation %d", az > 180 ? az - 360 : az, el[k]);
        play(b, w);
    }
    static const double r[] = { 4, 0.4, 0.2, 0.05, 0 };
    for (unsigned k = 0; k < sizeof(r) / sizeof(r[0]); k++) for (int az = 0; az < 360; az += r[k] == 0 ? 360 : 90) {
        place(d, az, 0, r[k]);
        snprintf(w, sizeof(w), "3D azimuth %d distance %g", az > 180 ? az - 360 : az, r[k]);
        play(b, w);
    }
    place(d, 0, 0, 1);
    IDirectSound3DBuffer_SetMode(d, DS3DMODE_DISABLE, DS3D_IMMEDIATE);
    play(b, "3D disabled");
    IDirectSound3DBuffer_Release(d);
    IDirectSoundBuffer_Release(b);
    static const struct { int n; DWORD mask; } f[] = { { 1, 0 }, { 2, 0 }, { 4, 0x33 }, { 6, 0x3f }, { 6, 0x60f }, { 8, 0x63f }, { 8, 0xff } };
    for (unsigned k = 0; k < sizeof(f) / sizeof(f[0]); k++) for (int c = 0; c < f[k].n; c++) {
        if (!(b = noise(f[k].n, f[k].mask, c, 0))) break;
        snprintf(w, sizeof(w), "2D %d channels (%lx), channel %d", f[k].n, f[k].mask, c);
        play(b, w);
        IDirectSoundBuffer_Release(b);
    }
}

/* EAX 2's buffer properties, as games set them */
DEFINE_GUID(SP_EAX20_BUFFER, 0x0306A6A7, 0xB224, 0x11D2, 0x99, 0xE5, 0x00, 0x00, 0xE8, 0xD8, 0xC7, 0x22);
DEFINE_GUID(SP_EAX20_LISTENER, 0x0306A6A8, 0xB224, 0x11D2, 0x99, 0xE5, 0x00, 0x00, 0xE8, 0xD8, 0xC7, 0x22);
enum { B_DIRECT = 2, B_DIRECTHF, B_ROOM, B_ROOMHF, B_ROLLOFF, B_OBSTRUCTION, B_OBSTRUCTIONLF, B_OCCLUSION, L_ROOM = 2 };
static void eax_disabled(void)
{
    static const struct { int n; DWORD mask; } f[] = { { 1, 0 }, { 2, 0 }, { 6, 0x3f } };
    static const struct { DWORD prop; LONG v; const char *name; } set[] = {
        { 0, 0, "nothing" }, { B_DIRECTHF, -4000, "direct HF -40 dB" }, { B_OBSTRUCTION, -4000, "obstruction -40 dB" },
        { B_OCCLUSION, -4000, "occlusion -40 dB" }, { B_DIRECT, -2000, "direct -20 dB" },
    };
    for (unsigned k = 0; k < sizeof(f) / sizeof(f[0]); k++) {
        IDirectSoundBuffer *b = noise(f[k].n, f[k].mask, -1, DSBCAPS_CTRL3D);
        IDirectSound3DBuffer *d = NULL;
        IKsPropertySet *ks = NULL;
        char w[80];
        if (!b) continue;
        IDirectSoundBuffer_QueryInterface(b, &IID_IDirectSound3DBuffer, (void **)&d);
        IDirectSoundBuffer_QueryInterface(b, &IID_IKsPropertySet, (void **)&ks);
        if (!d || !ks) { P("no 3D or no property set on %d channels\n", f[k].n); continue; }
        LONG room = -10000, r2 = -10000;            /* (the reverb silent: only the direct path is wanted) */
        HRESULT h1 = IKsPropertySet_Set(ks, &SP_EAX20_LISTENER, L_ROOM, NULL, 0, &room, 4);
        HRESULT h2 = IKsPropertySet_Set(ks, &SP_EAX20_BUFFER, B_ROOM, NULL, 0, &r2, 4);
        P("%d channels: the listener's room %08lx, the buffer's %08lx\n", f[k].n, h1, h2);
        for (int off = 0; off < 2; off++) {
            IDirectSound3DBuffer_SetMode(d, off ? DS3DMODE_DISABLE : DS3DMODE_NORMAL, DS3D_IMMEDIATE);
            place(d, 0, 0, 1);
            for (unsigned p = 0; p < sizeof(set) / sizeof(set[0]); p++) {
                HRESULT hr = DS_OK;
                LONG zero = 0;
                if (set[p].prop) hr = IKsPropertySet_Set(ks, &SP_EAX20_BUFFER, set[p].prop, NULL, 0, (void *)&set[p].v, 4);
                snprintf(w, sizeof(w), "%d ch, 3D %s, %s%s", f[k].n, off ? "off" : "on", set[p].name, FAILED(hr) ? " (refused)" : "");
                play(b, w);
                if (set[p].prop) IKsPropertySet_Set(ks, &SP_EAX20_BUFFER, set[p].prop, NULL, 0, &zero, 4);
            }
        }
        IDirectSoundBuffer_Stop(b);
        IKsPropertySet_Release(ks);
        IDirectSound3DBuffer_Release(d);
        IDirectSoundBuffer_Release(b);
    }
}

/* EAX 4: a reverb put in a free slot, by LOADEFFECT and by the slot's ALLPARAMETERS (which leaves its properties zeroed):
 * what it is heard as, and after each property set on it since */
DEFINE_GUID(SP_EAX4_SLOT3,  0xefff08ea, 0xc7d8, 0x44ab, 0x93, 0xad, 0x6d, 0xbd, 0x5f, 0x91, 0x00, 0x64);
DEFINE_GUID(SP_EAX4_SOURCE, 0x1b86b823, 0x22df, 0x4eae, 0x8b, 0x3c, 0x12, 0x78, 0xce, 0x54, 0x42, 0x27);
DEFINE_GUID(SP_EAX4_REVERB, 0x0cf95c8f, 0xa3cc, 0x4849, 0xb0, 0xb6, 0x83, 0x2e, 0xcc, 0x18, 0x22, 0xdf);
enum { SLOT_ALL = 0x10001, SLOT_LOAD, S_DIRECT = 5, S_SENDPARAMS = 23, S_ACTIVE = 27, R_ROOM = 5, R_DECAY = 8, R_REFLECTIONS = 11, R_REVERB = 14,
       R_HFREF = 22, R_LFREF };
static void readback(IKsPropertySet *ks)
{
    DWORD w[28], n = 0;
    memset(w, 0, sizeof(w));
    HRESULT hr = IKsPropertySet_Get(ks, &SP_EAX4_SLOT3, 1, NULL, 0, w, sizeof(w), &n);
    P("   its properties %08lx, %lu bytes:", hr, n);
    for (int i = 0; i < 28; i++) P(" %lx", w[i]);
    P("\n");
}
static void slots(void)
{
    IDirectSoundBuffer *b = noise(1, 0, 0, DSBCAPS_CTRL3D);
    IDirectSound3DBuffer *d = NULL;
    IKsPropertySet *ks = NULL;
    if (!b) return;
    IDirectSoundBuffer_QueryInterface(b, &IID_IDirectSound3DBuffer, (void **)&d);
    IDirectSoundBuffer_QueryInterface(b, &IID_IKsPropertySet, (void **)&ks);
    if (!d || !ks) return;
    place(d, 0, 0, 1);
    const GUID none = { 0 };
    const struct { GUID g; LONG room, hf; } send = { SP_EAX4_SLOT3, 0, 0 };
    const GUID active[2] = { SP_EAX4_SLOT3, { 0 } };
    const LONG off = -10000;
#define SET(set, id, v) IKsPropertySet_Set(ks, &(set), id, NULL, 0, (void *)&(v), sizeof(v))
    for (int all = 0; all < 2; all++) {
        const struct { GUID g; LONG volume, lock; DWORD flags; } sp = { SP_EAX4_REVERB, 0, 1, 1 };
        P("slot 3 emptied %08lx\n", SET(SP_EAX4_SLOT3, SLOT_LOAD, none));
        if (all) P("a reverb by ALLPARAMETERS %08lx\n", SET(SP_EAX4_SLOT3, SLOT_ALL, sp));
        else P("a reverb by LOADEFFECT %08lx\n", SET(SP_EAX4_SLOT3, SLOT_LOAD, SP_EAX4_REVERB));
        P("source: active %08lx, send %08lx, direct off %08lx\n", SET(SP_EAX4_SOURCE, S_ACTIVE, active),
          SET(SP_EAX4_SOURCE, S_SENDPARAMS, send), SET(SP_EAX4_SOURCE, S_DIRECT, off));
        readback(ks);
        IDirectSoundBuffer_Play(b, 0, 0, DSBPLAY_LOOPING);
        Sleep(1500);
        play(b, all ? "reverb by ALLPARAMETERS" : "reverb by LOADEFFECT");
        static const struct { DWORD id; int f; float fv; LONG iv; const char *name; } set[] = {
            { R_ROOM, 0, 0, -600, "room -600" }, { R_DECAY, 1, 1.5f, 0, "decay 1.5" }, { R_REFLECTIONS, 0, 0, -1000, "reflections -1000" },
            { R_REVERB, 0, 0, 200, "reverb 200" }, { R_HFREF, 1, 5000, 0, "HF reference 5000" }, { R_LFREF, 1, 250, 0, "LF reference 250" },
        };
        for (unsigned k = 0; k < sizeof(set) / sizeof(set[0]); k++) {
            char w[80];
            HRESULT hr = set[k].f ? SET(SP_EAX4_SLOT3, set[k].id, set[k].fv) : SET(SP_EAX4_SLOT3, set[k].id, set[k].iv);
            Sleep(1200);
            snprintf(w, sizeof(w), "  then %s%s", set[k].name, FAILED(hr) ? " (refused)" : "");
            play(b, w);
        }
        readback(ks);
        IDirectSoundBuffer_Stop(b);
        Sleep(300);
    }
}

int main(int argc, char **argv)
{
    if (argc < 2 || !layout(argv[1])) { P("spkprobe <stereo|quad|51|71> [eax]\n"); return 2; }
    P("spkprobe %s\n", argv[1]);
    if (!begin(300)) return 1;
    DWORD sc = 0;
    IDirectSound8_GetSpeakerConfig(s_ds, &sc);
    P("speaker config %08lx\n", sc);
    DSBUFFERDESC pd = { sizeof(pd), DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D, 0, 0, NULL, { 0 } };
    IDirectSoundBuffer *prim = NULL;
    IDirectSound8_CreateSoundBuffer(s_ds, &pd, &prim, NULL);
    if (argc > 2 && !strcmp(argv[2], "eax")) { eax_disabled(); slots(); } else around();
    P("END\n");
    ExitProcess(0);
}
