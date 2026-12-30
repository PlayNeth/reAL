/* reAL - shared declarations for the Windows side */
#ifndef REAL_H
#define REAL_H

#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <dsound.h>
#include <stddef.h>
#include "mixcore.h"
#include "echo.h"
#include "limiter.h"
#include "outconv.h"
#include "spatial.h"
#include "reverb.h"
#include "hrtf.h"
#include "eax.h"

#define REAL_VERSION "4.0.0"

#define impl_from(ptr, type, member) ((type *)((char *)(ptr) - offsetof(type, member)))
#undef CONTAINING_RECORD
#define CONTAINING_RECORD(addr, type, field) impl_from(addr, type, field)

/* ---------------- config ---------------- */
typedef struct rl_config {
    int  buffers;           /* ALchemy compat: # of AL buffers (used for default latency) */
    int  duration;          /* ALchemy compat: ms per buffer */
    int  max_voices;        /* reported HW voices / hard voice limit */
    int  latency_ms;        /* WASAPI buffer length; 0 = derive from buffers*duration/2 */
    int  out_rate;          /* outrate=: 0 the device's (its mix format), -1 the game's (its primary buffer's format,
                             * when 44100 or 48000), or a rate in Hz */
    int  disable_dmusic;
    int  enabled;           /* 0 = forward everything to the real dsound.dll */
    int  log_level;         /* 0 off, 1 info, 2 calls, 3 verbose (per-lock / per-play) */
    int  fixes;             /* reAL's fixes of what ALchemy lets through (default on; fixes=0 or REAL_NOFIXES: off) */
    int  out_bits;          /* 16: the output stream in 16 bits, converted by reAL (0: the device's mix format) */
    int  dither;            /* noise before the rounding to a 16-bit device (default on; only with the fixes) */
    int  log_3d;
    int  log_eax;
    char log_file[MAX_PATH];    /* "": reAL.log next to the program */
    char real_dsound[MAX_PATH];
    int  hrtf_mode;             /* 0 off, 1 auto (a reAL_hrtf.bin or .sofa if found), 2 builtin (SADIE II KU100) */
    char hrtf_path[MAX_PATH];   /* explicit file, overrides the search */
    int  resampler;             /* RL_INTERP_* (default sinc) */
    uint32_t speakers;          /* output layout (RL_LAYOUT_*); 0 = the device's (ALchemy: Windows' speaker setup) */
    int  headphones;            /* -1 = the device's form factor, 0 = speakers, 1 = headphones */
    int  cmss;                  /* CMSS-3D: upmix 2D stereo buffers (ALchemy: off) */
    int  cmss_intensity;        /* its rear/side level, percent -100..99 (0 = ALchemy's default) */
    int  music;                 /* reDM: serve DirectMusic (loader/performance) ourselves */
    char gm_dls[MAX_PATH];      /* custom GM collection; "" = the system's gm.dls */
    int  midi_trace;            /* log the game's winmm MIDI / MCI calls */
    int  midi;                  /* reDM GM Synth as the MIDI mapper / an extra MIDI output */
    int  midi_rate;             /* its sample rate; 0 (midirate=auto) the output's */
    int  midi_reverb;           /* reverb send (CC91) through the Waves reverb */
    int  midi_xp;               /* midisynth=xp: sound as Windows XP's synth (swmidi.sys), not Vista's and later's */
    int  a3d_reflections;       /* how loud A3D's reflections are, in per cent of what A3D makes them (0: none) */
    int  a3d;                   /* Aureal A3D, 1.x and 2.0, answered by reAL (a3d1.c, a3d.c; default off) */
    int  waveout;               /* reAL's winmm.dll: the game's waveOut through reAL (default on; 2: PCM only,
                                 * compressed formats left to the system's) */
} rl_config;

extern rl_config g_cfg;
extern HMODULE   g_self;

void rl_config_load(void);

/* ---------------- logging ---------------- */
void rl_log_init(const WCHAR *beside);      /* the log's name where logfile= gives none */
void rl_ansi(char *out, int n, const WCHAR *in);    /* a wide path for a log line ("?" for what the code page has not) */
void rl_crash_logger(void);
void rl_log_shutdown(int process_exit);    /* DLL_PROCESS_DETACH: the crash handler removed, the log closed */
void *rl_hotpatch(void *fn, void *repl, const char *name, void **orig);    /* *orig: runs the original (set first) */
void rl_midi_hook(int can_load);
FARPROC WINAPI reAL_winmm_bind(HMODULE sys, const char *name);   /* reAL's winmm.dll: waveout.c */
HMODULE rl_winmm_real(HMODULE mm);         /* the winmm behind reAL's winmm.dll (or mm itself): waveout.c */
void rl_log(int level, const char *fmt, ...);
#define LOG_INFO(...)  rl_log(1, __VA_ARGS__)
#define LOG_CALL(...)  do { if (g_cfg.log_level >= 2) rl_log(2, __VA_ARGS__); } while (0)
#define LOG_TRACE(...) do { if (g_cfg.log_level >= 3) rl_log(3, __VA_ARGS__); } while (0)
#define LOG_3D(...)    do { if (g_cfg.log_3d) rl_log(3, __VA_ARGS__); } while (0)
#define LOG_EAX(...)   do { if (g_cfg.log_eax) rl_log(3, __VA_ARGS__); } while (0)
const char *rl_guid_str(const GUID *g, char buf[64]);
void rl_addr_str(DWORD_PTR a, char *out, int n);    /* module+offset */
int rl_log_try(const char *line, int process_exit);   /* a level-1 line; at process exit only if the log is free */
/* refused calls (refused.c): the vtables' wrappers, installed at load with log >= 1 */
enum { RL_VT_DS, RL_VT_DSB, RL_VT_NTF, RL_VT_B3D, RL_VT_LST, RL_VT_KS };
void **rl_vtable(int which);
void **rl_dsound_vtable(void);
void rl_refused_install(void);
void rl_refused_summary(int process_exit);
void rl_refused_zombie(void *iface, void *caller);

/* ---------------- real dsound forwarding ---------------- */
HMODULE rl_real_dsound(void);

/* ---------------- device / mixer ---------------- */
typedef struct rl_buffer rl_buffer;

typedef struct rl_device {
    CRITICAL_SECTION lock;        /* (first: a device used again keeps it, device_new in device.c) */
    struct rl_device *next_spare;
    LONG        ref;              /* number of IDirectSound objects using the device */
    int         wp_owners;        /* of them, at DSSCL_WRITEPRIMARY (lock held): every secondary buffer is lost */
    HANDLE      thread;
    HANDLE      quit_event;
    volatile LONG running;
    volatile LONG reopen;         /* the output wants another rate (outrate=game): the mixer thread opens it again */
    UINT32      out_rate;
    UINT32      device_rate;      /* the device's own (its mix format's) */
    BOOL        bits16_refused;   /* outbits=16: the device would not open in 16 bits */
    UINT32      rate_refused;     /* an outrate= rate the device would not open at (not asked for again) */
    LONG        layouts;          /* times the mix was made for a device (mixer thread) */
    WCHAR      *endpoint;         /* that device's ID: another one is asked anew (mixer thread) */
    UINT32      out_channels;     /* channels in the mix: layout.n */
    rl_layout   layout;           /* the speaker layout mixed (ALchemy's: stereo, quad, 5.1 or 7.1) */
    rl_layout   dev_layout;       /* the device's own, when different (folded with out_mtx at the output) */
    BOOL        out_direct;       /* the device takes the layout as it is */
    BOOL        headphones;       /* stereo layout on headphones (GetSpeakerConfig: DSSPEAKER_HEADPHONE) */
    float       out_mtx[RL_MAXOUT][RL_MAXOUT];
    float      *fxtmp;            /* scratch for a slot's reverb before its volume */
    UINT32      period_frames;    /* approx frames mixed per wakeup */
    rl_buffer  *playing;          /* intrusive list of playing buffers */
    rl_buffer  *all;              /* intrusive list of all buffers (for 3D commits) */
    rl_listener3d listener;       /* committed listener state */
    rl_listener3d listener_pending; /* includes DS3D_DEFERRED changes */
    BOOL        listener_dirty;
    BOOL        primary_playing;
    LONG        primary_volume;
    float       *mixbuf;          /* the mix: out_channels interleaved */
    float       *postbuf;         /* as mixbuf: the buffers mixed in after the limiter (rl_buffer_set_unlimited) */
    rl_limiter  limiter;          /* ALchemy's output limiter, the mix's last stage (mixer thread) */
    UINT32      limiter_rate;     /* the rate it was set up for (0: not yet) */
    UINT32      limiter_frames;   /* frames mixed since the log last said what it did */
    UINT32      mixbuf_frames;
    WAVEFORMATEX primary_fmt;
    DWORD       speaker_config;   /* what GetSpeakerConfig reports */
    BOOL        speaker_config_set;   /* the application set it (SetSpeakerConfig: kept across device reopens) */
    LONG        n_hw_buffers;     /* live non-LOCSOFTWARE secondaries (ALchemy counts these in GetCaps) */

    /* EAX */
    BOOL        eax_used;         /* game made an EAX call: reverb on (ALchemy loads no effect before) */
    int         eax_version;      /* 1..4: the EAX version the game last used (selects the source model) */
    DWORD       eax1_env;
    float       eax1_volume, eax1_decay, eax1_damping;
    eax2_listener eax2l;          /* EAX 2 / EAX 3 listener property blocks */
    eax3_listener eax3l;
    alrv_props  eax_props;        /* reverb properties they are folded into */
    BOOL        reverb_dirty;
    rl_reverb   reverb;           /* FX slot 0's reverb (the only one before EAX 4) */
    float      *sendbuf;          /* RL_SENDS effect buses of mixbuf_frames each; bus 0 feeds `reverb` */
    BOOL        eax_commit;       /* an immediate EAX set: recompute every source (applied by the mixer) */
    BOOL        eax_commit_some;  /* ... only the sources marked eax_commit_one (nothing else changed since) */
    BOOL        eax4_ctx_pending; /* a deferred EAX 4 context or slot set not yet committed */
    /* EAX 4: context and FX slots; slots 1..3 get their own reverb when one is loaded into them */
    BOOL        eax4_init;
    eax4_context eax4c;
    eax4_slot   eax4s[4];
    rl_reverb  *xreverb[3];
    alrv_props  xprops[3];
    uint32_t    fx_loads[4];      /* the slots' effects these are for (eax4_slot.loads) */
    float       fx_gain[4], fx_cur[4];    /* slot volume, linear, and as the last block left it */
    struct eax4fx_unit *fxunit[4];/* the other effects (eax4dsp.c), created by the mixer thread */

    /* HRTF (a reAL_hrtf.bin, a SOFA file or the built-in set, loaded once the output rate is known) */
    rl_hrtf_set hrtf;

    /* A3D's reflections (echo.c) */
    rl_echo    *echoes;           /* the sources' that have any, and those still sounding after their sound */
    rl_echo_out echo_out;         /* where they go (mixer thread) */
    BOOL        echo_stale;       /* the output they go to has changed */
    float      *echo_in;          /* mixbuf_frames: what a source plays (in sendbuf's block, after the buses) */
} rl_device;

/* the output rate a game's primary format asks for with outrate=game: 44100 or 48000 as it is, any other the
 * device's (mixing 3D, HRTF and reverb at 22050 would sound worse than resampling to the device) */
static inline UINT32 rl_game_rate(UINT32 primary, UINT32 device)
{
    return primary == 44100 || primary == 48000 ? primary : device;
}

HRESULT     rl_device_acquire(rl_device **out);
void        rl_device_release(rl_device *dev);
void        rl_device_start_voice(rl_device *dev, rl_buffer *b);   /* lock held */
void        rl_device_stop_voice(rl_device *dev, rl_buffer *b);    /* lock held */
void        rl_device_echo_set(rl_device *dev, rl_buffer *b, const rl_echo_to to[RL_ECHOES]);      /* lock held */
/* the buffer stops, plays something else or goes (lock held): its echoes stop with it, but those of a sound already
 * over, which with the fixes go on to their end by themselves */
void        rl_device_echo_drop(rl_device *dev, rl_buffer *b);
void        rl_device_commit_3d(rl_device *dev);                    /* lock held: apply deferred 3D */
void        rl_device_commit_3d_buffers(rl_device *dev);            /* ... but the sink buffers' own */
void        rl_device_addref(rl_device *dev);
rl_device  *rl_device_grave(void);   /* where orphaned buffers live on (rl_buffers_orphan): no thread, never freed */

/* ---------------- IDirectSound8 ---------------- */
typedef struct rl_dsound rl_dsound;
struct rl_dsound {
    IDirectSound8 IDirectSound8_iface;
    LONG          ref;
    rl_device    *dev;
    DWORD         coop_level;
    rl_buffer    *primary;
    BOOL          is_ds8;
    IDirectSound8 *real_ds;     /* the system's DirectSound, for DirectMusic's private interfaces */
    struct { const void *vtbl; DWORD mode[3], manager, version; } a3d1;  /* made as A3D 1.x: its IA3d (a3d1.c); NULL otherwise */
};

HRESULT rl_dsound_create(REFIID riid, void **out, BOOL ds8);

/* ---------------- buffers ---------------- */
typedef struct rl_shared_data {
    LONG   ref;
    BYTE  *data;
    DWORD  size;
    WAVEFORMATEX *wfx;      /* a format other than PCM as given, its cbSize bytes included (GetFormat answers it) */
} rl_shared_data;

enum { RL_IREF_BUF, RL_IREF_3D, RL_IREF_NOTIFY, RL_IREF_KS, RL_IREF_LISTENER };
struct rl_buffer {
    IDirectSoundBuffer8    IDirectSoundBuffer8_iface;
    IDirectSound3DBuffer   IDirectSound3DBuffer_iface;
    IDirectSoundNotify     IDirectSoundNotify_iface;
    IKsPropertySet         IKsPropertySet_iface;
    IDirectSound3DListener IDirectSound3DListener_iface;   /* primary only */
    LONG          ref;          /* every interface's references: the object goes at 0 */
    LONG          iref[5];      /* each interface's own (RL_IREF_*), what its AddRef / Release answer (ALchemy's) */
    /* the primary buffer's last mix (lock held): the play cursor before and after it, and when it ran
     * (QueryPerformanceCounter), for a play cursor that moves on between mixes (GetCurrentPosition) */
    uint32_t      mix_from, mix_to;
    LONGLONG      mix_qpc;
    int           id;
    rl_device    *dev;
    BOOL          is_primary;
    BOOL          unlimited;      /* mixed in after the device's limiter: rl_buffer_set_unlimited */
    DSBUFFERDESC  desc;
    WAVEFORMATEXTENSIBLE fmt;
    rl_shared_data *shared;
    rl_voice      voice;
    LONG          volume, pan;
    DWORD         freq;         /* 0 means original */
    BOOL          freq_zero;    /* SetFrequency(0) was the last (buffer_speed) */
    BOOL          sink;         /* fed by the DirectMusic sink: always played at its own rate; its frequency and
                                 * Doppler shift go to the synth as pitch (rl_buffer_sink_cents) */
    int32_t       sink_cents;
    DWORD         sink_caps;    /* GetCaps flags of a sink buffer (DirectSound reports the ones DirectMusic asked for) */
    rl_notify    *notifies;
    rl_buffer    *next_playing, *prev_playing;
    BOOL          in_play_list;
    rl_buffer    *next_all, *prev_all;

    /* 3D: committed + deferred copies */
    rl_source3d   src3d, src3d_pending;
    BOOL          src3d_dirty;

    rl_hrtf_voice *hrtf;        /* 3D buffers only */
    UINT32        cmss_rate, cmss_layout;   /* what voice.cmss was made for */
    struct rl_dsound *owner;    /* IDirectSound that created it (weak); NULL once that is released */
    BOOL          dead;         /* owner released: stopped for good, like real DirectSound */
    BOOL          lost;         /* a secondary buffer of an owner at DSSCL_WRITEPRIMARY: DSERR_BUFFERLOST until Restore
                                 * after the owner left that level (tests/primtest.c, as Windows' DirectSound) */

    /* effects (SetFX): processed into a copy of the buffer ahead of the play cursor, which the voice plays */
    struct rl_fxchain *fx;
    BYTE         *fxdata;
    uint32_t      fx_head;      /* next frame to process (== frames: the end of a non-looping buffer reached) */
    uint32_t      fx_lead;      /* frames processed ahead of the play cursor */
    uint32_t      fx_last;      /* the play cursor (frames) when that was worked out */
    LONG          locks;        /* Lock calls not yet unlocked (SetFX is refused meanwhile) */
    BOOL          fx_ok;        /* CTRLFX within Windows' rules for effects buffers: SetFX works (ALchemy takes any) */

    /* EAX per-buffer */
    float         eax1_mix;     /* EAX_REVERBMIX_USEDISTANCE (-1) or 0..1 */
    eax2_buffer   eax2;
    eax3_buffer   eax3;
    eax4_source   eax4;
    BOOL          eax4_pending;     /* a deferred EAX 4 source set its gains don't have yet */
    BOOL          listener_ok;      /* the primary: made with CTRL3D (its listener is given only then) */
    BOOL          is_a3d;           /* an A3D source's (a3d.c): a3d_pole damps its high frequencies, not EAX */
    BOOL          is_a3d1;          /* made by an A3D 1.x object: placed by its rules (a3d1.c), and no EAX */
    BOOL          a3d1_here;        /* ... and at the listener, as last worked out: it has no direction */
    float         a3d_pole;         /* the feedback of a one-pole low-pass at 48 kHz, run twice: 0 none, 1 nothing gets through */
    float         a3d_metre;        /* metres to one of A3D's units */
    rl_echo      *echo;             /* its echoes, once it has had any (the device's: rl_device_echo_drop) */
    BOOL          eax_commit_one;   /* recompute at the next mix (rl_device.eax_commit_some) */
};

/* the buffer's device, its lock taken.  A buffer the game keeps after its DirectSound goes moves to the graveyard
 * device (rl_buffers_orphan), with its old device's lock held: the device read before the lock is taken may not be
 * its device by the time it is, so it is read again under it (the old one may even be shut down: its lock is kept) */
static inline rl_device *rl_buffer_lock(rl_buffer *b)
{
    for (;;) {
        rl_device *d = b->dev;
        EnterCriticalSection(&d->lock);
        if (b->dev == d) return d;
        LeaveCriticalSection(&d->lock);
    }
}

HRESULT rl_buffer_create(rl_device *dev, rl_dsound *owner, LPCDSBUFFERDESC desc, rl_buffer **out);
void rl_buffer_set_sink(rl_buffer *b, DWORD caps);
int32_t rl_buffer_sink_cents(rl_buffer *b);
void rl_buffer_set_interp(rl_buffer *b, int interp);
void rl_buffer_set_unlimited(rl_buffer *b, BOOL on);
/* where the buffer's mix is (bytes): its play cursor is up to the resampler's taps behind it (rl_voice_cursor_bytes) */
DWORD rl_buffer_position_bytes(rl_buffer *b);
HRESULT rl_buffer_duplicate(rl_device *dev, rl_dsound *owner, rl_buffer *src, DWORD flags, rl_buffer **out);
HRESULT rl_buffer_notify(rl_buffer *b, DWORD count, LPCDSBPOSITIONNOTIFY pos, BOOL playing);     /* SetNotificationPositions */
rl_buffer *rl_buffer_from_iface(IDirectSoundBuffer *i);       /* a live reAL buffer, or NULL */
void    rl_buffers_orphan(rl_device *dev, rl_dsound *owner);   /* owner released */
/* SetCooperativeLevel: the owner's level, and what it does to its buffers (DSSCL_WRITEPRIMARY) */
void    rl_buffers_coop_level(rl_device *dev, rl_dsound *owner, DWORD level);
void    rl_buffer_update_gains(rl_buffer *b);     /* lock held */
void    rl_buffer_fx_run(rl_buffer *b, UINT32 out_frames, UINT32 out_rate);   /* lock held: effects ahead of the mix */
/* a known FPU state for float work on the game's threads (and the game's own state back after) */
unsigned int rl_fpu_enter(void);
void    rl_fpu_leave(unsigned int cw);
void    rl_signal_event(void *ev);
void    rl_device_eax_use(rl_device *dev, int version);   /* lock held: an EAX <version> call was made */
void    rl_device_eax_listener_changed(rl_device *dev);   /* lock held: a version's listener properties set */

/* GUIDs not always present in import libs */
extern const GUID RL_DEVICE_GUID;

#endif
