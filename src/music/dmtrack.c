/* reDM: track playback (included by dmperf.c).  Sequence track 7731a0b4, tempo track 7731c274, time signature
 * track 7731d59e (dmime), band track 7720211c (dmband). */

#define TF_SEEK 1
#define TF_LOOP 2
#define TF_START 4
#define TF_FLUSH 8
#define TF_DIRTY 0x10
#define TF_NOTIFY_OFF 0x20
#define TF_PLAY_OFF 0x40
#define TF_CLOCK 0x400
/* the lyrics and segment trigger tracks' state */
typedef struct { uint32_t gen; void *cur; dm_audiopath *ap; } evstate;
static int perf_play(dm_perf *pf, dm_segment *seg, uint32_t flags, int64_t start, dm_audiopath *ap, dm_segstate **out);
/* the parameter control track's state (below) */
typedef struct pcsent { struct pcsent *next; int64_t t; } pcsent;
typedef struct { int cur, sent; int64_t last; pcsent *times; } pcpstate;
typedef struct { void **mp; int nmp; pcpstate *ps; int nps; uint32_t gen; int flushed; } pcstate;
static int pc_init(dm_perf *pf, dm_segstate *ss, const dm_paramtrack *T, pcstate *S);

#include "dmstytrack.c"

/* A track's message stamped: in music time at t + off; for a track playing in clock time (dmime's play routines run
 * on milliseconds then) at t ms after the clock-time offset, in reference time and held to it (flags 0x41). The
 * multiply is dmime's 32-bit one (imul eax,eax,0x2710; cdq), so an item past 214 s wraps as its does. */
static void tstamp(dm_perf *pf, dm_pmsg *m, int32_t t, mtime_t off, uint32_t flags)
{
    if (pf->clk) {
        m->rt = (int64_t)(int32_t)((uint32_t)t * 10000u) + pf->clkoff;
        m->flags = (flags & ~(uint32_t)PF_MUSICTIME) | PF_REFTIME | PF_LOCKTOREFTIME;
    } else { m->mt = t + off; m->flags = flags; }
}

/* 7731e1e1: the mute track asked again for every PChannel (after a seek, a loop, a flush or a control segment's
 * start: what it answered may no longer hold) */
static void mutes_reset(dm_mutenode *n)
{
    for (; n; n = n->link) { n->next = -1; n->mute = 0; n->map = n->pch; }
}

/* 7731e1ff: a PChannel muted or remapped by the mute track at t (GUID_MuteParam), the answer kept in the track until
 * t reaches its *next (which the original keeps relative: an earlier lookup only asks again) */
static int32_t mute_lookup(dm_perf *pf, dm_mutenode **list, uint32_t pch, mtime_t t, mtime_t off, uint32_t group,
                           uint32_t *map)
{
    dm_mutenode *n;
    for (n = *list; n && n->pch != pch; n = n->link) {}
    if (!n) {
        n = calloc(1, sizeof(*n));
        if (!n) { *map = pch; return 0; }
        n->next = -1; n->pch = pch; n->map = pch; n->mute = 0;
        n->link = *list; *list = n;
    }
    if (!(t < n->next)) {
        mtime_t nx = 0;
        dms_muteparam mp = { pch, 0, 0 };
        if (pf->clk) {              /* 7731e283: in clock time, asked at the music time of it, the next back as ms */
            const rtime_t rt = (int64_t)(int32_t)((uint32_t)(t + off) * 10000u);
            const mtime_t mt = R2M(pf, rt);
            if (perf_getparam(pf, PRM_MUTE, group, 0, mt, &nx, &mp) < 0) n->next = 0x7fffffff;
            else { n->next = (mtime_t)((M2R(pf, nx + mt) - rt) / 10000); n->map = mp.map; n->mute = mp.mute; }
        }
        else if (perf_getparam(pf, PRM_MUTE, group, 0, t + off, &nx, &mp) < 0) n->next = 0x7fffffff;
        else { n->next = nx; n->map = mp.map; n->mute = mp.mute; }
    }
    *map = n->map;
    return n->mute;
}

/* ------------------------------------------------------------------ sequence track */
typedef struct {
    int nparts;
    int *ev, *cv;               /* seek pointers (index, -1 = NULL) */
    mtime_t tsstart, tsnext;
    int32_t mbase, beatlen, measlen, gridlen;
    uint32_t groupbits;
} seqstate;

/* 7731975d */
static void seq_tscache(dm_segstate *ss, sstrack *e, seqstate *S, mtime_t t)
{
    if (t >= S->tsnext || t < S->tsstart) {
        timesig ts;
        mtime_t next = 0;
        /* (the state's segment: Segment::InitPlay's state has none, and GetSegment fails there) */
        int hr = ss && ss->seg ? seg_getparam(ss->seg, PRM_TIMESIG, e->group, 0, t, &next, &ts) : DMUS_E_NOT_FOUND;
        if (hr >= 0) {
            mtime_t ns = ts.t + t;
            S->mbase = S->measlen ? (int32_t)((uint32_t)(ns - S->tsstart) / (uint32_t)S->measlen) : 0;
            S->tsstart = ns;
            /* (77319807: the next change as GetParam gives it, from t, though it is held against the time asked
             * next: the original's, and so is how often this reads the time signature again) */
            S->tsnext = next ? next : 0x7fffffff;
            if (ts.beat) S->beatlen = 0xc00 / (int32_t)ts.beat;
            S->measlen = ts.bpm * S->beatlen;
            if (ts.grids) S->gridlen = (int32_t)((uint32_t)S->beatlen / ts.grids);
        } else {
            S->mbase = 0; S->tsstart = 0; S->tsnext = 0x7fffffff; S->beatlen = 0x300; S->measlen = 0xc00; S->gridlen = 0xc0;
        }
    }
    if (!S->gridlen) S->gridlen = 0xc0;
    if (!S->beatlen) S->beatlen = 0x300;
    if (!S->measlen) S->measlen = 0xc00;
}

static void seq_mbg(seqstate *S, mtime_t t, uint16_t *measure, uint8_t *beat, uint8_t *grid, int16_t *off, int16_t eoff)
{
    uint32_t d = (uint32_t)(t - S->tsstart);
    *measure = (uint16_t)((uint16_t)(d / (uint32_t)S->measlen) + (uint16_t)S->mbase);
    uint32_t r = d % (uint32_t)S->measlen;
    *beat = (uint8_t)(r / (uint32_t)S->beatlen);
    uint32_t r2 = r % (uint32_t)S->beatlen;
    *grid = (uint8_t)(r2 / (uint32_t)S->gridlen);
    *off = (int16_t)((int16_t)(r2 % (uint32_t)S->gridlen) + eoff);
}

static void seq_common(dm_perf *pf, dm_segstate *ss, dm_pmsg *m, uint32_t pch, uint32_t vid, seqstate *S)
{
    m->pch = pch; m->vpch = vid; m->group = S->groupbits;
    stamp_send(pf, ss, m);
}

static void seq_emit_curve(dm_perf *pf, dm_segstate *ss, sstrack *e, seqstate *S, const dm_curveitem *c, mtime_t off)
{
    uint32_t map;
    if (mute_lookup(pf, &((dm_seqtrack *)e->t->data)->mutes, c->pch, c->start, off, S->groupbits, &map)) return;
    dm_pmsg *m = pm_alloc(pf, 0x58);
    if (!m) return;
    if (pf->clk) m->c_offset = c->off;      /* (7731a24f: no time signature in clock time: measure, beat, grid 0) */
    else {
        seq_tscache(ss, e, S, c->start);
        seq_mbg(S, c->start, &m->c_measure, &m->c_beat, &m->c_grid, &m->c_offset, c->off);
    }
    tstamp(pf, m, c->start + c->off, off, PF_MUSICTIME | PF_DX8);
    m->type = PT_CURVE;
    m->c_dur = c->dur; m->c_resetdur = c->resetdur; m->c_origstart = 0;
    m->c_start = c->sval; m->c_end = c->eval; m->c_reset = c->rval; m->c_type = c->type; m->c_shape = c->shape;
    m->c_cc = c->cc; m->c_flags = c->flags; m->c_param = c->param; m->c_merge = c->merge;
    seq_common(pf, ss, m, map, e->vid, S);
}

static void seq_emit_event(dm_perf *pf, dm_segstate *ss, sstrack *e, seqstate *S, const dm_seqitem *it, mtime_t off)
{
    uint32_t map;
    if (mute_lookup(pf, &((dm_seqtrack *)e->t->data)->mutes, it->pch, it->mt, off, S->groupbits, &map)) return;
    if ((it->status & 0xf0) == 0x90) {
        dm_pmsg *m = pm_alloc(pf, 0x50);
        if (!m) return;
        m->n_flags = NOTEF_NOTEON; m->n_dur = it->dur; m->n_midival = it->b1; m->n_vel = it->b2;
        m->type = PT_NOTE; m->n_playmode = 0; m->n_musicval = it->b1; m->n_subchord = 0;
        tstamp(pf, m, (int32_t)it->off + it->mt, off, PF_MUSICTIME);
        if (pf->clk) m->n_offset = it->off; /* (7731a4af) */
        else {
            seq_tscache(ss, e, S, it->mt);
            seq_mbg(S, it->mt, &m->n_measure, &m->n_beat, &m->n_grid, &m->n_offset, it->off);
        }
        seq_common(pf, ss, m, map, e->vid, S);
    } else {
        dm_pmsg *m = pm_alloc(pf, 0x40);
        if (!m) return;
        m->m_status = it->status & 0xf0; m->m_b1 = it->b1; m->m_b2 = it->b2; m->type = PT_MIDI;
        tstamp(pf, m, it->mt, off, m->flags | PF_MUSICTIME);
        seq_common(pf, ss, m, map, e->vid, S);
    }
}

/* 77319a34 */
static void seq_chase_send(dm_perf *pf, dm_segstate *ss, sstrack *e, seqstate *S, const dm_seqitem *ev,
                           const dm_curveitem *cv, mtime_t start, mtime_t off)
{
    dm_mutenode **ml = &((dm_seqtrack *)e->t->data)->mutes;
    uint32_t map;
    if (ev) {
        if (cv && cv->start + cv->dur <= ev->mt) cv = NULL;
        if (!cv) {
            if (mute_lookup(pf, ml, ev->pch, ev->mt, off, S->groupbits, &map)) return;
            dm_pmsg *m = pm_alloc(pf, 0x40);
            if (!m) return;
            m->m_status = ev->status & 0xf0; m->m_b1 = ev->b1; m->m_b2 = ev->b2; m->type = PT_MIDI;
            tstamp(pf, m, start, off, m->flags | PF_MUSICTIME);
            seq_common(pf, ss, m, map, e->vid, S);
            return;
        }
    }
    if (!cv) return;
    if (mute_lookup(pf, ml, cv->pch, cv->start, off, S->groupbits, &map)) return;
    dm_pmsg *m = pm_alloc(pf, 0x58);
    if (!m) return;
    if (pf->clk) tstamp(pf, m, cv->off + start, off, PF_MUSICTIME);   /* (77319bbd: no offset, measure, beat or grid) */
    else {
        seq_tscache(ss, e, S, cv->start);
        seq_mbg(S, cv->start, &m->c_measure, &m->c_beat, &m->c_grid, &m->c_offset, cv->off);
        m->mt = cv->off + start + off;
        m->flags = PF_MUSICTIME;
    }
    m->type = PT_CURVE; m->c_type = cv->type; m->c_cc = cv->cc; m->c_flags = cv->flags;
    m->c_start = cv->sval; m->c_end = cv->eval; m->c_reset = cv->rval;
    if (start < cv->start + cv->dur) {
        m->c_shape = cv->shape;
        m->c_origstart = cv->start + off + cv->off;
        if (cv->shape != CURVES_INSTANT) m->c_dur = cv->start - start + cv->dur;
        m->c_resetdur = cv->resetdur;
    } else {
        m->c_shape = CURVES_INSTANT;
        if (cv->flags & CURVEF_RESET) {
            mtime_t x = cv->dur + cv->resetdur + cv->off;
            if (start < x + cv->start) m->c_resetdur = x - start + cv->start;
            else m->c_flags &= ~CURVEF_RESET;
        }
    }
    seq_common(pf, ss, m, map, e->vid, S);
}

/* 77319d96 */
static void seq_seek_chase(dm_perf *pf, dm_segstate *ss, sstrack *e, seqstate *S, const dm_seqtrack *T, mtime_t start, mtime_t off)
{
    if (start != 0) {
        for (int i = 0; i < T->nparts; i++) {
            const dm_seqpart *p = &T->parts[i];
            const dm_seqitem *lastcc[96] = { 0 }, *lastpb = NULL, *lastat = NULL;
            const dm_curveitem *ccc[96] = { 0 }, *bpb = NULL, *bat = NULL;
            int k;
            for (k = 0; k < p->nev && p->ev[k].mt < start; k++) {
                const dm_seqitem *x = &p->ev[k];
                switch (x->status & 0xf0) {
                case 0xb0: if (x->b1 < 0x60 && x->b1 != 6 && x->b1 != 0x26) lastcc[x->b1] = x; break;
                case 0xd0: lastat = x; break;
                case 0xe0: lastpb = x; break;
                }
            }
            S->ev[i] = k < p->nev ? k : -1;
            for (k = 0; k < p->ncv && p->cv[k].start < start; k++) {
                const dm_curveitem *c = &p->cv[k];
                mtime_t end = c->off + c->dur + c->start;
#define CEND(c) ((c)->off + (c)->dur + (c)->start)
                if (c->type == CURVET_PB) { if (!bpb || CEND(bpb) < end) bpb = c; }
                else if (c->type == CURVET_CC) {
                    if (c->cc < 0x60 && c->cc != 6 && c->cc != 0x26 && (!ccc[c->cc] || CEND(ccc[c->cc]) < end)) ccc[c->cc] = c;
                } else if (c->type == CURVET_MAT) { if (!bat || CEND(bat) < end) bat = c; }
#undef CEND
            }
            S->cv[i] = k < p->ncv ? k : -1;
            seq_chase_send(pf, ss, e, S, lastpb, bpb, start, off);
            seq_chase_send(pf, ss, e, S, lastat, bat, start, off);
            for (int c = 0; c < 96; c++) seq_chase_send(pf, ss, e, S, lastcc[c], ccc[c], start, off);
        }
    } else {
        for (int i = 0; i < T->nparts; i++) {
            if (T->parts[i].nev) S->ev[i] = 0;
            if (T->parts[i].ncv) S->cv[i] = 0;
        }
    }
}

/* 7731a0b4 */
static int seq_play(dm_perf *pf, dm_segstate *ss, sstrack *e, mtime_t start, mtime_t end, mtime_t off, uint32_t flags)
{
    const dm_seqtrack *T = e->t->data;
    seqstate *S = e->state;
    if (!S || (flags & TF_PLAY_OFF)) return DM_OK;
    if (flags & (TF_SEEK | TF_LOOP | TF_FLUSH | TF_DIRTY)) mutes_reset(((dm_seqtrack *)e->t->data)->mutes);    /* 7731a0dc */
    if (flags & TF_SEEK) {
        if (!(flags & TF_START)) {
            for (int i = 0; i < T->nparts; i++) {
                const dm_seqpart *p = &T->parts[i];
                int k = 0;
                while (k < p->nev && p->ev[k].mt < start) k++;
                S->ev[i] = k < p->nev ? k : -1;
                k = 0;
                while (k < p->ncv && p->cv[k].start < start) k++;
                S->cv[i] = k < p->ncv ? k : -1;
            }
        } else seq_seek_chase(pf, ss, e, S, T, start, off);
    }
    for (int i = 0; i < T->nparts; i++) {
        const dm_seqpart *p = &T->parts[i];
        int k;
        while ((k = S->cv[i]) >= 0 && !(end <= p->cv[k].start)) {
            seq_emit_curve(pf, ss, e, S, &p->cv[k], off);
            S->cv[i] = k + 1 < p->ncv ? k + 1 : -1;
        }
        while ((k = S->ev[i]) >= 0 && !(end <= p->ev[k].mt)) {
            seq_emit_event(pf, ss, e, S, &p->ev[k], off);
            S->ev[i] = k + 1 < p->nev ? k + 1 : -1;
        }
    }
    return DM_OK;
}

/* ------------------------------------------------------------------ tempo track */
typedef struct { mtime_t prevend; int cur; int active; uint32_t version; } tempostate;

static void tempo_seek(const dm_tempotrack *T, tempostate *S, mtime_t start, int getprev)
{
    int p = S->cur;
    if (p < 0) { if (!T->n) return; p = 0; }
    if (start <= T->items[p].mt) p = 0;
    S->cur = p;
    for (; p < T->n; p++) {
        if (start <= T->items[p].mt) { if (!getprev) S->cur = p; break; }
        S->cur = p;
    }
}

static int tempo_play(dm_perf *pf, dm_segstate *ss, sstrack *e, mtime_t start, mtime_t end, mtime_t off, uint32_t flags)
{
    const dm_tempotrack *T = e->t->data;
    tempostate *S = e->state;
    if (!S || (flags & TF_PLAY_OFF)) return DM_OK;
    int seek = flags & TF_SEEK, hr = DMUS_S_END;
    if (start == 0 && (flags & TF_START)) start = -768;
    if (S->cur < 0 && flags == 0) return DM_FALSE;
    if (S->version != T->version) { S->version = T->version; S->cur = -1; }   /* SetParam changed the tempos */
    if (S->cur < 0) { if (!T->n) return DMUS_S_END; S->cur = 0; }
    if (seek || S->prevend != start) tempo_seek(T, S, start, !(!seek && (flags & TF_DIRTY)));
    S->prevend = end;
    while (S->cur >= 0) {
        const dm_tempoitem *p = &T->items[S->cur];
        if (end <= p->mt) { hr = DM_OK; break; }
        if ((start <= p->mt || (!(flags & TF_FLUSH) && ((flags & TF_START) || seek))) && S->active) {
            dm_pmsg *m = pm_alloc(pf, 0x40);
            if (m) {
                tstamp(pf, m, p->mt < start ? start : p->mt, off, PF_MUSICTIME);
                m->tempo = p->tempo; m->vpch = e->vid; m->type = PT_TEMPO; m->group = 0xffffffff; m->pch = 0;
                stamp_send(pf, ss, m);
            }
        }
        S->cur = S->cur + 1 < T->n ? S->cur + 1 : -1;
    }
    return hr;
}

/* ------------------------------------------------------------------ time signature track */
typedef struct { int cur; mtime_t prevend, lastsig; int active; uint8_t beat, bpm; int32_t measbase; } tsstate;

/* the measure number at item i (DM_FIX_MEASURE_NUMBER): every signature starts a new measure; 4/4 before the first */
static int32_t ts_measure_base(const dm_tstrack *T, int i)
{
    int32_t mb = 0;
    mtime_t last = 0;
    uint8_t beat = 4, bpm = 4;
    for (int k = 0; k <= i && k < T->n; k++) {
        if (T->items[k].mt > last && beat && bpm) {
            int32_t ml = (int32_t)(0xc00u / beat) * bpm;
            mb += (T->items[k].mt - last + ml - 1) / ml;
        }
        last = T->items[k].mt; beat = T->items[k].beat; bpm = T->items[k].bpm;
    }
    return mb;
}

/* 7731d2eb: GUID_NOTIFICATION_MEASUREANDBEAT on every beat in [from, to) under the signature in effect; dwField1 the
 * beat in the measure, dwField2 the measure (counted from time 0 with the current signature, as the original) */
static mtime_t ts_notify(dm_perf *pf, dm_segstate *ss, sstrack *e, tsstate *S, mtime_t from, mtime_t to, mtime_t off)
{
    if (!(S->lastsig < to)) return from;
    if (from < S->lastsig) from = S->lastsig;
    if (!S->beat || !S->bpm) return to;            /* the original divides by zero */
    int32_t beatlen = (int32_t)(0xc00u / S->beat);
    mtime_t d = from - S->lastsig;
    if (d) d = ((d - 1) / beatlen + 1) * beatlen;
    if (d < 0) return to;                           /* (the next beat is past 2^31) */
    mtime_t t = S->lastsig + d;
    if (t < S->lastsig) return to;
    uint8_t beat = (uint8_t)(((t - S->lastsig) / beatlen) % (int32_t)S->bpm);
    int32_t measure = t / (int32_t)(S->bpm * beatlen);
    if (pf->fixes & DM_FIX_MEASURE_NUMBER)      /* measures counted across signature changes */
        measure = S->measbase + (t - S->lastsig) / (int32_t)(S->bpm * beatlen);
    for (; t < to; t = to - t > beatlen ? t + beatlen : to) {      /* (near 2^31 the next beat wraps: no end) */
        dm_pmsg *m = pm_alloc(pf, 0x58);
        if (m) {
            m->type = PT_NOTIFICATION; m->mt = t + off; m->flags = PF_MUSICTIME | PF_TOOL_ATTIME; m->pch = 0;
            m->user = ss; m->userref = 1; ss->refs++;
            m->nf_guid = GUID_NOTIFICATION_MEASUREANDBEAT_; m->nf_option = 0;
            m->nf_field1 = beat; m->nf_field2 = (uint32_t)measure;
            m->group = 0xffffffff; m->vpch = e->vid;
            stamp_send(pf, ss, m);
        }
        if (++beat >= S->bpm) { measure++; beat = 0; }
    }
    return to;
}

static int ts_play(dm_perf *pf, dm_segstate *ss, sstrack *e, mtime_t start, mtime_t end, mtime_t off, uint32_t flags)
{
    const dm_tstrack *T = e->t->data;
    tsstate *S = e->state;
    if (!S) return DM_OK;
    int seek = flags & TF_SEEK;
    int notify = e->t->notify && !(flags & TF_NOTIFY_OFF);
    mtime_t nfrom = start;                      /* notifications from the start as asked (before the -768) */
    if (start == 0 && (flags & TF_START)) start = -768;
    if (seek || S->prevend != start) {        /* 7731d08f */
        if (T->n) {
            int getprev = (flags & (TF_LOOP | TF_START)) != 0;
            if (S->cur < 0) S->cur = 0;
            if (start <= T->items[S->cur].mt) S->cur = 0;
            for (int p = S->cur; p < T->n && T->items[p].mt < start; p++) S->cur = p;
            if (!getprev && S->cur >= 0) S->cur = S->cur + 1 < T->n ? S->cur + 1 : -1;
        }
    }
    S->prevend = end;
    if (S->cur < 0 && T->n) S->cur = 0;
    while (S->cur >= 0 && S->cur < T->n) {
        const dm_tsitem *p = &T->items[S->cur];
        if (end <= p->mt) break;
        if (p->mt < start && !seek) break;
        if (S->active) {
            if (!(flags & TF_PLAY_OFF)) {
                dm_pmsg *m = pm_alloc(pf, 0x40);
                if (m) {
                    m->mt = (p->mt < start ? start : p->mt) + off;
                    m->ts_bpm = p->bpm; m->ts_beat = p->beat; m->ts_grids = p->grids;
                    m->flags |= PF_MUSICTIME; m->vpch = e->vid; m->type = PT_TIMESIG; m->group = 0xffffffff;
                    stamp_send(pf, ss, m);
                }
            }
            if (notify && nfrom < p->mt) nfrom = ts_notify(pf, ss, e, S, nfrom, p->mt, off);
        }
        if (pf->fixes & DM_FIX_MEASURE_NUMBER) S->measbase = ts_measure_base(T, S->cur);   /* (only read then) */
        S->beat = p->beat; S->bpm = p->bpm; S->lastsig = p->mt;
        S->cur = S->cur + 1 < T->n ? S->cur + 1 : -1;
    }
    if (S->active && notify && nfrom < end) ts_notify(pf, ss, e, S, nfrom, end, off);
    return DM_OK;
}

/* ------------------------------------------------------------------ SysEx track (dmime 7731b5e2) */
typedef struct { int cur; uint32_t validate; mtime_t lastend; } sysexstate;    /* cur: item index, -1 = none */

static int sysex_play(dm_perf *pf, dm_segstate *ss, sstrack *e, mtime_t start, mtime_t end, mtime_t off, uint32_t flags)
{
    dm_sysextrack *T = e->t->data;
    sysexstate *S = e->state;
    if (!S || (flags & TF_PLAY_OFF)) return DM_OK;
    int seek = flags & TF_SEEK;
    if (start == 0 && (flags & TF_START)) start = -768;         /* items placed before the start */
    if (S->cur < 0 && flags == 0) return DM_FALSE;
    if (S->validate != T->validate) { S->validate = T->validate; S->cur = -1; }
    if (!T->n) return DMUS_S_END;
    if (!seek && S->lastend == start) { if (S->cur < 0) S->cur = 0; }
    else {      /* 7731b35c: from the current item unless it is already at or past the start */
        if (S->cur < 0) S->cur = 0;
        if (!(T->items[S->cur].mt < start)) S->cur = 0;
        while (S->cur >= 0 && S->cur < T->n && T->items[S->cur].mt < start) S->cur++;
        if (S->cur >= T->n) S->cur = -1;
    }
    S->lastend = end;
    while (S->cur >= 0) {
        const dm_sysexitem *it = &T->items[S->cur];
        if (end <= it->mt) return DM_OK;
        if (it->mt < start && !seek) break;
        dm_pmsg *m = pm_alloc(pf, 0x40 + it->len);
        if (!m) return DMUS_S_END;          /* (7731b7a1: a message that can't be had ends the track) */
        m->sx_data = malloc(it->len ? it->len : 1);
        if (m->sx_data) memcpy(m->sx_data, it->data, it->len);
        m->sx_len = it->len;
        tstamp(pf, m, it->mt, off, PF_MUSICTIME); m->pch = 0; m->vpch = e->vid; m->type = PT_SYSEX; m->group = 0xffffffff;
        stamp_send(pf, ss, m);
        S->cur = S->cur + 1 < T->n ? S->cur + 1 : -1;
    }
    return DM_OK;
}

/* ------------------------------------------------------------------ band track */
typedef struct { int cur; uint32_t vid; int fstart; uint32_t validate; } bandstate;

/* 77204b0b */
static void band_send_inst(dm_perf *pf, dm_segstate *ss, sstrack *e, dm_band *b, dm_inst *in, mtime_t t, mtime_t off)
{
    bandstate *S = e->state;
    if (in->notinfile) return;          /* a MIDI file's default instrument: only there for the download */
    dm_pmsg tpl;
    memset(&tpl, 0, sizeof(tpl));
    tpl.mt = t + off; tpl.flags = PF_MUSICTIME; tpl.pch = in->pch; tpl.vpch = S->vid; tpl.group = b->groupbits;
    uint32_t f = in->flags, patch = in->smf ? in->sendpatch : in->patch;
#define BALLOC(sz, ty) dm_pmsg *m = pm_alloc(pf, sz); if (!m) return; { uint32_t hf = m->hflags; *m = tpl; m->hflags = hf; m->size = sz; m->type = ty; }
    if (f & 1) {
        uint32_t bank = 0;
        if (f & 2) {
            if (f & 8) bank = in->assign & 0x7f7f00;
            else {
                bank = patch & 0x7f7f00;
                if (f & 0x400) bank = 0;         /* XG instrument on a port without XG hardware (dmsynth) */
            }
        }
        uint32_t v = bank | (((f & 8) ? in->assign : patch) & 0x7f);
        BALLOC(0x40, PT_PATCH);
        m->m_status = v & 0x7f; m->m_b1 = (v >> 16) & 0x7f; m->m_b2 = (v >> 8) & 0x7f;
        stamp_send(pf, ss, m);
    }
    if (f & 0x80) { BALLOC(0x40, PT_TRANSPOSE); m->t_transpose = in->transpose; stamp_send(pf, ss, m); }
    if (f & 0x40) { BALLOC(0x40, PT_MIDI); m->m_status = 0xb0; m->m_b1 = 7; m->m_b2 = in->vol; stamp_send(pf, ss, m); }
    if (f & 0x20) { BALLOC(0x40, PT_MIDI); m->m_status = 0xb0; m->m_b1 = 10; m->m_b2 = in->pan; stamp_send(pf, ss, m); }
    if (f & 0x800) { BALLOC(0x40, PT_CHANNEL_PRIORITY); m->priority = in->priority; stamp_send(pf, ss, m); }
    if (f & 0x2000) {
        BALLOC(0x58, PT_CURVE);
        m->flags |= PF_DX8;
        m->c_end = (int16_t)(in->pbrange << 7);
        m->c_offset = (int16_t)(b->physical - b->logical);
        m->c_type = CURVET_RPN; m->c_shape = CURVES_INSTANT; m->c_param = 0;
        stamp_send(pf, ss, m);
    }
#undef BALLOC
}

static int band_play(dm_perf *pf, dm_segstate *ss, sstrack *e, mtime_t start, mtime_t end, mtime_t off, uint32_t flags)
{
    dm_bandtrack *T = e->t->data;
    bandstate *S = e->state;
    if (!S) return DMUS_S_END;
    if (flags & 0x1b) for (int i = 0; i < T->nbands; i++) T->bands[i]->groupbits = e->group;
    if ((flags & (TF_LOOP | TF_START)) || S->validate != T->validate) {
        S->fstart = (flags >> 2) & 1;
        /* 77201f38 Resync */
        int count = 0, n = 0;
        while (n < T->nbands && !(start <= T->bands[n]->logical)) { count++; n++; }
        if (S->fstart) {
            dm_band *nb = n < T->nbands ? T->bands[n] : NULL;
            mtime_t t = (nb && nb->physical < start) ? nb->physical : start;
            if (T->nbands) {
                t -= count;
                for (int i = 0; i < T->nbands && T->bands[i]->logical < start; i++) {
                    for (int k = 0; k < T->bands[i]->ninst; k++) band_send_inst(pf, ss, e, T->bands[i], &T->bands[i]->inst[k], t, off);
                    t++;
                }
            }
        }
        S->cur = n;
        S->validate = T->validate;
    }
    int n = S->cur;
    for (; n < T->nbands; n++) {
        dm_band *b = T->bands[n];
        if (end <= b->logical) break;
        for (int k = 0; k < b->ninst; k++) band_send_inst(pf, ss, e, b, &b->inst[k], b->physical, off);
    }
    S->cur = n;
    return n < T->nbands ? DM_OK : DMUS_S_END;
}

/* ------------------------------------------------------------------ band download (dmband 772042e1, 7720413a, 77203e4c) */
static int build_ranges(const uint32_t *bits, uint32_t *out)
{
    int n = 0, in = 0;
    for (int j = 0; j < 128; j++) {
        int b = (bits[j >> 5] >> (j & 31)) & 1;
        if (b && !in) n++;
        in = b;
    }
    if (n == 0 || n > 127) return 0;
    int k = -1;
    in = 0;
    for (int j = 0; j < n; j++) { out[2 * j] = 0; out[2 * j + 1] = 127; }
    for (int j = 0; j < 128; j++) {
        int b = (bits[j >> 5] >> (j & 31)) & 1;
        if (b && !in) { k++; out[2 * k] = j; }
        else if (!b && in) out[2 * k + 1] = j - 1;
        in = b;
    }
    return n;
}

/* reAL: the records of ports gone (their performance freed, and the download with it) let go of */
static void dlrec_prune(dm_inst *in)
{
    for (dm_dlrec **pr = &in->dl; *pr; )
        if (!port_alive((*pr)->port)) { dm_dlrec *r = *pr; *pr = r->next; free(r); }
        else pr = &(*pr)->next;
}
static int inst_download(dm_perf *pf, dm_inst *in, int mode)
{
    uint32_t pi, group, chan;
    int hr = map_pch(pf, in->pch, &pi, &group, &chan, NULL);
    if (hr < 0) return hr;
    /* 7720413a: a GM / GS band (MIDI file import) plays PChannel 9 from the drum kits */
    if (mode != 0 && mode != 4 && in->pch == 9) in->patch |= 0x80000000u;
    if (in->notinfile) return DM_OK;    /* default instruments of a MIDI file are not downloaded */
    if (pi >= (uint32_t)pf->nports) return DMUS_E_NOT_INIT;
    port *po = &pf->ports[pi];
    dlrec_prune(in);
    for (dm_dlrec *r = in->dl; r; r = r->next) if (r->port == po->id) { r->refs++; return DM_OK; }
    if (!in->coll) return DM_OK;
    if (!po->ops.download) return DM_OK;
    uint32_t ranges[256];
    int nr = (in->flags & 0x10) ? build_ranges(in->ranges, ranges) : 0;
    void *h = po->ops.download(po->ctx, in->coll, in->patch, (in->flags & 8) != 0, in->assign, nr ? ranges : NULL, nr, &hr);
    if (!h && hr == DMUS_E_NOT_FOUND && (in->flags & 0x700)) {
        in->patch = (int32_t)in->patch < 0 ? 0 : (in->patch & 0x7f);
        h = po->ops.download(po->ctx, in->coll, in->patch, (in->flags & 8) != 0, in->assign, nr ? ranges : NULL, nr, &hr);
    }
    /* the collection's GetInstrument answers DMUS_E_INVALIDPATCH for a patch it does not have */
    if (!h) return hr == DMUS_E_NOT_FOUND ? (int32_t)0x88781114 : hr < 0 ? hr : DM_E_FAIL;
    dm_dlrec *r = calloc(1, sizeof(*r));
    if (!r) { if (po->ops.unload) po->ops.unload(po->ctx, h); return DM_E_OUTOFMEMORY; }
    r->dl = h; r->port = po->id; r->refs = 1; r->next = in->dl; in->dl = r;
    return DM_OK;
}

static void inst_unload(dm_perf *pf, dm_inst *in)
{
    uint32_t pi, group, chan;
    if (map_pch(pf, in->pch, &pi, &group, &chan, NULL) < 0 || pi >= (uint32_t)pf->nports) return;
    dlrec_prune(in);
    for (dm_dlrec **pr = &in->dl; *pr; pr = &(*pr)->next)
        if ((*pr)->port == pf->ports[pi].id) {
            dm_dlrec *r = *pr;
            if (--r->refs > 0) return;
            *pr = r->next;
            if (pf->ports[pi].ops.unload) pf->ports[pi].ops.unload(pf->ports[pi].ctx, r->dl);
            free(r);
            return;
        }
}

static int bandtrack_download(dm_perf *pf, dm_bandtrack *T, int unload)
{
    int hr = DM_OK;
    for (int i = 0; i < T->nbands; i++)
        for (int k = 0; k < T->bands[i]->ninst; k++) {
            if (unload) inst_unload(pf, &T->bands[i]->inst[k]);
            else { int r = inst_download(pf, &T->bands[i]->inst[k], T->bands[i]->mode); if (r < 0) hr = r; }
        }
    return hr;
}

#include "dmwavetrack.c"

/* ------------------------------------------------------------------ track SetParam */
/* dmband 772042e1: a band's download.  No instruments: S_FALSE; some failed: DMUS_S_PARTIALDOWNLOAD, or the last
 * failure when none worked; DMUS_E_NOT_INIT (a PChannel without a port) stops at once. */
#define DM_S_PARTIALDOWNLOAD 0x08781092
static int band_download(dm_perf *pf, dm_band *b)
{
    if (!b->ninst) return DM_FALSE;
    int ok = 0, lastfail = 0, hr = DM_OK;
    for (int k = 0; k < b->ninst; k++) {
        int r = inst_download(pf, &b->inst[k], b->mode);
        hr = r;
        if (r < 0) { if (r == DMUS_E_NOT_INIT) break; lastfail = r; hr = DM_FALSE; }
        else ok++;
    }
    if (lastfail < 0) hr = (hr == DMUS_E_NOT_INIT || !ok) ? lastfail : DM_S_PARTIALDOWNLOAD;
    return hr;
}
static void band_unload(dm_perf *pf, dm_band *b) { for (int k = 0; k < b->ninst; k++) inst_unload(pf, &b->inst[k]); }

static void band_free(dm_band *b) { dm_band_release(b); }
/* IDirectMusicBand::Download / Unload (dmband 772032ef / 7720331a) */
int dm_band_download_to(dm_perf *pf, dm_band *b) { return band_download(pf, b); }
void dm_band_unload_from(dm_perf *pf, dm_band *b) { band_unload(pf, b); }

/* dmband 77202230: the band track's SetParam */
static int bandtrack_setparam(dm_bandtrack *T, int prm, mtime_t mt, void *data)
{
    dm_dltarget *dt = data;
    if (!data && prm != PRM_ENABLE_AUTODL && prm != PRM_DISABLE_AUTODL && prm != PRM_CLEARBANDS && prm != PRM_SMF)
        return DM_E_POINTER;
    switch (prm) {
    case PRM_DOWNLOAD_AP: {
        int hr = DM_OK, ok = 0, lastfail = 0;
        for (int i = 0; i < T->nbands; i++) {
            hr = band_download(dt->pf, T->bands[i]);
            if (hr >= 0) ok++; else lastfail = hr;
        }
        if (lastfail < 0 && ok) hr = DM_FALSE;
        return hr;
    }
    case PRM_DOWNLOAD: {
        int hr = DM_OK;
        for (int i = 0; i < T->nbands; i++) if (band_download(dt->pf, T->bands[i]) != DM_OK) hr = DM_FALSE;
        return hr;
    }
    case PRM_UNLOAD: case PRM_UNLOAD_AP:
        for (int i = 0; i < T->nbands; i++) band_unload(dt->pf, T->bands[i]);
        return DM_OK;
    case PRM_ENABLE_AUTODL: T->autodl = 1; T->lockautodl = 1; return DM_OK;
    case PRM_DISABLE_AUTODL: T->autodl = 0; T->lockautodl = 1; return DM_OK;
    case PRM_CLEARBANDS:
        for (int i = 0; i < T->nbands; i++) band_free(T->bands[i]);
        T->nbands = 0;
        return DM_OK;
    case PRM_SMF:
        /* dmband 77204024: GM program numbers (the bank dropped; a drum band keeps bank 127) */
        for (int i = 0; i < T->nbands; i++)
            for (int k = 0; k < T->bands[i]->ninst; k++) {
                dm_inst *in = &T->bands[i]->inst[k];
                uint32_t p = in->patch, n = p & 0x7f;
                if (T->bands[i]->mode == 4 && (p & 0xff0000) == 0x7f0000) n |= 0x7f0000;
                if (!in->smf) { in->smf = 1; in->sendpatch = p; }
                in->patch = n | (p & 0x80000000u);
                in->notinfile = 0;      /* a MIDI file's default instruments are sent and downloaded from now on */
            }
        return DM_OK;
    case PRM_CONNECTDLS: {
        /* dmband 7720408c: instruments without a collection take this one; the others move to it when it has their
         * instrument (a GM/GS band's PChannel 9 looked up as drums) */
        dm_collection *c = data;
        for (int i = 0; i < T->nbands; i++)
            for (int k = 0; k < T->bands[i]->ninst; k++) {
                dm_inst *in = &T->bands[i]->inst[k];
                if (!in->coll) { dls_addref(c); in->coll = c; continue; }
                int mode = T->bands[i]->mode;
                if (mode != 0 && mode != 4 && in->pch == 9) in->patch |= 0x80000000u;
                if (dls_find(c, in->patch) >= 0) { dls_addref(c); dls_release(in->coll); in->coll = c; }
            }
        return DM_OK;
    }
    case PRM_IBAND: case PRM_BANDPARAM: {  /* 77202230: the band itself (shared), its times set */
        dm_band *b = prm == PRM_IBAND ? data : ((dm_bandparam *)data)->band;
        if (!b) return DM_E_POINTER;
        b->logical = mt;
        b->physical = prm == PRM_IBAND ? mt : ((dm_bandparam *)data)->physical;
        dm_band_addref(b);
        dm_bandtrack_add(T, b);
        return DM_OK;
    }
    }
    return DMUS_E_TYPE_UNSUPPORTED;
}

/* 773277ab: the wave track's SetParam */
static int wavetrack_setparam(dm_wavetrack *T, int prm, void *data)
{
    dm_dltarget *dt = data;
    if (!data && prm != PRM_ENABLE_AUTODL && prm != PRM_DISABLE_AUTODL) return DM_E_POINTER;
    switch (prm) {
    case PRM_DOWNLOAD: return wt_download(dt->pf, T, NULL, 0);
    case PRM_DOWNLOAD_AP: return wt_download(dt->pf, T, dt->ap, 0);
    case PRM_UNLOAD: wt_download(dt->pf, T, NULL, 1); return DM_OK;
    case PRM_UNLOAD_AP: wt_download(dt->pf, T, dt->ap, 1); return DM_OK;
    case PRM_ENABLE_AUTODL: T->autodl = 1; T->autodl_set = 1; return DM_OK;
    case PRM_DISABLE_AUTODL: T->autodl = 0; T->autodl_set = 1; return DM_OK;
    }
    return DMUS_E_TYPE_UNSUPPORTED;
}

/* tempo 7731c483: enable / disable (sticky: the first call decides even over the segment's flags); a tempo at the
 * time given, replacing one at the same time, while enabled.  Time signature 7731d1e0: enable / disable only. */
static int segtrig_setparam(dm_track *t, int prm, mtime_t mt, void *data);
static int track_setparam(dm_track *t, int prm, mtime_t mt, void *data)
{
    switch (t->kind) {
    case TRK_SEGTRIG: return segtrig_setparam(t, prm, mt, data);
    case TRK_SCRIPT:                    /* 0040f937 */
        if (prm != PRM_SCRIPTNOTIFY) return DMUS_E_SET_UNSUPPORTED;
        ((dm_scripttrack *)t->data)->errnotify = 1;
        return DM_OK;
    case TRK_TEMPO: {
        dm_tempotrack *T = t->data;
        if (prm == PRM_DISABLETEMPO) {
            if (T->setbyparam && !T->active) return DMUS_E_TYPE_DISABLED;
            T->setbyparam = 1; T->active = 0; return DM_OK;
        }
        if (prm == PRM_ENABLETEMPO) {
            if (T->setbyparam && T->active) return DMUS_E_TYPE_DISABLED;
            T->setbyparam = 1; T->active = 1; return DM_OK;
        }
        if (prm != PRM_TEMPO) return DMUS_E_SET_UNSUPPORTED;
        if (!T->active) return DMUS_E_TYPE_DISABLED;
        if (!data) return DM_E_POINTER;
        tempoparam tp;
        memcpy(&tp, data, sizeof(tp));      /* (an application's DMUS_TEMPO_PARAM may be only 4-byte aligned) */
        int i = 0;
        while (i < T->n && T->items[i].mt < mt) i++;
        if (i < T->n && T->items[i].mt == mt) T->items[i].tempo = tp.tempo;
        else {
            dm_tempoitem *n = realloc(T->items, (T->n + 1) * sizeof(*n));
            if (!n) return DM_E_OUTOFMEMORY;
            memmove(n + i + 1, n + i, (T->n - i) * sizeof(*n));
            n[i].mt = mt; n[i].tempo = tp.tempo;
            T->items = n; T->n++;
        }
        T->version++;
        return DM_OK;
    }
    case TRK_TIMESIG: {
        dm_tstrack *T = t->data;
        if (prm == PRM_ENABLETIMESIG) {
            if (T->setbyparam && T->active) return DMUS_E_TYPE_DISABLED;
            T->setbyparam = 1; T->active = 1; return DM_OK;
        }
        if (prm == PRM_DISABLETIMESIG) {
            if (T->setbyparam && !T->active) return DMUS_E_TYPE_DISABLED;
            T->setbyparam = 1; T->active = 0; return DM_OK;
        }
        return DMUS_E_SET_UNSUPPORTED;
    }
    case TRK_BAND: return bandtrack_setparam(t->data, prm, mt, data);
    case TRK_WAVE: return wavetrack_setparam(t->data, prm, data);
    case TRK_SEQ: case TRK_SYSEX: return DM_E_NOTIMPL;     /* 7732465d */
    case TRK_CHORD: case TRK_COMMAND: case TRK_MUTE: case TRK_STYLE: case TRK_MOTIF: case TRK_PATTERN:
    case TRK_CHORDMAP: case TRK_SIGNPOST: return sty_setparam(t, prm, mt, data);
    }
    return DMUS_E_SET_UNSUPPORTED;
}

int dm_track_setparam(dm_track *t, int prm, mtime_t mt, void *data) { return track_setparam(t, prm, mt, data); }

/* 77312290: the segment's SetParam on the index-th supporting track in the group, or on all of them
 * (DM_SEG_ALLTRACKS); the last track's result */
int dm_segment_setparam(dm_segment *s, int prm, uint32_t group, uint32_t index, mtime_t mt, void *data)
{
    int hr = DMUS_E_TRACK_NOT_FOUND;
    uint32_t last = index, i = index == DM_SEG_ALLTRACKS ? 0 : index;
    for (dm_segtrack *t; (t = seg_findtrack(s, NULL, prm, group, i, 1)); ) {
        hr = track_setparam(t->t, prm, mt, data);
        if (++i > last) break;
    }
    return hr;
}

/* 77306fbf: the performance's SetParam goes to the primary segment playing at mt, in that segment's time */
int dm_perf_setparam(dm_perf *pf, int prm, uint32_t group, uint32_t index, mtime_t mt, void *data)
{
    dm_segstate *ss = primary_at(pf, mt);
    if (!ss) return DMUS_E_NOT_FOUND;
    mtime_t off; uint32_t loops;
    ss_fold(ss, &mt, &off, &loops);
    return dm_segment_setparam(ss->seg, prm, group, index, mt, data);
}

int dm_segment_download(dm_perf *pf, dm_segment *seg) { return dm_segment_download_ap(pf, seg, NULL); }

/* ------------------------------------------------------------------ dispatch */
/* a state's entry joins (or leaves) its track's list of states playing it */
static void track_link(dm_perf *pf, dm_segstate *ss, sstrack *e, uint32_t flags)
{
    e->pf = pf; e->ss = ss; e->segflags = flags;
    if (e->linked) return;
    e->unext = e->t->users;
    e->t->users = e;
    e->linked = 1;
}
static void track_unlink(sstrack *e)
{
    if (!e->linked) return;
    for (sstrack **p = (sstrack **)&e->t->users; *p; p = &(*p)->unext)
        if (*p == e) { *p = e->unext; break; }
    e->unext = NULL;
    e->linked = 0;
}

/* script Inits put off (track_initplay_state), run by script_drain once no piece is under way (pf->ssplaying) */
typedef struct pinit { struct pinit *next; dm_segstate *ss; dm_track *t; uint32_t vid; } pinit;
static void ss_unref(dm_segstate *ss);
static void script_defer(dm_perf *pf, dm_segstate *ss, dm_track *t, uint32_t vid)
{
    pinit *x = calloc(1, sizeof(*x));
    if (!x) { pf->inits++; pf->tops.script_init(pf->tctx, ss, t, vid); return; }    /* (no memory: now, as before) */
    x->ss = ss; ss->refs++;
    x->t = t; dm_track_addref(t);
    x->vid = vid;
    pinit **p = &pf->pinit;             /* (in the order they were made) */
    while (*p) p = &(*p)->next;
    *p = x;
}
static void script_drain(dm_perf *pf)
{
    pinit *x;
    while (!pf->ssplaying && (x = pf->pinit)) {
        pf->pinit = x->next;
        int live = 0;                   /* (not if it ended: its entry left the track's users, as track_replace) */
        for (sstrack *e = x->t->users; e && !live; e = e->unext) live = e->ss == x->ss && e->pf == pf;
        if (live && pf->tops.script_init) { pf->inits++; pf->tops.script_init(pf->tctx, x->ss, x->t, x->vid); }
        ss_unref(x->ss);
        dm_track_release(x->t);
        free(x);
    }
}

static void track_initplay_state(dm_perf *pf, dm_segstate *ss, sstrack *e, uint32_t flags, int noscript);
static void track_initplay(dm_perf *pf, dm_segstate *ss, sstrack *e, uint32_t flags)
{
    track_link(pf, ss, e, flags);
    track_initplay_state(pf, ss, e, flags, 0);
}
static void track_initplay_state(dm_perf *pf, dm_segstate *ss, sstrack *e, uint32_t flags, int noscript)
{
    switch (e->t->kind) {
    case TRK_SEQ: {
        const dm_seqtrack *T = e->t->data;
        seqstate *S = calloc(1, sizeof(*S));
        if (!S) break;
        S->nparts = T->nparts;
        S->ev = malloc((T->nparts + 1) * sizeof(int)); S->cv = malloc((T->nparts + 1) * sizeof(int));
        if (!S->ev || !S->cv) { free(S->ev); free(S->cv); free(S); break; }
        for (int i = 0; i < T->nparts; i++) S->ev[i] = S->cv[i] = -1;
        S->beatlen = 0x300; S->measlen = 0xc00; S->gridlen = 0xc0;
        S->groupbits = e->group;
        e->state = S;
        break;
    }
    case TRK_TEMPO: {
        const dm_tempotrack *T = e->t->data;
        tempostate *S = calloc(1, sizeof(*S));
        if (!S) break;
        S->cur = T->n ? 0 : -1; S->version = T->version;
        S->active = T->setbyparam ? T->active : ((flags & SEGF_CONTROL) || !(flags & SEGF_SECONDARY));
        e->state = S;
        break;
    }
    case TRK_TIMESIG: {
        const dm_tstrack *T = e->t->data;
        tsstate *S = calloc(1, sizeof(*S));
        if (!S) break;
        S->cur = T->n ? 0 : -1; S->beat = 4; S->bpm = 4;
        S->active = T->setbyparam ? T->active : (flags & (SEGF_SECONDARY | SEGF_CONTROL)) == 0;
        e->state = S;
        break;
    }
    case TRK_SYSEX: {
        sysexstate *S = calloc(1, sizeof(*S));
        if (!S) break;
        S->cur = -1;
        S->validate = ((dm_sysextrack *)e->t->data)->validate;
        e->state = S;
        break;
    }
    case TRK_WAVE: wt_initplay(pf, ss, e); break;
    case TRK_STYLE: stytrack_initplay(pf, ss, e, flags); break;
    case TRK_MOTIF: motiftrack_initplay(pf, ss, e, flags); break;
    case TRK_PATTERN: patterntrack_initplay(pf, ss, e, flags); break;
    case TRK_SIGNPOST: dm_perf_srand(pf); break;     /* 7728aac2: a composer for recomposing (its constructor seeds the
                                                     * rand() of the thread playing) */
    case TRK_LYRICS: case TRK_SEGTRIG: {     /* 773105a3 / 773233cf (the state's audiopath, 7731ebd7) */
        evstate *S = calloc(1, sizeof(*S));
        if (!S) break;
        /* (a reference, as the wave track's: a track the application plays itself outlives its state's path) */
        if (e->t->kind == TRK_SEGTRIG && (S->ap = ss->audiopath)) dm_audiopath_addref(S->ap);
        e->state = S;
        break;
    }
    case TRK_SCRIPT: {                      /* 0040fb32 */
        evstate *S = calloc(1, sizeof(*S));
        if (!S) break;
        e->state = S;
        if (!noscript && pf->tops.script_init) {
            /* (with fixes: a state made in the middle of another's play pass - a segment trigger track's - whose
             * script Init lets the lock go: put off until that piece is over (script_drain, before any state plays
             * on), as another thread may change the states while the lock is let go.  Where it runs, the state being
             * advanced and the next in its list are held and looked for again after: ss_advance, ss_advance_list) */
            if ((pf->fixes & DM_FIX_GUARDS) && pf->ssplaying && ss && pf->tops.script_blocks &&
                pf->tops.script_blocks(pf->tctx, e->t))
                script_defer(pf, ss, e->t, e->vid);
            else { pf->inits++; pf->tops.script_init(pf->tctx, ss, e->t, e->vid); }
        }
        break;
    }
    case TRK_PARAMCTL: {                    /* 77322dc4 */
        const dm_paramtrack *T = e->t->data;
        pcstate *S = calloc(1, sizeof(*S));
        if (!S) break;
        if (pc_init(pf, ss, T, S) < 0) { free(S); break; }
        S->gen = T->gen;
        e->state = S;
        break;
    }
    case TRK_BAND: {
        dm_bandtrack *T = e->t->data;
        bandstate *S = calloc(1, sizeof(*S));
        if (!S) break;
        S->vid = e->vid;
        e->state = S;
        if (!T->lockautodl) T->autodl = pf->autodl;
        if (T->autodl) bandtrack_download(pf, T, 0);
        break;
    }
    }
}


/* ------------------------------------------------------------------ lyrics and segment trigger tracks */
/* their state (77310660 / 77310208): the track's generation it last looked at, the next event, and the segment
 * trigger track's the state's audiopath */

/* 77310660 with 77321522: each lyric with a logical time in [start, end) as a DMUS_LYRIC_PMSG at its physical time
 * (through the state's graph); from the first one at or after start when the track changed or on a seek, loop or
 * flush; DMUS_S_END after the last */
static int lyrics_play(dm_perf *pf, dm_segstate *ss, sstrack *e, mtime_t start, mtime_t end, mtime_t off, uint32_t flags)
{
    dm_lyricstrack *T = e->t->data;
    evstate *S = e->state;
    if (!S) return DM_OK;
    if (flags & TF_PLAY_OFF) return DM_OK;
    dm_lyric *x = S->cur;
    if (S->gen != T->gen || (flags & (TF_SEEK | TF_LOOP | TF_FLUSH))) {
        for (x = T->items; x && x->logical < start; x = x->next) {}
        S->gen = T->gen;
    }
    for (; x; x = x->next) {
        if (x->logical < start) continue;
        if (end <= x->logical) break;
        uint32_t bytes = (x->len + 1) * 2;
        dm_pmsg *m = pm_alloc(pf, 0x40 + x->len * 2);
        if (!m) continue;
        m->sx_data = malloc(bytes);
        if (m->sx_data) { memcpy(m->sx_data, x->text, bytes); m->sx_len = bytes; }
        tstamp(pf, m, x->physical, off, x->timing | PF_MUSICTIME);
        m->vpch = e->vid; m->type = PT_LYRIC; m->group = 0xffffffff;
        stamp_send(pf, ss, m);
    }
    S->cur = x;
    return x ? DM_OK : DMUS_S_END;
}

/* 0040fe11 with 0040fbe9: each event with a logical time in [start, end) as a message to the track's tool at its
 * physical time (which calls the routine); none on a flush */
static int script_play(dm_perf *pf, dm_segstate *ss, sstrack *e, mtime_t start, mtime_t end, mtime_t off, uint32_t flags)
{
    dm_scripttrack *T = e->t->data;
    evstate *S = e->state;
    if (!S) return DM_OK;
    if (flags & TF_PLAY_OFF) return DM_OK;
    dm_scriptev *x = S->cur;
    if (S->gen != T->gen || (flags & (TF_SEEK | TF_LOOP | TF_FLUSH))) {
        for (x = T->items; x && x->logical < start; x = x->next) {}
        S->gen = T->gen;
    }
    if (!(flags & TF_FLUSH))
        for (; x; x = x->next) {
            if (x->logical < start) continue;
            if (end <= x->logical) break;
            if (pf->tops.script_event) pf->tops.script_event(pf->tctx, ss, e->t, x, off, e->vid);
        }
    S->cur = x;
    return x ? DM_OK : DMUS_S_END;
}

/* 77310208 with 77323295: each event with a logical time in [start, end) plays its segment at its physical time,
 * with its flags, on the state's audiopath (a failure ignored) */
static int segtrig_play(dm_perf *pf, dm_segstate *ss, sstrack *e, mtime_t start, mtime_t end, mtime_t off, uint32_t flags)
{
    dm_segtrigtrack *T = e->t->data;
    evstate *S = e->state;
    if (!S) return DM_OK;
    if (flags & TF_PLAY_OFF) return DM_OK;
    dm_segtrig *x = S->cur;
    if (S->gen != T->gen || (flags & (TF_SEEK | TF_LOOP | TF_FLUSH))) {
        for (x = T->items; x && x->logical < start; x = x->next) {}
        S->gen = T->gen;
    }
    /* (773102cc: a span played again after a flush doesn't start its segments again) */
    if (flags & TF_FLUSH) { S->cur = x; return x ? DM_OK : DMUS_S_END; }     /* (the cursor where the seek left it) */
    for (; x; x = x->next) {
        if (x->logical < start) continue;
        if (end <= x->logical) break;
        /* (773232b4: in clock time at its ms after the offset, as a reference time) */
        if (x->seg && pf->clk)
            perf_play(pf, x->seg, x->playflags | SEGF_REFTIME, (int64_t)(int32_t)((uint32_t)x->physical * 10000u) + pf->clkoff, S->ap, NULL);
        else if (x->seg) perf_play(pf, x->seg, x->playflags, (int64_t)(x->physical + off), S->ap, NULL);
    }
    S->cur = x;
    return x ? DM_OK : DMUS_S_END;
}

/* 77323380: a parameter set on the track goes to every event's segment (all its tracks, at the time in it), ten
 * deep at most (a segment that triggers itself); always S_OK */
static int segtrig_setparam(dm_track *t, int prm, mtime_t mt, void *data)
{
    dm_segtrigtrack *T = t->data;
    if (T->depth >= 10) return DM_OK;
    T->depth++;
    for (dm_segtrig *x = T->items; x; x = x->next)
        if (x->seg) dm_segment_setparam(x->seg, prm, 0xffffffff, DM_SEG_ALLTRACKS, mt - x->physical, data);
    T->depth--;
    return DM_OK;
}


/* ------------------------------------------------------------------ the parameter control track (dmime 77310eae)
 * Its state: each object's IMediaParams (from the state's path, InitPlay 77322b08), and for each parameter the next
 * curve, whether it sent one, the start of the last one sent and the starts of all of them. */
static const dm_guid PC_TIME_MUSIC = { 0x0574c49d, 0x5b04, 0x4b15, { 0xa5, 0x42, 0xae, 0x28, 0x20, 0x30, 0x11, 0x7b } };
static const dm_guid PC_TIME_REFERENCE = { 0x93ad712b, 0xdaa0, 0x4ffe, { 0xbc, 0x81, 0xb0, 0xce, 0x50, 0x0f, 0xcd, 0xd9 } };

static void pc_free_params(pcstate *S)
{
    for (int i = 0; S->ps && i < S->nps; i++)
        for (pcsent *x = S->ps[i].times, *nx; x; x = nx) { nx = x->next; free(x); }
    free(S->ps);
    S->ps = NULL;
}
/* 77322b08: the objects found again (a time format the object refuses counts as not found) */
static int pc_init(dm_perf *pf, dm_segstate *ss, const dm_paramtrack *T, pcstate *S)
{
    if (S->mp) {
        /* (the original lets the references it held go unreleased) */
        for (int i = 0; i < S->nmp; i++) if (S->mp[i] && pf->tops.mp_release) pf->tops.mp_release(pf->tctx, S->mp[i]);
        free(S->mp);
        S->mp = NULL;
    }
    pc_free_params(S);
    S->mp = calloc(T->nobj ? T->nobj : 1, sizeof(void *));
    S->ps = calloc(T->nparam ? T->nparam : 1, sizeof(pcpstate));
    S->nmp = S->nps = 0;
    if (!S->mp || !S->ps) { free(S->mp); free(S->ps); S->mp = NULL; S->ps = NULL; return DM_E_OUTOFMEMORY; }
    S->nmp = T->nobj; S->nps = T->nparam;
    int k = 0;
    for (const dm_pcobj *o = T->objs; o; o = o->next, k++)
        if (pf->tops.mp_get)
            S->mp[k] = pf->tops.mp_get(pf->tctx, ss, o->pch, o->stage, o->buffer, &o->obj, o->index, &o->fmt,
                                       !memcmp(&o->fmt, &PC_TIME_MUSIC, sizeof(dm_guid)) ? 768 : 0);
    return DM_OK;
}
/* 7732214e: a curve's time for the object: music time, or reference time for the reference time format. Playing
 * in clock time the curve's time is ms after the clock-time offset (a 64-bit multiply here), made music time for
 * an object that wants that */
static int64_t pc_time(dm_perf *pf, int32_t t, mtime_t off, int isref)
{
    if (pf->clk) {
        const int64_t x = (int64_t)t * 10000 + pf->clkoff;
        return isref ? x : (int64_t)R2M(pf, x);
    }
    int64_t x = (int64_t)t + (int64_t)off;
    return isref ? M2R(pf, (mtime_t)(int32_t)x) : x;
}
/* 7732242d: a curve as an envelope segment (AddEnvelope), its start kept */
static int pc_add(dm_perf *pf, void *mp, const dm_pcparam *q, pcpstate *P, const dm_pccurve *c, mtime_t off, int isref)
{
    int64_t a = pc_time(pf, c->start, off, isref), b = pc_time(pf, c->end, off, isref);
    int hr = pf->tops.mp_add ? pf->tops.mp_add(pf->tctx, mp, q->index, a, b, c->v0, c->v1, c->curve, c->flags) : DM_E_FAIL;
    if (hr < 0) return hr;
    P->last = a;
    pcsent *x = malloc(sizeof(*x));
    if (x) { x->t = a; x->next = P->times; P->times = x; }
    P->sent = 1;
    return hr;
}
/* 773224fa: on a seek, the curve before the new position: what is left of it from where it is now (linear, whatever
 * its shape), or, once over, a jump to its end value (not on a loop) */
static int pc_catchup(dm_perf *pf, void *mp, const dm_pcparam *q, pcpstate *P, const dm_pccurve *prev, mtime_t start,
                      mtime_t off, int isref, uint32_t flags)
{
    dm_pccurve c = *prev;
    c.start = (int32_t)start;
    if ((int32_t)start < c.end) {
        if (c.curve != 1) {
            long double x = (long double)(int32_t)((int32_t)start - prev->start) / (long double)(int32_t)(prev->end - prev->start);
            if (c.curve == 4) x = x * x;
            else if (c.curve == 8) x = sqrtl(x);
            else if (c.curve == 0x10) x = (sinl(x * (long double)3.1415926535 - (long double)1.57079632675) + 1.0L) * 0.5L;
            c.v0 = (float)(((long double)prev->v1 - (long double)prev->v0) * x + (long double)prev->v0);
            c.curve = 2;
        }
    } else {
        if (flags & TF_LOOP) return DM_OK;
        c.end = (int32_t)start;
        c.curve = 1;
    }
    return pc_add(pf, mp, q, P, &c, off, isref);
}
/* 77322fa6 (playing in music time): each parameter's curves starting in [start, end) sent to the object; on a seek,
 * a loop, the start or a flush (or once the track changed) from the first curve at or after start, with what is left
 * of the one before; DMUS_S_END once no curves are left */
static int paramctl_play(dm_perf *pf, dm_segstate *ss, sstrack *e, mtime_t start, mtime_t end, mtime_t off, uint32_t flags)
{
    dm_paramtrack *T = e->t->data;
    pcstate *S = e->state;
    if (!S) return DM_OK;
    if (flags & TF_PLAY_OFF) return DM_OK;
    if (S->gen != T->gen) {
        int hr = pc_init(pf, ss, T, S);
        if (hr < 0) return hr;
    }
    int more = 0, k = 0, pi = 0;
    for (const dm_pcobj *o = T->objs; o && k < T->nobj; o = o->next, k++) {
        void *mp = S->mp[k];
        int isref = !memcmp(&o->fmt, &PC_TIME_REFERENCE, sizeof(dm_guid));
        if (!isref && memcmp(&o->fmt, &PC_TIME_MUSIC, sizeof(dm_guid))) continue;
        for (const dm_pcparam *q = o->params; q && pi < T->nparam; q = q->next, pi++) {
            pcpstate *P = &S->ps[pi];
            if (S->gen != T->gen || (flags & (TF_SEEK | TF_LOOP | TF_START | TF_FLUSH))) {
                P->cur = 0;
                while (P->cur < q->n && q->c[P->cur].start < start) P->cur++;
                if (mp && P->cur > 0) pc_catchup(pf, mp, q, P, &q->c[P->cur - 1], start, off, isref, flags);
            }
            for (; P->cur < q->n; P->cur++) {
                const dm_pccurve *c = &q->c[P->cur];
                if (c->start >= start) {
                    if (c->start >= end) break;
                    if (mp) pc_add(pf, mp, q, P, c, off, isref);
                }
            }
            if (P->cur < q->n) more = 1;
        }
    }
    S->gen = T->gen;
    return more ? DM_OK : DMUS_S_END;
}
/* 77322eaf EndPlay: for each parameter that was sent curves, the envelope segments over before the last one's start
 * flushed (the original counts the parameters from 0 again for each object, so an object past the first is looked
 * at with the first one's states); the objects let go */
static void paramctl_endplay(dm_perf *pf, sstrack *e)
{
    dm_paramtrack *T = e->t->data;
    pcstate *S = e->state;
    if (!S) return;
    int k = 0;
    if (!S->flushed && S->mp)
        for (const dm_pcobj *o = T->objs; o && k < T->nobj && k < S->nmp; o = o->next, k++) {
            void *mp = S->mp[k];
            if (!mp) continue;
            int j = 0;
            for (const dm_pcparam *q = o->params; q && j < T->nparam && j < S->nps; q = q->next, j++)
                if (S->ps[j].sent && pf->tops.mp_flush) pf->tops.mp_flush(pf->tctx, mp, q->index, INT64_MIN, S->ps[j].last);
            if (pf->tops.mp_release) pf->tops.mp_release(pf->tctx, mp);
            S->mp[k] = NULL;
        }
    for (int i = 0; S->mp && i < S->nmp; i++) if (S->mp[i] && pf->tops.mp_release) pf->tops.mp_release(pf->tctx, S->mp[i]);
    free(S->mp);
    pc_free_params(S);
    free(S);
    e->state = NULL;
}

/* 773222ee: the state stopped at rt (called from its abort, 77315936): for each parameter that was sent curves, the
 * envelope segments over before rt flushed (to the start of the last one sent before rt) and every one from rt
 * on; the objects let go, and EndPlay has nothing left to flush. (The parameters counted from 0 again for each
 * object, as in EndPlay.) */
static void paramctl_abort(dm_perf *pf, sstrack *e, int64_t rt)
{
    dm_paramtrack *T = e->t->data;
    pcstate *S = e->state;
    if (!S || !S->mp) return;
    int k = 0;
    for (const dm_pcobj *o = T->objs; o && k < S->nmp; o = o->next, k++) {
        void *mp = S->mp[k];
        if (!mp) continue;
        int j = 0;
        for (const dm_pcparam *q = o->params; q && j < S->nps; q = q->next, j++) {
            const pcpstate *P = &S->ps[j];
            if (!P->sent || !pf->tops.mp_flush) continue;
            if (P->last < rt) { pf->tops.mp_flush(pf->tctx, mp, q->index, INT64_MIN, P->last); continue; }
            const pcsent *x = P->times;
            while (x && !(x->t < rt)) x = x->next;
            if (x && pf->tops.mp_flush(pf->tctx, mp, q->index, INT64_MIN, x->t) < 0) continue;
            pf->tops.mp_flush(pf->tctx, mp, q->index, rt, INT64_MAX);
        }
        if (pf->tops.mp_release) pf->tops.mp_release(pf->tctx, mp);
        S->mp[k] = NULL;
    }
    S->flushed = 1;
}

static void track_endplay_state(dm_perf *pf, sstrack *e);
static void track_endplay(dm_perf *pf, sstrack *e)
{
    track_unlink(e);
    track_endplay_state(pf, e);
}
static void track_endplay_state(dm_perf *pf, sstrack *e)
{
    if (e->t->kind == TRK_PARAMCTL) { paramctl_endplay(pf, e); return; }
    if (e->t->kind == TRK_WAVE) { wt_endplay(pf, e); return; }
    if (e->t->kind == TRK_STYLE || e->t->kind == TRK_MOTIF || e->t->kind == TRK_PATTERN) { stytrack_endplay(e); return; }
    if (e->t->kind == TRK_SEQ && e->state) { free(((seqstate *)e->state)->ev); free(((seqstate *)e->state)->cv); }
    if (e->t->kind == TRK_BAND && e->state && ((dm_bandtrack *)e->t->data)->autodl) bandtrack_download(pf, e->t->data, 1);
    if (e->t->kind == TRK_SEGTRIG && e->state && ((evstate *)e->state)->ap) dm_audiopath_release(((evstate *)e->state)->ap);
    free(e->state);
    e->state = NULL;
}

static int track_play(dm_perf *pf, dm_segstate *ss, sstrack *e, mtime_t start, mtime_t end, mtime_t off, uint32_t flags)
{
    if (e->reseek) { e->reseek = 0; flags |= TF_SEEK | TF_START; }   /* (started again on the track's new data) */
    switch (e->t->kind) {
    case TRK_SEQ: return seq_play(pf, ss, e, start, end, off, flags);
    case TRK_TEMPO: return tempo_play(pf, ss, e, start, end, off, flags);
    case TRK_TIMESIG: return ts_play(pf, ss, e, start, end, off, flags);
    case TRK_BAND: return band_play(pf, ss, e, start, end, off, flags);
    case TRK_SYSEX: return sysex_play(pf, ss, e, start, end, off, flags);
    case TRK_WAVE: return wt_play(pf, ss, e, start, end, off, flags, 0);
    case TRK_LYRICS: return lyrics_play(pf, ss, e, start, end, off, flags);
    case TRK_SCRIPT: return script_play(pf, ss, e, start, end, off, flags);
    case TRK_SEGTRIG: return segtrig_play(pf, ss, e, start, end, off, flags);
    case TRK_PARAMCTL: return paramctl_play(pf, ss, e, start, end, off, flags);
    case TRK_CHORD: case TRK_COMMAND: case TRK_MUTE: case TRK_STYLE: case TRK_MOTIF: case TRK_PATTERN:
    case TRK_CHORDMAP: case TRK_SIGNPOST: return sty_play(pf, ss, e, start, end, off, flags);
    }
    return DM_OK;
}

/* PlayEx with DMUS_TRACKF_CLOCK. The wave track keeps its items in 100 ns. dmime's other tracks with an
 * IDirectMusicTrack8 (tempo 7731c75c, sequence 7731a6cd, sysex 7731b8e7, and 77324096 for lyrics, segment trigger
 * and parameter control) divide the three times by 10000 and play as ever on what are then milliseconds, their
 * items' times taken as milliseconds too, and stamp each message in reference time after the offset (tstamp).
 * -1: not a track that plays in clock time here (the time signature and marker tracks have no PlayEx; the band,
 * script and style tracks are other DLLs', not looked at). */
/* whether dmime's class for the kind has an IDirectMusicTrack8 (the time signature and marker tracks don't): the
 * segment state's GetParam asks such a track in clock time when it is set to play so (77315bc6) */
static int track_has8(int kind) { return kind != TRK_TIMESIG && kind != TRK_MARKER && kind != TRK_OTHER; }
static int track_clock_kind(int kind)
{
    return kind == TRK_WAVE || kind == TRK_TEMPO || kind == TRK_SEQ || kind == TRK_SYSEX || kind == TRK_LYRICS ||
           kind == TRK_SEGTRIG || kind == TRK_PARAMCTL;
}
static int track_play_clock(dm_perf *pf, dm_segstate *ss, sstrack *e, rtime_t start, rtime_t end, rtime_t off, uint32_t flags)
{
    if (e->t->kind == TRK_WAVE) return wt_play(pf, ss, e, start, end, off, flags | TF_CLOCK, 1);
    const int oc = pf->clk;         /* (kept for a play inside it: an effect's AddEnvelope calling PlayEx) */
    const rtime_t oo = pf->clkoff;
    pf->clk = 1; pf->clkoff = off;
    int r = track_play(pf, ss, e, (mtime_t)(start / 10000), (mtime_t)(end / 10000), (mtime_t)(off / 10000), flags & ~(uint32_t)TF_CLOCK);
    pf->clk = oc; pf->clkoff = oo;
    return r;
}

int dm_track_clock_kind(int kind) { return track_clock_kind(kind); }
int dm_track_has8(int kind) { return track_has8(kind); }

/* ------------------------------------------------------------------ a track played by the application itself
 * (IDirectMusicTrack::InitPlay / Play / PlayEx / EndPlay on a state of its choosing): the track's state as a segment
 * state keeps it, for a track the state's segment does not have (no group: every bit).
 * reAL: the state is on its performance's list and holds the segment state (a Load of the track moves the state to
 * the new data with both); when the performance closes down, the state ends there and lets go of both, so an EndPlay
 * after that only frees it. */
void *dm_track_direct_init(dm_perf *pf, dm_segstate *ss, dm_track *t, uint32_t segflags, uint32_t id, int *hr)
{
    *hr = DM_OK;
    sstrack *e = calloc(1, sizeof(*e));
    if (!e) return NULL;
    e->t = t; dm_track_addref(t);
    e->vid = id; e->group = 0xffffffff; e->cfg = 0x38;
    if (ss) ss->refs++;
    e->dnext = pf->direct; pf->direct = e;
    const int was = pf->apprand;
    pf->apprand = 1;                    /* (all on the application's thread: its rand()) */
    if (t->kind == TRK_WAVE) { track_link(pf, ss, e, segflags); *hr = wt_initplay(pf, ss, e); }
    else track_initplay(pf, ss, e, segflags);
    pf->apprand = was;
    return e;
}
/* the state ended on its performance and off the list; the segment state let go of */
static void direct_end_state(dm_perf *pf, sstrack *e)
{
    for (sstrack **p = &pf->direct; *p; p = &(*p)->dnext) if (*p == e) { *p = e->dnext; break; }
    e->dnext = NULL;
    const int was = pf->apprand;
    pf->apprand = 1;
    track_endplay(pf, e);
    pf->apprand = was;
    if (e->ss) ss_unref(e->ss);
    e->ss = NULL; e->pf = NULL;
}
static void direct_end_all(dm_perf *pf)
{
    while (pf->direct) direct_end_state(pf, pf->direct);
}
int dm_track_direct_play(dm_perf *pf, dm_segstate *ss, void *d, dm_track *t, int64_t start, int64_t end, int64_t off,
                         uint32_t flags, int clock)
{
    sstrack tmp = { .t = t, .vid = 0, .group = 0xffffffff, .cfg = 0x38 };
    sstrack *e = d ? d : &tmp;
    if (d && !e->pf) return DM_OK;      /* (ended: its performance closed down) */
    dm_segstate *was = pf->ssplaying;
    const int inplay = pf->inplay, apprand = pf->apprand, clk = pf->clk;   /* (kept for a play it is inside) */
    pf->ssplaying = ss;
    pf->inplay = 1;
    pf->apprand = 1;
    pf->clk = 0;
    int r;
    if (clock && track_clock_kind(e->t->kind)) r = track_play_clock(pf, ss, e, start, end, off, flags);
    else r = track_play(pf, ss, e, (mtime_t)start, (mtime_t)end, (mtime_t)off, flags);
    pf->inplay = inplay;
    pf->apprand = apprand;
    pf->clk = clk;
    pf->ssplaying = was;
    if (!was) script_drain(pf);
    return r;
}
void dm_track_direct_end(void *d)
{
    sstrack *e = d;
    if (!e) return;
    if (e->pf) direct_end_state(e->pf, e);
    dm_track_release(e->t);
    free(e);
}
