/* msynth: port of Microsoft's software synthesizer (dmsynth.dll 5.3.x, DirectX 9).  See msynth.h.
 *
 * Structure follows the original: CSynth (synth), CControlLogic (one per channel group: MIDI state, controller
 * curves, note queue), CVoice (a playing region: two LFOs, two envelopes, a DLS2 low-pass, CDigitalAudio sample
 * playback), CInstManager (downloaded waves/instruments).  All timing is in sample times; controllers are kept as
 * time-stamped value lists that the voices sample at the start of each update span.  Comments give the original
 * function addresses (image base 0x77480000). */
#include "msynth.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#if defined(__SSE2__) && !defined(MSYNTH_SCALAR)     /* (scalar: tests/msynth_ref.c) */
#define MS_SSE2
#include <emmintrin.h>
#endif

#include "msynth_tables.h"

#define I64MAX 0x7fffffffffffffffLL

/* ------------------------------------------------------------------ helpers */
static int32_t muldiv(int32_t a, int32_t b, int32_t c)  /* kernel32 MulDiv (rounds half away from zero) */
{
    int64_t r;
    if (!c) return -1;
    if (c < 0) { a = -a; c = -c; }
    if ((a < 0 && b < 0) || (a >= 0 && b >= 0)) r = ((int64_t)a * b + c / 2) / c;
    else r = ((int64_t)a * b - c / 2) / c;
    if (r > 2147483647 || r < -2147483647) return -1;
    return (int32_t)r;
}

#define DB2LIN(i) ms_db2lin[(i) + 1000]
#define FINE(i) ms_cent_fine[(i) + 100]
#define OCT(i) ms_cent_oct[(i) + 48]

/* 7748a150: cents -> 4096 * 2^(c/1200) */
static int32_t cents2ratio(int32_t c)
{
    if (c > 100) {
        if (c > 4800) c = 4800;
        return (int32_t)((OCT((c / 100) % 12) * (FINE(c % 100) << ((c / 100) / 12)))) >> 12;
    }
    if (c < -100) {
        if (c < -4800) c = -4800;
        int s = c / 100;
        return (OCT(-((-s) % 12)) * (FINE(-((-c) % 100)) >> ((-s) / 12))) >> 12;
    }
    return FINE(c);
}

/* 7748a100: millibels -> 12 bit gain */
static int32_t mb2gain(int32_t mb)
{
    int i = mb / 10;
    if (i < -1000) return DB2LIN(-1000);
    if (i >= 0) return DB2LIN(0);
    return DB2LIN(i);
}

static int16_t sat16add(int16_t a, int16_t b)
{
    int r = a + b;
    return r > 32767 ? 32767 : r < -32768 ? -32768 : (int16_t)r;
}

/* ------------------------------------------------------------------ controller curves and the note queue */
typedef struct ms_node { struct ms_node *next; int64_t t; int32_t v; } ms_node;
typedef struct { ms_node *head; int32_t cur; int32_t range; } ms_curve;   /* range: pitch bend */

static ms_node *node_new(int64_t t, int32_t v)
{
    ms_node *n = calloc(1, sizeof(*n));
    if (n) { n->t = t; n->v = v; }
    return n;
}

/* 77488650: insert keeping time order (after equal times), dropping an exact duplicate */
static void curve_add(ms_curve *c, int64_t t, int32_t v)
{
    ms_node *n = node_new(t, v), *p = c->head;
    if (!n) return;                     /* (out of memory: the change is lost, not a NULL write) */
    if (!p || t < p->t) { n->next = c->head; c->head = n; return; }
    for (;;) {
        if (p->t == t && p->v == v) { free(n); return; }
        ms_node *nx = p->next;
        if (!nx) { p->next = n; return; }
        if (t < nx->t) { n->next = nx; p->next = n; return; }
        p = nx;
    }
}

/* 77488930: value at time t */
static int32_t curve_at(const ms_curve *c, int64_t t)
{
    int32_t v = c->cur;
    for (ms_node *p = c->head; p && p->t <= t; p = p->next) v = p->v;
    return v;
}

/* 77488500: retire the entries before t; returns whether the list is empty */
static int curve_retire(ms_curve *c, int64_t t)
{
    ms_node *p;
    while ((p = c->head) && p->t < t) {
        c->head = p->next;
        c->cur = p->v;
        free(p);
    }
    return c->head == NULL;
}

/* 77488490: drop entries at or after t */
static int curve_cut(ms_curve *c, int64_t t)
{
    ms_node *p = c->head, *prev = NULL;
    while (p && p->t < t) { prev = p; p = p->next; }
    if (prev) prev->next = NULL; else c->head = NULL;
    while (p) { ms_node *n = p->next; free(p); p = n; }
    return c->head == NULL;
}

static void curve_clear(ms_curve *c) { curve_cut(c, -I64MAX - 1); }

/* note queue: 77488580 insert after equal times, 774887c0 pop if due */
typedef struct { ms_node *head; } ms_queue;

static void queue_add(ms_queue *q, int64_t t, uint32_t packed)
{
    ms_node *n = node_new(t, (int32_t)packed), *p = q->head;
    if (!n) return;
    if (!p || t < p->t) { n->next = q->head; q->head = n; return; }
    for (;;) {
        ms_node *nx = p->next;
        if (!nx) { p->next = n; return; }
        if (t < nx->t) { n->next = nx; p->next = n; return; }
        p = nx;
    }
}

static int queue_pop(ms_queue *q, int64_t end, int64_t *t, uint32_t *packed)
{
    ms_node *p = q->head;
    if (!p || p->t > end) return 0;
    *t = p->t; *packed = (uint32_t)p->v;
    q->head = p->next;
    free(p);
    return 1;
}

/* 77488830: pending events from t on happen at t with value 0 (note-ons become note-offs) */
static void queue_flatten(ms_queue *q, int64_t t)
{
    for (ms_node *p = q->head; p; p = p->next)
        if (p->t >= t) { p->t = t; p->v &= ~0xff; }
}

/* ------------------------------------------------------------------ downloaded data */
typedef struct ms_wave {
    struct ms_wave *next;
    uint32_t len;           /* samples, +1 guard sample */
    uint32_t rate;
    uint32_t id;
    void *data;             /* int16 or int8 (signed) */
    uint8_t fmt;            /* 1: 16 bit, 2: 8 bit */
    int refs;
    void *block;            /* download buffer copy owning data */
    int dead;               /* unloaded while still in use: freed when the last reference goes */
    uint8_t streaming;      /* +21 a streaming wave's buffer */
    uint8_t valid;          /* +23 filled (Refresh) */
    uint8_t guarded;        /* +24 the guard sample holds the next buffer's first */
    uint8_t rawbuf;         /* reAL: a streaming or one-shot buffer (dl_wavebuf): bytes until an articulation formats it */
    uint8_t formatted;      /* reAL: formatted (dl_wartic): an articulation naming it again changes nothing */
} ms_wave;

/* a wave articulation (77487920, 0x40 bytes): DMUS_WAVEARTDL, the format, the buffers (DirectX 8 voices) */
typedef struct ms_bufnode { struct ms_bufnode *next; ms_wave *w; } ms_bufnode;
typedef struct ms_wartic {
    struct ms_wartic *next;
    uint32_t id;            /* +04 */
    uint32_t idx, bus, nbuf, master, options;   /* +08 DMUS_WAVEARTDL */
    uint16_t tag, ch; uint32_t rate, avg; uint16_t align, bits, cb;  /* +1c WAVEFORMATEX */
    ms_bufnode *bufs;       /* +30 */
    uint8_t fmt;            /* +34 */
    int streaming;          /* +38 */
    int refs;               /* +3c */
    int dead;
} ms_wartic;

static void wave_unref(ms_wave *w, int n)
{
    w->refs -= n;
    if (w->dead && w->refs <= 0) { free(w->block); free(w); }
}

typedef struct ms_eg {      /* artic EG block (0x38 bytes in the original) */
    int64_t attack, decay, release;
    int16_t vel2attack, key2decay, sustain, range;
    int64_t delay, hold;
    int16_t x30, eg2cut;
} ms_eg;

typedef struct ms_lfo {     /* artic LFO block (0x28) */
    int32_t freq;
    int64_t delay;
    int16_t mw2vol, mw2pitch, lfo2vol, lfo2pitch, press2pitch, press2vol, lfo2cut, mw2cut, press2cut;
} ms_lfo;

typedef struct ms_fltp {    /* artic filter block (artic+0xc8) */
    int16_t nyq, cutoff, cutrel, q;
    int32_t qidx;
    int16_t vel2cut, key2cut;
} ms_fltp;

typedef struct ms_artic {
    ms_eg peg;              /* +0x00 */
    ms_eg veg;              /* +0x38 */
    ms_lfo lfo;             /* +0x70 */
    uint32_t rate;          /* +0x98 */
    int refs;               /* +0x9c */
    int16_t pan;            /* +0x9e */
    ms_lfo vib;             /* +0xa0 */
    ms_fltp flt;            /* +0xc8 */
} ms_artic;

typedef struct ms_region {
    struct ms_region *next;
    /* "source" block (region+4), copied into the voice's sample player */
    ms_wave *wave;          /* +04 */
    uint32_t loopstart;     /* +08 */
    uint32_t loopend;       /* +0c */
    uint32_t len;           /* +10 */
    uint32_t rate;          /* +14 */
    int16_t finetune;       /* +18 */
    uint32_t waveid;        /* +1c */
    uint8_t fmt;            /* +20 */
    uint8_t oneshot;        /* +21 */
    uint8_t unity;          /* +22 */
    uint32_t looptype;      /* +24 */
    ms_artic *artic;        /* +28 */
    int16_t atten;          /* +2c */
    int16_t tune;           /* +2e */
    uint8_t nonexcl;        /* +30 */
    uint8_t keyhi, keylo, group, velhi, vello;
    uint16_t wlopts;        /* +36 */
    uint32_t channel;       /* +38 */
} ms_region;

typedef struct ms_instr {
    struct ms_instr *next;
    ms_region *regions;
    uint32_t patch;
} ms_instr;

/* ------------------------------------------------------------------ voice parts */
typedef struct {            /* CVoiceLFO (voice+0x08 / +0x240) */
    ms_lfo p;
    int64_t start;
    ms_curve *mw;
    int64_t interval;
    ms_curve *press;
    int on;
} v_lfo;

typedef struct {            /* CVoiceEG (voice+0x50 / +0xa0) */
    ms_eg p;
    int64_t start, reltime;
    int on;
} v_eg;

typedef struct {            /* CVoiceFilter (voice+0x21c) */
    ms_fltp p;
    v_lfo *lfo;
    v_eg *peg;
    int32_t velcut, keycut;
} v_flt;

typedef struct {            /* CDigitalAudio (voice+0xf0) */
    ms_region src;          /* copy of the region's source block (wave .. looptype) */
    struct msynth *synth;   /* +24 */
    void *data;             /* +28 */
    int32_t base;           /* +2c pitch increment at no modulation (1/4096 samples) */
    int32_t inc;            /* +30 */
    int32_t lastpitch;      /* +34 */
    int32_t pos;            /* +38 position << 12 */
    int32_t lstart, lend, end;  /* +3c +40 +44 */
    int big;                /* +48 wave longer than 2^19 samples: positions rebased */
    int64_t pos64, lstart64, lend64, end64;  /* +50 .. +68 */
    int32_t rebase;         /* +70 */
    int oneshot;            /* +74 */
    int32_t b0, a1, a2;     /* +78 filter coefficients */
    int32_t y1, y2;         /* +84 filter state */
    ms_bufnode *node;       /* +8c the buffer playing (a wave voice) */
    ms_wartic *artic;       /* +90 a wave voice's articulation */
} v_da;

typedef struct ms_voice {
    struct ms_voice *next;
    v_lfo lfo;              /* +008 */
    v_eg peg;               /* +050 */
    v_eg veg;               /* +0a0 */
    v_da da;                /* +0f0 */
    ms_curve *pb, *expr, *vol, *pan, *press, *rev, *cho, *cc74;  /* +190 .. */
    struct msynth *synth;   /* +1ac */
    int64_t interval;       /* +1b0 */
    int64_t lastmix;        /* +1b8 */
    int64_t xpend;          /* XP's synth: the end of the stretch whose ramp a mix stopped inside (voice_mix) */
    int32_t panofs;         /* +1c0 */
    int32_t lastcut;        /* +1c4 */
    uint32_t seq;           /* +1c8 */
    int64_t start, stop;    /* +1d0 +1d8 */
    int64_t stopat;         /* +1e0 StopVoice's time (0: none) */
    int active;             /* +1e8 */
    int keyon;              /* +1ec */
    int stealing;           /* +1f0 */
    int32_t volmb;          /* +1f4 */
    int sustained;          /* +1f8 */
    uint16_t slot, note;    /* +1fc +1fe */
    uint32_t group;         /* +204 */
    uint32_t patch, prio;   /* +208 +20c */
    struct ms_cl *cl;       /* +210 */
    int32_t voiceid;        /* +214 */
    ms_region *region;      /* +218 */
    v_flt flt;              /* +21c */
    v_lfo vib;              /* +240 */
    uint32_t buses[33];     /* +288 count + ids */
    uint32_t looptype;      /* +30c */
    int multichan;          /* +310 */
    int32_t lastvol[32];    /* +314 */
    int32_t busofs[32];     /* +394 */
    int32_t lastgain[32];   /* +414 */
} ms_voice;

typedef struct ms_vev {     /* 77483ec0: an event of the control logic's voice list (0x48) */
    struct ms_vev *next;
    int64_t t;
    uint32_t slot, voiceid;
    int32_t vol, pitch;
    uint64_t start, lstart, lend;
    ms_wartic *artic;
} ms_vev;

/* ------------------------------------------------------------------ control logic (one per channel group) */
typedef struct ms_cl {
    struct msynth *synth;
    ms_queue q;             /* +008 */
    ms_curve mw[16];        /* +020 */
    ms_curve pb[16];        /* +1a0 */
    ms_curve vol[16];       /* +3a0 */
    ms_curve expr[16];      /* +520 */
    ms_curve pan[16];       /* +6a0 */
    ms_curve rev[16];       /* +820 */
    ms_curve cho[16];       /* +9a0 */
    ms_curve cc74[16];      /* +b20 */
    ms_curve press[16];     /* +1200 */
    uint32_t sustain[16];   /* +ca0 */
    uint16_t rpn[16];       /* +ce0 */
    uint8_t bankmsb[16], banklsb[16];  /* +d00 +d10 */
    uint32_t patch[16];     /* +d20 */
    int clean;              /* +d60 */
    uint32_t prio[16];      /* +d68 */
    int xgmode, gsmode;     /* +da8 +dac */
    uint16_t rpndata[16];   /* +db0 */
    int32_t master;         /* +dd0 master volume (millibels) */
    int32_t finetune[16];   /* +dd4 */
    int32_t scale[16][12];  /* +e14 */
    int32_t coarse[16];     /* +1114 */
    uint8_t chan[16];       /* +1154 */
    uint8_t drum[16];       /* +1164 */
    uint32_t mono[16];      /* +1174 */
    uint32_t buses[16][33]; /* +1380 */
    struct ms_vev *vev;     /* +11b8 DirectX 8 voices waiting to start (PlayVoice) */
} ms_cl;

/* ------------------------------------------------------------------ synth */
#define NBUCKET 31
struct msynth {
    ms_voice *freelist;     /* +20 */
    ms_voice *extra;        /* +24 */
    ms_voice *active;       /* +28 */
    int16_t maxvoices, extravoices;  /* +2c +2e */
    int64_t lastrender;     /* +18 */
    int32_t gain;           /* +84 */
    int32_t gain_l, gain_r; /* per-channel master gain in millibels (midiOutSetVolume L/R) */
    int dynpan, dynvol;     /* +88 +8c */
    int64_t interval;       /* +98 */
    uint32_t rate;          /* +a0 */
    int stereo;             /* +a4 */
    int mmx;                /* +268 */
    int xp;                 /* Windows XP's synth (swmidi.sys), not this one: msynth_set_xp */
    int gsbank;             /* Windows' MIDI device, not a DirectMusic port: msynth_set_gsbank */
    int64_t xpspare;        /* xp: the block whose spare voices synth_mix1 has freed, + 1 (0: none yet) */
    uint32_t fixes;         /* MS_FIX_* */
    int mute;               /* msynth_mute */
    ms_cl **cl;             /* +244 */
    uint32_t ncl;           /* +248 */
    uint32_t seq;           /* DAT_77498b64 */
    /* CInstManager (+a8) */
    ms_instr *instr[NBUCKET];
    ms_wave *waves[NBUCKET];
    ms_wartic *wartic[NBUCKET];     /* +a8+100 */
    uint32_t imrate;        /* +a8+fc */
    int64_t readpos;        /* IDirectSoundSource position */
    /* running statistics (+30..+64): the period's start, the accumulating period and the last completed one */
    int64_t statstart;      /* +30 */
    msynth_stats acc, last; /* +38 / +50 */
    uint32_t (*clock_ms)(void);     /* 7748edc0's millisecond clock (NULL: no CPU time) */
    /* the bus description of the Mix call in progress (per synth: two hosts render on two threads at once) */
    struct { const uint32_t *ids, *funcs; const int32_t *pitch; uint32_t n; } bus;
};

/* ================================================================== downloads (CInstManager) */

/* 77486a60: time cents -> samples, capped at rate*mult */
static int64_t tc2samples(int32_t tc, uint32_t rate, uint32_t mult)
{
    if (tc == (int32_t)0x80000000) return 0;
    int64_t v = (int64_t)(pow(2.0, tc * 1.2715657552083334e-08) * (double)rate);
    if (v >= 0 && (uint64_t)v > (uint32_t)(rate * mult)) v = (uint32_t)(rate * mult);
    return v;
}

/* 77486ac0: absolute pitch cents (16.16) -> LFO phase increment (2^24 per cycle) */
static int32_t pc2lfo(int32_t pc, uint32_t rate)
{
    return (int32_t)(int64_t)(pow(2.0, ((double)pc * 1.52587890625e-05 - 6900.0) * 0.0008333333333333334) * 7381975040.0 /
                              (double)rate);
}

/* 77486470 */
static void fltp_init(ms_fltp *f, uint32_t rate)
{
    f->nyq = (int16_t)(int32_t)(log((double)rate * 0.0022727272727272726) / log(2.0) * 1200.0 + 6900.0);
    f->cutoff = 0x7fff;
    f->q = 0; f->cutrel = 0; f->qidx = 0;
    f->key2cut = 0; f->vel2cut = 0;
}

/* 77486540 */
static void artic_init(ms_artic *a, uint32_t rate)
{
    int32_t f = (int32_t)(0x5000000ULL / rate);
    memset(a, 0, sizeof(*a));
    a->rate = rate;
    a->lfo.freq = f;
    a->vib.freq = f;
    a->peg.sustain = 1000;
    a->veg.sustain = 1000;
    fltp_init(&a->flt, rate);
}

static int16_t clamps(int v, int lo, int hi) { return (int16_t)(v < lo ? lo : v > hi ? hi : v); }

static void lfo_clamp(ms_lfo *l)      /* 77486120 */
{
    if (l->freq < 0x40) l->freq = 0x40; else if (l->freq > 0x1db0) l->freq = 0x1db0;
    if (l->delay < 0) l->delay = 0; else if (l->delay > 0x6baa8) l->delay = 0x6baa8;
    l->lfo2vol = clamps(l->lfo2vol, -1200, 1200);
    l->mw2vol = clamps(l->mw2vol, -1200, 1200);
    l->lfo2pitch = clamps(l->lfo2pitch, -1200, 1200);
    l->mw2pitch = clamps(l->mw2pitch, -1200, 1200);
    l->press2pitch = clamps(l->press2pitch, -1200, 1200);
    l->press2vol = clamps(l->press2vol, -1200, 1200);
    l->lfo2cut = clamps(l->lfo2cut, -12800, 12800);
    l->mw2cut = clamps(l->mw2cut, -12800, 12800);
    l->press2cut = clamps(l->press2cut, -12800, 12800);
}

static void eg_clamp(ms_eg *e)        /* 77486330 */
{
    if (e->attack < 0) e->attack = 0; else if (e->attack > 0x1aeaa0) e->attack = 0x1aeaa0;
    if (e->decay < 0) e->decay = 0; else if (e->decay > 0x1aeaa0) e->decay = 0x1aeaa0;
    e->sustain = clamps(e->sustain, 0, 1000);
    if (e->release < 0) e->release = 0; else if (e->release > 0x1aeaa0) e->release = 0x1aeaa0;
    e->range = clamps(e->range, -1200, 1200);
    e->key2decay = clamps(e->key2decay, -12000, 12000);
    e->vel2attack = clamps(e->vel2attack, -12000, 12000);
    e->x30 = clamps(e->x30, -12000, 12000);
    e->eg2cut = clamps(e->eg2cut, -12800, 12800);
}

static void flt_clamp(ms_fltp *f)     /* 774864d0 */
{
    if (f->cutoff == 0x7fff) { f->q = 0; f->vel2cut = 0; return; }
    f->cutoff = clamps(f->cutoff, 0x159f, 0x2e91);
    f->q = clamps(f->q, 0, 0xe1);
    /* (reAL) the row index was worked out from the raw Q at 0x501 and not clamped: a Q beyond 0..225 picked a row
     * past the 16 of ms_flt_*.  Taken from the clamped Q: the same row for every Q in range */
    f->qidx = (int32_t)(int64_t)((float)f->q * 0.06666667f + 0.5f);
    f->vel2cut = clamps(f->vel2cut, -12800, 12800);
}

#define OFS(i) ((const uint8_t *)buf + ofs[i])
#define S16(p, o) (*(const int16_t *)((const uint8_t *)(p) + (o)))
#define U16(p, o) (*(const uint16_t *)((const uint8_t *)(p) + (o)))
#define I32(p, o) (*(const int32_t *)((const uint8_t *)(p) + (o)))
#define U32(p, o) (*(const uint32_t *)((const uint8_t *)(p) + (o)))

/* 77486b10: articulation from DMUS_ARTICPARAMS (DLS1) or a DMUS_ARTICULATION2 chain of connection lists */
/* (lim: the download's size, as dl_wave: the structures read must be inside it) */
#define FITS(i, n) ((uint64_t)ofs[i] + (n) <= lim)
static int artic_parse(ms_artic *a, const void *buf, const uint32_t *ofs, uint32_t nofs, uint32_t lim, uint32_t idx,
                       uint32_t rate, int dls2)
{
    if (!dls2) {
        if (!FITS(idx, 4)) return -1;
        uint32_t i = U32(OFS(idx), 0);
        if (i) {
            if (i >= nofs || !FITS(i, 0x50)) return -1;
            const uint8_t *p = OFS(i);
            a->lfo.freq = pc2lfo(I32(p, 0), rate);
            a->lfo.delay = tc2samples(I32(p, 4), rate, 10);
            a->lfo.lfo2vol = (int16_t)((uint32_t)(I32(p, 8) * 10) >> 16);
            a->lfo.lfo2pitch = S16(p, 0xe);
            a->lfo.mw2vol = (int16_t)((uint32_t)(I32(p, 0x10) * 10) >> 16);
            a->lfo.mw2pitch = S16(p, 0x16);
            a->veg.attack = tc2samples(I32(p, 0x18), rate, 40);
            a->veg.decay = tc2samples(I32(p, 0x1c), rate, 40);
            a->veg.sustain = S16(p, 0x22);
            a->veg.release = tc2samples(I32(p, 0x24), rate, 40);
            a->veg.vel2attack = S16(p, 0x2a);
            a->veg.key2decay = S16(p, 0x2e);
            a->peg.key2decay = S16(p, 0x46);
            a->peg.range = S16(p, 0x4a);
            a->peg.vel2attack = S16(p, 0x42);
            a->peg.attack = tc2samples(I32(p, 0x30), rate, 40);
            a->peg.decay = tc2samples(I32(p, 0x34), rate, 40);
            a->peg.sustain = S16(p, 0x3a);
            a->peg.release = tc2samples(I32(p, 0x3c), rate, 40);
            a->pan = (int16_t)((I32(p, 0x4c) >> 12) / 125);
        }
    } else {
        if (!FITS(idx, 12)) return -1;
        const uint8_t *art = OFS(idx);
        uint32_t hops = 0;
        while (art) {
            uint32_t li = U32(art, 0);
            if (li) {
                if (li >= nofs || !FITS(li, 8)) return -1;
                const uint8_t *cl = OFS(li);
                uint32_t n = U32(cl, 4);
                if (n > (lim - ofs[li] - 8) / 12) return -1;     /* (the connections in the download) */
                const uint8_t *c = cl + 8;
                for (uint32_t k = 0; k < n; k++, c += 12) {
                    uint16_t src = U16(c, 0), ctl = U16(c, 2), dst = U16(c, 4);
                    int32_t sc = I32(c, 8);
                    int16_t hi = S16(c, 10);
                    switch (src) {
                    case 0:
                        switch (dst) {
                        case 0x20b: a->veg.delay = tc2samples(sc, rate, 40); break;
                        case 0x115: a->vib.delay = tc2samples(sc, rate, 10); break;
                        case 0x105: a->lfo.delay = tc2samples(sc, rate, 10); break;
                        case 4: a->pan = (int16_t)((sc >> 12) / 125); break;
                        case 0x104: a->lfo.freq = pc2lfo(sc, rate); break;
                        case 0x114: a->vib.freq = pc2lfo(sc, rate); break;
                        case 0x206: a->veg.attack = tc2samples(sc, rate, 40); break;
                        case 0x207: a->veg.decay = tc2samples(sc, rate, 40); break;
                        case 0x209: a->veg.release = tc2samples(sc, rate, 40); break;
                        case 0x20a: a->veg.sustain = hi; break;
                        case 0x30e: a->peg.sustain = hi; break;
                        case 0x30b: a->peg.decay = tc2samples(sc, rate, 40); break;
                        case 0x20c: a->veg.hold = tc2samples(sc, rate, 40); break;
                        case 0x30a: a->peg.attack = tc2samples(sc, rate, 40); break;
                        case 0x30d: a->peg.release = tc2samples(sc, rate, 40); break;
                        case 0x500: a->flt.cutoff = hi; a->flt.cutrel = (int16_t)(hi - a->flt.nyq + 0x29c0); break;
                        case 0x30f: a->peg.delay = tc2samples(sc, rate, 40); break;
                        case 0x310: a->peg.hold = tc2samples(sc, rate, 40); break;
                        case 0x501: a->flt.q = hi; a->flt.qidx = (int32_t)(int64_t)((float)hi * 0.06666667f + 0.5f); break;
                        }
                        break;
                    case 1:
                        if (ctl == 0) {
                            if (dst == 1) a->lfo.lfo2vol = (int16_t)((uint32_t)(sc * 10) >> 16);
                            else if (dst == 3) a->lfo.lfo2pitch = hi;
                            else if (dst == 0x500) a->lfo.lfo2cut = hi;
                        } else if (ctl == 8) {
                            if (dst == 1) a->lfo.press2vol = hi;
                            else if (dst == 3) a->lfo.press2pitch = hi;
                            else if (dst == 0x500) a->lfo.press2cut = hi;
                        } else if (ctl == 0x81) {
                            if (dst == 1) a->lfo.mw2vol = (int16_t)((uint32_t)(sc * 10) >> 16);
                            else if (dst == 3) a->lfo.mw2pitch = hi;
                            else if (dst == 0x500) a->lfo.mw2cut = hi;
                        }
                        break;
                    case 2:
                        if (dst == 0x206) a->veg.vel2attack = hi;
                        else if (dst == 0x30a) a->peg.vel2attack = hi;
                        else if (dst == 0x500) a->flt.vel2cut = hi;
                        break;
                    case 3:
                        if (dst == 0x30b) a->peg.key2decay = hi;
                        else if (dst == 0x207) a->veg.key2decay = hi;
                        else if (dst == 0x20c) a->peg.key2decay = hi;     /* sic */
                        else if (dst == 0x310) { a->peg.key2decay = hi; a->flt.key2cut = hi; }  /* sic: falls through */
                        else if (dst == 0x500) a->flt.key2cut = hi;
                        break;
                    case 5:
                        if (dst == 3) a->peg.range = hi;
                        else if (dst == 0x500) a->peg.eg2cut = hi;
                        break;
                    case 9:
                        if (ctl == 0) { if (dst == 3) a->vib.lfo2pitch = hi; }
                        else if (ctl == 8) { if (dst == 3) a->vib.press2pitch = hi; }
                        else if (ctl == 0x81) { if (dst == 3) a->vib.mw2pitch = hi; }
                        break;
                    }
                }
            }
            uint32_t nx = U32(art, 8);
            if (!nx) break;
            if (nx >= nofs || !FITS(nx, 12) || ++hops > nofs) return -1;   /* (a list that comes round: no end) */
            art = OFS(nx);
        }
    }
    lfo_clamp(&a->lfo);
    eg_clamp(&a->peg);
    eg_clamp(&a->veg);
    lfo_clamp(&a->vib);
    flt_clamp(&a->flt);
    return 0;
}

static ms_wave *find_wave(msynth *s, uint32_t id)
{
    for (ms_wave *w = s->waves[id % NBUCKET]; w; w = w->next)
        if (w->id == id) return w;
    return NULL;
}

/* 77486760 */
static void region_fix(ms_region *r)
{
    if (r->wave) {
        if (r->wave->len < r->len) r->len = r->wave->len;
        if (r->loopend == 0) r->loopend = 1;
        else if (r->len < r->loopend) r->loopend = r->len;
        if (r->loopend < r->loopstart) r->loopstart = r->loopend;
        if (r->loopend - r->loopstart < 6) r->oneshot = 1;
    }
    if (r->rate < 3000) r->rate = 3000; else if (r->rate > 200000) r->rate = 200000;
    if (r->unity > 0x7f) r->unity = 0x7f;
    r->finetune = clamps(r->finetune, -1200, 1200);
}

/* 774867f0: take the wave's length/rate/format; write the guard sample after the data */
static void region_link(ms_region *r)
{
    ms_wave *w = r->wave;
    if (!w) return;
    r->len = w->len;
    r->rate = w->rate;
    r->fmt = w->fmt;
    if (r->oneshot) {
        r->len--;
        if (w->fmt & 1) ((int16_t *)w->data)[r->len] = 0;
        else ((int8_t *)w->data)[r->len] = 0;
    } else {
        if (r->len <= r->loopstart) r->loopstart = 0;
        if (w->fmt & 1) ((int16_t *)w->data)[r->len - 1] = ((int16_t *)w->data)[r->loopstart];
        else ((int8_t *)w->data)[r->len - 1] = ((int8_t *)w->data)[r->loopstart];
    }
    region_fix(r);
}

static void artic_unref(ms_artic *a) { if (a && --a->refs == 0) free(a); }

static void instr_free(ms_instr *in)
{
    while (in->regions) {
        ms_region *r = in->regions;
        in->regions = r->next;
        artic_unref(r->artic);
        if (r->wave) wave_unref(r->wave, 1);
        free(r);
    }
    free(in);
}

/* 77487d40 */
static int dl_instrument(msynth *s, const void *buf, const uint32_t *ofs, uint32_t nofs, uint32_t lim, int dls2,
                         void **handle)
{
    if (!FITS(0, 0x18)) return -1;
    const uint8_t *di = OFS(0);
    ms_instr *in = calloc(1, sizeof(*in));
    if (!in) return -1;
    in->patch = U32(di, 0);
    uint32_t ri = U32(di, 4), hops = 0;
    while (ri) {
        /* (reAL: a region list that loops back took a region a pass until memory ran out; no list is longer than
         * the offset table) */
        if (ri >= nofs || !FITS(ri, 0x48) || ++hops > nofs) { instr_free(in); return -1; }
        const uint8_t *p = OFS(ri);
        ms_region *r = calloc(1, sizeof(*r));
        if (!r) { instr_free(in); return -1; }
        /* 77487c50 defaults */
        r->rate = 0x5622; r->unity = 0x3c; r->loopend = 1; r->oneshot = 1; r->keyhi = 0x7f; r->velhi = 0x7f;
        r->next = in->regions; in->regions = r;
        /* 774877c0 */
        ri = U32(p, 0x10);
        r->keyhi = p[2]; r->keylo = p[0];
        r->velhi = p[6]; r->vello = p[4];
        if (!r->velhi && !r->vello) r->velhi = 0x7f;
        r->nonexcl = p[8] & 1;
        r->group = p[10];
        r->atten = (int16_t)((uint32_t)(I32(p, 0x2c) * 10) >> 16);
        r->finetune = S16(p, 0x2a);
        r->unity = p[0x28];
        if (U32(p, 0x34) == 0) r->oneshot = 1;
        else {
            r->loopstart = U32(p, 0x40);
            r->loopend = U32(p, 0x44) + r->loopstart;
            r->oneshot = 0;
            r->looptype = U32(p, 0x3c);
        }
        r->rate = s->imrate;
        r->wlopts = U16(p, 0x18);
        r->channel = U32(p, 0x1c);
        if (r->channel != 1 && !(r->wlopts & 2)) { instr_free(in); return -2; }
        r->waveid = U32(p, 0x20);
        uint32_t ai = U32(p, 0xc);
        if (ai) {
            if (ai >= nofs) { instr_free(in); return -1; }
            ms_artic *a = malloc(sizeof(*a));
            if (!a) { instr_free(in); return -1; }
            artic_init(a, s->imrate);
            if (artic_parse(a, buf, ofs, nofs, lim, ai, s->imrate, dls2) < 0) { free(a); instr_free(in); return -1; }
            a->refs = 1;
            r->artic = a;
        }
        ms_wave *w = find_wave(s, r->waveid);
        /* (reAL: not a raw buffer still unformatted: its length is in bytes, and the guard sample went past its
         * block.  One an articulation formatted has its length in samples, its guard within the block) */
        if (w && (!w->rawbuf || w->formatted)) { r->wave = w; w->refs++; region_link(r); }
    }
    uint32_t gi = U32(di, 8);
    int fixed = 0;
    if (gi == 0) {
        /* dmsynth refuses an instrument with a region that has no articulation (DMUS_E_NOARTICULATION), so the
         * instrument goes silent.  reAL fixes it (MS_FIX_DEFAULT_ARTIC): such regions get the DLS default
         * articulation, what an empty connection list gives (no envelope times, full sustain, no modulation) */
        ms_artic *a = NULL;
        if (!(s->fixes & MS_FIX_DEFAULT_ARTIC))
            for (ms_region *r = in->regions; r; r = r->next)
                if (!r->artic) { instr_free(in); return -3; }
        for (ms_region *r = in->regions; r; r = r->next)
            if (!r->artic) {
                if (!a) {
                    a = malloc(sizeof(*a));
                    if (!a) { instr_free(in); return -1; }
                    artic_init(a, s->imrate);
                    lfo_clamp(&a->lfo); eg_clamp(&a->peg); eg_clamp(&a->veg); lfo_clamp(&a->vib); flt_clamp(&a->flt);
                    a->refs = 0;
                }
                r->artic = a;
                a->refs++;
                fixed = 1;
            }
    } else {
        if (gi >= nofs) { instr_free(in); return -1; }
        ms_artic *a = malloc(sizeof(*a));
        if (!a) { instr_free(in); return -1; }
        artic_init(a, s->imrate);
        if (artic_parse(a, buf, ofs, nofs, lim, gi, s->imrate, dls2) < 0) { free(a); instr_free(in); return -1; }
        a->refs = 0;
        for (ms_region *r = in->regions; r; r = r->next)
            if (!r->artic) { r->artic = a; a->refs++; }
        if (!a->refs) free(a);
    }
    ms_instr **b = &s->instr[in->patch % NBUCKET];
    if (U32(di, 0x14) & 1) {        /* GM instrument: behind the others */
        while (*b) b = &(*b)->next;
        *b = in;
    } else {
        in->next = *b;
        *b = in;
    }
    *handle = in;
    return fixed;       /* 1: downloaded with default articulation where the original refuses */
}

/* 77487250 */
/* (lim: the download's size.  The original points into the buffer and trusts its sizes; reAL copies the data, so a
 * size past the buffer would be read, and one near 4 GB wrap the copy's allocation) */
static int dl_wave(msynth *s, const void *buf, const uint32_t *ofs, uint32_t nofs, uint32_t lim, uint32_t id, void **handle)
{
    if (nofs < 1 || (uint64_t)ofs[0] + 0x1c > lim) return -6;
    const uint8_t *w = OFS(0);
    if (U16(w, 0xc) != 1) return -4;
    if (U16(w, 0xe) != 1) return -5;
    if (U32(w, 8) >= nofs) return -6;
    uint32_t at = ofs[U32(w, 8)];
    if ((uint64_t)at + 4 > lim) return -6;
    const uint8_t *wd = OFS(U32(w, 8));
    uint32_t size = U32(wd, 0);
    if (size > lim - at - 4) return -6;
    ms_wave *wv = calloc(1, sizeof(*wv));
    if (!wv) return -1;
    wv->id = id;
    wv->rate = U32(w, 0x10);
    /* the original keeps pointing into the download buffer and uses one sample past the data as guard */
    wv->block = calloc(1, size + 8);
    if (!wv->block) { free(wv); return -1; }
    memcpy(wv->block, wd + 4, size);
    wv->data = wv->block;
    if (U16(w, 0x1a) == 8) {
        wv->fmt = 2;
        for (uint32_t i = 0; i < size; i++) ((uint8_t *)wv->data)[i] -= 0x80;
        wv->len = size;
    } else if (U16(w, 0x1a) == 16) {
        wv->fmt = 1;
        wv->len = size >> 1;
    } else { free(wv->block); free(wv); return -7; }
    wv->len++;
    ms_wave **b = &s->waves[id % NBUCKET];
    wv->next = *b; *b = wv;
    wv->refs++;
    *handle = wv;
    return 0;
}

/* 77487430: a streaming (5) or one-shot (6) wave buffer: raw bytes, made playable by the articulation that names it */
static int dl_wavebuf(msynth *s, const void *buf, const uint32_t *ofs, uint32_t nofs, uint32_t lim, uint32_t type,
                      uint32_t id, void **handle)
{
    if (nofs < 1 || (uint64_t)ofs[0] + 4 > lim) return -6;
    const uint8_t *wd = OFS(0);
    uint32_t size = U32(wd, 0);
    if (size > lim - ofs[0] - 4) return -6;            /* (as dl_wave) */
    ms_wave *wv = calloc(1, sizeof(*wv));
    if (!wv) return -1;
    wv->id = id;
    wv->rate = 0x5622;
    wv->fmt = 1;
    wv->block = calloc(1, size + 8);
    if (!wv->block) { free(wv); return -1; }
    memcpy(wv->block, wd + 4, size);
    wv->data = wv->block;
    wv->len = size;
    if (type == 5) { wv->streaming = 1; wv->valid = 1; }
    wv->rawbuf = 1;
    ms_wave **b = &s->waves[id % NBUCKET];
    wv->next = *b; *b = wv;
    wv->refs++;
    *handle = wv;
    return 0;
}

static void wartic_free(ms_wartic *a)      /* 774876e0 */
{
    while (a->bufs) {
        ms_bufnode *n = a->bufs;
        a->bufs = n->next;
        wave_unref(n->w, 1);
        free(n);
    }
    free(a);
}
static void wartic_unref(ms_wartic *a)     /* 77487c30 */
{
    if (--a->refs == 0) wartic_free(a);
}

/* 77487920: a wave articulation: DMUS_WAVEARTDL, the WAVEFORMATEX, the buffers' download ids; the buffers take the
 * format (8-bit data made signed, the length in samples plus a guard sample copying the last) */
static int dl_wartic(msynth *s, const void *buf, const uint32_t *ofs, uint32_t nofs, uint32_t lim, uint32_t id, void **handle)
{
    if (nofs < 3) return -6;
    if ((uint64_t)ofs[0] + 18 > lim || (uint64_t)ofs[1] + 18 > lim) return -6;     /* (the structures inside the download) */
    const uint8_t *ad = OFS(0), *wf = OFS(1);
    const uint32_t *ids = (const uint32_t *)OFS(2);
    if (U32(ad, 8) > (lim - ofs[2]) / 4) return -6;           /* (the buffer ids too) */
    ms_wartic *a = calloc(1, sizeof(*a));
    if (!a) return -1;
    a->refs = 1;
    a->id = id;
    a->idx = U32(ad, 0); a->bus = U32(ad, 4); a->nbuf = U32(ad, 8); a->master = U32(ad, 12); a->options = U16(ad, 16);
    a->tag = U16(wf, 0); a->ch = U16(wf, 2); a->rate = U32(wf, 4); a->avg = U32(wf, 8); a->align = U16(wf, 12);
    a->bits = U16(wf, 14); a->cb = U16(wf, 16);
    if (a->bits == 8) a->fmt = 2;
    else if (a->bits == 16) a->fmt = 1;
    else { free(a); return -7; }
    /* every buffer found before any is changed: a failure leaves them as they were, and holds no reference */
    for (uint32_t i = 0; i < a->nbuf; i++) if (!find_wave(s, ids[i])) { free(a); return -8; }
    ms_bufnode **tail = &a->bufs;
    for (uint32_t i = 0; i < a->nbuf; i++) {
        ms_wave *w = find_wave(s, ids[i]);
        ms_bufnode *nd = calloc(1, sizeof(*nd));
        if (!nd) { wartic_free(a); return -1; }
        nd->w = w;
        w->refs++;                      /* (taken as it is linked: wartic_free lets go of exactly these) */
        *tail = nd; tail = &nd->next;
        w->rate = a->rate;
        /* (reAL: formatted once.  Each articulation naming a buffer converted it again in place: 8-bit samples
         * flipped back and a guard sample added past the block by the ninth, 16-bit lengths halved each time) */
        if (!w->formatted) {
            w->formatted = 1;
            if (a->fmt == 2) {
                for (uint32_t k = 0; k < w->len; k++) ((uint8_t *)w->data)[k] -= 0x80;
                w->fmt = 2;
            } else {
                w->len >>= 1;
                w->fmt = 1;
            }
            uint32_t n = w->len++;
            if (n + 1 > 1) {
                if (w->fmt == 2) ((uint8_t *)w->data)[n] = ((uint8_t *)w->data)[n - 1];
                else ((int16_t *)w->data)[n] = ((int16_t *)w->data)[n - 1];
            }
        }
        if (w->streaming) a->streaming = 1;
    }
    ms_wartic **b = &s->wartic[id % NBUCKET];
    a->next = *b; *b = a;
    *handle = a;
    return 0;
}

int msynth_download(msynth *s, const void *buf, uint32_t size, void **handle)
{
    const uint32_t *h = buf;
    if (size < 16 || h[3] > size) return -1;
    uint32_t nofs = h[2];
    if (nofs > (size - 16) / 4) return -1;      /* the offset table must fit in the buffer */
    uint32_t *ofs = malloc(nofs * sizeof(uint32_t) + 4);
    if (!ofs) return -1;
    for (uint32_t i = 0; i < nofs; i++) {
        if (h[4 + i] >= h[3]) { free(ofs); return -1; }
        ofs[i] = h[4 + i];
    }
    int r = -1;
    switch (h[0]) {
    case 1: case 3:                     /* (an instrument starts at the first offset: there has to be one) */
        r = nofs ? dl_instrument(s, buf, ofs, nofs, h[3], h[0] == 3, handle) : -6; break;
    case 2: r = dl_wave(s, buf, ofs, nofs, h[3], h[1], handle); break;
    case 4: r = dl_wartic(s, buf, ofs, nofs, h[3], h[1], handle); break;
    case 5: case 6: r = dl_wavebuf(s, buf, ofs, nofs, h[3], h[0], h[1], handle); break;
    default: break;
    }
    free(ofs);
    return r;
}

int msynth_unload(msynth *s, void *handle)
{
    for (int b = 0; b < NBUCKET; b++) {
        for (ms_instr **p = &s->instr[b]; *p; p = &(*p)->next)
            if (*p == handle) { ms_instr *in = *p; *p = in->next; instr_free(in); return 0; }
        for (ms_wartic **p = &s->wartic[b]; *p; p = &(*p)->next)
            if (*p == handle) { ms_wartic *a = *p; *p = a->next; wartic_unref(a); return 0; }
        for (ms_wave **p = &s->waves[b]; *p; p = &(*p)->next)
            if (*p == handle) {
                /* 774881d0: the download's reference goes; a wave still used by regions or playing voices stays
                 * alive (unlinked) until they let go */
                ms_wave *w = *p;
                *p = w->next;
                w->dead = 1;
                wave_unref(w, 1);
                return 0;
            }
    }
    return -1;
}

/* 774869e0: an instrument with this patch that has a region for (note, vel) */
static ms_instr *find_instr(msynth *s, uint32_t patch, uint32_t note, uint32_t vel)
{
    for (ms_instr *in = s->instr[patch % NBUCKET]; in; in = in->next) {
        if (in->patch != patch) continue;
        for (ms_region *r = in->regions; r; r = r->next)
            if (r->keylo <= note && note <= r->keyhi && r->vello <= vel && vel <= r->velhi) return in;
    }
    return NULL;
}

/* 77486920 */
static ms_region *next_region(ms_instr *in, ms_region *r, uint32_t note, uint32_t vel)
{
    for (r = r ? r->next : in->regions; r; r = r->next)
        if (!(note < r->keylo || r->keyhi < note || vel < r->vello || r->velhi < vel)) return r;
    return NULL;
}

/* ================================================================== voice parts */

/* 774895d0 */
static int64_t lfo_start(v_lfo *l, const ms_lfo *p, int64_t t, ms_curve *mw, ms_curve *press)
{
    l->press = press;
    l->mw = mw;
    l->on = 1;
    l->p = *p;
    l->start = t;
    if (!p->mw2pitch && !p->mw2vol && !p->lfo2pitch && !p->lfo2vol) { l->interval = 44100; return 44100; }
    l->interval = (int32_t)(0x200000 / (int64_t)p->freq);
    return l->interval;
}

/* 77489650 */
static int32_t lfo_wave(v_lfo *l, int64_t t, int64_t *next)
{
    if (!l->on) return 0;
    int64_t dt = t - (l->start + l->p.delay);
    if (dt < 0) { *next = -dt; return 0; }
    *next = l->interval;
    int64_t ph = (int64_t)l->p.freq * dt;
    return ms_sine[(ph >> 16) & 0xff];
}

static int32_t lfo_pitch(v_lfo *l, int64_t t, int64_t *next)     /* 77489770 */
{
    if (!l->on) return 0;
    int32_t press = curve_at(l->press, t), mw = curve_at(l->mw, t);
    int32_t w = lfo_wave(l, t, next);
    return (w * (l->p.lfo2pitch + (l->p.press2pitch * press) / 127 + (l->p.mw2pitch * mw) / 127)) / 100;
}

static int32_t lfo_vol(v_lfo *l, int64_t t, int64_t *next)       /* 774896d0 */
{
    if (!l->on) return 0;
    int32_t press = curve_at(l->press, t), mw = curve_at(l->mw, t);
    int32_t w = lfo_wave(l, t, next);
    return (w * (l->p.lfo2vol + (l->p.press2vol * press) / 127 + (l->p.mw2vol * mw) / 127)) / 100;
}

static int32_t lfo_cut(v_lfo *l, int64_t t)                      /* 77489810 */
{
    int64_t next;
    if (!l->on) return 0;
    int32_t press = curve_at(l->press, t), mw = curve_at(l->mw, t);
    int32_t w = lfo_wave(l, t, &next);
    return (w * (l->p.lfo2cut + (l->p.press2cut * press) / 127 + (l->p.mw2cut * mw) / 127)) / 100;
}

/* 77489920: envelope level 0..1000 (mapped: attack through the convex table) and the time to the next change */
static int32_t eg_level(v_eg *e, int64_t t, int64_t *next, int mapped)
{
    if (t > e->reltime) {
        int64_t dt = t - e->reltime, R = e->p.release;
        if (dt >= R) { *next = I64MAX; return 0; }
        int64_t rem = R - dt, tmp;
        int32_t lvl = eg_level(e, e->reltime, &tmp, mapped);
        int32_t v = (int32_t)((int64_t)lvl * rem / R);
        int64_t q = R >> 2, h = R >> 1;
        if (dt < q - 100) *next = q - dt;
        else if (dt < h - 100) *next = h - dt;
        else *next = rem;
        return v;
    }
    int64_t dt = t - e->start;
    if (dt < e->p.delay) { *next = e->p.delay - dt; return 0; }
    dt -= e->p.delay;
    if (dt < e->p.attack) {
        int64_t lvl = e->p.attack ? dt * 1000 / e->p.attack : 0;
        *next = e->p.attack - dt;
        if (lvl < 0) lvl = 0; else if (lvl > 1000) lvl = 1000;
        return mapped ? ms_egatk[lvl / 5] : (int32_t)lvl;
    }
    dt -= e->p.attack;
    if (dt < e->p.hold) { *next = e->p.hold - dt; return mapped ? ms_hold_level : 1000; }
    dt -= e->p.hold;
    int64_t D = e->p.decay;
    if (dt >= D) { *next = 44100; return e->p.sustain; }
    int32_t lvl = (int32_t)(1000 - (int64_t)(1000 - e->p.sustain) * dt / D);
    int64_t q = D >> 2, h = D >> 1;
    if (dt < q - 100) *next = q - dt;
    else if (dt < h - 100) *next = h - dt;
    else *next = D - dt;
    return lvl;
}

/* 7748bb90 */
static int64_t eg_start(v_eg *e, const ms_eg *p, int64_t t, uint16_t key, uint16_t vel, int64_t minattack)
{
    e->start = t;
    e->on = 1;
    e->reltime = I64MAX;
    e->p = *p;
    if (e->p.attack < minattack) e->p.attack = minattack;
    if (e->p.release < minattack) e->p.release = minattack;
    e->p.attack = e->p.attack * cents2ratio((e->p.vel2attack * vel) / 0x7f) / 0x1000;
    int32_t k = (e->p.key2decay * key) / 0x7f;
    e->p.hold = e->p.hold * cents2ratio(k) / 0x1000;
    e->p.decay = e->p.decay * cents2ratio(k) / 0x1000;
    e->p.decay = e->p.decay * (1000 - e->p.sustain) / 1000;
    return e->p.delay ? e->p.delay : e->p.attack;
}

/* 7748baa0: release at t */
static void eg_release(v_eg *e, int64_t t)
{
    if (e->on) {
        int32_t lvl = eg_level(e, t, &e->reltime, 1);
        e->p.release = (int64_t)lvl * e->p.release / 1000;
    }
    e->reltime = t;
}

/* 7748bb00: release at t, quickly (at most rate/70 samples) */
static void eg_release_fast(v_eg *e, int64_t t, uint32_t rate)
{
    if (e->on) {
        int32_t lvl = eg_level(e, t, &e->reltime, 1);
        e->p.release = (int64_t)lvl * e->p.release / 1000;
        if (e->p.release >= 0 && (uint64_t)e->p.release > rate / 0x46) e->p.release = rate / 0x46;
    }
    e->reltime = t;
}

static int32_t peg_pitch(v_eg *e, int64_t t, int64_t *next)   /* 77489cd0 */
{
    if (e->on) {
        if (e->p.range) return (e->p.range * eg_level(e, t, next, 0)) / 1000;
        *next = 44100;
    }
    return 0;
}

static int32_t peg_cut(v_eg *e, int64_t t)                      /* 77489d30 */
{
    int64_t next;
    if (e->on && e->p.eg2cut) return (e->p.eg2cut * eg_level(e, t, &next, 0)) / 1000;
    return 0;
}

/* 77489d80: low-pass coefficients for the cutoff in effect */
static void flt_coefs(v_flt *f, int64_t t, int32_t cc74, int32_t *b0, int32_t *a1, int32_t *a2)
{
    if (f->p.cutoff == 0x7fff) { *b0 = 0x40000000; *a1 = 0; *a2 = 0; return; }
    int32_t lfo = lfo_cut(f->lfo, t), eg = peg_cut(f->peg, t);
    int32_t row = f->p.qidx * 89;
    int32_t c = f->keycut + f->velcut + f->p.cutrel + lfo + eg + cc74;
    if (c >= 0) {
        int32_t i = c / 100, r = c % 100;
        if (i > 0x57) { *b0 = ms_flt_b0[row + 88]; *a1 = ms_flt_a1[row + 88]; *a2 = ms_flt_a2[row + 88]; return; }
        const int32_t *B = ms_flt_b0 + row + i, *A1 = ms_flt_a1 + row + i, *A2 = ms_flt_a2 + row + i;
        if (i > 0x53) {
            *b0 = (int32_t)((((uint32_t)(B[1] - B[0]) >> 1) * (uint32_t)r) / 0x32 + (uint32_t)B[0]);
            *a1 = A1[0] - (int32_t)((((uint32_t)(A1[0] - A1[1]) >> 1) * (uint32_t)r) / 0x32);
            *a2 = A2[0] - (int32_t)((((uint32_t)(A2[0] - A2[1]) >> 1) * (uint32_t)r) / 0x32);
            return;
        }
        *b0 = (int32_t)(((uint32_t)(B[1] - B[0]) * (uint32_t)r) / 100 + (uint32_t)B[0]);
        *a1 = A1[0] - (int32_t)(((uint32_t)(A1[0] - A1[1]) * (uint32_t)r) / 100);
        *a2 = A2[0] - (int32_t)(((uint32_t)(A2[0] - A2[1]) * (uint32_t)r) / 100);
        return;
    }
    *b0 = ms_flt_b0[row]; *a1 = ms_flt_a1[row]; *a2 = ms_flt_a2[row];
}

/* ================================================================== sample playback (CDigitalAudio) */

/* a wave's step at no modulation (1/4096 samples): rate * ratio / the synth's rate, the product 32 bits in the original */
static int32_t da_base(const msynth *s, uint32_t rate, int32_t ratio)
{
    const uint64_t p = (uint64_t)rate * (uint32_t)ratio;
    if (!(s->fixes & MS_FIX_STEP)) return (int32_t)((uint32_t)p / s->rate);
    return p / s->rate > 0x7fffff ? 0x7fffff : (int32_t)(p / s->rate);      /* (the ramps take a step << 8) */
}
/* the step with a pitch modulation.  The original's product wraps past 7 octaves in all, a bend range of 48 semitones on a
 * high note: below 0 (reAL: never) the voice ran backwards, out of its wave */
#define DA_STEP_MAX 0x7ffff
static int32_t da_step(const v_da *d, int32_t pitch)
{
    const int64_t p = (int64_t)cents2ratio(pitch) * d->base;
    if (!(d->synth->fixes & MS_FIX_STEP) && (int32_t)p >= 0) return (int32_t)p >> 12;
    return p >> 12 > DA_STEP_MAX ? DA_STEP_MAX : (int32_t)(p >> 12);
}

/* 7748a220 */
static void da_start(v_da *d, msynth *s, const ms_region *r, int32_t tune, uint32_t note)
{
    d->lastpitch = 0;
    d->y1 = d->y2 = 0;
    d->b0 = d->a1 = d->a2 = 0;
    d->node = NULL;                     /* (an instrument's note: no wave buffers, whatever the voice played before) */
    d->src = *r;
    d->data = r->wave->data;
    d->synth = s;
    d->oneshot = r->oneshot;
    r->wave->refs += 2;
    int32_t ratio = cents2ratio(r->finetune + tune + ((int32_t)note - r->unity) * 100);
    d->base = da_base(s, r->rate, ratio);
    d->inc = d->base;
    d->big = r->len > 0x7ffff;
    if (r->loopend - r->loopstart > 0x7ffff) d->oneshot = 1;
    d->pos64 = 0;
    d->lstart64 = (int64_t)r->loopstart << 12;
    d->lend64 = (int64_t)r->loopend << 12;
    d->end64 = (int64_t)r->len << 12;
    d->lstart = (int32_t)d->lstart64;
    d->lend = (int32_t)d->lend64;
    d->pos = 0;
    if ((uint64_t)d->lend64 <= (uint64_t)d->lstart64) d->oneshot = 1;
    d->end = d->big ? 0x7fffffff : (int32_t)d->end64;
}

/* 7748a650: keep positions of long waves within 32 bits by moving the data pointer */
static void da_rebase(v_da *d)
{
    if (!d->big) return;
    uint64_t p = (uint64_t)d->pos64;
    if (!d->oneshot && (uint64_t)d->lend64 <= p) p = (uint64_t)d->lend64;
    uint64_t smp = (p >> 12) & ~(uint64_t)1;
    d->rebase = (int32_t)smp;
    d->pos = (int32_t)(d->pos64 - (int64_t)(smp << 12));
    if ((uint64_t)d->lend64 >= (smp << 12) && (uint64_t)d->lend64 - (smp << 12) < 0x7fffffff) {
        d->lstart = (int32_t)(d->lstart64 - (int64_t)(smp << 12));
        d->lend = (int32_t)(d->lend64 - (int64_t)(smp << 12));
    } else { d->lstart = 0; d->lend = 0x7fffffff; }
    uint64_t e = (uint64_t)d->end64 - (smp << 12);
    d->end = ((uint64_t)d->end64 >= (smp << 12) && e < 0x80000000u) ? (int32_t)e : 0x7fffffff;
    uint64_t off = (uint64_t)(uint32_t)smp;
    if (d->src.fmt & 2) off >>= 1;
    d->data = (uint8_t *)d->src.wave->data + off * 2;
}

/* (reAL) whether a position is at or past the end, compared as a distance: the original's signed test missed a
 * position that ran past 2^31 (a wave of nearly 0x80000 samples, one step from its end) and read before the data.
 * The same as the original's for every position a voice reaches otherwise, negative ones (a long wave's loop moved
 * back) included */
static inline int past_end(int32_t end, int32_t pos) { return (int32_t)((uint32_t)pos - (uint32_t)end) >= 0; }

typedef struct {
    int32_t nsamples, step, dpitch, end, looplen;
    int32_t dgain[32];
    int32_t *old;
    int32_t db0, da1, da2;
} mixargs;

/* 774892c0 / 77488a60: stereo, linear interpolation, 16/8 bit samples */
static uint32_t mix_stereo(v_da *d, int16_t *out, const mixargs *m, int bits8)
{
    int32_t pos = d->pos, inc = d->inc, gL = m->old[0], gR = m->old[1];
    int32_t accI = inc << 8, accL = gL << 8, accR = gR << 8, cnt = m->step;
    int32_t k;
    for (k = 0; k < m->nsamples; k++) {
        if (past_end(m->end, pos)) {
            if (!m->looplen) break;
            do pos -= m->looplen; while (past_end(m->end, pos));    /* (a step of several loops) */
        }
        if (--cnt == 0) {
            accI += m->dpitch; accL += m->dgain[0]; inc = accI >> 8; gL = accL >> 8;
            accR += m->dgain[1]; gR = accR >> 8; cnt = m->step;
        }
        int32_t i = pos >> 12, f = pos & 0xfff, smp, a, b;
        pos += inc;
        if (bits8) { a = ((int8_t *)d->data)[i]; b = ((int8_t *)d->data)[i + 1]; }
        else { a = ((int16_t *)d->data)[i]; b = ((int16_t *)d->data)[i + 1]; }
        smp = (int32_t)((uint32_t)(b - a) * (uint32_t)f) >> 12;
        smp += a;
        int sh = bits8 ? 5 : 13;
        out[2 * k] = sat16add(out[2 * k], (int16_t)(gL * smp >> sh));
        out[2 * k + 1] = sat16add(out[2 * k + 1], (int16_t)(gR * smp >> sh));
    }
    m->old[0] = gL; m->old[1] = gR;
    d->inc = inc; d->pos = pos;
    return (uint32_t)k;
}

static inline int16_t pmulhw(int16_t a, int16_t b) { return (int16_t)(((int32_t)a * b) >> 16); }
static inline int16_t packss(int32_t v) { return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }

static inline int16_t mmx_interp(const v_da *d, uint32_t pos, int bits8, int fixwrap)
{
    int32_t a, b, f = pos & 0xfff;
    int32_t i = fixwrap ? ((int32_t)pos >> 12) : (int32_t)(pos >> 12);
    if (bits8) { a = (int16_t)(((uint8_t *)d->data)[i] << 8); b = (int16_t)(((uint8_t *)d->data)[i + 1] << 8); }
    else { a = ((int16_t *)d->data)[i]; b = ((int16_t *)d->data)[i + 1]; }
    return (int16_t)((a * (int16_t)(0x1000 - f) + b * (int16_t)f) >> 12);
}

/* 77492640 / 77492450: the MMX version, two frames at a time */
static uint32_t mix_stereo_mmx(v_da *d, int16_t *out, const mixargs *m, int bits8)
{
    const int fixwrap = (d->synth->fixes & MS_FIX_MMX_WRAP) != 0;
    uint32_t pos = (uint32_t)d->pos, inc = (uint32_t)d->inc, accI = inc << 8, i = 0, n2 = (uint32_t)m->nsamples * 2;
    uint32_t end = (uint32_t)m->end, ll = (uint32_t)m->looplen;
    int32_t accL = m->old[0] << 8, accR = m->old[1] << 8;
    uint32_t mL = (uint32_t)accL >> 5, mR = (uint32_t)accR >> 5;
    int32_t cnt = m->step;
#define MMX_PAST(e, p) (fixwrap ? past_end((int32_t)(e), (int32_t)(p)) : ((e) <= (p)))
    for (;;) {
        uint32_t next = pos;
        if (n2 <= i) { d->inc = (int32_t)inc; d->pos = (int32_t)next; return i >> 1; }
        if (MMX_PAST(end, pos)) {
            if (!ll) { d->inc = (int32_t)inc; d->pos = (int32_t)next; return i >> 1; }
            do pos -= ll; while (MMX_PAST(end, pos));
        }
        uint32_t p1 = pos + inc;
        cnt -= 2;
        if (cnt == 0) {
            accL += m->dgain[0]; accR += m->dgain[1];
            accI += (uint32_t)m->dpitch;
            mL = (uint32_t)(accL < 0 ? 0 : accL) >> 5;
            mR = (uint32_t)(accR < 0 ? 0 : accR) >> 5;
            inc = accI >> 8;
            cnt = m->step;
        }
        int single = 0;
        if (n2 <= i + 2) single = 1;
        else if (MMX_PAST(end, p1)) {
            if (!ll) single = 1;
            else do p1 -= ll; while (MMX_PAST(end, p1));
        }
#undef MMX_PAST
        int16_t gl = packss((int32_t)mL), gr = packss((int32_t)mR);
        if (single) {
            int16_t s0 = mmx_interp(d, pos, bits8, fixwrap);
            out[i] = sat16add(out[i], pmulhw(gl, s0));
            out[i + 1] = sat16add(out[i + 1], pmulhw(gr, s0));
            d->inc = (int32_t)inc; d->pos = (int32_t)p1;
            return (i + 2) >> 1;
        }
        int16_t s0 = mmx_interp(d, pos, bits8, fixwrap), s1 = mmx_interp(d, p1, bits8, fixwrap);
        out[i] = sat16add(out[i], pmulhw(gl, s0));
        out[i + 1] = sat16add(out[i + 1], pmulhw(gr, s0));
        out[i + 2] = sat16add(out[i + 2], pmulhw(gl, s1));
        out[i + 3] = sat16add(out[i + 3], pmulhw(gr, s1));
        pos = p1 + inc;
        i += 4;
    }
}

/* 77488ff0 / 77488d20: stereo with the DLS2 low-pass.  The original adds into the output with a 32 bit add and
 * tests the overflow flag of that, so it never saturates: results wrap at 16 bits. */
static uint32_t mix_stereo_flt(v_da *d, int16_t *out, const mixargs *m, int bits8)
{
    int32_t pos = d->pos, inc = d->inc, gL = m->old[0], gR = m->old[1];
    int32_t accI = inc << 8, accL = gL << 8, accR = gR << 8, cnt = m->step;
    int32_t b0 = d->b0, a1 = d->a1, a2 = d->a2;
    uint32_t k;
    for (k = 0; k < (uint32_t)m->nsamples; k++) {
        if (past_end(m->end, pos)) {
            if (!m->looplen) break;
            do pos -= m->looplen; while (past_end(m->end, pos));    /* (a step of several loops) */
        }
        if (--cnt == 0) {
            cnt = m->step;
            accI += m->dpitch; inc = accI >> 8;
            accL += m->dgain[0]; gL = accL >> 8;
            accR += m->dgain[1]; gR = accR >> 8;
            b0 += m->db0; a1 += m->da1; a2 += m->da2;
        }
        int32_t i = pos >> 12, f = pos & 0xfff, a, b, x;
        pos += inc;
        if (bits8) { a = ((int8_t *)d->data)[i]; b = ((int8_t *)d->data)[i + 1]; }
        else { a = ((int16_t *)d->data)[i]; b = ((int16_t *)d->data)[i + 1]; }
        x = ((int32_t)((uint32_t)(b - a) * (uint32_t)f) >> 12) + a;
        if (bits8) x *= 0x100;
        int32_t y = muldiv(x, b0, 0x40000000) + muldiv(d->y1, a1, 0x40000000) - muldiv(d->y2, a2, 0x40000000);
        d->y2 = d->y1; d->y1 = y;
        out[2 * k] = (int16_t)(out[2 * k] + (int16_t)(y * gL >> 15));
        out[2 * k + 1] = (int16_t)(out[2 * k + 1] + (int16_t)(y * gR >> 15));
    }
    m->old[0] = gL; m->old[1] = gR;
    d->inc = inc; d->pos = pos;
    d->b0 = b0; d->a1 = a1; d->a2 = a2;
    return k;
}

/* 774915e0 / 774907b0 / 77491c20 / 77490e00: mono buffers (DirectX 8 sinks: one per bus), optionally filtered.
 * Mirrors the original's batching: spans without wrap or ramp step; with MMX and two buffers the span is mixed in
 * pairs, where the filtered path saturates the scaled sample before adding (the scalar path truncates it). */
static inline __attribute__((always_inline)) uint32_t mix_multi_(v_da *d, int16_t **bufs, uint32_t nb, const mixargs *m,
                                                                 int bits8, int filter, int mmx)
{
    int32_t pos = d->pos, inc = d->inc, accI = inc << 8, cnt = m->step;
    int32_t xs[0x200];
    int32_t g[32], acc[32];
    int32_t b0 = d->b0, a1 = d->a1, a2 = d->a2, y1 = d->y1, y2 = d->y2;
    uint32_t k = 0, n = (uint32_t)m->nsamples;
    int sh = bits8 ? 5 : 13;
    for (uint32_t i = 0; i < nb; i++) { g[i] = m->old[i]; acc[i] = g[i] << 8; }
#define SAMPLE(p) (bits8 ? (int32_t)((int8_t *)d->data)[(p) >> 12] + \
        ((int32_t)((uint32_t)(((int8_t *)d->data)[((p) >> 12) + 1] - ((int8_t *)d->data)[(p) >> 12]) * (uint32_t)((p) & 0xfff)) >> 12) \
      : (int32_t)((int16_t *)d->data)[(p) >> 12] + \
        ((int32_t)((uint32_t)(((int16_t *)d->data)[((p) >> 12) + 1] - ((int16_t *)d->data)[(p) >> 12]) * (uint32_t)((p) & 0xfff)) >> 12))
#define FILTER(x) do { int64_t acc_ = (int64_t)(x) * b0 - (int64_t)y2 * a2; y2 = y1; acc_ += (int64_t)y1 * a1; \
                       y1 = (int32_t)(acc_ >> 30); } while (0)
    while (k < n) {
        if (past_end(m->end, pos)) {
            if (!m->looplen) break;
            do pos -= m->looplen; while (past_end(m->end, pos));    /* (a step of several loops) */
        }
        if (--cnt == 0) {
            cnt = m->step;
            accI += m->dpitch; inc = accI >> 8;
            for (int i = (int)nb - 1; i >= 0; i--) { acc[i] += m->dgain[i]; g[i] = acc[i] >> 8; }
            if (filter) { b0 += m->db0; a1 += m->da1; a2 += m->da2; }
        }
        int32_t di = inc > 0 ? inc : 1;      /* (a rate or bend down to a step of 0: no division by it) */
        /* (the samples left before the end, worked out without overflow: in 32 bits a distance plus a step past 2^31
         * came out negative, and the batch ran on past the end.  The same count wherever the sum fits) */
        uint64_t left = ((uint64_t)((uint32_t)m->end - (uint32_t)pos) + (uint32_t)di - 1) / (uint32_t)di;
        int32_t batch = n - k < left ? (int32_t)(n - k) : (int32_t)left;
        if ((uint32_t)cnt < (uint32_t)batch) batch = cnt;
        cnt = cnt + 1 - batch;
        uint32_t bend = (uint32_t)batch + k;
        if (k >= bend) continue;
#ifdef MS_SSE2
        /* (unfiltered, the pairs come to the same as the passes below, which are faster: a gain up to 0x2000 can't saturate) */
        const int pairs = filter || (uint32_t)g[0] > 0x2000 || (uint32_t)g[1] > 0x2000;
#else
        const int pairs = 1;
#endif
        if (mmx && nb == 2 && pairs && (int32_t)k < (int32_t)(bend - 3)) {
            do {
                int32_t s0 = SAMPLE(pos), s1 = SAMPLE(pos + inc);
                pos += 2 * inc;
                if (filter) { FILTER(s0); s0 = y1; FILTER(s1); s1 = y1; }
                for (int c = 0; c < 2; c++) {
                    bufs[c][k] = sat16add(bufs[c][k], packss(g[c] * s0 >> sh));
                    bufs[c][k + 1] = sat16add(bufs[c][k + 1], packss(g[c] * s1 >> sh));
                }
                k += 2;
            } while (k < bend - 3);
        }
        /* (the gains hold over a batch: its samples first, then each bus in one pass, in the same order per sample.
         * A batch is at most a step, 0x200: in pieces all the same if it were ever longer) */
        while (k < bend) {
            const uint32_t len = bend - k < 0x200 ? bend - k : 0x200;
            uint32_t j0 = 0;
#ifdef MS_SSE2
            /* a + ((b - a) * f >> 12) = (a * (0x1000 - f) + b * f) >> 12: the pair is one dword of the wave */
            if (!bits8 && !filter) {
                const int16_t *w = (const int16_t *)d->data;
                int32_t pr[4];
                __m128i vp = _mm_set_epi32(pos + 3 * inc, pos + 2 * inc, pos + inc, pos);
                const __m128i vi = _mm_set1_epi32(4 * inc), fm = _mm_set1_epi32(0xfff), one = _mm_set1_epi32(0x1000);
                for (; j0 + 4 <= len; j0 += 4) {
                    for (int q = 0; q < 4; q++) memcpy(&pr[q], w + ((pos + q * inc) >> 12), 4);
                    const __m128i s4 = _mm_set_epi32(pr[3], pr[2], pr[1], pr[0]);
                    const __m128i f = _mm_and_si128(vp, fm);
                    const __m128i c = _mm_or_si128(_mm_slli_epi32(f, 16), _mm_sub_epi32(one, f));
                    _mm_storeu_si128((__m128i *)(xs + j0), _mm_srai_epi32(_mm_madd_epi16(s4, c), 12));
                    vp = _mm_add_epi32(vp, vi);
                    pos += 4 * inc;
                }
            }
#endif
            for (uint32_t j = j0; j < len; j++) {
                int32_t x = SAMPLE(pos);
                pos += inc;
                if (filter) { FILTER(x); x = y1; }
                xs[j] = x;
            }
            for (int i = (int)nb - 1; i >= 0; i--) {
                int16_t *o = bufs[i] + k;
                const uint32_t gi = (uint32_t)g[i];
                uint32_t j = 0;
#ifdef MS_SSE2
                /* a sample of the wave is 16 bits, and so is a gain: the product's bits sh..sh + 15 out of its halves */
                if (g[i] == (int16_t)g[i]) {
                    const __m128i vg = _mm_set1_epi16((int16_t)g[i]);
                    for (; j + 8 <= len; j += 8) {
                        const __m128i x0 = _mm_loadu_si128((const __m128i *)(xs + j));
                        const __m128i x1 = _mm_loadu_si128((const __m128i *)(xs + j + 4));
                        const __m128i x = _mm_packs_epi32(x0, x1);
                        if (filter) {   /* (its overshoot past 16 bits: the rest in 32) */
                            const __m128i e0 = _mm_cmpeq_epi32(x0, _mm_srai_epi32(_mm_unpacklo_epi16(x, x), 16));
                            const __m128i e1 = _mm_cmpeq_epi32(x1, _mm_srai_epi32(_mm_unpackhi_epi16(x, x), 16));
                            if (_mm_movemask_epi8(_mm_and_si128(e0, e1)) != 0xffff) break;
                        }
                        const __m128i v = _mm_or_si128(_mm_slli_epi16(_mm_mulhi_epi16(x, vg), bits8 ? 11 : 3),
                                                       _mm_srli_epi16(_mm_mullo_epi16(x, vg), bits8 ? 5 : 13));
                        _mm_storeu_si128((__m128i *)(o + j), _mm_adds_epi16(_mm_loadu_si128((const __m128i *)(o + j)), v));
                    }
                }
                const __m128i vgi = _mm_set1_epi32((int32_t)gi);
                const __m128i vsh = _mm_cvtsi32_si128(sh);
                for (; j + 8 <= len; j += 8) {
                    __m128i x0 = _mm_loadu_si128((const __m128i *)(xs + j));
                    __m128i x1 = _mm_loadu_si128((const __m128i *)(xs + j + 4));
                    __m128i p0e = _mm_mul_epu32(x0, vgi);
                    __m128i p0o = _mm_mul_epu32(_mm_srli_si128(x0, 4), vgi);
                    __m128i p0 = _mm_unpacklo_epi32(_mm_shuffle_epi32(p0e, _MM_SHUFFLE(0, 0, 2, 0)),
                                                    _mm_shuffle_epi32(p0o, _MM_SHUFFLE(0, 0, 2, 0)));
                    __m128i p1e = _mm_mul_epu32(x1, vgi);
                    __m128i p1o = _mm_mul_epu32(_mm_srli_si128(x1, 4), vgi);
                    __m128i p1 = _mm_unpacklo_epi32(_mm_shuffle_epi32(p1e, _MM_SHUFFLE(0, 0, 2, 0)),
                                                    _mm_shuffle_epi32(p1o, _MM_SHUFFLE(0, 0, 2, 0)));
                    p0 = _mm_srai_epi32(_mm_slli_epi32(_mm_sra_epi32(p0, vsh), 16), 16);
                    p1 = _mm_srai_epi32(_mm_slli_epi32(_mm_sra_epi32(p1, vsh), 16), 16);
                    __m128i packed = _mm_packs_epi32(p0, p1);
                    _mm_storeu_si128((__m128i *)(o + j), _mm_adds_epi16(_mm_loadu_si128((const __m128i *)(o + j)), packed));
                }
#endif
                for (; j < len; j++) o[j] = sat16add(o[j], (int16_t)((int32_t)(gi * (uint32_t)xs[j]) >> sh));
            }
            k += len;
        }
    }
#undef SAMPLE
#undef FILTER
    d->inc = inc; d->pos = pos;
    if (filter) { d->y2 = y2; d->y1 = y1; d->b0 = b0; d->a1 = a1; d->a2 = a2; }
    for (uint32_t i = 0; i < nb; i++) m->old[i] = g[i];
    return k;
}
/* mix_multi_ made for each format and filter, so the per-sample tests go */
static uint32_t mix_multi(v_da *d, int16_t **bufs, uint32_t nb, const mixargs *m, int bits8, int filter, int mmx)
{
    if (bits8) return filter ? mix_multi_(d, bufs, nb, m, 1, 1, mmx) : mix_multi_(d, bufs, nb, m, 1, 0, mmx);
    return filter ? mix_multi_(d, bufs, nb, m, 0, 1, mmx) : mix_multi_(d, bufs, nb, m, 0, 0, mmx);
}

/* the guard sample of a streaming voice's buffer: the first of the next one, once that is filled */
static void da_guard(v_da *d)
{
    ms_wave *cw = d->node->w;
    const ms_wave *nw = (d->node->next ? d->node->next : d->artic->bufs)->w;
    if (!nw->valid) return;
    if (d->src.fmt == 2) ((uint8_t *)cw->data)[cw->len - 1] = ((const uint8_t *)nw->data)[0];
    else ((int16_t *)cw->data)[cw->len - 1] = ((const int16_t *)nw->data)[0];
    cw->guarded = 1;
}

/* 7748a720: mix nsamples of this voice; returns 0 when the voice has ended */
static int da_mix(v_da *d, int16_t **bufs, uint32_t nbuf, int stereo, uint32_t n, uint32_t maxdelta,
                  const int32_t *newg, int32_t *oldg, int32_t pitch, int filter, int32_t b0, int32_t a1, int32_t a2)
{
    msynth *s = d->synth;
    if (n == 0) {
        d->inc = da_step(d, pitch);
        d->lastpitch = pitch;
        d->b0 = b0; d->a1 = a1; d->a2 = a2;
        return 1;
    }
    if (d->artic && d->artic->streaming) {     /* a streaming wave: wait for the buffer; the guard from the next */
        ms_wave *cw = d->node->w;
        if (!cw->valid) return 1;
        if (!cw->guarded) da_guard(d);
    }
    if (!d->src.wave || !d->src.wave->data) return 0;
    uint32_t dp = (uint32_t)abs(pitch - d->lastpitch) * 2;
    if ((int32_t)maxdelta <= (int32_t)dp) maxdelta = dp;
    d->lastpitch = pitch;
    uint32_t step;
    if ((maxdelta >> 1) == 0 || (step = (n * 8) / (maxdelta >> 1)) > 0x200) step = 0x200;
    else if (step == 0) step = 1;
    step = (step + 3) & ~3u;
    int32_t target = da_step(d, pitch);
    mixargs m;
    memset(&m, 0, sizeof(m));
    m.step = (int32_t)step;
    m.dpitch = muldiv(target - d->inc, (int32_t)(step << 8), (int32_t)n);
    int flags = 0;
    if (stereo) {
        m.dgain[0] = muldiv(newg[0] - oldg[0], (int32_t)(step << 8), (int32_t)n);
        m.dgain[1] = muldiv(newg[1] - oldg[1], (int32_t)(step << 8), (int32_t)n);
        flags = 0x40;
    } else {
        for (uint32_t i = 0; i < nbuf && i < 32; i++) m.dgain[i] = muldiv(newg[i] - oldg[i], (int32_t)(step << 8), (int32_t)n);
    }
    if (s->mmx && n > 8) flags |= 0x10;
    flags |= d->src.fmt;
    if (filter) {
        flags |= 0x80;
        m.db0 = muldiv(b0 - d->b0, (int32_t)step, (int32_t)n);
        m.da1 = muldiv(a1 - d->a1, (int32_t)step, (int32_t)n);
        m.da2 = muldiv(a2 - d->a2, (int32_t)step, (int32_t)n);
    }
    m.old = oldg;
    for (;;) {
        if (n < 9) flags &= ~0x10;
        if (d->big) da_rebase(d);
        if (!d->oneshot) {
            m.end = d->lend;
            m.looplen = d->lend - d->lstart;
            if (m.looplen <= target) return 0;
            if (d->end < m.looplen) return 0;
        } else {
            m.end = d->end;
            /* a wave voice's buffer stops two samples short of its length (guard included), one when the next
             * buffer is ready to continue (streaming).  (For a buffer of more than 0x7ffff samples m.end is rebased
             * (da_rebase) and the length is not, so the test fails and such a voice plays through its guard sample,
             * which stays inside the block.  dmsynth's 7748a720 is not checked against: left as ported) */
            if (d->node && d->node->w && (int32_t)d->node->w->len - 1 <= (m.end >> 12)) {
                ms_bufnode *nx = d->node->next ? d->node->next : d->artic->bufs;
                m.end = ((int32_t)d->node->w->len - (nx && nx->w->valid ? 1 : 2)) * 0x1000;
                if ((s->fixes & MS_FIX_WAVE_END) && !(nx && nx->w->valid)) m.end += 0x1000;     /* through the last sample */
            }
            m.looplen = 0;
        }
        m.nsamples = (int32_t)n;
        uint32_t mixed;
        int16_t *out = bufs[0];
        switch (flags) {
        case 0x41: case 0x42: mixed = mix_stereo(d, out, &m, flags & 2); break;
        case 0x51: case 0x52: mixed = mix_stereo_mmx(d, out, &m, flags & 2); break;
        case 0xc1: case 0xc2: case 0xd1: case 0xd2: mixed = mix_stereo_flt(d, out, &m, flags & 2); break;
        case 0x01: case 0x11: case 0x02: case 0x12:
            mixed = mix_multi(d, bufs, nbuf, &m, flags & 2, 0, s->mmx); break;
        case 0x81: case 0x91: case 0x82: case 0x92:
            mixed = mix_multi(d, bufs, nbuf, &m, flags & 2, 1, s->mmx); break;
        default: return 0;
        }
        if (d->big) {
            d->pos64 = d->pos;
            d->pos64 += (int64_t)(uint32_t)d->rebase << 12;
            d->rebase = 0;
        }
        if (!d->oneshot) {
            if (n <= mixed) break;
            d->pos += d->lstart - d->lend;
            for (uint32_t i = 0; i < nbuf; i++) bufs[i] += mixed << (stereo & 31);
        } else {
            if (n <= mixed) break;
            if (!d->artic || !d->artic->streaming) return 0;
            /* a streaming wave goes on with its next buffer once that is filled */
            ms_wave *cw = d->node->w;
            cw->valid = 0; cw->guarded = 0;
            d->node = d->node->next ? d->node->next : d->artic->bufs;
            cw = d->node->w;
            d->data = cw->data;
            if (!cw->valid) { d->inc = target; return 1; }
            da_guard(d);
            d->pos = 0;
            /* (by what this pass mixed: the running total moved the output on too far from a third buffer on, past
             * its end) */
            for (uint32_t i = 0; i < nbuf; i++) bufs[i] += mixed << (stereo & 31);
        }
        n -= mixed;
    }
    d->inc = target;
    d->b0 = b0; d->a1 = a1; d->a2 = a2;
    return 1;
}

/* ================================================================== voices (CVoice) */

static int32_t curve_mb(const ms_curve *c, int64_t t) { return ms_cc2mb[curve_at(c, t) & 0x7f]; }

/* the bus description of the Mix call in progress (77485a00 stores it in the synth for the voices) */
static int find_bus(msynth *s, uint32_t id, uint32_t *func, int32_t *pitch, uint32_t *index);

static void voice_free_wave(ms_voice *v)    /* 7748b160 */
{
    v->active = 0;
    if (v->da.src.wave) { wave_unref(v->da.src.wave, 2); v->da.src.wave = NULL; }
    if (v->da.artic) { wartic_unref(v->da.artic); v->da.artic = NULL; }
    v->da.node = NULL;                  /* (one of the articulation's buffers) */
}

/* 7748b380: pitch modulation (cents) at t */
static int32_t voice_pitch(ms_voice *v, int64_t t)
{
    int64_t next = v->interval;
    int32_t p = lfo_pitch(&v->lfo, t, &next);
    if (next < v->interval) v->interval = next;
    p += lfo_pitch(&v->vib, t, &next);
    if (next < v->interval) v->interval = next;
    p += peg_pitch(&v->peg, t, &next);
    if (next < v->interval) v->interval = next;
    p += (curve_at(v->pb, t) - 0x2000) * v->pb->range >> 13;
    return p;
}

/* 7748b1b0: volume (millibels) at t: overall, left, right, reverb and chorus sends */
static void voice_vol(ms_voice *v, int64_t t, int32_t *base, int32_t *L, int32_t *R, int32_t *rev, int32_t *cho)
{
    msynth *s = v->synth;
    int64_t next = v->interval;
    int32_t vm = 0;
    if (v->veg.on) vm = (int32_t)((uint32_t)eg_level(&v->veg, t, &next, 1) * 0x60) / 10 - 0x2580;
    v->volmb = vm;
    if (next < v->interval) v->interval = next;
    *base = vm;
    *base += lfo_vol(&v->lfo, t, &next);
    if (next < v->interval) v->interval = next;
    *base += curve_mb(v->expr, t);
    if (s->dynvol) *base += curve_mb(v->vol, t);
    int32_t raw = *base;
    int32_t boost = s->xp ? MS_XP_BOOST : 0;
    *base = raw + s->gain + boost;
    if (s->stereo) {
        *L = raw + s->gain_l + boost;
        *R = raw + s->gain_r + boost;
    } else {
        *L = *base;
        *R = *base;
    }
    if (s->stereo && s->dynpan && !v->multichan) {
        int p;
        if (!v->pan) p = 0x3f;
        else {
            p = curve_at(v->pan, t) + v->panofs;
            if (p < 0) p = 0; else if (p > 0x7f) p = 0x7f;
        }
        *L += ms_pan[127 - p];
        *R += ms_pan[p];
    }
    *rev = ms_send2mb[curve_at(v->rev, t) & 0x7f] + *base;
    *cho = ms_send2mb[curve_at(v->cho, t) & 0x7f] + *base;
}

/* 7748bd10: note off at t */
static void voice_noteoff(ms_voice *v, int64_t t)
{
    if (!v->keyon) return;
    if (t <= v->start) t = v->start + 1;
    eg_release(&v->peg, t);
    eg_release(&v->veg, t);
    v->stop = t;
    v->keyon = 0;
    v->sustained = 0;
    v->stopat = 0;
    if (v->looptype == 1) v->da.oneshot = 1;
}

/* 7748bdb0: fast release (stealing, exclusive groups, all sound off) */
static void voice_stop(ms_voice *v, int64_t t)
{
    msynth *s = v->synth;
    v->stealing = 1;
    if (!v->keyon && !v->sustained) { eg_release_fast(&v->veg, v->stop, s->rate); return; }
    if (t <= v->start) t = v->start + 1;
    eg_release(&v->peg, t);
    eg_release_fast(&v->veg, t, s->rate);
    v->stop = t;
    v->keyon = 0;
    v->sustained = 0;
}

typedef struct {
    ms_curve *mw, *pb, *expr, *vol, *pan, *press, *rev, *cho, *cc74;
    const uint32_t *buses;
} ms_chan;

/* 7748be80: start a voice for a region */
static int voice_noteon(ms_voice *v, msynth *s, ms_region *r, int64_t t, const ms_chan *c, uint16_t note, uint16_t vel,
                        int32_t master, int32_t tune)
{
    v->synth = s;
    ms_artic *a = r->artic;
    if (!a) return 0;
    v->looptype = r->looptype;
    int32_t vb = master;
    if (!s->dynvol) vb += curve_mb(c->vol, t);
    tune += r->tune;
    v->group = r->group;
    int32_t iv = vb + r->atten + ms_cc2mb[vel & 0x7f];
    v->panofs = a->pan;
    v->multichan = r->wlopts & 2;
    uint32_t func;
    int32_t bp;
    if (c->buses[0] == 1 && find_bus(s, c->buses[1], &func, NULL, NULL) && func == 0) v->multichan = 1;
    int32_t volR = iv, volL = iv;
    if (s->stereo && !s->dynpan && !v->multichan) {
        int p = curve_at(c->pan, t) + v->panofs;
        if (p < 0) p = 0; else if (p > 0x7f) p = 0x7f;
        volR = ms_pan[p] + iv;
        volL = ms_pan[127 - p] + iv;
    }
    int32_t pofs = 0;
    int dyn = 0;
    for (uint32_t i = 0; i < c->buses[0] && i < 32; i++) {
        bp = 0;
        if (!find_bus(s, c->buses[1 + i], &func, &bp, NULL)) continue;
        if (!dyn) pofs = bp;
        v->busofs[i] = -0x2580;
        if (func < 0x12) {
            if (!(r->wlopts & 2)) {
                if (func == 0) v->busofs[i] = volL;
                else if (func == 1) v->busofs[i] = volR;
            } else if (r->channel & (1u << func)) v->busofs[i] = iv;
        } else if (func <= 0x200) {
            if (func == 0x200) dyn = 1;
            v->busofs[i] = iv;
        } else if (func == 0xffffffff) v->busofs[i] = -0x2580;
        else v->busofs[i] = iv;
        v->lastvol[i] = -0x2580;
        v->lastgain[i] = DB2LIN(-1000);
    }
    int64_t iv64;
    v->interval = lfo_start(&v->lfo, &a->lfo, t, c->mw, c->press);
    iv64 = lfo_start(&v->vib, &a->vib, t, c->mw, c->press);
    if (iv64 < v->interval) v->interval = iv64;
    iv64 = eg_start(&v->peg, &a->peg, t, note, vel, 0);
    if (iv64 < v->interval) v->interval = iv64;
    iv64 = eg_start(&v->veg, &a->veg, t, note, vel, s->xp ? 0 : s->rate / 1000);   /* (XP's has no minimum) */
    if (iv64 < v->interval) v->interval = iv64;
    if (s->interval < v->interval) v->interval = s->interval;
    v->flt.p = a->flt;
    v->flt.lfo = &v->lfo;
    v->flt.peg = &v->peg;
    v->flt.velcut = (a->flt.vel2cut * vel) / 0x7f;
    v->flt.keycut = (a->flt.key2cut * note) / 0x7f;
    if (!r->wave || !r->wave->data) return 0;
    da_start(&v->da, s, r, tune, note);
    v->pb = c->pb; v->press = c->press; v->expr = c->expr; v->vol = c->vol; v->pan = c->pan;
    v->rev = c->rev; v->cho = c->cho; v->cc74 = c->cc74;
    memcpy(v->buses, c->buses, sizeof(v->buses));
    v->lastmix = t - 1;
    v->xpend = 0;
    v->keyon = 1;
    v->stealing = 0;
    v->sustained = 0;
    v->start = t;
    v->stop = I64MAX;
    v->stopat = 0;
    if (v->interval == 0) {
        int32_t pitch = voice_pitch(v, t);
        int32_t cut = (curve_at(v->cc74, t) - 0x40) * 100, b0, a1, a2;
        v->lastcut = cut;
        flt_coefs(&v->flt, t, cut, &b0, &a1, &a2);
        da_mix(&v->da, NULL, 0, 0, 0, 0, NULL, NULL, pitch + pofs, v->flt.p.cutoff != 0x7fff, b0, a1, a2);
    }
    v->volmb = 0;
    return 1;
}

/* swmidi's block, 1024 frames at 22050 Hz (the 0x1000-byte buffers it renders, FUN_0001838a), at this synth's rate */
static int64_t ms_xp_block(const msynth *s) { return (int64_t)s->rate * 1024 / 22050; }

/* 7748b480: mix the voice over [start, end).
 * The voice's pitch, volume and filter are worked out at the end of each stretch (at most the interval its envelopes
 * and LFOs ask for) and ramp there from the last.  XP's synth (swmidi.sys, FUN_00019644) does the same in its own
 * blocks of 1024 frames at 22050 Hz (ms_xp_block), and doesn't end a stretch
 * where the voice was stopped, as this one does: with xp a stretch also ends on that grid, whatever the host mixes,
 * and a mix ending inside one takes the ramp only as far.  So a note stopped by the same note struck again fades to
 * the end of XP's block, 0 to 46 ms, instead of over about 3 ms. */
static void voice_mix(ms_voice *v, int16_t **bufs, uint32_t flags, int64_t start, int64_t end)
{
    msynth *s = v->synth;
    int64_t cur = v->start, chunk = start;
    int ok = 1, ret = 1, alive;
    if (cur < start) cur = start;
    if (end <= v->lastmix) return;
    if (cur <= v->lastmix) cur = v->lastmix;
    if (cur < end) {
        do {
            if (!ok) { alive = 0; goto out; }
            int64_t at = v->interval + cur;        /* where the stretch ends: its values are taken there */
            if (s->xp) {
                const int64_t blk = ms_xp_block(s);
                if (v->xpend > cur) at = v->xpend;
                else if (blk > 0 && (cur / blk + 1) * blk < at) at = (cur / blk + 1) * blk;
            }
            chunk = at < end ? at : end;
            if (!s->xp) at = chunk;
            v->xpend = chunk < at ? at : 0;
            v->interval = s->interval;
            if (!s->xp && v->lastmix < v->stop && v->stop < end) {
                int64_t d = v->stop - v->lastmix;
                if (d < v->interval) v->interval = d;
            }
            int32_t pitch = voice_pitch(v, at), base, L, R, rev, cho, b0, a1, a2;
            voice_vol(v, at, &base, &L, &R, &rev, &cho);
            int32_t cut = (curve_at(v->cc74, at) - 0x40) * 100;
            flt_coefs(&v->flt, at, cut, &b0, &a1, &a2);
            /* (released past -80 dB: this stretch is its last.  XP's mixes it to the end, a loop and all; this one plays
             * it only to the loop's end) */
            if (v->veg.on && v->veg.reltime < at && v->volmb < -8000 && chunk == at) { if (!s->xp) v->da.oneshot = 1; ok = 0; }
            int32_t lastvol[32], lastcut = v->lastcut;
            if (chunk < at) memcpy(lastvol, v->lastvol, sizeof(lastvol));
            /* (a gain as far as this mix goes: the whole way, or XP's part of its stretch) */
#define PART(from, to) (chunk < at ? (from) + (int32_t)((int64_t)((to) - (from)) * (chunk - cur) / (at - cur)) : (to))
            uint32_t maxd = 0, n = 0;
            int32_t newg[32] = { 0 }, oldg[32];
            int16_t *bp[32] = { 0 };
            int32_t pofs = 0;
            if (!(flags & 2)) {
                uint32_t d = (uint32_t)abs(L - v->lastvol[0]);
                if ((int32_t)d >= 0) maxd = d;
                int32_t gi = (v->busofs[0] + L) / 10;
                v->lastvol[0] = L;
                if (gi < -1000) gi = -1000; else if (gi >= 0) gi = 0;
                oldg[0] = v->lastgain[0];
                newg[0] = PART(oldg[0], DB2LIN(gi));
                n = 1;
                v->lastgain[0] = newg[0];
                if (!(flags & 1)) bp[0] = bufs[0] + (cur - start);
                else {
                    d = (uint32_t)abs(R - v->lastvol[1]);
                    if ((int32_t)maxd <= (int32_t)d) maxd = d;
                    v->lastvol[1] = R;
                    oldg[1] = v->lastgain[1];
                    newg[1] = PART(oldg[1], mb2gain(v->busofs[1] + R));
                    v->lastgain[1] = newg[1];
                    bp[0] = bufs[0] + (cur - start) * 2;
                }
            } else {
                int dyn = 0;
                for (uint32_t i = 0; i < v->buses[0] && i < 32; i++) {
                    uint32_t func, idx;
                    int32_t bpitch;
                    if (!find_bus(s, v->buses[1 + i], &func, &bpitch, &idx)) continue;
                    if (!dyn) pofs = bpitch;
                    if (func == 0xffffffff) continue;
                    int32_t vol;
                    if (func == 0) vol = L;
                    else if (func == 1) vol = R;
                    else if (func == 0x40) vol = rev;
                    else if (func == 0x41) vol = cho;
                    else { vol = base; if (func == 0x200) dyn = 1; }
                    uint32_t d = (uint32_t)abs(vol - v->lastvol[i]);
                    if ((int32_t)maxd <= (int32_t)d) maxd = d;
                    int32_t gi = (v->busofs[i] + vol) / 10;
                    v->lastvol[i] = vol;
                    if (gi < -1000) gi = -1000; else if (gi >= 0) gi = 0;
                    oldg[n] = v->lastgain[i];
                    newg[n] = PART(oldg[n], DB2LIN(gi));
                    v->lastgain[i] = newg[n];
                    bp[n] = bufs[idx] + (cur - start);
                    n++;
                }
                if (!n) { ok = 0; continue; }
            }
            int fon = v->flt.p.cutoff != 0x7fff;
            if (fon) {
                uint32_t d = (uint32_t)abs(cut - v->lastcut);
                if ((int32_t)maxd <= (int32_t)d) maxd = d;
                v->lastcut = cut;
            }
            pitch = PART(v->da.lastpitch, pofs + pitch);
            if (chunk < at) {   /* (XP's: the rest of the stretch next time; volume and filter steps as from its start) */
                memcpy(v->lastvol, lastvol, sizeof(lastvol));
                v->lastcut = lastcut;
                b0 = PART(v->da.b0, b0); a1 = PART(v->da.a1, a1); a2 = PART(v->da.a2, a2);
            }
#undef PART
            ret = da_mix(&v->da, bp, n, flags & 1, (uint32_t)(chunk - cur), maxd, newg, oldg, pitch, fon, b0, a1, a2);
            cur = chunk;
        } while (cur < end);
        alive = ok && ret;
    } else alive = 1;
out:
    v->active = alive;
    if (!alive) {
        voice_free_wave(v);
        v->stop = chunk;
    }
    v->lastmix = chunk;
}

/* ================================================================== channel groups (CControlLogic) */

/* 77482590: GM-style reset of the per channel state */
static void cl_reset(ms_cl *c)
{
    for (int i = 0; i < 16; i++) {
        c->rpndata[i] = 0;
        c->finetune[i] = 0;
        c->drum[i] = 0;
        memset(c->scale[i], 0, sizeof(c->scale[i]));
        c->rpn[i] = 0x3fff;
        c->coarse[i] = 0;
        c->chan[i] = ms_chanmap[i];
        c->prio[i] = 0x8000000fu - (uint32_t)i;   /* channel 9 0x8000000f, then 0x8000000e down (GetChannelPriority) */
        c->mono[i] = 0;
        c->bankmsb[i] = 0;
        c->banklsb[i] = 0;
    }
    c->master = 0;
    c->gsmode = 0;
    c->xgmode = 0;
    c->drum[0] = 1;
}

static void cl_init(ms_cl *c, msynth *s)    /* 77484400 */
{
    memset(c, 0, sizeof(*c));
    c->synth = s;
    for (int i = 0; i < 16; i++) {
        c->pb[i].cur = 0x2000; c->pb[i].range = 200;
        c->vol[i].cur = 100;
        c->expr[i].cur = 0x7f;
        c->rev[i].cur = 0x28;
        c->pan[i].cur = 0x40;
        c->cc74[i].cur = 0x40;
        c->buses[i][0] = 4; c->buses[i][1] = 0; c->buses[i][2] = 1; c->buses[i][3] = 0x40; c->buses[i][4] = 0x41;
    }
    c->clean = 1;
    cl_reset(c);
}

static void cl_free(ms_cl *c)
{
    ms_node *p = c->q.head;
    while (p) { ms_node *n = p->next; free(p); p = n; }
    while (c->vev) { ms_vev *e = c->vev; c->vev = e->next; wartic_unref(e->artic); free(e); }
    for (int i = 0; i < 16; i++) {
        curve_clear(&c->mw[i]); curve_clear(&c->pb[i]); curve_clear(&c->vol[i]); curve_clear(&c->expr[i]);
        curve_clear(&c->pan[i]); curve_clear(&c->rev[i]); curve_clear(&c->cho[i]); curve_clear(&c->cc74[i]);
        curve_clear(&c->press[i]);
    }
}

#define QEV(slot, code, val) (((uint32_t)(slot) << 16) | ((uint32_t)(code) << 8) | (uint32_t)(val))

/* 77483310: a short MIDI message at t */
static void cl_midi(ms_cl *c, int64_t t, uint8_t st, uint8_t d1, uint8_t d2)
{
    /* Windows' MIDI device takes a bank select only after a GS reset, XP's (swmidi's message handler) and Windows 11's
     * (tests/banktest.c on it) */
    if (c->synth->gsbank && !c->gsmode && (st & 0xf0) == 0xb0 && (d1 == 0 || d1 == 32)) return;
    /* XP's reads no channel pressure, no reverb or chorus send and no CC74 */
    if (c->synth->xp && ((st & 0xf0) == 0xd0 || ((st & 0xf0) == 0xb0 && (d1 == 91 || d1 == 93 || d1 == 74)))) return;
    for (int slot = 0; slot < 16; slot++) {
        if ((st & 0xf) != c->chan[slot]) continue;
        switch (st & 0xf0) {
        case 0x80: d2 = 0; /* fall through */
        case 0x90: queue_add(&c->q, t, QEV(slot, d1, d2)); break;
        case 0xb0:
            switch (d1) {
            case 0: queue_add(&c->q, t, QEV(slot, 0xf2, d2)); break;
            case 1: c->clean = 0; curve_add(&c->mw[slot], t, d2); break;
            case 7: c->clean = 0; curve_add(&c->vol[slot], t, d2); break;
            case 10: c->clean = 0; curve_add(&c->pan[slot], t, d2); break;
            case 11: c->clean = 0; curve_add(&c->expr[slot], t, d2); break;
            case 32: queue_add(&c->q, t, QEV(slot, 0xf3, d2)); break;
            case 121:
                c->clean = 0;
                if (d2) { curve_add(&c->vol[slot], t, 100); curve_add(&c->pan[slot], t, 0x40); }
                curve_add(&c->expr[slot], t, 0x7f);
                curve_add(&c->pb[slot], t, 0x2000);
                curve_add(&c->mw[slot], t, 0);
                curve_add(&c->press[slot], t, 0);
                curve_add(&c->rev[slot], t, 0x28);
                curve_add(&c->cho[slot], t, 0);
                curve_add(&c->cc74[slot], t, 0x40);
                queue_add(&c->q, t, QEV(slot, 0xfe, 0));
                break;
            case 64: queue_add(&c->q, t, QEV(slot, 0xfe, d2)); break;
            case 120: queue_add(&c->q, t, QEV(slot, 0xfd, 0)); break;
            case 123: queue_add(&c->q, t, QEV(slot, 0xff, 0)); break;
            case 6: queue_add(&c->q, t, QEV(slot, 0xfa, d2)); break;
            case 38: queue_add(&c->q, t, QEV(slot, 0xf9, d2)); break;
            case 98: case 99: queue_add(&c->q, t, QEV(slot, 0xf8, d2)); break;
            case 100: queue_add(&c->q, t, QEV(slot, 0xf7, d2)); break;
            case 101: queue_add(&c->q, t, QEV(slot, 0xf6, d2)); break;
            case 126: queue_add(&c->q, t, QEV(slot, 0xf5, d2)); queue_add(&c->q, t, QEV(slot, 0xfd, 0)); break;
            case 127: queue_add(&c->q, t, QEV(slot, 0xf4, d2)); queue_add(&c->q, t, QEV(slot, 0xfd, 0)); break;
            case 91: c->clean = 0; curve_add(&c->rev[slot], t, d2); break;
            case 93: c->clean = 0; curve_add(&c->cho[slot], t, d2); break;
            case 74: c->clean = 0; curve_add(&c->cc74[slot], t, d2); break;
            }
            break;
        case 0xc0: queue_add(&c->q, t, QEV(slot, 0xf1, d1)); break;
        case 0xd0: c->clean = 0; curve_add(&c->press[slot], t, d1); break;
        case 0xe0: c->clean = 0; curve_add(&c->pb[slot], t, (d2 << 7) | d1); break;
        }
    }
}

/* 77483110: drop controller changes and pending notes from t on */
static void cl_flush(ms_cl *c, int64_t t)
{
    if (c->clean) return;
    c->clean = 1;
    for (int i = 0; i < 16; i++) {
        ms_curve *cv[9] = { &c->mw[i], &c->pb[i], &c->vol[i], &c->expr[i], &c->pan[i], &c->press[i], &c->rev[i],
                            &c->cho[i], &c->cc74[i] };
        for (int k = 0; k < 9; k++) if (!curve_cut(cv[k], t)) c->clean = 0;
    }
    queue_flatten(&c->q, t);
}

/* 77483880: system exclusive messages (GM/GS/XG resets, GS scale tuning/drum parts, master volume) */
static void cl_sysex(ms_cl *c, int64_t t, const uint8_t *m, uint32_t len)
{
    int reset = 0;
    if (len < 6) return;
    switch (m[1]) {
    case 0x41:      /* Roland */
        if (len < 0xb || m[3] != 0x42 || m[4] != 0x12) return;
        {
            uint32_t part = m[6] & 0xf;
            uint32_t addr = ((uint32_t)m[5] << 16) | ((uint32_t)(m[6] & 0xf0) << 8) | m[7];
            if (addr == 0x401040) {     /* scale tuning */
                if (c->gsmode) {
                    for (int k = 0; k < 12 && (uint32_t)(8 + k + 1) < len && !(m[8 + k + 1] & 0x80); k++) {   /* (a short message ends early) */
                        c->scale[part][k] = m[8 + k] - 0x40;
                        if (k == 11) break;
                    }
                }
                return;
            }
            if (addr == 0x401015) {     /* use for rhythm part */
                if (c->gsmode) c->drum[part] = m[8];
                return;
            }
            if (addr == 0x40007f) {     /* GS reset */
                cl_reset(c);
                c->xgmode = 0;
                c->gsmode = 1;
                reset = 1;
                break;
            }
            if (addr == 0x401002 && c->gsmode && m[8]) queue_add(&c->q, t, QEV(part, 0xfb, m[8] - 1));
        }
        return;
    case 0x43:      /* Yamaha XG system on (not XP's: swmidi reads Roland's, 0x7e and 0x7f) */
        if (c->synth->xp) return;
        if (len < 8 || m[3] != 'L' || m[4] || m[5] || m[6] != 0x7e || m[7]) return;    /* (the bytes it reads) */
        c->xgmode = 1;
        c->gsmode = 0;
        cl_reset(c);
        c->xgmode = 1;
        c->drum[0] = 0;
        c->bankmsb[0] = 0x7f;
        reset = 1;
        break;
    case 0x7e:      /* GM system on */
        if (m[3] != 9) return;
        cl_reset(c);
        reset = 1;
        break;
    case 0x7f:      /* master volume */
        if (len >= 7 && m[3] == 4 && m[4] == 1) queue_add(&c->q, t, QEV(0, 0xfc, m[6]));   /* (the byte it reads) */
        return;
    default:
        return;
    }
    cl_flush(c, 0);
    for (int i = 0; i < 16; i++) {
        queue_add(&c->q, t, QEV(i, 0xfd, 0));
        queue_add(&c->q, t, QEV(i, 0xfe, 0));
        curve_add(&c->vol[i], t, 100);
        curve_add(&c->pan[i], t, 0x40);
        curve_add(&c->expr[i], t, 0x7f);
        curve_add(&c->pb[i], t, 0x2000);
        curve_add(&c->mw[i], t, 0);
        curve_add(&c->press[i], t, 0);
        curve_add(&c->rev[i], t, 0x28);
        curve_add(&c->cho[i], t, 0);
        curve_add(&c->cc74[i], t, 0x40);
    }
    if (reset) {
        for (int i = 0; i < 16; i++) {
            queue_add(&c->q, t - 1, QEV(i, 0xf2, (i == 0 && c->xgmode) ? 0x7f : 0));
            queue_add(&c->q, t - 1, QEV(i, 0xf3, 0));
            queue_add(&c->q, t, QEV(i, 0xf1, 0));
        }
    }
}

/* everything as cl_init has it, from t on: what GM on resets is all but the bend's range */
static void cl_fresh(ms_cl *c, int64_t t)
{
    static const uint8_t gm[] = { 0xf0, 0x7e, 0x7f, 9, 1, 0xf7 };
    int64_t was;
    uint32_t ev;
    while (queue_pop(&c->q, INT64_MAX, &was, &ev)) ;    /* (what was still to come would undo some of it) */
    cl_sysex(c, t, gm, sizeof(gm));
    for (int i = 0; i < 16; i++) queue_add(&c->q, t, QEV(i | 0x100, 0xf0, 0));
}

static ms_voice *synth_steal(msynth *s, uint32_t prio);
static void synth_insert(msynth *s, ms_voice *v);

/* 774828b0: process the queued events due by 'end' */
static void cl_process(ms_cl *c, int64_t start, int64_t end)
{
    msynth *s = c->synth;
    int64_t t;
    uint32_t ev;
    while (queue_pop(&c->q, end, &t, &ev)) {
        if (t < start) t = start;
        uint32_t slot = (ev >> 16) & 0xff, code = (ev >> 8) & 0xff, val = ev & 0xff;
        if (code < 0x80) {
            uint32_t note = code, vel = val;
            if (vel == 0) {
                uint32_t seq = 0;
                /* (XP's releases the newest note-on's: swmidi keeps its voices newest first, and stops at the first) */
                if (s->xp)
                    for (ms_voice *v = s->active; v; v = v->next)
                        if (v->keyon && !v->sustained && v->note == note && v->slot == slot && v->cl == c &&
                            (!seq || (int32_t)(v->seq - seq) > 0))
                            seq = v->seq;
                for (ms_voice *v = s->active; v; v = v->next) {
                    if (v->keyon && !v->sustained && v->note == note && v->slot == slot && v->cl == c &&
                        (seq == 0 || seq == v->seq)) {
                        seq = v->seq;
                        if (!c->sustain[slot]) voice_noteoff(v, t);
                        else v->sustained = 1;
                    }
                }
                continue;
            }
            if (s->mute) continue;
            uint32_t patch = c->patch[slot];
            if (c->drum[slot]) patch |= 0x80000000u;
            if (c->mono[slot])
                for (ms_voice *v = s->active; v; v = v->next)
                    if (v->keyon && v->slot == slot && v->cl == c) voice_noteoff(v, t);
            ms_instr *in = find_instr(s, patch, note, vel);
            if (!in) {
                if ((int32_t)patch < 0) { patch = 0x80000000u; in = find_instr(s, patch, note, vel); }
                else if (s->xp) { patch &= 0x7f; in = find_instr(s, patch, note, vel); }   /* (XP's: bank 0's) */
                else if (c->xgmode) {
                    if ((patch & 0x7f0000) == 0x7f0000) {
                        patch &= 0x7f007f;
                        in = find_instr(s, patch, note, vel);
                        if (!in) { patch = 0x7f0000; in = find_instr(s, patch, note, vel); }
                    } else {
                        patch &= 0x7f;
                        in = find_instr(s, patch, note, vel);
                    }
                }
            }
            if (!in) continue;
            s->seq++;
            int lost = 1;   /* a note no voice started for (77483089) */
            if (s->xp) {    /* XP's plays one region a note, and stops the note's voices from any region, once */
                ms_region *r = next_region(in, NULL, note, vel);
                if (r && !r->nonexcl)
                    for (ms_voice *v = s->active; v; v = v->next)
                        if (v->slot == slot && v->note == note && v->cl == c) voice_stop(v, t);
            }
            for (ms_region *r = next_region(in, NULL, note, vel); r; r = next_region(in, r, note, vel)) {
                if (!r->nonexcl && !s->xp)
                    for (ms_voice *v = s->active; v; v = v->next)
                        if (v->slot == slot && v->note == note && v->cl == c && v->region == r) voice_stop(v, t);
                if (r->group)
                    for (ms_voice *v = s->active; v; v = v->next)
                        if (v->group == r->group && v->slot == slot && v->patch == patch && v->cl == c) voice_stop(v, t);
                ms_voice *v = s->freelist;
                if (v) { s->freelist = v->next; v->next = NULL; }
                else if ((v = s->extra)) { s->extra = v->next; v->next = NULL; }
                else if ((v = synth_steal(s, c->prio[slot]))) v->voiceid = -1;
                if (!v) continue;
                int32_t tune = c->scale[slot][note % 12] + c->finetune[slot];
                if (!c->drum[slot] && (!c->xgmode || (patch & 0x7f0000) != 0x7f0000)) tune += c->coarse[slot];
                v->note = (uint16_t)note;
                v->slot = (uint16_t)slot;
                v->voiceid = -1;    /* a note is no wave voice: a StopVoice must never find it (dmsynth leaves it stale) */
                v->patch = patch;
                v->prio = c->prio[slot];
                v->seq = s->seq;
                v->cl = c;
                v->region = r;
                ms_chan ch = { &c->mw[slot], &c->pb[slot], &c->expr[slot], &c->vol[slot], &c->pan[slot],
                               &c->press[slot], &c->rev[slot], &c->cho[slot], &c->cc74[slot], c->buses[slot] };
                if (!voice_noteon(v, s, r, t, &ch, (uint16_t)note, (uint16_t)vel, c->master, tune)) {
                    v->next = s->freelist; s->freelist = v;
                } else {
                    v->active = 1;
                    synth_insert(s, v);
                    lost = 0;
                }
            }
            s->acc.lost += (uint32_t)lost;
            continue;
        }
        switch (code) {
        case 0xf0: if (ev >> 24) c->pb[slot].range = 200; break;     /* (reAL's own, cl_fresh's; a note 0xf0 comes here too) */
        case 0xf1: c->patch[slot] = ((uint32_t)c->bankmsb[slot] << 16) | ((uint32_t)c->banklsb[slot] << 8) | val; break;
        case 0xf2: c->bankmsb[slot] = (uint8_t)val; break;
        case 0xf3: c->banklsb[slot] = (uint8_t)val; break;
        case 0xf4: c->mono[slot] = 0; break;
        case 0xf5: c->mono[slot] = 1; break;
        case 0xf6: c->rpn[slot] = (uint16_t)(val * 0x80 + (c->rpn[slot] & 0x7f)); break;
        case 0xf7: c->rpn[slot] = (uint16_t)((c->rpn[slot] & 0x3f80) + val); break;
        case 0xf8: c->rpn[slot] = 0x3fff; break;
        case 0xf9:
            c->rpndata[slot] = (uint16_t)((c->rpndata[slot] & 0xff80) | val);
            if (c->rpn[slot] == 1) c->finetune[slot] = (((int32_t)c->rpndata[slot] - 0x2000) * 100) / 8192;
            break;
        case 0xfa:
            c->rpndata[slot] = (uint16_t)((val << 7) | (c->rpndata[slot] & 0xc07f));
            if (c->rpn[slot] == 0) c->pb[slot].range = (int32_t)val * 100;
            else if (c->rpn[slot] == 1) c->finetune[slot] = (((int32_t)c->rpndata[slot] - 0x2000) * 100) / 8192;
            else if (c->rpn[slot] == 2) c->coarse[slot] = ((int32_t)val - 0x40) * 100;
            break;
        case 0xfb: c->chan[slot] = (uint8_t)val; break;
        case 0xfc: c->master = ms_cc2mb[val & 0x7f]; break;
        case 0xfd:
            for (ms_voice *v = s->active; v; v = v->next)
                if (v->slot == slot && v->cl == c) {
                    if (!s->xp) voice_stop(v, t);
                    else if (v->keyon) voice_noteoff(v, t);     /* (XP's: a release, sustained or not) */
                }
            break;
        case 0xfe:
            c->sustain[slot] = val;
            if (!val)
                for (ms_voice *v = s->active; v; v = v->next)
                    if (v->sustained && v->slot == slot && v->cl == c) voice_noteoff(v, t);
            break;
        case 0xff:
            for (ms_voice *v = s->active; v; v = v->next)
                if (v->keyon && !v->sustained && v->slot == slot && v->cl == c) {
                    if (!c->sustain[slot]) voice_noteoff(v, t);
                    else v->sustained = 1;
                }
            break;
        }
    }
}

/* 774826a0: retire controller history before 'end' */
static void cl_retire(ms_cl *c, int64_t end)
{
    if (c->clean) return;
    c->clean = 1;
    for (int i = 0; i < 16; i++) {
        ms_curve *cv[9] = { &c->mw[i], &c->pb[i], &c->vol[i], &c->expr[i], &c->pan[i], &c->press[i], &c->rev[i],
                            &c->cho[i], &c->cc74[i] };
        for (int k = 0; k < 9; k++) if (!curve_retire(cv[k], end)) c->clean = 0;
    }
}

/* ================================================================== synth (CSynth) */

static int find_bus(msynth *s, uint32_t id, uint32_t *func, int32_t *pitch, uint32_t *index)   /* 774848c0 */
{
    for (uint32_t i = 0; i < s->bus.n; i++)
        if (s->bus.ids[i] == id) {
            *func = s->bus.funcs[i];
            if (pitch) *pitch = s->bus.pitch[i];
            if (index) *index = i;
            return 1;
        }
    return 0;
}

static ms_voice *voice_new(void)    /* 7748afa0 */
{
    ms_voice *v = calloc(1, sizeof(*v));
    if (!v) return NULL;
    v->lfo.p.freq = 0xedc;
    v->vib.p.freq = 0xedc;
    v->peg.on = 0; v->veg.on = 0;
    v->peg.p.sustain = 1000; v->veg.p.sustain = 1000;
    fltp_init(&v->flt.p, 0x5622);
    v->stop = I64MAX;
    v->voiceid = -1;
    v->buses[0] = 4; v->buses[1] = 0; v->buses[2] = 1; v->buses[3] = 0x40; v->buses[4] = 0x41;
    return v;
}

static void voice_push(ms_voice **list, ms_voice *v) { v->next = *list; *list = v; }

static void synth_remove(msynth *s, ms_voice *v)     /* 77482490 on the active list */
{
    for (ms_voice **p = &s->active; *p; p = &(*p)->next)
        if (*p == v) { *p = v->next; v->next = NULL; return; }
}

static void synth_insert(msynth *s, ms_voice *v)     /* 77484a60: by priority */
{
    ms_voice **p = &s->active;
    if (!*p) { v->next = NULL; *p = v; return; }
    if (v->prio < (*p)->prio) { v->next = *p; *p = v; return; }
    ms_voice *a = *p;
    while (a->next && !(v->prio < a->next->prio)) a = a->next;
    v->next = a->next;
    a->next = v;
}

static ms_voice *synth_steal(msynth *s, uint32_t prio)  /* 774849b0 */
{
    ms_voice *best = NULL;
    for (ms_voice *v = s->active; v; v = v->next) {
        if (prio < v->prio) continue;
        if (!best) best = v;
        else if (!v->keyon) { if (best->keyon == 1 || v->volmb < best->volmb) best = v; }
        else if (v->start < best->start) best = v;
    }
    if (best) {
        voice_free_wave(best);
        best->active = 0;
        synth_remove(s, best);
    }
    return best;
}

static ms_voice *synth_candidate(msynth *s)          /* 77484920 */
{
    ms_voice *best = s->active;
    if (!best) return NULL;
    for (ms_voice *v = best->next; v; v = v->next) {
        if (v->stealing) continue;
        if (!best->stealing) {
            if (v->prio <= best->prio) {
                if (!v->keyon) { if (best->keyon || v->volmb < best->volmb) best = v; }
                else if (best->keyon && v->start < best->start) best = v;
            }
        } else best = v;
    }
    return best->stealing ? NULL : best;
}

static void synth_prealloc(msynth *s, int64_t end)   /* 77484ad0 */
{
    int n = 0;
    for (ms_voice *v = s->extra; v; v = v->next) n++;
    int k = s->extravoices - n;
    if (k <= 0) return;
    while (s->freelist) {
        ms_voice *v = s->freelist;
        s->freelist = v->next;
        voice_push(&s->extra, v);
        if (--k < 1) return;
    }
    for (ms_voice *v = s->active; v; v = v->next) if (v->stealing) k--;
    ms_voice *v;
    while (k > 0 && (v = synth_candidate(s))) { voice_stop(v, end); s->acc.lost++; k--; }   /* a lost note (77484b48) */
}

msynth *msynth_new(uint32_t rate, int voices, int groups, int stereo)
{
    msynth *s = calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->mmx = 1;
    s->dynpan = 1;
    s->dynvol = 1;
    s->gain = 600;
    s->gain_l = 600;
    s->gain_r = 600;
    s->imrate = rate;
    s->rate = rate;
    s->interval = (rate + 0x13) / 0x14;
    s->stereo = stereo ? 1 : 0;
    if (voices < 1) voices = 1;
    if (voices > 1000) voices = 1000;
    int extra = voices / 4;
    if (extra < 4) extra = 4;
    /* the constructor makes 32 + 8 voices, Open grows the lists to the requested size (pushing at the head) */
    int nomem = 0;
#define PUSH(list) do { ms_voice *v_ = voice_new(); if (v_) voice_push(&s->list, v_); else nomem = 1; } while (0)
    for (int i = 0; i < 32; i++) PUSH(freelist);
    for (int i = 0; i < 8; i++) PUSH(extra);
    for (int i = 32; i < voices; i++) PUSH(freelist);
    for (int i = 8; i < extra; i++) PUSH(extra);
#undef PUSH
    if (nomem) { msynth_free(s); return NULL; }     /* (out of memory: no synth, rather than a NULL voice in a list) */
    for (int i = voices; i < 32; i++) { ms_voice *v = s->freelist; s->freelist = v->next; free(v); }
    for (int i = extra; i < 8; i++) { ms_voice *v = s->extra; s->extra = v->next; free(v); }
    s->maxvoices = (int16_t)voices;
    s->extravoices = (int16_t)extra;
    if (groups < 1) groups = 1;
    s->ncl = (uint32_t)groups;
    s->cl = calloc((size_t)groups, sizeof(ms_cl *));
    if (!s->cl) { s->ncl = 0; msynth_free(s); return NULL; }
    for (int i = 0; i < groups; i++) {
        s->cl[i] = malloc(sizeof(ms_cl));
        if (!s->cl[i]) { s->ncl = (uint32_t)i; msynth_free(s); return NULL; }
        cl_init(s->cl[i], s);
    }
    return s;
}

/* 77485330/77484350: IDirectMusicSynth8::AssignChannelToBuses */
int msynth_assign_buses(msynth *s, uint32_t group, uint32_t channel, const uint32_t *buses, uint32_t n)
{
    if (group - 1 >= s->ncl || channel >= 16) return -1;
    ms_cl *c = s->cl[group - 1];
    for (int slot = 0; slot < 16; slot++)
        if (c->chan[slot] == channel && buses && n) {
            uint32_t k = n > 32 ? 32 : n;
            memcpy(&c->buses[slot][1], buses, k * sizeof(uint32_t));
            c->buses[slot][0] = k;
        }
    return 0;
}

void msynth_seek(msynth *s, int64_t pos) { s->readpos = pos; }

static void synth_mix(msynth *s, int16_t **bufs, uint32_t nbuf, uint32_t flags, uint32_t frames, int64_t pos);

/* IDirectSoundSource::Read (90470): one mono 16-bit buffer per bus */
void msynth_read(msynth *s, int16_t **bufs, const uint32_t *busids, const uint32_t *funcs, const int32_t *pitch,
                 uint32_t nbuf, uint32_t frames)
{
    s->bus.ids = busids; s->bus.funcs = funcs; s->bus.pitch = pitch; s->bus.n = nbuf;
    synth_mix(s, bufs, nbuf, 2, frames, s->readpos);
    s->readpos += frames;
    s->bus.n = 0;
}

void msynth_set_mmx(msynth *s, int on) { s->mmx = on; }
void msynth_set_gsbank(msynth *s, int on) { s->gsbank = on != 0; }
void msynth_set_xp(msynth *s, int on)
{
    s->xp = on != 0;
    /* swmidi's 6 spare voices (FUN_00012984), not a quarter of its 48: before it plays, the spare list is all there */
    while (s->xp && s->extravoices > MS_XP_SPARE && s->extra) {
        ms_voice *v = s->extra;
        s->extra = v->next;
        free(v);
        s->extravoices--;
    }
}
void msynth_set_fixes(msynth *s, uint32_t fixes) { s->fixes = fixes; }

void msynth_set_gain(msynth *s, int32_t mb)    /* GUID_DMUS_PROP_Volume: 774846d0 */
{
    s->gain = s->gain_l = s->gain_r = mb;
}

void msynth_set_lr_gain(msynth *s, int32_t mb_l, int32_t mb_r)
{
    s->gain_l = mb_l;
    s->gain_r = mb_r;
    /* the mono sends at full volume: the host sets the sides' on what the reverb makes of them */
    s->gain = s->stereo ? 0 : mb_l > mb_r ? mb_l : mb_r;
}

static void free_list(ms_voice *v) { while (v) { ms_voice *n = v->next; free(v); v = n; } }

void msynth_free(msynth *s)
{
    if (!s) return;
    for (ms_voice *v = s->active; v; v = v->next) voice_free_wave(v);    /* (a dead wave goes with its last user) */
    free_list(s->freelist); free_list(s->extra); free_list(s->active);
    for (uint32_t i = 0; i < s->ncl; i++) { cl_free(s->cl[i]); free(s->cl[i]); }
    free(s->cl);
    /* the waves last: instruments and wave articulations of any bucket still let go of theirs */
    for (int b = 0; b < NBUCKET; b++)
        while (s->instr[b]) { ms_instr *in = s->instr[b]; s->instr[b] = in->next; instr_free(in); }
    for (int b = 0; b < NBUCKET; b++)
        while (s->wartic[b]) { ms_wartic *a = s->wartic[b]; s->wartic[b] = a->next; wartic_free(a); }
    for (int b = 0; b < NBUCKET; b++)
        while (s->waves[b]) { ms_wave *w = s->waves[b]; s->waves[b] = w->next; free(w->block); free(w); }
    free(s);
}

/* 77484f80 / 77483d40: SetChannelPriority, for every slot mapped to the channel; takes effect at once */
int msynth_set_priority(msynth *s, uint32_t group, uint32_t channel, uint32_t prio)
{
    if (group - 1u >= s->ncl || channel >= 16) return -1;
    ms_cl *c = s->cl[group - 1];
    for (int i = 0; i < 16; i++) if (c->chan[i] == channel) c->prio[i] = prio;
    return 0;
}

int msynth_get_priority(msynth *s, uint32_t group, uint32_t channel, uint32_t *prio)
{
    if (group - 1u >= s->ncl || channel >= 16) return -1;
    ms_cl *c = s->cl[group - 1];
    for (int i = 0; i < 16; i++) if (c->chan[i] == channel) { *prio = c->prio[i]; return 0; }
    return -1;
}

void msynth_midi(msynth *s, int64_t t, const uint8_t *msg, uint32_t len, uint32_t group)
{
    if (group > s->ncl) return;
    for (uint32_t i = group ? group - 1 : 0; i < (group ? group : s->ncl); i++) {
        if (len < 5 && msg[0] != 0xf0) cl_midi(s->cl[i], t, msg[0], len > 1 ? msg[1] : 0, len > 2 ? msg[2] : 0);
        else cl_sysex(s->cl[i], t, msg, len);
    }
}

void msynth_fresh(msynth *s, int64_t t) { for (uint32_t i = 0; i < s->ncl; i++) cl_fresh(s->cl[i], t); }

/* 77484b60 / 77484c00: the mix runs at half scale; the output is doubled with saturation afterwards */
static void halve(msynth *s, int16_t *b, uint32_t n)
{
    uint32_t i = 0;
    if (s->mmx && n > 15) for (; i < (n & ~15u); i++) b[i] >>= 1;
    for (; i < n; i++) b[i] = (int16_t)(b[i] << 1);     /* sic: the non-MMX tail shifts the other way */
}

static void twice(msynth *s, int16_t *b, uint32_t n)
{
    const int m = s->xp ? 1 : 2;            /* (XP's mix isn't halved first, nor doubled: its peak is still kept) */
    uint32_t i = 0;
    int32_t peak = (int32_t)s->acc.peak;     /* the output's peak (+4c) */
    if (s->mmx && n > 3) {
        int32_t hi = peak, lo = -peak;
        if (m == 2) for (; i < (n & ~3u); i++) b[i] = packss(b[i] * 2);
        else i = n & ~3u;                   /* (left as it is) */
        /* sic: the minimum is taken over the last three samples of each four (the second twice) */
        for (uint32_t j = 0; j < (n & ~3u); j += 4) {
            if (b[j] > hi) hi = b[j];
            if (b[j + 1] < lo) lo = b[j + 1];
            for (int k = 1; k < 4; k++) {
                if (b[j + k] > hi) hi = b[j + k];
                if (b[j + k] < lo) lo = b[j + k];
            }
        }
        if (peak < (int16_t)hi) peak = (int16_t)hi;
        if (peak < -(int32_t)(int16_t)lo) peak = -(int32_t)(int16_t)lo;
    }
    for (; i < n; i++) {
        int v = b[i] * m;
        v = v < -0x7fff ? -0x7fff : v > 0x7fff ? 0x7fff : v;
        b[i] = (int16_t)v;
        if (v > peak) peak = v;
        else if (v < 0 && -v > peak) peak = -v;
    }
    s->acc.peak = (uint32_t)peak;
}

/* ================================================================== DirectX 8 voices (PlayVoice / StopVoice) */

/* 7748a390: the sample player for a wave voice: the articulation's first buffer, the start position (wrapped into the
 * loop when it starts past the loop's beginning; restarted from 0 past the end of a wave that does not loop) */
static void da_start_wave(v_da *d, msynth *s, ms_wartic *a, int32_t pitch, uint64_t start, uint64_t ls, uint64_t le)
{
    d->synth = s;
    a->refs++;
    if (d->artic) wartic_unref(d->artic);
    d->artic = a;
    d->node = a->bufs;
    ms_wave *w = d->node->w;
    w->refs += 2;
    memset(&d->src, 0, sizeof(d->src));
    d->src.wave = w;
    d->src.len = w->len; d->src.rate = w->rate; d->src.fmt = w->fmt; d->src.waveid = w->id;
    d->src.loopstart = 0; d->src.loopend = w->len;
    d->data = w->data;
    d->oneshot = 1;
    d->base = da_base(s, w->rate, cents2ratio(pitch));
    d->inc = d->base;
    d->lastpitch = 0;
    d->y1 = d->y2 = 0;
    d->pos64 = (int64_t)(start << 12);
    d->lstart64 = 0;
    d->lend64 = (int64_t)w->len << 12;
    d->end64 = (int64_t)w->len << 12;
    d->big = w->len > 0x7ffff;
    if (!a->streaming) {
        /* (a loop the segment file puts past the wave, or backwards, read past its data: no loop) */
        if (le > w->len || ls >= le) ls = le = 0;
        if (ls || le) {
            d->lstart64 = (int64_t)(ls << 12);
            d->lend64 = (int64_t)(le << 12);
            d->oneshot = 0;
        }
        uint64_t ll = le - ls;
        if (ll > 0x7ffff) d->oneshot = 1;
        if (ls < start) {
            if (!d->oneshot) {
                if (ll) d->pos64 = (int64_t)((((start - ls) % ll) + ls) << 12);
            } else if ((start >> 32) || w->len < (uint32_t)start)
                d->pos64 = (s->fixes & MS_FIX_WAVE_PASTEND) ? (int64_t)w->len << 12 : 0;   /* past the end: nothing */
        }
    }
    d->pos = (int32_t)d->pos64;
    d->lstart = (int32_t)d->lstart64;
    d->lend = (int32_t)d->lend64;
    d->end = d->big ? 0x7fffffff : (int32_t)d->end64;
}

/* 7748c430: start a wave voice on a channel: the default envelope, no LFOs or pitch envelope, no filter; a mono wave
 * goes to the left/right buses, each channel of a multichannel wave to the bus of its own speaker */
static int voice_start_wave(ms_voice *v, msynth *s, ms_wartic *a, uint32_t voiceid, int64_t t, const ms_chan *c,
                            int32_t vol, int32_t pitch, uint64_t start, uint64_t ls, uint64_t le)
{
    v->synth = s;
    v->multichan = a->bus < 0x12 && (a->options & 2);
    uint32_t func;
    if (c->buses[0] == 1 && find_bus(s, c->buses[1], &func, NULL, NULL) && func == 0) v->multichan = 1;
    for (uint32_t i = 0; i < c->buses[0] && i < 32; i++) {
        v->busofs[i] = -0x2580;
        if (!find_bus(s, c->buses[1 + i], &func, NULL, NULL)) continue;
        if (func < 0x12) {
            if (!(a->options & 2) ? (func == 0 || func == 1) : func == a->bus) v->busofs[i] = vol;
        } else if (func == 0x40 || func == 0x41 || func != 0xffffffff) v->busofs[i] = vol;
        v->lastvol[i] = -0x2580;
        v->lastgain[i] = DB2LIN(-1000);
    }
    ms_eg def;
    memset(&def, 0, sizeof(def));
    def.sustain = 1000;
    v->interval = eg_start(&v->veg, &def, t, 0, 0, s->rate / 250);
    if (s->interval < v->interval) v->interval = s->interval;
    v->pb = c->pb; v->expr = c->expr; v->vol = c->vol; v->pan = c->pan; v->rev = c->rev; v->cho = c->cho; v->cc74 = c->cc74;
    memcpy(v->buses, c->buses, sizeof(v->buses));
    v->start = t;
    v->lastmix = t - 1;
    v->xpend = 0;
    v->stealing = 0;
    v->stopat = 0;
    v->group = 0;
    v->panofs = 0;
    v->volmb = 0;
    v->sustained = 0;
    v->lfo.on = 0;
    v->vib.on = 0;
    v->peg.on = 0;
    v->voiceid = (int32_t)voiceid;
    v->keyon = 1;
    v->stop = I64MAX;
    v->flt.p.cutoff = 0x7fff;
    da_start_wave(&v->da, s, a, pitch, start, ls, le);
    return 1;
}

/* 77484000 (via 77485060): queue a PlayVoice for every slot of the channel */
int msynth_play_voice(msynth *s, int64_t t, uint32_t voiceid, uint32_t group, uint32_t chan, uint32_t dlid,
                      int32_t pitch, int32_t vol, uint64_t start, uint64_t ls, uint64_t le)
{
    if (group - 1 >= s->ncl || chan > 15) return -1;
    if (t == 0) t = s->lastrender;
    ms_wartic *a;
    for (a = s->wartic[dlid % NBUCKET]; a && a->id != dlid; a = a->next) {}
    if (!a || !a->bufs) return 0;       /* (an articulation downloaded with no buffers: nothing to play, not a crash) */
    ms_cl *c = s->cl[group - 1];
    for (uint32_t slot = 0; slot < 16; slot++) {
        if (c->chan[slot] != chan) continue;
        ms_vev *e = calloc(1, sizeof(*e));
        if (!e) return -1;
        e->t = t; e->slot = slot; e->voiceid = voiceid; e->vol = vol; e->pitch = pitch;
        e->start = start; e->lstart = ls; e->lend = le;
        e->artic = a; a->refs++;
        ms_vev **p = &c->vev;       /* after the events at the same time */
        while (*p && (*p)->t <= t) p = &(*p)->next;
        e->next = *p; *p = e;
    }
    return 0;
}

/* 77485150: StopVoice: the playing voice releases at t, or its start still waiting goes */
int msynth_stop_voice(msynth *s, int64_t t, uint32_t voiceid)
{
    if (voiceid == 0xffffffffu) return 0;   /* (the id of every note voice: no wave voice has it) */
    if (t == 0) t = s->lastrender;
    int found = 0;
    for (ms_voice *v = s->active; v; v = v->next)
        if (v->voiceid == (int32_t)voiceid) { v->stopat = t; found = 1; }
    if (found) return 0;
    for (uint32_t i = 0; i < s->ncl; i++)       /* 77483e50 */
        for (ms_vev **p = &s->cl[i]->vev; *p;) {
            ms_vev *e = *p;
            if (e->voiceid == voiceid && t <= e->t) { *p = e->next; wartic_unref(e->artic); free(e); }
            else p = &e->next;
        }
    return 0;
}

/* 77484110: start the voices due by end */
static void cl_voices(ms_cl *c, int64_t end)
{
    msynth *s = c->synth;
    ms_vev *e;
    while ((e = c->vev) && e->t <= end) {
        c->vev = e->next;
        uint32_t slot = e->slot;
        ms_voice *v = s->freelist;
        if (s->mute) v = NULL;
        else if (v) { s->freelist = v->next; v->next = NULL; }
        else if ((v = s->extra)) { s->extra = v->next; v->next = NULL; }
        else v = synth_steal(s, c->prio[slot]);
        if (v) {
            v->slot = (uint16_t)slot;
            v->note = 0xffff;
            v->patch = 0xffffffffu;
            v->prio = c->prio[slot];
            v->cl = c;
            v->region = NULL;
            ms_chan ch = { &c->mw[slot], &c->pb[slot], &c->expr[slot], &c->vol[slot], &c->pan[slot],
                           &c->press[slot], &c->rev[slot], &c->cho[slot], &c->cc74[slot], c->buses[slot] };
            int32_t pitch = c->coarse[slot] + c->finetune[slot] + e->pitch;
            if (!voice_start_wave(v, s, e->artic, e->voiceid, e->t, &ch, e->vol, pitch, e->start, e->lstart, e->lend)) {
                v->next = s->freelist; s->freelist = v;
            } else {
                v->active = 1;
                synth_insert(s, v);
            }
        }
        wartic_unref(e->artic);
        free(e);
    }
}

/* 77485a00 */
/* the samples a voice played in this statistics period: from its start (or the period's) to t */
static void stat_voice(msynth *s, ms_voice *v, int64_t t)
{
    s->acc.vsamples += (uint32_t)(t - (v->start < s->statstart ? s->statstart : v->start));
}

void msynth_silence(msynth *s)
{
    ms_voice *v;
    while ((v = s->active)) {
        s->active = v->next;
        voice_free_wave(v);
        voice_push(&s->freelist, v);
    }
    memset(&s->acc, 0, sizeof(s->acc));
    memset(&s->last, 0, sizeof(s->last));
    s->statstart = s->lastrender;
}
void msynth_mute(msynth *s, int on) { s->mute = on; }

static void nodes_delay(ms_node *p, int64_t d) { for (; p; p = p->next) p->t += d; }
void msynth_delay(msynth *s, int64_t d)
{
    for (uint32_t g = 0; g < s->ncl; g++) {
        ms_cl *c = s->cl[g];
        nodes_delay(c->q.head, d);
        for (ms_vev *e = c->vev; e; e = e->next) e->t += d;
        for (int i = 0; i < 16; i++) {
            ms_curve *cv[9] = { &c->mw[i], &c->pb[i], &c->vol[i], &c->expr[i], &c->pan[i], &c->press[i], &c->rev[i],
                                &c->cho[i], &c->cc74[i] };
            for (int k = 0; k < 9; k++) nodes_delay(cv[k]->head, d);
        }
    }
    for (ms_voice *v = s->active; v; v = v->next)
        if (v->stopat) v->stopat = v->stopat + d > 0 ? v->stopat + d : 1;       /* (0: none) */
}
void msynth_stats_restart(msynth *s) { s->statstart = s->readpos; }

static void synth_mix1(msynth *s, int16_t **bufs, uint32_t nbuf, uint32_t flags, uint32_t frames, int64_t pos)
{
    int64_t end = pos + frames, evend = end;
    uint32_t t0 = s->clock_ms ? s->clock_ms() : 0;
    /* (XP's takes a block's events, and frees its spare voices, before it mixes any of it: here, as far as they have
     * come, those up to the end of the block (synth_mix keeps a mix within one).  A voice's values at a stretch's end
     * then know them all, whatever the host mixes; see voice_mix) */
    if (s->xp) {
        const int64_t blk = ms_xp_block(s);
        if (blk > 0) evend = ((end - 1) / blk + 1) * blk;
        /* (and frees spare voices once a block, as it starts its events: FUN_00012b6a) */
        if (blk <= 0 || s->xpspare != pos / blk + 1) {
            if (blk > 0) s->xpspare = pos / blk + 1;
            synth_prealloc(s, evend);
        }
    } else synth_prealloc(s, evend);
    for (uint32_t i = 0; i < nbuf; i++) {
        if ((flags & 1) && i) break;
        if (!s->xp) halve(s, bufs[i], frames << (flags & 1));
    }
    for (uint32_t i = 0; i < s->ncl; i++) { cl_process(s->cl[i], pos, evend); cl_voices(s->cl[i], end); }
    for (ms_voice *v = s->active, *next; v; v = next) {
        next = v->next;
        if (v->stopat && v->stopat < end) voice_noteoff(v, v->stopat);
        voice_mix(v, bufs, flags, pos, end);
        if (!v->active) {
            synth_remove(s, v);
            voice_push(&s->freelist, v);
            stat_voice(s, v, v->stop);
        }
    }
    for (uint32_t i = 0; i < s->ncl; i++) cl_retire(s->cl[i], end);
    for (uint32_t i = 0; i < nbuf; i++) {
        if ((flags & 1) && i) break;
        twice(s, bufs[i], frames << (flags & 1));
    }
    if (s->lastrender < end) s->lastrender = end;
    /* the running statistics, published once a second of samples has been rendered (77485c72) */
    s->acc.ms += (s->clock_ms ? s->clock_ms() : 0) - t0;
    if (s->statstart + (int64_t)s->rate <= s->lastrender) {
        uint32_t n = (uint32_t)(s->lastrender - s->statstart);
        for (ms_voice *v = s->active; v; v = v->next) stat_voice(s, v, s->lastrender);
        if (!n) n = 1;
        if (!s->acc.vsamples) s->acc.vsamples = 1;
        s->acc.voices = (s->acc.vsamples + n / 2) / n;
        s->acc.cpu = (uint32_t)(((uint64_t)s->acc.ms * s->rate + n / 2) / n);    /* MulDiv */
        s->last = s->acc;
        memset(&s->acc, 0, sizeof(s->acc));
        s->statstart = s->lastrender;
    }
}

/* with xp, a mix across XP's blocks is mixed a block at a time: the part in one block mustn't know the next one's
 * events (a voice stopped there would be silent from the start of the stretch that ends on the boundary, where XP's
 * fades over the next) */
static void synth_mix(msynth *s, int16_t **bufs, uint32_t nbuf, uint32_t flags, uint32_t frames, int64_t pos)
{
    const int64_t blk = s->xp ? ms_xp_block(s) : 0;
    int16_t *part[128] = { 0 };         /* (dmhost's most: 2 buses for each of its 64 buffers) */
    const uint32_t nb = (flags & 1) ? 1 : nbuf;     /* (interleaved stereo: one buffer) */
    while (blk > 0 && frames && (pos / blk + 1) * blk < pos + frames && nb <= 128) {
        uint32_t n = (uint32_t)((pos / blk + 1) * blk - pos);
        synth_mix1(s, bufs, nbuf, flags, n, pos);
        for (uint32_t i = 0; i < nb; i++) part[i] = bufs[i] + ((size_t)n << (flags & 1));
        bufs = part;
        frames -= n;
        pos += n;
    }
    synth_mix1(s, bufs, nbuf, flags, frames, pos);
}

void msynth_get_stats(msynth *s, msynth_stats *st) { *st = s->last; }
void msynth_set_clock(msynth *s, uint32_t (*clock_ms)(void)) { s->clock_ms = clock_ms; }

void msynth_render(msynth *s, int16_t *buf, uint32_t frames, int64_t pos)
{
    static const uint32_t ids[2] = { 0, 1 }, funcs[2] = { 0, 1 };
    static const int32_t pitch[2] = { 0, 0 };
    int16_t *bufs[1] = { buf };
    s->bus.ids = ids; s->bus.funcs = funcs; s->bus.pitch = pitch; s->bus.n = s->stereo ? 2 : 1;
    synth_mix(s, bufs, s->stereo ? 2 : 1, (uint32_t)s->stereo, frames, pos);
    s->bus.n = 0;
}

/* ================================================================== a synth's state into another (reAL)
 * midi=true with midirate=auto: when the output changes rate, the MIDI device's synth is made again at the new rate
 * and takes over what the old one was told: each channel group's registers, each controller's value and its points
 * still to come, and the events queued.  Times after src_t move to dst_t on, at dst's rate.  Voices sounding are not
 * taken (they stop), nor DirectX 8 voices waiting to start (the MIDI device makes none). */
static int64_t take_time(int64_t t, int64_t src_t, uint32_t src_rate, int64_t dst_t, uint32_t dst_rate)
{
    if (t <= src_t) return dst_t;
    return dst_t + (t - src_t) * (int64_t)dst_rate / (int64_t)src_rate;
}
static void take_curve(ms_curve *d, const ms_curve *s, int64_t st, uint32_t sr, int64_t dt, uint32_t dr)
{
    curve_clear(d);
    d->cur = curve_at(s, st);
    d->range = s->range;
    for (const ms_node *p = s->head; p; p = p->next)
        if (p->t > st) curve_add(d, take_time(p->t, st, sr, dt, dr), p->v);
}
void msynth_take_state(msynth *dst, int64_t dst_t, const msynth *src, int64_t src_t)
{
    for (uint32_t g = 0; g < dst->ncl && g < src->ncl; g++) {
        ms_cl *d = dst->cl[g];
        const ms_cl *s = src->cl[g];
        for (int i = 0; i < 16; i++) {
            take_curve(&d->mw[i], &s->mw[i], src_t, src->rate, dst_t, dst->rate);
            take_curve(&d->pb[i], &s->pb[i], src_t, src->rate, dst_t, dst->rate);
            take_curve(&d->vol[i], &s->vol[i], src_t, src->rate, dst_t, dst->rate);
            take_curve(&d->expr[i], &s->expr[i], src_t, src->rate, dst_t, dst->rate);
            take_curve(&d->pan[i], &s->pan[i], src_t, src->rate, dst_t, dst->rate);
            take_curve(&d->rev[i], &s->rev[i], src_t, src->rate, dst_t, dst->rate);
            take_curve(&d->cho[i], &s->cho[i], src_t, src->rate, dst_t, dst->rate);
            take_curve(&d->cc74[i], &s->cc74[i], src_t, src->rate, dst_t, dst->rate);
            take_curve(&d->press[i], &s->press[i], src_t, src->rate, dst_t, dst->rate);
        }
        memcpy(d->sustain, s->sustain, sizeof(d->sustain));
        memcpy(d->rpn, s->rpn, sizeof(d->rpn));
        memcpy(d->bankmsb, s->bankmsb, sizeof(d->bankmsb));
        memcpy(d->banklsb, s->banklsb, sizeof(d->banklsb));
        memcpy(d->patch, s->patch, sizeof(d->patch));
        memcpy(d->prio, s->prio, sizeof(d->prio));
        d->xgmode = s->xgmode; d->gsmode = s->gsmode;
        memcpy(d->rpndata, s->rpndata, sizeof(d->rpndata));
        d->master = s->master;
        memcpy(d->finetune, s->finetune, sizeof(d->finetune));
        memcpy(d->scale, s->scale, sizeof(d->scale));
        memcpy(d->coarse, s->coarse, sizeof(d->coarse));
        memcpy(d->chan, s->chan, sizeof(d->chan));
        memcpy(d->drum, s->drum, sizeof(d->drum));
        memcpy(d->mono, s->mono, sizeof(d->mono));
        memcpy(d->buses, s->buses, sizeof(d->buses));
        /* the queue: what is still to come (in time order, so each goes after the ones before it) */
        while (d->q.head) { ms_node *n = d->q.head; d->q.head = n->next; free(n); }
        for (const ms_node *p = s->q.head; p; p = p->next)
            queue_add(&d->q, take_time(p->t, src_t, src->rate, dst_t, dst->rate), (uint32_t)p->v);
        d->clean = 0;
    }
}
