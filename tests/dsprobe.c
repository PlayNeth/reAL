/* dsprobe - plain DirectSound as it is heard: what a dsound.dll plays of sounds without EAX, through an output of this program's
 * own (spkout.h), so that ALchemy's and reAL's can be compared case by case (tools/spkcmp.py; reAL with fixes=false and
 * resampler=alchemy).
 *   dsprobe.exe <part> [stereo|phones|mono|surround|quad|51|51side|71|71wide] [the output's rate]
 *     rates    noise at every usual sample rate by octaves, and tones' two strongest frequencies: the resampler
 *     formats  8, 16 and 24-bit, 32-bit and float, a loud tone and a quiet one, in one and two channels
 *     pitch    SetFrequency from one end to the other
 *     ends     how long a sound is heard and how it begins and ends; loops, short ones too; Stop, Play and SetCurrentPosition
 *     places   DirectSound3D's distances, cones, listener and modes
 *     moves    sounds in motion: how clean a tone stays while its place, volume, pan or the listener changes
 *     loud     sounds that add up above full scale: the limiter; more sounds than the 128 ALchemy gives
 *     stream   a playing buffer written to: how far ahead of the cursors what is written is still heard
 *     cursors  the cursors' lead, step and speed, a notification's delay, from Play to the sound
 *     misc     hardware and software buffers, focus, the primary buffer, duplicates, speakers set by the game, volume before Play
 *     out      a little of everything, for outputs at other rates
 * tools/alchemy-kit's run12.bat runs it. */
#define CAPTURE (9 * RATE)
#include "spkout.h"
#include "spkmore.h"

/* (a case's name, with what is added to it, has 44 characters: spkcmp.py's column) */
static IDirectSound3DListener *s_l;

static snd make(const char *what, int kind, double hz, DWORD flags, DWORD rate, int ch, int bits, DWORD n, double peak)
{
    HRESULT hr;
    snd s = sound_as(kind, hz, flags, rate, ch, bits, n, peak, &hr);
    if (!s.b) P("%s: not made, %08lx\n", what, hr);
    return s;
}
static void loop(snd *s) { IDirectSoundBuffer_Play(s->b, 0, 0, DSBPLAY_LOOPING); }

static void rates(void)
{
    static const DWORD r[] = { 8000, 11025, 16000, 22050, 32000, 44100, 48000, 96000 };
    char w[64];
    for (int ch = 1; ch <= 2; ch++) for (unsigned k = 0; k < sizeof(r) / sizeof(*r); k++) {
        snprintf(w, sizeof(w), "%lu Hz, %d ch, noise", r[k], ch);
        snd s = make(w, NOISE, 0, 0, r[k], ch, 16, r[k] / 4, 0);
        if (!s.b) continue;
        loop(&s); Sleep(300); octaves(w);
        drop(&s);
    }
    static const struct { DWORD rate; double hz; } t[] = {
        { 11025, 1000 }, { 11025, 4000 }, { 22050, 1000 }, { 22050, 8000 }, { 44100, 1000 }, { 44100, 10000 }, { 44100, 18000 },
        { 48000, 15000 }, { 96000, 10000 }, { 96000, 30000 },
    };
    for (int d3 = 0; d3 < 2; d3++) for (unsigned k = 0; k < sizeof(t) / sizeof(*t); k++) {
        snprintf(w, sizeof(w), "%s, %lu Hz, a tone of %g", d3 ? "3D" : "2D", t[k].rate, t[k].hz);
        snd s = make(w, TONE, t[k].hz, d3 ? DSBCAPS_CTRL3D : 0, t[k].rate, 1, 16, t[k].rate, 0.25);
        if (!s.b) continue;
        loop(&s); Sleep(300); peaks(w);
        drop(&s);
    }
}

static void formats(void)
{
    static const int bits[] = { 8, 16, 24, 32, 33 };
    char w[64];
    for (int d3 = 0; d3 < 2; d3++) for (int ch = 1; ch <= 2; ch++) for (int k = 0; k < 5; k++) for (int quiet = 0; quiet < 2; quiet++) {
        snprintf(w, sizeof(w), "%s, %d ch, %s, %s", d3 ? "3D" : "2D", ch, bits[k] == 33 ? "float" : bits[k] == 8 ? "8 bit" : bits[k] == 16 ? "16 bit" :
                 bits[k] == 24 ? "24 bit" : "32 bit", quiet ? "-48 dB" : "-6 dB");
        snd s = make(w, TONE, 1000, d3 ? DSBCAPS_CTRL3D : 0, 44100, ch, bits[k], 44100, quiet ? 0.004 : 0.5);
        if (!s.b) continue;
        loop(&s); Sleep(200); peaks(w);
        drop(&s);
    }
}

static void pitch(void)
{
    static const DWORD hz[] = { 100, 500, 2000, 8000, 22050, 40000, 44100, 48000, 88200, 96000, 150000, 200000 };
    char w[64];
    for (int d3 = 0; d3 < 2; d3++) {
        snd s = sound(TONE, 1000, DSBCAPS_CTRLFREQUENCY | (d3 ? DSBCAPS_CTRL3D : 0));
        loop(&s);
        for (unsigned k = 0; k < sizeof(hz) / sizeof(*hz); k++) {
            HRESULT hr = IDirectSoundBuffer_SetFrequency(s.b, hz[k]);
            Sleep(200);
            snprintf(w, sizeof(w), "%s, SetFrequency %lu%s", d3 ? "3D" : "2D", hz[k], FAILED(hr) ? " (refused)" : "");
            peaks(w);
        }
        IDirectSoundBuffer_SetFrequency(s.b, 0);
        Sleep(200);
        snprintf(w, sizeof(w), "%s, SetFrequency 0", d3 ? "3D" : "2D");
        peaks(w);
        drop(&s);
    }
}

/* a sound played once: frames from the first heard to the last, the level of the first ms and of the last, then the loudest
 * sample.  A tone starts at 0, so its first ms tells a fade from none */
static void once(snd *s, const char *what, DWORD from, int tenths)
{
    double v[MAXCH][3];
    IDirectSoundBuffer_Stop(s->b);
    IDirectSoundBuffer_SetCurrentPosition(s->b, from);
    Sleep(100);
    capture((UINT32)(s_rate / 10 * tenths));
    Sleep(30);
    IDirectSoundBuffer_Play(s->b, 0, 0, 0);
    captured(what);
    for (int c = 0; c < s_ch; c++) {
        UINT32 a = 0, b = o.capn;
        double x = 0, y = 0;
        const UINT32 ms = s_rate / 1000;
        while (a < o.capn && fabsf(o.cap[a][c]) < 1e-5f) a++;
        while (b > a && fabsf(o.cap[b - 1][c]) < 1e-5f) b--;
        for (UINT32 i = 0; i < ms && b - a > ms; i++) { x += (double)o.cap[a + i][c] * o.cap[a + i][c]; y += (double)o.cap[b - 1 - i][c] * o.cap[b - 1 - i][c]; }
        v[c][0] = (b - a) / 10.0; v[c][1] = db(x / ms); v[c][2] = db(y / ms);       /* (tens of frames: the column's width) */
    }
    line(v);
}
/* captured: the level, the largest step from one sample to the next, and the largest change of that step (a click) */
static void jump(const char *what)
{
    double v[MAXCH][3];
    captured(what);
    for (int c = 0; c < s_ch; c++) {
        double sum = 0, most = 0, big = 0;
        for (UINT32 i = 1; i < o.capn; i++) {
            const double d = fabs((double)o.cap[i][c] - o.cap[i - 1][c]);
            sum += (double)o.cap[i][c] * o.cap[i][c];
            if (d > most) most = d;
            if (i > 1) { const double e = fabs((double)o.cap[i][c] - 2.0 * o.cap[i - 1][c] + o.cap[i - 2][c]); if (e > big) big = e; }
        }
        v[c][0] = db(sum / o.capn); v[c][1] = db(most * most); v[c][2] = db(big * big);
    }
    line(v);
}
static void ends(void)
{
    static const DWORD len[] = { 48, 100, 480, 4800, 9601 }, rate[] = { 48000, 44100, 22050, 11025 };
    char w[64];
    for (int d3 = 0; d3 < 2; d3++) for (int r = 0; r < 4; r++) for (int k = 0; k < 5; k++) {
        snprintf(w, sizeof(w), "%s, %lu Hz, %lu frames once", d3 ? "3D" : "2D", rate[r], len[k]);
        snd s = make(w, TONE, 990, d3 ? DSBCAPS_CTRL3D : 0, rate[r], 1, 16, len[k], 0.5);
        if (!s.b) continue;
        once(&s, w, 0, 12);
        if (k == 3) { snprintf(w, sizeof(w), "%s, %lu Hz, from its middle", d3 ? "3D" : "2D", rate[r]); once(&s, w, len[k], 12); }
        drop(&s);
    }
    /* loops: whole periods go on as one tone, and what doesn't fit clicks */
    static const struct { DWORD n; double hz; } l[] = { { 48000, 1000 }, { 480, 1000 }, { 48, 1000 }, { 16, 3000 }, { 4, 12000 }, { 500, 1000 } };
    for (int d3 = 0; d3 < 2; d3++) for (int r = 0; r < 2; r++) for (int k = 0; k < 6; k++) {
        const DWORD at = r ? 24000 : 48000;
        snprintf(w, sizeof(w), "%s, %lu Hz, a loop of %lu", d3 ? "3D" : "2D", at, l[k].n);
        snd s = make(w, TONE, l[k].hz * at / 48000, d3 ? DSBCAPS_CTRL3D : 0, at, 1, 16, l[k].n, 0.25);
        if (!s.b) continue;
        loop(&s); Sleep(200); peaks(w);
        drop(&s);
    }
    for (int d3 = 0; d3 < 2; d3++) {
        const UINT32 n = s_rate * 7 / 10;
        const char *p = d3 ? "3D" : "2D";
        snd s = sound(TONE, 1000, d3 ? DSBCAPS_CTRL3D : 0);
        Sleep(200);
        capture(n); Sleep(300); loop(&s); snprintf(w, sizeof(w), "%s, Play", p); step(w);
        capture(n); Sleep(300); IDirectSoundBuffer_Stop(s.b); snprintf(w, sizeof(w), "%s, Stop", p); step(w);
        capture(n); Sleep(300); loop(&s); snprintf(w, sizeof(w), "%s, Play again", p); step(w);
        /* (half a period on, once: a jump, or the fade that hides it) */
        DWORD at = 0;
        capture(n); Sleep(300);
        IDirectSoundBuffer_GetCurrentPosition(s.b, &at, NULL);
        IDirectSoundBuffer_SetCurrentPosition(s.b, (at + 48) % (RATE * 2));
        snprintf(w, sizeof(w), "%s, SetCurrentPosition as it plays", p);
        jump(w);
        drop(&s);
    }
}

static void places(void)
{
    char w[64];
    snd s = sound(NOISE, 0, DSBCAPS_CTRL3D), m = sound(NOISE, 0, DSBCAPS_CTRL3D | DSBCAPS_MUTE3DATMAXDISTANCE);
    static const double r[] = { 0, 0.5, 1, 1.5, 2, 4, 10, 40, 100, 1000 };
    static const float roll[] = { 1, 0, 0.3f, 3, 10 };
    loop(&s);
    for (int f = 0; f < 5; f++) for (int k = 0; k < 10; k++) {
        IDirectSound3DListener_SetRolloffFactor(s_l, roll[f], DS3D_IMMEDIATE);
        place(s.d, 0, 0, r[k]);
        snprintf(w, sizeof(w), "rolloff %g, distance %g", roll[f], r[k]);
        play(s.b, w);
    }
    IDirectSound3DListener_SetRolloffFactor(s_l, 1, DS3D_IMMEDIATE);
    for (int mute = 0; mute < 2; mute++) {
        snd *q = mute ? &m : &s;
        IDirectSoundBuffer_Stop(s.b);
        loop(q);
        IDirectSound3DBuffer_SetMinDistance(q->d, 2, DS3D_IMMEDIATE);
        IDirectSound3DBuffer_SetMaxDistance(q->d, 10, DS3D_IMMEDIATE);
        for (int k = 1; k < 9; k++) {
            place(q->d, 0, 0, r[k]);
            snprintf(w, sizeof(w), "min 2, max 10%s, distance %g", mute ? ", muted there" : "", r[k]);
            play(q->b, w);
        }
        place(q->d, 0, 0, 1);
        IDirectSoundBuffer_Stop(q->b);
    }
    IDirectSound3DBuffer_SetMinDistance(s.d, 1, DS3D_IMMEDIATE);
    IDirectSound3DBuffer_SetMaxDistance(s.d, 1e9f, DS3D_IMMEDIATE);
    static const float unit[] = { 0.3048f, 10 };
    for (int k = 0; k < 2; k++) {
        IDirectSound3DListener_SetDistanceFactor(s_l, unit[k], DS3D_IMMEDIATE);
        place(s.d, 0, 0, 4);
        snprintf(w, sizeof(w), "metres %g, distance 4", unit[k]);
        play(s.b, w);
    }
    IDirectSound3DListener_SetDistanceFactor(s_l, 1, DS3D_IMMEDIATE);
    place(s.d, 0, 0, 1);
    IDirectSound3DBuffer_SetConeOutsideVolume(s.d, -2000, DS3D_IMMEDIATE);
    static const struct { DWORD in, out; } cone[] = { { 90, 180 }, { 0, 360 }, { 60, 60 } };
    for (int k = 0; k < 3; k++) {
        IDirectSound3DBuffer_SetConeAngles(s.d, cone[k].in, cone[k].out, DS3D_IMMEDIATE);
        for (int a = 0; a <= 180; a += 15) {
            const double t = a * 3.14159265358979 / 180;
            IDirectSound3DBuffer_SetConeOrientation(s.d, (float)sin(t), 0, (float)-cos(t), DS3D_IMMEDIATE);
            snprintf(w, sizeof(w), "cone %lu to %lu, turned by %d", cone[k].in, cone[k].out, a);
            play(s.b, w);
        }
    }
    IDirectSound3DBuffer_SetConeAngles(s.d, 360, 360, DS3D_IMMEDIATE);
    static const struct { const char *name; float f[3], u[3], p[3]; } l[] = {
        { "facing right", { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 0 } }, { "facing back", { 0, 0, -1 }, { 0, 1, 0 }, { 0, 0, 0 } },
        { "upside down", { 0, 0, 1 }, { 0, -1, 0 }, { 0, 0, 0 } }, { "facing up", { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 0 } },
        { "top not at a right angle", { 0, 0, 1 }, { 0, 1, 1 }, { 0, 0, 0 } }, { "elsewhere", { 0, 0, 1 }, { 0, 1, 0 }, { 3, 0, 0 } },
    };
    for (int rel = 0; rel < 2; rel++) for (int k = 0; k < 6; k++) {
        IDirectSound3DBuffer_SetMode(s.d, rel ? DS3DMODE_HEADRELATIVE : DS3DMODE_NORMAL, DS3D_IMMEDIATE);
        IDirectSound3DListener_SetOrientation(s_l, l[k].f[0], l[k].f[1], l[k].f[2], l[k].u[0], l[k].u[1], l[k].u[2], DS3D_IMMEDIATE);
        IDirectSound3DListener_SetPosition(s_l, l[k].p[0], l[k].p[1], l[k].p[2], DS3D_IMMEDIATE);
        place(s.d, 30, 0, 1);
        snprintf(w, sizeof(w), "%s%s", l[k].name, rel ? ", head-relative" : "");
        play(s.b, w);
    }
    drop(&s); drop(&m);
}

/* a tone while something is set again every 10 ms: DirectSound3D's own calls and nothing else in between */
static volatile LONG s_stop;
static struct { snd *s; int what; } s_mv;
static DWORD WINAPI mover(LPVOID p)
{
    LARGE_INTEGER f, t0, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t0);
    timeBeginPeriod(1);
    for (int n = 0; !s_stop; n++) {
        for (;;) { QueryPerformanceCounter(&t); if ((double)(t.QuadPart - t0.QuadPart) / f.QuadPart >= n * 0.01) break; Sleep(1); }
        const double at = (double)(t.QuadPart - t0.QuadPart) / f.QuadPart, tri = fabs(fmod(at, 2.0) - 1.0);  /* 1 to 0 to 1 in 2 s */
        const double a = 3.14159265358979 * at;
        switch (s_mv.what) {
        case 0: place(s_mv.s->d, 180 * at, 0, 1); break;
        case 1: place(s_mv.s->d, 0, 0, 1 + 9 * tri); break;
        case 2: place(s_mv.s->d, 0, 90 * tri, 1); break;
        case 3: IDirectSoundBuffer_SetVolume(s_mv.s->b, (LONG)(-3000 * tri)); break;
        case 4: IDirectSoundBuffer_SetPan(s_mv.s->b, (LONG)(2000 * tri - 1000)); break;
        case 5: IDirectSound3DListener_SetOrientation(s_l, (float)sin(a), 0, (float)cos(a), 0, 1, 0, DS3D_IMMEDIATE); break;
        case 6: IDirectSound3DBuffer_SetPosition(s_mv.s->d, (float)sin(a), 0, (float)cos(a), DS3D_DEFERRED);
                IDirectSound3DListener_CommitDeferredSettings(s_l); break;
        case 7: IDirectSoundBuffer_SetFrequency(s_mv.s->b, (DWORD)(RATE * (1 + 0.01 * tri))); break;
        case 8: IDirectSound3DBuffer_SetPosition(s_mv.s->d, (float)(4 * tri - 2), 0, 0.2f, DS3D_IMMEDIATE); break;
        case 9: place(s_mv.s->d, (n & 1) ? 90 : -90, 0, 1); break;
        }
    }
    timeEndPeriod(1);
    return 0;
}
static void moves(void)
{
    static const struct { const char *name; int d3, what; } t[] = {
        { "still, 2D", 0, -1 }, { "still, 3D", 1, -1 }, { "around in 2 s", 1, 0 }, { "distance 1 to 10", 1, 1 }, { "ahead to above", 1, 2 },
        { "volume 0 to -30 dB, 2D", 0, 3 }, { "volume 0 to -30 dB, 3D", 1, 3 }, { "pan -10 to 10 dB", 0, 4 }, { "the listener turns", 1, 5 },
        { "around, deferred and committed", 1, 6 }, { "pitch by a hundredth, 2D", 0, 7 }, { "pitch by a hundredth, 3D", 1, 7 },
        { "past the ears", 1, 8 }, { "left and right every 10 ms", 1, 9 },
    };
    static const double hz[] = { 200, 1000, 5000 };
    char w[64];
    for (int f = 0; f < 3; f++) for (unsigned k = 0; k < sizeof(t) / sizeof(*t); k++) {
        snd s = sound(TONE, hz[f], DSBCAPS_CTRLFREQUENCY | (t[k].d3 ? DSBCAPS_CTRL3D : DSBCAPS_CTRLPAN));
        IDirectSound3DListener_SetOrientation(s_l, 0, 0, 1, 0, 1, 0, DS3D_IMMEDIATE);
        loop(&s);
        HANDLE h = NULL;
        s_mv.s = &s; s_mv.what = t[k].what; s_stop = 0;
        if (t[k].what >= 0) h = CreateThread(NULL, 0, mover, NULL, 0, NULL);
        Sleep(300);
        snprintf(w, sizeof(w), "%g Hz, %s", hz[f], t[k].name);
        clean(w);
        s_stop = 1;
        if (h) { WaitForSingleObject(h, 2000); CloseHandle(h); }
        drop(&s);
    }
}

/* returns just after a block was mixed, so that what is played at once then begins in the same one */
static void together(void)
{
    const INT64 at = o.written;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    for (int i = 0; i < 100000 && o.written == at; i++) SwitchToThread();
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
}
static void loud(void)
{
    static const double peak[] = { 0.25, 0.5, 0.9 };
    static const int many[] = { 1, 2, 3, 4, 8, 16 };
    static snd m[160];
    char w[64];
    for (int d3 = 0; d3 < 2; d3++) for (int p = 0; p < 3; p++) for (int k = 0; k < 6; k++) {
        for (int i = 0; i < many[k]; i++) {
            /* (10 Hz apart: begun together, they meet every tenth of a second) */
            m[i] = make("loud", TONE, 440 + 10 * i, d3 ? DSBCAPS_CTRL3D : 0, RATE, 1, 16, RATE, peak[p]);
        }
        together();
        for (int i = 0; i < many[k]; i++) if (m[i].b) loop(&m[i]);
        Sleep(700);
        snprintf(w, sizeof(w), "%s, %d tones of %g", d3 ? "3D" : "2D", many[k], peak[p]);
        capture(s_rate); captured(w);
        double v[MAXCH][3];
        for (int c = 0; c < s_ch; c++) {        /* the level, the peak, and the level above 2 kHz: distortion */
            double sum = 0, top = 0, hi = 0, l1 = 0, l2 = 0;
            const double a = 1.0 - exp(-2.0 * 3.14159265358979 * 2000.0 / s_rate);
            for (UINT32 i = 0; i < o.capn; i++) {
                const double x = o.cap[i][c];
                l1 += a * (x - l1); l2 += a * (x - l1 - l2);
                sum += x * x; if (fabs(x) > top) top = fabs(x);
                if (i > 480) hi += (x - l1 - l2) * (x - l1 - l2);
            }
            v[c][0] = db(sum / o.capn); v[c][1] = db(top * top); v[c][2] = db(hi / o.capn);
        }
        line(v);
        for (int i = 0; i < many[k]; i++) if (m[i].b) drop(&m[i]);
        Sleep(300);
    }
    /* a burst over a quiet tone: how far and how long the limiter holds the tone down */
    snd q = make("quiet", TONE, 3000, 0, RATE, 1, 16, RATE, 0.05), b[6];
    for (int i = 0; i < 6; i++) b[i] = make("burst", TONE, 200, 0, RATE, 1, 16, 4800, 0.9);
    static const int at[6] = { 0, 60, 120, 200, 400, 800 };
    loop(&q); Sleep(500);
    capture(s_rate * 3 / 2); Sleep(200);
    together();
    for (int i = 0; i < 6; i++) IDirectSoundBuffer_Play(b[i].b, 0, 0, 0);
    captured("a burst over a quiet tone: its level");
    double v[MAXCH][3];
    for (int half = 0; half < 2; half++) {
        for (int c = 0; c < s_ch; c++) {
            UINT32 on = 0;
            while (on < o.capn && fabsf(o.cap[on][c]) < 0.1f) on++;
            for (int k = 0; k < 3; k++) {       /* (the 3 kHz tone alone, 20 ms by correlation) */
                double re = 0, im = 0;
                const UINT32 from = on + (UINT32)(at[3 * half + k] * (s_rate / 1000)), n = s_rate / 50;
                for (UINT32 i = 0; i < n && from + i < o.capn; i++) {
                    const double t = 2 * 3.14159265358979 * 3000 * i / s_rate;
                    re += o.cap[from + i][c] * cos(t); im += o.cap[from + i][c] * sin(t);
                }
                v[c][k] = db(2 * (re * re + im * im) / ((double)n * n));
            }
        }
        if (half) P("%-44s", "the same, 200 to 800 ms after");
        line(v);
    }
    drop(&q); for (int i = 0; i < 6; i++) drop(&b[i]);
    /* many sounds: which are heard?  Each a tone of its own, 50 Hz apart */
    for (int d3 = 0; d3 < 2; d3++) {
        int made = 0, playing = 0, heard = 0, first = -1, last = -1;
        for (int i = 0; i < 160; i++) {
            HRESULT hr;
            m[i] = sound_as(TONE, 500 + 50 * i, d3 ? DSBCAPS_CTRL3D : 0, RATE, 1, 16, RATE, 0.005, &hr);
            if (!m[i].b) { P("%s, sound %d: not made, %08lx\n", d3 ? "3D" : "2D", i, hr); break; }
            made++;
            hr = IDirectSoundBuffer_Play(m[i].b, 0, 0, DSBPLAY_LOOPING);
            if (FAILED(hr)) { P("%s, sound %d: Play %08lx\n", d3 ? "3D" : "2D", i, hr); break; }
        }
        Sleep(800);
        snprintf(w, sizeof(w), "%s, 160 sounds at once, all", d3 ? "3D" : "2D");
        spectrum(w);
        for (int i = 0; i < made; i++) {
            DWORD st = 0;
            IDirectSoundBuffer_GetStatus(m[i].b, &st);
            playing += (st & DSBSTATUS_PLAYING) != 0;
            const int bin = (int)((500 + 50 * i) * (double)FFTN / s_rate + 0.5);
            double sum = 0;
            for (int j = bin - 5; j <= bin + 5; j++) sum += s_pw[0][j];
            if (db(sum) > -75) { heard++; if (first < 0) first = i; last = i; }
        }
        P("\n%s, 160 sounds: %d made, %d playing, %d heard, from %d to %d\n", d3 ? "3D" : "2D", made, playing, heard, first, last);
        for (int i = 0; i < made; i++) drop(&m[i]);
        Sleep(500);
    }
}

/* a silent sound going round, and a tone written into it: heard if the part is not taken yet */
static void stream(void)
{
    static const int lead[] = { 0, 128, 256, 512, 1024, 2048, 4096, 9600 };
    static const DWORD rate[] = { 48000, 22050 };
    char w[64];
    HRESULT hr;
    for (int d3 = 0; d3 < 2; d3++) for (int r = 0; r < 2; r++) for (int from = 0; from < 2; from++) for (int k = 0; k < 8; k++) {
        const DWORD size = rate[r] * 2;         /* a second */
        snd s = sound_as(TONE, 1000, d3 ? DSBCAPS_CTRL3D : DSBCAPS_GETCURRENTPOSITION2, rate[r], 1, 16, rate[r], 0, &hr);
        if (!s.b) { P("no stream: %08lx\n", hr); continue; }
        loop(&s); Sleep(300);
        capture(s_rate * 3 / 5);
        /* (100 ms of it, `lead` frames after the play or the write cursor; heard: how much of it) */
        double most = 0, sum = 0;
        DWORD pc = 0, wc = 0, l1 = 0, l2 = 0; void *p1 = NULL, *p2 = NULL;
        const DWORD n = rate[r] / 10;
        IDirectSoundBuffer_GetCurrentPosition(s.b, &pc, &wc);
        hr = IDirectSoundBuffer_Lock(s.b, ((from ? wc : pc) + lead[k] * 2) % size, n * 2, &p1, &l1, &p2, &l2, 0);
        if (SUCCEEDED(hr)) {
            for (DWORD i = 0; i < n; i++) { short *q = i * 2 < l1 ? (short *)p1 + i : (short *)p2 + (i - l1 / 2); *q = 8000; }
            IDirectSoundBuffer_Unlock(s.b, p1, l1, p2, l2);
        }
        snprintf(w, sizeof(w), "%s, %lu Hz, %d after %s", d3 ? "3D" : "2D", rate[r], lead[k], from ? "write" : "play");
        captured(w);
        for (UINT32 i = 0; i < o.capn; i++) { const double x = fabs(o.cap[i][0]); if (x > most) most = x; }
        for (UINT32 i = 0; i < o.capn; i++) if (fabs(o.cap[i][0]) > most / 2 && most > 1e-4) sum++;
        P(" FL %6.1f %6.1f %6.1f\n", sum * 1000.0 / s_rate, db(most * most), 0.0);  /* (ms heard of 100) */
        drop(&s);
    }
}

static void cursors(void)
{
    static const DWORD rate[] = { 48000, 44100, 22050, 11025 };
    char w[64];
    HRESULT hr;
    LARGE_INTEGER f, t0, t;
    QueryPerformanceFrequency(&f);
    timeBeginPeriod(1);
    for (int d3 = 0; d3 < 2; d3++) for (int r = 0; r < 4; r++) {
        snd s = sound_as(TONE, 1000, DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_CTRLPOSITIONNOTIFY | (d3 ? DSBCAPS_CTRL3D : 0), rate[r], 1, 16, rate[r], 0.25, &hr);
        if (!s.b) { P("no buffer: %08lx\n", hr); continue; }
        const double ms = 1000.0 / (2.0 * rate[r]);
        const DWORD size = rate[r] * 2;
        /* until the sound is written to the output, and what the output holds then */
        capture(s_rate);
        Sleep(100);
        const UINT32 at = o.capn;
        loop(&s);
        DWORD pc = 0, wc = 0, was = 0;
        IDirectSoundBuffer_GetCurrentPosition(s.b, &pc, &wc);
        snprintf(w, sizeof(w), "%s, %lu: Play to sound, held, lead", d3 ? "3D" : "2D", rate[r]);
        captured(w);
        UINT32 on = at;
        while (on < o.capn && fabsf(o.cap[on][0]) < 1e-4f) on++;
        EnterCriticalSection(&o.cs);
        const UINT32 held = padding();
        LeaveCriticalSection(&o.cs);
        P(" FL %6.1f %6.1f %6.1f\n", (on - at) * 1000.0 / s_rate, held * 1000.0 / s_rate, ((wc + size - pc) % size) * ms);
        double lead = 0, step = 0, most = 0, total = 0;
        int n = 0, steps = 0;
        IDirectSoundBuffer_GetCurrentPosition(s.b, &was, NULL);
        QueryPerformanceCounter(&t0);
        do {
            IDirectSoundBuffer_GetCurrentPosition(s.b, &pc, &wc);
            const DWORD d = (pc + size - was) % size;
            if (d) { steps++; total += d; if (d * ms > most) most = d * ms; was = pc; }
            lead += ((wc + size - pc) % size) * ms; n++;
            QueryPerformanceCounter(&t);
        } while (t.QuadPart - t0.QuadPart < 2 * f.QuadPart);
        const double took = (double)(t.QuadPart - t0.QuadPart) / f.QuadPart;
        step = steps ? total * ms / steps : 0;
        P("%-44s FL %6.1f %6.1f %6.1f\n", "  the write cursor's lead, step, most", lead / n, step, most);
        P("%-44s FL %6.1f %6.1f %6.1f\n", "  a second's play in ms", total * ms / took, 0.0, 0.0);
        IDirectSoundNotify *no = NULL;
        IDirectSoundBuffer_Stop(s.b);
        IDirectSoundBuffer_QueryInterface(s.b, &IID_IDirectSoundNotify, (void **)&no);
        if (no) {
            HANDLE e = CreateEventA(NULL, FALSE, FALSE, NULL);
            DSBPOSITIONNOTIFY pn = { size / 2, e };
            hr = IDirectSoundNotify_SetNotificationPositions(no, 1, &pn);
            double late = 0, worst = -1e9, best = 1e9;
            loop(&s);
            for (int k = 0; k < 5; k++) {
                if (WaitForSingleObject(e, 3000)) { P("  no notification\n"); break; }
                IDirectSoundBuffer_GetCurrentPosition(s.b, &pc, NULL);
                const double x = ((double)pc - size / 2) * ms;
                late += x / 5; if (x > worst) worst = x; if (x < best) best = x;
            }
            P("%-44s FL %6.1f %6.1f %6.1f\n", "  a notification's delay, least, most", late, best, worst);
            IDirectSoundNotify_Release(no);
        }
        drop(&s);
    }
    timeEndPeriod(1);
}

static void misc(void)
{
    char w[64];
    HRESULT hr;
    /* where a buffer is asked to be */
    static const struct { const char *name; DWORD flags; } loc[] = { { "software", DSBCAPS_LOCSOFTWARE }, { "hardware", DSBCAPS_LOCHARDWARE },
                                                                     { "anywhere", 0 }, { "deferred", DSBCAPS_LOCDEFER }, { "static", DSBCAPS_STATIC } };
    WAVEFORMATEX wf = { WAVE_FORMAT_PCM, 1, RATE, RATE * 2, 2, 16, 0 };
    snd src = sound(NOISE, 0, 0);
    for (int d3 = 0; d3 < 2; d3++) for (int k = 0; k < 5; k++) for (int focus = 0; focus < 3; focus++) {
        static const char *fn[] = { "global", "sticky", "no focus" };
        static const DWORD ff[] = { DSBCAPS_GLOBALFOCUS, DSBCAPS_STICKYFOCUS, 0 };
        if (focus && k > 1) continue;
        DSBUFFERDESC bd = { sizeof(bd), loc[k].flags | ff[focus] | DSBCAPS_CTRLVOLUME | (d3 ? DSBCAPS_CTRL3D : 0), LOOP * 2, 0, &wf, { 0 } };
        IDirectSoundBuffer *b = NULL;
        snprintf(w, sizeof(w), "%s, %s, %s", d3 ? "3D" : "2D", loc[k].name, fn[focus]);
        hr = IDirectSound8_CreateSoundBuffer(s_ds, &bd, &b, NULL);
        if (!b) { P("%s: not made, %08lx\n", w, hr); continue; }
        void *p, *q; DWORD n, m;
        if (SUCCEEDED(IDirectSoundBuffer_Lock(b, 0, 0, &p, &n, NULL, NULL, DSBLOCK_ENTIREBUFFER))) {
            if (SUCCEEDED(IDirectSoundBuffer_Lock(src.b, 0, 0, &q, &m, NULL, NULL, DSBLOCK_ENTIREBUFFER))) {
                memcpy(p, q, n < m ? n : m); IDirectSoundBuffer_Unlock(src.b, q, m, NULL, 0);
            }
            IDirectSoundBuffer_Unlock(b, p, n, NULL, 0);
        }
        if (d3) { IDirectSound3DBuffer *d = NULL; IDirectSoundBuffer_QueryInterface(b, &IID_IDirectSound3DBuffer, (void **)&d); if (d) { place(d, 60, 0, 2); IDirectSound3DBuffer_Release(d); } }
        play(b, w);
        IDirectSoundBuffer_Release(b);
    }
    /* what was set before Play, and a duplicate's own volume, pan and rate */
    snd s = sound(NOISE, 0, DSBCAPS_CTRLPAN | DSBCAPS_CTRLFREQUENCY);
    IDirectSoundBuffer_SetVolume(s.b, -1200); IDirectSoundBuffer_SetPan(s.b, 800); IDirectSoundBuffer_SetFrequency(s.b, 24000);
    play(s.b, "volume, pan and rate set before Play");
    IDirectSoundBuffer *dup = NULL;
    hr = IDirectSound8_DuplicateSoundBuffer(s_ds, s.b, &dup);
    P("DuplicateSoundBuffer %08lx\n", hr);
    IDirectSoundBuffer_Stop(s.b);
    if (dup) {
        play(dup, "the duplicate alone");
        IDirectSoundBuffer_SetPan(dup, -800);
        play(dup, "the duplicate, its pan changed");
        IDirectSoundBuffer_Play(s.b, 0, 0, DSBPLAY_LOOPING);
        play(dup, "both");
        IDirectSoundBuffer_Release(dup);
    }
    drop(&s);
    /* stereo sounds with a pan */
    static const LONG pan[] = { -10000, -1000, 0, 1000, 10000 };
    s = make("stereo", NOISE, 0, DSBCAPS_CTRLPAN, RATE, 2, 16, LOOP, 0);
    for (int k = 0; k < 5 && s.b; k++) { IDirectSoundBuffer_SetPan(s.b, pan[k]); snprintf(w, sizeof(w), "stereo, pan %ld", pan[k]); play(s.b, w); }
    if (s.b) drop(&s);
    /* the primary buffer: its volume, pan, format, Play and Stop */
    s = sound(NOISE, 0, 0);
    snd e = sound(NOISE, 0, DSBCAPS_CTRL3D);
    DSBUFFERDESC pd = { sizeof(pd), DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLPAN, 0, 0, NULL, { 0 } };
    IDirectSoundBuffer *prim = NULL;
    hr = IDirectSound8_CreateSoundBuffer(s_ds, &pd, &prim, NULL);
    P("a primary buffer with volume and pan %08lx\n", hr);
    if (prim) {
        static const DWORD hz[] = { 11025, 22050, 44100 };
        for (int k = 0; k < 2; k++) {
            snd *x = k ? &e : &s;
            const char *n = k ? "3D" : "2D";
            hr = IDirectSoundBuffer_SetVolume(prim, -1200); snprintf(w, sizeof(w), "%s, primary's volume -12 (%08lx)", n, hr); play(x->b, w);
            IDirectSoundBuffer_SetVolume(prim, 0);
            hr = IDirectSoundBuffer_SetPan(prim, 1000); snprintf(w, sizeof(w), "%s, primary's pan 10 dB (%08lx)", n, hr); play(x->b, w);
            IDirectSoundBuffer_SetPan(prim, 0);
            for (int f = 0; f < 3; f++) for (int bits = 8; bits <= 16; bits += 8) {
                WAVEFORMATEX pf = { WAVE_FORMAT_PCM, 2, hz[f], hz[f] * bits / 4, (WORD)(bits / 4), (WORD)bits, 0 };
                hr = IDirectSoundBuffer_SetFormat(prim, &pf);
                snprintf(w, sizeof(w), "%s, primary %lu/%d (%08lx)", n, hz[f], bits, hr);
                play(x->b, w);
            }
            IDirectSoundBuffer_Play(prim, 0, 0, DSBPLAY_LOOPING); snprintf(w, sizeof(w), "%s, primary played", n); play(x->b, w);
            IDirectSoundBuffer_Stop(prim); snprintf(w, sizeof(w), "%s, primary stopped", n); play(x->b, w);
            IDirectSoundBuffer_Stop(x->b);
        }
        IDirectSoundBuffer_Release(prim);
    }
    static const struct { const char *name; DWORD c; } sc[] = {
        { "headphones", DSSPEAKER_HEADPHONE }, { "mono", DSSPEAKER_MONO }, { "quad", DSSPEAKER_QUAD }, { "5.1", 6 },
        { "stereo, 5 degrees", DSSPEAKER_COMBINED(DSSPEAKER_STEREO, 5) }, { "stereo, 180 degrees", DSSPEAKER_COMBINED(DSSPEAKER_STEREO, 180) }, { "stereo", DSSPEAKER_STEREO } };
    place(e.d, 60, 0, 1);
    for (int k = 0; k < 7; k++) {
        DWORD got = 0;
        hr = IDirectSound8_SetSpeakerConfig(s_ds, sc[k].c);
        IDirectSound8_GetSpeakerConfig(s_ds, &got);
        P("SetSpeakerConfig %s %08lx, then %lx\n", sc[k].name, hr, got);
        snprintf(w, sizeof(w), "3D at 60, speakers %s", sc[k].name); play(e.b, w);
    }
    drop(&s); drop(&e); drop(&src);
}

static void out(void)
{
    static const DWORD r[] = { 11025, 22050, 44100, 48000 };
    char w[64];
    for (int d3 = 0; d3 < 2; d3++) for (int k = 0; k < 4; k++) {
        snprintf(w, sizeof(w), "%s, %lu Hz, noise", d3 ? "3D" : "2D", r[k]);
        snd s = make(w, NOISE, 0, d3 ? DSBCAPS_CTRL3D : 0, r[k], 1, 16, r[k] / 4, 0);
        if (!s.b) continue;
        loop(&s); Sleep(300); octaves(w);
        drop(&s);
        snprintf(w, sizeof(w), "%s, %lu Hz, a tone", d3 ? "3D" : "2D", r[k]);
        s = make(w, TONE, 1000, d3 ? DSBCAPS_CTRL3D : 0, r[k], 1, 16, r[k], 0.25);
        if (!s.b) continue;
        loop(&s); Sleep(300); peaks(w);
        drop(&s);
    }
    snd s = sound(NOISE, 0, DSBCAPS_CTRL3D);
    loop(&s);
    for (int az = 0; az < 360; az += 45) {
        place(s.d, az, 0, 1); Sleep(200);
        snprintf(w, sizeof(w), "3D, azimuth %d", az);
        octaves(w);
    }
    drop(&s);
}

int main(int argc, char **argv)
{
    static const struct { const char *name; void (*f)(void); } part[] = {
        { "rates", rates }, { "formats", formats }, { "pitch", pitch }, { "ends", ends }, { "places", places }, { "moves", moves },
        { "loud", loud }, { "stream", stream }, { "cursors", cursors }, { "misc", misc }, { "out", out },
    };
    unsigned k = 0;
    while (k < sizeof(part) / sizeof(*part) && (argc < 2 || strcmp(argv[1], part[k].name))) k++;
    if (argc > 3) s_rate = atoi(argv[3]);
    if (k == sizeof(part) / sizeof(*part) || !layout(argc > 2 ? argv[2] : "stereo") || s_rate < 8000 || s_rate > 192000) {
        P("dsprobe <rates|formats|pitch|ends|places|moves|loud|stream|cursors|misc|out> [speakers] [rate]\n"); return 2;
    }
    P("dsprobe %s %s %d\n", argv[1], argc > 2 ? argv[2] : "stereo", s_rate);
    if (!begin(600)) return 1;
    DSBUFFERDESC pd = { sizeof(pd), DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D, 0, 0, NULL, { 0 } };
    IDirectSoundBuffer *prim = NULL;
    HRESULT hr = IDirectSound8_CreateSoundBuffer(s_ds, &pd, &prim, NULL);
    if (prim) hr = IDirectSoundBuffer_QueryInterface(prim, &IID_IDirectSound3DListener, (void **)&s_l);
    if (!s_l) { P("no listener: %08lx\n", hr); return 1; }
    part[k].f();
    P("END\n");
    ExitProcess(0);
}
