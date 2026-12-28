/* reAL - platform independent voice mixing core.
 * No Windows headers here so it can be unit tested natively on Linux. */
#ifndef REAL_MIXCORE_H
#define REAL_MIXCORE_H

#include <stdint.h>
#include "hrtf.h"
#include "speakers.h"

#define RL_NOTIFY_STOP 0xFFFFFFFFu
#define RL_SENDS 4                  /* effect sends per voice (EAX 4 FX slots) */
#define RL_XFADE_PENDING 0xFFFFFFFFu
#define RL_LP_SHUT (-1.0f)          /* lp_a, send_lp_a: nothing gets through */

typedef struct rl_notify {
    uint32_t offset;       /* byte offset in buffer, or RL_NOTIFY_STOP */
    void    *event;        /* HANDLE on Windows */
} rl_notify;

typedef enum rl_sfmt { RL_U8, RL_S16, RL_S24, RL_S32, RL_F32 } rl_sfmt;

/* resampling: linear, or a 32-tap Kaiser-windowed sinc (flat to 0.8 of the source's
 * Nyquist frequency, images and aliases >= 76 dB down; widened when the source plays faster than the
 * output rate so it does not alias, up to 4x).  Same-rate playback is copied through either way.
 * RL_INTERP_SINC_XP: Windows XP's kmixer instead, for midisynth=xp's music (60 taps, flat to 0.9 of the
 * source's Nyquist frequency, -3 dB at 0.95; played faster than the output rate, RL_INTERP_SINC's).
 * RL_INTERP_BRIGHT: RL_INTERP_SINC up to the source's Nyquist frequency, and above it the images linear interpolation
 * leaves, for sounds of 11 kHz that seem dull without them (faster than the output rate, RL_INTERP_SINC's).
 * RL_INTERP_ALCHEMY: as ALchemy does it, by a cubic through four samples to the next of 22050, 44100, 48000, 96000 and
 * 192000 Hz, nothing if the sound has that rate, and from there to the output's by a filter that is flat up to half the
 * rate it comes from and lets nothing above through, half a dB down for each of those rates on the way. */
enum { RL_INTERP_LINEAR = 0, RL_INTERP_SINC = 1, RL_INTERP_SINC_XP = 2, RL_INTERP_BRIGHT = 3, RL_INTERP_ALCHEMY = 4 };

typedef struct rl_voice {
    /* source data (owned elsewhere) */
    const uint8_t *data;
    uint32_t size;          /* bytes, multiple of block */
    uint16_t channels;
    uint16_t block;         /* bytes per frame */
    rl_sfmt  sfmt;

    /* playback state */
    uint64_t pos;           /* 32.32 fixed point frame position */
    uint32_t rate;          /* current playback frequency in Hz */
    uint32_t own_rate;      /* the sound's own (0: rate): RL_INTERP_ALCHEMY goes by it */
    float    pitch;         /* Doppler shift, multiplies rate (0 is taken as 1) */
    int      interp;        /* RL_INTERP_* */
    int      playing;
    int      looping;

    /* final per-output-channel gains (stereo out) and the mono effect sends (one per FX slot) */
    float    gain[2];
    float    send_gain[RL_SENDS];
    /* EAX high-frequency damping: one-pole low-passes y += a (x - y) on the direct path and on the reverb sends (a = 1:
     * off), each run twice, one after the other, as ALchemy applies the direct HF / room HF gains (0x10072eb0,
     * 0x10074120; measured): eax_lp_coef's coefficient gives the root of the gain.  RL_LP_SHUT: nothing gets through (its
     * coefficient of 0; reAL took that for 1 up to 3.2.1).  A new coefficient is glided to.  lp_once: A3D's damping, one
     * pole, without the glide */
    float    lp_a, send_lp_a[RL_SENDS];
    float    lp_z[4], send_z[2 * RL_SENDS];     /* (the first passes', then the second ones') */
    float    lp_was, send_was[RL_SENDS];        /* the coefficients of the last mix (0: none yet) */
    int      lp_once;
    float    mc_z[2 * RL_MAXOUT];               /* (the same for each channel of a source of more than two: mc_on) */
    /* smoothing state (owned by the mixer) */
    float    cur_gain[2];
    float    cur_send[RL_SENDS];
    uint64_t xfade_pos;     /* old position being faded out after a jump */
    uint32_t xfade_left;    /* samples of crossfade left, or RL_XFADE_PENDING */

    /* HRTF (3D voices on headphones): gain[0] is the mono gain, filter chosen per direction */
    rl_hrtf_voice     *hrtf;
    const rl_hrtf_set *hrtf_set;

    /* what the voice plays, before its level and damping, for its echoes (echo.h): given for one mix, in mono, zeroed
     * beforehand, and moved on by what is written.  A voice nobody can hear is played in full then */
    float   *tap;

    /* more than two speakers (rl_voice_mix_n).  route_on: the voice's left/right pair (or its HRTF output) and its
     * mono sum spread over the output channels, gain[] then carrying no panning.  A source of more than two
     * channels goes through mc[source channel][output channel] (ALchemy's channel converter) instead, its
     * level in gain[0]; mc_lfe is its LFE channel when that goes to the front pair through the bass limiter. */
    int      route_on;
    /* a stereo 3D buffer (allowed on a DirectSound before 8) plays as its mono sum while it is positioned, one of more
     * channels as the mean of them all (2: as its first one) */
    int      mono3d;
    float    rt[3][RL_MAXOUT];      /* target weights of left, right, mono */
    float    rc[3][RL_MAXOUT];      /* current (smoothed) */
    int      mc_on, mc_lfe;
    int      was_mc;                /* the last mix went that way (owned by the mixer) */
    float    mc[RL_MAXOUT][RL_MAXOUT];
    rl_bass_limiter lfe_lim;

    /* CMSS-3D (rl_voice_mix_n): a 2D stereo voice through its own upmixer (owned by the buffer), its output
     * bits spread by cmss_idx (speaker bit -> output channel, -1 absent); on a stereo device its quad goes
     * through cmss_virt (ALchemy's converter mode 3, or mode 0 on headphones) instead */
    struct rl_cmss3 *cmss;
    struct rl_virt  *cmss_virt;
    int8_t           cmss_idx[12];

    /* notifications (sorted not required) */
    const rl_notify *notifies;
    uint32_t n_notifies;

    /* a voice nobody can hear (its gains and sends all exactly 0) only moves its position (owned by the mixer):
     * idle = the last mix did that; quiet = frames since it last played anything (CMSS and its virtualizer stop
     * once their tails are long gone) */
    uint32_t bus_at;        /* RL_INTERP_ALCHEMY: where the next output frame lies between two frames of its first step (the mixer's) */
    int      idle;
    uint32_t idle_frames;   /* frames idle since it went idle (or since a jump while idle) */
    uint32_t quiet;
    int      cmss_draining; /* tail drain started on stop or end (ALchemy +0x11a8) */
    uint32_t cmss_tail;     /* silent frames left to drain once stopped, 2 * block (ALchemy +0x22ac) */

    /* frames before the position the next mix reads again (the sinc kernel's taps behind it; owned by the mixer).
     * The play cursor an application sees stays behind them: DirectSound lets it write anywhere before the play
     * cursor, and Unreal's Galaxy clears what was just played (rl_voice_cursor_bytes) */
    uint32_t hist;
} rl_voice;

typedef void (*rl_signal_fn)(void *event);

static inline uint32_t rl_voice_frames(const rl_voice *v) { return v->block ? v->size / v->block : 0; }
static inline uint32_t rl_voice_play_bytes(const rl_voice *v) { return (uint32_t)(v->pos >> 32) * v->block; }
/* the play cursor GetCurrentPosition reports: the first frame a mix still reads */
static inline uint32_t rl_voice_cursor_bytes(const rl_voice *v)
{
    uint32_t n = rl_voice_frames(v), p = (uint32_t)(v->pos >> 32), h = v->hist;
    if (!n || h >= n) return p * v->block;
    return (p >= h ? p - h : p + n - h) * v->block;
}

/* Accumulate `frames` stereo float frames into `out` (interleaved L,R) at out_rate.
 * Advances the voice, fires notifications through `signal`.
 * Returns 1 if the voice stopped (reached end of a non-looping buffer). */
/* `sends` (may be NULL, as may each entry): RL_SENDS mono effect buses; bus k receives the voice scaled by
 * send_gain[k] through its own HF filter. */
int rl_voice_mix(rl_voice *v, float *out, float *const *sends, uint32_t frames, uint32_t out_rate, rl_signal_fn signal);

/* Build the resampler's tables ahead of time (else the mixer builds them on first use, holding the lock). */
void rl_mix_prepare(void);
/* and the table a resampler needs beyond those (RL_INTERP_SINC_XP's, _BRIGHT's and _ALCHEMY's, built only once something asks for them) */
void rl_mix_prepare_interp(int interp);
/* tests: 1 mixes inaudible voices in full (as before reAL skipped them), to compare against */
extern int rl_mix_no_idle;

/* 1 (default): what comes of a float source, resampled, that is not finite, or 2^20 and above, plays as silence.  It would
 * stay for good in the filters, CMSS-3D and the reverb, and the limiter silences a mix that is no number: every sound with
 * it */
extern int rl_mix_fixes;

/* Start playing (snaps smoothed gains to target if the voice was stopped). */
void rl_voice_start(rl_voice *v);

/* rl_voice_mix into `nout` interleaved channels (the device layout): plain voices land on channels 0 and 1 (front
 * left and right in every layout), routed and multichannel voices as set up above.  nout == 2 with neither is
 * exactly rl_voice_mix. */
int rl_voice_mix_n(rl_voice *v, float *out, uint32_t nout, float *const *sends, uint32_t frames, uint32_t out_rate,
                   rl_signal_fn signal);
/* Move the play position; a playing voice crossfades from the old position (declick). */
void rl_voice_jump(rl_voice *v, uint64_t newpos);

/* Fire notifications for a cursor movement from byte p0 to p1 having wrapped `wraps` times.
 * Exposed for tests. */
void rl_fire_notifies(const rl_voice *v, uint32_t p0, uint32_t p1, uint32_t wraps, rl_signal_fn signal);
void rl_fire_stop(const rl_voice *v, rl_signal_fn signal);

/* DirectSound volume/pan helpers (hundredths of dB). */
float rl_db100_to_gain(int32_t mb);
void  rl_pan_gains(int32_t pan, float out[2]);

#endif
