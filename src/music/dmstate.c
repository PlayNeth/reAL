/* reDM: segment states, the transport thread, PlaySegment, Invalidate and Stop (included by dmperf.c). */

/* ------------------------------------------------------------------ segment-state lists */
static void list_push(dm_perf *pf, int k, dm_segstate *s) { s->lnext = pf->lists[k]; pf->lists[k] = s; }

static int list_unlink(dm_perf *pf, int k, dm_segstate *s)
{
    for (dm_segstate **p = &pf->lists[k]; *p; p = &(*p)->lnext)
        if (*p == s) { *p = s->lnext; s->lnext = NULL; return 1; }
    return 0;
}

static dm_segstate *list_last(dm_perf *pf, int k)
{
    dm_segstate *s = pf->lists[k];
    while (s && s->lnext) s = s->lnext;
    return s;
}

/* 7731941b: sorted by start (mtStart, or the rt start for REFTIME states); equal keys after existing ones */
static int64_t ss_key(const dm_segstate *s) { return (s->flags & SEGF_REFTIME) ? s->i64start : (int64_t)s->mtstart; }
static void list_insert(dm_perf *pf, int k, dm_segstate *s)
{
    dm_segstate *h = pf->lists[k];
    if (!h || ss_key(s) < ss_key(h)) { list_push(pf, k, s); return; }
    while (h->lnext && ss_key(h->lnext) <= ss_key(s)) h = h->lnext;
    s->lnext = h->lnext;
    h->lnext = s;
}

static int list_find(dm_perf *pf, dm_segstate *s)
{
    for (int k = 0; k < NLISTS; k++) for (dm_segstate *x = pf->lists[k]; x; x = x->lnext) if (x == s) return k;
    return -1;
}

/* ------------------------------------------------------------------ segment state objects */
static void ss_destroy(dm_segstate *ss)
{
    for (int i = 0; i < ss->ntr; i++) { track_endplay(ss->perf, &ss->tr[i]); dm_track_release(ss->tr[i].t); }
    free(ss->tr);
    dm_segment_release(ss->seg);
    if (ss->audiopath) dm_audiopath_release(ss->audiopath);
    graph_drop(ss->perf, ss->graph);
    graph_drop(ss->perf, ss->held);
    free(ss);
}

static void ss_unref(dm_segstate *ss) { if (--ss->refs <= 0) ss_destroy(ss); }

/* a track's Load replacing its data (dm_track_replace_hook, under the lock that guards the states): before, every
 * state playing the track ends its state on the old data; after, starts a new one on the new data that seeks to where
 * the state is on its next play.  A script track's Init can let the lock go (its engine may call back), so those run
 * once the list walk is over, each with its segment state held. */
static void track_replace(dm_track *t, int after)
{
    if (!after) {
        for (sstrack *e = t->users; e; e = e->unext) track_endplay_state(e->pf, e);
        return;
    }
    struct held { dm_segstate *ss; dm_perf *pf; uint32_t vid; } *held = NULL;
    int n = 0, nheld = 0;
    if (t->kind == TRK_SCRIPT) {
        for (sstrack *e = t->users; e; e = e->unext) n++;
        held = n ? malloc(n * sizeof(*held)) : NULL;
    }
    for (sstrack *e = t->users; e; e = e->unext) {
        track_initplay_state(e->pf, e->ss, e, e->segflags, 1);
        e->reseek = 1;
        if (held && e->pf && e->pf->tops.script_init && e->ss) {
            held[nheld].ss = e->ss; held[nheld].pf = e->pf; held[nheld].vid = e->vid;
            e->ss->refs++;
            nheld++;
        }
    }
    for (int i = 0; i < nheld; i++) {
        dm_perf *pf = held[i].pf;
        /* (not if it ended meanwhile: its entry left the track's users.  Not ss->tr: the bare state of a track the
         * application plays itself has none, and its track is still playing) */
        int live = 0;
        for (sstrack *e = t->users; e && !live; e = e->unext) live = e->ss == held[i].ss && e->pf == pf;
        if (live) pf->tops.script_init(pf->tctx, held[i].ss, t, held[i].vid);
        ss_unref(held[i].ss);
    }
    free(held);
}

/* 77316457: a finished state leaves the performance: its tracks, segment and audiopath go now (a later Stop on it,
 * or anything else, finds nothing to do); the application's reference keeps the empty object */
static void ss_shutdown(dm_segstate *ss)
{
    for (int i = 0; i < ss->ntr; i++) { track_endplay(ss->perf, &ss->tr[i]); dm_track_release(ss->tr[i].t); }
    if (ss->perf->tops.state_end) ss->perf->tops.state_end(ss->perf->tctx, ss);
    free(ss->tr); ss->tr = NULL; ss->ntr = 0;
    dm_segment_release(ss->seg); ss->seg = NULL;
    if (ss->audiopath) { dm_audiopath_release(ss->audiopath); ss->audiopath = NULL; }
    graph_drop(ss->perf, ss->held); ss->held = NULL;    /* (its own path goes as it leaves the performance) */
    ss_unref(ss);
}

/* CloseDown: every state leaves the performance now */
void dm_perf_end_states(dm_perf *pf)
{
    direct_end_all(pf);                 /* (reAL: the tracks the application plays itself, too) */
    while (pf->pinit) {                 /* (Inits put off: their states end here) */
        pinit *x = pf->pinit; pf->pinit = x->next;
        ss_unref(x->ss); dm_track_release(x->t); free(x);
    }
    for (int k = 0; k < NLISTS; k++)
        while (pf->lists[k]) { dm_segstate *s = pf->lists[k]; pf->lists[k] = s->lnext; s->lnext = NULL; ss_shutdown(s); }
}
void dm_segstate_release(dm_segstate *ss) { if (ss && !ss->released) { ss->released = 1; ss_unref(ss); } }
void dm_segstate_addref(dm_segstate *ss) { ss->refs++; }
/* the state Segment::InitPlay gives, for tracks the application plays on it: no segment, no audiopath, no graph,
 * so a message is stamped by the performance and a track asking for the segment finds none, as dmime's */
dm_segstate *dm_segstate_bare(dm_perf *pf, void *wrapper)
{
    dm_segstate *ss = calloc(1, sizeof(*ss));
    if (!ss) return NULL;
    ss->refs = 1; ss->perf = pf; ss->wrapper = wrapper;
    return ss;
}
void dm_segstate_unref(dm_segstate *ss) { ss_unref(ss); }
void **dm_segstate_wrapper(dm_segstate *ss) { return &ss->wrapper; }
dm_segment *dm_segstate_segment(dm_segstate *ss) { return ss->seg; }

int dm_segstate_start_time(dm_segstate *ss, mtime_t *mt) { *mt = ss->mtstart; return DM_OK; }
mtime_t dm_segstate_seek(dm_segstate *ss) { return ss->segpos; }           /* GetSeek 77315f67 (+0x6c) */
uint32_t dm_segstate_repeats(dm_segstate *ss) { return ss->repeats; }       /* GetRepeats 773159da (+0x44) */
mtime_t dm_segstate_offset(dm_segstate *ss) { return ss->mtoffset; }        /* (+0x60) */
mtime_t dm_segstate_start_point(dm_segstate *ss) { return ss->startpoint; }   /* GetStartPoint 77315e8c (+0x70) */

/* GetSegmentState 77304d68 / 77304c92: the primary segment state playing at music time t (primary_at, the same
 * function of the original's: a playing one that has t inside it, else a finished one whose span [start, last] has
 * t, else a queued one that has t inside it) */
dm_segstate *dm_perf_get_segstate(dm_perf *pf, mtime_t t) { return primary_at(pf, t); }

/* 77312e8c: a clock time from the segment's start as ticks, by the segment's own tempo track (120 without one).
 * (As dmime: each stretch between tempo changes is taken at the tempo before it, the first at 120.) */
static mtime_t seg_r2m(dm_perf *pf, dm_segment *seg, rtime_t rt)
{
    privtempo rec = { 120.0, 0, 0, 0 };
    double tempo = 120.0;
    mtime_t mt = 0, next = 0;
    rtime_t done = 0;
    while (seg_getparam(seg, PRM_PRIVTEMPO, 0xffffffff, 0, mt, &next, &rec) == DM_OK) {
        const rtime_t to = ftol(FDIV(pf, ((int64_t)next * 600000000 + 384) / 768, tempo)) + done;    /* 77312d4c */
        tempo = rec.tempo;
        if (rec.last || to >= rt) break;
        done = to; mt += next;
    }
    return (mtime_t)((ftol(FMUL(pf, (rt - done) * 768, tempo)) + 300000000) / 600000000) + mt;       /* 77312d95 */
}

/* 77312ddc: the other way, ticks from the segment's start as a clock time (each stretch at its own tempo) */
static rtime_t seg_m2r(dm_perf *pf, dm_segment *seg, mtime_t mt)
{
    privtempo rec = { 120.0, 0, 0, 0 };
    double tempo = 120.0;
    mtime_t pos = 0, next = 0;
    rtime_t done = 0;
    while (seg_getparam(seg, PRM_PRIVTEMPO, 0xffffffff, 0, pos, &next, &rec) == DM_OK) {
        tempo = rec.tempo;
        if (rec.last || pos + next >= mt) break;
        done += ftol(FDIV(pf, ((int64_t)next * 600000000 + 384) / 768, tempo));
        pos += next;
    }
    return ftol(FDIV(pf, ((int64_t)(mt - pos) * 600000000 + 384) / 768, tempo)) + done;
}

/* 77311cea + 77315351 */
static dm_segstate *ss_create(dm_perf *pf, dm_segment *seg, uint32_t flags, dm_audiopath *ap)
{
    dm_segstate *ss = calloc(1, sizeof(*ss));
    if (!ss) return NULL;
    ss->tr = calloc(seg->ntracks ? seg->ntracks : 1, sizeof(*ss->tr));
    if (!ss->tr) { free(ss); return NULL; }
    ss->refs = 1;
    ss->perf = pf; ss->seg = seg; __sync_add_and_fetch(&seg->refs, 1);
    ss->version = seg->dxver;
    ss->trackflags = TF_SEEK | TF_START; ss->mtstart = -1; ss->i64start = -1; ss->canstop = 1;
    ss->ntr = seg->ntracks;
    for (int i = 0; i < seg->ntracks; i++) {
        ss->tr[i].t = seg->tracks[i].t; dm_track_addref(ss->tr[i].t);
        ss->tr[i].cfg = seg->tracks[i].config; ss->tr[i].group = seg->tracks[i].group;
    }
    ss->loopstart = seg->loopstart; ss->loopend = seg->loopend; ss->repeats = seg->repeats; ss->length = seg->length;
    ss->startpoint = seg->playstart; ss->rtlength = seg->rtlength; ss->rtloopstart = seg->rtloopstart;
    ss->rtloopend = seg->rtloopend; ss->segflags = seg->ioflags; ss->rtstartpoint = seg->rtplaystart;
    /* 773153e0: a segment with a length in clock time (a WAV's, or a file's whose header has one) has its length,
     * start and loop from its clock-time ones, whatever SetLength, SetStartPoint and SetLoopPoints set */
    if (ss->rtlength) {
        ss->length = seg_r2m(pf, seg, ss->rtlength); ss->startpoint = seg_r2m(pf, seg, ss->rtstartpoint);
        ss->loopstart = seg_r2m(pf, seg, ss->rtloopstart); ss->loopend = seg_r2m(pf, seg, ss->rtloopend);
    }
    if (ss->segflags & 2) {     /* 77315437: a segment in clock time (DMUS_SEGIOF_CLOCKTIME): its loop is checked in it */
        ss->startpoint = 0;
        if (ss->repeats) {
            if (!ss->rtloopend) ss->rtloopend = ss->rtlength;
            if (ss->rtlength < ss->rtloopend) ss->rtlength = ss->rtloopend;
            if (ss->rtloopstart < ss->rtloopend) {
                const int64_t max = (0x03ffffffffffffffll - ss->rtlength) / (ss->rtloopend - ss->rtloopstart);
                if (max < 0 || (max <= 0xffffffffll && (uint32_t)max < ss->repeats)) ss->repeats = (uint32_t)max;
            } else ss->repeats = 0;
            if (ss->rtloopend <= ss->rtstartpoint) { ss->rtloopstart = ss->rtloopend = 0; ss->repeats = 0; }
            /* (a loop of a few 100 ns, repeated: the transport goes round once for every pass, each with its
             * waves started again and a notification, millions a second.  Shorter than 1 ms it is not repeated) */
            else if ((pf->fixes & DM_FIX_GUARDS) && ss->rtloopend - ss->rtloopstart < 10000) {
                ss->rtloopstart = ss->rtloopend = 0; ss->repeats = 0;
            }
        }
    }
    if (!(ss->segflags & 2)) ss->rtstartpoint = seg_m2r(pf, seg, ss->startpoint);      /* 77315521 */
    if (!(ss->segflags & 2) && ss->repeats) {
        if (ss->loopend == 0) ss->loopend = ss->length;
        if (ss->loopstart < ss->loopend) {
            uint32_t max = (uint32_t)(0x3fffffff - ss->length) / (uint32_t)(ss->loopend - ss->loopstart);
            if (max < ss->repeats) ss->repeats = max;
        } else ss->repeats = 0;
        if (ss->loopend <= ss->startpoint) { ss->loopstart = ss->loopend = 0; ss->repeats = 0; }
        /* (a loop of a tick or a few, repeated: every pass starts its notes, bands and chords again, a thousand
         * times a second, and each chord goes through every note still sounding.  Three seconds of such a file took
         * 21 s to play.  Shorter than a 128th note (24 ticks) it is not repeated.  A segment with a length in
         * clock time (a wave's) is left alone: a short sound looped is a thing games do) */
        else if ((pf->fixes & DM_FIX_GUARDS) && !ss->rtlength && ss->loopend - ss->loopstart < 24) {
            ss->loopstart = ss->loopend = 0; ss->repeats = 0;
        }
    }
    ss->repeatsleft = ss->repeats;
    ss->audiopath = ap;                     /* known to the tracks' InitPlay (the wave track asks for it) */
    if (ap) dm_audiopath_addref(ap);
    if (pf->tops.state_graph) ss->graph = pf->tops.state_graph(pf->tctx, ss);  /* 77311d79: a clone of the segment's */
    for (int i = 0; i < ss->ntr; i++) {
        uint32_t id = ++g_trackid;
        if (!ss->firstid) ss->firstid = id;
        ss->lastid = id;
        ss->tr[i].vid = id;
        track_initplay(pf, ss, &ss->tr[i], flags);
    }
    return ss;
}

/* 773155db: the end time (with the full repeat count).  A length in clock time is made ticks at the state's start
 * first, by the performance's tempo */
static mtime_t ss_end(dm_segstate *ss, mtime_t start)
{
    if (ss->rtlength && ss->perf) {
        const mtime_t old = ss->length;
        ss->mtend = R2M(ss->perf, ss->rtlength - ss->rtstartpoint + M2R(ss->perf, ss->mtstart));
        ss->length = ss->mtend - ss->mtstart + ss->startpoint;
        if (ss->loopend >= old) ss->loopend = ss->length;
        if (ss->loopend > ss->length) {
            ss->loopend = ss->length;
            if (ss->startpoint >= ss->length) ss->loopstart = ss->loopend = ss->repeatsleft = ss->repeats = 0;
        }
        /* (as in ss_play: a slower tempo can bring the end to the loop's start or below it) */
        if ((ss->perf->fixes & DM_FIX_GUARDS) && (ss->repeats || ss->repeatsleft) && ss->loopend <= ss->loopstart)
            ss->loopstart = ss->loopend = ss->repeatsleft = ss->repeats = 0;
    }
    uint32_t u = (uint32_t)((ss->loopend - ss->loopstart) * ss->repeats + ss->length);
    int64_t r = (int64_t)u - ss->startpoint + start;
    return r > 0x7fffffff ? 0x7fffffff : (mtime_t)r;
}

/* 77315e18 */
static mtime_t ss_avail(dm_segstate *ss, mtime_t span)
{
    if (ss->segflags & 2) return span;
    mtime_t pos = (ss->trackflags & TF_START) ? ss->startpoint : ss->segpos;
    mtime_t lim = ss->repeatsleft ? ss->loopend : ss->length;
    return lim - pos < span ? lim - pos : span;
}

/* 77305992: first control start >= pos (lists 7, 4); 77305a25: next primary start after pos */
static int control_start_at(dm_perf *pf, mtime_t pos, mtime_t *t)
{
    for (int k = 0; k < 2; k++)
        for (dm_segstate *s = pf->lists[k ? 4 : 7]; s; s = s->lnext) if (pos <= s->mtstart) { *t = s->mtstart; return 0; }
    *t = 0;
    return 1;
}
static int primary_start_after(dm_perf *pf, mtime_t pos, mtime_t *t)
{
    for (dm_segstate *s = pf->lists[3]; s; s = s->lnext) if (pos < s->mtstart) { *t = s->mtstart; return 0; }
    *t = 0;
    return 1;
}

/* what a track's configuration (DMUS_TRACKCONFIG_*) adds to the state's flags for this piece; its first play starts it */
static uint32_t track_flags(const dm_segstate *ss, sstrack *e, uint32_t cfg)
{
    uint32_t f = 0;
    if (!(cfg & 0x20)) f |= TF_NOTIFY_OFF;
    if (!(cfg & 0x10)) f |= TF_PLAY_OFF;
    if (((ss->trackflags & TF_START) && (cfg & 0x80)) || ((ss->trackflags & TF_LOOP) && (cfg & 0x100))) f |= 0x200;
    if (e->rtbits & 4) { f |= TF_START; e->rtbits &= ~4u; }
    return f;
}

/* 773164ce: play one piece of len (100 ns units) of a segment whose loop and length are in clock time
 * (DMUS_SEGIOF_CLOCKTIME): the state's position, loop (rtloopstart to rtloopend) and length (rtlength) are all kept
 * in clock time, and only tracks set to play in it (DMUS_TRACKCONFIG_PLAY_CLOCKTIME) play.  Of those reDM plays the
 * ones of track_clock_kind; dmime calls any track's PlayEx. */
static int ss_play_clock(dm_perf *pf, dm_segstate *ss, rtime_t len)
{
    if (len <= 0) return DM_E_INVALIDARG;
    if (ss->inplay) return DM_OK;
    ss->inplay = 1;
    pf->ssplaying = ss;
    int hr = DMUS_S_END;
    rtime_t n = len;
    mtime_t mtn;
    if (ss->trackflags & TF_START) {
        ss_notify(pf, ss, NOTIF_SEGSTART, ss->mtoffset);
        const rtime_t at = M2R(pf, ss->mtoffset);
        ss->rtend = (ss->rtloopend - ss->rtloopstart) * (rtime_t)ss->repeats + ss->rtlength + at - ss->rtstartpoint;
        ss->rtoffset = at - ss->rtstartpoint;
        ss->startpoint = ss->mtoffset;
        ss->mtoffset = R2M(pf, ss->rtoffset);
        ss->startpoint -= ss->mtoffset;
        ss->segpos = ss->startpoint;
        ss->rtsegpos = ss->rtlast - ss->rtoffset;
    }
    ss->mtend = R2M(pf, ss->rtend);
    {
        const rtime_t left = (ss->repeatsleft ? ss->rtloopend : ss->rtlength) - ss->rtsegpos;
        if (left < n) n = left;
    }
    if (n <= 0) goto end;
    mtn = R2M(pf, ss->rtlast + n) - ss->mtlast;
    if (ss->ntr == 0) goto end;
    for (;;) {
        if (n != 0)
            for (int i = 0; i < ss->ntr; i++) {
                sstrack *e = &ss->tr[i];
                pf->inplay = 1;
                uint32_t cfg = e->cfg;
                if (cfg & 0x30) {
                    const uint32_t f = track_flags(ss, e, cfg);
                    pf->cfgplaying = cfg;
                    if ((cfg & 0x40) && track_clock_kind(e->t->kind) &&
                        track_play_clock(pf, ss, e, ss->rtsegpos, ss->rtsegpos + n, ss->rtoffset, ss->trackflags | f) != 0)
                        e->notok = 1;
                }
                pf->inplay = 0;
            }
        ss->trackflags = 0;
        ss->mtlast += mtn; ss->rtlast += n;
        ss->segpos += mtn; ss->rtsegpos += n;
        hr = DM_OK;
        if (ss->rtsegpos < ss->rtloopend) goto out;
        if (ss->repeatsleft == 0) {
            if (ss->rtsegpos != ss->rtlength) goto out;
            hr = DMUS_S_END;
            goto end;
        }
        /* repeat */
        ss->repeatsleft--;
        ss->trackflags = TF_SEEK | TF_LOOP;
        for (int i = 0; i < ss->ntr; i++) ss->tr[i].notok = 0;
        ss->rtsegpos = ss->rtloopstart;
        ss->rtoffset += ss->rtloopend - ss->rtloopstart;
        int more = 0;
        if (n < len) {
            len -= n;
            n = len;
            const rtime_t left = ss->repeatsleft ? ss->rtloopend - ss->rtsegpos : ss->rtend - ss->rtsegpos - ss->rtoffset;
            if (left < n) n = left;
            more = 1;
        }
        ss_notify(pf, ss, NOTIF_SEGLOOP, R2M(pf, ss->rtsegpos + ss->rtoffset));
        mtn = R2M(pf, ss->rtlast + n) - ss->mtlast;
        if (!more) goto out;
    }
end:
    {   /* SEGEND at the end, SEGALMOSTEND now (GetTime) */
        mtime_t now;
        ss_notify(pf, ss, NOTIF_SEGEND, R2M(pf, ss->rtoffset + ss->rtsegpos));
        dm_perf_get_time(pf, NULL, &now);
        ss_notify(pf, ss, NOTIF_SEGALMOSTEND, now);
    }
out:
    ss->trackflags &= ~TF_DIRTY;
    pf->cfgplaying = 0; pf->ssplaying = NULL;
    ss->inplay = 0;
    return hr;
}

/* 77316a21: play one piece of len ticks through all tracks */
static int ss_play(dm_perf *pf, dm_segstate *ss, mtime_t len)
{
    if (len < 1) return DM_E_INVALIDARG;
    if (ss->segflags & 2) return ss_play_clock(pf, ss, M2R(pf, ss->mtlast + len) - ss->rtlast);     /* (77316a4d) */
    if (ss->inplay) return DM_OK;
    ss->inplay = 1;
    pf->ssplaying = ss;
    int hr = DM_OK;
    mtime_t n, t, pos;
    if (ss->trackflags & TF_START) {
        ss_notify(pf, ss, NOTIF_SEGSTART, ss->mtoffset);
        ss_dirty(pf, ss, ss->segpos + ss->mtoffset);
        ss->segpos = ss->startpoint;
        ss->rtoffset = M2R(pf, ss->mtoffset) - ss->rtstartpoint;
        ss->rtend = M2R(pf, ss->mtoffset) + ss->rtlength - ss->rtstartpoint;
        ss->mtoffset -= ss->startpoint;
        ss->rtsegpos = ss->rtlast - ss->rtoffset;
        ss->rtd0 = 0;
    }
    int reflen = 0;
    if (ss->rtlength) {
        ss->mtend = R2M(pf, ss->rtend);
        mtime_t nl = ss->mtend - ss->mtoffset, old = ss->length;
        ss->length = nl >= 1 ? nl : old;
        if (old <= ss->loopend) ss->loopend = ss->length;
        if (ss->length < ss->loopend) {
            ss->loopend = ss->length;
            if (ss->loopend <= ss->startpoint) ss->loopstart = ss->loopend = ss->repeatsleft = ss->repeats = 0;
        }
        /* (a slower tempo can bring the end to the loop's start or below it: the repeats would play backwards spans
         * and the transport go round for ever) */
        if ((pf->fixes & DM_FIX_GUARDS) && (ss->repeats || ss->repeatsleft) && ss->loopend <= ss->loopstart)
            ss->loopstart = ss->loopend = ss->repeatsleft = ss->repeats = 0;
        reflen = 1;
    }
#define LIMIT() (ss->repeatsleft ? ss->loopend : (reflen ? ss->mtend - ss->mtoffset : ss->length))
    n = LIMIT() - ss->segpos;
    if (len < n) n = len;
    if (n < 1) goto end;
    if (ss->ntr == 0) goto end;
    pos = ss->mtoffset + ss->segpos;
    if (primary_start_after(pf, pos, &t) == 0 && t < pos + n) n = t - pos;
    if (control_start_at(pf, pos, &t) == 0) {
        if (t == pos) ss->trackflags |= TF_DIRTY;
        else if (t < pos + n) n = t - pos;
    }
    rtime_t rtdelta = M2R(pf, ss->mtlast + n) - ss->rtlast;
    for (;;) {
        if (n != 0)
            for (int i = 0; i < ss->ntr; i++) {
                sstrack *e = &ss->tr[i];
                pf->inplay = 1;
                uint32_t cfg = e->cfg;
                if (cfg & 0x30) {
                    const uint32_t f = track_flags(ss, e, cfg);
                    pf->cfgplaying = cfg;
                    int r;
                    if ((cfg & 0x40) && track_clock_kind(e->t->kind))  /* DMUS_TRACKCONFIG_PLAY_CLOCKTIME: PlayEx in rt */
                        r = track_play_clock(pf, ss, e, ss->rtsegpos, ss->rtsegpos + rtdelta, ss->rtoffset, ss->trackflags | f);
                    else r = track_play(pf, ss, e, ss->segpos, ss->segpos + n, ss->mtoffset, ss->trackflags | f);
                    if (r != 0) e->notok = 1;
                }
                pf->inplay = 0;
            }
        ss->mtlast += n; ss->rtlast += rtdelta; ss->trackflags = 0;
        ss->segpos += n; ss->rtsegpos += rtdelta; hr = DM_OK;
        /* (77316e4e: where the loop starts in clock time, once the first pass is past it; rtd8 is where the pass
         * being played began) */
        if (ss->repeats && ss->repeats == ss->repeatsleft && ss->loopstart <= ss->segpos && !ss->rtd0) {
            ss->rtd0 = M2R(pf, ss->startpoint + ss->mtoffset + ss->loopstart) - ss->rtstartpoint;
            ss->rtd8 = ss->rtd0;
        }
        /* (a file's loop end past its length with no repeats: the end is never seen here, and the transport, which
         * gives a state at its length nothing more to play, goes round for ever) */
        if (ss->segpos < ss->loopend &&
            !((pf->fixes & DM_FIX_GUARDS) && ss->repeatsleft == 0 && ss->segpos == ss->length)) goto out;
        ss->rte0 = M2R(pf, ss->startpoint + ss->loopend + ss->mtoffset) - ss->rtstartpoint;    /* (77316eb4) */
        if (ss->repeatsleft == 0) {
            if (ss->segpos != ss->length) goto out;
            hr = DMUS_S_END;
            goto end;
        }
        /* repeat */
        ss->trackflags |= TF_SEEK | TF_LOOP;
        ss->repeatsleft--;
        for (int i = 0; i < ss->ntr; i++) ss->tr[i].notok = 0;
        ss->mtoffset += ss->loopend - ss->loopstart;
        ss->segpos = ss->loopstart;
        {   /* (77316f0e: and in clock time, by what the pass took: a track played in it, a wave's, starts over at the
             * loop's start, and the state's end moves on with it) */
            const rtime_t d = ss->rte0 - ss->rtd8;
            ss->rtoffset += d; ss->rtd0 += d;
            ss->rtsegpos = ss->rtd0 - ss->rtoffset;
            ss->rtend += d;
            ss->rtd8 = ss->rte0;
        }
        int more = 0;
        if (n < len) {
            len -= n;
            n = LIMIT() - ss->segpos;
            if (len < n) n = len;
            more = 1;
        }
        pos = ss->mtoffset + ss->segpos;
        if (control_start_at(pf, pos, &t) == 0) {
            if (t == pos) ss->trackflags |= TF_DIRTY;
            else if (pos + n < t) n = t - pos;      /* inverted in the original */
        }
        ss_notify(pf, ss, NOTIF_SEGLOOP, ss->segpos + ss->mtoffset);
        rtdelta = M2R(pf, ss->mtlast + n) - ss->rtlast;
        if (!more) goto out;
    }
#undef LIMIT
end:
    hr = DMUS_S_END;
    {   /* SEGEND at the end, SEGALMOSTEND now (GetTime) */
        mtime_t now;
        ss_notify(pf, ss, NOTIF_SEGEND, ss->mtoffset + ss->segpos);
        dm_perf_get_time(pf, NULL, &now);
        ss_notify(pf, ss, NOTIF_SEGALMOSTEND, now);
        ss_dirty(pf, ss, ss->segpos + ss->mtoffset);
    }
out:
    ss->trackflags &= ~TF_DIRTY;
    pf->cfgplaying = 0; pf->ssplaying = NULL;
    ss->inplay = 0;
    return hr;
}

/* 7730c76e: first-start initialisation, once for a state */
static void ss_firststart(dm_perf *pf, dm_segstate *ss, int skiptempo)
{
    if (ss->inited) return;
    ss->inited = 1;
    ss->mtlast = ss->mtstart;
    if (!skiptempo) tempo_rebuild(pf, ss, ss->mtstart, 1);
    ss->rtlast = M2R(pf, ss->mtlast);
    ss->mtend = ss_end(ss, ss->mtstart);
}

/* 773158ad: abort/stop at mt (noinv: the flush keeps notes playing, DMUS_SEGF_NOINVALIDATE) */
static int ss_abort2(dm_perf *pf, dm_segstate *ss, mtime_t mt, int noinv)
{
    if (mt < ss->mtlast) {
        for (int i = 0; i < ss->ntr; i++) flush_from(pf, ss->tr[i].vid, mt, mt, noinv != 0);
        ss->mtlast = mt;
    }
    ss->rtlast = M2R(pf, mt);
    if ((!ss->started || mt < ss->mtend) && (ss->mtabort == 0 || mt < ss->mtabort)) {
        ss->mtabort = mt;
        for (int i = 0; i < ss->ntr; i++)       /* 77315936: a parameter control track's envelopes end there */
            if (ss->tr[i].t->kind == TRK_PARAMCTL && ss->tr[i].state) paramctl_abort(pf, &ss->tr[i], ss->rtlast);
        ss_notify(pf, ss, NOTIF_SEGABORT, mt);
        ss_dirty(pf, ss, ss->segpos + ss->mtoffset);
        return 0;
    }
    return 1;
}

static int ss_abort(dm_perf *pf, dm_segstate *ss, mtime_t mt) { return ss_abort2(pf, ss, mt, 0); }

/* 7730433e: which tracks of the primary states play.  A control state's tracks with DMUS_TRACKCONFIG_CONTROL_PLAY
 * (_NOTIFICATION) take over the primary's tracks of the same class and group: those stop playing (sending
 * notifications) until the control state goes, then restart (rtbits 4: played with DMUS_TRACKF_START).
 * rtbits: 8 / 0x10 originally off / on, 0x40 / 0x80 notifications originally off / on, 1 / 0x20 overridden now,
 * 2 overridden before. */
static void track_control(dm_perf *pf)
{
    for (dm_segstate *p = pf->lists[3]; p; p = p->lnext)
        for (int i = 0; i < p->ntr; i++) {
            sstrack *t = &p->tr[i];
            uint32_t v = t->rtbits;
            if (v == 0) v = ((t->cfg & 0x10) ? 0x10 : 8) | ((t->cfg & 0x20) ? 0x80 : 0x40);
            else {
                if (v & 1) v |= 2;
                v &= ~0x21u;
                if (v & 0x10) t->cfg |= 0x10;
                if (v & 0x80) t->cfg |= 0x20;
            }
            t->rtbits = v;
        }
    for (dm_segstate *c = pf->lists[4]; c; c = c->lnext)
        for (int i = 0; i < c->ntr; i++) {
            sstrack *ct = &c->tr[i];
            if (!((ct->cfg >> 16) & 3)) continue;
            for (dm_segstate *p = pf->lists[3]; p; p = p->lnext)
                for (int j = 0; j < p->ntr; j++) {
                    sstrack *t = &p->tr[j];
                    if (memcmp(&t->t->clsid, &ct->t->clsid, sizeof(dm_guid)) || !(ct->group & t->group)) continue;
                    if ((ct->cfg & 0x10000) && (t->cfg & 0x10)) { t->rtbits |= 1; t->cfg &= ~0x10u; }
                    if ((ct->cfg & 0x20000) && (t->cfg & 0x20)) { t->rtbits |= 0x20; t->cfg &= ~0x20u; }
                }
        }
    for (dm_segstate *p = pf->lists[3]; p; p = p->lnext)
        for (int i = 0; i < p->ntr; i++) {
            uint32_t v = p->tr[i].rtbits;
            if ((v & 0x10) && (v & 2) && !(v & 1)) p->tr[i].rtbits = v | 4;
        }
}

/* 773045c4: a primary state without a time signature of its own moves the one in effect to its start */
static void ts_restamp(dm_perf *pf, dm_segstate *ss)
{
    timesig tsg;
    if (ss_getparam(ss, PRM_TIMESIG, 0xffffffff, 0, 0, NULL, &tsg) >= 0) return;
    dm_pmsg *e = pf->tsq.head;
    if (!e) return;
    while (e->next && e->next->mt <= ss->mtstart) e = e->next;
    e->mt = ss->mtstart;
    e->rt = M2R(pf, ss->mtstart);
}

static void ss_mark_dirty_all(dm_perf *pf)
{
    for (int k = 3; k <= 5; k++) for (dm_segstate *s = pf->lists[k]; s; s = s->lnext) if (s->started) s->trackflags |= TF_DIRTY;
}

/* a script Init run here (script_drain, or one run at once: track_initplay_state) may let the lock go
 * (tops_script_init), and meanwhile another thread may stop states, move them between the lists or end them all
 * (CloseDown): nonzero when the state is still the list's to play on */
static int ss_still(dm_perf *pf, dm_segstate *ss, int k, uint32_t inits)
{
    return pf->inits == inits || (pf->played && list_find(pf, ss) == k);
}

/* 7730c7c8: advance a state to the prepare target.  (Held while it does: see ss_still) */
static void ss_advance(dm_perf *pf, int k, dm_segstate *ss)
{
    if (!pf->played || pf->inplay || !ss) return;
    ss->refs++;
    /* (from here on: an Init run in a piece - at once, without fixes - counts as well as one the drains run) */
    const uint32_t inits = pf->inits;
    script_drain(pf);                   /* (a state made in the last piece is Init'ed before any state plays on) */
    if (!ss_still(pf, ss, k, inits)) goto out;
    pf->inside_c7c8 = 1;
    int hr = DM_OK;
    if (!ss->started) {
        if (ss->mtstart < pf->target) {
            ss->started = 1;
            ss_firststart(pf, ss, 0);
            if (pf->stopped) { pf->stopped = 0; perf_notify(pf, NOTIF_MUSICSTARTED, ss->mtstart, NULL); }
            if (pf->target - ss->mtlast >= 50) {
                hr = ss_play(pf, ss, 50);
                run_early(pf);
                if (pf->ops.signal) pf->ops.signal(pf->ctx, DM_THREAD_REALTIME);
                script_drain(pf);
                if (!ss_still(pf, ss, k, inits)) goto done;
                if (hr == DM_OK && pf->target - ss->mtlast >= 200) { hr = ss_play(pf, ss, 200); run_early(pf); }
            }
            for (int j = 4; j <= 5; j++)
                for (dm_segstate *s = pf->lists[j]; s; s = s->lnext) if (s->started && s != ss) s->trackflags |= 0x80000000u;
        } else ss->rtlast = M2R(pf, ss->mtlast);        /* (7730c8e4: only while it waits for its start) */
    }
    if (ss->started) {
        mtime_t span = (ss->mtstop != 0 && ss->mtstop < pf->target) ? ss->mtstop - ss->mtlast : pf->target - ss->mtlast;
        while (hr == DM_OK && span > 0 && list_find(pf, ss) == k) {
            mtime_t chunk = span <= 0x300 ? span : 0x300;
            span -= chunk;
            script_drain(pf);
            if (!ss_still(pf, ss, k, inits)) goto done;
            hr = ss_play(pf, ss, chunk);
            run_early(pf);
        }
    }
    /* a segment trigger track's PlaySegment while it played may have aborted it into another list already: that list
     * keeps it (moving it again would link it into two lists, and the retire pass would end it twice) */
    if (list_find(pf, ss) != k) goto done;
    if (hr == DMUS_S_END || (ss->mtstop != 0 && ss->mtstop <= ss->mtlast)) {
        if (ss->mtstop != 0 && ss->mtstop == ss->mtlast) ss_abort(pf, ss, ss->mtstop - 1);
        mtime_t last = ss->mtlast;
        if (k == 3) {
            list_unlink(pf, 3, ss); list_insert(pf, 6, ss);
            if (!pf->lists[3] && pf->dxver >= 8) { mtime_t now; dm_perf_get_time(pf, NULL, &now); perf_notify(pf, NOTIF_MUSICALMOSTEND, now, ss); }
            track_control(pf);
        }
        else if (k == 4) { list_unlink(pf, 4, ss); list_insert(pf, ss->mtstop == ss->mtlast ? 9 : 7, ss); }
        else { list_unlink(pf, k, ss); list_insert(pf, 8, ss); }
        if (!pf->lists[3] && !pf->lists[5] && !pf->lists[0] && !pf->lists[2] && !pf->lists[4] && !pf->lists[1]) {
            pf->stopped = 1;
            perf_notify(pf, NOTIF_MUSICSTOPPED, last, NULL);
        }
    }
done:
    pf->inside_c7c8 = 0;
out:
    ss_unref(ss);
}

/* the states of list k advanced in turn.  (When a script Init may have let the lock go, the next one is taken only if
 * it is still in the list - held meanwhile - else the walk stops there: those left are advanced on the next pass) */
static void ss_advance_list(dm_perf *pf, int k)
{
    for (dm_segstate *s = pf->lists[k], *nx; s; s = nx) {
        nx = s->lnext;
        const uint32_t inits = pf->inits;
        if (nx) nx->refs++;
        ss_advance(pf, k, s);
        if (nx) {
            const int gone = pf->inits != inits && !(pf->played && list_find(pf, nx) == k);
            ss_unref(nx);
            if (gone) break;
        }
    }
}

/* 77315edc: re-seek a state to perf time t */
static void ss_seek(dm_segstate *ss, mtime_t t)
{
    if (ss->segflags & 2) return;
    mtime_t off; uint32_t loops, fl = 9;
    if (ss_fold(ss, &t, &off, &loops) == 0) ss->repeatsleft = ss->repeats - loops;
    else { t = 0; ss->repeatsleft = ss->repeats; fl = 0xd; off = ss->mtstart; }
    ss->mtoffset = off;
    for (int i = 0; i < ss->ntr; i++) ss->tr[i].notok = 0;
    ss->segpos = t;
    ss->trackflags |= fl | 1;
}

/* 7730e396 Invalidate */
static void invalidate(dm_perf *pf, mtime_t mt, uint32_t flags)
{
    flush_ports(pf);
    rtime_t q = dm_perf_queue_time(pf);
    mtime_t mtq = R2M(pf, q), mtqb = R2M(pf, q + pf->bumper);
    mtime_t t = resolve_mt(pf, mt < mtqb ? mtqb : mt, flags);
    flush_from(pf, 0, t, mtq, 4);
    for (dm_segstate *s = pf->lists[8], *nx; s; s = nx) { nx = s->lnext; if (t < s->mtlast) { list_unlink(pf, 8, s); list_insert(pf, 5, s); } }
    for (dm_segstate *s = pf->lists[7], *nx; s; s = nx) { nx = s->lnext; if (t < s->mtlast) { list_unlink(pf, 7, s); list_insert(pf, 4, s); } }
    dm_segstate *l = list_last(pf, 6);
    if (l && t < l->mtlast) { list_unlink(pf, 6, l); list_insert(pf, 3, l); }
    for (int k = 3; k < 6; k++)
        for (dm_segstate *s = pf->lists[k]; s; s = s->lnext)
            if (s->started && !(s->segflags & 2)) {
                if (k == 3 && t <= s->mtstart) { ss_notify(pf, s, NOTIF_SEGSTART, s->mtstart); ss_dirty(pf, s, s->segpos + s->mtoffset); }
                if (t < s->mtlast) {
                    if (t < s->mtstart) { s->started = 0; s->mtlast = s->mtstart; }
                    else s->mtlast = t;
                    ss_seek(s, s->mtlast);
                }
            }
    if (pf->ops.signal) pf->ops.signal(pf->ctx, DM_THREAD_TRANSPORT);
}

/* 7730ae6a: the state's start time.  With DMUS_SEGF_ALIGN it starts at the resolved boundary before its time, as if
 * it had been playing since, so it comes in partway (its start point moved on by as much): at the segment's first
 * valid start (its marker track) from there, or, when there is none within the step, at the next measure, beat or
 * grid (DMUS_SEGF_VALID_START_*) or at its time (_TICK); else (or when that is a step or more in) as without it */
static void ss_resolve_start(dm_perf *pf, dm_segstate *ss)
{
    mtime_t mt = (mtime_t)ss->i64start;
    uint32_t fl = ss->flags;
    if (fl & SEGF_ALIGN) {
        mtime_t res = 0, vs = 0;
        mtime_t prev = resolve_mt_ex(pf, mt, fl, &res) - res;
        if (res && ss->startpoint) ss->startpoint = ((res >> 1) + ss->startpoint) / res * res;
        int hr = dm_segment_getparam(ss->seg, PRM_VALIDSTART, 0xffffffff, 0, ss->startpoint - prev + mt, NULL, &vs);
        if (hr >= 0 && ss->startpoint + res > vs - prev + mt) {
            ss->mtstart = vs + mt;
            ss->startpoint = ss->startpoint - prev + vs + mt;
        } else if (fl & (SEGF_VALID_START_MEASURE | SEGF_VALID_START_BEAT | SEGF_VALID_START_GRID | SEGF_VALID_START_TICK)) {
            mtime_t u = mt;
            if (fl & SEGF_VALID_START_MEASURE) u = resolve_mt(pf, mt, SEGF_MEASURE);
            else if (fl & SEGF_VALID_START_BEAT) u = resolve_mt(pf, mt, SEGF_BEAT);
            else if (fl & SEGF_VALID_START_GRID) u = resolve_mt(pf, mt, SEGF_GRID);
            if (ss->startpoint + res <= u - mt) goto plain;
            ss->mtstart = u;
            if (res <= u - prev) u -= res;
            ss->startpoint = ss->startpoint - prev + u;
        } else goto plain;
        while (ss->repeats && ss->startpoint >= ss->loopend) {
            ss->repeats--;
            ss->startpoint += ss->loopstart - ss->loopend;
        }
        ss->repeatsleft = ss->repeats;
        if (ss->length < ss->startpoint) ss->startpoint = ss->length;
        ss->mtoffset = ss->mtlast = ss->mtstart;
        return;
    }
plain:
    ss->mtstart = resolve_mt(pf, mt, fl);
    ss->mtoffset = ss->mtlast = ss->mtstart;
}

/* 7730d00c: start a secondary or control state */
static void start_secondary(dm_perf *pf, dm_segstate *ss)
{
    int ctl = ss->flags & SEGF_CONTROL;
    ss->flags &= ~SEGF_QUEUE;
    if (ss->i64start == 0) {
        rtime_t rt = ctl ? dm_perf_queue_time(pf) : dm_perf_latency_time(pf);
        ss->flags &= ~SEGF_REFTIME;
        ss->i64start = R2M(pf, rt);
    }
    if (ss->flags & SEGF_REFTIME) {
        rtime_t now = ctl ? dm_perf_queue_time(pf) : dm_perf_latency_time(pf);
        mtime_t mt;
        if (ss->i64start > now) {
            if (pf->lists[3]) { list_insert(pf, 2, ss); return; }
            mt = R2M(pf, ss->i64start);
        } else mt = R2M(pf, now);
        ss->flags &= ~SEGF_REFTIME;
        ss->i64start = mt;
    }
    ss_resolve_start(pf, ss);
    if (ctl) {
        list_insert(pf, 4, ss);
        if (!(ss->flags & SEGF_NOINVALIDATE)) { track_control(pf); invalidate(pf, ss->mtstart, 0); }
    } else list_insert(pf, 5, ss);
    ss_advance_list(pf, 5);
    ss_advance_list(pf, 4);
}

/* a primary state with no other playing: it becomes the one playing, and its first piece is prepared */
static void start_alone(dm_perf *pf, dm_segstate *ss)
{
    list_push(pf, 3, ss);
    ts_restamp(pf, ss);
    track_control(pf);
    /* the original fills the tempo map only on the transport's next pass, so the first piece (up to the prepare
     * time) is stamped at the old tempo, 120 bpm from a standing start; fixed: read the segment's tempo first */
    if (pf->fixes & DM_FIX_FIRST_TEMPO) tempo_scan(pf, ss->mtstart, 0, NULL, 1);
    ss_advance(pf, 3, ss);
}

/* 7730ca85: start a primary state.  It replaces the primary playing at its start: states queued behind it are
 * aborted, the one playing is cut one tick before (and with it the music after, unless DMUS_SEGF_NOINVALIDATE /
 * _INVALIDATE_PRI); DMUS_SEGF_QUEUE starts it where the last primary ends. */
static void start_primary(dm_perf *pf, dm_segstate *ss)
{
    ss->trackflags |= TF_DIRTY;
    if (ss->flags & SEGF_QUEUE) {
        mtime_t qend = 0;
        /* (7730cabe: the last primary playing, or with none the last one that has finished and isn't retired yet:
         * a segment queued once the one before is all prepared starts where that one ended) */
        dm_segstate *cur = list_last(pf, 3);
        if (!cur) { if ((cur = list_last(pf, 6))) qend = cur->mtlast; }
        else qend = ss_end(cur, cur->mtstart);
        ss->flags &= ~SEGF_QUEUE;
        if (!cur) {
            if (!(ss->flags & SEGF_AFTERPREPARETIME)) ss->i64start = 0;
            else if (!(ss->flags & SEGF_REFTIME)) { if (ss->i64start < pf->prepared) ss->i64start = pf->prepared; }
            else if (ss->i64start < M2R(pf, pf->prepared)) { ss->flags &= ~SEGF_REFTIME; ss->i64start = pf->prepared; }
        } else {
            ss->mtstart = qend;
            if (R2M(pf, dm_perf_queue_time(pf)) <= ss->mtstart) {
                ss->flags &= ~SEGF_REFTIME;
                ss->mtoffset = ss->mtstart;
                list_insert(pf, 3, ss);
                ss_firststart(pf, ss, 1);                          /* 7730c76e */
                return;
            }
            ss->mtstart = 0;
        }
    }
    if (ss->i64start == 0) {
        mtime_t mt = R2M(pf, dm_perf_queue_time(pf));
        ss->flags &= ~SEGF_REFTIME;
        ss->i64start = mt;
        dm_segstate *h = pf->lists[3];        /* every state queued behind the one playing goes */
        while (h && h->lnext) {
            dm_segstate *x = h->lnext;
            h->lnext = x->lnext; x->lnext = NULL;
            ss_abort(pf, x, mt);
            list_insert(pf, 9, x);
        }
    }
    if (ss->flags & SEGF_REFTIME) {
        if (pf->lists[3] && pf->horizon < ss->i64start) { list_insert(pf, 0, ss); return; }
        ss->i64start = R2M(pf, ss->i64start);
        ss->flags &= ~SEGF_REFTIME;
    }
    ss_resolve_start(pf, ss);
    dm_segstate *w;
    while ((w = pf->lists[0])) { pf->lists[0] = w->lnext; w->lnext = NULL; ss_abort(pf, w, ss->mtstart); list_insert(pf, 9, w); }
    dm_segstate *h = pf->lists[3];
    if (!h) {
        start_alone(pf, ss);
        return;
    }
    int noinv = (ss->flags >> 15) & 1;
    if (h->mtstart < ss->mtstart) {
        dm_segstate *u = h;
        while (u->lnext && u->lnext->mtstart < ss->mtstart) u = u->lnext;
        ss->lnext = u->lnext;
        u->lnext = ss;
        while (ss->lnext) {
            dm_segstate *x = ss->lnext;
            ss->lnext = x->lnext; x->lnext = NULL;
            ss_abort(pf, x, ss->mtstart);
            list_insert(pf, 9, x);
        }
    } else if (!h->started) {
        dm_segstate *x;
        while ((x = pf->lists[3])) { pf->lists[3] = x->lnext; x->lnext = NULL; ss_abort(pf, x, ss->mtstart); list_insert(pf, 9, x); }
        start_alone(pf, ss);
        return;
    } else {
        list_push(pf, 3, ss);
        while (ss->lnext) {
            dm_segstate *x = ss->lnext;
            ss->lnext = x->lnext; x->lnext = NULL;
            ss_abort2(pf, x, ss->mtstart, noinv);
            list_insert(pf, 9, x);
        }
    }
    dm_segstate *h2 = pf->lists[3];
    if (h2 && h2 != ss && h2->started && ss->mtstart <= h2->mtlast) {
        ss_abort2(pf, h2, ss->mtstart - 1, noinv);
        pf->lists[3] = h2->lnext; h2->lnext = NULL;
        list_insert(pf, 6, h2);
        for (dm_segstate *x = pf->lists[6]; x; x = x->lnext) if (ss->mtstart < x->mtlast) x->mtlast = ss->mtstart;
        if (!(ss->flags & (0x10000000 | SEGF_NOINVALIDATE))) invalidate(pf, ss->mtstart, ss->flags);
        else if ((ss->flags & 0x10000000) && !(ss->flags & SEGF_NOINVALIDATE))        /* 77315f98 */
            for (int i = 0; i < h2->ntr; i++) flush_from(pf, h2->tr[i].vid, ss->mtstart, ss->mtstart, 0);
        ts_restamp(pf, ss);
        track_control(pf);
        ss_advance(pf, 3, pf->lists[3]);
    }
}

/* PlaySegmentEx 7730d51c / 7730d2ee up to InitPlay (77311cea, at 7730d378): the flags and start it goes by, and what
 * fails it before the state is made.  The pFrom state's end (ss_end) brings its length in clock time up to date in
 * the state; pure: worked out on a copy, so nothing but the arguments changes */
static int play_prep(dm_perf *pf, dm_segment *seg, uint32_t *pflags, int64_t *pstart, dm_audiopath **pap, dm_segstate *from,
                     int pure)
{
    uint32_t flags = *pflags;
    int64_t start = *pstart;
    dm_audiopath *ap = *pap;
    if (pf->closed) return DMUS_E_NO_MASTER_CLOCK;      /* (closed down since the caller looked) */
    if (!pf->nports) return DMUS_E_NOT_INIT;
    if (flags & SEGF_DEFAULT) flags = (flags & ~SEGF_DEFAULT) | seg->resolution;
    /* 7730d666: a segment in clock time (DMUS_SEGIOF_CLOCKTIME) plays without DMUS_SEGF_QUEUE, _CONTROL, _ALIGN and
     * _AUTOTRANSITION (its GRID, BEAT and MEASURE stay) */
    if (seg->ioflags & 2) flags &= 0xffeefcff;
    /* 7730d6f8: a secondary segment queued (DMUS_SEGF_SECONDARY | DMUS_SEGF_QUEUE) after a state given as pFrom starts
     * at that state's end */
    if (from && (flags & 0x180) == 0x180) {
        if (pure) { dm_segstate copy = *from; start = ss_end(&copy, copy.mtstart); }
        else start = ss_end(from, from->mtstart);
        flags &= ~(uint32_t)SEGF_REFTIME;
    }
    if (flags & SEGF_CONTROL) flags |= SEGF_SECONDARY;
    if (start != 0 && !(flags & SEGF_ALIGN)) {
        rtime_t lat = dm_perf_latency_time(pf);
        if (!(flags & SEGF_REFTIME)) { if ((mtime_t)start < R2M(pf, lat - 1000000)) return (int32_t)0x88781165; }       /* 7730d35b: */
        else if (start < lat - 1000000) return (int32_t)0x88781165;                    /* DMUS_E_TIME_PAST */
    }
    if (!ap) ap = pf->defpath;
    if (ap && !ap->active) return DMUS_E_AUDIOPATH_INACTIVE;     /* 7730d8b8 */
    *pflags = flags; *pstart = start; *pap = ap;
    return DM_OK;
}
int dm_perf_play_check(dm_perf *pf, dm_segment *seg, uint32_t flags, int64_t start, dm_audiopath *ap, dm_segstate *from)
{
    pf->xprec = pf->appxprec;           /* (the application's call, as dm_perf_play) */
    return play_prep(pf, seg, &flags, &start, &ap, from, 1);
}

/* PlaySegmentEx 7730d51c / 7730d2ee */
static int perf_play(dm_perf *pf, dm_segment *seg, uint32_t flags, int64_t start, dm_audiopath *ap, dm_segstate **out)
{
    dm_segstate *from = pf->playfrom;
    pf->playfrom = NULL;
    int hr = play_prep(pf, seg, &flags, &start, &ap, from, 0);
    if (hr < 0) return hr;
    const uint32_t opens = pf->opens;
    dm_segstate *ss = ss_create(pf, seg, flags, ap);
    if (!ss) return DM_E_OUTOFMEMORY;
    /* (a script track's Init may let the lock go: with a CloseDown meanwhile the state ends as that one ends the others,
     * or it would play by itself after the next Init) */
    if (pf->opens != opens) { ss_shutdown(ss); return DMUS_E_NO_MASTER_CLOCK; }
    ss->i64start = start; ss->flags = flags;
    pf->played = 1;
    if (flags & SEGF_AFTERPREPARETIME) {
        if (flags & SEGF_REFTIME) {
            rtime_t rt = M2R(pf, pf->prepared);
            if (ss->i64start < rt) { ss->flags &= ~SEGF_REFTIME; ss->i64start = pf->prepared; }
        } else if (ss->i64start < pf->prepared) ss->i64start = pf->prepared;
    } else if (flags & SEGF_AFTERQUEUETIME) {
        rtime_t q = dm_perf_queue_time(pf);
        if (flags & SEGF_REFTIME) { if (ss->i64start < q) ss->i64start = q; }
        else { mtime_t m = R2M(pf, q); if (ss->i64start < m) ss->i64start = m; }
    }
    if (out) { ss->refs++; *out = ss; } else ss->released = 1;
    static const dm_guid null = { 0 };       /* the segment takes the performance's notification types */
    dm_segment_remove_notification(seg, &null, 1);
    for (int i = 0; i < pf->nntypes; i++) dm_segment_add_notification(seg, &pf->ntypes[i], 1);
    drop_musicstopped(pf);
    if (!(flags & SEGF_SECONDARY)) start_primary(pf, ss);
    else start_secondary(pf, ss);
    if (pf->ops.signal) pf->ops.signal(pf->ctx, DM_THREAD_TRANSPORT);
    return DM_OK;
}

/* the application thread's own rand() (the transport thread's is seeded with the time it started) */
int dm_perf_play(dm_perf *pf, dm_segment *seg, uint32_t flags, int64_t start, dm_audiopath *ap, dm_segstate **out)
{
    pf->xprec = pf->appxprec;           /* (here, not in perf_play: a segment trigger track plays on the transport's) */
    /* (as it was after: a play from inside another call of the application's - a script Init's - leaves that one
     * the application's rand(); a script Init that lets the lock go keeps it too, dm_perf_thread_leave) */
    const int was = pf->apprand;
    pf->apprand = 1;
    int hr = perf_play(pf, seg, flags, start, ap, out);
    pf->apprand = was;
    pf->playfrom = NULL;
    script_drain(pf);
    return hr;
}
int dm_perf_play_from(dm_perf *pf, dm_segment *seg, uint32_t flags, int64_t start, dm_audiopath *ap, dm_segstate **out,
                      dm_segstate *from)
{
    pf->playfrom = from;
    return dm_perf_play(pf, seg, flags, start, ap, out);
}

/* 7730dc1f: stop one state at mt */
static void stop_state(dm_perf *pf, dm_segstate *ss, mtime_t mt, int flush)
{
    if (mt < ss->mtend) {
        mtime_t l = ss->startpoint - ss->mtstart + mt;
        ss->length = l < 0 ? 0 : l;
        ss->mtend = mt + 1;
    }
    tempo_rebuild(pf, ss, mt, 1);
    int k = list_find(pf, ss), ab = 0;
    if (k == 3 && !pf->lists[3]->lnext && pf->dxver >= 8) {       /* the last primary goes */
        mtime_t now;
        dm_perf_get_time(pf, NULL, &now);
        perf_notify(pf, NOTIF_MUSICALMOSTEND, now, ss);
    }
    if (k >= 3 && k <= 8) {
        rtime_t rt = M2R(pf, mt);
        if (mt <= ss->mtlast) {
            for (int i = 0; i < ss->ntr; i++) flush_from(pf, ss->tr[i].vid, mt, mt, 0);
            ss->rtlast = rt; ss->mtlast = mt;
        }
        if (flush) {
            if (!(ss->flags & SEGF_CONTROL)) { if (!(ss->flags & SEGF_SECONDARY)) flush_queue(pf, 0, &pf->tmap, rt, rt, 0); }
            else invalidate(pf, mt, 0);
        }
        ab = ss_abort(pf, ss, mt);
        k = list_find(pf, ss);
        if (!(ss->flags & SEGF_CONTROL)) { if (k >= 3 && k <= 5) { list_unlink(pf, k, ss); list_insert(pf, k + 3, ss); } }
        else { list_unlink(pf, k, ss); list_insert(pf, 9, ss); ss_mark_dirty_all(pf); }
    } else if (k >= 0 && k <= 2) {
        ab = ss_abort(pf, ss, mt);
        list_unlink(pf, k, ss);
        tempo_rebuild(pf, ss, mt, 1);
        list_insert(pf, 9, ss);
    }
    /* (7730de97: as the original, a Stop on a state that has finished already, with nothing else playing, sends
     * MUSICSTOPPED again: ab stays 0 for one in list 9 or in none, and is 0 for one in lists 6-8 the time cuts) */
    if (!pf->lists[3] && !pf->lists[5] && !pf->lists[0] && !pf->lists[2] && !pf->lists[4] && !pf->lists[1]) {
        pf->stopped = 1;
        if (ab != 1) perf_notify(pf, NOTIF_MUSICSTOPPED, mt, NULL);
    }
}

/* Stop 7730e080 (StopEx 77304b26 calls it with the segment or the state): seg and/or ss, mt 0 = as soon as possible */
/* (7730d925: the state PlaySegmentEx just made can't be stopped while its pFrom is, which may be its own segment) */
int dm_perf_stop_but(dm_perf *pf, dm_segment *seg, dm_segstate *ss, dm_audiopath *ap, mtime_t mt, uint32_t flags,
                     dm_segstate *keep)
{
    const int was = keep->canstop;
    keep->canstop = 0;
    int hr = ap ? dm_perf_stop_audiopath(pf, ap, mt, flags) : dm_perf_stop(pf, seg, ss, mt, flags);
    keep->canstop = was;
    return hr;
}
int dm_perf_stop(dm_perf *pf, dm_segment *seg, dm_segstate *ss, mtime_t mt, uint32_t flags)
{
    pf->xprec = pf->appxprec;
    if (flags & SEGF_DEFAULT) {     /* 7730e143: the segment's default resolution, or the state's segment's */
        const dm_segment *of = seg ? seg : ss ? ss->seg : NULL;
        flags = (flags | (of ? of->resolution : 0)) & ~(uint32_t)SEGF_DEFAULT;
    }
    mtime_t q = R2M(pf, dm_perf_queue_time(pf));
    mtime_t t = resolve_mt(pf, mt < q ? q : mt, flags);
    if (pf->prepared < t) {
        for (int k = 3; k < 6; k++)
            for (dm_segstate *s = pf->lists[k]; s; s = s->lnext)
                if ((s->seg == seg || s == ss) && s->canstop) {
                    s->mtstop = t;
                    if (t < s->mtend) {
                        mtime_t l = s->startpoint - s->mtstart + t;
                        s->length = l < 0 ? 0 : l;
                        s->mtend = t + 1;
                    }
                    tempo_rebuild(pf, s, t, 1);
                }
        return DM_OK;
    }
    if (ss) stop_state(pf, ss, t, 1);
    if (!ss || seg) {
        if (!seg) {     /* 7730deeb with no segment: stop everything */
            flush_from(pf, 0, t, t, 0);
            for (int k = 0; k < 3; k++)
                while (pf->lists[k]) { dm_segstate *s = pf->lists[k]; ss_abort(pf, s, t); pf->lists[k] = s->lnext; list_insert(pf, 9, s); }
            for (int k = 6; k < 9; k++)
                for (dm_segstate *s = pf->lists[k], *nx; s; s = nx) { nx = s->lnext; if (t <= s->mtlast) stop_state(pf, s, t, 1); }
            for (int k = 3; k < 6; k++) while (pf->lists[k]) stop_state(pf, pf->lists[k], t, 1);
            pch_reset_all(pf, dm_perf_latency_time(pf));    /* (7730e05b) */
        } else
            for (int k = 0; k < 9; k++)
                for (dm_segstate *s = pf->lists[k], *nx; s; s = nx) {
                    nx = s->lnext;
                    if (s->seg == seg && (k < 6 || t <= s->mtlast)) stop_state(pf, s, t, 1);
                }
    }
    return DM_OK;
}

/* 773053ec IsPlaying: S_OK while a started state of the segment (or the state itself) has played past now */
int dm_perf_is_playing(dm_perf *pf, dm_segment *seg, dm_segstate *ss)
{
    if (!seg && !ss) return DM_E_POINTER;
    mtime_t now = R2M(pf, clock_now(pf));
    for (int k = 0; k < 9; k++)
        for (dm_segstate *s = pf->lists[k]; s; s = s->lnext) {
            if (!s->started) continue;
            if (now < s->mtstart) break;
            if (now < s->mtlast && (s == ss || (seg && s->seg == seg))) return DM_OK;
        }
    return DM_FALSE;
}

/* GetTime */
void dm_perf_get_time(dm_perf *pf, rtime_t *rt, mtime_t *mt)
{
    rtime_t t = clock_now(pf);
    if (rt) *rt = t;
    if (mt) *mt = R2M(pf, t);
}

/* ------------------------------------------------------------------ the transport thread (7730eb7f) */
uint32_t dm_perf_transport(dm_perf *pf)
{
    pf->xprec = 0;
    /* (closed down: dmime's thread is gone until Init.  This one stays, and must leave where the transport had got to
     * alone: taken on from the old clock base, the first segment after Init would be played up to there at once) */
    if (pf->closed) return 100;
    const uint32_t opens = pf->opens;
    rtime_t now = clock_now(pf);
    mtime_t target = R2M(pf, now + (rtime_t)(uint32_t)(pf->prepare_ms * 10000));
    if (pf->tempochanged) {
        if (pf->target >= target) target = pf->target + 10;
        pf->tempochanged = 0;
    }
    if (pf->nextscan <= pf->prepared + 0x7800) tempo_scan(pf, pf->nextscan, 0, NULL, 1);   /* 7730c379 */
    if (pf->target < target) {
        do {
            int dirty = 0;
            pf->target = target;
            dm_segstate *p = pf->lists[3];
            /* the state whose end holds the target back with nothing left of it to play, and where it was */
            dm_segstate *held = NULL;
            mtime_t heldat = 0;
            const uint32_t inits = pf->inits;
            if (p && p->started) {
                mtime_t span = target - p->mtlast, avail = ss_avail(p, span);
                if (avail < span) { pf->target += avail - span; if (avail <= 0) { held = p; heldat = p->mtlast; } }
            }
            for (dm_segstate *c = pf->lists[4]; c; c = c->lnext) {
                if (!c->started) continue;
                if (c->mtstop == 0 || pf->target <= c->mtstop) {
                    mtime_t span = pf->target - c->mtlast, avail = ss_avail(c, span);
                    if (span <= avail) continue;
                    pf->target += avail - span;
                    if (avail <= 0) { held = c; heldat = c->mtlast; }
                } else pf->target = c->mtstop;
                dirty = 1;
            }
            for (;;) {
                ss_advance(pf, 3, pf->lists[3]);
                dm_segstate *h = pf->lists[3], *n = h ? h->lnext : NULL;
                if (!n || h->mtlast < n->mtstart) break;
                ss_abort2(pf, h, n->mtstart - 1, (n->flags >> 15) & 1);
                list_unlink(pf, 3, h); list_insert(pf, 6, h);
                track_control(pf);
                dm_segstate *h2 = pf->lists[3];
                if (!(h2->flags & (0x10000000 | SEGF_NOINVALIDATE))) invalidate(pf, h2->mtstart, 0);
            }
            ss_advance_list(pf, 4);
            ss_advance_list(pf, 5);
            /* (closed down - and maybe started again - while a script Init let the lock go: where the transport had
             * got to stays as CloseDown or Init left it, the target worked out here being on the old clock base) */
            if (pf->closed || pf->opens != opens) return 100;
            if (pf->inits != inits) held = NULL;    /* (a script Init let the lock go: it may be gone) */
            if (dirty) { ss_mark_dirty_all(pf); track_control(pf); }
            pf->prepared = pf->target;
            /* (a state already past its end - a file's start point beyond its length, lengths that wrap - holds the
             * target at or behind where it is: it plays nothing, so it never reports its end, and this loop never
             * leaves.  It is stopped where it stands.  Only a state with nothing left: one with something left
             * plays it, and a state whose stop sets the target is retired in the pass) */
            if ((pf->fixes & DM_FIX_GUARDS) && held && pf->target < target && pf->played && !pf->inplay) {
                int k = list_find(pf, held);
                if ((k == 3 || k == 4) && held->mtlast == heldat && pf->target <= held->mtlast)
                    stop_state(pf, held, held->mtlast, 1);
            }
        } while (pf->target < target);
    }
    rtime_t lat = dm_perf_latency_time(pf);
    for (int k = 0; k < 3; k++) {
        dm_segstate *s;
        while ((s = pf->lists[k]) && s->i64start <= lat + pf->bumper + (rtime_t)(uint32_t)(pf->prepare_ms * 10000) + 2000000) {
            pf->lists[k] = s->lnext; s->lnext = NULL;
            s->refs++;                  /* (held: a script Init in its first piece may let the lock go) */
            if (k == 0) start_primary(pf, s); else start_secondary(pf, s);
            /* a REFTIME start not due yet (past the horizon, or the latency time for a secondary) went back to its
             * list: it waits for a later pass (taking it again now would loop for ever) */
            const int wait = list_find(pf, s) == k;
            ss_unref(s);
            if (wait) break;
        }
    }
    for (int k = 6; k < 10; k++)
        for (dm_segstate *s = pf->lists[k], *nx; s; s = nx) {
            nx = s->lnext;
            if (s->rtlast < now - 10000000 && !s->inplay) { list_unlink(pf, k, s); ss_shutdown(s); }
        }
    dm_pmsg *n;
    while ((n = pf->notif.head) && n->rt < now - pf->notif_min) { q_pop(&pf->notif); pm_free(pf, n); }
    script_drain(pf);                   /* (the pass is over) */
    return 100;
}

/* Invalidate (7730e396) from the application */
void dm_perf_invalidate(dm_perf *pf, mtime_t mt, uint32_t flags)
{
    pf->xprec = pf->appxprec;
    invalidate(pf, mt, flags);
}

/* every state on the path that can be stopped, in all the lists, each held (stopping one changes the lists, and may let
 * go of another): in the caller's array of cap, or, with more, in one the caller frees; out of memory, those so far */
static dm_segstate **path_states(dm_perf *pf, const dm_audiopath *ap, dm_segstate **stack, int cap, int *n)
{
    dm_segstate **v = stack;
    *n = 0;
    for (int k = 0; k < 9; k++)
        for (dm_segstate *s = pf->lists[k]; s; s = s->lnext) {
            if (s->audiopath != ap || !s->canstop) continue;
            if (*n == cap) {
                dm_segstate **nv = v == stack ? malloc((size_t)cap * 2 * sizeof(*v)) : realloc(v, (size_t)cap * 2 * sizeof(*v));
                if (!nv) return v;
                if (v == stack) memcpy(nv, stack, (size_t)cap * sizeof(*v));
                v = nv; cap *= 2;
            }
            v[(*n)++] = s; s->refs++;
        }
    return v;
}
/* StopEx with an audiopath (77304bfb): every state on it that can be stopped, in all the lists; E_INVALIDARG when
 * there was none */
int dm_perf_stop_audiopath(dm_perf *pf, dm_audiopath *ap, mtime_t mt, uint32_t flags)
{
    int hr = DM_E_INVALIDARG;
    int n;
    dm_segstate *stack[64], **v = path_states(pf, ap, stack, 64, &n);
    for (int i = 0; i < n; i++) { hr = dm_perf_stop(pf, NULL, v[i], mt, flags); ss_unref(v[i]); }
    if (v != stack) free(v);
    return hr;
}

/* ------------------------------------------------------------------ SetTrackConfig / SetPChannelsUsed */
static const dm_guid DM_GUID_NULL_ = { 0, 0, 0, { 0 } };
static const dm_guid DM_GUID_ALL_OBJECTS_ = { 0xaa114de5, 0xc262, 0x4169, { 0xa1, 0xc8, 0x23, 0xd6, 0x98, 0xcc, 0x73, 0xb5 } };
static int geq(const dm_guid *a, const dm_guid *b) { return !memcmp(a, b, sizeof(*a)); }

/* 77311975: the index-th track of the class (GUID_NULL: any) in the group */
static dm_segtrack *seg_track_by_class(dm_segment *s, const dm_guid *c, uint32_t group, uint32_t index)
{
    for (int i = 0; i < s->ntracks; i++) {
        dm_segtrack *t = &s->tracks[i];
        if (!(t->group & group) || !(geq(c, &DM_GUID_NULL_) || geq(c, &t->t->clsid))) continue;
        if (!index) return t;
        index--;
    }
    return NULL;
}
int dm_segment_set_trackconfig(dm_segment *s, const dm_guid *clsid, uint32_t group, uint32_t index, uint32_t on, uint32_t off)
{
    if (geq(clsid, &DM_GUID_NULL_)) return DM_E_INVALIDARG;
    int hr = DMUS_E_TRACK_NOT_FOUND;
    uint32_t last = index, i = index == DM_SEG_ALLTRACKS ? 0 : index;
    for (dm_segtrack *t = seg_track_by_class(s, clsid, group, i); t; t = seg_track_by_class(s, clsid, group, i)) {
        hr = DM_OK;
        t->config = (t->config & ~off) | on;
        if (++i > last) break;
    }
    return hr;
}

/* 77315d02: the same over a state's tracks (GUID_All_Objects: any class) */
static sstrack *ss_track_by_class(dm_segstate *ss, const dm_guid *c, uint32_t group, uint32_t index)
{
    for (int i = 0; i < ss->ntr; i++) {
        sstrack *e = &ss->tr[i];
        if (!(e->group & group) || !(geq(c, &DM_GUID_ALL_OBJECTS_) || geq(c, &e->t->clsid))) continue;
        if (!index) return e;
        index--;
    }
    return NULL;
}
int dm_segstate_set_trackconfig(dm_segstate *ss, const dm_guid *clsid, uint32_t group, uint32_t index, uint32_t on, uint32_t off)
{
    if (geq(clsid, &DM_GUID_NULL_)) return DM_E_INVALIDARG;
    int hr = DMUS_E_TRACK_NOT_FOUND, fix = ss->perf && (ss->perf->fixes & DM_FIX_STATE_TRACKCONFIG);
    uint32_t last = index, i = index == DM_SEG_ALLTRACKS ? 0 : index;
    /* the original looks up with the index as given every time */
    for (sstrack *e = ss_track_by_class(ss, clsid, group, fix ? i : index); e; e = ss_track_by_class(ss, clsid, group, fix ? i : index)) {
        hr = DM_OK;
        e->cfg = (e->cfg & ~off) | on;
        if (++i > last) break;
    }
    return hr;
}

int dm_segment_add_pchannels(dm_segment *s, const uint32_t *pch, uint32_t n)
{
    uint32_t *add = malloc((n ? n : 1) * sizeof(*add)), k = 0;
    if (!add) return DM_E_OUTOFMEMORY;
    for (uint32_t i = 0; i < n; i++) {
        int have = 0;
        for (int j = 0; j < s->npchs && !have; j++) have = s->pchs[j] == pch[i];
        if (!have) add[k++] = pch[i];
    }
    uint32_t *all = realloc(s->pchs, (s->npchs + k ? s->npchs + k : 1) * sizeof(*all));
    if (!all) { free(add); return DM_E_OUTOFMEMORY; }
    memcpy(all + s->npchs, add, k * sizeof(*all));
    s->pchs = all; s->npchs += k;
    free(add);
    return DM_OK;
}

/* the index-th track of the class among a state's tracks (GetObjectInPath DMUS_PATH_SEGMENT_TRACK) */
dm_track *dm_segstate_track(dm_segstate *ss, const dm_guid *clsid, uint32_t index)
{
    sstrack *e = ss_track_by_class(ss, clsid, 0xffffffff, index);
    return e ? e->t : NULL;
}
