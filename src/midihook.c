/* winmm MIDI / MCI hooks.
 *
 * Games older than DirectMusic (Claw, ...) play music through winmm: the midiOut / midiStream API or the MCI
 * sequencer.  reAL is loaded into those games anyway (dsound.dll), or by reAL's winmm.dll in a game that has no use
 * for DirectSound, and hooks the system winmm's functions in place, like the COM hooks for DirectMusic: what winmm
 * calls inside itself (the MCI sequencer playing a file) comes through too.
 *
 * miditrace=true: every call is logged with its arguments and result and passed on unchanged.  Calls winmm makes
 * internally while serving another one (the MCI sequencer driving midiOut, a stream thread) are indented.
 *
 * Here: the device, midiOut and putting the hooks in; midiStream is in midistream.c, MCI in midimci.c. */
#include "midihook_int.h"
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include <math.h>

__thread int rl_midi_depth;

void rl_midi_hexs(char *out, int n, const BYTE *p, DWORD len)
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

void rl_midi_send(const BYTE *m, uint32_t len)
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

/* a new handle takes its place among the open ones, and the synth starts anew for it if it is alone (above) */
MMRESULT rl_midi_add(rm_midiout *o)
{
    MMRESULT r = MMSYSERR_NOMEM;
    EnterCriticalSection(&s_mcs);
    for (int i = 0; i < 16; i++) if (!s_outs[i]) { s_outs[i] = o; r = 0; break; }
    if (!r) midi_opened(o);
    LeaveCriticalSection(&s_mcs);
    return r;
}
void rl_midi_remove(rm_midiout *o)
{
    EnterCriticalSection(&s_mcs);
    for (int i = 0; i < 16; i++) if (s_outs[i] == o) s_outs[i] = NULL;
    LeaveCriticalSection(&s_mcs);
}
/* the handle's device, which lasts until rl_midi_drop, whichever thread closes it meanwhile.  (found and held together: a
 * Close takes it off the list under this lock before it lets go of it) */
rm_midiout *rl_midi_hold(HMIDIOUT h)
{
    if (!ours(h)) return NULL;          /* (a call to a real device doesn't wait for a synth being made under the lock) */
    EnterCriticalSection(&s_mcs);
    rm_midiout *o = ours(h);
    if (o) InterlockedIncrement(&o->refs);
    LeaveCriticalSection(&s_mcs);
    return o;
}
void rl_midi_drop(rm_midiout *o)
{
    if (!o || InterlockedDecrement(&o->refs)) return;
    if (o->st) rl_midistream_free(o->st);
    else free(o);
}

/* (the game's callback runs at depth 0: what it calls is the game's own call, not winmm's inside another one, and
 * sees reDM's device as the game does; MOM_OPEN, MOM_DONE and MOM_CLOSE go out from inside the call causing them) */
void rl_midi_callback(rm_midiout *o, UINT msg, DWORD_PTR p1)
{
    static BOOL (WINAPI *dcb)(DWORD_PTR, DWORD, HDRVR, DWORD, DWORD_PTR, DWORD_PTR, DWORD_PTR);
    if ((o->flags & CALLBACK_TYPEMASK) == CALLBACK_NULL) return;
    if (!dcb) *(FARPROC *)&dcb = GetProcAddress(GetModuleHandleA("winmm.dll"), "DriverCallback");
    if (!dcb) return;
    const int depth = rl_midi_depth;
    rl_midi_depth = 0;
    dcb(o->cb, HIWORD(o->flags & CALLBACK_TYPEMASK), (HDRVR)o, msg, o->inst, p1, 0);
    rl_midi_depth = depth;
}

int rl_midi_is_ours(UINT_PTR id)
{
    if (!g_cfg.midi) return 0;
    if (id == MIDI_MAPPER || id == 0xffff) return 1;
    return id == rl_midi_real_devs();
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

UINT rl_midi_real_devs(void) { return o_getnumdevs ? o_getnumdevs() : 0; }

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
    if (!_d && (rl_midi_is_ours(id) || ours((HMIDIOUT)id)) && c && sz >= sizeof(*c)) { fill_caps(NULL, c); r = 0; }
    else r = o_getcapsA(id, c, sz);
    LEAVE();
    TRACE("midi: %smidiOutGetDevCapsA(%ld) -> %u %s", IND, (long)id, r, r ? "" : c->szPname);
    return r;
}
static MMRESULT WINAPI h_getcapsW(UINT_PTR id, LPMIDIOUTCAPSW c, UINT sz)
{
    ENTER();
    MMRESULT r;
    if (!_d && (rl_midi_is_ours(id) || ours((HMIDIOUT)id)) && c && sz >= sizeof(*c)) { fill_caps(c, NULL); r = 0; }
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
    if (!_d && rl_midi_is_ours(id)) {
        r = MMSYSERR_NOMEM;
        rm_midiout *o = calloc(1, sizeof(*o));
        if (o && ph) {
            o->cb = cb; o->inst = inst; o->flags = fl; o->volume = 0xffffffff; o->refs = 2;
            r = rl_midi_add(o);
            if (!r) { *ph = (HMIDIOUT)o; rl_midi_callback(o, MOM_OPEN, 0); rl_midi_drop(o); }     /* (closed meanwhile, maybe) */
            else free(o);
        } else { r = o ? MMSYSERR_INVALPARAM : MMSYSERR_NOMEM; free(o); }
        LOG_INFO("midi: midiOutOpen(%d) -> reDM GM Synth (%u)", (int)id, r);
    } else r = o_open(ph, id, cb, inst, fl);
    LEAVE();
    TRACE("midi: %smidiOutOpen(dev %d, callback %p, inst %p, flags %lx) -> %u handle %p", IND, (int)id, (void *)cb,
          (void *)inst, (unsigned long)fl, r, ph && !r ? (void *)*ph : NULL);
    return r;
}
void rl_midi_all_off(void)
{
    for (int c = 0; c < 16; c++) {
        BYTE m1[3] = { (BYTE)(0xb0 | c), 0x40, 0 }, m2[3] = { (BYTE)(0xb0 | c), 0x7b, 0 };
        rl_midi_send(m1, 3); rl_midi_send(m2, 3);
    }
}
/* midiOutReset: the bend and the expression go back too; programs, volumes, pans and a GS reset stay (Windows 11's:
 * tests/banktest.c again).  Taken to be controller 121, with what else that resets */
void rl_midi_controllers_off(void)
{
    for (int c = 0; c < 16; c++) { const BYTE m[3] = { (BYTE)(0xb0 | c), 0x79, 0 }; rl_midi_send(m, 3); }
}
static MMRESULT WINAPI h_close(HMIDIOUT h)
{
    ENTER();
    MMRESULT r;
    rm_midiout *o = rl_midi_hold(h);
    if (o) {
        r = MMSYSERR_INVALHANDLE;       /* (a stream's handle: midiStreamClose closes it; or another thread was first) */
        EnterCriticalSection(&s_mcs);
        if (!o->st && ours(h) == o) {
            rl_midi_all_off();                  /* (before its place is free: not on what a device opened meanwhile plays) */
            rl_midi_remove(o);
            r = 0;
        }
        LeaveCriticalSection(&s_mcs);
        if (!r) { rl_midi_callback(o, MOM_CLOSE, 0); rl_midi_drop(o); }
        rl_midi_drop(o);
    } else r = o_close(h);
    LEAVE();
    TRACE("midi: %smidiOutClose(%p) -> %u", IND, (void *)h, r);
    return r;
}
static MMRESULT WINAPI h_short(HMIDIOUT h, DWORD m)
{
    ENTER();
    MMRESULT r = 0;
    rm_midiout *o = rl_midi_hold(h);
    if (o) {
        BYTE b[3] = { (BYTE)m, (BYTE)(m >> 8), (BYTE)(m >> 16) };
        if (b[0] < 0x80) {      /* running status */
            if (!o->running) { rl_midi_drop(o); LEAVE(); return MIDIERR_BADOPENMODE; }
            b[2] = b[1]; b[1] = b[0]; b[0] = o->running;
        } else if (b[0] < 0xf0) o->running = b[0];
        if (b[0] < 0xf0) {
            uint32_t len = (b[0] & 0xe0) == 0xc0 ? 2 : 3;
            rl_midi_send(b, len);
        }
    } else r = o_short(h, m);
    rl_midi_drop(o);
    LEAVE();
    TRACE("midi: %sshort %p %02x %02x %02x%s", IND, (void *)h, (unsigned)(m & 0xff), (unsigned)((m >> 8) & 0xff),
          (unsigned)((m >> 16) & 0xff), r ? " FAILED" : "");
    return r;
}
/* a long message's bytes: sysex, or a run of short messages (running: where the last one's status goes, or NULL) */
void rl_midi_send_long(const BYTE *d, DWORD n, BYTE *running)
{
    for (DWORD i = 0; i < n; ) {
        if (d[i] == 0xf0) {
            DWORD e = i + 1;
            while (e < n && d[e] != 0xf7) e++;
            if (e < n) e++;
            rl_midi_send(d + i, e - i);
            i = e;
        } else if (d[i] >= 0x80 && d[i] < 0xf0) {
            uint32_t len = (d[i] & 0xe0) == 0xc0 ? 2 : 3;
            if (i + len <= n) rl_midi_send(d + i, len);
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
    if (g_cfg.midi_trace && hd && hd->lpData) rl_midi_hexs(x, sizeof(x), (const BYTE *)hd->lpData, hd->dwBufferLength);
    ENTER();
    MMRESULT r;
    rm_midiout *o = rl_midi_hold(h);
    if (o) {
        if (!hd || !hd->lpData) r = MMSYSERR_INVALPARAM;
        else if (!(hd->dwFlags & MHDR_PREPARED)) r = MIDIERR_UNPREPARED;
        else {
            rl_midi_send_long((const BYTE *)hd->lpData, hd->dwBufferLength, &o->running);
            hd->dwFlags &= ~MHDR_INQUEUE;
            hd->dwFlags |= MHDR_DONE;
            rl_midi_callback(o, MOM_DONE, (DWORD_PTR)hd);
            r = 0;
        }
    } else r = o_long(h, hd, sz);
    rl_midi_drop(o);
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
    rm_midiout *o = rl_midi_hold(h);
    if (o && o->st) { rl_midistream_stop(o->st, 1); r = 0; }
    else if (o) { o->running = 0; rl_midi_all_off(); rl_midi_controllers_off(); r = 0; }
    else r = o_reset(h);
    rl_midi_drop(o);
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
    rm_midiout *o = rl_midi_hold(h);
    if (o || rl_midi_is_ours((UINT_PTR)h)) {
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
    rl_midi_drop(o);
    LEAVE();
    TRACE("midi: %smidiOutSetVolume(%p, %08lx) -> %u", IND, (void *)h, (unsigned long)v, r);
    return r;
}
static MMRESULT WINAPI h_getvol(HMIDIOUT h, LPDWORD v)
{
    ENTER();
    MMRESULT r;
    rm_midiout *o = rl_midi_hold(h);
    if (o) { if (v) *v = o->volume; r = v ? 0 : MMSYSERR_INVALPARAM; }
    else if (rl_midi_is_ours((UINT_PTR)h)) { if (v) *v = s_dev_volume; r = v ? 0 : MMSYSERR_INVALPARAM; }   /* (as SetVolume takes it) */
    else r = o_getvol(h, v);
    rl_midi_drop(o);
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
    if (ours(h)) { if (id) *id = rl_midi_real_devs(); r = id ? 0 : MMSYSERR_INVALPARAM; }
    else r = o_getid(h, id);
    LEAVE();
    TRACE("midi: %smidiOutGetID(%p) -> %u", IND, (void *)h, r);
    return r;
}

/* ------------------------------------------------------------------ install */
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
    rl_midistream_hook(mm);
    rl_midimci_hook(mm);
}
