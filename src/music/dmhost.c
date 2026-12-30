/* reDM host: see dmhost.h.
 *
 * Audio: like DirectMusic's DirectSound sink, the synth is read in bus form (dry left/right and the reverb send)
 * into 16-bit stereo buffers: the dry one, and the shared reverb one whose Waves reverb we run ourselves before
 * writing it.  As in Windows 7's dsound.dll (sink 6efd878f/6efd7bf4): the standard reverb buffer is 16-bit stereo
 * on the one reverb-send bus, which is copied unchanged to both channels (6efdafe0) and then run through the buffer's
 * Waves reverb in place; the dry buffer interleaves the left and right buses (6efdb10c); no gain on either.
 * Both are reAL buffers, mixed (and resampled) by reAL's device like any game buffer.  The sink keeps a
 * fixed amount written ahead of the play cursor.
 * Time: the master clock follows the buffers' play position (so it never drifts from the audio), smoothed with
 * QueryPerformanceCounter between cursor reads; the latency clock is the time of the next sample to be written.
 * A CreatePort'ed port's own sink follows that clock (follow_master), and its latency clock is never before it. */
#include "../real.h"
#include "dmhost.h"

/* ------------------------------------------------------------------ the engine lock, as each thread holds it
 * One lock for every performance: segments, tracks, styles and bands are shared between performances (any of them
 * may play a segment another plays), so the lock that guards them while an engine thread reads them is the same for
 * all.  (A lock per performance left an application's edit to a segment unguarded against every performance but one,
 * and the COM objects had to guess which.)  dm_host_lock(h) takes it whatever h is.
 * reAL's lock order: whoever holds it never calls into the loader, a script or an application object that may (the
 * loader takes it inside a Load).  COM objects the engine lets go of while it is held are released once this thread's
 * outermost hold ends (dm_host_release_later). */
static CRITICAL_SECTION s_lock;
static INIT_ONCE s_lock_once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK lock_init(PINIT_ONCE o, PVOID p, PVOID *c)
{
    (void)o; (void)p; (void)c;
    InitializeCriticalSection(&s_lock);
    return TRUE;
}
static __thread int t_held;
static __thread struct deferred { struct deferred *next; IUnknown *u; } *t_deferred;
/* reAL: nodes of each thread's own for when there is no memory (a release made with the lock held could call the
 * loader or a script: the lock order's breach); set up at the thread's first hold, so that nothing is allocated for
 * them when memory is short (a __thread object can be, on its first use) */
#define SPARE 256           /* (the most waiting at once in tests/multiperf.c: 55) */
static __thread struct deferred t_spare[SPARE], *t_sparefree;
static __thread int t_spareinit;
static void spare_init(void)
{
    for (int i = 0; i < SPARE; i++) { t_spare[i].next = t_sparefree; t_sparefree = &t_spare[i]; }
    t_spareinit = 1;
}
static void host_enter(dm_host *h);
static void host_leave(dm_host *h);
void dm_host_release_later(void *unk)
{
    IUnknown *u = unk;
    if (!u) return;
    if (t_held <= 0) { IUnknown_Release(u); return; }      /* (not held: now) */
    struct deferred *d = malloc(sizeof(*d));
    if (!d && (d = t_sparefree)) t_sparefree = d->next;
    if (!d) {           /* (no memory and the spares all in use: now, against the lock order rather than leak it) */
        LOG_INFO("music: out of memory: a COM object released with the engine lock held");
        IUnknown_Release(u);
        return;
    }
    d->u = u; d->next = t_deferred; t_deferred = d;
}
static void drain_deferred(void)
{
    while (t_deferred && !t_held) {
        struct deferred *d = t_deferred;
        t_deferred = d->next;
        IUnknown *u = d->u;
        if ((uintptr_t)d - (uintptr_t)t_spare < sizeof(t_spare)) { d->next = t_sparefree; t_sparefree = d; }  /* (a spare) */
        else free(d);
        IUnknown_Release(u);
    }
}
#include "msynth.h"
#include "wavesrev.h"
#include "sf2dls.h"
#include "../fx.h"
#include <stdio.h>
#include <math.h>
#include <float.h>
#include <string.h>

#define AHEAD_MS 80         /* written ahead of the play cursor */
#define BUF_MS 1000
#define NTIMES 64           /* a follower's: how many of the last events' times are remembered (ref_sample) */

/* the sink's buffers: [0] the shared stereo (dry) buffer, [1] the shared reverb buffer, then the audiopaths' own
 * (their configurations', standard paths' included).  Each takes one bus per channel (DirectX 8 sink:
 * IDirectSoundSource::Read into the bus buffers) */
enum { HB_DRY, HB_REVERB, HB_CFG };
#define MAXHB 64
#define BLOCK 256           /* frames a sink pass renders at a time */
/* HB_CFG: a buffer an audiopath configuration describes (dm_host_buffer_new): its buses (none: a mix-in, fed by the
 * sends of other buffers), its effects run on each block before it is written (as dsound's sink does, 6efd878f) */
typedef struct {
    rl_buffer *b; int kind, nch, refs; uint32_t bus[2], func[2];
    int nbus;
    int app;                        /* IDirectSoundConnect::CreateSoundBuffer's: gone once the application lets go */
    rl_fxchain *fx;
    int mixin;
    GUID guid;
    uint32_t seq;
    uint32_t dsbus[2], dsorder;     /* the buses' ids as dsound's sink numbers them (1, 2, ... as buffers are made: the
                                     * reverb buffer's first) and the buffer's place in its list (IDirectSoundConnect) */
    int hasacc;                     /* +0x124: a send wrote to acc this block */
    int16_t acc[BLOCK * 2];         /* +0x120 */
} hbuf;

struct dm_host;
static void ds_number(struct dm_host *h, hbuf *x);
struct dm_host {
    dm_perf *pf;
    int dx7port;            /* a DirectX 7 synth port (dmusic's for DMUS_PORTPARAMS without the audiopath feature, and
                             * Init's): no waves (DownloadWave, AllocVoice E_NOTIMPL, 7718c7fe / 7718c858) */
    int inactive;           /* dm_host_activate */
    int64_t started;        /* the sample it was last activated at */
    msynth *syn;
    dls_port *dls;
    wavesrev *rev;
    float wet_to[2], wet_at[2];  /* the reverb's sides' volume (midiOutSetVolume): wanted, reached */
    uint32_t rate;
    rl_device *dev;
    rl_buffer *dry, *wet;
    int interp;                         /* 1 + RL_INTERP_*: the sink buffers' resampler (dm_host_set_interp), or 0 */
    int unlimited;                      /* the sink buffers go round the device's limiter (dm_host_set_unlimited) */
    int64_t lead;                       /* frames dm_host_midi stamps further ahead (dm_host_set_xp) */
    hbuf hb[MAXHB];
    uint32_t nextbus, nextseq;
    uint32_t nextdsbus, nextdsorder;    /* IDirectSoundConnect's bus ids and buffer order */
    int fixes;                          /* REDM_NOFIXES unset */
    rl_buffer *primary;
    int buslog, peak[MAXHB];        /* REDM_BUSLOG: each sink buffer's peak, once a second */
    uint32_t bufframes;
    /* clock */
    LARGE_INTEGER qpf, qlast;
    rtime_t rt0, lastclock;
    struct dm_host *mnext;              /* (s_masters) */
    int follows, led;                   /* dm_host_follow_master; its clock has been set to the master clock's */
    const struct dm_host *leader;       /* whose that was (compared only; NULL: the processor's) */
    rtime_t lastlat;                    /* the latency clock's last time, with follows */
    struct { rtime_t rt; int64_t s; } times[NTIMES];   /* the last events' and their samples (ref_sample) */
    uint32_t ntimes;                    /* how many came */
    int64_t played, written;
    int64_t mlast;                      /* dm_host_midi: the last message's sample */
    LARGE_INTEGER mq;                   /* and when it came (QPC; 0: none yet) */
    DWORD lastcur;
    /* threads */
    HANDLE th[3], ev[2], quit;
    DWORD tid[3];
    volatile LONG stop;
    int noreverb;
    FILE *dump;                 /* REDM_DUMP=file: raw 16-bit stereo of the dry + wet output (debugging) */
    /* sink_pass's bus buffers (per host: each performance's host renders on its own thread) */
    uint32_t sids[2 * MAXHB], sfn[2 * MAXHB];
    int32_t spitch[2 * MAXHB];
    int16_t stmp[2 * MAXHB][BLOCK], sout[BLOCK * 2];
    /* the waves downloaded to this host's synth (see port_wave_download) and the next ids */
    struct hwdl *wdls;
    uint32_t waveid, voiceid;
};

/* ------------------------------------------------------------------ clocks */
static rtime_t host_clock(void *ctx)
{
    dm_host *h = ctx;
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    int64_t since = (int64_t)((double)(c.QuadPart - h->qlast.QuadPart) * 1e7 / (double)h->qpf.QuadPart);
    if (since > 200000) since = 200000;         /* at most 20 ms past the last cursor reading */
    if (since < 0) since = 0;
    rtime_t t = h->rt0 + h->played * 10000000 / h->rate + since;
    if (t < h->lastclock) t = h->lastclock;
    h->lastclock = t;
    return t;
}

/* the performances' hosts, oldest first, and the last time given (under the engine lock) */
static dm_host *s_masters;
static rtime_t s_mastlast;
static int s_mastheld;                  /* the clock is behind that time, and stands until it is past it */
static rtime_t qpc_time(void)
{
    static LARGE_INTEGER f;             /* (the engine lock) */
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (rtime_t)((double)c.QuadPart * 1e7 / (double)f.QuadPart);
}
rtime_t dm_master_time(void)
{
    dm_engine_lock();
    rtime_t t = s_masters ? host_clock(s_masters) : qpc_time();
    s_mastheld = t < s_mastlast;
    if (s_mastheld) t = s_mastlast;
    s_mastlast = t;
    dm_engine_unlock();
    return t;
}
void dm_host_set_master(dm_host *h)
{
    dm_engine_lock();
    dm_host **p = &s_masters;
    while (*p) p = &(*p)->mnext;
    *p = h;
    dm_engine_unlock();
}
static void drop_master(dm_host *h)
{
    dm_engine_lock();
    for (dm_host **p = &s_masters; *p; p = &(*p)->mnext) if (*p == h) { *p = h->mnext; break; }
    dm_engine_unlock();
}
void dm_host_follow_master(dm_host *h) { host_enter(h); h->follows = 1; host_leave(h); }

/* The play cursor read into the host's clock; the ms since the last time, or below 0 when it can't be */
static double read_cursor(dm_host *h)
{
    DWORD play = 0, wr = 0;
    if (FAILED(IDirectSoundBuffer8_GetCurrentPosition(&h->dry->IDirectSoundBuffer8_iface, &play, &wr))) return -1;
    play /= 4;
    h->played += (play + h->bufframes - h->lastcur) % h->bufframes;
    h->lastcur = play;
    const LARGE_INTEGER before = h->qlast;
    QueryPerformanceCounter(&h->qlast);
    return (double)(h->qlast.QuadPart - before.QuadPart) * 1e3 / (double)h->qpf.QuadPart;
}

/* The sink's clock counts the samples played, and falls behind the master clock when the output stalls (or has only just
 * started): what comes at the master clock's times would be that much late from then on.  dsound's sink (6efd8d7e,
 * 6efdca0a, 6efdc88f) moves its samples' times by 1/100 of the error each pass, 10 ms apart, and by all of it at first
 * and when it had no pass for longer than its buffer.  Here also by all of it when the master clock is another one or its
 * output hasn't started, with what is queued kept at its times.  ms: the time since the last pass (the cursor's steps are
 * 10 ms or so: it may have gone round before a whole buffer's time). */
static void follow_master(dm_host *h, double ms)
{
    dm_host *m = s_masters;
    if (m) read_cursor(m);              /* (its own pass may be as late as this one was: its clock stops 20 ms after one) */
    const rtime_t err = dm_master_time() - (h->rt0 + h->played * 10000000 / h->rate);
    if (h->led && h->leader == m && h->played && (!m || m->played) && !s_mastheld && ms <= BUF_MS - 50) {
        h->rt0 += (rtime_t)((double)err * ms / 1000);
        return;
    }
    h->led = 1;
    h->leader = m;
    const int64_t d = err * h->rate / 10000000;     /* (whole samples: the rest is left to the next pass) */
    if (!d) return;
    h->rt0 += d * 10000000 / h->rate;
    msynth_delay(h->syn, -d);
    h->started -= d;
    for (int i = 0; i < NTIMES; i++) h->times[i].s -= d;
}

/* The sample of an event's time.  A follower's clock is moved a little each pass, so events sent apart for one time (a
 * note's end and the next one's start) could come out in the other order, and the end take the new note, as with
 * Microsoft's.  (fixes) each keeps its place among the last ones. */
static int64_t ref_sample(dm_host *h, rtime_t rt)
{
    int64_t s = (rt - h->rt0) * h->rate / 10000000;
    const rtime_t day = 864000000000, ahead = rt - h->rt0 - h->played * 10000000 / h->rate;
    if (!h->follows || !h->fixes || ahead > day || ahead < -day) return s;     /* (a nonsense time doesn't bind the others) */
    const int n = h->ntimes < NTIMES ? (int)h->ntimes : NTIMES;
    int64_t lo = INT64_MIN, hi = INT64_MAX;
    for (int i = 0; i < n; i++) {
        if (h->times[i].rt == rt) {         /* (the newest again) */
            const uint32_t k = (h->ntimes - 1) % NTIMES;
            s = h->times[i].s;
            for (uint32_t j = i; j != k; j = (j + 1) % NTIMES) h->times[j] = h->times[(j + 1) % NTIMES];
            h->times[k].rt = rt;
            h->times[k].s = s;
            return s;
        }
        if (h->times[i].rt < rt) { if (h->times[i].s > lo) lo = h->times[i].s; }
        else if (h->times[i].s < hi) hi = h->times[i].s;
    }
    if (s < lo) s = lo;
    if (s > hi) s = hi;
    const uint32_t k = h->ntimes++ % NTIMES;
    h->times[k].rt = rt;
    h->times[k].s = s;
    if (h->ntimes == 2 * NTIMES) h->ntimes = NTIMES;
    return s;
}

static uint32_t host_msec(void *ctx) { (void)ctx; return timeGetTime(); }
static void host_signal(void *ctx, int t) { dm_host *h = ctx; SetEvent(h->ev[t]); }

/* ------------------------------------------------------------------ the synth port */
/* a synth not active takes no events: whatever isn't a note (a program, a volume) is lost with the notes, and the music
 * comes back with the wrong instruments.  (fixes) it takes them all, muted */
static int refuses(const dm_host *h) { return h->inactive && !h->fixes; }

static rtime_t latency(dm_host *h)
{
    rtime_t t = h->rt0 + h->written * 10000000 / h->rate;
    if (!h->follows) return t;
    const rtime_t m = dm_master_time(); /* (dsound's is never before the master clock either) */
    if (t < m) t = m;
    if (t < h->lastlat) t = h->lastlat; /* (the clock may have been moved back) */
    return h->lastlat = t;
}
static int port_latency(void *ctx, rtime_t *t)
{
    dm_host *h = ctx;
    if (refuses(h)) return 0;
    *t = latency(h);
    return 1;
}

static void port_play(void *ctx, const dm_event *ev, int n)
{
    dm_host *h = ctx;
    if (refuses(h)) return;
    for (int i = 0; i < n; i++) {
        const int64_t t = ref_sample(h, ev[i].rt);
        msynth_midi(h->syn, t, ev[i].data, ev[i].len, ev[i].group);
    }
}

static void port_priority(void *ctx, uint32_t g, uint32_t ch, uint32_t prio) { msynth_set_priority(((dm_host *)ctx)->syn, g, ch, prio); }

static void *port_download(void *ctx, dm_collection *c, uint32_t patch, int sp, uint32_t np, const uint32_t *r, int nr, int *hr)
{
    void *d = dls_port_download(((dm_host *)ctx)->dls, c, patch, sp, np, r, nr, hr);
    if (!d) LOG_INFO("music: download of instrument %08x failed (%08x%s)", patch, *hr,
                     *hr == (int)0x88781129 ? ": it has no articulation, Microsoft's synth refuses it too" : "");
    return d;
}
static void port_unload(void *ctx, void *handle) { dls_port_unload(((dm_host *)ctx)->dls, handle); }
static void port_assign(void *ctx, uint32_t g, uint32_t c, const uint32_t *buses, uint32_t n) { msynth_assign_buses(((dm_host *)ctx)->syn, g, c, buses, n); }
static int sink_dl(void *ctx, const void *buf, uint32_t size, void **handle)
{
    int r = msynth_download(((dm_host *)ctx)->syn, buf, size, handle);
    if (r == 1) {
        const uint32_t *h = buf;    /* DMUS_DOWNLOADINFO + offset table; offset 0 is the DMUS_INSTRUMENT (patch first) */
        uint32_t patch = size >= 20 && h[4] + 4 <= size ? *(const uint32_t *)((const uint8_t *)buf + h[4]) : 0;
        LOG_INFO("music: instrument %08x has regions without articulation (Microsoft's synth refuses it): "
                 "playing them with the DLS default articulation", patch);
    }
    if (r < 0) LOG_INFO("music: synth refused a %s download (%d, %u bytes)", size >= 4 && *(const uint32_t *)buf == 2 ? "wave" : "instrument", r, size);
    return r;
}
static void sink_ul(void *ctx, void *handle) { msynth_unload(((dm_host *)ctx)->syn, handle); }


/* ------------------------------------------------------------------ the synth port's waves (dmusic.dll): a wave is
 * downloaded as dmusic does a one-shot wave (77192536 / 771934f7 / 77193799): one buffer per channel (type 6, the
 * whole channel) and one articulation per channel (type 4: the channel's bus, multichannel option when stereo); a
 * voice plays every channel (771945bd), with consecutive voice ids.  A wave already downloaded is shared (77192735).
 * Waves stream in dmusic when they ask to; here every wave is whole in memory, which plays the same. */
typedef struct hwdl {
    struct hwdl *next;
    int refs;
    dm_wave *w;
    uint32_t nch, rate;
    void *buf[8], *art[8];
    uint32_t artid[8];
} hwdl;
typedef struct { hwdl *dl; uint32_t id, chan, group; uint64_t start, ls, le; } hvoice;
/* the list and the ids are the host's: a download lives in one host's synth, never to be shared with another's */

static void hwdl_release(dm_host *h, hwdl *d)
{
    if (--d->refs > 0) return;
    for (hwdl **p = &h->wdls; *p; p = &(*p)->next) if (*p == d) { *p = d->next; break; }
    for (uint32_t c = 0; c < d->nch; c++) {
        if (d->art[c]) msynth_unload(h->syn, d->art[c]);
        if (d->buf[c]) msynth_unload(h->syn, d->buf[c]);
    }
    dm_wave_release(d->w);
    free(d);
}

/* one channel of a wave (8 or 16-bit), under the engine lock: a copy sized at run time per sample took 13 ms a minute of
 * stereo, longer for a whole song than the sink is ahead */
static void wave_channel(uint8_t *o, const dm_wave *w, uint32_t bps, uint32_t c)
{
    const uint32_t n = w->frames, nch = w->channels;
    if (nch == 1) memcpy(o, w->data, n * bps);
    else if (bps == 2) for (uint32_t k = 0; k < n; k++) ((int16_t *)o)[k] = ((const int16_t *)w->data)[k * nch + c];
    else for (uint32_t k = 0; k < n; k++) o[k] = w->data[k * nch + c];
}
static void *port_wave_download(void *ctx, dm_wave *w, rtime_t hint, int *hr)
{
    dm_host *h = ctx;
    (void)hint;
    if (h->dx7port) { *hr = (int)0x80004001; return NULL; }
    if (!w->streaming)
        for (hwdl *d = h->wdls; d; d = d->next) if (d->w == w) { d->refs++; *hr = 0; return d; }
    if (w->channels == 0 || w->channels > 8) { *hr = (int)0x8878112a; return NULL; }
    hwdl *d = calloc(1, sizeof(*d));
    if (!d) { *hr = (int)0x8007000e; return NULL; }
    d->refs = 1; d->w = w; dm_wave_addref(w);
    d->nch = w->channels; d->rate = w->rate;
    uint32_t bps = w->bits / 8, bytes = w->frames * bps;
    for (uint32_t c = 0; c < d->nch; c++) {
        /* DMUS_DOWNLOADINFO + 2 offsets + DMUS_WAVEDATA (771927fe) */
        uint32_t size = 0x1c + ((bytes + 3) & ~3u);
        uint32_t *b = calloc(1, size + 4);
        if (!b) { *hr = (int)0x8007000e; d->nch = c; hwdl_release(h, d); return NULL; }
        uint32_t bid = h->waveid++;
        b[0] = 6; b[1] = bid; b[2] = 2; b[3] = size; b[4] = 0x18; b[5] = 0x1c; b[6] = bytes;
        wave_channel((uint8_t *)(b + 7), w, bps, c);
        int r = msynth_download(h->syn, b, size, &d->buf[c]);
        free(b);
        if (r < 0) { *hr = (int)0x80004005; d->nch = c; hwdl_release(h, d); return NULL; }
        /* the articulation (77192ff8): DMUS_WAVEARTDL, WAVEFORMATEX, the buffer's id */
        uint32_t a[32] = { 0 };
        uint32_t aid = h->waveid++;
        a[0] = 4; a[1] = aid; a[2] = 3; a[3] = 0x50; a[4] = 0x1c; a[5] = 0x30; a[6] = 0x44;
        a[7] = 1; a[8] = c; a[9] = 1; a[10] = 0; a[11] = d->nch > 1 ? 2 : 0;
        uint8_t *wf = (uint8_t *)(a + 12);
        uint16_t v16;
        v16 = 1; memcpy(wf, &v16, 2);
        v16 = (uint16_t)d->nch; memcpy(wf + 2, &v16, 2);
        memcpy(wf + 4, &w->rate, 4);
        uint32_t avg = w->rate * bps * d->nch; memcpy(wf + 8, &avg, 4);
        v16 = (uint16_t)(bps * d->nch); memcpy(wf + 12, &v16, 2);
        v16 = w->bits; memcpy(wf + 14, &v16, 2);
        a[17] = bid;
        r = msynth_download(h->syn, a, 0x50, &d->art[c]);
        if (r < 0) { *hr = (int)0x80004005; d->nch = c + 1; hwdl_release(h, d); return NULL; }
        d->artid[c] = aid;
    }
    d->next = h->wdls; h->wdls = d;
    *hr = 0;
    return d;
}
static void port_wave_unload(void *ctx, void *dl) { hwdl_release(ctx, dl); }

static void *port_voice_alloc(void *ctx, void *dl, uint32_t chan, uint32_t group, rtime_t start, uint32_t ls,
                              uint32_t le, int *hr)
{
    dm_host *h = ctx;
    hwdl *d = dl;
    if (h->dx7port) { *hr = (int)0x80004001; return NULL; }
    hvoice *v = calloc(1, sizeof(*v));
    if (!v) { *hr = (int)0x8007000e; return NULL; }
    v->dl = d; d->refs++;
    /* consecutive ids (77193fa9), from 1 and never 0xffffffff: the synth's MIDI voices have -1 */
    if (h->voiceid == 0 || h->voiceid > 0xffffffffu - 16) h->voiceid = 1;
    v->id = h->voiceid; h->voiceid += d->nch;
    v->chan = chan; v->group = group;
    v->start = (uint64_t)((uint64_t)d->rate * (uint64_t)start / 10000000);   /* 77192f56 */
    v->ls = ls; v->le = le;
    *hr = 0;
    return v;
}
static int64_t rt_sample(dm_host *h, rtime_t rt) { return rt ? ref_sample(h, rt) : 0; }
static int port_voice_play(void *ctx, void *voice, rtime_t rt, int32_t pitch, int32_t vol)
{
    dm_host *h = ctx;
    hvoice *v = voice;
    if (refuses(h)) return 0;
    for (uint32_t c = 0; c < v->dl->nch; c++)
        msynth_play_voice(h->syn, rt_sample(h, rt), v->id + c, v->group, v->chan, v->dl->artid[c], pitch, vol, v->start, v->ls, v->le);
    return 0;
}
static int port_voice_stop(void *ctx, void *voice, rtime_t rt)
{
    dm_host *h = ctx;
    hvoice *v = voice;
    for (uint32_t c = 0; c < v->dl->nch; c++) msynth_stop_voice(h->syn, rt_sample(h, rt), v->id + c);
    return 0;
}
static void port_voice_free(void *ctx, void *voice)
{
    hvoice *v = voice;
    hwdl_release(ctx, v->dl);
    free(v);
}

/* the synth port's operations, and those of a port the performance removed (RemovePort): nothing goes to its synth,
 * while what was already there is still let go of */
static const dm_portops s_portops = { port_latency, port_play, port_priority, port_download, port_unload, port_assign,
                                      port_wave_download, port_wave_unload, port_voice_alloc, port_voice_play,
                                      port_voice_stop, port_voice_free };
static int off_latency(void *ctx, rtime_t *t) { (void)ctx; (void)t; return 0; }
static void off_play(void *ctx, const dm_event *ev, int n) { (void)ctx; (void)ev; (void)n; }
static void off_priority(void *ctx, uint32_t g, uint32_t ch, uint32_t prio) { (void)ctx; (void)g; (void)ch; (void)prio; }
static void *off_download(void *ctx, dm_collection *c, uint32_t patch, int sp, uint32_t np, const uint32_t *r, int nr, int *hr)
{
    (void)ctx; (void)c; (void)patch; (void)sp; (void)np; (void)r; (void)nr;
    *hr = (int)0x80004005;
    return NULL;
}
static void off_assign(void *ctx, uint32_t g, uint32_t c, const uint32_t *buses, uint32_t n) { (void)ctx; (void)g; (void)c; (void)buses; (void)n; }
static void *off_wave_download(void *ctx, dm_wave *w, rtime_t hint, int *hr) { (void)ctx; (void)w; (void)hint; *hr = (int)0x80004005; return NULL; }
static void *off_voice_alloc(void *ctx, void *dl, uint32_t chan, uint32_t group, rtime_t start, uint32_t ls, uint32_t le, int *hr)
{
    (void)ctx; (void)dl; (void)chan; (void)group; (void)start; (void)ls; (void)le;
    *hr = (int)0x80004005;
    return NULL;
}
static int off_voice_play(void *ctx, void *voice, rtime_t rt, int32_t pitch, int32_t vol) { (void)ctx; (void)voice; (void)rt; (void)pitch; (void)vol; return 0; }
static const dm_portops s_offops = { off_latency, off_play, off_priority, off_download, port_unload, off_assign,
                                     off_wave_download, port_wave_unload, off_voice_alloc, off_voice_play,
                                     port_voice_stop, port_voice_free };

/* ------------------------------------------------------------------ the sink */
/* the standard buffers' formats as dmime asks for them (7732084b): 16-bit at the synth rate */
static rl_buffer *make_buffer_ex(dm_host *h, int nch, DWORD flags, const GUID *alg3d)
{
    WAVEFORMATEX wf = { WAVE_FORMAT_PCM, (WORD)nch, h->rate, h->rate * 2 * nch, (WORD)(2 * nch), 16, 0 };
    DSBUFFERDESC d;
    memset(&d, 0, sizeof(d));
    d.dwSize = sizeof(d);
    d.dwFlags = flags | DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_LOCSOFTWARE;
    d.dwBufferBytes = h->bufframes * 2 * nch;
    d.lpwfxFormat = &wf;
    if (alg3d) d.guid3DAlgorithm = *alg3d;
    rl_buffer *b = NULL;
    if (FAILED(rl_buffer_create(h->dev, NULL, &d, &b))) return NULL;
    if (h->interp) rl_buffer_set_interp(b, h->interp - 1);
    if (h->unlimited) rl_buffer_set_unlimited(b, TRUE);
    return b;
}
static rl_buffer *make_buffer(dm_host *h) { return make_buffer_ex(h, 2, DSBCAPS_GLOBALFOCUS | DSBCAPS_CTRLVOLUME, NULL); }

static void write_buffer(rl_buffer *b, uint32_t frame, const int16_t *src, uint32_t n, int nch)
{
    void *p1, *p2;
    DWORD n1, n2;
    uint32_t fb = 2 * nch;
    if (FAILED(IDirectSoundBuffer8_Lock(&b->IDirectSoundBuffer8_iface, frame * fb, n * fb, &p1, &n1, &p2, &n2, 0))) return;
    memcpy(p1, src, n1);
    if (p2) memcpy(p2, (const BYTE *)src + n1, n2);
    IDirectSoundBuffer8_Unlock(&b->IDirectSoundBuffer8_iface, p1, n1, p2, n2);
}

static void clear_buffer(rl_buffer *b)
{
    void *p1;
    DWORD n1;
    if (FAILED(IDirectSoundBuffer8_Lock(&b->IDirectSoundBuffer8_iface, 0, 0, &p1, &n1, NULL, NULL, DSBLOCK_ENTIREBUFFER))) return;
    memset(p1, 0, n1);
    IDirectSoundBuffer8_Unlock(&b->IDirectSoundBuffer8_iface, p1, n1, NULL, 0);
}

/* the buffers IDirectSoundConnect::CreateSoundBuffer made that the application has let go of: dsound's sink drops a
 * buffer of its own when the buffer goes (only the host's reference left: nobody else can take one) */
static void hb_reap(dm_host *h)
{
    for (int k = 2; k < MAXHB; k++) {
        hbuf *x = &h->hb[k];
        if (!x->b || !x->app) continue;
        IDirectSoundBuffer8 *b = &x->b->IDirectSoundBuffer8_iface;
        IDirectSoundBuffer8_AddRef(b);
        if (IDirectSoundBuffer8_Release(b) != 1) continue;
        rl_fxchain *fx = x->fx;
        memset(x, 0, sizeof(*x));
        rl_fxchain_free(fx);
        IDirectSoundBuffer8_Stop(b);
        IDirectSoundBuffer8_Release(b);
    }
}
/* midiOutSetVolume's two sides on the reverb's: its send is one, at full volume, so what still rings follows a change
 * too.  A change goes over the block (no step) */
static void wet_sides(dm_host *h, int16_t *v, uint32_t n)
{
    for (int c = 0; c < 2; c++) {
        const float a = h->wet_at[c], b = h->wet_to[c];
        if (a == 1.0f && b == 1.0f) continue;
        for (uint32_t i = 0; i < n; i++)
            v[2 * i + c] = (int16_t)lrintf((float)v[2 * i + c] * (a + (b - a) * (float)(i + 1) / (float)n));
        h->wet_at[c] = b;
    }
}
static void sink_pass(dm_host *h)
{
    hb_reap(h);
    const double ms = read_cursor(h);
    if (ms < 0) return;
    if (h->follows) follow_master(h, ms);
    int64_t target = h->played + (int64_t)h->rate * AHEAD_MS / 1000;
    if (h->written < h->played) {           /* fell behind: skip */
        h->written = h->played;
        msynth_seek(h->syn, h->written);
    }
    uint32_t *ids = h->sids, *fn = h->sfn;
    int32_t *pitch = h->spitch;
    int16_t (*tmp)[BLOCK] = h->stmp, *out = h->sout;
    int16_t *bufs[2 * MAXHB];
    int nb = 0, first[MAXHB];
    for (int k = 0; k < MAXHB; k++) {
        hbuf *x = &h->hb[k];
        first[k] = nb;
        if (!x->b) continue;
        int32_t pc = x->kind == HB_CFG ? rl_buffer_sink_cents(x->b) : 0;
        int nbus = x->kind == HB_CFG ? x->nbus : x->nch;
        for (int c = 0; c < nbus; c++) { ids[nb] = x->bus[c]; fn[nb] = x->func[c]; pitch[nb] = pc; bufs[nb] = tmp[nb]; nb++; }
    }
    /* the order buffers are written in: the configured mix-ins last, newest first (a send's target was made before it) */
    int order[MAXHB], no = 0, nm;
    for (int k = 0; k < MAXHB; k++) if (h->hb[k].b && !h->hb[k].mixin) order[no++] = k;
    nm = no;
    for (int k = 0; k < MAXHB; k++) if (h->hb[k].b && h->hb[k].mixin) {
        int j = no++;
        while (j > nm && h->hb[order[j - 1]].seq < h->hb[k].seq) { order[j] = order[j - 1]; j--; }
        order[j] = k;
    }
    while (h->written < target) {
        uint32_t n = (uint32_t)(target - h->written);
        if (n > BLOCK) n = BLOCK;
        for (int k = 0; k < nb; k++) memset(tmp[k], 0, n * sizeof(int16_t));
        if (refuses(h)) msynth_seek(h->syn, h->written + n);    /* (its synth stands still) */
        else msynth_read(h->syn, bufs, ids, fn, pitch, nb, n);
        uint32_t at = (uint32_t)(h->written % h->bufframes);
        int16_t dry[BLOCK * 2], v[BLOCK * 2];
        for (int k = 0; k < MAXHB; k++) h->hb[k].hasacc = 0;
        for (int oi = 0; oi < no; oi++) {
            int k = order[oi];
            hbuf *x = &h->hb[k];
            const int16_t *a = tmp[first[k]], *b2 = x->nch > 1 ? tmp[first[k] + 1] : NULL;
            switch (x->kind) {
            case HB_CFG: {                          /* 6efd7afc: the buses (or what was sent), the effects, written */
                if (x->mixin) {
                    if (x->hasacc) memcpy(out, x->acc, n * 2 * x->nch);
                    else memset(out, 0, n * 2 * x->nch);
                } else if (x->nbus == 1) {
                    for (uint32_t i = 0; i < n; i++) for (int c = 0; c < x->nch; c++) out[i * x->nch + c] = a[i];
                } else {
                    const int16_t *b1 = tmp[first[k] + 1];
                    for (uint32_t i = 0; i < n; i++) {
                        if (x->nch == 2) { out[2 * i] = a[i]; out[2 * i + 1] = b1[i]; }
                        else out[i] = a[i];
                    }
                }
                if (x->fx) rl_fxchain_process_at(x->fx, (BYTE *)out, n * 2 * x->nch, h->rt0 + h->written * 10000000 / h->rate);
                write_buffer(x->b, at, out, n, x->nch);
                b2 = NULL;
                break;
            }
            case HB_DRY:                            /* two buses interleaved (a mono host's one bus, twice) */
                for (uint32_t i = 0; i < n; i++) { out[2 * i] = a[i]; out[2 * i + 1] = b2 ? b2[i] : a[i]; }
                memcpy(dry, out, n * 4);
                write_buffer(x->b, at, out, n, 2);
                break;
            case HB_REVERB:                         /* the mono send to both channels, then the Waves reverb */
                for (uint32_t i = 0; i < n; i++) v[2 * i] = v[2 * i + 1] = a[i];
                if (h->noreverb) memset(v, 0, n * 4);
                else wavesrev_stereo16(h->rev, v, n);
                wet_sides(h, v, n);
                write_buffer(x->b, at, v, n, 2);
                break;
            }
            if (h->buslog && x->kind != HB_CFG) for (uint32_t i = 0; i < n * x->nch; i++) {
                int v2 = (x->nch > 1 ? (i & 1 ? b2 : a)[i / 2] : a[i]);
                if (v2 < 0) v2 = -v2;
                if (v2 > h->peak[k]) h->peak[k] = v2;
            }
        }
        if (h->dump) {
            int16_t mix[BLOCK * 2];
            for (uint32_t k = 0; k < 2 * n; k++) { int x = dry[k] + v[k]; mix[k] = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x); }
            fwrite(mix, 4, n, h->dump);
        }
        h->written += n;
        if (h->buslog && h->written / h->rate != (h->written - n) / h->rate) {
            for (int k = 0; k < MAXHB; k++) if (h->hb[k].b) { LOG_INFO("music: bus buffer %d (kind %d) peak %d", k, h->hb[k].kind, h->peak[k]); h->peak[k] = 0; }
        }
    }
}

/* IDirectMusicPort::Activate, to dmsynth's (7748f860): off, it frees every voice (77484ef0) and refuses events, and
 * dsound's sink stops and clears its buffers (6efd6fb7).  Here the buffers go on, silent: the host's clock is theirs.
 * On again, that sink counts its samples from 0 once more, so what was still queued comes late by all the time from
 * one activation to the next: a stray note minutes on.  (fixes) it is played in time, the notes due meanwhile lost. */
void dm_host_activate(dm_host *h, int on)
{
    host_enter(h);
    if (h->inactive == !on) { host_leave(h); return; }
    h->inactive = !on;
    if (h->fixes) msynth_mute(h->syn, !on);
    if (on) {
        if (!h->fixes) {
            msynth_delay(h->syn, h->written - h->started);
            msynth_stats_restart(h->syn);
        }
        h->started = h->written;
    } else {
        const unsigned int cw = rl_fpu_enter();     /* (the reverb's coefficients are worked out again) */
        msynth_silence(h->syn);
        wavesrev_reset(h->rev);
        for (int k = 0; k < MAXHB; k++) if (h->hb[k].b) {
            rl_fxchain_discontinuity(h->hb[k].fx);
            clear_buffer(h->hb[k].b);
        }
        rl_fpu_leave(cw);
    }
    host_leave(h);
}

void dm_host_renew(dm_host *h) { host_enter(h); h->started = h->written; host_leave(h); }

static DWORD WINAPI sink_thread(LPVOID p)
{
    dm_host *h = p;
    timeBeginPeriod(1);
    while (!h->stop) {
        host_enter(h);
        sink_pass(h);
        host_leave(h);
        WaitForSingleObject(h->quit, 5);
    }
    timeEndPeriod(1);
    return 0;
}

static DWORD WINAPI transport_thread(LPVOID p)
{
    dm_host *h = p;
    _controlfp(_PC_53, _MCW_PC);    /* dmime's threads run the tempo arithmetic at 53-bit precision */
    HANDLE w[2] = { h->quit, h->ev[DM_THREAD_TRANSPORT] };
    while (!h->stop) {
        host_enter(h);
        uint32_t ms = dm_perf_transport(h->pf);
        dm_perf_run_app_tools(h->pf);       /* application tools run here, with the lock let go around each */
        host_leave(h);
        WaitForMultipleObjects(2, w, FALSE, ms);
    }
    return 0;
}

static DWORD WINAPI realtime_thread(LPVOID p)
{
    dm_host *h = p;
    _controlfp(_PC_53, _MCW_PC);    /* dmime's threads run the tempo arithmetic at 53-bit precision */
    HANDLE w[2] = { h->quit, h->ev[DM_THREAD_REALTIME] };
    timeBeginPeriod(1);
    while (!h->stop) {
        host_enter(h);
        uint32_t ms = dm_perf_realtime(h->pf);
        dm_perf_run_app_tools(h->pf);
        host_leave(h);
        WaitForMultipleObjects(2, w, FALSE, ms);
    }
    timeEndPeriod(1);
    return 0;
}

/* dmsynth's millisecond clock (7748edc0: QueryPerformanceCounter in milliseconds) */
static uint32_t host_clock_ms(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (uint32_t)(c.QuadPart / (f.QuadPart / 1000));
}

/* ------------------------------------------------------------------ construction */
dm_host *dm_host_new(uint32_t rate, uint32_t voices, uint32_t groups) { return dm_host_new_ex(rate, voices, groups, 2); }
/* channels 1: a mono synth (dmsynth's with one audio channel: no pan) on its one bus, the left; the dry buffer stays
 * stereo (the host's clock counts its frames), both its channels that bus */
dm_host *dm_host_new_ex(uint32_t rate, uint32_t voices, uint32_t groups, int channels)
{
    return dm_host_new_why(rate, voices, groups, channels, NULL);
}
dm_host *dm_host_new_why(uint32_t rate, uint32_t voices, uint32_t groups, int channels, long *why)
{
    if (why) *why = 0;
    dm_host *h = calloc(1, sizeof(*h));
    if (!h) return NULL;
    HRESULT dhr = rl_device_acquire(&h->dev);      /* (open once it returns: its rate is known) */
    if (FAILED(dhr)) { if (why) *why = dhr; h->dev = NULL; dm_host_free(h); return NULL; }
    if (rate == DM_HOST_RATE_OUTPUT) rate = dm_host_output_rate(h);
    h->rate = rate ? rate : 22050;
    h->bufframes = h->rate * BUF_MS / 1000;
    QueryPerformanceFrequency(&h->qpf);
    QueryPerformanceCounter(&h->qlast);
    h->rt0 = dm_master_time();
    h->lastclock = h->rt0;
    {
        char dp[MAX_PATH];
        if (GetEnvironmentVariableA("REDM_DUMP", dp, MAX_PATH)) h->dump = fopen(dp, "wb");
        h->buslog = GetEnvironmentVariableA("REDM_BUSLOG", dp, MAX_PATH) != 0;
    }
    h->waveid = 0x40000000;
    h->voiceid = 1;
    int mono = channels == 1;
    h->syn = msynth_new(h->rate, voices ? (int)voices : 64, groups ? (int)groups : 64, !mono);
    if (h->syn) msynth_set_clock(h->syn, host_clock_ms);
    if (h->syn) msynth_set_fixes(h->syn, MS_FIX_WAVE_END | MS_FIX_WAVE_PASTEND | MS_FIX_DEFAULT_ARTIC | MS_FIX_MMX_WRAP |
                                              MS_FIX_STEP);
    if (h->syn) msynth_set_gain(h->syn, 0);
    dls_sink sk = { sink_dl, sink_ul };
    h->dls = dls_port_new(&sk, h);
    /* fixes of Microsoft's flaws: on, except for comparison runs (REDM_NOFIXES in the environment) */
    const int fixes = !GetEnvironmentVariableA("REDM_NOFIXES", NULL, 0);
    h->rev = fixes ? wavesrev_new_long(h->rate) : wavesrev_new(h->rate);
    h->wet_to[0] = h->wet_to[1] = h->wet_at[0] = h->wet_at[1] = 1.0f;
    h->dry = make_buffer(h);
    h->wet = make_buffer(h);
    if (!h->syn || !h->dls || !h->rev || !h->dry || !h->wet) { dm_host_free(h); return NULL; }
    rl_buffer_set_sink(h->dry, 0x482c0);
    rl_buffer_set_sink(h->wet, 0x482c0);
    h->hb[0] = mono ? (hbuf){ h->dry, HB_DRY, 1, 1, { 0 }, { 0 } } : (hbuf){ h->dry, HB_DRY, 2, 1, { 0, 1 }, { 0, 1 } };
    h->hb[1] = (hbuf){ h->wet, HB_REVERB, 1, 1, { 0x40 }, { 0x40 } };
    h->nextbus = 0x1000;
    h->nextdsbus = 1; h->nextdsorder = 1;
    ds_number(h, &h->hb[1]);            /* (dmime makes the reverb buffer first, then the stereo one) */
    ds_number(h, &h->hb[0]);
    dm_hostops ho = { host_clock, host_msec, host_signal };
    h->pf = dm_perf_new(&ho, h);
    if (!h->pf) { dm_host_free(h); return NULL; }
    h->fixes = fixes;
    if (h->pf && fixes) dm_perf_set_fixes(h->pf, DM_FIX_FIRST_TEMPO | DM_FIX_MEASURE_NUMBER | DM_FIX_WAVE_SEEK |
                                          DM_FIX_WAVE_SYNCVAR | DM_FIX_STATE_TRACKCONFIG | DM_FIX_GUARDS |
                                          DM_FIX_PATH_OFF);
    if (!fixes) msynth_set_fixes(h->syn, 0);
    dm_wave_set_fix_length(fixes);
    dls_set_fixes(fixes);
    dm_set_clone_fix(fixes);
    host_enter(h);                      /* (the ports alive are the engine's, under its lock) */
    int port0 = dm_perf_add_port(h->pf, &s_portops, h);
    host_leave(h);
    if (port0 != 0) { dm_host_free(h); return NULL; }  /* (out of memory: the next port added would take index 0) */
    /* start both buffers in the same mixer period so they stay sample-aligned */
    EnterCriticalSection(&h->dev->lock);
    IDirectSoundBuffer8_Play(&h->dry->IDirectSoundBuffer8_iface, 0, 0, DSBPLAY_LOOPING);
    IDirectSoundBuffer8_Play(&h->wet->IDirectSoundBuffer8_iface, 0, 0, DSBPLAY_LOOPING);
    LeaveCriticalSection(&h->dev->lock);
    h->quit = CreateEventA(NULL, TRUE, FALSE, NULL);
    h->ev[0] = CreateEventA(NULL, FALSE, FALSE, NULL);
    h->ev[1] = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (!h->quit || !h->ev[0] || !h->ev[1]) { dm_host_free(h); return NULL; }     /* (a wait on none fails at once: a spin) */
    host_enter(h);
    sink_pass(h);
    host_leave(h);
    h->th[0] = CreateThread(NULL, 0, transport_thread, h, 0, &h->tid[0]);
    h->th[1] = CreateThread(NULL, 0, realtime_thread, h, 0, &h->tid[1]);
    h->th[2] = CreateThread(NULL, 0, sink_thread, h, 0, &h->tid[2]);
    if (!h->th[0] || !h->th[1] || !h->th[2]) {     /* (the ones that did start stop at quit: dm_host_free waits for them) */
        LOG_INFO("music: cannot start the host's threads (%lu)", (unsigned long)GetLastError());
        dm_host_free(h);
        return NULL;
    }
    SetThreadPriority(h->th[1], THREAD_PRIORITY_TIME_CRITICAL);
    SetThreadPriority(h->th[2], THREAD_PRIORITY_HIGHEST);
    LOG_INFO("music: host %p, synth %u Hz, %u voices", (void *)h, h->rate, voices);
    return h;
}

int dm_host_own_thread(dm_host *h)
{
    DWORD me = GetCurrentThreadId();
    for (int i = 0; h && i < 3; i++) if (h->th[i] && h->tid[i] == me) return 1;
    return 0;
}
int dm_host_free(dm_host *h)
{
    if (!h) return 1;
    drop_master(h);
    InterlockedExchange(&h->stop, 1);
    if (h->quit) SetEvent(h->quit);
    int alive = 0;
    for (int i = 0; i < 3; i++) if (h->th[i]) {
        if (WaitForSingleObject(h->th[i], 2000) != WAIT_OBJECT_0) alive = 1;
        CloseHandle(h->th[i]);
    }
    if (alive) {    /* a thread stuck (in an application's tool): the host stays, leaked, rather than freed under it */
        LOG_INFO("music: host %p: a thread did not stop; not freed", (void *)h);
        return 0;
    }
    for (int i = 0; i < 2; i++) if (h->ev[i]) CloseHandle(h->ev[i]);
    if (h->quit) CloseHandle(h->quit);
    /* under the engine lock: the states, tracks and collections that go with the engine are shared with the other
     * performances (their threads and the application's calls) */
    dm_engine_lock();
    for (int k = 2; k < MAXHB; k++) if (h->hb[k].b) {
        rl_fxchain_free(h->hb[k].fx);
        IDirectSoundBuffer8_Release(&h->hb[k].b->IDirectSoundBuffer8_iface);
    }
    if (h->primary) IDirectSoundBuffer8_Release(&h->primary->IDirectSoundBuffer8_iface);
    if (h->dry) IDirectSoundBuffer8_Release(&h->dry->IDirectSoundBuffer8_iface);
    if (h->wet) IDirectSoundBuffer8_Release(&h->wet->IDirectSoundBuffer8_iface);
    dm_perf_free(h->pf);
    while (h->wdls) { hwdl *d = h->wdls; h->wdls = d->next; dm_wave_release(d->w); free(d); }  /* (the synth goes next) */
    dls_port_free(h->dls);
    msynth_free(h->syn);
    wavesrev_free(h->rev);
    dm_engine_unlock();
    if (h->dev) rl_device_release(h->dev);
    if (h->dump) fclose(h->dump);
    free(h);
    return 1;
}

void dm_engine_lock(void)
{
    if (!t_spareinit) spare_init();
    InitOnceExecuteOnce(&s_lock_once, lock_init, NULL, NULL);
    EnterCriticalSection(&s_lock);
    t_held++;
}
void dm_engine_unlock(void)
{
    t_held--;
    LeaveCriticalSection(&s_lock);
    if (!t_held && t_deferred) drain_deferred();
}
static void host_enter(dm_host *h) { (void)h; dm_engine_lock(); }
static void host_leave(dm_host *h) { (void)h; dm_engine_unlock(); }
void dm_host_lock(dm_host *h) { host_enter(h); }
void dm_host_unlock(dm_host *h) { host_leave(h); }
dm_perf *dm_host_perf(dm_host *h) { return h->pf; }
uint32_t dm_host_rate(dm_host *h) { return h->rate; }
uint32_t dm_host_reserve_dlids(dm_host *h, uint32_t n) { return dls_port_reserve(h->dls, n); }
void *dm_host_ins_download(dm_host *h, dm_collection *c, uint32_t patch, uint32_t newpatch, const uint32_t *ranges,
                           int nranges, int *hr)
{
    return port_download(h, c, patch, newpatch != patch, newpatch, ranges, nranges, hr);
}
void dm_host_ins_unload(dm_host *h, void *handle) { port_unload(h, handle); }
int dm_host_port_add(dm_host *h, dm_host *port) { return dm_perf_add_port(h->pf, &s_portops, port); }
void dm_host_set_dx7port(dm_host *h, int on) { h->dx7port = on; }
void dm_host_port_enable(dm_host *h, int idx, dm_host *port, int on) { dm_perf_port_set_ops(h->pf, idx, on ? &s_portops : &s_offops, port, !on); }
int dm_host_raw_download(dm_host *h, const void *buf, uint32_t size, void **handle) { return msynth_download(h->syn, buf, size, handle); }
void dm_host_raw_unload(dm_host *h, void *handle) { sink_ul(h, handle); }
rtime_t dm_host_clock(dm_host *h)      /* under the lock: an application's clock read races the sink otherwise */
{
    host_enter(h);
    rtime_t t = h->follows ? dm_master_time() : host_clock(h);
    host_leave(h);
    return t;
}
void dm_host_set_volume(dm_host *h, int32_t mb)
{
    host_enter(h);
    msynth_set_gain(h->syn, mb);
    h->wet_to[0] = h->wet_to[1] = 1.0f;
    host_leave(h);
}
void dm_host_set_lr_volume(dm_host *h, int32_t mb_l, int32_t mb_r)
{
    host_enter(h);
    msynth_set_lr_gain(h->syn, mb_l, mb_r);
    h->wet_to[0] = mb_l > -9600 ? (float)pow(10.0, (double)mb_l / 2000.0) : 0.0f;
    h->wet_to[1] = mb_r > -9600 ? (float)pow(10.0, (double)mb_r / 2000.0) : 0.0f;
    host_leave(h);
}

/* a MIDI message played as soon as possible: stamped at the play position plus the sink's lead, so messages keep
 * their relative timing (no quantising to sink passes); never before what has been rendered already.
 * The play position comes from the device's cursor, which can move in steps of a period or more (Wine's), and
 * host_clock never goes back: after a step it can stand still for some milliseconds, and messages that came that
 * far apart would land on the same sample (a drum's note-off a few ms after its note-on releasing it before it is
 * heard).  So a message is never stamped closer to the one before it than 7/8 of the real time between them,
 * as long as that keeps it within 20 ms past the stamp the clock gives (while messages keep coming it comes back
 * to that by 1/8 of the time that passes; one after a pause long enough is stamped by the clock again). */
static int64_t midi_stamp(dm_host *h)
{
    int64_t t = (host_clock(h) - h->rt0) * h->rate / 10000000 + (int64_t)h->rate * AHEAD_MS / 1000 + h->lead;
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    if (h->mq.QuadPart) {
        int64_t gap = (int64_t)((double)(q.QuadPart - h->mq.QuadPart) * h->rate / (double)h->qpf.QuadPart);
        if (gap < 0) gap = 0;
        int64_t keep = h->mlast + gap - gap / 8;
        int64_t most = t + (int64_t)h->rate / 50;
        if (keep > most) keep = most;
        if (t < keep) t = keep;
    }
    if (t < h->written) t = h->written;
    h->mlast = t;
    h->mq = q;
    return t;
}
void dm_host_midi(dm_host *h, const uint8_t *msg, uint32_t len)
{
    host_enter(h);
    msynth_midi(h->syn, midi_stamp(h), msg, len, 1);
    host_leave(h);
}
/* the synth as a new one from the next message on (msynth_fresh) */
void dm_host_midi_fresh(dm_host *h)
{
    host_enter(h);
    msynth_fresh(h->syn, midi_stamp(h));
    host_leave(h);
}

/* a MIDI message at a reference time (IDirectMusicPort::PlayBuffer): one already past plays as soon as possible */
void dm_host_midi_at(dm_host *h, rtime_t rt, uint32_t group, const uint8_t *msg, uint32_t len)
{
    host_enter(h);
    int64_t t = ref_sample(h, rt);
    if (t < h->written) t = h->written;
    msynth_midi(h->syn, t, msg, len, group);
    host_leave(h);
}

/* the instruments of a collection with one program number, in every bank and drum kit: a GM synth's instruments as
 * the music first asks for them (midi=true).  Whatever the synth falls back to for a patch it lacks keeps the program
 * number, or is program 0 (drum kit 0, XG's drum bank), so this is all a program change can need. */
int dm_host_download_program(dm_host *h, dm_collection *c, uint32_t program)
{
    int n = 0;
    host_enter(h);
    for (int i = 0; i < dls_count(c); i++) {
        uint32_t patch;
        int hr;
        if (dls_enum(c, i, &patch, NULL) < 0 || (patch & 0x7f) != program) continue;
        if (dls_port_download(h->dls, c, patch, 0, 0, NULL, 0, &hr)) n++;
    }
    host_leave(h);
    return n;
}

/* what src's synth was told into dst's (midi=true following the output's rate): as of what each has written */
void dm_host_take_state(dm_host *dst, dm_host *src)
{
    host_enter(src);
    host_enter(dst);
    msynth_take_state(dst->syn, dst->written, src->syn, src->written);
    host_leave(dst);
    host_leave(src);
}

/* the rate DM_HOST_RATE_OUTPUT gives now: the output's, as the synth can run it */
uint32_t dm_host_output_rate(dm_host *h)
{
    const UINT32 r = h->dev->out_rate;
    return !r ? 22050 : r < 11025 ? 11025 : r > 48000 ? 48000 : r;
}

/* ------------------------------------------------------------------ IDirectSoundConnect's view of the sink
 * dsound's sink numbers buses 1, 2, ... in the order its buffers are made, and lists its buffers newest first
 * (6efd6488 / 6efd64cf / 6efd6532 / 6efd65a0) */
static int hb_nbus(const hbuf *x) { return x->kind == HB_CFG ? x->nbus : x->kind == HB_REVERB ? 1 : x->nch; }
static void ds_number(dm_host *h, hbuf *x)
{
    for (int c = 0; c < hb_nbus(x); c++) x->dsbus[c] = h->nextdsbus++;
    x->dsorder = h->nextdsorder++;
}
/* the buffers in dsound's order: newest first */
static int ds_list(dm_host *h, int *out)
{
    int n = 0;
    for (int k = 0; k < MAXHB; k++) if (h->hb[k].b) out[n++] = k;
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && h->hb[out[j]].dsorder > h->hb[out[j - 1]].dsorder; j--) { int t = out[j]; out[j] = out[j - 1]; out[j - 1] = t; }
    return n;
}
/* GetBusCount and GetBusIDs: every bus, ids and functions, at most max of them; the number there are */
DWORD dm_host_ds_buses(dm_host *h, uint32_t *ids, uint32_t *funcs, DWORD max)
{
    int order[MAXHB];
    DWORD total = 0, n = 0;
    host_enter(h);
    hb_reap(h);
    int nb = ds_list(h, order);
    for (int i = 0; i < nb; i++) {
        const hbuf *x = &h->hb[order[i]];
        for (int c = 0; c < hb_nbus(x); c++, total++)
            if (n < max) { if (ids) ids[n] = x->dsbus[c]; if (funcs) funcs[n] = x->func[c]; n++; }
    }
    host_leave(h);
    return total;
}
/* GetFunctionalID: the bus's function; 0 when there is no such bus */
int dm_host_ds_func(dm_host *h, uint32_t bus, uint32_t *func)
{
    int r = 0;
    host_enter(h);
    hb_reap(h);
    for (int k = 0; k < MAXHB && !r; k++) {
        const hbuf *x = &h->hb[k];
        if (x->b) for (int c = 0; c < hb_nbus(x); c++) if (x->dsbus[c] == bus) { *func = x->func[c]; r = 1; break; }
    }
    host_leave(h);
    return r;
}
/* GetSoundBuffer's buffer (a reference) for a bus, NULL for none */
IDirectSoundBuffer *dm_host_ds_bus_buffer(dm_host *h, uint32_t bus)
{
    IDirectSoundBuffer *r = NULL;
    host_enter(h);
    hb_reap(h);
    for (int k = 0; k < MAXHB && !r; k++) {
        const hbuf *x = &h->hb[k];
        if (x->b) for (int c = 0; c < hb_nbus(x); c++)
            if (x->dsbus[c] == bus) { r = (IDirectSoundBuffer *)&x->b->IDirectSoundBuffer8_iface; IDirectSoundBuffer_AddRef(r); break; }
    }
    host_leave(h);
    return r;
}
/* GetSoundBufferBusIDs: the buffer's buses (at most max), -1 when it is not one of the sink's */
int dm_host_ds_buffer_buses(dm_host *h, IDirectSoundBuffer *b, uint32_t *ids, uint32_t *funcs, DWORD max)
{
    int r = -1;
    host_enter(h);
    hb_reap(h);
    for (int k = 0; k < MAXHB; k++) {
        const hbuf *x = &h->hb[k];
        if (!x->b || (IDirectSoundBuffer *)&x->b->IDirectSoundBuffer8_iface != b) continue;
        r = 0;
        for (int c = 0; c < hb_nbus(x) && (DWORD)r < max; c++, r++) { ids[r] = x->dsbus[c]; if (funcs) funcs[r] = x->func[c]; }
        break;
    }
    host_leave(h);
    return r;
}
int dm_host_fixes(dm_host *h) { return h->fixes; }

/* ------------------------------------------------------------------ audiopath buffers
 * A path's references on the host's buffers (dm_host_buffer_new's, dm_host_buffer_addref's) are dropped here; the
 * host's own two stay. */
void dm_host_path_close(dm_host *h, const int *idx, int nidx)
{
    host_enter(h);
    for (int i = 0; i < nidx; i++) {
        hbuf *x = &h->hb[idx[i]];
        if (--x->refs > 0 || idx[i] < 2) continue;
        rl_buffer *b = x->b;
        rl_fxchain *fx = x->fx;
        memset(x, 0, sizeof(*x));
        rl_fxchain_free(fx);
        IDirectSoundBuffer8_Stop(&b->IDirectSoundBuffer8_iface);
        IDirectSoundBuffer8_Release(&b->IDirectSoundBuffer8_iface);
    }
    host_leave(h);
}

/* ------------------------------------------------------------------ configured buffers
 * What dsound's sink does for DirectMusic (IDirectSoundConnect::CreateSoundBuffer / CreateSoundBufferFromConfig):
 * a 16-bit buffer at the synth rate on new buses (one per function), playing; its effects cloned from the
 * configuration's, sends found among the sink's buffers by GUID.  A buffer without buses is a mix-in. */
/* what a send keeps of its target: the slot, and which of the buffers that have had it (seq), as a sender can outlive its
 * target and the slot goes to another buffer */
static int send_id(const dm_host *h, int k) { return (int)((h->hb[k].seq & 0x1ffffff) * MAXHB) + k; }
static int send_find(void *ctx, REFGUID g)
{
    dm_host *h = ctx;
    for (int k = 0; k < MAXHB; k++)
        if (h->hb[k].b && h->hb[k].kind == HB_CFG && IsEqualGUID(&h->hb[k].guid, g)) return send_id(h, k);
    return -1;
}
/* 6efda6ce: the send's data into the target's block (copied by the first send of the block, added by the others) */
static void send_mix(void *ctx, int t, const BYTE *data, DWORD bytes, uint16_t gain, int srcch)
{
    dm_host *h = ctx;
    if (t < 0) return;
    hbuf *x = &h->hb[t % MAXHB];
    if (!x->b || send_id(h, t % MAXHB) != t) return;     /* (the target is gone) */
    DWORD n = bytes / 2;
    BOOL dup = srcch != x->nch;
    if (dup && srcch == 2) n /= 2;              /* (stereo into mono: as many samples as fit) */
    if (n > BLOCK * 2 / (dup ? 2 : 1)) n = BLOCK * 2 / (dup ? 2 : 1);
    rl_send_mix(x->acc, (const int16_t *)data, n, gain, !x->hasacc, dup);
    x->hasacc = 1;
}
static const rl_sendops s_sendops = { send_find, send_mix };

HRESULT dm_host_buffer_new(dm_host *h, const dm_hostbuf *d, int *idx)
{
    *idx = -1;
    if (d->nch < 1 || d->nch > 2) return E_INVALIDARG;
    host_enter(h);
    hb_reap(h);
    int k;
    for (k = 2; k < MAXHB && h->hb[k].b; k++) ;
    if (k == MAXHB) { host_leave(h); return E_OUTOFMEMORY; }
    WAVEFORMATEX wf = { WAVE_FORMAT_PCM, (WORD)d->nch, h->rate, h->rate * 2 * d->nch, (WORD)(2 * d->nch), 16, 0 };
    HRESULT hr = S_OK;
    rl_fxchain *fx = NULL;
    if (d->nfx) {
        fx = rl_fxchain_from_config(&wf, d->nfx, d->fx, &s_sendops, h, &hr);
        if (!fx) { host_leave(h); return hr; }
    }
    rl_buffer *b = make_buffer_ex(h, d->nch, d->flags & (DSBCAPS_CTRL3D | DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRLPAN |
                                  DSBCAPS_CTRLVOLUME | DSBCAPS_GLOBALFOCUS | DSBCAPS_MUTE3DATMAXDISTANCE), d->alg);
    if (!b) { rl_fxchain_free(fx); host_leave(h); return E_OUTOFMEMORY; }
    rl_buffer_set_sink(b, d->caps);
    hbuf *x = &h->hb[k];
    memset(x, 0, sizeof(*x));
    x->b = b; x->refs = 1; x->kind = HB_CFG; x->nch = d->nch; x->fx = fx; x->guid = d->guid; x->seq = h->nextseq++;
    x->nbus = d->nfunc > 2 ? 2 : (int)d->nfunc;
    x->mixin = x->nbus == 0;
    for (int c = 0; c < x->nbus; c++) { x->bus[c] = h->nextbus++; x->func[c] = d->func[c]; }
    ds_number(h, x);
    if (d->flags & DSBCAPS_CTRLVOLUME) IDirectSoundBuffer8_SetVolume(&b->IDirectSoundBuffer8_iface, d->vol);
    if (d->flags & DSBCAPS_CTRLPAN) IDirectSoundBuffer8_SetPan(&b->IDirectSoundBuffer8_iface, d->pan);
    if (d->ds3d && (d->flags & DSBCAPS_CTRL3D)) {
        IDirectSound3DBuffer8 *b3 = NULL;
        if (SUCCEEDED(IDirectSoundBuffer8_QueryInterface(&b->IDirectSoundBuffer8_iface, &IID_IDirectSound3DBuffer8, (void **)&b3))) {
            DS3DBUFFER p = *d->ds3d;
            p.dwSize = sizeof(p);
            IDirectSound3DBuffer_SetAllParameters(b3, &p, DS3D_IMMEDIATE);
            IDirectSound3DBuffer_Release(b3);
        }
    }
    if (!d->noplay) {
        /* (the dry buffer's position, not its play cursor, which is behind it by the resampler's taps) */
        DWORD play = rl_buffer_position_bytes(h->dry);
        IDirectSoundBuffer8_SetCurrentPosition(&b->IDirectSoundBuffer8_iface, play / 4 * 2 * x->nch);
        IDirectSoundBuffer8_Play(&b->IDirectSoundBuffer8_iface, 0, 0, DSBPLAY_LOOPING);
    }
    *idx = k;
    host_leave(h);
    return S_OK;
}
/* IDirectSoundConnect::GetSoundBufferBusIDs: the buffer's buses (0 for a mix-in) */
DWORD dm_host_buffer_buses(dm_host *h, int idx, uint32_t *out, DWORD max)
{
    DWORD n = 0;
    host_enter(h);
    if (idx >= 0 && idx < MAXHB && h->hb[idx].b) {
        hbuf *x = &h->hb[idx];
        int nb = x->kind == HB_CFG ? x->nbus : x->kind == HB_REVERB ? 1 : x->nch;
        for (int c = 0; c < nb && n < max; c++) out[n++] = x->bus[c];
    }
    host_leave(h);
    return n;
}
int dm_host_buffer_inuse(dm_host *h, int idx)
{
    host_enter(h);
    int r = idx >= 0 && idx < MAXHB && h->hb[idx].b && h->hb[idx].refs > (idx < 2 ? 1 : 0);
    host_leave(h);
    return r;
}
/* the buffer is the application's from now on (it holds a reference): its slot goes when that is let go of */
void dm_host_buffer_give(dm_host *h, int idx)
{
    host_enter(h);
    if (idx >= 2 && idx < MAXHB && h->hb[idx].b) h->hb[idx].app = 1;
    host_leave(h);
}
void dm_host_buffer_addref(dm_host *h, int idx)
{
    host_enter(h);
    if (idx >= 0 && idx < MAXHB && h->hb[idx].b) h->hb[idx].refs++;
    host_leave(h);
}
/* DMUS_PATH_BUFFER_DMO on a configured buffer: its effects (IDirectSoundBuffer8::GetObjectInPath) */
HRESULT dm_host_buffer_dmo(dm_host *h, int idx, REFGUID g, DWORD n, REFIID iid, void **out)
{
    *out = NULL;
    HRESULT hr = DSERR_OBJECTNOTFOUND;
    host_enter(h);
    if (idx >= 0 && idx < MAXHB && h->hb[idx].b && h->hb[idx].fx) hr = rl_fxchain_get_object(h->hb[idx].fx, g, n, iid, out);
    host_leave(h);
    return hr;
}

/* the port's side (dmport.c): channel priorities, the latency clock */
int dm_host_priority(dm_host *h, uint32_t g, uint32_t c, uint32_t *prio, int set)
{
    host_enter(h);
    int r = set ? msynth_set_priority(h->syn, g, c, *prio) : msynth_get_priority(h->syn, g, c, prio);
    host_leave(h);
    return r;
}
void dm_host_stats(dm_host *h, msynth_stats *st)
{
    host_enter(h);
    msynth_get_stats(h->syn, st);
    host_leave(h);
}
/* IDirectSoundSynthSink::SampleToRefTime / RefToSampleTime (6efdc965 / 6efdc9b7): the sink's sample clock, sample 0
 * at the host's start, in dsound's steps (whole 1/10000 s, then the ms) */
rtime_t dm_host_sample_to_ref(dm_host *h, int64_t s)
{
    host_enter(h);
    rtime_t t = s * 10000 / (int64_t)h->rate * 1000 + h->rt0;
    host_leave(h);
    return t;
}
int64_t dm_host_ref_to_sample(dm_host *h, rtime_t t)
{
    host_enter(h);
    int64_t s = (t - h->rt0) / 1000 * (int64_t)h->rate / 10000;
    host_leave(h);
    return s;
}
rtime_t dm_host_latency(dm_host *h)
{
    host_enter(h);
    rtime_t t = refuses(h) ? 0 : latency(h);    /* (dsound's sink, stopped, has none) */
    host_leave(h);
    return t;
}

/* the buffer object (AudioPath::GetObjectInPath, DMUS_PATH_BUFFER) */
HRESULT dm_host_buffer_query(dm_host *h, int idx, REFIID iid, void **out)
{
    *out = NULL;
    if (idx < 0 || idx >= MAXHB) return DMUS_E_NOT_FOUND;
    host_enter(h);                      /* (the buffer may be let go by an audiopath on another thread) */
    HRESULT hr = h->hb[idx].b ? IDirectSoundBuffer8_QueryInterface(&h->hb[idx].b->IDirectSoundBuffer8_iface, iid, out)
                              : DMUS_E_NOT_FOUND;
    host_leave(h);
    return hr;
}

/* DMUS_PATH_PRIMARY_BUFFER: the primary buffer (with the 3D listener) of reAL's device */
HRESULT dm_host_primary_query(dm_host *h, REFIID iid, void **out)
{
    *out = NULL;
    host_enter(h);
    if (!h->primary) {
        DSBUFFERDESC d;
        memset(&d, 0, sizeof(d));
        d.dwSize = sizeof(d);
        d.dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D | DSBCAPS_CTRLVOLUME;
        rl_buffer_create(h->dev, NULL, &d, &h->primary);
    }
    host_leave(h);
    if (!h->primary) return DMUS_E_NOT_FOUND;
    return IDirectSoundBuffer8_QueryInterface(&h->primary->IDirectSoundBuffer8_iface, iid, out);
}

/* the shared reverb (DMUS_PATH_BUFFER_DMO on the reverb buffer): IDirectSoundFXWavesReverb parameters */
int dm_host_reverb_set(dm_host *h, float ingain, float mix, float time, float hfratio)
{
    host_enter(h);
    int r = wavesrev_set(h->rev, ingain, mix, time, hfratio);
    host_leave(h);
    return r;
}

void dm_host_set_reverb(dm_host *h, int on)
{
    host_enter(h);
    h->noreverb = !on;
    host_leave(h);
}

/* the sink's buffers, those made later too (make_buffer_ex): their resampler, and whether they go round the limiter */
static void host_buffers_set(dm_host *h)
{
    for (int i = 0; i < MAXHB; i++) {       /* (the host's own two are the first) */
        rl_buffer *b = h->hb[i].b;
        if (!b) continue;
        if (h->interp) rl_buffer_set_interp(b, h->interp - 1);
        rl_buffer_set_unlimited(b, h->unlimited);
    }
}
void dm_host_set_interp(dm_host *h, int interp)
{
    host_enter(h);
    h->interp = 1 + interp;
    host_buffers_set(h);
    host_leave(h);
}
/* XP's MIDI: not through ALchemy's limiter, only clipped with everything else (rl_buffer_set_unlimited) */
void dm_host_set_unlimited(dm_host *h, int on)
{
    host_enter(h);
    h->unlimited = on != 0;
    host_buffers_set(h);
    host_leave(h);
}

void dm_host_set_gsbank(dm_host *h, int on)
{
    host_enter(h);
    msynth_set_gsbank(h->syn, on);
    host_leave(h);
}

/* XP's synth: and a message is stamped a block of XP's further ahead (1024 frames at 22050 Hz, 46 ms), past what the
 * sink can have mixed of the block it falls in.  XP takes a block's events before it mixes any of it (msynth's
 * synth_mix); here a message only arrives as it's due, and by then the sink has mixed up to 80 ms ahead, part of the
 * message's block: a voice stopped there would fade only from the message on, not from the block's start as XP's
 * does.  XP's MIDI was late too: swmidi places a message about 40 ms past where it has rendered (FUN_000125c8's
 * 0x188, rate * 40 / 1000), and renders 46 ms at a time. */
void dm_host_set_xp(dm_host *h, int on)
{
    host_enter(h);
    msynth_set_xp(h->syn, on);
    h->lead = on ? (int64_t)h->rate * 1024 / 22050 : 0;
    host_leave(h);
}

/* ------------------------------------------------------------------ collections */
static CRITICAL_SECTION s_ccs;
static INIT_ONCE s_cinit = INIT_ONCE_STATIC_INIT;
static struct { char path[MAX_PATH]; dm_collection *c; } s_coll[128];

static BOOL CALLBACK cinit(PINIT_ONCE o, PVOID p, PVOID *c) { (void)o; (void)p; (void)c; InitializeCriticalSection(&s_ccs); return TRUE; }

static HANDLE open_file(const char *path);
dm_collection *dm_collection_from_file(const char *path, int gm)
{
    InitOnceExecuteOnce(&s_cinit, cinit, NULL, NULL);
    char full[MAX_PATH];
    const DWORD fl = GetFullPathNameA(path, MAX_PATH, full, NULL);
    if (!fl || fl >= MAX_PATH) lstrcpynA(full, path, MAX_PATH);      /* (too long: the size it needs, full untouched) */
    CharLowerA(full);
    EnterCriticalSection(&s_ccs);
    for (int i = 0; i < 128; i++)
        if (s_coll[i].c && !strcmp(s_coll[i].path, full)) { dls_addref(s_coll[i].c); LeaveCriticalSection(&s_ccs); return s_coll[i].c; }
    dm_collection *c = NULL;
    HANDLE f = open_file(full);
    DWORD err = f == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    int parsed = 0;
    if (f != INVALID_HANDLE_VALUE) {
        parsed = 1;
        DWORD size = GetFileSize(f, NULL), got = 0;
        void *b = malloc(size ? size : 1);
        dls_set_decoder(rm_acm_decode);         /* (winmm's MIDI gets here without DirectMusic) */
        if (b && ReadFile(f, b, size, &got, NULL) && got == size) {
            if (size >= 12 && !memcmp(b, "RIFF", 4) && !memcmp((char *)b + 8, "sfbk", 4)) {
                size_t dn = 0;
                int ni = 0;
                void *d = sf2_to_dls(b, size, &dn, &ni);
                free(b);                    /* the SoundFont's samples are in d now: no need for both in memory */
                b = NULL;
                if (d) {
                    LOG_INFO("music: %s is a SoundFont: %d presets converted to DLS (%lu KB)", full, ni, (unsigned long)(dn >> 10));
                    c = dls_load_owned(d, dn, gm);
                } else if (dn) LOG_INFO("music: %s: not enough memory to convert the SoundFont (%lu KB needed)", full, (unsigned long)(dn >> 10));
            } else { c = dls_load_owned(b, size, gm); b = NULL; }
        }
        free(b);
        CloseHandle(f);
    }
    if (c) {
        /* the cache keeps its reference for the process (the caller gets a second); a full cache leaves it to the caller */
        for (int i = 0; i < 128; i++) if (!s_coll[i].c) { lstrcpynA(s_coll[i].path, full, MAX_PATH); s_coll[i].c = c; dls_addref(c); break; }
        LOG_INFO("music: collection %s (%d instruments)", full, dls_count(c));
    } else if (parsed) LOG_INFO("music: %s is not a DLS collection reAL can read", full);
    else LOG_INFO("music: cannot open collection %s (error %lu)", full, (unsigned long)err);
    LeaveCriticalSection(&s_ccs);
    return c;
}

/* CreateFile, retried with WOW64 file system redirection off: a 32-bit game asking for system32\... is sent to
 * syswow64\... (on Windows and in 64-bit Wine prefixes), where gm.dls may be missing */
static HANDLE open_file(const char *path)
{
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f != INVALID_HANDLE_VALUE) return f;
    BOOL (WINAPI *dis)(PVOID *) = (void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "Wow64DisableWow64FsRedirection");
    BOOL (WINAPI *rev)(PVOID) = (void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "Wow64RevertWow64FsRedirection");
    PVOID old;
    if (dis && rev && dis(&old)) {
        f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        rev(old);
    }
    return f;
}

static int file_exists(const char *path)
{
    HANDLE f = open_file(path);
    if (f == INVALID_HANDLE_VALUE) return 0;
    CloseHandle(f);
    return 1;
}

static void unquote(char *d, const char *s, int n)
{
    while (*s == ' ' || *s == '"') s++;
    lstrcpynA(d, s, n);
    for (int l = lstrlenA(d); l > 0 && (d[l - 1] == '"' || d[l - 1] == ' '); l--) d[l - 1] = 0;
}

/* gm.dls: gmdls= (absolute, or relative to the game's folder), else DirectMusic's own lookup (HKLM\Software\
 * Microsoft\DirectMusic GMFilePath, system32\drivers\gm.dls), else the 64-bit system32 (Sysnative) and gm.dls next
 * to the game or to reAL, else (under Wine, which has no gm.dls) a GM SoundFont where Linux distributions install one.
 * Every candidate tried is logged the first time. */
static const char *const linux_gm_sf2[] = {
    "/usr/share/soundfonts/default.sf2",            /* Arch, Fedora: a link to the distribution's GM SoundFont */
    "/usr/share/soundfonts/FluidR3_GM.sf2",         /* Arch's soundfont-fluid */
    "/usr/share/sounds/sf2/default-GM.sf2",         /* Debian, Ubuntu */
    "/usr/share/sounds/sf2/FluidR3_GM.sf2",         /* Debian's fluid-soundfont-gm */
};

/* Microsoft's gm.dls (Roland's GM set as Windows ships it; every copy checked is this file): its size and FNV-1a 32 */
#define MS_GM_SIZE 3440660u
#define MS_GM_FNV  0xbb87d9a5u
static int is_ms_gm(const char *path)
{
    HANDLE f = open_file(path);
    if (f == INVALID_HANDLE_VALUE) return 0;
    DWORD hi = 0, lo = GetFileSize(f, &hi), got;
    uint32_t h = 2166136261u, left = MS_GM_SIZE;
    unsigned char *b = hi || lo != MS_GM_SIZE ? NULL : malloc(65536);
    const int whole = b != NULL;
    if (b) {
        while (left && ReadFile(f, b, left < 65536 ? left : 65536, &got, NULL) && got) {
            for (DWORD i = 0; i < got; i++) h = (h ^ b[i]) * 16777619u;
            left -= got;
        }
        free(b);
    }
    CloseHandle(f);
    return whole && !left && h == MS_GM_FNV;
}

/* ms: only Microsoft's gm.dls (the MIDI hook with midisynth=xp: XP's synth knew no other): gmdls= naming another
 * file is passed over (logged) for the system's, and no SoundFont is looked for */
static const char *gm_lookup(char *path, int *done, int ms)
{
    if (*done) return path;
    char cand[8 + sizeof(linux_gm_sf2) / sizeof(linux_gm_sf2[0])][MAX_PATH], tmp[MAX_PATH];
    int n = 0;
    if (g_cfg.gm_dls[0]) {
        unquote(tmp, g_cfg.gm_dls, MAX_PATH);
        /* a Linux path under Wine (/home/...): Wine's own conversion to its DOS name (normally Z:\home\...) */
        WCHAR *(CDECL *dosname)(LPCSTR) = tmp[0] == '/' ?
            (void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "wine_get_dos_file_name") : NULL;
        WCHAR *w = dosname ? dosname(tmp) : NULL;
        if (w) {
            if (WideCharToMultiByte(CP_ACP, 0, w, -1, cand[n], MAX_PATH, NULL, NULL)) n++;     /* (too long: none) */
            HeapFree(GetProcessHeap(), 0, w);
        } else if (tmp[0] && (tmp[1] == ':' || tmp[0] == '/' || tmp[0] == '\\')) lstrcpynA(cand[n++], tmp, MAX_PATH);
        else {
            char exe[MAX_PATH];
            GetModuleFileNameA(NULL, exe, MAX_PATH);
            char *sl = strrchr(exe, '\\');
            if (sl) sl[1] = 0;
            snprintf(cand[n++], MAX_PATH, "%s%s", exe, tmp);
        }
    }
    HKEY k;
    char raw[MAX_PATH] = "";
    DWORD sz = sizeof(raw) - 1, type = 0;      /* (a value stored without its NUL keeps the last byte's) */
    if (!RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\DirectMusic", 0, KEY_READ, &k)) {
        if (RegQueryValueExA(k, "GMFilePath", NULL, &type, (BYTE *)raw, &sz) || (type != REG_SZ && type != REG_EXPAND_SZ)) raw[0] = 0;
        RegCloseKey(k);
    }
    if (raw[0]) { ExpandEnvironmentStringsA(raw, tmp, MAX_PATH); unquote(cand[n++], tmp, MAX_PATH); }
    char sys[MAX_PATH], win[MAX_PATH];
    GetSystemDirectoryA(sys, MAX_PATH);
    GetWindowsDirectoryA(win, MAX_PATH);
    snprintf(cand[n++], MAX_PATH, "%s\\drivers\\gm.dls", sys);
    snprintf(cand[n++], MAX_PATH, "%s\\Sysnative\\drivers\\gm.dls", win);
    snprintf(cand[n++], MAX_PATH, "%s\\SysWOW64\\drivers\\gm.dls", win);
    for (int k = 0; k < 2; k++) {       /* gm.dls next to the game, and next to reAL */
        tmp[0] = 0;
        GetModuleFileNameA(k ? g_self : NULL, tmp, MAX_PATH);
        tmp[MAX_PATH - 1] = 0;
        char *sl = strrchr(tmp, '\\');
        /* (room for the name: a path cut near MAX_PATH had it copied past tmp) */
        if (sl && (size_t)(sl + 1 - tmp) + sizeof("gm.dls") <= MAX_PATH) { strcpy(sl + 1, "gm.dls"); lstrcpynA(cand[n++], tmp, MAX_PATH); }
    }
    if (!ms) {  /* Wine's own conversion of a Linux path to its DOS name (normally Z:\usr\...) */
        WCHAR *(CDECL *dosname)(LPCSTR) = (void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "wine_get_dos_file_name");
        for (size_t i = 0; dosname && i < sizeof(linux_gm_sf2) / sizeof(linux_gm_sf2[0]); i++) {
            WCHAR *w = dosname(linux_gm_sf2[i]);
            if (!w) continue;
            if (WideCharToMultiByte(CP_ACP, 0, w, -1, cand[n], MAX_PATH, NULL, NULL)) n++;
            HeapFree(GetProcessHeap(), 0, w);
        }
    }
    for (int i = 0; i < n; i++) {
        int ok = file_exists(cand[i]);
        if (ok && ms && !is_ms_gm(cand[i])) {
            LOG_INFO("midi: %s is not Microsoft's gm.dls: passed over, as midisynth=xp plays only that", cand[i]);
            continue;
        }
        LOG_INFO("%s: GM collection candidate %s: %s", ms ? "midi" : "music", cand[i], ok ? "found" : "not found");
        if (ok) { lstrcpynA(path, cand[i], MAX_PATH); *done = 1; return path; }
    }
    /* (none: the first candidate, to be logged as not opened; with ms nothing, as that one may be a file passed over) */
    if (ms) path[0] = 0; else lstrcpynA(path, cand[0], MAX_PATH);
    if (ms) LOG_INFO("midi: Microsoft's gm.dls not found; midisynth=xp plays only that (copy it from Windows)");
    else LOG_INFO("music: no gm.dls found; set gmdls= in reAL.ini to a DLS or SoundFont file");
    *done = 1;
    return path;
}

const char *dm_gm_dls_path(void)    { static char path[MAX_PATH]; static int done; return gm_lookup(path, &done, 0); }
const char *dm_gm_dls_path_ms(void) { static char path[MAX_PATH]; static int done; return gm_lookup(path, &done, 1); }
