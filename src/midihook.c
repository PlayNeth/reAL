/* winmm MIDI / MCI hooks.
 *
 * Games older than DirectMusic (Claw, ...) play music through winmm: the midiOut / midiStream API or the MCI
 * sequencer.  reAL is loaded into those games anyway (dsound.dll), or by reAL's winmm.dll in a game that has no use
 * for DirectSound, and hooks the system winmm's functions in place, like the COM hooks for DirectMusic: what winmm
 * calls inside itself (the MCI sequencer playing a file) comes through too.
 *
 * miditrace=true: every call is logged with its arguments and result and passed on unchanged.  Calls winmm makes
 * internally while serving another one (the MCI sequencer driving midiOut, a stream thread) are indented. */
#include "real.h"
#include <mmsystem.h>
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include <math.h>

static __thread int t_depth;
#define IND (_d ? "    " : "")
#define ENTER() int _d = t_depth++
#define LEAVE() (t_depth--)

static void hexs(char *out, int n, const BYTE *p, DWORD len)
{
    int o = 0;
    out[0] = 0;
    for (DWORD i = 0; i < len && o + 4 < n; i++) o += snprintf(out + o, n - o, "%02x ", p[i]);
    if (len * 3 >= (DWORD)n - 4 && o + 4 < n) snprintf(out + o, n - o, "...");
}

/* ------------------------------------------------------------------ the reDM MIDI device
 * midi=true: a General MIDI software synth device, "reDM GM Synth", added after the system's MIDI outputs and
 * standing in for the MIDI mapper.  It is reDM's synth (Microsoft's DLS synth) with the instruments of gm.dls (or
 * gmdls=) the Microsoft GS Wavetable synth has, playing through reAL like any game sound.  An instrument goes into
 * the synth when the music first asks for its program, not all at once: the collection stays loaded either way, and
 * a large SoundFont would otherwise sit in memory twice. */
#include "music/dmhost.h"

typedef struct rm_stream rm_stream;
typedef struct {
    DWORD_PTR cb, inst;
    DWORD flags;
    DWORD volume;
    BYTE running;               /* running status */
    rm_stream *st;              /* a midiStream handle */
    volatile LONG refs;         /* a midiOut handle's: itself and the calls in progress, its opening too (a stream has owners) */
} rm_midiout;

static dm_host *s_host;
static CRITICAL_SECTION s_mcs;
static rm_midiout *s_outs[16];
static const char RM_NAME[] = "reDM GM Synth";

static rm_midiout *ours(HMIDIOUT h)
{
    if (!h) return NULL;
    for (int i = 0; i < 16; i++) if (s_outs[i] && (HMIDIOUT)s_outs[i] == h) return s_outs[i];
    return NULL;
}

static int s_host_failed;     /* don't retry on every message; midiOutOpen tries again */
static CRITICAL_SECTION s_scs;  /* the synth in use: a message, a volume change, a new synth (midirate=auto) */
static dm_collection *s_gm;     /* the GM collection (a reference for the process) */
static uint32_t s_have[4];      /* the programs whose instruments are in the synth */
static int32_t s_vol_mb_l, s_vol_mb_r;  /* midiOutSetVolume's L/R, once set */
static int s_vol_set;

/* (s_scs held) the instruments of a program, once */
static void need_program(dm_host *h, uint32_t prog)
{
    if (!s_gm || (s_have[prog >> 5] >> (prog & 31) & 1)) return;
    s_have[prog >> 5] |= 1u << (prog & 31);
    dm_host_download_program(h, s_gm, prog);
}

/* Microsoft's GS synth's voices: Vista's and later's opens its DLS synth without port parameters, so 32 (and the
 * synth's 8 spare, which msynth makes a quarter of these); XP's swmidi.sys has 48 (and 6 spare: msynth_set_xp) */
static uint32_t midi_voices(void) { return g_cfg.midi_xp ? 48 : 32; }

/* a new synth as midisynth= has it: no reverb on XP's, which has none; resampled as that Windows' audio engine does
 * (resampler= is ALchemy's way with DirectSound buffers, which never played this); and XP's goes round the limiter,
 * to be cut off at full scale as XP's kmixer cut it (its loud music clips: with the fixes it's limited instead) */
static void host_setup(dm_host *h)
{
    dm_host_set_reverb(h, g_cfg.midi_reverb && !g_cfg.midi_xp);
    dm_host_set_xp(h, g_cfg.midi_xp);
    dm_host_set_gsbank(h, 1);
    dm_host_set_interp(h, g_cfg.midi_xp ? RL_INTERP_SINC_XP : RL_INTERP_SINC);
    dm_host_set_unlimited(h, g_cfg.midi_xp && !g_cfg.fixes);
}

static dm_host *midi_host(void)
{
    if (s_host || s_host_failed) return s_host;
    EnterCriticalSection(&s_mcs);           /* two first uses at once must not make two synths */
    if (s_host || s_host_failed) { LeaveCriticalSection(&s_mcs); return s_host; }
    dm_host *h = dm_host_new(g_cfg.midi_rate ? (uint32_t)g_cfg.midi_rate : DM_HOST_RATE_OUTPUT, midi_voices(), 1);
    if (!h) {
        s_host_failed = 1;
        LeaveCriticalSection(&s_mcs);
        LOG_INFO("midi: cannot start the synth (no audio device?)");
        return NULL;
    }
    /* set up before other threads see it (s_mcs, then s_scs: nothing takes them the other way round) */
    host_setup(h);
    const char *gm = g_cfg.midi_xp ? dm_gm_dls_path_ms() : dm_gm_dls_path();
    EnterCriticalSection(&s_scs);
    if (!s_gm && gm[0]) s_gm = dm_collection_from_file(gm, 1);
    if (s_gm) {
        need_program(h, 0);     /* (notes before any program change, and drum kit 0) */
        LOG_INFO("midi: %s: %d instruments, each program's going into the synth as the music first uses it", gm,
                 dls_count(s_gm));
    } else if (!gm[0]) LOG_INFO("midi: no GM collection: the synth has no instruments; midisynth=xp needs Microsoft's gm.dls");
    else LOG_INFO("midi: no GM collection (%s): the synth has no instruments; set gmdls= to a DLS file", gm);
    if (s_vol_set) dm_host_set_lr_volume(h, s_vol_mb_l, s_vol_mb_r);
    s_host = h;
    LeaveCriticalSection(&s_scs);
    LeaveCriticalSection(&s_mcs);
    return h;
}

/* (s_scs held) midirate=auto and the output at another rate than the synth's (outrate=game following a SetFormat):
 * a new synth at the output's, with the programs downloaded again and what the old one was told.  Notes sounding at
 * that moment stop. */
static dm_host *follow_rate(dm_host *old)
{
    static uint32_t failed;     /* a rate a synth could not be made at: not tried again on every message */
    const uint32_t was = dm_host_rate(old), want = dm_host_output_rate(old);
    if (want == failed) return old;
    dm_host *h = dm_host_new(DM_HOST_RATE_OUTPUT, midi_voices(), 1);
    if (!h) {
        failed = want;
        LOG_INFO("midi: the output runs at %u Hz now, but no synth could be made at it: it stays at %u Hz", want, was);
        return old;
    }
    host_setup(h);
    if (s_vol_set) dm_host_set_lr_volume(h, s_vol_mb_l, s_vol_mb_r);
    const uint32_t have[4] = { s_have[0], s_have[1], s_have[2], s_have[3] };
    memset(s_have, 0, sizeof(s_have));
    for (uint32_t p = 0; p < 128; p++) if (have[p >> 5] >> (p & 31) & 1) need_program(h, p);
    dm_host_take_state(h, old);     /* what the old synth was told: programs, controllers, events still to come */
    s_host = h;
    dm_host_free(old);
    LOG_INFO("midi: the output runs at %u Hz now: the synth with it (was %u Hz)", dm_host_rate(h), was);
    return h;
}

static void midi_send(const BYTE *m, uint32_t len)
{
    if (!midi_host()) return;
    EnterCriticalSection(&s_scs);
    dm_host *h = s_host;
    if (h && !g_cfg.midi_rate && dm_host_output_rate(h) != dm_host_rate(h)) h = follow_rate(h);
    if (h) {
        if (len >= 2 && (m[0] & 0xf0) == 0xc0) need_program(h, m[1] & 0x7f);
        dm_host_midi(h, m, len);
    }
    LeaveCriticalSection(&s_scs);
}

/* The device opened again plays as new: programs, banks, controllers and a GS reset from before are gone, for a stream too
 * (Windows 11's: tests/banktest.c again).  Another handle on it leaves it as it is: Windows 11 has one at a time
 * (MMSYSERR_ALLOCATED), here they share the synth */
static void midi_opened(const rm_midiout *o)        /* (s_mcs held since it took its place, so one alone can't wipe the next) */
{
    s_host_failed = 0;                  /* (there may be an output now) */
    if (!midi_host()) return;
    for (int i = 0; i < 16; i++) if (s_outs[i] && s_outs[i] != o) return;
    EnterCriticalSection(&s_scs);
    if (s_host) dm_host_midi_fresh(s_host);
    LeaveCriticalSection(&s_scs);
}

/* (the game's callback runs at depth 0: what it calls is the game's own call, not winmm's inside another one, and
 * sees reDM's device as the game does; MOM_OPEN, MOM_DONE and MOM_CLOSE go out from inside the call causing them) */
static void callback(rm_midiout *o, UINT msg, DWORD_PTR p1)
{
    static BOOL (WINAPI *dcb)(DWORD_PTR, DWORD, HDRVR, DWORD, DWORD_PTR, DWORD_PTR, DWORD_PTR);
    if ((o->flags & CALLBACK_TYPEMASK) == CALLBACK_NULL) return;
    if (!dcb) *(FARPROC *)&dcb = GetProcAddress(GetModuleHandleA("winmm.dll"), "DriverCallback");
    if (!dcb) return;
    const int depth = t_depth;
    t_depth = 0;
    dcb(o->cb, HIWORD(o->flags & CALLBACK_TYPEMASK), (HDRVR)o, msg, o->inst, p1, 0);
    t_depth = depth;
}

static UINT real_devs(void);
static int is_rm_id(UINT_PTR id)
{
    if (!g_cfg.midi) return 0;
    if (id == MIDI_MAPPER || id == 0xffff) return 1;
    return id == real_devs();
}

static void fill_caps(MIDIOUTCAPSW *w, MIDIOUTCAPSA *a)
{
    WORD mid = 1, pid = 102;    /* MM_MICROSOFT, MM_MSFT_GENERIC_MIDISYNTH */
    DWORD support = MIDICAPS_VOLUME | MIDICAPS_LRVOLUME;
    if (w) {
        memset(w, 0, sizeof(*w));
        w->wMid = mid; w->wPid = pid; w->vDriverVersion = 0x0100;
        MultiByteToWideChar(CP_ACP, 0, RM_NAME, -1, w->szPname, MAXPNAMELEN);
        w->wTechnology = MOD_SWSYNTH; w->wVoices = w->wNotes = (WORD)midi_voices(); w->wChannelMask = 0xffff; w->dwSupport = support;
    }
    if (a) {
        memset(a, 0, sizeof(*a));
        a->wMid = mid; a->wPid = pid; a->vDriverVersion = 0x0100;
        lstrcpynA(a->szPname, RM_NAME, MAXPNAMELEN);
        a->wTechnology = MOD_SWSYNTH; a->wVoices = a->wNotes = (WORD)midi_voices(); a->wChannelMask = 0xffff; a->dwSupport = support;
    }
}

#define TRACE(...) do { if (g_cfg.midi_trace) LOG_INFO(__VA_ARGS__); } while (0)
static rm_midiout *out_hold(HMIDIOUT h);
static void out_drop(rm_midiout *o);
static void stream_stop(rm_stream *st, int reset);

/* ------------------------------------------------------------------ midiOut */
static UINT (WINAPI *o_getnumdevs)(void);
static MMRESULT (WINAPI *o_getcapsA)(UINT_PTR, LPMIDIOUTCAPSA, UINT);
static MMRESULT (WINAPI *o_getcapsW)(UINT_PTR, LPMIDIOUTCAPSW, UINT);
static MMRESULT (WINAPI *o_open)(LPHMIDIOUT, UINT, DWORD_PTR, DWORD_PTR, DWORD);
static MMRESULT (WINAPI *o_close)(HMIDIOUT);
static MMRESULT (WINAPI *o_short)(HMIDIOUT, DWORD);
static MMRESULT (WINAPI *o_long)(HMIDIOUT, LPMIDIHDR, UINT);
static MMRESULT (WINAPI *o_prep)(HMIDIOUT, LPMIDIHDR, UINT);
static MMRESULT (WINAPI *o_unprep)(HMIDIOUT, LPMIDIHDR, UINT);
static MMRESULT (WINAPI *o_reset)(HMIDIOUT);
static MMRESULT (WINAPI *o_setvol)(HMIDIOUT, DWORD);
static MMRESULT (WINAPI *o_getvol)(HMIDIOUT, LPDWORD);
static MMRESULT (WINAPI *o_message)(HMIDIOUT, UINT, DWORD_PTR, DWORD_PTR);
static MMRESULT (WINAPI *o_cache)(HMIDIOUT, UINT, LPWORD, UINT);
static MMRESULT (WINAPI *o_getid)(HMIDIOUT, LPUINT);

static UINT real_devs(void) { return o_getnumdevs ? o_getnumdevs() : 0; }

static UINT WINAPI h_getnumdevs(void)
{
    ENTER(); UINT r = o_getnumdevs(); LEAVE();
    if (g_cfg.midi && !_d) r++;
    TRACE("midi: %smidiOutGetNumDevs() -> %u", IND, r);
    return r;
}
static MMRESULT WINAPI h_getcapsA(UINT_PTR id, LPMIDIOUTCAPSA c, UINT sz)
{
    ENTER();
    MMRESULT r;
    /* (an open handle names its device too, as on Windows) */
    if (!_d && (is_rm_id(id) || ours((HMIDIOUT)id)) && c && sz >= sizeof(*c)) { fill_caps(NULL, c); r = 0; }
    else r = o_getcapsA(id, c, sz);
    LEAVE();
    TRACE("midi: %smidiOutGetDevCapsA(%ld) -> %u %s", IND, (long)id, r, r ? "" : c->szPname);
    return r;
}
static MMRESULT WINAPI h_getcapsW(UINT_PTR id, LPMIDIOUTCAPSW c, UINT sz)
{
    ENTER();
    MMRESULT r;
    if (!_d && (is_rm_id(id) || ours((HMIDIOUT)id)) && c && sz >= sizeof(*c)) { fill_caps(c, NULL); r = 0; }
    else r = o_getcapsW(id, c, sz);
    LEAVE();
    char name[64] = "";
    if (!r) WideCharToMultiByte(CP_ACP, 0, c->szPname, -1, name, sizeof(name), NULL, NULL);
    TRACE("midi: %smidiOutGetDevCapsW(%ld) -> %u %s", IND, (long)id, r, name);
    return r;
}
static MMRESULT WINAPI h_open(LPHMIDIOUT ph, UINT id, DWORD_PTR cb, DWORD_PTR inst, DWORD fl)
{
    ENTER();
    MMRESULT r;
    if (!_d && is_rm_id(id)) {
        r = MMSYSERR_NOMEM;
        rm_midiout *o = calloc(1, sizeof(*o));
        if (o && ph) {
            o->cb = cb; o->inst = inst; o->flags = fl; o->volume = 0xffffffff; o->refs = 2;
            EnterCriticalSection(&s_mcs);
            for (int i = 0; i < 16; i++) if (!s_outs[i]) { s_outs[i] = o; r = 0; break; }
            if (!r) midi_opened(o);
            LeaveCriticalSection(&s_mcs);
            if (!r) { *ph = (HMIDIOUT)o; callback(o, MOM_OPEN, 0); out_drop(o); }     /* (closed meanwhile, maybe) */
            else free(o);
        } else { r = o ? MMSYSERR_INVALPARAM : MMSYSERR_NOMEM; free(o); }
        LOG_INFO("midi: midiOutOpen(%d) -> reDM GM Synth (%u)", (int)id, r);
    } else r = o_open(ph, id, cb, inst, fl);
    LEAVE();
    TRACE("midi: %smidiOutOpen(dev %d, callback %p, inst %p, flags %lx) -> %u handle %p", IND, (int)id, (void *)cb,
          (void *)inst, (unsigned long)fl, r, ph && !r ? (void *)*ph : NULL);
    return r;
}
static void all_off(void)
{
    for (int c = 0; c < 16; c++) {
        BYTE m1[3] = { (BYTE)(0xb0 | c), 0x40, 0 }, m2[3] = { (BYTE)(0xb0 | c), 0x7b, 0 };
        midi_send(m1, 3); midi_send(m2, 3);
    }
}
/* midiOutReset: the bend and the expression go back too; programs, volumes, pans and a GS reset stay (Windows 11's:
 * tests/banktest.c again).  Taken to be controller 121, with what else that resets */
static void controllers_off(void)
{
    for (int c = 0; c < 16; c++) { const BYTE m[3] = { (BYTE)(0xb0 | c), 0x79, 0 }; midi_send(m, 3); }
}
static MMRESULT WINAPI h_close(HMIDIOUT h)
{
    ENTER();
    MMRESULT r;
    rm_midiout *o = out_hold(h);
    if (o) {
        r = MMSYSERR_INVALHANDLE;       /* (a stream's handle: midiStreamClose closes it; or another thread was first) */
        EnterCriticalSection(&s_mcs);
        if (!o->st && ours(h) == o) {
            all_off();                  /* (before its place is free: not on what a device opened meanwhile plays) */
            for (int i = 0; i < 16; i++) if (s_outs[i] == o) s_outs[i] = NULL;
            r = 0;
        }
        LeaveCriticalSection(&s_mcs);
        if (!r) { callback(o, MOM_CLOSE, 0); out_drop(o); }
        out_drop(o);
    } else r = o_close(h);
    LEAVE();
    TRACE("midi: %smidiOutClose(%p) -> %u", IND, (void *)h, r);
    return r;
}
static MMRESULT WINAPI h_short(HMIDIOUT h, DWORD m)
{
    ENTER();
    MMRESULT r = 0;
    rm_midiout *o = out_hold(h);
    if (o) {
        BYTE b[3] = { (BYTE)m, (BYTE)(m >> 8), (BYTE)(m >> 16) };
        if (b[0] < 0x80) {      /* running status */
            if (!o->running) { out_drop(o); LEAVE(); return MIDIERR_BADOPENMODE; }
            b[2] = b[1]; b[1] = b[0]; b[0] = o->running;
        } else if (b[0] < 0xf0) o->running = b[0];
        if (b[0] < 0xf0) {
            uint32_t len = (b[0] & 0xe0) == 0xc0 ? 2 : 3;
            midi_send(b, len);
        }
    } else r = o_short(h, m);
    out_drop(o);
    LEAVE();
    TRACE("midi: %sshort %p %02x %02x %02x%s", IND, (void *)h, (unsigned)(m & 0xff), (unsigned)((m >> 8) & 0xff),
          (unsigned)((m >> 16) & 0xff), r ? " FAILED" : "");
    return r;
}
/* a long message's bytes: sysex, or a run of short messages (running: where the last one's status goes, or NULL) */
static void send_long(const BYTE *d, DWORD n, BYTE *running)
{
    for (DWORD i = 0; i < n; ) {
        if (d[i] == 0xf0) {
            DWORD e = i + 1;
            while (e < n && d[e] != 0xf7) e++;
            if (e < n) e++;
            midi_send(d + i, e - i);
            i = e;
        } else if (d[i] >= 0x80 && d[i] < 0xf0) {
            uint32_t len = (d[i] & 0xe0) == 0xc0 ? 2 : 3;
            if (i + len <= n) midi_send(d + i, len);
            if (running) *running = d[i];
            i += len;
        } else i++;
    }
}
static MMRESULT WINAPI h_long(HMIDIOUT h, LPMIDIHDR hd, UINT sz)
{
    char x[200];
    const unsigned long n = g_cfg.midi_trace && hd ? hd->dwBufferLength : 0;    /* (its MOM_DONE may free it) */
    x[0] = 0;
    if (g_cfg.midi_trace && hd && hd->lpData) hexs(x, sizeof(x), (const BYTE *)hd->lpData, hd->dwBufferLength);
    ENTER();
    MMRESULT r;
    rm_midiout *o = out_hold(h);
    if (o) {
        if (!hd || !hd->lpData) r = MMSYSERR_INVALPARAM;
        else if (!(hd->dwFlags & MHDR_PREPARED)) r = MIDIERR_UNPREPARED;
        else {
            send_long((const BYTE *)hd->lpData, hd->dwBufferLength, &o->running);
            hd->dwFlags &= ~MHDR_INQUEUE;
            hd->dwFlags |= MHDR_DONE;
            callback(o, MOM_DONE, (DWORD_PTR)hd);
            r = 0;
        }
    } else r = o_long(h, hd, sz);
    out_drop(o);
    LEAVE();
    TRACE("midi: %smidiOutLongMsg(%p, %lu bytes) -> %u: %s", IND, (void *)h, n, r, x);
    return r;
}
static MMRESULT WINAPI h_prep(HMIDIOUT h, LPMIDIHDR hd, UINT sz)
{
    ENTER();
    MMRESULT r;
    if (ours(h)) {
        if (!hd || sz < offsetof(MIDIHDR, dwOffset)) r = MMSYSERR_INVALPARAM;
        else { hd->dwFlags |= MHDR_PREPARED; hd->dwFlags &= ~MHDR_DONE; r = 0; }
    } else r = o_prep(h, hd, sz);
    LEAVE();
    TRACE("midi: %smidiOutPrepareHeader(%p, %p) -> %u", IND, (void *)h, (void *)hd, r);
    return r;
}
static MMRESULT WINAPI h_unprep(HMIDIOUT h, LPMIDIHDR hd, UINT sz)
{
    ENTER();
    MMRESULT r;
    if (ours(h)) {
        if (!hd) r = MMSYSERR_INVALPARAM;
        else if (hd->dwFlags & MHDR_INQUEUE) r = MIDIERR_STILLPLAYING;
        else { hd->dwFlags &= ~MHDR_PREPARED; r = 0; }
    } else r = o_unprep(h, hd, sz);
    LEAVE();
    TRACE("midi: %smidiOutUnprepareHeader(%p, %p) -> %u", IND, (void *)h, (void *)hd, r);
    return r;
}
static MMRESULT WINAPI h_reset(HMIDIOUT h)
{
    ENTER();
    MMRESULT r;
    rm_midiout *o = out_hold(h);
    if (o && o->st) { stream_stop(o->st, 1); r = 0; }
    else if (o) { o->running = 0; all_off(); controllers_off(); r = 0; }
    else r = o_reset(h);
    out_drop(o);
    LEAVE();
    TRACE("midi: %smidiOutReset(%p) -> %u", IND, (void *)h, r);
    return r;
}
static int32_t vol_mb(WORD v)
{
    if (!v) return -9600;
    double mb = 2000.0 * log10((double)v / 65535.0);
    return mb < -9600 ? -9600 : (int32_t)mb;
}
static DWORD s_dev_volume = 0xffffffff;     /* midiOutSetVolume on reDM's device id */
static MMRESULT WINAPI h_setvol(HMIDIOUT h, DWORD v)
{
    ENTER();
    MMRESULT r;
    rm_midiout *o = out_hold(h);
    if (o || is_rm_id((UINT_PTR)h)) {
        if (o) o->volume = v; else s_dev_volume = v;
        WORD l = LOWORD(v), rr = HIWORD(v);
        if (midi_host()) {
            EnterCriticalSection(&s_scs);
            s_vol_mb_l = vol_mb(l);
            s_vol_mb_r = vol_mb(rr);
            s_vol_set = 1;
            if (s_host) dm_host_set_lr_volume(s_host, s_vol_mb_l, s_vol_mb_r);
            LeaveCriticalSection(&s_scs);
        }
        r = 0;
    } else r = o_setvol(h, v);
    out_drop(o);
    LEAVE();
    TRACE("midi: %smidiOutSetVolume(%p, %08lx) -> %u", IND, (void *)h, (unsigned long)v, r);
    return r;
}
static MMRESULT WINAPI h_getvol(HMIDIOUT h, LPDWORD v)
{
    ENTER();
    MMRESULT r;
    rm_midiout *o = out_hold(h);
    if (o) { if (v) *v = o->volume; r = v ? 0 : MMSYSERR_INVALPARAM; }
    else if (is_rm_id((UINT_PTR)h)) { if (v) *v = s_dev_volume; r = v ? 0 : MMSYSERR_INVALPARAM; }   /* (as SetVolume takes it) */
    else r = o_getvol(h, v);
    out_drop(o);
    LEAVE();
    TRACE("midi: %smidiOutGetVolume(%p) -> %u %08lx", IND, (void *)h, r, v && !r ? (unsigned long)*v : 0UL);
    return r;
}
static MMRESULT WINAPI h_message(HMIDIOUT h, UINT m, DWORD_PTR a, DWORD_PTR b)
{
    ENTER();
    MMRESULT r = ours(h) ? MMSYSERR_NOTSUPPORTED : o_message(h, m, a, b);
    LEAVE();
    TRACE("midi: %smidiOutMessage(%p, %u, %p, %p) -> %u", IND, (void *)h, m, (void *)a, (void *)b, r);
    return r;
}
static MMRESULT WINAPI h_cache(HMIDIOUT h, UINT bank, LPWORD p, UINT fl)
{
    ENTER();
    MMRESULT r = ours(h) ? MMSYSERR_NOTSUPPORTED : o_cache(h, bank, p, fl);
    LEAVE();
    TRACE("midi: %smidiOutCachePatches(%p, bank %u, flags %x) -> %u", IND, (void *)h, bank, fl, r);
    return r;
}
static MMRESULT WINAPI h_getid(HMIDIOUT h, LPUINT id)
{
    ENTER();
    MMRESULT r;
    if (ours(h)) { if (id) *id = real_devs(); r = id ? 0 : MMSYSERR_INVALPARAM; }
    else r = o_getid(h, id);
    LEAVE();
    TRACE("midi: %smidiOutGetID(%p) -> %u", IND, (void *)h, r);
    return r;
}

/* ------------------------------------------------------------------ midiStream
 * Streams on the reDM device: buffers of MIDIEVENTs (delta ticks, stream id, event, long data) queued with
 * midiStreamOut and played by a thread per stream, in stream time (it stops while paused).  Ticks follow the time
 * division (PPQN with the current tempo, or SMPTE frames) and MEVT_TEMPO events.  A stream opens paused; Stop and
 * midiOutReset return the queued buffers; MOM_DONE goes out when a buffer is finished, MOM_POSITIONCB for events
 * with MEVT_F_CALLBACK. */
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
    volatile LONG owners;           /* the stream thread, the handle and the calls in progress: the last one out frees */
};

static void stream_free(rm_stream *st)
{
    CloseHandle(st->thread);            /* (not before: a Stop on another thread may be waiting on it) */
    CloseHandle(st->wake);
    DeleteCriticalSection(&st->cs);
    free(st->o);
    free(st);
}
static void stream_drop(rm_stream *st) { if (st && !InterlockedDecrement(&st->owners)) stream_free(st); }

/* the handle's device, which lasts until out_drop, whichever thread closes it meanwhile.  (found and held together: a
 * Close takes it off the list under this lock before it lets go of it) */
static rm_midiout *out_hold(HMIDIOUT h)
{
    if (!ours(h)) return NULL;          /* (a call to a real device doesn't wait for a synth being made under the lock) */
    EnterCriticalSection(&s_mcs);
    rm_midiout *o = ours(h);
    if (o) InterlockedIncrement(o->st ? &o->st->owners : &o->refs);
    LeaveCriticalSection(&s_mcs);
    return o;
}
static void out_drop(rm_midiout *o)
{
    if (!o) return;
    if (o->st) stream_drop(o->st);
    else if (!InterlockedDecrement(&o->refs)) free(o);
}
static rm_stream *stream_hold(HMIDISTRM h)
{
    rm_midiout *o = out_hold((HMIDIOUT)h);
    if (o && o->st) return o->st;
    out_drop(o);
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
            if (MEVT_EVENTTYPE(ev & ~MEVT_F_CALLBACK) == MEVT_LONGMSG) send_long(d + st->ofs + 12, l, NULL);
        } else {
            switch (MEVT_EVENTTYPE(ev & ~MEVT_F_CALLBACK)) {
            case MEVT_SHORTMSG: {
                BYTE m[3] = { (BYTE)ev, (BYTE)(ev >> 8), (BYTE)(ev >> 16) };
                if (m[0] < 0x80) { m[2] = m[1]; m[1] = m[0]; m[0] = st->o->running; }
                else if (m[0] < 0xf0) st->o->running = m[0];
                if (m[0] >= 0x80 && m[0] < 0xf0) midi_send(m, (m[0] & 0xe0) == 0xc0 ? 2 : 3);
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
        callback(st->o, c.msg, c.p1);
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
    all_off();
    if (reset) controllers_off();
    const int idle = batch_finish(st, ms);
    cbs_send(st, 1);
    back_finish(st);
    return idle;
}

/* the same for a Stop or a Reset (the stream held: one of the callbacks may close it) */
static void stream_stop(rm_stream *st, int reset)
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
    if (!_d && dev && is_rm_id(d)) {
        r = MMSYSERR_NOMEM;
        rm_midiout *o = calloc(1, sizeof(*o));
        rm_stream *st = calloc(1, sizeof(*st));
        if (o && st && ph) {
            o->cb = cb; o->inst = inst; o->flags = fl; o->volume = 0xffffffff; o->st = st;
            st->o = o; st->owners = 3; st->timediv = 96; st->tempo = 500000;
            InitializeCriticalSection(&st->cs);
            QueryPerformanceFrequency(&st->qpf);
            st->wake = CreateEventA(NULL, FALSE, FALSE, NULL);
            if (st->wake) {             /* (without it the stream thread's wait fails at once: a spin) */
                EnterCriticalSection(&s_mcs);
                for (int i = 0; i < 16; i++) if (!s_outs[i]) { s_outs[i] = o; r = 0; break; }
                if (!r) midi_opened(o);
                LeaveCriticalSection(&s_mcs);
            }
            if (!r) {
                st->thread = CreateThread(NULL, 0, stream_thread, st, 0, NULL);
                if (!st->thread) {      /* (nothing would ever play, nor any buffer come back) */
                    LOG_INFO("midi: cannot start the stream thread (%lu)", (unsigned long)GetLastError());
                    EnterCriticalSection(&s_mcs);
                    for (int i = 0; i < 16; i++) if (s_outs[i] == o) s_outs[i] = NULL;
                    LeaveCriticalSection(&s_mcs);
                    r = MMSYSERR_NOMEM;
                }
            }
            if (!r) {
                SetThreadPriority(st->thread, THREAD_PRIORITY_TIME_CRITICAL);
                *ph = (HMIDISTRM)o;
                *dev = real_devs();
                callback(o, MOM_OPEN, 0);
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
    if (g_cfg.midi_trace && hd && hd->lpData) hexs(x, sizeof(x), (const BYTE *)hd->lpData, hd->dwBytesRecorded < 48 ? hd->dwBytesRecorded : 48); else x[0] = 0;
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
    if (st) stream_stop(st, 0);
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
    EnterCriticalSection(&s_mcs);
    for (int i = 0; i < 16; i++) if (s_outs[i] == o) s_outs[i] = NULL;
    LeaveCriticalSection(&s_mcs);
    callback(o, MOM_CLOSE, 0);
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

/* ------------------------------------------------------------------ MCI */
/* Wine's MCI sequencer (mciseq.dll) times a file's events with GetTickCount and Sleep, and GetTickCount moves in
 * steps (of 8 to 16 ms in some Wine versions): events a few milliseconds apart go out together, a drum's note-off
 * 9 ms after its note-on with it (Pacmania 2), and the drum is released before it is heard.  Under Wine and with
 * midi=true the sequencer's GetTickCount (its import of it, nothing else's) is a count of milliseconds from
 * QueryPerformanceCounter instead, from where GetTickCount was.  On Windows nothing changes. */
static int s_wine;
static LARGE_INTEGER s_tq0, s_tqf;
static DWORD s_tt0;
static DWORD WINAPI seq_ticks(void)
{
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    return s_tt0 + (DWORD)((q.QuadPart - s_tq0.QuadPart) * 1000 / s_tqf.QuadPart);
}
/* a module's import of dll!fn now goes to `to`: 1, or 2 if it did already (0: no such import, -1: it could not be
 * written) */
static int patch_import(HMODULE m, const char *dll, const char *fn, void *to)
{
    BYTE *b = (BYTE *)m;
    IMAGE_DOS_HEADER *d = (IMAGE_DOS_HEADER *)b;
    if (d->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(b + d->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
    IMAGE_DATA_DIRECTORY *dd = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dd->VirtualAddress) return 0;
    for (IMAGE_IMPORT_DESCRIPTOR *id = (IMAGE_IMPORT_DESCRIPTOR *)(b + dd->VirtualAddress); id->Name; id++) {
        if (_stricmp((const char *)(b + id->Name), dll) || !id->OriginalFirstThunk) continue;
        IMAGE_THUNK_DATA *on = (IMAGE_THUNK_DATA *)(b + id->OriginalFirstThunk), *ft = (IMAGE_THUNK_DATA *)(b + id->FirstThunk);
        for (; on->u1.AddressOfData; on++, ft++) {
            if (IMAGE_SNAP_BY_ORDINAL(on->u1.Ordinal)) continue;
            if (strcmp((const char *)((IMAGE_IMPORT_BY_NAME *)(b + on->u1.AddressOfData))->Name, fn)) continue;
            if ((void *)ft->u1.Function == to) return 2;
            DWORD old, was;
            if (!VirtualProtect(&ft->u1.Function, sizeof(ft->u1.Function), PAGE_EXECUTE_READWRITE, &old)) return -1;
            InterlockedExchangePointer((void **)&ft->u1.Function, to);
            VirtualProtect(&ft->u1.Function, sizeof(ft->u1.Function), old, &was);
            return 1;
        }
    }
    return 0;
}
/* (before an MCI call, once: in Wine's winmm the sequencer, mciseq.dll, is loaded by the first open of one and let
 * go after the last close.  reAL loads it itself and keeps it, so it is patched once, before it plays anything, and
 * stays so.) */
static void seq_clock(void)
{
    static volatile LONG s_state;       /* 0: not yet, 1: being done, 2: done */
    if (!s_wine || s_state == 2) return;
    if (InterlockedCompareExchange(&s_state, 1, 0)) {      /* another thread is at it: wait, so no song starts first */
        while (s_state != 2) Sleep(0);
        return;
    }
    HMODULE m = LoadLibraryA("mciseq.dll");
    int r = m ? patch_import(m, "kernel32.dll", "GetTickCount", (void *)seq_ticks) : -2;
    if (r > 0) LOG_INFO("midi: Wine's MCI sequencer times its events by reAL's millisecond clock");
    else LOG_INFO("midi: Wine's MCI sequencer keeps its own clock (%s)",
                  r == -2 ? "no mciseq.dll" : r == -1 ? "its imports cannot be written" : "it does not import GetTickCount");
    InterlockedExchange(&s_state, 2);
}

static MCIERROR (WINAPI *m_cmdA)(MCIDEVICEID, UINT, DWORD_PTR, DWORD_PTR);
static MCIERROR (WINAPI *m_cmdW)(MCIDEVICEID, UINT, DWORD_PTR, DWORD_PTR);
static MCIERROR (WINAPI *m_strA)(LPCSTR, LPSTR, UINT, HWND);
static MCIERROR (WINAPI *m_strW)(LPCWSTR, LPWSTR, UINT, HWND);

static const char *mci_name(UINT m)
{
    switch (m) {
    case MCI_OPEN: return "OPEN"; case MCI_CLOSE: return "CLOSE"; case MCI_PLAY: return "PLAY"; case MCI_STOP: return "STOP";
    case MCI_PAUSE: return "PAUSE"; case MCI_RESUME: return "RESUME"; case MCI_SEEK: return "SEEK"; case MCI_STATUS: return "STATUS";
    case MCI_SET: return "SET"; case MCI_GETDEVCAPS: return "GETDEVCAPS"; case MCI_INFO: return "INFO"; case MCI_SYSINFO: return "SYSINFO";
    default: return "?";
    }
}
static void mci_log(const char *fn, MCIDEVICEID id, UINT m, DWORD_PTR fl, DWORD_PTR p, MCIERROR r, int wide, int _d)
{
    if (!g_cfg.midi_trace) return;
    char extra[300] = "";
    if (m == MCI_OPEN && p) {
        char t[MAX_PATH] = "", e[MAX_PATH] = "";
        if (wide) {
            MCI_OPEN_PARMSW *o = (MCI_OPEN_PARMSW *)p;
            if ((fl & MCI_OPEN_TYPE) && !(fl & MCI_OPEN_TYPE_ID) && o->lpstrDeviceType) WideCharToMultiByte(CP_ACP, 0, o->lpstrDeviceType, -1, t, MAX_PATH, NULL, NULL);
            if ((fl & MCI_OPEN_TYPE_ID)) snprintf(t, sizeof(t), "#%lx", (unsigned long)(DWORD_PTR)o->lpstrDeviceType);
            /* (MCI_OPEN_ELEMENT_ID: the element is a number, not a string) */
            if ((fl & MCI_OPEN_ELEMENT_ID)) snprintf(e, sizeof(e), "#%lx", (unsigned long)(DWORD_PTR)o->lpstrElementName);
            else if ((fl & MCI_OPEN_ELEMENT) && o->lpstrElementName) WideCharToMultiByte(CP_ACP, 0, o->lpstrElementName, -1, e, MAX_PATH, NULL, NULL);
            t[MAX_PATH - 1] = e[MAX_PATH - 1] = 0;  /* (a name cut short is left unterminated) */
            snprintf(extra, sizeof(extra), " type '%s' element '%s' -> id %u", t, e, o->wDeviceID);
        } else {
            MCI_OPEN_PARMSA *o = (MCI_OPEN_PARMSA *)p;
            if ((fl & MCI_OPEN_TYPE) && !(fl & MCI_OPEN_TYPE_ID) && o->lpstrDeviceType) lstrcpynA(t, o->lpstrDeviceType, MAX_PATH);
            if ((fl & MCI_OPEN_TYPE_ID)) snprintf(t, sizeof(t), "#%lx", (unsigned long)(DWORD_PTR)o->lpstrDeviceType);
            if ((fl & MCI_OPEN_ELEMENT_ID)) snprintf(e, sizeof(e), "#%lx", (unsigned long)(DWORD_PTR)o->lpstrElementName);
            else if ((fl & MCI_OPEN_ELEMENT) && o->lpstrElementName) lstrcpynA(e, o->lpstrElementName, MAX_PATH);
            snprintf(extra, sizeof(extra), " type '%s' element '%s' -> id %u", t, e, o->wDeviceID);
        }
    } else if (m == MCI_PLAY && p && (fl & (MCI_FROM | MCI_TO))) {
        MCI_PLAY_PARMS *pp = (MCI_PLAY_PARMS *)p;
        snprintf(extra, sizeof(extra), " from %lu to %lu", (unsigned long)pp->dwFrom, (unsigned long)pp->dwTo);
    } else if (m == MCI_STATUS && p) {
        MCI_STATUS_PARMS *sp = (MCI_STATUS_PARMS *)p;
        snprintf(extra, sizeof(extra), " item %lu -> %lu", (unsigned long)sp->dwItem, (unsigned long)sp->dwReturn);
    } else if (m == MCI_SET && p) {
        MCI_SET_PARMS *sp = (MCI_SET_PARMS *)p;
        snprintf(extra, sizeof(extra), " timeformat %lu", (unsigned long)sp->dwTimeFormat);
    }
    if (m == MCI_STATUS && g_cfg.log_level < 3 && !r) return;      /* polled constantly */
    TRACE("midi: %s%s(dev %u, %s %#x, flags %lx)%s -> %lu", IND, fn, id, mci_name(m), m, (unsigned long)fl, extra, (unsigned long)r);
}
static MCIERROR WINAPI hm_cmdA(MCIDEVICEID id, UINT m, DWORD_PTR fl, DWORD_PTR p)
{
    seq_clock();
    ENTER(); MCIERROR r = m_cmdA(id, m, fl, p); LEAVE();
    mci_log("mciSendCommandA", id, m, fl, p, r, 0, _d);
    return r;
}
static MCIERROR WINAPI hm_cmdW(MCIDEVICEID id, UINT m, DWORD_PTR fl, DWORD_PTR p)
{
    seq_clock();
    ENTER(); MCIERROR r = m_cmdW(id, m, fl, p); LEAVE();
    mci_log("mciSendCommandW", id, m, fl, p, r, 1, _d);
    return r;
}
static MCIERROR WINAPI hm_strA(LPCSTR cmd, LPSTR ret, UINT n, HWND w)
{
    seq_clock();
    ENTER(); MCIERROR r = m_strA(cmd, ret, n, w); LEAVE();
    if (g_cfg.log_level >= 3 || r || !cmd || _strnicmp(cmd, "status", 6))
        TRACE("midi: %smciSendStringA(\"%s\") -> %lu \"%s\"", IND, cmd ? cmd : "", (unsigned long)r, ret && n && !r ? ret : "");
    return r;
}
static MCIERROR WINAPI hm_strW(LPCWSTR cmd, LPWSTR ret, UINT n, HWND w)
{
    seq_clock();
    ENTER(); MCIERROR r = m_strW(cmd, ret, n, w); LEAVE();
    if (!g_cfg.midi_trace) return r;
    char c[300] = "", o[200] = "";
    if (cmd) WideCharToMultiByte(CP_ACP, 0, cmd, -1, c, sizeof(c), NULL, NULL);
    if (ret && n && !r) WideCharToMultiByte(CP_ACP, 0, ret, -1, o, sizeof(o), NULL, NULL);
    c[sizeof(c) - 1] = o[sizeof(o) - 1] = 0;  /* (a string cut short is left unterminated) */
    if (g_cfg.log_level >= 3 || r || _strnicmp(c, "status", 6))
        TRACE("midi: %smciSendStringW(\"%s\") -> %lu \"%s\"", IND, c, (unsigned long)r, o);
    return r;
}

/* ------------------------------------------------------------------ install */
#define HOOK(name, var, fn) do { void *f = (void *)GetProcAddress(mm, name); \
        if (f) rl_hotpatch(f, (void *)(fn), name, (void **)&(var)); } while (0)

void rl_midi_hook(int can_load)
{
    static LONG done;
    if (!g_cfg.enabled || !(g_cfg.midi_trace || g_cfg.midi) || done) return;
    HMODULE mm = GetModuleHandleA("winmm.dll");
    if (!mm && can_load) mm = LoadLibraryA("winmm.dll");
    if (!mm) return;
    /* reAL's winmm.dll (the game's waveOut through reAL): it passes these calls to the system's, hooked here */
    if (!(mm = rl_winmm_real(mm))) return;
    if (InterlockedExchange(&done, 1)) return;     /* hook once: a second patch would wrap our own hooks */
    {   /* and only one copy of reAL in a process (another dsound.dll of ours loaded too), as the COM hooks */
        char name[64];
        snprintf(name, sizeof(name), "Local\\reAL.midi.%lu", (unsigned long)GetCurrentProcessId());
        HANDLE m = CreateMutexA(NULL, FALSE, name);
        if (m && GetLastError() == ERROR_ALREADY_EXISTS) {
            CloseHandle(m);
            LOG_INFO("midi: another reAL in this process already hooks winmm");
            return;
        }
    }
    HMODULE pin;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, (LPCSTR)rl_midi_hook, &pin);
    InitializeCriticalSection(&s_mcs);
    InitializeCriticalSection(&s_scs);
    if (g_cfg.midi) LOG_INFO("midi: reDM GM Synth replaces the MIDI mapper");
    if (g_cfg.midi && GetProcAddress(GetModuleHandleA("ntdll.dll"), "wine_get_version")) {
        QueryPerformanceFrequency(&s_tqf);
        QueryPerformanceCounter(&s_tq0);
        s_tt0 = GetTickCount();
        s_wine = 1;
    }
    if (g_cfg.midi_trace) LOG_INFO("midi: tracing winmm MIDI and MCI calls");
    HOOK("midiOutGetNumDevs", o_getnumdevs, h_getnumdevs);
    HOOK("midiOutGetDevCapsA", o_getcapsA, h_getcapsA);
    HOOK("midiOutGetDevCapsW", o_getcapsW, h_getcapsW);
    HOOK("midiOutOpen", o_open, h_open);
    HOOK("midiOutClose", o_close, h_close);
    HOOK("midiOutShortMsg", o_short, h_short);
    HOOK("midiOutLongMsg", o_long, h_long);
    HOOK("midiOutPrepareHeader", o_prep, h_prep);
    HOOK("midiOutUnprepareHeader", o_unprep, h_unprep);
    HOOK("midiOutReset", o_reset, h_reset);
    HOOK("midiOutSetVolume", o_setvol, h_setvol);
    HOOK("midiOutGetVolume", o_getvol, h_getvol);
    HOOK("midiOutMessage", o_message, h_message);
    HOOK("midiOutCachePatches", o_cache, h_cache);
    HOOK("midiOutGetID", o_getid, h_getid);
    HOOK("midiStreamOpen", s_open, hs_open);
    HOOK("midiStreamOut", s_out, hs_out);
    HOOK("midiStreamRestart", s_restart, hs_restart);
    HOOK("midiStreamPause", s_pause, hs_pause);
    HOOK("midiStreamStop", s_stop, hs_stop);
    HOOK("midiStreamClose", s_close, hs_close);
    HOOK("midiStreamProperty", s_prop, hs_prop);
    HOOK("midiStreamPosition", s_pos, hs_pos);
    HOOK("mciSendCommandA", m_cmdA, hm_cmdA);
    HOOK("mciSendCommandW", m_cmdW, hm_cmdW);
    HOOK("mciSendStringA", m_strA, hm_strA);
    HOOK("mciSendStringW", m_strW, hm_strW);
}
