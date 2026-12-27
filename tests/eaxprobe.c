/* eaxprobe - EAX as it is heard: what a dsound.dll plays for each property, through an output of this program's own
 * (spkout.h), so that ALchemy's and reAL's can be compared case by case (tools/spkcmp.py).
 *   eaxprobe.exe <part> [stereo|phones|mono|surround|quad|51|51side|71|71wide] [the output's rate]
 *     eax2 | eax3 | eax4  a source's properties, distance and cone: the direct path alone, then the reverb alone
 *     env1 | env2 | env3  every environment: a burst of noise, then the reverb 0.3, 0.5, 0.75, 1, 1.25 and 1.5 s after it began
 *     more2 | more3       the reverb properties env2 and env3 leave out
 *     kinds               which buffers are heard in the reverb: 2D and 3D, channels, software and hardware
 *     glide               a tone as EAX's properties change every 10 ms, and as the room does
 *     fx                  EAX 4's effects in a slot: noise by octaves, a tone's two strongest frequencies, a click's echoes
 *     slots               EAX 4's sends, slot volumes, the context and the primary slot
 *     doppler             a tone's frequency as sounds and the listener move, and at other rates
 *     mix                 volumes, pan, 3D volume; many sounds at once
 *     steps               how long a change of level takes to be heard, and what a sound's start and end look like
 * Each part is one process: the EAX version a game used first counts for the rest.  tools/alchemy-kit's run11.bat and run12.bat run it. */
#define CAPTURE (9 * RATE)
#include "spkout.h"
#include "spkmore.h"

DEFINE_GUID(E1L, 0x4a4e6fc1, 0xc341, 0x11d1, 0xb7, 0x3a, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00);
DEFINE_GUID(E1B, 0x4a4e6fc0, 0xc341, 0x11d1, 0xb7, 0x3a, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00);
DEFINE_GUID(E2L, 0x0306a6a8, 0xb224, 0x11d2, 0x99, 0xe5, 0x00, 0x00, 0xe8, 0xd8, 0xc7, 0x22);
DEFINE_GUID(E2B, 0x0306a6a7, 0xb224, 0x11d2, 0x99, 0xe5, 0x00, 0x00, 0xe8, 0xd8, 0xc7, 0x22);
DEFINE_GUID(E3L, 0xa8fa6882, 0xb476, 0x11d3, 0xbd, 0xb9, 0x00, 0xc0, 0xf0, 0x2d, 0xdf, 0x87);
DEFINE_GUID(E3B, 0xa8fa6881, 0xb476, 0x11d3, 0xbd, 0xb9, 0x00, 0xc0, 0xf0, 0x2d, 0xdf, 0x87);
DEFINE_GUID(E4C, 0x1d4870ad, 0x0def, 0x43c0, 0xa4, 0x0c, 0x52, 0x36, 0x32, 0x29, 0x63, 0x42);
DEFINE_GUID(E4S, 0x1b86b823, 0x22df, 0x4eae, 0x8b, 0x3c, 0x12, 0x78, 0xce, 0x54, 0x42, 0x27);
static const GUID SLOT[4] = {
    { 0xc4d79f1e, 0xf1ac, 0x436b, { 0xa8, 0x1d, 0xa7, 0x38, 0xe7, 0x04, 0x54, 0x69 } },
    { 0x08c00e96, 0x74be, 0x4491, { 0x93, 0xaa, 0xe8, 0xad, 0x35, 0xa4, 0x91, 0x17 } },
    { 0x1d433b88, 0xf0f6, 0x4637, { 0x91, 0x9f, 0x60, 0xe7, 0xe0, 0x6b, 0x5e, 0xdd } },
    { 0xefff08ea, 0xc7d8, 0x44ab, { 0x93, 0xad, 0x6d, 0xbd, 0x5f, 0x91, 0x00, 0x64 } },
};
static const GUID FX_REVERB = { 0x0cf95c8f, 0xa3cc, 0x4849, { 0xb0, 0xb6, 0x83, 0x2e, 0xcc, 0x18, 0x22, 0xdf } };

/* (a case's name, with what is added to it, has 44 characters: spkcmp.py's column) */

static IDirectSound3DListener *s_l;
static HRESULT set(snd *s, const GUID *g, DWORD id, const void *v, DWORD n) { return IKsPropertySet_Set(s->ks, g, id, NULL, 0, (void *)v, n); }
static HRESULT seti(snd *s, const GUID *g, DWORD id, LONG v) { return set(s, g, id, &v, 4); }
static HRESULT setf(snd *s, const GUID *g, DWORD id, float v) { return set(s, g, id, &v, 4); }

/* a sound played once from its beginning; six windows, in ms after it is first heard, on two lines */
static void shot(snd *s, const char *what, const int at[6], int width, int seconds10)
{
    char w[64];
    double v[MAXCH][3];
    IDirectSoundBuffer_Stop(s->b);
    IDirectSoundBuffer_SetCurrentPosition(s->b, 0);
    capture((UINT32)(s_rate / 10 * seconds10));
    Sleep(20);
    IDirectSoundBuffer_Play(s->b, 0, 0, 0);
    snprintf(w, sizeof(w), "%s, %d-%d", what, at[0], at[2]);
    captured(w);
    UINT32 on = 0;
    for (; on < o.capn; on++) { int c = 0; while (c < s_ch && fabsf(o.cap[on][c]) < 3e-4f) c++; if (c < s_ch) break; }
    for (int half = 0; half < 2; half++) {
        for (int c = 0; c < s_ch; c++) for (int k = 0; k < 3; k++) {
            double sum = 0;
            const UINT32 a = on + (UINT32)(at[3 * half + k] * (s_rate / 1000.0)), n = (UINT32)(width * (s_rate / 1000.0));
            for (UINT32 i = a; i < a + n && i < o.capn; i++) sum += (double)o.cap[i][c] * o.cap[i][c];
            v[c][k] = a + n <= o.capn ? db(sum / n) : -200;
        }
        if (half) { snprintf(w, sizeof(w), "%s, %d-%d", what, at[3], at[5]); P("%-44s", w); }
        line(v);
    }
}

/* ------------------------------------------------------------------ sources */
/* a case: a name, and what is set first: b<id>=<integer> or b<id>~<real> on the source, l the same on the listener (EAX 4: slot
 * 0's reverb), c on EAX 4's context; d distance (the minimum is 1), a azimuth, r DirectSound3D's rolloff, m the maximum
 * distance, o a cone facing away (its level outside, mB) */
typedef struct { const char *name, *set; } tcase;
static const tcase k_eax2[] = {
    { "nothing", "" }, { "direct -10", "b2=-1000" }, { "direct HF -20", "b3=-2000" }, { "direct HF -100", "b3=-10000" },
    { "room -10", "b4=-1000" }, { "room HF -20", "b5=-2000" }, { "room HF -100", "b5=-10000" },
    { "obstruction -40", "b7=-4000" }, { "obstruction -40, LF 0.5", "b7=-4000 b8~0.5" }, { "obstruction -40, LF 1", "b7=-4000 b8~1" },
    { "occlusion -40", "b9=-4000" }, { "occlusion -40, LF 0", "b9=-4000 b10~0" }, { "occlusion -40, LF 0.7", "b9=-4000 b10~0.7" },
    { "occlusion -40, LF 1", "b9=-4000 b10~1" }, { "occlusion -40, room 0", "b9=-4000 b11~0" }, { "occlusion -40, room 1", "b9=-4000 b11~1" },
    { "occlusion -20, room 3", "b9=-2000 b11~3" }, { "obstruction -20, occlusion -20", "b7=-2000 b9=-2000" },
    { "obstruction -20, direct HF -20", "b7=-2000 b3=-2000" }, { "listener room HF -20", "l3=-2000" },
    { "distance 4", "d4" }, { "distance 16", "d16" }, { "distance 16, no rolloff", "d16 r0" }, { "distance 16, rolloff 0.3", "d16 r0.3" },
    { "distance 100", "d100" }, { "distance 100, maximum 10", "d100 m10" }, { "distance 0.5", "d0.5" },
    { "distance 16, room rolloff 1", "d16 l4~1" }, { "distance 16, source's room rolloff 1", "d16 b6~1" },
    { "distance 16, both room rolloffs 1", "d16 l4~1 b6~1" }, { "distance 16, no automatic", "d16 b14=0" },
    { "distance 16, room automatic only", "d16 b14=2" }, { "distance 16, room HF automatic only", "d16 b14=4" },
    { "distance 16, decay 5", "d16 l5~5" }, { "distance 100, decay HF 0.2", "d100 l6~0.2" },
    { "distance 100, air 10", "d100 b13~10" }, { "distance 100, air 1, listener -10 dB", "d100 b13~1 l14~-10" },
    { "distance 30, air 5, rolloff 2", "d30 b13~5 r2" },
    { "facing away, -20", "o-2000" }, { "facing away, -20, HF -40", "o-2000 b12=-4000" }, { "facing away, -100", "o-10000" },
    { "facing away, HF -40, no automatic", "o-2000 b12=-4000 b14=0" }, { "facing away, distance 16", "o-2000 d16" },
    { "facing away, occlusion -20", "o-1000 b9=-2000 b12=-1000" }, { "to the right", "a90" }, { "behind", "a180" },
    { "to the right, occlusion -40", "a90 b9=-4000" },
};
static const tcase k_eax3[] = {
    { "nothing", "" }, { "direct -10", "b5=-1000" }, { "direct +10, obstruction -40", "b5=1000 b9=-4000" }, { "direct HF -20", "b6=-2000" },
    { "room -10", "b7=-1000" }, { "room +10, occlusion -40", "b7=1000 b11=-4000" }, { "room HF -20", "b8=-2000" },
    { "direct HF -100", "b6=-10000" }, { "room HF -100", "b8=-10000" }, { "obstruction -100, LF 0", "b9=-10000 b10~0" },
    { "obstruction -40", "b9=-4000" }, { "obstruction -40, LF 0.5", "b9=-4000 b10~0.5" }, { "obstruction -40, LF 1", "b9=-4000 b10~1" },
    { "occlusion -40", "b11=-4000" }, { "occlusion -40, LF 0", "b11=-4000 b12~0" }, { "occlusion -40, LF 0.7", "b11=-4000 b12~0.7" },
    { "occlusion -40, LF 1", "b11=-4000 b12~1" }, { "occlusion -40, room 0", "b11=-4000 b13~0" }, { "occlusion -20, room 3", "b11=-2000 b13~3" },
    { "occlusion -20, direct 0", "b11=-2000 b14~0" }, { "occlusion -20, direct 3", "b11=-2000 b14~3" },
    { "exclusion -40", "b15=-4000" }, { "exclusion -40, LF 0", "b15=-4000 b16~0" }, { "exclusion -40, LF 0.5", "b15=-4000 b16~0.5" },
    { "obstruction, occlusion, exclusion -20", "b9=-2000 b11=-2000 b15=-2000" }, { "obstruction -20, direct HF -20", "b9=-2000 b6=-2000" },
    { "F.E.A.R.'s: -22.4, LF 0.1", "b11=-2239 b12~0.1" }, { "F.E.A.R.'s: -28, LF 0.5", "b11=-2800 b12~0.5" },
    { "room HF -20 (listener's)", "l6=-2000" }, { "room LF -20 (listener's)", "l7=-2000" },
    { "HF reference 1000, occlusion -40", "l22~1000 b11=-4000" }, { "HF reference 1000, room HF -20", "l22~1000 b8=-2000" },
    { "HF reference 1000, direct HF -20", "l22~1000 b6=-2000" }, { "HF reference 15000, occlusion -40", "l22~15000 b11=-4000" },
    { "distance 4", "d4" }, { "distance 16", "d16" }, { "distance 16, no rolloff", "d16 r0" }, { "distance 100", "d100" },
    { "distance 16, no rolloff, source's 1", "d16 r0 b19~1" }, { "distance 16, source's rolloff 1", "d16 b19~1" },
    { "distance 100, maximum 10", "d100 m10" }, { "distance 0.5", "d0.5" },
    { "distance 16, room rolloff 1", "d16 l24~1" }, { "distance 16, source's room rolloff 1", "d16 b20~1" },
    { "distance 16, no automatic", "d16 b22=0" }, { "distance 16, room automatic only", "d16 b22=2" },
    { "distance 16, room HF automatic only", "d16 b22=4" }, { "distance 16, decay 5", "d16 l8~5" },
    { "distance 100, decay HF 0.2", "d100 l9~0.2" }, { "distance 100, air 10", "d100 b21~10" },
    { "distance 100, air 1, listener -10 dB", "d100 b21~1 l21~-10" }, { "distance 30, air 5, rolloff 2", "d30 b21~5 r2" },
    { "facing away, -20", "o-2000" }, { "facing away, -20, HF -40", "o-2000 b17=-4000" }, { "facing away, -100", "o-10000" },
    { "facing away, HF -40, no automatic", "o-2000 b17=-4000 b22=0" }, { "facing away, distance 16", "o-2000 d16" },
    { "facing away, occlusion -20", "o-1000 b11=-2000 b17=-1000" }, { "to the right", "a90" }, { "behind", "a180" },
    { "to the right, occlusion -40", "a90 b11=-4000" }, { "reverb panned right", "l16>1" }, { "reflections panned right", "l13>1" },
};
static const tcase k_eax4[] = {        /* (after EAX 3's) */
    { "context HF reference 1000, occlusion -40", "c5~1000 b11=-4000" }, { "context air -10, distance 100, air 1", "c4~-10 d100 b21~1" },
    { "context distance factor 0.1, distance 16", "c3~0.1 d16" }, { "context distance factor 5, distance 16", "c3~5 d16" },
};
static HRESULT apply(snd *s, int ver, const char *t)
{
    const GUID *gb = ver == 2 ? &E2B : ver == 3 ? &E3B : &E4S, *gl = ver == 2 ? &E2L : ver == 3 ? &E3L : &SLOT[0];
    double dist = 1, az = 0;
    HRESULT bad = S_OK;
    for (; *t; t += *t == ' ') {
        char kind = *t++, *e;
        HRESULT hr = S_OK;
        if (strchr("blc", kind)) {
            const GUID *g = kind == 'b' ? gb : kind == 'l' ? gl : &E4C;
            const DWORD id = strtoul(t, &e, 10);
            const char how = *e;
            const double v = strtod(e + 1, &e);
            const float vec[3] = { (float)v, 0, 0 };
            hr = how == '=' ? seti(s, g, id, (LONG)v) : how == '~' ? setf(s, g, id, (float)v) : set(s, g, id, vec, 12);
        } else {
            const double v = strtod(t, &e);
            if (kind == 'd') dist = v;
            else if (kind == 'a') az = v;
            else if (kind == 'r') hr = IDirectSound3DListener_SetRolloffFactor(s_l, (float)v, DS3D_IMMEDIATE);
            else if (kind == 'm') hr = IDirectSound3DBuffer_SetMaxDistance(s->d, (float)v, DS3D_IMMEDIATE);
            else if (kind == 'o') {
                IDirectSound3DBuffer_SetConeAngles(s->d, 60, 90, DS3D_IMMEDIATE);
                IDirectSound3DBuffer_SetConeOrientation(s->d, 0, 0, 1, DS3D_IMMEDIATE);
                hr = IDirectSound3DBuffer_SetConeOutsideVolume(s->d, (LONG)v, DS3D_IMMEDIATE);
            }
        }
        if (FAILED(hr)) bad = hr;
        t = e;
    }
    place(s->d, az, 0, dist);
    return bad;
}
static void source_cases(int ver)
{
    static BYTE pb[128], pl[128];
    DWORD nb = 0, nl = 0;
    snd s = sound(NOISE, 0, DSBCAPS_CTRL3D);
    const GUID *gb = ver == 2 ? &E2B : ver == 3 ? &E3B : &E4S, *gl = ver == 2 ? &E2L : ver == 3 ? &E3L : &SLOT[0];
    const DWORD room = ver == 2 ? 2 : 5, decay = ver == 2 ? 5 : 8, direct = ver == 2 ? 2 : 5, sb = ver == 2 ? 0x34 : 0x48, sl = ver == 2 ? 0x38 : 0x70;
    /* (a Set first: ALchemy takes the version from it) */
    HRESULT h0 = seti(&s, gl, room, 0), h1 = IKsPropertySet_Get(s.ks, gb, 1, NULL, 0, pb, sb, &nb), h2 = IKsPropertySet_Get(s.ks, gl, 1, NULL, 0, pl, sl, &nl);
    P("room %08lx, source %08lx %lu bytes:", h0, h1, nb);
    for (DWORD i = 0; i < sb / 4; i++) P(" %lx", ((DWORD *)pb)[i]);
    P("\nlistener %08lx %lu bytes:", h2, nl);
    for (DWORD i = 0; i < sl / 4; i++) P(" %lx", ((DWORD *)pl)[i]);
    P("\n");
    DWORD ctx[7], nc = 0;
    if (ver == 4) { h0 = IKsPropertySet_Get(s.ks, &E4C, 1, NULL, 0, ctx, sizeof(ctx), &nc); P("context %08lx %lu bytes\n", h0, nc); }
    IDirectSoundBuffer_Play(s.b, 0, 0, DSBPLAY_LOOPING);
    const tcase *t = ver == 2 ? k_eax2 : k_eax3;
    const int n3 = (int)(ver == 2 ? sizeof(k_eax2) / sizeof(*k_eax2) : sizeof(k_eax3) / sizeof(*k_eax3)), n4 = ver == 4 ? (int)(sizeof(k_eax4) / sizeof(*k_eax4)) : 0;
    for (int wet = 0; wet < 2; wet++) for (int k = 0; k < n3 + n4; k++) {
        const tcase *c = k < n3 ? &t[k] : &k_eax4[k - n3];
        char w[80];
        set(&s, gl, 1, pl, sl);
        if (ver == 4) set(&s, &E4C, 1, ctx, sizeof(ctx));
        set(&s, gb, 1, pb, sb);
        IDirectSound3DListener_SetRolloffFactor(s_l, 1, DS3D_IMMEDIATE);
        IDirectSound3DBuffer_SetMaxDistance(s.d, 1e9f, DS3D_IMMEDIATE);
        IDirectSound3DBuffer_SetConeAngles(s.d, 360, 360, DS3D_IMMEDIATE);
        IDirectSound3DBuffer_SetConeOutsideVolume(s.d, 0, DS3D_IMMEDIATE);
        seti(&s, gl, room, wet ? 0 : -10000);
        setf(&s, gl, decay, 0.3f);              /* (soon steady) */
        if (wet) seti(&s, gb, direct, -10000);
        HRESULT hr = apply(&s, ver, c->set);
        Sleep(wet ? strstr(c->set, "l5~5") || strstr(c->set, "l8~5") ? 3000 : 900 : k ? 250 : 1500);
        snprintf(w, sizeof(w), "%s%s%s", wet ? "R " : "D ", c->name, FAILED(hr) ? " (refused)" : "");
        measure(w);
        if (wet && (strstr(c->set, "l5~5") || strstr(c->set, "l8~5"))) {        /* (its reverb gone before the next) */
            setf(&s, gl, decay, 0.3f);
            Sleep(5000);
        }
    }
    drop(&s);
}

/* ------------------------------------------------------------------ environments */
static void environments(int ver)
{
    /* (a room that rings longer than the wait is still heard when the next one's sound starts, and may start its windows
     * early: 11, 24 and 25 after long ones, a click after a decay of 4 s) */
    static const int at[6] = { 300, 500, 750, 1000, 1250, 1450 }, near_[6] = { 0, 10, 25, 50, 90, 150 };
    snd s = sound(BURST, 0, DSBCAPS_CTRL3D), k = sound(CLICK, 0, DSBCAPS_CTRL3D);
    char w[64];
    for (LONG e = 0; e < 26; e++) {
        HRESULT hr = ver == 1 ? seti(&s, &E1L, 1, e) : ver == 2 ? seti(&s, &E2L, 11, e) : seti(&s, &E3L, 2, e);
        if (ver == 1) { setf(&s, &E1B, 0, 1); setf(&k, &E1B, 0, 1); }
        Sleep(700);
        snprintf(w, sizeof(w), "environment %ld%s", e, FAILED(hr) ? " (refused)" : "");
        shot(&s, w, at, 50, 18);
        if (e % 5 == 0) { Sleep(e == 25 ? 12000 : 3000); snprintf(w, sizeof(w), "environment %ld, a click", e); shot(&k, w, near_, 10, 6); }
    }
    if (ver == 1) {
        static const float mix[] = { 0, 0.25f, 0.5f, 1, -1 };
        seti(&s, &E1L, 1, 5);
        for (int m = 0; m < 5; m++) {
            setf(&s, &E1B, 0, mix[m]); Sleep(1500);
            snprintf(w, sizeof(w), "reverb mix %g", mix[m]);
            shot(&s, w, at, 50, 18);
        }
        setf(&s, &E1B, 0, -1); place(s.d, 0, 0, 20); Sleep(1500);
        shot(&s, "reverb mix -1, distance 20", at, 50, 18);
        setf(&s, &E1B, 0, 1); Sleep(1500);
        shot(&s, "reverb mix 1, distance 20", at, 50, 18);
        place(s.d, 0, 0, 1);
        setf(&s, &E1L, 2, 0.2f); Sleep(1500); shot(&s, "volume 0.2", at, 50, 18);
        setf(&s, &E1L, 3, 0.4f); Sleep(1500); shot(&s, "decay 0.4", at, 50, 18);
        setf(&s, &E1L, 4, 2.0f); Sleep(1500); shot(&s, "damping 2", at, 50, 18);
    } else {
        /* the size, with what it scales, and the shape of the reverb */
        static const struct { const char *name; int id2, id3; float v; } g[] = {
            { "size 2", 12, 3, 2 }, { "size 50", 12, 3, 50 }, { "diffusion 0", 13, 4, 0 }, { "decay 4", 5, 8, 4 }, { "decay HF 0.1", 6, 9, 0.1f },
            { "decay HF 2", 6, 9, 2 }, { "reflections delay 0.2", 8, 12, 0.2f }, { "reverb delay 0.1", 10, 15, 0.1f },
            { "decay LF 0.2", 0, 10, 0.2f }, { "echo 0.15, depth 1", 0, 18, 1 }, { "modulation depth 1", 0, 20, 1 }, { "HF reference 1500", 0, 22, 1500 },
            { "LF reference 800, decay LF 0.2", 0, 23, 800 },
        };
        for (int i = 0; i < 13; i++) {
            const int id = ver == 2 ? g[i].id2 : g[i].id3;
            if (!id) continue;
            if (ver == 2) seti(&s, &E2L, 11, 5); else seti(&s, &E3L, 2, 5);
            if (ver == 3 && id == 23) setf(&s, &E3L, 10, 0.2f);
            if (ver == 3 && id == 22) setf(&s, &E3L, 9, 0.3f);
            HRESULT hr = setf(&s, ver == 2 ? &E2L : &E3L, (DWORD)id, g[i].v);
            Sleep(i && g[i - 1].v == 4 ? 3500 : 1500);
            snprintf(w, sizeof(w), "5: %s%s", g[i].name, FAILED(hr) ? " (refused)" : "");
            shot(&s, w, at, 50, 18);
            if (id == 12 || id == 8 || id == 15 || id == 10 || id == 4 || id == 13 || id == 18) {
                Sleep(1500); snprintf(w, sizeof(w), "5: %s, click", g[i].name); shot(&k, w, near_, 10, 6);
            }
        }
    }
    drop(&s); drop(&k);
}

/* room 5 with one or two properties changed: the same syntax as a source's case, l alone */
static void more(int ver)
{
    static const tcase t2[] = {
        { "nothing", "" }, { "room -30", "l2=-3000" }, { "room HF -30", "l3=-3000" }, { "reflections +10", "l7=1000" }, { "reflections -100", "l7=-10000" },
        { "reverb +10", "l9=1000" }, { "reverb -100", "l9=-10000" }, { "both -100", "l7=-10000 l9=-10000" }, { "flags 0, size 50", "l15=0 l12~50" },
        { "flags 0, size 2", "l15=0 l12~2" }, { "no HF limit, air -10", "l15=31 l14~-10" }, { "HF limit, air -10", "l15=63 l14~-10" },
        { "decay 0.1", "l5~0.1" }, { "decay 20", "l5~20" }, { "reflections delay 0", "l8~0" }, { "reverb delay 0", "l10~0" }, { "size 1", "l12~1" }, { "size 100", "l12~100" },
        { "diffusion 0.5", "l13~0.5" }, { "decay HF 0.5, decay 5", "l5~5 l6~0.5" },
    };
    static const tcase t3[] = {
        { "nothing", "" }, { "room -30", "l5=-3000" }, { "room HF -30", "l6=-3000" }, { "room LF -30", "l7=-3000" }, { "reflections +10", "l11=1000" },
        { "reflections -100", "l11=-10000" }, { "reverb +10", "l14=1000" }, { "reverb -100", "l14=-10000" }, { "both -100", "l11=-10000 l14=-10000" },
        { "reflections right", "l13>1" }, { "reflections half right", "l13>0.5" }, { "reflections left", "l13>-1" }, { "reverb right", "l16>1" },
        { "reverb half right", "l16>0.5" }, { "both left", "l13>-1 l16>-1" }, { "echo 0.075, depth 1", "l17~0.075 l18~1" }, { "echo 0.25, depth 0.5", "l17~0.25 l18~0.5" },
        { "modulation 0.04, depth 1", "l19~0.04 l20~1" }, { "modulation 4, depth 0.5", "l19~4 l20~0.5" }, { "flags 0, size 50", "l25=0 l3~50" },
        { "flags 0, size 2", "l25=0 l3~2" }, { "no HF limit, air -10", "l25=31 l21~-10" }, { "HF limit, air -10", "l25=63 l21~-10" }, { "decay LF 2", "l10~2" },
        { "decay 0.1", "l8~0.1" }, { "decay 20", "l8~20" }, { "reflections delay 0", "l12~0" }, { "reverb delay 0", "l15~0" }, { "size 1", "l3~1" },
        { "size 100", "l3~100" }, { "diffusion 0.5", "l4~0.5" }, { "HF reference 20000", "l22~20000 l9~0.3" }, { "LF reference 20", "l23~20 l10~0.2" },
    };
    static const int at[6] = { 300, 500, 750, 1000, 1250, 1450 }, near_[6] = { 0, 20, 40, 70, 110, 160 };
    const tcase *t = ver == 2 ? t2 : t3;
    const int n = (int)(ver == 2 ? sizeof(t2) / sizeof(*t2) : sizeof(t3) / sizeof(*t3));
    const GUID *g = ver == 2 ? &E2L : &E3L, *gb = ver == 2 ? &E2B : &E3B;
    const DWORD env = ver == 2 ? 11 : 2, decay = ver == 2 ? 5 : 8, direct = ver == 2 ? 2 : 5;
    snd s = sound(BURST, 0, DSBCAPS_CTRL3D);
    char w[64];
    for (int k = 0; k < n; k++) {
        /* (the room before made short first, so that nothing of it is left) */
        setf(&s, g, decay, 0.1f); Sleep(1500);
        seti(&s, g, env, 5);
        seti(&s, gb, direct, -10000);
        const HRESULT hr = apply(&s, ver, t[k].set);
        Sleep(700);
        snprintf(w, sizeof(w), "5: %s%s", t[k].name, FAILED(hr) ? " (refused)" : "");
        shot(&s, w, at, 50, 18);
        snprintf(w, sizeof(w), "5: %s, begins", t[k].name);
        setf(&s, g, decay, 0.1f); Sleep(1500);
        seti(&s, g, env, 5); apply(&s, ver, t[k].set); Sleep(700);
        shot(&s, w, near_, 20, 6);
    }
    drop(&s);
}
static void kinds(void)
{
    static const struct { const char *name; DWORD flags; int ch; DWORD rate; int bits, off; } k[] = {
        { "2D mono", 0, 1, RATE, 16, 0 }, { "2D stereo", 0, 2, RATE, 16, 0 }, { "3D mono", DSBCAPS_CTRL3D, 1, RATE, 16, 0 },
        { "3D stereo", DSBCAPS_CTRL3D, 2, RATE, 16, 0 }, { "3D mono, 11025/8", DSBCAPS_CTRL3D, 1, 11025, 8, 0 },
        { "3D mono, 3D off", DSBCAPS_CTRL3D, 1, RATE, 16, 1 }, { "3D stereo, 3D off", DSBCAPS_CTRL3D, 2, RATE, 16, 1 },
        { "3D mono, relative", DSBCAPS_CTRL3D, 1, RATE, 16, 2 },
    };
    char w[64];
    HRESULT hr;
    snd l = sound(NOISE, 0, DSBCAPS_CTRL3D);
    for (int ver = 1; ver < 4; ver++) {
        if (ver == 1) seti(&l, &E1L, 1, 5); else if (ver == 2) seti(&l, &E2L, 11, 5); else seti(&l, &E3L, 2, 5);
        for (unsigned i = 0; i < sizeof(k) / sizeof(*k); i++) for (int quiet = 0; quiet < 2; quiet++) {
            snd s = sound_as(NOISE, 0, k[i].flags, k[i].rate, k[i].ch, k[i].bits, k[i].rate / 4, 0, &hr);
            if (!s.b) { P("%s: not made, %08lx\n", k[i].name, hr); continue; }
            if (s.d && k[i].off) IDirectSound3DBuffer_SetMode(s.d, k[i].off == 1 ? DS3DMODE_DISABLE : DS3DMODE_HEADRELATIVE, DS3D_IMMEDIATE);
            if (s.d) place(s.d, 45, 0, 2);
            if (quiet) {                /* (the reverb alone, where the version has a way to it) */
                if (!s.ks || ver == 1) { drop(&s); continue; }
                seti(&s, ver == 2 ? &E2B : &E3B, ver == 2 ? 2 : 5, -10000);
            }
            IDirectSoundBuffer_Play(s.b, 0, 0, DSBPLAY_LOOPING);
            Sleep(3500);
            snprintf(w, sizeof(w), "EAX %d, %s%s", ver, k[i].name, quiet ? ", wet" : "");
            octaves(w);
            drop(&s);
            Sleep(2500);
        }
    }
    drop(&l);
}
static volatile LONG s_stop;
static int s_what;
static DWORD WINAPI changer(LPVOID p)
{
    snd *s = p;
    LARGE_INTEGER f, t0, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t0);
    timeBeginPeriod(1);
    for (int n = 0; !s_stop; n++) {
        const double every = s_what >= 7 ? 0.5 : 0.01;
        for (;;) { QueryPerformanceCounter(&t); if ((double)(t.QuadPart - t0.QuadPart) / f.QuadPart >= n * every || s_stop) break; Sleep(1); }
        const double tri = fabs(fmod((double)(t.QuadPart - t0.QuadPart) / f.QuadPart, 2.0) - 1.0);
        switch (s_what) {
        case 0: seti(s, &E3B, 11, (LONG)(-4000 * tri)); break;
        case 1: seti(s, &E3B, 9, (LONG)(-4000 * tri)); break;
        case 2: seti(s, &E3B, 6, (LONG)(-6000 * tri)); break;
        case 3: seti(s, &E3B, 5, (LONG)(-3000 * tri)); break;
        case 4: seti(s, &E3B, 7, (LONG)(-3000 * tri)); break;
        case 5: seti(s, &E3L, 5, (LONG)(-3000 * tri)); break;
        case 6: setf(s, &E3L, 8, (float)(1 + 2 * tri)); break;
        case 7: seti(s, &E3L, 2, n & 1 ? 5 : 6); break;
        case 8: seti(s, &E3L, 2, n & 1 ? 5 : 0); break;
        }
    }
    timeEndPeriod(1);
    return 0;
}
static void glide(void)
{
    static const char *name[] = { "still", "occlusion 0 to -40", "obstruction 0 to -40", "direct HF 0 to -60", "direct 0 to -30", "room 0 to -30", "the listener's room 0 to -30",
                                  "decay 1 to 3", "rooms 5 and 6 in turn", "rooms 5 and 0 in turn" };
    static const double hz[] = { 200, 1000, 5000 };
    char w[64];
    for (int f = 0; f < 3; f++) for (int k = 0; k < 10; k++) for (int wet = 0; wet < 2; wet++) {
        snd s = sound(TONE, hz[f], DSBCAPS_CTRL3D);
        if (wet ? k == 4 : k > 4) { drop(&s); continue; }
        seti(&s, &E3L, 2, 5);
        seti(&s, &E3L, 5, wet ? 0 : -10000);
        if (wet) seti(&s, &E3B, 5, -10000);
        IDirectSoundBuffer_Play(s.b, 0, 0, DSBPLAY_LOOPING);
        s_what = k - 1; s_stop = 0;
        Sleep(1200);
        HANDLE h = k ? CreateThread(NULL, 0, changer, &s, 0, NULL) : NULL;
        Sleep(600);
        snprintf(w, sizeof(w), "%g Hz%s, %s", hz[f], wet ? ", wet" : "", name[k]);
        clean(w);
        s_stop = 1;
        if (h) { WaitForSingleObject(h, 2000); CloseHandle(h); }
        drop(&s);
        Sleep(300);
    }
}

/* ------------------------------------------------------------------ EAX 4's effects and slots */
static void send_to(snd *s, int a, int b)       /* the source to slots a and b alone, nothing direct */
{
    GUID act[2] = { { 0 }, { 0 } };
    act[0] = SLOT[a];
    if (b >= 0) act[1] = SLOT[b];
    const LONG off = -10000;
    set(s, &E4S, 27, act, sizeof(act));
    for (int k = 0; k < (b >= 0 ? 2 : 1); k++) {
        const struct { GUID g; LONG room, hf; } snd_ = { SLOT[k ? b : a], 0, 0 };
        set(s, &E4S, 23, &snd_, sizeof(snd_));
    }
    set(s, &E4S, 5, &off, 4);
}
static void effects(void)
{
    static const struct { const char *name; GUID g; struct { const char *name, *set; } v[5]; } fx[] = {
        { "AGC compressor", { 0xbfb7a01e, 0x7825, 0x4039, { 0x92, 0x7f, 0x03, 0xaa, 0xbd, 0xa0, 0xc5, 0x60 } }, { { "", "" }, { "off", "2=0" } } },
        { "autowah", { 0xec3130c0, 0xac7a, 0x11d2, { 0x88, 0xdd, 0, 0xa0, 0x24, 0xd1, 0x3c, 0xe1 } }, { { "", "" }, { "resonance 600, peak -9000", "4=600 5=-9000" }, { "attack 1", "2~1" } } },
        { "chorus", { 0xde6d6fe0, 0xac79, 0x11d2, { 0x88, 0xdd, 0, 0xa0, 0x24, 0xd1, 0x3c, 0xe1 } }, { { "", "" }, { "rate 8, depth 1", "4~8 5~1" }, { "feedback 0.9, delay 0.002", "6~0.9 7~0.002" }, { "square, phase 0", "2=0 3=0 5~0.5" } } },
        { "distortion", { 0x975a4ce0, 0xac7e, 0x11d2, { 0x88, 0xdd, 0, 0xa0, 0x24, 0xd1, 0x3c, 0xe1 } }, { { "", "" }, { "edge 1, gain 0", "2~1 3=0" }, { "low-pass 1000, EQ 800", "4~1000 5~800 6~200" } } },
        { "echo", { 0x0e9f1bc0, 0xac82, 0x11d2, { 0x88, 0xdd, 0, 0xa0, 0x24, 0xd1, 0x3c, 0xe1 } }, { { "", "" }, { "spread 0", "6~0" }, { "delay 0.03, LR 0.05, feedback 0.8", "2~0.03 3~0.05 5~0.8" }, { "damping 0.99", "4~0.99 5~0.7" } } },
        { "equalizer", { 0x65f94ce0, 0x9793, 0x11d3, { 0x93, 0x9d, 0, 0xc0, 0xf0, 0x2d, 0xd6, 0xf0 } }, { { "", "" }, { "low +18, high -18", "2=1800 10=-1800" }, { "mids +18, -18", "4=1800 7=-1800" }, { "narrow mids +18", "4=1800 6~0.1 7=1800 9~0.1" } } },
        { "flanger", { 0xa70007c0, 0x07d2, 0x11d3, { 0x9b, 0x1e, 0, 0xa0, 0x24, 0xd1, 0x3c, 0xe1 } }, { { "delay 0.002", "7~0.002" }, { "delay 0.004, feedback 0.8", "7~0.004 6~0.8" }, { "square, rate 5", "2=0 4~5 7~0.002" } } },
        { "frequency shifter", { 0xdc3e1880, 0x9212, 0x11d3, { 0x93, 0x9d, 0, 0xc0, 0xf0, 0x2d, 0xd6, 0xf0 } }, { { "", "" }, { "200 Hz down", "2~200" }, { "200 Hz up", "2~200 3=1 4=1" }, { "left off", "2~200 3=2 4=1" } } },
        { "pitch shifter", { 0xe7905100, 0xafb2, 0x11d2, { 0x88, 0xdd, 0, 0xa0, 0x24, 0xd1, 0x3c, 0xe1 } }, { { "", "" }, { "down 12", "2=-12" }, { "up 3 semitones, 50 cents", "2=3 3=50" }, { "none", "2=0" } } },
        { "ring modulator", { 0x0b89fe60, 0xafb5, 0x11d2, { 0x88, 0xdd, 0, 0xa0, 0x24, 0xd1, 0x3c, 0xe1 } }, { { "", "" }, { "100 Hz, no high-pass", "2~100 3~0" }, { "sawtooth", "4=1" }, { "square", "4=2" } } },
        { "vocal morpher", { 0xe41cf10c, 0x3383, 0x11d2, { 0x88, 0xdd, 0, 0xa0, 0x24, 0xd1, 0x3c, 0xe1 } }, { { "", "" }, { "A and A, still", "2=0 4=0 7~0" }, { "E up 12 and O down 12, 5 Hz", "2=1 3=12 4=3 5=-12 6=1 7~5" } } },
    };
    static const int echoes[6] = { 0, 50, 100, 150, 200, 300 };
    char w[64];
    for (unsigned k = 0; k < sizeof(fx) / sizeof(*fx); k++) for (int v = 0; v < 5 && fx[k].v[v].name; v++) {
        snd n = sound(NOISE, 0, DSBCAPS_CTRL3D), t = sound(TONE, 1000, DSBCAPS_CTRL3D), c = sound(CLICK, 0, DSBCAPS_CTRL3D);
        static const GUID none;
        HRESULT hr;
        set(&n, &SLOT[2], 0x10002, &none, 16);
        hr = set(&n, &SLOT[2], 0x10002, &fx[k].g, 16);
        for (const char *p = fx[k].v[v].set; *p; p += *p == ' ') {
            char *e;
            const DWORD id = strtoul(p, &e, 10);
            const char how = *e;
            const double x = strtod(e + 1, &e);
            HRESULT h2 = how == '=' ? seti(&n, &SLOT[2], id, (LONG)x) : setf(&n, &SLOT[2], id, (float)x);
            if (FAILED(h2)) hr = h2;
            p = e;
        }
        P("%s%s%s: %08lx\n", fx[k].name, *fx[k].v[v].name ? ", " : "", fx[k].v[v].name, hr);
        send_to(&n, 2, -1); send_to(&t, 2, -1); send_to(&c, 2, -1);
        Sleep(300);
        IDirectSoundBuffer_Play(n.b, 0, 0, DSBPLAY_LOOPING);
        Sleep(700);
        snprintf(w, sizeof(w), " %s %d, noise", fx[k].name, v);
        octaves(w);
        IDirectSoundBuffer_Stop(n.b);
        IDirectSoundBuffer_Play(t.b, 0, 0, DSBPLAY_LOOPING);
        Sleep(700);
        snprintf(w, sizeof(w), " %s %d, 1000 Hz", fx[k].name, v);
        peaks(w);
        IDirectSoundBuffer_Stop(t.b);
        if (strstr("chorus echo flanger", fx[k].name)) {
            Sleep(1500);
            snprintf(w, sizeof(w), " %s %d, a click", fx[k].name, v);
            shot(&c, w, echoes, 40, 6);
        }
        drop(&n); drop(&t); drop(&c);
    }
}
static void slot_cases(void)
{
    snd s = sound(NOISE, 0, DSBCAPS_CTRL3D);
    const LONG z = 0;
    HRESULT hr = S_OK;
    for (int k = 2; k < 4; k++) {
        hr = set(&s, &SLOT[k], 0x10002, &FX_REVERB, 16);
        setf(&s, &SLOT[k], 8, 0.3f);            /* decay */
        seti(&s, &SLOT[k], 5, z);
    }
    setf(&s, &SLOT[0], 8, 0.3f); seti(&s, &SLOT[0], 5, z);
    P("two reverbs %08lx\n", hr);
    IDirectSoundBuffer_Play(s.b, 0, 0, DSBPLAY_LOOPING);
#define NOW(...) do { __VA_ARGS__; Sleep(900); } while (0)
#define SEND(k, r, h) do { const struct { GUID g; LONG room, hf; } v_ = { SLOT[k], r, h }; set(&s, &E4S, 23, &v_, sizeof(v_)); } while (0)
#define OCCL(k, v, lf, rr, dr) do { const struct { GUID g; LONG o; float a, b, c; } v_ = { SLOT[k], v, lf, rr, dr }; set(&s, &E4S, 25, &v_, sizeof(v_)); } while (0)
#define EXCL(k, v, lf) do { const struct { GUID g; LONG o; float a; } v_ = { SLOT[k], v, lf }; set(&s, &E4S, 26, &v_, sizeof(v_)); } while (0)
    NOW(send_to(&s, 3, -1)); measure("slot 3 (environment flag)");
    NOW(SEND(3, -1000, 0)); measure("send -10");
    NOW(SEND(3, 0, -2000)); measure("send HF -20");
    NOW(SEND(3, 0, -10000)); measure("send HF -100");
    NOW(SEND(3, 0, 0); seti(&s, &E4S, 7, -1000)); measure("source's room -10");
    NOW(seti(&s, &E4S, 7, 0); seti(&s, &E4S, 11, -2000)); measure("source's occlusion -20");
    NOW(seti(&s, &E4S, 11, 0); seti(&s, &E4S, 9, -2000)); measure("source's obstruction -20");
    NOW(seti(&s, &E4S, 9, 0); seti(&s, &E4S, 15, -2000)); measure("source's exclusion -20");
    NOW(seti(&s, &E4S, 15, 0); OCCL(3, -2000, 0.25f, 1.5f, 1)); measure("send's occlusion -20");
    NOW(OCCL(3, -2000, 0.25f, 0, 1)); measure("send's occlusion -20, room 0");
    NOW(OCCL(3, 0, 0.25f, 1.5f, 1); EXCL(3, -2000, 1)); measure("send's exclusion -20");
    NOW(EXCL(3, -2000, 0)); measure("send's exclusion -20, LF 0");
    NOW(EXCL(3, 0, 1); place(s.d, 0, 0, 16)); measure("distance 16");
    NOW(place(s.d, 0, 0, 1); seti(&s, &SLOT[3], 0x10003, -1000)); measure("slot volume -10");
    NOW(seti(&s, &SLOT[3], 0x10003, 0); seti(&s, &SLOT[3], 0x10005, 0)); measure("no environment flag, direct off");
    const LONG on = 0, off = -10000;
    seti(&s, &SLOT[0], 5, off);
    NOW(set(&s, &E4S, 5, &on, 4)); measure("no environment flag, direct on");
    NOW(seti(&s, &E4S, 9, -2000)); measure("no environment flag, obstruction -20");
    NOW(seti(&s, &E4S, 9, 0); seti(&s, &E4S, 11, -2000)); measure("no environment flag, occlusion -20");
    NOW(seti(&s, &E4S, 11, 0); place(s.d, 0, 0, 16)); measure("no environment flag, distance 16");
    NOW(place(s.d, 0, 0, 1); SEND(3, 0, -2000)); measure("no environment flag, send HF -20");
    NOW(SEND(3, 0, 0); seti(&s, &SLOT[3], 0x10005, 1); setf(&s, &E4C, 5, 1000)); SEND(3, 0, -2000); Sleep(500); measure("context HF reference 1000, send HF -20");
    NOW(setf(&s, &E4C, 5, 5000); send_to(&s, 2, 3)); measure("slots 2 and 3");
    NOW(SEND(2, -600, 0); SEND(3, -1200, 0)); measure("slots 2 and 3, -6 and -12");
    NOW(seti(&s, &SLOT[0], 5, z); send_to(&s, 0, 1)); measure("slots 0 and 1 (reverb and chorus)");
    NOW(send_to(&s, 1, -1)); measure("slot 1 (chorus)");
    NOW(set(&s, &E4C, 2, &SLOT[3], 16); send_to(&s, 3, -1); seti(&s, &E4S, 11, -2000)); measure("primary slot 3, occlusion -20");
    NOW(setf(&s, &SLOT[3], 22, 1000)); measure("primary slot 3, its HF reference 1000");
    NOW(OCCL(3, -2000, 0.25f, 1.5f, 1); set(&s, &E4S, 5, &on, 4); seti(&s, &E4S, 11, 0)); measure("primary slot 3, send's occlusion, direct on");
    drop(&s);
}

/* ------------------------------------------------------------------ Doppler, levels, steps */
static void doppler(void)
{
    snd s = sound(TONE, 1000, DSBCAPS_CTRL3D | DSBCAPS_CTRLFREQUENCY);
    char w[64];
    static const struct { const char *name; float vs, vl, factor, unit; DWORD hz; } t[] = {
        { "still", 0, 0, 1, 1, RATE }, { "coming at 34", -34, 0, 1, 1, RATE }, { "going at 34", 34, 0, 1, 1, RATE },
        { "coming at 170", -170, 0, 1, 1, RATE }, { "coming at 400", -400, 0, 1, 1, RATE }, { "going at 400", 400, 0, 1, 1, RATE },
        { "listener coming at 34", 0, 34, 1, 1, RATE }, { "listener going at 400", 0, -400, 1, 1, RATE }, { "both at 34", 34, 34, 1, 1, RATE },
        { "coming at 34, factor 5", -34, 0, 5, 1, RATE }, { "coming at 34, factor 0", -34, 0, 0, 1, RATE },
        { "coming at 34, metres 0.3048", -34, 0, 1, 0.3048f, RATE }, { "coming at 34, metres 10", -34, 0, 1, 10, RATE },
        { "rate 24000", 0, 0, 1, 1, 24000 }, { "rate 100000", 0, 0, 1, 1, 100000 }, { "rate 11025, coming at 34", -34, 0, 1, 1, 11025 },
    };
    IDirectSoundBuffer_Play(s.b, 0, 0, DSBPLAY_LOOPING);
    for (int pass = 0; pass < 2; pass++) for (unsigned k = 0; k < sizeof(t) / sizeof(*t); k++) {
        if (pass && k > 9) break;
        IDirectSound3DListener_SetDopplerFactor(s_l, pass ? 0.5f * t[k].factor : t[k].factor, DS3D_IMMEDIATE);
        IDirectSound3DListener_SetDistanceFactor(s_l, t[k].unit, DS3D_IMMEDIATE);
        IDirectSound3DListener_SetVelocity(s_l, 0, 0, t[k].vl, DS3D_IMMEDIATE);
        IDirectSound3DBuffer_SetVelocity(s.d, 0, 0, t[k].vs, DS3D_IMMEDIATE);
        IDirectSoundBuffer_SetFrequency(s.b, t[k].hz);
        if (pass) { setf(&s, &E3B, 18, 0.25f); seti(&s, &E3L, 5, -10000); }     /* (EAX 3's, added to the listener's) */
        Sleep(200);
        snprintf(w, sizeof(w), "%s%s", pass ? "EAX 3, " : "", t[k].name);
        peaks(w);
    }
    drop(&s);
}
static void levels(void)
{
    static const LONG vol[] = { 0, -100, -600, -1999, -3000, -6000, -9600, -9999, -10000 }, pan[] = { -10000, -3000, -600, 0, 600, 10000 };
    char w[64];
    snd s = sound(NOISE, 0, DSBCAPS_CTRLPAN);
    IDirectSoundBuffer_Play(s.b, 0, 0, DSBPLAY_LOOPING);
    for (int k = 0; k < 9; k++) { IDirectSoundBuffer_SetVolume(s.b, vol[k]); snprintf(w, sizeof(w), "2D volume %ld", vol[k]); play(s.b, w); }
    IDirectSoundBuffer_SetVolume(s.b, 0);
    for (int k = 0; k < 6; k++) { IDirectSoundBuffer_SetPan(s.b, pan[k]); snprintf(w, sizeof(w), "2D pan %ld", pan[k]); play(s.b, w); }
    drop(&s);
    s = sound(NOISE, 0, DSBCAPS_CTRL3D);
    for (int k = 0; k < 9; k++) { IDirectSoundBuffer_SetVolume(s.b, vol[k]); snprintf(w, sizeof(w), "3D volume %ld", vol[k]); play(s.b, w); }
    drop(&s);
    for (int d3 = 0; d3 < 2; d3++) {
        static snd m[48];
        int n = 0;
        for (int want = 1; want <= 48; want = want * 2 > 48 && want < 48 ? 48 : want * 2) {
            for (; n < want; n++) {     /* (each from another place in the noise, so that they don't add up in step) */
                m[n] = sound(NOISE, 0, d3 ? DSBCAPS_CTRL3D : 0);
                IDirectSoundBuffer_SetCurrentPosition(m[n].b, (DWORD)(n * 7919 % LOOP) * 2);
                IDirectSoundBuffer_Play(m[n].b, 0, 0, DSBPLAY_LOOPING);
            }
            Sleep(600);
            snprintf(w, sizeof(w), "%d %s sounds at once", want, d3 ? "3D" : "2D");
            measure(w);
        }
        for (int k = 0; k < n; k++) drop(&m[k]);
        Sleep(300);
    }
}
static void steps(void)
{
    snd s = sound(TONE, 1000, 0), d = sound(TONE, 1000, DSBCAPS_CTRL3D);
    const UINT32 len = RATE * 7 / 10;
    Sleep(200);
    capture(len); Sleep(300); IDirectSoundBuffer_Play(s.b, 0, 0, DSBPLAY_LOOPING); step("2D: Play");
    capture(len); Sleep(300); IDirectSoundBuffer_SetVolume(s.b, -2000); step("2D: volume 0 to -20 dB");
    capture(len); Sleep(300); IDirectSoundBuffer_SetVolume(s.b, 0); step("2D: volume -20 dB to 0");
    capture(len); Sleep(300); IDirectSoundBuffer_SetVolume(s.b, -10000); step("2D: volume 0 to silence");
    IDirectSoundBuffer_SetVolume(s.b, 0); Sleep(200);
    capture(len); Sleep(300); IDirectSoundBuffer_Stop(s.b); step("2D: Stop");
    capture(len); Sleep(300); IDirectSoundBuffer_Play(d.b, 0, 0, DSBPLAY_LOOPING); step("3D: Play");
    capture(len); Sleep(300); place(d.d, 90, 0, 1); step("3D: ahead to the right");
    capture(len); Sleep(300); place(d.d, 0, 0, 10); step("3D: to distance 10 ahead");
    place(d.d, 0, 0, 1); seti(&d, &E3L, 5, -10000); Sleep(300);
    capture(len); Sleep(300); seti(&d, &E3B, 11, -4000); step("EAX 3: occlusion 0 to -40");
    capture(len); Sleep(300); seti(&d, &E3B, 11, 0); step("EAX 3: occlusion -40 to 0");
    capture(len); Sleep(300); seti(&d, &E3B, 6, -6000); step("EAX 3: direct HF 0 to -60");
    capture(len); Sleep(300); IDirectSoundBuffer_Stop(d.b); step("3D: Stop");
    drop(&s); drop(&d);
}

int main(int argc, char **argv)
{
    static const struct { const char *name; void (*f)(int); void (*g)(void); int v; } part[] = {
        { "eax2", source_cases, NULL, 2 }, { "eax3", source_cases, NULL, 3 }, { "eax4", source_cases, NULL, 4 },
        { "env1", environments, NULL, 1 }, { "env2", environments, NULL, 2 }, { "env3", environments, NULL, 3 },
        { "fx", NULL, effects, 0 }, { "slots", NULL, slot_cases, 0 }, { "doppler", NULL, doppler, 0 }, { "mix", NULL, levels, 0 },
        { "steps", NULL, steps, 0 }, { "more2", more, NULL, 2 }, { "more3", more, NULL, 3 }, { "kinds", NULL, kinds, 0 }, { "glide", NULL, glide, 0 },
    };
    unsigned k = 0;
    while (k < sizeof(part) / sizeof(*part) && (argc < 2 || strcmp(argv[1], part[k].name))) k++;
    if (argc > 3) s_rate = atoi(argv[3]);
    if (k == sizeof(part) / sizeof(*part) || !layout(argc > 2 ? argv[2] : "stereo") || s_rate < 8000 || s_rate > 192000) {
        P("eaxprobe <eax2|eax3|eax4|env1|env2|env3|more2|more3|kinds|glide|fx|slots|doppler|mix|steps> [speakers] [rate]\n"); return 2;
    }
    P("eaxprobe %s %s", argv[1], argc > 2 ? argv[2] : "stereo");
    if (s_rate != RATE) P(" %d", s_rate);
    P("\n");
    if (!begin(600)) return 1;
    DSBUFFERDESC pd = { sizeof(pd), DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D, 0, 0, NULL, { 0 } };
    IDirectSoundBuffer *prim = NULL;
    HRESULT hr = IDirectSound8_CreateSoundBuffer(s_ds, &pd, &prim, NULL);
    if (prim) hr = IDirectSoundBuffer_QueryInterface(prim, &IID_IDirectSound3DListener, (void **)&s_l);
    if (!s_l) { P("no listener: %08lx\n", hr); return 1; }
    if (part[k].f) part[k].f(part[k].v); else part[k].g();
    P("END\n");
    ExitProcess(0);
}
