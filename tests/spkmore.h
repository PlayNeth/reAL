/* spkmore.h - sounds and measurements on top of spkout.h, for eaxprobe.c and dsprobe.c: noise, tones and clicks in any format, a
 * sound's octaves, its strongest frequencies, and how long a change of level takes.  CAPTURE is at least 9 * RATE. */
/* ------------------------------------------------------------------ sounds */
enum { NOISE, TONE, CLICK, BURST };
typedef struct { IDirectSoundBuffer *b; IDirectSound3DBuffer *d; IKsPropertySet *ks; } snd;
/* bits: 8, 16, 24 or 32, or 33 for float; n frames, `peak` for a tone's amplitude.  Every channel another noise, but the
 * same tone and click.  .b is NULL if the buffer isn't made; its result in *hr */
static snd sound_as(int kind, double hz, DWORD flags, DWORD rate, int ch, int bits, DWORD n, double peak, HRESULT *hr)
{
    snd s = { 0 };
    const int flt = bits == 33, by = flt ? 4 : bits / 8;
    WAVEFORMATEX f = { flt ? WAVE_FORMAT_IEEE_FLOAT : WAVE_FORMAT_PCM, (WORD)ch, rate, rate * by * ch, (WORD)(by * ch), (WORD)(by * 8), 0 };
    DSBUFFERDESC bd = { sizeof(bd), flags | DSBCAPS_CTRLVOLUME | DSBCAPS_GLOBALFOCUS | DSBCAPS_LOCSOFTWARE, n * by * ch, 0, &f, { 0 } };
    void *p; DWORD len;
    *hr = IDirectSound8_CreateSoundBuffer(s_ds, &bd, &s.b, NULL);
    if (!s.b) return s;
    if (FAILED(*hr = IDirectSoundBuffer_Lock(s.b, 0, 0, &p, &len, NULL, NULL, DSBLOCK_ENTIREBUFFER))) { IDirectSoundBuffer_Release(s.b); s.b = NULL; return s; }
    for (int c = 0; c < ch; c++) {
        unsigned seed = 4711 + 7919 * c;
        double b0 = 0, b1 = 0, b2 = 0;
        for (DWORD i = 0; i < n; i++) {
            double v = 0;
            if (kind == TONE) v = peak * sin(2 * 3.14159265358979 * hz * i / rate);
            else if (kind == CLICK) v = i == 0 ? 0.9 : 0;
            else {
                seed = seed * 1103515245u + 12345u;
                const double w = ((seed >> 8) & 0xffff) / 32768.0 - 1.0;
                b0 = 0.99765 * b0 + w * 0.0990460; b1 = 0.96300 * b1 + w * 0.2965164; b2 = 0.57000 * b2 + w * 1.0526913;
                v = (b0 + b1 + b2 + w * 0.1848) * 0.1;
            }
            v = v > 0.99 ? 0.99 : v < -0.99 ? -0.99 : v;
            BYTE *q = (BYTE *)p + (i * ch + c) * by;
            if (flt) { const float x = (float)v; memcpy(q, &x, 4); }
            else if (by == 1) *q = (BYTE)(128 + floor(v * 127.0 + 0.5));
            else if (by == 2) { const short x = (short)(v * 32767.0); memcpy(q, &x, 2); }
            else { const int x = (int)(v * 2147483647.0); memcpy(q, (const BYTE *)&x + 4 - by, by); }
        }
    }
    IDirectSoundBuffer_Unlock(s.b, p, len, NULL, 0);
    if (flags & DSBCAPS_CTRL3D) {
        IDirectSoundBuffer_QueryInterface(s.b, &IID_IDirectSound3DBuffer, (void **)&s.d);
        IDirectSoundBuffer_QueryInterface(s.b, &IID_IKsPropertySet, (void **)&s.ks);
        if (!s.d || !s.ks) { P("no 3D or no property set\n"); ExitProcess(1); }
        place(s.d, 0, 0, 1);
    }
    return s;
}
static snd sound(int kind, double hz, DWORD flags)
{
    HRESULT hr;                         /* (a tone goes round whole; a burst or a click plays once) */
    snd s = sound_as(kind, hz, flags, RATE, 1, 16, kind == TONE ? RATE : LOOP, 0.25, &hr);
    if (!s.b) { P("no buffer: %08lx\n", hr); ExitProcess(1); }
    return s;
}
static void drop(snd *s)
{
    IDirectSoundBuffer_Stop(s->b);
    if (s->ks) IKsPropertySet_Release(s->ks);
    if (s->d) IDirectSound3DBuffer_Release(s->d);
    IDirectSoundBuffer_Release(s->b);
}

/* ------------------------------------------------------------------ more measurements */
static void line(const double v[MAXCH][3])
{
    for (int c = 0; c < s_ch; c++) P(" %s %6.1f %6.1f %6.1f", s_names[c], v[c][0], v[c][1], v[c][2]);
    P("\n");
}
/* (long enough at any output rate to tell apart what a sound of a quarter of a second, going round, is made of: its
 * spectrum is then the same wherever the capture begins) */
#define FFTMAX 131072
static int s_fftn = 32768;
#define FFTN s_fftn
static double s_re[FFTMAX], s_im[FFTMAX], s_pw[MAXCH][FFTMAX / 2];
static void fft(void)
{
    for (int i = 1, j = 0; i < FFTN; i++) {
        int bit = FFTN >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { double t = s_re[i]; s_re[i] = s_re[j]; s_re[j] = t; }
    }
    memset(s_im, 0, sizeof(s_im));
    for (int len = 2; len <= FFTN; len <<= 1) {
        const double a = -2 * 3.14159265358979 / len;
        for (int k = 0; k < len / 2; k++) {
            const double wr = cos(a * k), wi = sin(a * k);
            for (int i = k; i < FFTN; i += len) {
                const int j = i + len / 2;
                const double tr = s_re[j] * wr - s_im[j] * wi, ti = s_re[j] * wi + s_im[j] * wr;
                s_re[j] = s_re[i] - tr; s_im[j] = s_im[i] - ti; s_re[i] += tr; s_im[i] += ti;
            }
        }
    }
}
static void spectrum(const char *what)  /* `what` captured: each speaker's power by bin, averaged over the time there is */
{
    s_fftn = s_rate > 96000 ? 131072 : s_rate > 48000 ? 65536 : 32768;
    capture(FFTN * 3);
    captured(what);
    memset(s_pw, 0, sizeof(s_pw));
    for (int c = 0; c < s_ch; c++) for (int part = 0; part < 5; part++) {
        for (int i = 0; i < FFTN; i++) s_re[i] = o.cap[part * FFTN / 2 + i][c] * (0.5 - 0.5 * cos(2 * 3.14159265358979 * i / FFTN));
        fft();
        /* (scaled so that the bins of a sound add up to its mean square) */
        for (int k = 1; k < FFTN / 2; k++) s_pw[c][k] += 2 * (s_re[k] * s_re[k] + s_im[k] * s_im[k]) / ((double)FFTN * FFTN * 0.375 * 5);
    }
}
__attribute__((unused)) static void octaves(const char *what)   /* three lines: 63..250, 500..2000 and 4000..16000 Hz */
{
    char w[64];
    double v[MAXCH][3];
    snprintf(w, sizeof(w), "%s, 63-250", what);
    spectrum(w);
    for (int part = 0; part < 3; part++) {
        for (int c = 0; c < s_ch; c++) for (int k = 0; k < 3; k++) {
            const double mid = 62.5 * (1 << (3 * part + k)), bin = (double)s_rate / FFTN;
            double sum = 0;
            for (int i = (int)(mid / 1.41421356 / bin); i < (int)(mid * 1.41421356 / bin) && i < FFTN / 2; i++) sum += s_pw[c][i];
            v[c][k] = db(sum);
        }
        if (part) { snprintf(w, sizeof(w), "%s, %s", what, part == 1 ? "500-2000" : "4000-16000"); P("%-44s", w); }
        line(v);
    }
}
__attribute__((unused)) static void peaks(const char *what)     /* the two strongest frequencies (Hz) with the first one's level between */
{
    double v[MAXCH][3];
    spectrum(what);
    for (int c = 0; c < s_ch; c++) {
        double *p = s_pw[c];
        for (int k = 0; k < 2; k++) {
            int at = 3;
            for (int i = 3; i < FFTN / 2 - 3; i++) if (p[i] > p[at]) at = i;
            double sum = 0, mom = 0;
            for (int i = at - 3; i <= at + 3; i++) { sum += p[i]; mom += p[i] * i; }
            if (!k) v[c][1] = db(sum);
            v[c][2 * k] = sum > 1e-9 ? mom / sum * s_rate / FFTN : 0;
            for (int i = at - 12; i <= at + 12; i++) if (i >= 0 && i < FFTN / 2) p[i] = 0;
        }
    }
    line(v);
}

/* the level before (dB), ms from 10% to 90% of the change, the level after */
__attribute__((unused)) static void step(const char *what)
{
    double v[MAXCH][3];
    captured(what);
    static double e[CAPTURE / 44];
    const int W = (int)(s_rate / 1000), n = (int)(o.capn / W);      /* (a period of the tone; in ms at 44.1 kHz nearly) */
    for (int c = 0; c < s_ch; c++) {
        for (int k = 0; k < n; k++) { double sum = 0; for (int i = 0; i < W; i++) sum += (double)o.cap[k * W + i][c] * o.cap[k * W + i][c]; e[k] = sqrt(sum / W); }
        double a = 0, b = 0;
        for (int k = 0; k < 40; k++) { a += e[k] / 40; b += e[n - 1 - k] / 40; }
        int from = 0, to = 0;
        for (int k = 0; k < n && !from; k++) if (fabs(e[k] - a) > 0.1 * fabs(b - a)) from = k + 1;
        for (int k = n - 1; k >= 0 && !to; k--) if (fabs(e[k] - b) > 0.1 * fabs(b - a)) to = k + 1;
        v[c][0] = db(a * a); v[c][1] = fabs(b - a) > 1e-4 && to >= from ? to - from + 1 : 0; v[c][2] = db(b * b);
    }
    line(v);
}

/* captured: how much of the sound is not its strongest frequency (within 40 Hz): each speaker's level, the rest's, and the
 * loudest jump from one sample to the next */
__attribute__((unused)) static void clean(const char *what)
{
    double v[MAXCH][3];
    spectrum(what);
    for (int c = 0; c < s_ch; c++) {
        int at = 3;
        double in = 0, out = 0, jump = 0;
        const double bin = (double)s_rate / FFTN;
        for (int i = 3; i < FFTN / 2; i++) if (s_pw[c][i] > s_pw[c][at]) at = i;
        for (int i = 3; i < FFTN / 2; i++) if (fabs((i - at) * bin) <= 40) in += s_pw[c][i]; else out += s_pw[c][i];
        for (UINT32 i = 1; i < o.capn; i++) { const double d = fabs((double)o.cap[i][c] - o.cap[i - 1][c]); if (d > jump) jump = d; }
        v[c][0] = db(in); v[c][1] = db(out); v[c][2] = db(jump * jump);
    }
    line(v);
}
