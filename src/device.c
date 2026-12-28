/* reAL - output device: software mixer + shared-mode WASAPI render thread.
 * Same output strategy ALchemy's software path uses (CWASAPIRender), which under Wine goes
 * through mmdevapi -> winepulse/winealsa -> PipeWire/PulseAudio/ALSA. */
#include "real.h"
#include <stdio.h>
#include <xmmintrin.h>
#include "eax4dsp.h"
#include <math.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <propsys.h>
#include <string.h>

DEFINE_GUID(RL_CLSID_MMDeviceEnumerator, 0xBCDE0395, 0xE52F, 0x467C, 0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E);
DEFINE_GUID(RL_IID_IMMDeviceEnumerator,  0xA95664D2, 0x9614, 0x4F35, 0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6);
DEFINE_GUID(RL_IID_IMMNotificationClient, 0x7991EEC9, 0x7E89, 0x4D85, 0x83, 0x90, 0x6C, 0x70, 0x3C, 0xEC, 0x60, 0xC0);
DEFINE_GUID(RL_IID_IAudioClient,         0x1CB9AD4C, 0xDBFA, 0x4C32, 0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2);
DEFINE_GUID(RL_IID_IAudioRenderClient,   0xF294ACFC, 0x3146, 0x4483, 0xA7, 0xBF, 0xAD, 0xDC, 0xA7, 0xC2, 0x60, 0xE2);
DEFINE_GUID(RL_SUBTYPE_FLOAT,            0x00000003, 0x0000, 0x0010, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71);
DEFINE_GUID(RL_SUBTYPE_PCM,              0x00000001, 0x0000, 0x0010, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71);

static rl_device *s_dev;
static CRITICAL_SECTION s_dev_cs;
static INIT_ONCE s_dev_once = INIT_ONCE_STATIC_INIT;

typedef enum { OUT_F32, OUT_S16, OUT_S32 } out_fmt;

typedef struct wasapi_out {
    IMMDeviceEnumerator *enumr;
    IMMDevice           *mmdev;
    IAudioClient        *client;
    IAudioRenderClient  *render;
    HANDLE               event;
    UINT32               buffer_frames;
    UINT32               channels;
    out_fmt              fmt;
    UINT32               dither;        /* the noise generator of the 16-bit conversion (outconv.h) */
} wasapi_out;

static BOOL CALLBACK init_cs(PINIT_ONCE o, PVOID p, PVOID *c)
{
    (void)o; (void)p; (void)c;
    InitializeCriticalSection(&s_dev_cs);
    return TRUE;
}

/* ---------------------------------------------------------------- play list (lock held) */

void rl_device_start_voice(rl_device *dev, rl_buffer *b)
{
    if (b->in_play_list) return;
    b->prev_playing = NULL;
    b->next_playing = dev->playing;
    if (dev->playing) dev->playing->prev_playing = b;
    dev->playing = b;
    b->in_play_list = TRUE;
}

void rl_device_stop_voice(rl_device *dev, rl_buffer *b)
{
    if (!b->in_play_list) return;
    if (b->prev_playing) b->prev_playing->next_playing = b->next_playing; else dev->playing = b->next_playing;
    if (b->next_playing) b->next_playing->prev_playing = b->prev_playing;
    b->next_playing = b->prev_playing = NULL;
    b->in_play_list = FALSE;
}

static void commit_3d(rl_device *dev, BOOL sinks)
{
    BOOL all = dev->listener_dirty;
    if (all) {
        dev->listener = dev->listener_pending;
        dev->listener_dirty = FALSE;
    }
    for (rl_buffer *b = dev->all; b; b = b->next_all) {
        if (b->is_primary || !(b->desc.dwFlags & DSBCAPS_CTRL3D)) continue;
        if (b->src3d_dirty && (sinks || !b->sink)) {
            b->src3d = b->src3d_pending;
            b->src3d_dirty = FALSE;
            rl_buffer_update_gains(b);
        } else if (all && (b->in_play_list || b->sink)) {
            /* (a stopped buffer's gains are worked out again on Play; a DirectMusic sink buffer's Doppler pitch is
             * read by the synth even while it is stopped) */
            rl_buffer_update_gains(b);
        }
    }
}

void rl_device_commit_3d(rl_device *dev) { commit_3d(dev, TRUE); }
/* a buffer's immediate set or Play (ALchemy's commit): DirectMusic's sink buffers, Microsoft's there, keep their own
 * deferred values for the listener's commit (their gains still follow a listener that changed) */
void rl_device_commit_3d_buffers(rl_device *dev) { commit_3d(dev, FALSE); }

static void update_all_gains(rl_device *dev)
{
    /* every source recomputed: a commit waiting for the mixer would give them the same gains again (an immediate
     * EAX 4 context set made the reverb's update and the commit each do it) */
    dev->eax_commit = dev->eax_commit_some = FALSE;
    dev->eax4_ctx_pending = FALSE;
    for (rl_buffer *b = dev->all; b; b = b->next_all) {
        b->eax_commit_one = FALSE;
        rl_buffer_update_gains(b);          /* (the primary's: its DSSCL_WRITEPRIMARY voice) */
    }
}

/* The first EAX call of a version loads the reverb (ALchemy fn 0x10042220) and, when the game switches
 * versions, that version's listener properties start from their defaults (fns 0x1004bb40 / 0x100456b0). */
void rl_device_eax_use(rl_device *dev, int version)
{
    BOOL first = !dev->eax_used;
    dev->eax_used = TRUE;
    if (dev->eax_version == version) return;
    LOG_INFO("EAX %d.0 in use%s", version, first ? ": reverb enabled" : "");
    dev->eax_version = version;
    if (version == 1) {
        dev->eax1_env = 0;
        dev->eax1_volume = rl_eax1_presets[0].volume;
        dev->eax1_decay = rl_eax1_presets[0].decay;
        dev->eax1_damping = rl_eax1_presets[0].damping;
    } else if (version == 2) {
        eax2l_reset(&dev->eax2l);
    } else if (version == 3) {
        eax3l_reset(&dev->eax3l);
    } else if (!dev->eax4_init) {
        /* EAX 4: context defaults; slot 0 reverb and slot 1 chorus, both locked (fn 0x10042220(4)) */
        dev->eax4_init = TRUE;
        eax4_context_reset(&dev->eax4c);
        eax4_slots_init(dev->eax4s);
    } else if (g_cfg.fixes) {
        /* back from another version, whose room slot 0's engine has: the slot's own again (ALchemy: not known) */
        dev->eax4s[0].reverb.dirty = 0xffffffff;
    }
    dev->reverb_dirty = TRUE;
    update_all_gains(dev);
}

void rl_device_eax_listener_changed(rl_device *dev)
{
    dev->reverb_dirty = TRUE;
}

static float slot_gain(int32_t mb) { return mb <= -10000 ? 0.0f : powf(10.0f, (float)mb / 2000.0f); }

/* EAX 4: every slot holding a reverb gets its own engine (slot 0 uses dev->reverb) */
static void apply_eax4(rl_device *dev)
{
    for (int k = 0; k < 4; k++) {
        eax4_slot *s = &dev->eax4s[k];
        dev->fx_gain[k] = slot_gain(s->volume);
        /* another effect than the last time, or the same one loaded anew: what the slot had goes, with its tail
         * (slot 0's reverb is the device's, and stays) */
        if (dev->fx_loads[k] != s->loads) {
            dev->fx_loads[k] = s->loads;
            if (k && dev->xreverb[k - 1]) {
                rl_reverb_free(dev->xreverb[k - 1]);
                HeapFree(GetProcessHeap(), 0, dev->xreverb[k - 1]);
                dev->xreverb[k - 1] = NULL;
            }
            eax4fx_unit_free(dev->fxunit[k]);
            dev->fxunit[k] = NULL;
        }
        if (s->type != EAX4FX_REVERB) {
            /* any other effect: its unit, made again when the output rate changed */
            eax4fx_unit *u = dev->fxunit[k];
            uint32_t rate = dev->out_rate ? dev->out_rate : 48000;
            if (u && eax4fx_unit_rate(u) != rate) {
                eax4fx_unit_free(u);
                dev->fxunit[k] = u = NULL;
            }
            if (!u && s->type != EAX4FX_NONE) {
                dev->fxunit[k] = u = eax4fx_unit_new(s->type, rate);
                if (u) LOG_EAX("fx: EAX4 slot %d loads effect type %d", k, s->type);
                dev->fx_cur[k] = dev->fx_gain[k];
            }
            if (u) eax4fx_unit_props(u, s->fx);
            continue;
        }
        rl_reverb *rv = &dev->reverb;
        alrv_props *props = &dev->eax_props;
        int fresh = 0;
        if (k) {
            if (!dev->xreverb[k - 1]) {
                rl_reverb *n = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*n));
                if (!n || !rl_reverb_init(n, dev->out_rate ? dev->out_rate : 48000)) { HeapFree(GetProcessHeap(), 0, n); continue; }
                dev->xreverb[k - 1] = n;
                dev->fx_cur[k] = dev->fx_gain[k];
                fresh = 1;              /* (its properties: those of the one before, or the defaults a load starts from) */
            }
            rv = dev->xreverb[k - 1];
            props = &dev->xprops[k - 1];
        }
        if (!eax3l_apply(&s->reverb, props) && !fresh) continue;
        rl_reverb_set_props(rv, props);
        LOG_EAX("reverb: EAX4 slot %d env %lu room %ld decay %.2f hf ratio %.2f volume %ld%s", k,
                (unsigned long)s->reverb.p.environment, (long)s->reverb.p.room, s->reverb.p.decay_time,
                s->reverb.p.decay_hf_ratio, (long)s->volume, (s->flags & EAX4SLOT_ENVIRONMENT) ? " (environment)" : "");
    }
    update_all_gains(dev);      /* the sources' room / HF gains depend on the slots' reverb */
}

static void apply_reverb(rl_device *dev)
{
    if (dev->eax_version == 4) { apply_eax4(dev); return; }
    if (dev->eax_version == 2 || dev->eax_version == 3) {
        int changed = dev->eax_version == 2 ? eax2l_apply(&dev->eax2l, &dev->eax_props)
                                            : eax3l_apply(&dev->eax3l, &dev->eax_props);
        if (!changed) return;
        rl_reverb_set_props(&dev->reverb, &dev->eax_props);
        update_all_gains(dev);      /* the sources' room / HF gains depend on decay, air absorption, ... */
        if (dev->eax_version == 2)
            LOG_EAX("reverb: EAX2 env %lu room %ld decay %.2f hf ratio %.2f -> fdn %d/%d/%d/%d refl %d late %d",
                    (unsigned long)dev->eax2l.p.environment, (long)dev->eax2l.p.room, dev->eax2l.p.decay_time,
                    dev->eax2l.p.decay_hf_ratio, dev->reverb.target.fdn_delay[0], dev->reverb.target.fdn_delay[1],
                    dev->reverb.target.fdn_delay[2], dev->reverb.target.fdn_delay[3], dev->reverb.target.refl_delay,
                    dev->reverb.target.late_tap_delay[0]);
        else
            LOG_EAX("reverb: EAX3 env %lu room %ld decay %.2f hf ratio %.2f -> fdn %d/%d/%d/%d refl %d late %d",
                    (unsigned long)dev->eax3l.p.environment, (long)dev->eax3l.p.room, dev->eax3l.p.decay_time,
                    dev->eax3l.p.decay_hf_ratio, dev->reverb.target.fdn_delay[0], dev->reverb.target.fdn_delay[1],
                    dev->reverb.target.fdn_delay[2], dev->reverb.target.fdn_delay[3], dev->reverb.target.refl_delay,
                    dev->reverb.target.late_tap_delay[0]);
        return;
    }
    rl_reverb_set_eax1(&dev->reverb, dev->eax1_env, dev->eax1_volume, dev->eax1_decay, dev->eax1_damping);
    LOG_EAX("reverb: env %lu volume %.3f decay %.2f damping %.3f -> fdn %d/%d/%d/%d refl %d late %d",
            (unsigned long)dev->eax1_env, dev->eax1_volume, dev->eax1_decay, dev->eax1_damping,
            dev->reverb.target.fdn_delay[0], dev->reverb.target.fdn_delay[1], dev->reverb.target.fdn_delay[2],
            dev->reverb.target.fdn_delay[3], dev->reverb.target.refl_delay, dev->reverb.target.late_tap_delay[0]);
}

/* ---------------------------------------------------------------- mixing */

/* echoes (echo.c).  They go into the mix with the sources, before the limiter, and into no EAX effect */
static BOOL echo_begin(rl_device *dev, UINT32 frames)
{
    rl_echo_out *o = &dev->echo_out;
    const rl_hrtf_set *set = dev->hrtf.dirs ? &dev->hrtf : NULL;
    if (dev->echo_stale || !o->n || o->rate != dev->out_rate || o->lay.mask != dev->layout.mask || o->set != (dev->layout.n == 2 ? set : NULL)) {
        if (!dev->layout.n || !dev->out_rate || !rl_echo_out_init(o, set, &dev->layout, dev->out_rate)) return FALSE;
        dev->echo_stale = FALSE;
    }
    return rl_echo_begin(o, frames);
}
static void echo_mix(rl_device *dev)
{
    rl_echo_out *o = &dev->echo_out;
    for (rl_echo **q = &dev->echoes, *e; (e = *q); ) {
        if (!e->fed) rl_echo_feed(e, o, NULL);
        e->fed = 0;
        rl_echo_run(e, o);
        if (e->left && !rl_echo_ringing(e)) { *q = e->next; rl_echo_free(e); }
        else q = &e->next;
    }
    rl_echo_end(o, dev->mixbuf);
}
void rl_device_echo_set(rl_device *dev, rl_buffer *b, const rl_echo_to to[RL_ECHOES])
{
    if (!b->echo) {
        int any = 0;
        for (int k = 0; k < RL_ECHOES; k++) any |= to[k].on;
        if (!any || !(b->echo = rl_echo_new())) return;
        b->echo->next = dev->echoes;
        dev->echoes = b->echo;
    }
    rl_echo_set(b->echo, to);
}
void rl_device_echo_drop(rl_device *dev, rl_buffer *b)
{
    static const rl_echo_to none[RL_ECHOES];
    (void)dev;
    if (!b->echo) return;
    if (b->voice.playing || !g_cfg.fixes) rl_echo_set(b->echo, none);
    b->echo->left = 1;
    b->echo = NULL;
}

/* the mix's last stages, on the mixer thread's own buffers (no lock): the primary's volume, the limiter, and `post`:
 * something is in postbuf */
static void finish_mix(rl_device *dev, UINT32 frames, UINT32 nch, float master, BOOL post)
{
    if (master != 1.0f) {
        const UINT32 tot = frames * nch;
        UINT32 i = 0;
#ifdef __SSE2__
        const __m128 mv = _mm_set1_ps(master);
        for (; i + 4 <= tot; i += 4)
            _mm_storeu_ps(dev->mixbuf + i, _mm_mul_ps(_mm_loadu_ps(dev->mixbuf + i), mv));
#endif
        for (; i < tot; i++) dev->mixbuf[i] *= master;
    }

    /* ALchemy's limiter, the last thing before the samples are converted (and clipped) for the device: a mix that
     * goes above full scale is turned down for as long as it does, with 3 ms of warning, where it was cut off flat
     * (many sounds at once; one loud sound through the sinc resampler, whose peaks between two samples are higher
     * than the samples).  With the fixes, reAL's own (limiter.h) */
    _Static_assert(RL_MAXOUT <= RL_LIM_MAXCH, "a limiter channel for every output channel");
    if (dev->limiter_rate != dev->out_rate || dev->limiter.nch != nch || dev->limiter.fixed != (g_cfg.fixes != 0)) {
        rl_limiter_init(&dev->limiter, dev->out_rate, nch, g_cfg.fixes != 0);
        dev->limiter_rate = dev->out_rate;
        dev->limiter_frames = 0;
    }
    /* (speakers= with a layout the device does not have: write_out folds the mix to the device's, after this) */
    if (g_cfg.fixes)
        rl_limiter_fold(&dev->limiter, !dev->out_direct && dev->dev_layout.n >= 2 ? &dev->out_mtx[0][0] : NULL, RL_MAXOUT,
                        dev->dev_layout.n < RL_MAXOUT ? dev->dev_layout.n : RL_MAXOUT);
    rl_limiter_process(&dev->limiter, dev->mixbuf, frames);
    dev->limiter_frames += frames;
    if (dev->limiter_frames >= 5 * dev->out_rate) {     /* (what it did, every five seconds that it did anything) */
        if (dev->limiter.limited)
            LOG_INFO("mix: above full scale, held down by the limiter for %u ms of the last %u, by %.1f dB at most",
                     (unsigned)((UINT64)dev->limiter.limited * 1000 / dev->out_rate),
                     (unsigned)((UINT64)dev->limiter_frames * 1000 / dev->out_rate),
                     -20.0 * log10(dev->limiter.lowest > 1e-6f ? dev->limiter.lowest : 1e-6f));
        dev->limiter.limited = 0; dev->limiter.lowest = 1.0f;
        dev->limiter_frames = 0;
    }
    /* what the limiter doesn't see (rl_buffer_set_unlimited): added to what it let through, and the sum cut off at
     * 16 bits' full scale here, as XP's kmixer cut it.  (Not left to write_out: ALchemy's 32-bit conversion wraps a
     * sample of exactly 1.0, which the limiter kept rare.)  The limiter holds the rest 3 ms back; these aren't. */
    if (post) {
        const UINT32 tot = frames * nch;
        UINT32 i = 0;
#ifdef __SSE2__
        const __m128 mv = _mm_set1_ps(master), lo = _mm_set1_ps(-1.0f), hi = _mm_set1_ps(32767.0f / 32768.0f);
        for (; i + 4 <= tot; i += 4) {
            __m128 v = _mm_add_ps(_mm_loadu_ps(dev->mixbuf + i), _mm_mul_ps(_mm_loadu_ps(dev->postbuf + i), mv));
            _mm_storeu_ps(dev->mixbuf + i, _mm_min_ps(_mm_max_ps(v, lo), hi));
        }
#endif
        for (; i < tot; i++) {
            float v = dev->mixbuf[i] + dev->postbuf[i] * master;
            dev->mixbuf[i] = v > 32767.0f / 32768.0f ? 32767.0f / 32768.0f : v < -1.0f ? -1.0f : v;
        }
    }
}

static void mix(rl_device *dev, UINT32 frames)
{
    if (frames > dev->mixbuf_frames) {
        HeapFree(GetProcessHeap(), 0, dev->mixbuf);
        HeapFree(GetProcessHeap(), 0, dev->postbuf);
        HeapFree(GetProcessHeap(), 0, dev->sendbuf);
        HeapFree(GetProcessHeap(), 0, dev->fxtmp);
        dev->mixbuf_frames = frames * 2;
        dev->mixbuf = HeapAlloc(GetProcessHeap(), 0, dev->mixbuf_frames * RL_MAXOUT * sizeof(float));
        dev->postbuf = HeapAlloc(GetProcessHeap(), 0, dev->mixbuf_frames * RL_MAXOUT * sizeof(float));
        dev->sendbuf = HeapAlloc(GetProcessHeap(), 0, (RL_SENDS + 1) * dev->mixbuf_frames * sizeof(float));
        dev->fxtmp = HeapAlloc(GetProcessHeap(), 0, dev->mixbuf_frames * RL_MAXOUT * sizeof(float));
        if (!dev->mixbuf || !dev->postbuf || !dev->sendbuf || !dev->fxtmp) {
            HeapFree(GetProcessHeap(), 0, dev->mixbuf);
            HeapFree(GetProcessHeap(), 0, dev->postbuf);
            HeapFree(GetProcessHeap(), 0, dev->sendbuf);
            HeapFree(GetProcessHeap(), 0, dev->fxtmp);
            dev->mixbuf = dev->postbuf = dev->sendbuf = dev->fxtmp = NULL;
            dev->mixbuf_frames = 0;
            return;
        }
        dev->echo_in = dev->sendbuf + RL_SENDS * dev->mixbuf_frames;
    }
    const UINT32 nch = dev->layout.n ? dev->layout.n : 2;
    memset(dev->mixbuf, 0, frames * nch * sizeof(float));

    EnterCriticalSection(&dev->lock);
    if (dev->reverb_dirty) {
        dev->reverb_dirty = FALSE;
        apply_reverb(dev);
    }
    if (dev->eax_commit) {
        dev->eax_commit = FALSE;
        update_all_gains(dev);
    } else if (dev->eax_commit_some) {
        /* only sources' own immediate sets: when no other source or context value is waiting (set deferred), every
         * other source would be recomputed to the gains it has, so only the committed ones are */
        BOOL others = dev->eax4_ctx_pending;
        for (rl_buffer *b = dev->all; b && !others; b = b->next_all) if (!b->eax_commit_one && b->eax4_pending) others = TRUE;
        if (others) update_all_gains(dev);
        else for (rl_buffer *b = dev->all; b; b = b->next_all)
            if (b->eax_commit_one) { b->eax_commit_one = FALSE; rl_buffer_update_gains(b); }
    }
    dev->eax_commit_some = FALSE;
    /* the effect buses this period: slot 0 for EAX 1-3, every slot running an effect for EAX 4 */
    float *bus[RL_SENDS] = { NULL };
    rl_reverb *fxr[RL_SENDS] = { NULL };
    eax4fx_unit *fxu[RL_SENDS] = { NULL };
    float fxg[RL_SENDS] = { 1.0f, 1.0f, 1.0f, 1.0f };
    int nbus = 0;
    if (dev->eax_used && dev->reverb.eng[0].mem) {
        if (dev->eax_version == 4) {
            for (int k = 0; k < 4; k++) {
                if (dev->eax4s[k].type != EAX4FX_REVERB) {
                    if (!dev->fxunit[k]) continue;
                    bus[k] = dev->sendbuf + (size_t)k * dev->mixbuf_frames;
                    fxu[k] = dev->fxunit[k]; fxg[k] = dev->fx_gain[k]; nbus++;
                    continue;
                }
                rl_reverb *rv = k ? dev->xreverb[k - 1] : &dev->reverb;
                if (!rv || !rv->eng[0].mem) continue;
                bus[k] = dev->sendbuf + (size_t)k * dev->mixbuf_frames;
                fxr[k] = rv; fxg[k] = dev->fx_gain[k]; nbus++;
            }
        } else {
            bus[0] = dev->sendbuf; fxr[0] = &dev->reverb; nbus = 1;
        }
    }
    for (int k = 0; k < RL_SENDS; k++) if (bus[k]) memset(bus[k], 0, frames * sizeof(float));
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    BOOL post = FALSE;                  /* something went into postbuf */
    unsigned fed = 0;                   /* the slots a sound is sent to */
    const BOOL echo = (dev->echoes || dev->echo_out.tail) && echo_begin(dev, frames);
    rl_buffer *b = dev->playing;
    while (b) {
        rl_buffer *next = b->next_playing;
        const uint32_t from = b->is_primary ? rl_voice_cursor_bytes(&b->voice) : 0;
        if (b->fx && b->voice.playing) rl_buffer_fx_run(b, frames, dev->out_rate);  /* (not one only draining CMSS-3D's tail) */
        float *to = dev->mixbuf;
        if (b->unlimited) {
            if (!post) { memset(dev->postbuf, 0, frames * nch * sizeof(float)); post = TRUE; }
            to = dev->postbuf;
        }
        /* (one nobody can hear, and with no echo now, is not played for later ones' sake) */
        if (echo && b->echo && b->voice.playing && (b->echo->busy || b->voice.gain[0] != 0.0f || b->voice.gain[1] != 0.0f)) {
            memset(dev->echo_in, 0, frames * sizeof(float));
            b->voice.tap = dev->echo_in;
        }
        if (nbus && b->voice.playing)
            for (int k = 0; k < RL_SENDS; k++) if (b->voice.send_gain[k] > 0.0f || b->voice.cur_send[k] > 0.0f) fed |= 1u << k;
        const BOOL over = rl_voice_mix_n(&b->voice, to, nch, nbus ? bus : NULL, frames, dev->out_rate, rl_signal_event);
        if (b->voice.tap) { b->voice.tap = NULL; rl_echo_feed(b->echo, &dev->echo_out, dev->echo_in); }
        if (over)
            rl_device_stop_voice(dev, b);
        else if (!b->voice.playing && !b->voice.cmss_tail)
            rl_device_stop_voice(dev, b);
        if (b->is_primary) {
            b->mix_from = from;
            b->mix_to = rl_voice_cursor_bytes(&b->voice);
            b->mix_qpc = now.QuadPart;
        }
        b = next;
    }
    if (echo) echo_mix(dev);
    /* (ALchemy keeps the primary buffer's volume and plays everything as loud as before: 0x1001e4a0 sets the buffer's own
     * voice only; measured) */
    float master = g_cfg.fixes ? rl_db100_to_gain(dev->primary_volume) : 1.0f;
    LeaveCriticalSection(&dev->lock);

    for (int k = 0; k < RL_SENDS; k++) {
        if (!bus[k]) continue;
        /* the slot's volume, on what comes out of it, gliding over the block */
        const float g0 = dev->fx_cur[k], g1 = dev->fx_cur[k] = fxg[k];
        if (fxu[k]) {
            const float *side[2];
            eax4fx_unit_feed(fxu[k], fed >> k & 1);
            const int sides = eax4fx_unit_process(fxu[k], bus[k], side, frames);
            if (sides) rl_spread_effect(&dev->layout, side, sides, dev->mixbuf, g0, g1, frames);
        } else if (g0 == 1.0f && g1 == 1.0f) {
            rl_reverb_process_n(fxr[k], bus[k], dev->mixbuf, &dev->layout, frames);
        } else {
            memset(dev->fxtmp, 0, frames * nch * sizeof(float));
            rl_reverb_process_n(fxr[k], bus[k], dev->fxtmp, &dev->layout, frames);
            float g = g0;
            const float d = (g1 - g0) / (float)frames;
            for (UINT32 i = 0; i < frames; i++) {
                g += d;
                for (UINT32 c = 0; c < nch; c++) dev->mixbuf[i * nch + c] += dev->fxtmp[i * nch + c] * g;
            }
        }
    }

    finish_mix(dev, frames, nch, master, post);
}

static inline float clampf(float v) { return v > 1.0f ? 1.0f : v < -1.0f ? -1.0f : v; }

/* (the integer formats as ALchemy converts them, rounded to the nearest step: outconv.h.  They were cut off
 * towards zero, which left a quiet sound a step wide around zero with nothing in it) */
static inline UINT32 *dither_of(wasapi_out *w) { return g_cfg.fixes && g_cfg.dither ? &w->dither : NULL; }

static inline void put(wasapi_out *w, BYTE *dst, UINT32 at, float v)
{
    switch (w->fmt) {
    case OUT_F32: ((float *)dst)[at] = clampf(v); break;
    case OUT_S16: ((INT16 *)dst)[at] = rl_out_s16_one(v, dither_of(w)); break;
    case OUT_S32: ((INT32 *)dst)[at] = rl_out_s32_one(v, g_cfg.fixes); break;
    }
}

static void write_out(const rl_device *dev, wasapi_out *w, BYTE *dst, UINT32 frames)
{
    const float *src = dev->mixbuf;
    const UINT32 ch = w->channels, n = dev->layout.n ? dev->layout.n : 2;
    if (dev->out_direct && ch == n) {
        /* the usual case: the device has the layout's speakers; one conversion loop per format */
        const UINT32 tot = frames * ch;
        switch (w->fmt) {
        case OUT_F32: {
            float *d = (float *)dst;
            UINT32 i = 0;
#ifdef __SSE2__
            const __m128 lo = _mm_set1_ps(-1.0f), hi = _mm_set1_ps(1.0f);
            for (; i + 4 <= tot; i += 4)
                _mm_storeu_ps(d + i, _mm_min_ps(_mm_max_ps(_mm_loadu_ps(src + i), lo), hi));
#endif
            for (; i < tot; i++) d[i] = clampf(src[i]);
            return;
        }
        case OUT_S16: rl_out_s16((INT16 *)dst, src, tot, dither_of(w)); return;
        case OUT_S32: rl_out_s32((INT32 *)dst, src, tot, g_cfg.fixes); return;
        }
    }
    for (UINT32 i = 0; i < frames; i++) {
        const float *x = src + (size_t)i * n;
        if (ch == 1) { put(w, dst, i, (clampf(x[0]) + clampf(x[1])) * 0.5f); continue; }
        if (dev->out_direct) {      /* (a device of more than 8 channels: 7.1 on its first ones) */
            for (UINT32 c = 0; c < ch; c++) put(w, dst, i * ch + c, c < n ? x[c] : 0.0f);
            continue;
        }
        /* the device has other speakers than the layout: ALchemy's converter between the two */
        for (UINT32 c = 0; c < ch; c++) {
            float v = 0.0f;
            if (c < RL_MAXOUT) for (UINT32 k = 0; k < n; k++) v += x[k] * dev->out_mtx[k][c];
            put(w, dst, i * ch + c, v);
        }
    }
}

/* ---------------------------------------------------------------- speaker layout */

DEFINE_GUID(RL_PKEY_FormFactor_fmtid, 0x1da5d803, 0xd492, 0x4edd, 0x8c, 0x23, 0xe0, 0xc0, 0xff, 0xee, 0x7f, 0x0e);

static BOOL endpoint_is_headphones(IMMDevice *mmdev)
{
    IPropertyStore *ps = NULL;
    BOOL hp = FALSE;
    if (FAILED(IMMDevice_OpenPropertyStore(mmdev, STGM_READ, &ps)) || !ps) return FALSE;
    PROPERTYKEY key = { RL_PKEY_FormFactor_fmtid, 0 };
    PROPVARIANT v;
    PropVariantInit(&v);
    if (SUCCEEDED(IPropertyStore_GetValue(ps, &key, &v)) && v.vt == VT_UI4)
        hp = v.ulVal == 3 || v.ulVal == 5;    /* Headphones, Headset */
    PropVariantClear(&v);
    IPropertyStore_Release(ps);
    return hp;
}

static const char *layout_name(uint32_t m)
{
    switch (m) {
    case RL_LAYOUT_STEREO: return "stereo";
    case RL_LAYOUT_QUAD: return "quad";
    case RL_LAYOUT_51: return "5.1";
    case RL_LAYOUT_71: return "7.1";
    default: return "other";
    }
}

/* ALchemy renders the speakers Windows is set up for (fn 0x1001c1a0): stereo (or headphones), quad, 5.1 or 7.1 */
static void choose_layout(rl_device *dev, IMMDevice *mmdev, const WAVEFORMATEX *mixfmt, BOOL rate_changed)
{
    UINT32 ch = mixfmt->nChannels;
    DWORD dmask = 0;
    if (mixfmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE && mixfmt->cbSize >= 22)
        dmask = ((const WAVEFORMATEXTENSIBLE *)mixfmt)->dwChannelMask;
    if (!dmask || (UINT32)__builtin_popcount(dmask & 0xfff) != ch) dmask = rl_default_mask(ch);
    uint32_t lay = g_cfg.speakers ? g_cfg.speakers : rl_layout_for_channels(ch);
    BOOL hp = FALSE;
    if (lay == RL_LAYOUT_STEREO) hp = g_cfg.headphones >= 0 ? g_cfg.headphones : endpoint_is_headphones(mmdev);
    rl_layout nl, dl;
    float mtx[RL_MAXOUT][RL_MAXOUT];
    memset(mtx, 0, sizeof(mtx));
    rl_layout_init(&nl, lay);
    rl_layout_init(&dl, dmask & 0xfff);
    BOOL direct = ch >= 2 && (dmask & 0xfff) == lay;
    if (!direct && ch >= 2) {
        /* Windows plays a rear pair on side speakers (5.1 "surround" devices) and the other way round */
        uint32_t src = lay;
        const uint32_t back = RL_SPK_BL | RL_SPK_BR, side = RL_SPK_SL | RL_SPK_SR;
        if ((lay & back) == back && !(lay & side) && !(dmask & back) && (dmask & side) == side) src = (lay & ~back) | side;
        else if ((lay & side) == side && !(lay & back) && !(dmask & side) && (dmask & back) == back) src = (lay & ~side) | back;
        rl_layout s;
        rl_layout_init(&s, src);
        rl_convert_matrix(&s, &dl, mtx, NULL);
        if (src == (dmask & 0xfff)) direct = TRUE;      /* same speakers in the same order */
    }
    /* (under the lock: the application's threads read the layout for their sources' gains) */
    EnterCriticalSection(&dev->lock);
    dev->layout = nl;
    dev->dev_layout = dl;
    /* (the limiter reckoned the 3 ms it holds with the old speakers: it starts again) */
    if (dev->out_direct != direct || memcmp(dev->out_mtx, mtx, sizeof(mtx))) dev->limiter_rate = 0;
    dev->out_direct = direct;
    dev->layouts++;
    memcpy(dev->out_mtx, mtx, sizeof(mtx));
    /* (a new rate too: CMSS upmixers and the EAX filter coefficients are made for the rate) */
    BOOL changed = dev->out_channels != dev->layout.n || dev->headphones != hp || rate_changed;
    dev->out_channels = dev->layout.n;
    dev->headphones = hp;
    if (!dev->speaker_config_set) dev->speaker_config = rl_layout_speaker_config(lay, hp);
    if (changed) update_all_gains(dev);
    LeaveCriticalSection(&dev->lock);
    LOG_INFO("speakers: %s%s, device %lu ch (mask %03lx)%s", layout_name(lay), hp ? " (headphones)" : "",
             (unsigned long)ch, (unsigned long)dmask, dev->out_direct || ch < 2 ? "" : ", folded to the device's speakers");
}

/* ---------------------------------------------------------------- HRTF data */

static BOOL read_file(const WCHAR *path, BYTE **data, DWORD *size)
{
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    DWORD sz = GetFileSize(h, NULL), got = 0;
    BYTE *p = (sz && sz < 64 * 1024 * 1024) ? HeapAlloc(GetProcessHeap(), 0, sz) : NULL;
    BOOL ok = p && ReadFile(h, p, sz, &got, NULL) && got == sz;
    CloseHandle(h);
    if (!ok) { HeapFree(GetProcessHeap(), 0, p); return FALSE; }
    *data = p; *size = sz;
    return TRUE;
}

static void set_hrtf(rl_device *dev, rl_hrtf_set *set)
{
    EnterCriticalSection(&dev->lock);
    rl_hrtf_free(&dev->hrtf);
    dev->hrtf = *set;
    dev->echo_stale = TRUE;
    update_all_gains(dev);
    LeaveCriticalSection(&dev->lock);
}

/* hrtf=: a Linux path under Wine (/home/...) by Wine's own conversion to its DOS name (normally Z:\home\...) */
static void hrtf_path(WCHAR *out, const char *in)
{
    WCHAR *(CDECL *dosname)(LPCSTR) = in[0] == '/' ?
        (void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "wine_get_dos_file_name") : NULL;
    WCHAR *w = dosname ? dosname(in) : NULL;
    /* (a name too long for MAX_PATH: the path as it was given) */
    if (w && lstrlenW(w) < MAX_PATH) lstrcpyW(out, w);
    else if (!MultiByteToWideChar(CP_ACP, 0, in, -1, out, MAX_PATH)) out[0] = 0;
    if (w) HeapFree(GetProcessHeap(), 0, w);
}

static void load_hrtf(rl_device *dev, UINT32 rate)
{
    WCHAR cand[5][MAX_PATH + 32];       /* (wide: a folder may have letters the code page has not) */
    char shown[MAX_PATH + 32];
    int n = 0;
    if (g_cfg.hrtf_mode == 2) {
        rl_hrtf_set set;
        if (!rl_hrtf_load_builtin(&set, rate)) { LOG_INFO("HRTF: the built-in set could not be loaded, using stereo panning for 3D sounds"); return; }
        set_hrtf(dev, &set);
        LOG_INFO("HRTF: built-in (SADIE II KU100, %lu directions, %lu taps, %lu Hz)", (unsigned long)set.n_dirs,
                 (unsigned long)set.taps, (unsigned long)set.rate);
        return;
    }
    if (g_cfg.hrtf_path[0]) hrtf_path(cand[n++], g_cfg.hrtf_path);
    else {      /* reAL_hrtf.bin, then reAL_hrtf.sofa, next to reAL and in the Windows folder */
        WCHAR dir[MAX_PATH], win[MAX_PATH];
        GetModuleFileNameW(g_self, dir, MAX_PATH);
        dir[MAX_PATH - 1] = 0;          /* (a path cut at MAX_PATH has no terminator on Windows XP) */
        WCHAR *s = wcsrchr(dir, L'\\'); if (s) s[1] = 0; else dir[0] = 0;
        UINT len = GetWindowsDirectoryW(win, MAX_PATH);
        if (!len || len >= MAX_PATH) win[0] = 0;
        static const WCHAR *const names[] = { L"reAL_hrtf.bin", L"reAL_hrtf.sofa" };
        for (int k = 0; k < 2; k++) {
            lstrcatW(lstrcpyW(cand[n++], dir), names[k]);
            if (win[0]) lstrcatW(lstrcatW(lstrcpyW(cand[n++], win), L"\\"), names[k]);
        }
    }
    for (int i = 0; i < n; i++) {
        BYTE *data; DWORD size;
        if (!read_file(cand[i], &data, &size)) continue;
        rl_ansi(shown, sizeof(shown), cand[i]);
        rl_hrtf_set set;
        char why[128] = "";
        /* (a SOFA file is HDF5: its signature first) */
        int sofa = size >= 8 && !memcmp(data, "\x89HDF\r\n\x1a\n", 8);
        int ok = sofa ? rl_hrtf_load_sofa(&set, data, size, rate, why, sizeof(why)) : rl_hrtf_load(&set, data, size, rate);
        HeapFree(GetProcessHeap(), 0, data);
        if (!ok) {
            if (sofa) LOG_INFO("HRTF: %s: %s", shown, why);
            else LOG_INFO("HRTF: %s is neither a reAL_hrtf.bin nor a SOFA file", shown);
            continue;
        }
        set_hrtf(dev, &set);
        LOG_INFO("HRTF: %s (%s%lu directions in %lu rings, %lu taps, %lu Hz)", shown, sofa ? "SOFA, " : "",
                 (unsigned long)set.n_dirs, (unsigned long)set.n_rings, (unsigned long)set.taps, (unsigned long)set.rate);
        return;
    }
    if (g_cfg.hrtf_path[0]) {
        rl_ansi(shown, sizeof(shown), cand[0]);
        LOG_INFO("HRTF: %s not loaded, using stereo panning for 3D sounds", shown);
    } else LOG_INFO("HRTF: no reAL_hrtf.bin or reAL_hrtf.sofa found, using stereo panning for 3D sounds (hrtf=builtin for the built-in set)");
}

/* ---------------------------------------------------------------- WASAPI */

static void wasapi_close(wasapi_out *w)
{
    if (w->client) IAudioClient_Stop(w->client);
    if (w->render) IAudioRenderClient_Release(w->render);
    if (w->client) IAudioClient_Release(w->client);
    if (w->mmdev) IMMDevice_Release(w->mmdev);
    if (w->enumr) IMMDeviceEnumerator_Release(w->enumr);
    if (w->event) CloseHandle(w->event);
    memset(w, 0, sizeof(*w));
}

#ifndef AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
#define AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM 0x80000000
#endif
#ifndef AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY
#define AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY 0x08000000
#endif

/* the rate to open the output at (outrate=): the device's, the game's, or a fixed one */
static UINT32 wanted_rate(rl_device *dev, UINT32 device)
{
    if (g_cfg.out_rate > 0) return (UINT32)g_cfg.out_rate;
    if (!g_cfg.out_rate) return device;
    EnterCriticalSection(&dev->lock);
    UINT32 r = rl_game_rate(dev->primary_fmt.nSamplesPerSec, device);
    LeaveCriticalSection(&dev->lock);
    return r;
}

static HRESULT wasapi_open(rl_device *dev, wasapi_out *w)
{
    WAVEFORMATEX *mixfmt = NULL;
    HRESULT hr;
    memset(w, 0, sizeof(*w));

    hr = CoCreateInstance(&RL_CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER,
                          &RL_IID_IMMDeviceEnumerator, (void **)&w->enumr);
    if (FAILED(hr)) { LOG_INFO("WASAPI: no MMDeviceEnumerator (%08lx)", (unsigned long)hr); goto fail; }
    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(w->enumr, eRender, eConsole, &w->mmdev);
    if (FAILED(hr)) { LOG_INFO("WASAPI: no default render endpoint (%08lx)", (unsigned long)hr); goto fail; }
    LPWSTR id = NULL;
    if (SUCCEEDED(IMMDevice_GetId(w->mmdev, &id)) && id) {
        if (!dev->endpoint || lstrcmpW(id, dev->endpoint)) {    /* (what the last device refused, this one may take) */
            CoTaskMemFree(dev->endpoint);
            dev->endpoint = id;
            dev->rate_refused = 0;
            dev->bits16_refused = FALSE;
        } else CoTaskMemFree(id);
    }
    hr = IMMDevice_Activate(w->mmdev, &RL_IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)&w->client);
    if (FAILED(hr)) goto fail;
    hr = IAudioClient_GetMixFormat(w->client, &mixfmt);
    if (FAILED(hr)) goto fail;

    w->channels = mixfmt->nChannels;
    BOOL is_float = mixfmt->wFormatTag == 3 ||
        (mixfmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
         IsEqualGUID(&((WAVEFORMATEXTENSIBLE *)mixfmt)->SubFormat, &RL_SUBTYPE_FLOAT));
    /* (a mix format reAL does not write, 24 bits say: the stream in 16 bits, if the device takes that) */
    BOOL known = TRUE;
    if (is_float && mixfmt->wBitsPerSample == 32) w->fmt = OUT_F32;
    else if (mixfmt->wBitsPerSample == 16) w->fmt = OUT_S16;
    else if (mixfmt->wBitsPerSample == 32) w->fmt = OUT_S32;
    else known = FALSE;

    /* the mix format, at the rate outrate= asks for.  A shared stream at another rate than the device's: PipeWire
     * (through Wine) switches the device to it when it may, Windows converts (AUTOCONVERTPCM); either way the
     * buffers at that rate play as they are, unresampled */
    union { WAVEFORMATEX f; WAVEFORMATEXTENSIBLE x; } fmt;
    const UINT32 device_rate = mixfmt->nSamplesPerSec;
    UINT32 want = wanted_rate(dev, device_rate);
    if (want == dev->rate_refused) want = device_rate;
    REFERENCE_TIME dur = (REFERENCE_TIME)g_cfg.latency_ms * 10000;
    /* outbits=16: the stream in 16 bits whatever the mix format, so that the conversion is reAL's (rounded, with the
     * dither) and not the sound server's.  Refused: the mix format after all */
    BOOL as16 = !known || (g_cfg.out_bits == 16 && w->fmt != OUT_S16 && !dev->bits16_refused);
    BOOL refused16 = FALSE;             /* 16 bits refused here as a format, at the rate wanted */
    BOOL refused_rate = FALSE;          /* the rate wanted did not open here */
again:
    memset(&fmt, 0, sizeof(fmt));
    memcpy(&fmt, mixfmt, mixfmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE && mixfmt->cbSize >= 22 ?
                         sizeof(WAVEFORMATEXTENSIBLE) : sizeof(WAVEFORMATEX));
    if (fmt.f.wFormatTag != WAVE_FORMAT_EXTENSIBLE) fmt.f.cbSize = 0;
    if (as16) {
        if (fmt.f.wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
            fmt.x.SubFormat = RL_SUBTYPE_PCM;
            fmt.x.Samples.wValidBitsPerSample = 16;
        } else fmt.f.wFormatTag = WAVE_FORMAT_PCM;
        fmt.f.wBitsPerSample = 16;
        fmt.f.nBlockAlign = (WORD)(fmt.f.nChannels * 2);
    }
    /* at the rate wanted with Windows' conversion flags, then without them (an audio stack that does not know them),
     * then at the device's; each on a fresh client, as a failed Initialize may leave one unusable */
    static const DWORD convert = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    for (int t = want != device_rate || as16 ? 0 : 2; ; t++) {
        const UINT32 r = t < 2 ? want : device_rate;
        fmt.f.nSamplesPerSec = r;
        fmt.f.nAvgBytesPerSec = r * fmt.f.nBlockAlign;
        if (!w->client) {
            hr = IMMDevice_Activate(w->mmdev, &RL_IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)&w->client);
            if (FAILED(hr)) goto fail;
        }
        hr = IAudioClient_Initialize(w->client, AUDCLNT_SHAREMODE_SHARED,
                                     AUDCLNT_STREAMFLAGS_EVENTCALLBACK | (t == 0 ? convert : 0), dur, 0, &fmt.f, NULL);
        /* (16 bits at the device's own rate: tries 1 and 2 would be the same.  16 bits by choice, refused at the
         * rate wanted: the mix format at that rate comes before 16 bits at another) */
        if (SUCCEEDED(hr) || t == 2 || (t == 1 && (want == device_rate || (as16 && known)))) break;
        IAudioClient_Release(w->client);
        w->client = NULL;
        if (t == 1 && !as16) {      /* (in 16 bits it may be those that were refused: the rate is tried again) */
            LOG_INFO("WASAPI: %lu Hz refused (%08lx), using the device's %lu Hz", (unsigned long)want,
                     (unsigned long)hr, (unsigned long)device_rate);
            refused_rate = TRUE;
        }
    }
    if (FAILED(hr) && as16 && known) {
        LOG_INFO("WASAPI: 16 bits refused (%08lx), using the device's format", (unsigned long)hr);
        IAudioClient_Release(w->client);
        w->client = NULL;
        as16 = FALSE;
        refused16 = hr == AUDCLNT_E_UNSUPPORTED_FORMAT || hr == E_INVALIDARG;
        goto again;
    }
    if (FAILED(hr)) { LOG_INFO("WASAPI: Initialize failed (%08lx)", (unsigned long)hr); goto fail; }
    if (as16) w->fmt = OUT_S16;
    /* (only now that the device's own rate has opened: a device another program holds refuses every rate for a while) */
    if (refused_rate) dev->rate_refused = want;
    const UINT32 rate = fmt.f.nSamplesPerSec;
    /* (a format the device will not have is not asked for again at each reopening: 16 bits only where the mix format
     * then opened at the rate 16 bits were refused at.  Only at the device's rate, it may have been the rate that was
     * refused: 16 bits are tried again, at the device's rate, on the next opening) */
    if (refused16 && rate == want) dev->bits16_refused = TRUE;
    dev->device_rate = device_rate;

    w->event = CreateEventW(NULL, FALSE, FALSE, NULL);
    hr = IAudioClient_SetEventHandle(w->client, w->event);
    if (FAILED(hr)) goto fail;
    hr = IAudioClient_GetBufferSize(w->client, &w->buffer_frames);
    if (FAILED(hr)) goto fail;
    hr = IAudioClient_GetService(w->client, &RL_IID_IAudioRenderClient, (void **)&w->render);
    if (FAILED(hr)) goto fail;

    REFERENCE_TIME period = 0;
    IAudioClient_GetDevicePeriod(w->client, &period, NULL);

    if (dev->out_rate != rate || !dev->reverb.eng[0].mem) {
        EnterCriticalSection(&dev->lock);
        rl_reverb_free(&dev->reverb);
        rl_reverb_init(&dev->reverb, rate);
        for (int k = 0; k < 3; k++)          /* EAX 4 slot reverbs are recreated at the new rate */
            if (dev->xreverb[k]) { rl_reverb_free(dev->xreverb[k]); HeapFree(GetProcessHeap(), 0, dev->xreverb[k]); dev->xreverb[k] = NULL; }
        dev->eax4s[0].reverb.dirty = 0xffffffff;
        /* EAX 2 / 3: the new reverb takes the room the game has set (their listener has nothing new to apply, so the
         * mixer would leave it the default room until the game's next change) */
        if (dev->eax_used && (dev->eax_version == 2 || dev->eax_version == 3))
            rl_reverb_set_props(&dev->reverb, &dev->eax_props);
        dev->reverb_dirty = TRUE;
        LeaveCriticalSection(&dev->lock);
    }
    if (g_cfg.hrtf_mode && (dev->hrtf.rate != rate || !dev->hrtf.dirs))
        load_hrtf(dev, rate);
    BOOL rate_changed = dev->out_rate && dev->out_rate != rate;
    dev->out_rate = rate;
    choose_layout(dev, w->mmdev, &fmt.f, rate_changed);
    dev->period_frames = period ? (UINT32)(period * dev->out_rate / 10000000) : dev->out_rate / 100;

    /* pre-fill with silence so the first period doesn't underrun */
    BYTE *p;
    if (SUCCEEDED(IAudioRenderClient_GetBuffer(w->render, w->buffer_frames, &p)))
        IAudioRenderClient_ReleaseBuffer(w->render, w->buffer_frames, AUDCLNT_BUFFERFLAGS_SILENT);

    hr = IAudioClient_Start(w->client);
    if (FAILED(hr)) goto fail;

    LOG_INFO("WASAPI: %lu Hz%s, %lu ch, %s, buffer %lu frames, period %lu frames",
             (unsigned long)dev->out_rate, rate != device_rate ? " (outrate)" : "", (unsigned long)w->channels,
             w->fmt == OUT_F32 ? "float32" : w->fmt == OUT_S16 ? "s16" : "s32",
             (unsigned long)w->buffer_frames, (unsigned long)dev->period_frames);
    CoTaskMemFree(mixfmt);
    return S_OK;

fail:
    if (mixfmt) CoTaskMemFree(mixfmt);
    wasapi_close(w);
    return FAILED(hr) ? hr : E_FAIL;
}

/* The output opened again (mixer thread), tried every half second while there is no device.  Meanwhile, with the fixes,
 * the sounds play on in time with nothing heard: one ends, its notifications come and the cursors move, where a game that
 * waits for that stood still until there was a device again (what Windows does is not known) */
static void reopen(rl_device *dev, wasapi_out *w)
{
    wasapi_close(w);
    if (!dev->running || SUCCEEDED(wasapi_open(dev, w))) return;
    LARGE_INTEGER freq, at, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&at);
    DWORD tried = GetTickCount();
    while (dev->running) {
        if (WaitForSingleObject(dev->quit_event, g_cfg.fixes ? 10 : 500) == WAIT_OBJECT_0) return;
        if (g_cfg.fixes) {
            const UINT32 step = dev->out_rate / 100 ? dev->out_rate / 100 : 1;
            QueryPerformanceCounter(&now);
            /* (the machine asleep, say: that time did not pass for the sounds) */
            if (now.QuadPart - at.QuadPart > freq.QuadPart) at.QuadPart = now.QuadPart - freq.QuadPart / 100;
            while (dev->running && (now.QuadPart - at.QuadPart) * dev->out_rate >= step * freq.QuadPart) {
                mix(dev, step);
                at.QuadPart += step * freq.QuadPart / dev->out_rate;
            }
            if (GetTickCount() - tried < 500) continue;
        }
        if (SUCCEEDED(wasapi_open(dev, w))) return;
        tried = GetTickCount();
    }
}

/* Windows' DirectSound moves to another device when that becomes the default while a game plays; ALchemy stays on its own
 * until that goes (both seen on Windows), and so does reAL without the fixes.  Told by the system, on a thread of its
 * own: it only leaves word for the mixer thread.  (Counted: one may still be on its way when the watch ends) */
typedef struct { IMMNotificationClient iface; LONG ref; volatile LONG moved; } watcher;
static watcher *wt(IMMNotificationClient *i) { return CONTAINING_RECORD(i, watcher, iface); }
static HRESULT WINAPI wt_QueryInterface(IMMNotificationClient *i, REFIID riid, void **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &RL_IID_IMMNotificationClient)) return E_NOINTERFACE;
    InterlockedIncrement(&wt(i)->ref);
    *out = i;
    return S_OK;
}
static ULONG WINAPI wt_AddRef(IMMNotificationClient *i) { return InterlockedIncrement(&wt(i)->ref); }
static ULONG WINAPI wt_Release(IMMNotificationClient *i)
{
    const LONG r = InterlockedDecrement(&wt(i)->ref);
    if (!r) HeapFree(GetProcessHeap(), 0, wt(i));
    return r;
}
static HRESULT WINAPI wt_State(IMMNotificationClient *i, LPCWSTR id, DWORD state) { (void)i; (void)id; (void)state; return S_OK; }
static HRESULT WINAPI wt_Added(IMMNotificationClient *i, LPCWSTR id) { (void)i; (void)id; return S_OK; }
static HRESULT WINAPI wt_Default(IMMNotificationClient *i, EDataFlow flow, ERole role, LPCWSTR id)
{
    if (flow == eRender && role == eConsole && id) InterlockedExchange(&wt(i)->moved, 1);
    return S_OK;
}
static HRESULT WINAPI wt_Property(IMMNotificationClient *i, LPCWSTR id, const PROPERTYKEY key) { (void)i; (void)id; (void)key; return S_OK; }
static IMMNotificationClientVtbl wt_vtbl = { wt_QueryInterface, wt_AddRef, wt_Release, wt_State, wt_Added, wt_Added,
                                             wt_Default, wt_Property };

typedef struct { IMMDeviceEnumerator *enumr; watcher *w; int tries; DWORD at; } watch;
static void watch_start(watch *t)
{
    memset(t, 0, sizeof(*t));
    if (!g_cfg.fixes) return;
    t->w = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*t->w));
    if (!t->w) return;
    t->w->iface.lpVtbl = &wt_vtbl;
    t->w->ref = 1;
    if (FAILED(CoCreateInstance(&RL_CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &RL_IID_IMMDeviceEnumerator, (void **)&t->enumr))) {
        t->enumr = NULL;
    } else if (FAILED(IMMDeviceEnumerator_RegisterEndpointNotificationCallback(t->enumr, &t->w->iface))) {
        IMMDeviceEnumerator_Release(t->enumr);
        t->enumr = NULL;
    }
    if (!t->enumr) { wt_Release(&t->w->iface); t->w = NULL; }
    else t->w->moved = 1;       /* (it may have changed since the output was opened) */
}
static void watch_end(watch *t)
{
    if (!t->w) return;
    IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(t->enumr, &t->w->iface);
    IMMDeviceEnumerator_Release(t->enumr);
    wt_Release(&t->w->iface);
}
/* is the default device another one than w's?  (its own word repeated, or the way back after a loss, is none.)  -1: not to
 * be found out now */
static int default_moved(const watch *t, const wasapi_out *w)
{
    IMMDevice *d = NULL;
    LPWSTR a = NULL, b = NULL;
    int other = -1;
    if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(t->enumr, eRender, eConsole, &d))) return -1;
    if (SUCCEEDED(IMMDevice_GetId(d, &a)) && SUCCEEDED(IMMDevice_GetId(w->mmdev, &b))) other = lstrcmpW(a, b) != 0;
    CoTaskMemFree(a); CoTaskMemFree(b);
    IMMDevice_Release(d);
    return other;
}
/* (mixer thread) to the new default device: a fifth of a second after the last word of it, as they come in bunches.  The old
 * one is let go of only once the new one plays; one that does not open (just plugged in, or held by another program) is
 * tried for five seconds */
static void watch_follow(watch *t, rl_device *dev, wasapi_out *w)
{
    if (!t->w) return;
    if (InterlockedExchange(&t->w->moved, 0)) { t->tries = 10; t->at = GetTickCount() + 200; }
    if (!t->tries || (LONG)(GetTickCount() - t->at) < 0) return;
    const int moved = default_moved(t, w);
    if (!moved) { t->tries = 0; return; }
    if (moved > 0) {
        /* (what the old device refused, and its rate, are the old one's again if it stays) */
        const LONG was = dev->layouts;
        const UINT32 rate = dev->device_rate, refused = dev->rate_refused;
        const BOOL refused16 = dev->bits16_refused;
        WCHAR *id = dev->endpoint;
        wasapi_out n;
        dev->endpoint = NULL;
        if (SUCCEEDED(wasapi_open(dev, &n))) {
            LOG_INFO("WASAPI: moved to the new default device");
            CoTaskMemFree(id);
            wasapi_close(w);
            *w = n;
            t->tries = 0;
            return;
        }
        if (dev->layouts != was) {          /* (the mix is made for the new one by now) */
            CoTaskMemFree(id);
            t->tries = 0;
            reopen(dev, w);
            return;
        }
        CoTaskMemFree(dev->endpoint);
        dev->endpoint = id;
        dev->device_rate = rate; dev->rate_refused = refused; dev->bits16_refused = refused16;
    }
    t->at = GetTickCount() + 500;
    if (!--t->tries) LOG_INFO("WASAPI: the new default device does not open, staying on the old one");
}

typedef struct { rl_device *dev; HANDLE ready; HRESULT hr; } thread_args;

static DWORD WINAPI render_thread(LPVOID param)
{
    thread_args *a = param;
    rl_device *dev = a->dev;
    wasapi_out w;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    HRESULT open_hr = wasapi_open(dev, &w);
    a->hr = open_hr;
    SetEvent(a->ready);          /* `a` is dead after this */
    if (FAILED(open_hr)) {
        CoUninitialize();
        return 1;
    }
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    /* flush denormals to zero: decaying filter states and reverb tails would otherwise sit in the
     * denormal range during silence and cost 15-50x per sample (output changes below 1e-38 only) */
    _mm_setcsr(_mm_getcsr() | 0x8000 | 0x0040);   /* FTZ | DAZ */

    watch follow;
    watch_start(&follow);
    int failures = 0;
    while (dev->running) {
        HANDLE hs[2] = { dev->quit_event, w.event };
        DWORD r = WaitForMultipleObjects(2, hs, FALSE, 200);
        if (r == WAIT_OBJECT_0) break;
        if (InterlockedExchange(&dev->reopen, 0)) {      /* outrate=game: the game asked for another rate */
            reopen(dev, &w);
            continue;
        }
        watch_follow(&follow, dev, &w);
        if (!w.client) continue;

        UINT32 padding = 0;
        HRESULT hr = IAudioClient_GetCurrentPadding(w.client, &padding);
        /* a lost device, or one that keeps failing (an audio service restart, say): open it again */
        if (FAILED(hr) && hr != AUDCLNT_E_DEVICE_INVALIDATED && ++failures < 10) continue;
        if (FAILED(hr)) {
            LOG_INFO("WASAPI: %s (%08lx), reopening", hr == AUDCLNT_E_DEVICE_INVALIDATED ? "device invalidated" :
                     "the device keeps failing", (unsigned long)hr);
            failures = 0;
            reopen(dev, &w);
            continue;
        }
        failures = 0;

        UINT32 avail = w.buffer_frames - padding;
        if (!avail) continue;
        BYTE *dst;
        if (FAILED(IAudioRenderClient_GetBuffer(w.render, avail, &dst))) continue;
        mix(dev, avail);
        if (dev->mixbuf) {
            write_out(dev, &w, dst, avail);
            IAudioRenderClient_ReleaseBuffer(w.render, avail, 0);
        } else {
            IAudioRenderClient_ReleaseBuffer(w.render, avail, AUDCLNT_BUFFERFLAGS_SILENT);
        }
    }

    watch_end(&follow);
    wasapi_close(&w);
    CoUninitialize();
    return 0;
}

/* ---------------------------------------------------------------- lifetime */

void rl_device_addref(rl_device *dev)
{
    InterlockedIncrement(&dev->ref);
}

/* Devices shut down, kept for the next one (s_dev_cs): their lock and memory stay.  A thread in one of a buffer's methods
 * may have read the buffer's device just before the buffer left it (rl_buffer_lock) and take its lock only after the
 * device has gone; it then finds the buffer elsewhere.  A game makes one device after the other, so this holds one or two */
static rl_device *s_spare;

/* (s_dev_cs held) */
static rl_device *device_new(void)
{
    rl_device *dev = s_spare;
    if (dev) {
        s_spare = dev->next_spare;
        memset((char *)dev + sizeof(dev->lock), 0, sizeof(*dev) - sizeof(dev->lock));
        return dev;
    }
    dev = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*dev));
    if (!dev) return NULL;
    InitializeCriticalSection(&dev->lock);
    return dev;
}

/* what a device starts with, the graveyard's too */
static void device_defaults(rl_device *dev)
{
    dev->ref = 1;
    for (int k = 0; k < 4; k++) dev->fx_cur[k] = 1.0f;
    rl_listener_defaults(&dev->listener);
    dev->listener_pending = dev->listener;
    dev->primary_fmt.wFormatTag = WAVE_FORMAT_PCM;
    dev->primary_fmt.nChannels = 2;
    dev->primary_fmt.nSamplesPerSec = 22050;
    dev->primary_fmt.wBitsPerSample = 8;
    dev->primary_fmt.nBlockAlign = 2;
    dev->primary_fmt.nAvgBytesPerSec = 44100;
    dev->speaker_config = 4;     /* DSSPEAKER_STEREO, until the device is open (ALchemy reports no geometry) */
    dev->eax1_env = 0;  /* EAX_ENVIRONMENT_GENERIC */
    dev->eax1_volume = rl_eax1_presets[0].volume;
    dev->eax1_decay = rl_eax1_presets[0].decay;
    dev->eax1_damping = rl_eax1_presets[0].damping;
    eax2l_reset(&dev->eax2l);
    eax3l_reset(&dev->eax3l);
    alrv_props_default(&dev->eax_props);
}

/* a device whose thread has ended, or never ran */
static void device_free(rl_device *dev)
{
    CloseHandle(dev->quit_event);
    HeapFree(GetProcessHeap(), 0, dev->mixbuf);
    HeapFree(GetProcessHeap(), 0, dev->postbuf);
    HeapFree(GetProcessHeap(), 0, dev->sendbuf);
    HeapFree(GetProcessHeap(), 0, dev->fxtmp);
    rl_reverb_free(&dev->reverb);
    for (int k = 0; k < 3; k++) if (dev->xreverb[k]) { rl_reverb_free(dev->xreverb[k]); HeapFree(GetProcessHeap(), 0, dev->xreverb[k]); }
    for (int k = 0; k < 4; k++) eax4fx_unit_free(dev->fxunit[k]);
    for (rl_echo *e = dev->echoes, *next; e; e = next) { next = e->next; rl_echo_free(e); }
    rl_echo_out_free(&dev->echo_out);
    rl_hrtf_free(&dev->hrtf);
    CoTaskMemFree(dev->endpoint);
    EnterCriticalSection(&s_dev_cs);
    dev->next_spare = s_spare;
    s_spare = dev;
    LeaveCriticalSection(&s_dev_cs);
}

HRESULT rl_device_acquire(rl_device **out)
{
    InitOnceExecuteOnce(&s_dev_once, init_cs, NULL, NULL);
    EnterCriticalSection(&s_dev_cs);
    if (s_dev) {
        rl_device_addref(s_dev);
        *out = s_dev;
        LeaveCriticalSection(&s_dev_cs);
        return DS_OK;
    }

    rl_device *dev = device_new();
    if (!dev) { LeaveCriticalSection(&s_dev_cs); return DSERR_OUTOFMEMORY; }
    device_defaults(dev);
    dev->quit_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    dev->running = 1;

    rl_mix_prepare();            /* the resampler tables, here rather than on the mixer thread */
    rl_mix_prepare_interp(g_cfg.resampler);
    thread_args a = { dev, CreateEventW(NULL, TRUE, FALSE, NULL), E_FAIL };
    dev->thread = CreateThread(NULL, 0, render_thread, &a, 0, NULL);
    if (dev->thread) WaitForSingleObject(a.ready, INFINITE);
    CloseHandle(a.ready);

    if (!dev->thread || FAILED(a.hr)) {
        LOG_INFO("device init failed (%08lx)", (unsigned long)a.hr);
        dev->running = 0;
        SetEvent(dev->quit_event);
        if (dev->thread) { WaitForSingleObject(dev->thread, INFINITE); CloseHandle(dev->thread); }
        device_free(dev);               /* (wasapi_open may have loaded the HRTF before failing) */
        LeaveCriticalSection(&s_dev_cs);
        return DSERR_NODRIVER;
    }

    s_dev = dev;
    *out = dev;
    LeaveCriticalSection(&s_dev_cs);
    /* the device runs a thread in this module, and a game can free dsound.dll while it still holds a buffer that keeps
     * the device (Need for Speed III frees and loads it for each sound setting in its menu, keeping one buffer each
     * time): the thread then runs on in unmapped code, or in the next load's copy, and the game crashes.  So once a
     * device has run, reAL stays loaded (as it does for its DirectMusic and MIDI hooks); a FreeLibrary only drops a
     * count, and the next load gets this copy and its device back. */
    static LONG s_pinned;
    if (!InterlockedExchange(&s_pinned, 1)) {
        HMODULE pin;
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, (LPCSTR)rl_device_acquire, &pin))
            LOG_INFO("cannot pin reAL in memory (%lu)", GetLastError());
    }
    return DS_OK;
}

/* buffers a game still holds after their DirectSound object went (rl_buffers_orphan) move here: a device with no
 * thread and no output, never freed, whose state their methods may still read and write.  The real device then has
 * nothing left keeping it, so it shuts down with its last DirectSound object as it would without them, and the next
 * DirectSound gets a fresh one. */
static rl_device *s_grave;
static INIT_ONCE s_grave_once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK grave_init(PINIT_ONCE o, PVOID p, PVOID *c)
{
    (void)o; (void)p; (void)c;
    rl_device *g = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*g));
    if (!g) return TRUE;
    InitializeCriticalSection(&g->lock);
    device_defaults(g);                         /* (its reference its own: never reaches 0) */
    rl_layout_init(&g->layout, 0x3);
    g->dev_layout = g->layout;
    g->out_rate = 48000;
    g->out_channels = 2;
    s_grave = g;
    return TRUE;
}
rl_device *rl_device_grave(void)
{
    InitOnceExecuteOnce(&s_grave_once, grave_init, NULL, NULL);
    return s_grave;
}

void rl_device_release(rl_device *dev)
{
    if (dev && dev == s_grave) { InterlockedDecrement(&dev->ref); return; }
    EnterCriticalSection(&s_dev_cs);
    if (InterlockedDecrement(&dev->ref)) { LeaveCriticalSection(&s_dev_cs); return; }
    s_dev = NULL;
    LeaveCriticalSection(&s_dev_cs);

    LOG_INFO("device shutting down");
    dev->running = 0;
    SetEvent(dev->quit_event);
    WaitForSingleObject(dev->thread, INFINITE);
    CloseHandle(dev->thread);
    device_free(dev);
}
