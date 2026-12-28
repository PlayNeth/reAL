/* reDM host (Windows): one performance with its synth, the transport and realtime threads, and a sink that
 * renders the synth into reAL's own buffers, as DirectMusic's default audiopath (shared stereo + Waves reverb)
 * plays it through DirectSound. */
#ifndef REAL_DMHOST_H
#define REAL_DMHOST_H
#include <windows.h>
#include "dmperf.h"
#include "dmdls.h"
#include "msynth.h"
#include "../fx.h"

typedef struct dm_host dm_host;

/* rate / voices: the default synth port's parameters (DirectMusic: 22050 Hz, 64 voices); groups: channel groups */
dm_host *dm_host_new(uint32_t rate, uint32_t voices, uint32_t groups);
dm_host *dm_host_new_ex(uint32_t rate, uint32_t voices, uint32_t groups, int channels);   /* 1 or 2 */
/* the same, saying why there is none: the output device's failure, or 0 (no memory) */
dm_host *dm_host_new_why(uint32_t rate, uint32_t voices, uint32_t groups, int channels, long *why);
/* a host rate: the output's (the device's mixing rate, within the synth's 11025 to 48000) */
#define DM_HOST_RATE_OUTPUT 0xffffffffu
/* a DirectX 7 synth port: dmusic's CreatePort without DMUS_PORTPARAMS8 and the audiopath feature (771885dd), and the
 * port Performance::Init's AddPort(NULL) makes; it takes no waves */
void dm_host_set_dx7port(dm_host *h, int on);
/* the port's Activate (a host starts active): off, all it plays ends at once and no note of its performance or of
 * PlayBuffer's sounds */
void dm_host_activate(dm_host *h, int on);
void dm_host_renew(dm_host *h);     /* activated next, or active already, as if just made */
/* not with the engine lock held, nor on one of the host's own threads (it waits for them, and they take the lock) */
int dm_host_free(dm_host *h);                  /* nonzero: gone (or none); 0: a thread did not stop, so the host was left (leaked) */
int dm_host_own_thread(dm_host *h);       /* whether this thread is one of the host's */
/* the engine lock: one for every performance (see dmhost.c); dm_host_lock(h) is the same lock */
void dm_engine_lock(void);
void dm_engine_unlock(void);
void dm_host_lock(dm_host *h);
void dm_host_unlock(dm_host *h);
dm_perf *dm_host_perf(dm_host *h);        /* call only with the lock held */
void dm_host_set_volume(dm_host *h, int32_t mb);
void dm_host_set_lr_volume(dm_host *h, int32_t mb_l, int32_t mb_r);
rtime_t dm_host_clock(dm_host *h);
/* a COM object released once this thread no longer holds a performance's lock (now if it holds none) */
void dm_host_release_later(void *unk);
uint32_t dm_host_rate(dm_host *h);
/* an application's own download buffers (IDirectMusicPortDownload), with the engine lock held: ids from the port's
 * counter, a buffer handed to the synth (< 0 refused), and its unload */
uint32_t dm_host_reserve_dlids(dm_host *h, uint32_t n);
int dm_host_raw_download(dm_host *h, const void *buf, uint32_t size, void **handle);
void dm_host_raw_unload(dm_host *h, void *handle);
/* a collection's instrument (IDirectMusicPort::DownloadInstrument), with the engine lock held: patch is its patch in
 * the collection, newpatch the one to download it as; ranges: pairs (low, high) of keys, or none.  NULL with *hr */
void *dm_host_ins_download(dm_host *h, dm_collection *c, uint32_t patch, uint32_t newpatch, const uint32_t *ranges,
                           int nranges, int *hr);
void dm_host_ins_unload(dm_host *h, void *handle);
/* with the engine lock held: another host's synth as a port of h's performance (CreatePort + AddPort; its index, < 0
 * when there is no room), and that port taken out (RemovePort: nothing goes to it) or put back */
int dm_host_port_add(dm_host *h, dm_host *port);
void dm_host_port_enable(dm_host *h, int idx, dm_host *port, int on);

/* plain MIDI input (the winmm MIDI device): a message (short, or sysex starting with 0xf0) played now */
void dm_host_midi(dm_host *h, const uint8_t *msg, uint32_t len);
/* nothing left of what was played before: the MIDI device opened again */
void dm_host_midi_fresh(dm_host *h);
/* a message at a reference time on a channel group (0: all of them), as IDirectMusicPort::PlayBuffer plays it */
void dm_host_midi_at(dm_host *h, rtime_t rt, uint32_t group, const uint8_t *msg, uint32_t len);
int dm_host_download_program(dm_host *h, dm_collection *c, uint32_t program);
uint32_t dm_host_output_rate(dm_host *h);
void dm_host_take_state(dm_host *dst, dm_host *src);
void dm_host_set_reverb(dm_host *h, int on);
/* the synth as Windows XP's (swmidi.sys) instead of Vista's and later's: msynth_set_xp */
void dm_host_set_xp(dm_host *h, int on);
/* bank selects as Windows' MIDI device takes them: msynth_set_gsbank */
void dm_host_set_gsbank(dm_host *h, int on);
/* the sink buffers' resampler (RL_INTERP_*), these and those made after, instead of resampler= */
void dm_host_set_interp(dm_host *h, int interp);
void dm_host_set_unlimited(dm_host *h, int on);
/* audiopath buffers (see dmhost.c) */
void dm_host_path_close(dm_host *h, const int *idx, int nidx);
HRESULT dm_host_buffer_query(dm_host *h, int idx, REFIID iid, void **out);
/* a buffer an audiopath configuration describes (see dmhost.c); released with dm_host_path_close */
typedef struct {
    int nch;                            /* 1 or 2 (16-bit, the synth's rate) */
    DWORD flags;                        /* the DSBCAPS_* asked for */
    DWORD caps;                         /* what GetCaps reports */
    LONG vol, pan;
    DWORD nfunc; const DWORD *func;     /* the buses' functions (DSBUSID_*); none: a mix-in */
    const GUID *alg; const DS3DBUFFER *ds3d;
    GUID guid;                          /* sends find it by this */
    DWORD nfx; const rl_fxsrc *fx;      /* the effects (the configuration's, cloned) */
    int noplay;                         /* made stopped (IDirectSoundConnect::CreateSoundBuffer's) */
} dm_hostbuf;
HRESULT dm_host_buffer_new(dm_host *h, const dm_hostbuf *d, int *idx);
DWORD dm_host_buffer_buses(dm_host *h, int idx, uint32_t *out, DWORD max);
void dm_host_buffer_addref(dm_host *h, int idx);
void dm_host_buffer_give(dm_host *h, int idx);     /* the application's (holding a reference): gone when it lets go */
int dm_host_buffer_inuse(dm_host *h, int idx);     /* held by a path (the shared buffers: beyond the host's own) */
HRESULT dm_host_buffer_dmo(dm_host *h, int idx, REFGUID g, DWORD n, REFIID iid, void **out);
HRESULT dm_host_primary_query(dm_host *h, REFIID iid, void **out);
/* the sink as IDirectSoundConnect sees it (dsound's bus ids and buffer order) */
DWORD dm_host_ds_buses(dm_host *h, uint32_t *ids, uint32_t *funcs, DWORD max);
int dm_host_ds_func(dm_host *h, uint32_t bus, uint32_t *func);
IDirectSoundBuffer *dm_host_ds_bus_buffer(dm_host *h, uint32_t bus);
int dm_host_ds_buffer_buses(dm_host *h, IDirectSoundBuffer *b, uint32_t *ids, uint32_t *funcs, DWORD max);
int dm_host_fixes(dm_host *h);
int dm_host_priority(dm_host *h, uint32_t group, uint32_t chan, uint32_t *prio, int set);     /* get / set */
/* the synth's running statistics (IDirectMusicPort::GetRunningStats) */
void dm_host_stats(dm_host *h, msynth_stats *st);
rtime_t dm_host_sample_to_ref(dm_host *h, int64_t s);     /* the sink's sample clock (IDirectSoundSynthSink) */
int64_t dm_host_ref_to_sample(dm_host *h, rtime_t t);
/* the master clock: the oldest performance's (dm_host_set_master, until its host is freed), or the processor's while there
 * is none; never earlier than a time it gave */
rtime_t dm_master_time(void);
void dm_host_set_master(dm_host *h);
/* a CreatePort'ed port's host, whose events come at the master clock's times: its clock is kept to it */
void dm_host_follow_master(dm_host *h);
/* the latency clock: the time of the next sample to be written (a port's: not before the master clock) */
rtime_t dm_host_latency(dm_host *h);
int dm_host_reverb_set(dm_host *h, float ingain, float mix, float time, float hfratio);

/* the process-wide collection cache (the loader's) */
/* a collection file through the process-wide cache; the caller gets a reference (dls_release) */
dm_collection *dm_collection_from_file(const char *path, int gm);
const char *dm_gm_dls_path(void);          /* gm.dls: reAL.ini [Music] GMDLS, else the system's */
const char *dm_gm_dls_path_ms(void);       /* the same, taking only Microsoft's gm.dls (midisynth=xp); "": none */

#endif
