/* midiStream on reDM's MIDI device (midihook.c).
 *
 * Streams on the reDM device: buffers of MIDIEVENTs (delta ticks, stream id, event, long data) queued with
 * midiStreamOut and played by a thread per stream, in stream time (it stops while paused).  Ticks follow the time
 * division (PPQN with the current tempo, or SMPTE frames) and MEVT_TEMPO events.  A stream opens paused; Stop and
 * midiOutReset return the queued buffers; MOM_DONE goes out when a buffer is finished, MOM_POSITIONCB for events
 * with MEVT_F_CALLBACK. */
#include "midihook_int.h"
#include <stdio.h>
#include <string.h>
#include <stddef.h>

typedef struct { UINT msg; DWORD_PTR p1; } pending_cb;
struct rm_stream {
    rm_midiout *o;
    CRITICAL_SECTION cs;
    HANDLE thread, wake;
    volatile LONG quit, closing;    /* (closing: midiStreamClose has begun, nothing more is taken) */
    pending_cb cbs[64]; int icb, ncb;   /* the callbacks the thread is sending: [icb, ncb) still to go (cs) */
    int sending;                    /* the thread is at them, or in the last one of them (cs) */
    /* the MOM_DONEs of a Stop, Reset or Close: [iback, nback) still to go (cs).  (room for Stops in one another's
     * callbacks, each with a full queue) */
    pending_cb back[512]; int iback, nback;
    DWORD at[8];                    /* the threads in one of those, or in one of the stream thread's sent for it (cs) */
    int running;
    DWORD timediv, tempo;           /* MIDIPROP values: ticks per quarter note (or SMPTE), microseconds per quarter */
    LPMIDIHDR q[64]; int nq;        /* queued buffers, oldest first */
    DWORD ofs;                      /* next event in q[0] */
    double due_us;                  /* stream time of the next event (its delta already added) */
    int have_due;
    double base_us;                 /* stream time accumulated before the current run */
    LARGE_INTEGER run_start, qpf;
    double last_us;                 /* stream time of the last event played */
    DWORD ticks;                    /* tick position of that event */
};

/* (the last one out, rl_midi_drop) */
void rl_midistream_free(rm_stream *st)
{
    CloseHandle(st->thread);            /* (not before: a Stop on another thread may be waiting on it) */
    CloseHandle(st->wake);
    DeleteCriticalSection(&st->cs);
    free(st->o);
    free(st);
}
static void stream_drop(rm_stream *st) { if (st) rl_midi_drop(st->o); }
static rm_stream *stream_hold(HMIDISTRM h)
{
    rm_midiout *o = rl_midi_hold((HMIDIOUT)h);
    if (o && o->st) return o->st;
    rl_midi_drop(o);
    return NULL;
}

static double tick_us(rm_stream *st)
{
    if (st->timediv & 0x8000) {     /* SMPTE: -frames per second, ticks per frame */
        int fps = -(signed char)(st->timediv >> 8), tpf = st->timediv & 0xff;
        if (fps == 29) fps = 30;
        return fps > 0 && tpf > 0 ? 1e6 / ((double)fps * tpf) : 1000.0;
    }
    DWORD tpq = st->timediv & 0x7fff;
    return (double)st->tempo / (tpq ? tpq : 96);
}

static double stream_now(rm_stream *st)
{
    if (!st->running) return st->base_us;
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return st->base_us + (double)(c.QuadPart - st->run_start.QuadPart) * 1e6 / (double)st->qpf.QuadPart;
}

/* finish the head buffer (lock held): collect its MOM_DONE */
static void finish_head(rm_stream *st, pending_cb *cbs, int *ncb)
{
    LPMIDIHDR h = st->q[0];
    memmove(st->q, st->q + 1, (size_t)(--st->nq) * sizeof(*st->q));
    st->ofs = 0;
    st->have_due = 0;
    h->dwFlags &= ~MHDR_INQUEUE;
    h->dwFlags |= MHDR_DONE;
    if (*ncb < 64) { cbs[*ncb].msg = MOM_DONE; cbs[*ncb].p1 = (DWORD_PTR)h; (*ncb)++; }
}

/* play everything due (lock held); returns the wait in ms until the next event, INFINITE when idle */
static DWORD stream_pump(rm_stream *st, pending_cb *cbs, int *ncb)
{
    while (st->running && st->nq) {
        /* (room for this event's callbacks, a position and a MOM_DONE: when the list is full the thread hands it out
         * and comes straight back, rather than lose a MOM_DONE a game waits for) */
        if (*ncb > 64 - 2) return 0;
        LPMIDIHDR h = st->q[0];
        const BYTE *d = (const BYTE *)h->lpData;
        DWORD n = h->dwBytesRecorded;
        if (st->ofs + 12 > n) { finish_head(st, cbs, ncb); continue; }
        const MIDIEVENT *e = (const MIDIEVENT *)(d + st->ofs);
        if (!st->have_due) { st->due_us += e->dwDeltaTime * tick_us(st); st->have_due = 1; }
        double now = stream_now(st);
        if (st->due_us > now) {
            double w = (st->due_us - now) / 1000.0;
            return w < 1 ? 1 : (DWORD)w;
        }
        st->ticks += e->dwDeltaTime;
        st->last_us = st->due_us;
        DWORD ev = e->dwEvent, len = 12;
        if (ev & MEVT_F_LONG) {
            DWORD l = ev & 0xffffff;
            len = 12 + ((l + 3) & ~3u);
            if (st->ofs + 12 + l > n) { finish_head(st, cbs, ncb); continue; }
            /* (the flag is in the type's byte) */
            if (MEVT_EVENTTYPE(ev & ~MEVT_F_CALLBACK) == MEVT_LONGMSG) rl_midi_send_long(d + st->ofs + 12, l, NULL);
        } else {
            switch (MEVT_EVENTTYPE(ev & ~MEVT_F_CALLBACK)) {
            case MEVT_SHORTMSG: {
                BYTE m[3] = { (BYTE)ev, (BYTE)(ev >> 8), (BYTE)(ev >> 16) };
                if (m[0] < 0x80) { m[2] = m[1]; m[1] = m[0]; m[0] = st->o->running; }
                else if (m[0] < 0xf0) st->o->running = m[0];
                if (m[0] >= 0x80 && m[0] < 0xf0) rl_midi_send(m, (m[0] & 0xe0) == 0xc0 ? 2 : 3);
                break;
            }
            case MEVT_TEMPO: if (ev & 0xffffff) st->tempo = ev & 0xffffff; break;
            default: break;     /* MEVT_NOP */
            }
        }
        if ((ev & MEVT_F_CALLBACK) && *ncb < 64) {
            h->dwOffset = st->ofs;
            cbs[*ncb].msg = MOM_POSITIONCB; cbs[*ncb].p1 = (DWORD_PTR)h; (*ncb)++;
        }
        st->ofs += len;
        st->have_due = 0;
        if (st->ofs >= n) finish_head(st, cbs, ncb);
    }
    return INFINITE;
}

/* the callbacks of the thread's batch that have not gone out, in order, whichever thread sends them; or (back) those of the
 * buffers given back, by whichever call is the innermost: a Close from one of a Stop's sends the rest before MOM_CLOSE */
static void cbs_send(rm_stream *st, int back)
{
    for (;;) {
        EnterCriticalSection(&st->cs);
        int *i = back ? &st->iback : &st->icb;
        const int more = *i < (back ? st->nback : st->ncb);
        const pending_cb c = more ? (back ? st->back : st->cbs)[(*i)++] : (pending_cb){ 0 };
        int k = 0;
        const int mark = more && (back || GetCurrentThreadId() != GetThreadId(st->thread));
        if (mark) {
            while (k < 8 && st->at[k]) k++;
            if (k < 8) st->at[k] = GetCurrentThreadId();
        }
        LeaveCriticalSection(&st->cs);
        if (!more) return;
        rl_midi_callback(st->o, c.msg, c.p1);
        if (mark && k < 8) {
            EnterCriticalSection(&st->cs);
            st->at[k] = 0;
            LeaveCriticalSection(&st->cs);
        }
    }
}

static DWORD WINAPI stream_thread(LPVOID p)
{
    rm_stream *st = p;
    timeBeginPeriod(1);
    while (!st->quit) {
        EnterCriticalSection(&st->cs);
        st->icb = st->ncb = 0;
        DWORD w = stream_pump(st, st->cbs, &st->ncb);
        const int any = st->sending = st->ncb > 0;
        LeaveCriticalSection(&st->cs);
        if (any) {
            cbs_send(st, 0);
            EnterCriticalSection(&st->cs);
            st->sending = 0;
            LeaveCriticalSection(&st->cs);
            continue;                   /* callbacks may have queued more */
        }
        if (w) WaitForSingleObject(st->wake, w);
    }
    timeEndPeriod(1);
    /* closed from one of our own callbacks, or a callback outlived the close's wait: free it here */
    stream_drop(st);
    return 0;
}

/* the callbacks the thread had begun to send are out: a game may free its buffers once Stop, Reset or Close returns, and
 * what their callbacks are given goes with a Close.  Called from one of them, the rest go out here; another thread waits
 * for the stream's to be through, `ms` at most (it may be stuck in one, or wait for a lock the caller holds), then sends
 * what is left.  0: still in one */
static int batch_finish(rm_stream *st, DWORD ms)
{
    int busy = 0;
    if (GetCurrentThreadId() != GetThreadId(st->thread))
        for (DWORD t0 = GetTickCount(); ; ) {
            EnterCriticalSection(&st->cs);
            busy = st->sending;
            LeaveCriticalSection(&st->cs);
            /* (its handle: the thread is gone when the process ends) */
            if (!busy || GetTickCount() - t0 >= ms || WaitForSingleObject(st->thread, 1) == WAIT_OBJECT_0) break;
        }
    cbs_send(st, 0);
    return !busy;
}

/* and those another thread's Stop is sending, of the same buffers: a fifth of a second at most */
static void back_finish(rm_stream *st)
{
    for (const DWORD t0 = GetTickCount(); ; ) {
        int busy = 0;
        EnterCriticalSection(&st->cs);
        for (int k = 0; k < 8; k++) busy |= st->at[k] && st->at[k] != GetCurrentThreadId();
        LeaveCriticalSection(&st->cs);
        if (!busy || GetTickCount() - t0 >= 200) return;
        Sleep(1);
    }
}

/* return every queued buffer (Stop / Reset / Close) and silence; for a Reset the controllers too, before the game hears of
 * it; position back to 0.  0: a callback is stuck (above) */
static int stream_flush(rm_stream *st, DWORD ms, int reset)
{
    pending_cb cbs[64];             /* (as many as the queue holds: q[64]) */
    int ncb = 0;
    EnterCriticalSection(&st->cs);
    st->running = 0;
    if (reset) st->o->running = 0;
    while (st->nq) finish_head(st, cbs, &ncb);
    st->nback -= st->iback;
    memmove(st->back, st->back + st->iback, (size_t)st->nback * sizeof(*st->back));
    st->iback = 0;
    for (int i = 0; i < ncb && st->nback < 512; i++) st->back[st->nback++] = cbs[i];
    st->base_us = 0; st->due_us = 0; st->have_due = 0; st->ticks = 0; st->ofs = 0; st->last_us = 0;
    LeaveCriticalSection(&st->cs);
    rl_midi_all_off();
    if (reset) rl_midi_controllers_off();
    const int idle = batch_finish(st, ms);
    cbs_send(st, 1);
    back_finish(st);
    return idle;
}

/* the same for a Stop or a Reset (the stream held: one of the callbacks may close it) */
void rl_midistream_stop(rm_stream *st, int reset)
{
    stream_flush(st, 200, reset);
    SetEvent(st->wake);
}

static MMRESULT (WINAPI *s_open)(LPHMIDISTRM, LPUINT, DWORD, DWORD_PTR, DWORD_PTR, DWORD);
static MMRESULT (WINAPI *s_out)(HMIDISTRM, LPMIDIHDR, UINT);
static MMRESULT (WINAPI *s_restart)(HMIDISTRM);
static MMRESULT (WINAPI *s_pause)(HMIDISTRM);
static MMRESULT (WINAPI *s_stop)(HMIDISTRM);
static MMRESULT (WINAPI *s_close)(HMIDISTRM);
static MMRESULT (WINAPI *s_prop)(HMIDISTRM, LPBYTE, DWORD);
static MMRESULT (WINAPI *s_pos)(HMIDISTRM, LPMMTIME, UINT);

static MMRESULT WINAPI hs_open(LPHMIDISTRM ph, LPUINT dev, DWORD n, DWORD_PTR cb, DWORD_PTR inst, DWORD fl)
{
    UINT d = dev ? *dev : 0;
    ENTER();
    MMRESULT r;
    if (!_d && dev && rl_midi_is_ours(d)) {
        r = MMSYSERR_NOMEM;
        rm_midiout *o = calloc(1, sizeof(*o));
        rm_stream *st = calloc(1, sizeof(*st));
        if (o && st && ph) {
            o->cb = cb; o->inst = inst; o->flags = fl; o->volume = 0xffffffff; o->st = st;
            o->refs = 3;                /* the handle, the stream thread and this call */
            st->o = o; st->timediv = 96; st->tempo = 500000;
            InitializeCriticalSection(&st->cs);
            QueryPerformanceFrequency(&st->qpf);
            st->wake = CreateEventA(NULL, FALSE, FALSE, NULL);
            if (st->wake) r = rl_midi_add(o);   /* (without it the stream thread's wait fails at once: a spin) */
            if (!r) {
                st->thread = CreateThread(NULL, 0, stream_thread, st, 0, NULL);
                if (!st->thread) {      /* (nothing would ever play, nor any buffer come back) */
                    LOG_INFO("midi: cannot start the stream thread (%lu)", (unsigned long)GetLastError());
                    rl_midi_remove(o);
                    r = MMSYSERR_NOMEM;
                }
            }
            if (!r) {
                SetThreadPriority(st->thread, THREAD_PRIORITY_TIME_CRITICAL);
                *ph = (HMIDISTRM)o;
                *dev = rl_midi_real_devs();
                rl_midi_callback(o, MOM_OPEN, 0);
                stream_drop(st);
            }
        }
        if (r) {
            if (st && o && ph) DeleteCriticalSection(&st->cs);     /* (made only then) */
            if (st) { if (st->wake) CloseHandle(st->wake); free(st); }
            free(o);
            if (!ph) r = MMSYSERR_INVALPARAM;
        }
        LOG_INFO("midi: midiStreamOpen(%d) -> reDM GM Synth (%u)", (int)d, r);
    } else r = s_open(ph, dev, n, cb, inst, fl);
    LEAVE();
    TRACE("midi: %smidiStreamOpen(dev %d, %lu, callback %p, flags %lx) -> %u handle %p", IND, (int)d, (unsigned long)n,
          (void *)cb, (unsigned long)fl, r, ph && !r ? (void *)*ph : NULL);
    return r;
}
static MMRESULT WINAPI hs_out(HMIDISTRM h, LPMIDIHDR hd, UINT sz)
{
    char x[200];
    const unsigned long n = g_cfg.midi_trace && hd ? hd->dwBytesRecorded : 0;   /* (its MOM_DONE may free it) */
    if (g_cfg.midi_trace && hd && hd->lpData) rl_midi_hexs(x, sizeof(x), (const BYTE *)hd->lpData, hd->dwBytesRecorded < 48 ? hd->dwBytesRecorded : 48); else x[0] = 0;
    ENTER();
    MMRESULT r;
    rm_stream *st = stream_hold(h);
    if (st) {
        if (!hd || !hd->lpData || sz < offsetof(MIDIHDR, dwOffset) || hd->dwBytesRecorded > hd->dwBufferLength) r = MMSYSERR_INVALPARAM;
        else if (!(hd->dwFlags & MHDR_PREPARED)) r = MIDIERR_UNPREPARED;
        else if (hd->dwFlags & MHDR_INQUEUE) r = MIDIERR_STILLPLAYING;
        else {
            EnterCriticalSection(&st->cs);
            if (st->closing) r = MMSYSERR_INVALHANDLE;      /* (from a MOM_DONE of its close: it would never come back) */
            else if (st->nq < 64) {
                hd->dwFlags = (hd->dwFlags & ~MHDR_DONE) | MHDR_INQUEUE;
                st->q[st->nq++] = hd;
                r = 0;
            } else r = MMSYSERR_NOMEM;
            LeaveCriticalSection(&st->cs);
            SetEvent(st->wake);
        }
    } else r = s_out(h, hd, sz);
    stream_drop(st);
    LEAVE();
    TRACE("midi: %smidiStreamOut(%p, %lu bytes) -> %u: %s", IND, (void *)h, n, r, x);
    return r;
}
static MMRESULT WINAPI hs_restart(HMIDISTRM h)
{
    ENTER();
    MMRESULT r = 0;
    rm_stream *st = stream_hold(h);
    if (st) {
        EnterCriticalSection(&st->cs);
        if (!st->running) { QueryPerformanceCounter(&st->run_start); st->running = 1; }
        LeaveCriticalSection(&st->cs);
        SetEvent(st->wake);
    } else r = s_restart(h);
    stream_drop(st);
    LEAVE();
    TRACE("midi: %smidiStreamRestart(%p) -> %u", IND, (void *)h, r);
    return r;
}
static MMRESULT WINAPI hs_pause(HMIDISTRM h)
{
    ENTER();
    MMRESULT r = 0;
    rm_stream *st = stream_hold(h);
    if (st) {
        EnterCriticalSection(&st->cs);
        if (st->running) { st->base_us = stream_now(st); st->running = 0; }
        LeaveCriticalSection(&st->cs);
        SetEvent(st->wake);
    } else r = s_pause(h);
    stream_drop(st);
    LEAVE();
    TRACE("midi: %smidiStreamPause(%p) -> %u", IND, (void *)h, r);
    return r;
}
static MMRESULT WINAPI hs_stop(HMIDISTRM h)
{
    ENTER();
    MMRESULT r = 0;
    rm_stream *st = stream_hold(h);
    if (st) rl_midistream_stop(st, 0);
    else r = s_stop(h);
    stream_drop(st);
    LEAVE();
    TRACE("midi: %smidiStreamStop(%p) -> %u", IND, (void *)h, r);
    return r;
}
static void stream_close(rm_midiout *o)
{
    rm_stream *st = o->st;
    const int idle = stream_flush(st, 2000, 0);
    InterlockedExchange(&st->quit, 1);
    SetEvent(st->wake);
    if (GetCurrentThreadId() != GetThreadId(st->thread)) WaitForSingleObject(st->thread, idle ? 2000 : 0);
    rl_midi_remove(o);
    rl_midi_callback(o, MOM_CLOSE, 0);
    stream_drop(st);    /* (the thread may still be running, closed from its callback or stuck in one: then it frees) */
}
static MMRESULT WINAPI hs_close(HMIDISTRM h)
{
    ENTER();
    MMRESULT r = 0;
    rm_stream *st = stream_hold(h);
    if (st) {               /* (closed again from a callback of its close: that one is at it) */
        if (InterlockedExchange(&st->closing, 1)) r = MMSYSERR_INVALHANDLE;
        else stream_close(st->o);
    }
    else r = s_close(h);
    stream_drop(st);
    LEAVE();
    TRACE("midi: %smidiStreamClose(%p) -> %u", IND, (void *)h, r);
    return r;
}
static MMRESULT WINAPI hs_prop(HMIDISTRM h, LPBYTE p, DWORD fl)
{
    ENTER();
    MMRESULT r;
    rm_stream *st = stream_hold(h);
    if (st) {
        DWORD what = fl & ~(MIDIPROP_GET | MIDIPROP_SET);
        if (!p || !(fl & (MIDIPROP_GET | MIDIPROP_SET)) || (fl & MIDIPROP_GET && fl & MIDIPROP_SET)) r = MMSYSERR_INVALPARAM;
        else if (what != MIDIPROP_TIMEDIV && what != MIDIPROP_TEMPO) r = MMSYSERR_INVALPARAM;
        else {
            DWORD *v = &((DWORD *)p)[1];
            EnterCriticalSection(&st->cs);
            DWORD *field = what == MIDIPROP_TEMPO ? &st->tempo : &st->timediv;
            r = 0;
            if (fl & MIDIPROP_GET) *v = *field;
            else if (what == MIDIPROP_TIMEDIV && st->running) r = MMSYSERR_INVALPARAM;     /* only while stopped / paused */
            else *field = *v ? *v : *field;
            LeaveCriticalSection(&st->cs);
        }
    } else r = s_prop(h, p, fl);
    stream_drop(st);
    LEAVE();
    unsigned long v = p ? (unsigned long)((DWORD *)p)[1] : 0;
    TRACE("midi: %smidiStreamProperty(%p, flags %lx) -> %u value %lu", IND, (void *)h, (unsigned long)fl, r, v);
    return r;
}
static MMRESULT WINAPI hs_pos(HMIDISTRM h, LPMMTIME t, UINT sz)
{
    ENTER();
    MMRESULT r;
    rm_stream *st = stream_hold(h);
    if (st) {
        if (!t || sz < sizeof(MMTIME)) r = MMSYSERR_INVALPARAM;
        else {
            EnterCriticalSection(&st->cs);
            double now = stream_now(st);
            if (t->wType == TIME_TICKS) {
                /* the last event's tick plus the ticks elapsed since it */
                double tu = tick_us(st);
                t->u.ticks = st->ticks + (now > st->last_us ? (DWORD)((now - st->last_us) / tu) : 0);
            } else { t->wType = TIME_MS; t->u.ms = (DWORD)(now / 1000.0); }
            LeaveCriticalSection(&st->cs);
            r = 0;
        }
    } else r = s_pos(h, t, sz);
    stream_drop(st);
    LEAVE();
    if (g_cfg.log_level >= 3) TRACE("midi: %smidiStreamPosition(%p) -> %u", IND, (void *)h, r);
    return r;
}

void rl_midistream_hook(HMODULE mm)
{
    HOOK("midiStreamOpen", s_open, hs_open);
    HOOK("midiStreamOut", s_out, hs_out);
    HOOK("midiStreamRestart", s_restart, hs_restart);
    HOOK("midiStreamPause", s_pause, hs_pause);
    HOOK("midiStreamStop", s_stop, hs_stop);
    HOOK("midiStreamClose", s_close, hs_close);
    HOOK("midiStreamProperty", s_prop, hs_prop);
    HOOK("midiStreamPosition", s_pos, hs_pos);
}
