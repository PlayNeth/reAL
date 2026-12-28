/* msynth: a port of Microsoft's DirectMusic software synthesizer (dmsynth.dll, DirectX 9 / 5.3.x), reproducing its
 * output sample for sample.  Instruments come in as the download buffers DirectMusic hands a synth
 * (DMUS_DOWNLOADINFO + offset table + DMUS_INSTRUMENT/REGION/WAVE/...), events as MIDI messages stamped with sample
 * times, audio comes out through the same mixing paths Microsoft's synth uses. */
#ifndef REAL_MSYNTH_H
#define REAL_MSYNTH_H
#include <stdint.h>

typedef struct msynth msynth;

/* rate: sample rate; voices: dwVoices of the port parameters; groups: channel groups; stereo: 1 for 2 channels */
msynth *msynth_new(uint32_t rate, int voices, int groups, int stereo);
void msynth_free(msynth *s);

/* DMUS_DOWNLOADINFO buffer; returns 0, 1 (instrument accepted with default articulation where dmsynth refuses it:
 * MS_FIX_DEFAULT_ARTIC) or a negative code (-3: an instrument with regions without articulation, as dmsynth refuses
 * it). *handle identifies it for unload */
int msynth_download(msynth *s, const void *buf, uint32_t size, void **handle);
int msynth_unload(msynth *s, void *handle);

/* a MIDI message (short message, or sysex starting with 0xf0) for channel group 'group' (1-based, 0 = all) at
 * sample time t (the time IDirectMusicSynthSink::RefTimeToSample gives for the event's reference time) */
void msynth_midi(msynth *s, int64_t t, const uint8_t *msg, uint32_t len, uint32_t group);
/* from t on, every channel as on a new synth (programs, banks, controllers, bend range, GS and XG off), and all sounds off */
void msynth_fresh(msynth *s, int64_t t);

/* IDirectMusicSynth::SetChannelPriority (group 1-based); immediate */
int msynth_set_priority(msynth *s, uint32_t group, uint32_t channel, uint32_t prio);
int msynth_get_priority(msynth *s, uint32_t group, uint32_t channel, uint32_t *prio);

/* the running statistics of the last completed second (CSynth +50): the milliseconds spent and the samples voices
 * played (raw), lost notes (note-ons no voice started for), the average voice count, CPU milliseconds per second
 * of output and the output's peak sample */
typedef struct { uint32_t ms, vsamples, lost, voices, cpu, peak; } msynth_stats;
void msynth_get_stats(msynth *s, msynth_stats *st);
/* the millisecond clock the CPU statistic is measured with */
void msynth_set_clock(msynth *s, uint32_t (*clock_ms)(void));

/* IDirectMusicSynth::Render: interleaved 16-bit stereo (or mono) frames starting at sample position pos (tests only) */
void msynth_render(msynth *s, int16_t *buf, uint32_t frames, int64_t pos);

/* DirectX 8 sink interface (IDirectSoundSource::Read): nbuf mono 16-bit buffers, one per bus; busids are the ids
 * channels are assigned to (msynth_assign_buses; by default 0 left, 1 right, 0x40 reverb, 0x41 chorus), funcs their
 * functions (DSBUSID_*), pitch a per-bus pitch offset in cents.  Reads continue from msynth_seek's position. */
void msynth_read(msynth *s, int16_t **bufs, const uint32_t *busids, const uint32_t *funcs, const int32_t *pitch,
                 uint32_t nbuf, uint32_t frames);
void msynth_seek(msynth *s, int64_t pos);
/* IDirectMusicSynth::Activate(FALSE)'s end of every voice, at once, and of the running statistics (774859f0) */
void msynth_silence(msynth *s);
/* (reAL) muted, no note or wave voice starts: those due are lost, while everything else takes effect in time */
void msynth_mute(msynth *s, int on);
/* everything still queued happens d samples later */
void msynth_delay(msynth *s, int64_t d);
void msynth_stats_restart(msynth *s);   /* the running statistics' second begins at msynth_seek's position */
/* (reAL) what src was told, as of src_t, into dst as of dst_t (a synth made again at another rate) */
void msynth_take_state(msynth *dst, int64_t dst_t, const msynth *src, int64_t src_t);
int msynth_assign_buses(msynth *s, uint32_t group, uint32_t channel, const uint32_t *buses, uint32_t n);

/* IDirectMusicSynth8::PlayVoice / StopVoice (t: sample time, 0 = now; dlid: a wave articulation, download type 4,
 * whose buffers are downloads of type 5 or 6; start and loop points in samples) */
int msynth_play_voice(msynth *s, int64_t t, uint32_t voiceid, uint32_t group, uint32_t chan, uint32_t dlid,
                      int32_t pitch, int32_t vol, uint64_t start, uint64_t ls, uint64_t le);
int msynth_stop_voice(msynth *s, int64_t t, uint32_t voiceid);

/* fixes of the original's flaws (off by default, for comparison against it) */
#define MS_FIX_WAVE_END 1       /* a one-shot wave voice plays its last sample (the original stops two short of the
                                 * buffer's end, guard sample included) */
#define MS_FIX_WAVE_PASTEND 2   /* a wave voice started past the end of a wave that does not loop plays nothing (the
                                 * original starts it over from the beginning) */
#define MS_FIX_DEFAULT_ARTIC 4  /* an instrument with regions that have no articulation, and none of its own, plays
                                 * them with the DLS default articulation (download returns 1); the original refuses
                                 * it (-3: DMUS_E_NOARTICULATION), and it is silent */
#define MS_FIX_MMX_WRAP 8       /* the MMX mixer uses signed wrap comparison and arithmetic indexing like the scalar
                                 * mixers when a long loop rebases pos negative or past 2^31 */
#define MS_FIX_STEP 16          /* a pitch whose step does not fit the original's 32-bit sums plays at the highest step that
                                 * does; without it the sums wrap as the original's (never below 0, as that read
                                 * before the wave) */
void msynth_set_fixes(msynth *s, uint32_t fixes);

/* options matching the synth's environment: MMX mixing paths (default on, as on any CPU with MMX; tests only) */
void msynth_set_mmx(msynth *s, int on);
/* Windows XP's synth (swmidi.sys) instead of DirectMusic's and Vista's (the DLS synth this ports), where they differ
 * (5.1.2600.5512):
 * - every voice starts 1200 mB up (MS_XP_BOOST), still limited to 0 dB, and the mix is neither halved first nor doubled
 *   after: XP plays 6 dB louder, and a voice tops out 6 dB lower;
 * - no minimum attack or release (this synth makes them a millisecond at least), so a voice released or struck again
 *   at once releases from where an attack of nothing leaves it: full;
 * - a note-off releases the newest note-on's voices (this synth: the oldest's);
 * - a note struck again stops the note's voices from any region, once (swmidi plays one region a note), not only
 *   those of each region it starts;
 * - All Sound Off releases each held voice (this synth stops every voice at once);
 * - a voice's values are taken in swmidi's blocks of 1024 frames, with the block's events all in and a stretch not
 *   ending where the voice was stopped, so a voice stopped in a block fades over it (voice_mix, synth_mix; in real
 *   time dmhost stamps xp's messages a block later, so they have come);
 * - no channel pressure, reverb or chorus send, CC74 or XG mode; a program a bank lacks plays bank 0's. */
#define MS_XP_BOOST 1200
#define MS_XP_SPARE 6       /* swmidi's spare voices (and 48 others): on, it trims the spare list to these, so it is set
                             * before the synth plays */
void msynth_set_xp(msynth *s, int on);
/* as Windows' MIDI device (Microsoft GS Wavetable Synth), XP's and Windows 11's: bank selects count only after a GS
 * reset (until a GM or, but for XP's, an XG one); before, every program is bank 0's.  A DirectMusic port takes them always. */
void msynth_set_gsbank(msynth *s, int on);
/* overall gain in millibels (GUID_DMUS_PROP_Volume; the synth's own default is +600, DirectMusic's port sets 0) */
void msynth_set_gain(msynth *s, int32_t mb);
void msynth_set_lr_gain(msynth *s, int32_t mb_l, int32_t mb_r);

#endif
