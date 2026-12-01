/* reDM: internal data structures of the DirectMusic performance port (dmime.dll / dmband.dll, DirectX 9 5.3.x).
 *
 * The objects mirror Microsoft's: performance messages (pmsgs) with their queues, segments with their tracks, segment
 * states, bands.  Field comments give the original offsets where code depends on them.  All MUSIC_TIME values are int32
 * and REFERENCE_TIME values int64 (100 ns), with the original's signed comparisons. */
#ifndef REAL_DMI_H
#define REAL_DMI_H
#include <stdint.h>
#include <stddef.h>

typedef int32_t mtime_t;
typedef int64_t rtime_t;
typedef struct { uint32_t d1; uint16_t d2, d3; uint8_t d4[8]; } dm_guid;

/* HRESULTs */
#define DM_OK               0
#define DM_FALSE            1
#ifndef DMUS_S_REQUEUE
#define DMUS_S_REQUEUE      0x08781200
#endif
#ifndef DMUS_S_FREE
#define DMUS_S_FREE         0x08781201
#endif
#ifndef DMUS_S_END
#define DMUS_S_END          0x08781202
#endif
#define DM_E_FAIL           ((int32_t)0x80004005)
#define DMUS_E_CHUNKNOTFOUND_ ((int32_t)0x88781117)
#define DMUS_E_NOT_INIT_    ((int32_t)0x88781162)
#define DM_E_POINTER        ((int32_t)0x80004003)
#define DM_E_NOTIMPL        ((int32_t)0x80004001)
#define DM_E_INVALIDARG     ((int32_t)0x80070057)
#define DM_E_OUTOFMEMORY    ((int32_t)0x8007000e)
#ifndef DMUS_E_NOT_FOUND
#define DMUS_E_NOT_FOUND    ((int32_t)0x88781161)
#endif
#ifndef DMUS_E_NOT_INIT
#define DMUS_E_NOT_INIT     ((int32_t)0x88781162)
#endif
#ifndef DMUS_E_TYPE_DISABLED
#define DMUS_E_TYPE_DISABLED ((int32_t)0x88781163)
#endif
#ifndef DMUS_E_TYPE_UNSUPPORTED
#define DMUS_E_TYPE_UNSUPPORTED ((int32_t)0x88781164)
#endif
#ifndef DMUS_E_SET_UNSUPPORTED
#define DMUS_E_SET_UNSUPPORTED ((int32_t)0x88781123)
#endif
#ifndef DMUS_E_GET_UNSUPPORTED
#define DMUS_E_GET_UNSUPPORTED ((int32_t)0x88781124)
#endif
#ifndef DMUS_E_NO_MASTER_CLOCK
#define DMUS_E_NO_MASTER_CLOCK ((int32_t)0x88781170)
#endif
#ifndef DMUS_E_TRACK_NOT_FOUND
#define DMUS_E_TRACK_NOT_FOUND ((int32_t)0x88781166)
#endif
#ifndef DMUS_E_NOT_FOUND_PCH
#define DMUS_E_NOT_FOUND_PCH ((int32_t)0x8878122b)
#endif
#ifndef DMUS_E_ALREADY_SENT
#define DMUS_E_ALREADY_SENT ((int32_t)0x88781204)
#endif
#ifndef DMUS_S_LAST_TOOL
#define DMUS_S_LAST_TOOL    0x08781211
#endif
#ifndef DMUS_E_AUDIOPATH_INACTIVE
#define DMUS_E_AUDIOPATH_INACTIVE ((int32_t)0x88781229)
#endif
#ifndef DMUS_E_CANNOT_FREE
#define DMUS_E_CANNOT_FREE  ((int32_t)0x88781205)
#endif

/* pmsg types and flags */
enum { PT_MIDI = 0, PT_NOTE, PT_SYSEX, PT_NOTIFICATION, PT_TEMPO, PT_CURVE, PT_TIMESIG, PT_PATCH, PT_TRANSPOSE,
       PT_CHANNEL_PRIORITY, PT_STOP, PT_DIRTY, PT_WAVE, PT_LYRIC };
#define PF_REFTIME        0x01
#define PF_MUSICTIME      0x02
#define PF_TOOL_IMMEDIATE 0x04
#define PF_TOOL_QUEUE     0x08
#define PF_TOOL_ATTIME    0x10
#define PF_TOOL_FLUSH     0x20
#define PF_LOCKTOREFTIME  0x40
#define PF_DX8            0x80
#define PF_RESOLVE_MASK   0x01E03C00u

#define NOTEF_NOTEON        1
#define NOTEF_NOINVALIDATE  2
#define NOTEF_NOINVALIDATE_INSCALE 4
#define NOTEF_NOINVALIDATE_INCHORD 8
#define NOTEF_REGENERATE    0x10
#define CURVEF_RESET        1
#define CURVEF_START_FROM_CURRENT 2
enum { CURVET_PB = 3, CURVET_CC = 4, CURVET_MAT = 5, CURVET_PAT = 6, CURVET_RPN = 7, CURVET_NRPN = 8 };
enum { CURVES_LINEAR = 0, CURVES_INSTANT = 1, CURVES_EXP = 2, CURVES_LOG = 3, CURVES_SINE = 4 };

#define PCH_BROADCAST_PERFORMANCE 0xffffffffu
#define PCH_BROADCAST_AUDIOPATH   0xfffffffeu
#define PCH_BROADCAST_SEGMENT     0xfffffffdu
#define PCH_BROADCAST_GROUPS      0xfffffffcu
#define PCH_KILL_ME               0xfffffff0u

/* internal header flags (hdr+4) */
#define HF_MAGIC    0xCAFE0u
#define HF_INQUEUE  0x1u
#define HF_MARK     0x2u
#define HF_INPLAY   0x4u        /* allocated while a track was playing: track tempo pmsgs are ignored */
#define HF_ARMED    0x8u        /* curve reset armed by an invalidation */
#define HF_REQUEUE  0x100000u

/* a performance message: DMUS_PMSG plus every type's fields (the original overlays them; nothing reads across types) */
typedef struct dm_pmsg dm_pmsg;
struct dm_pmsg {
    dm_pmsg *next;          /* hdr+0x00 */
    uint32_t hflags;        /* hdr+0x04 */
    rtime_t rtlast;         /* hdr+0x10 */
    /* DMUS_PMSG */
    uint32_t size;
    rtime_t rt;             /* +0x08 */
    mtime_t mt;             /* +0x10 */
    uint32_t flags;         /* +0x14 */
    uint32_t pch;           /* +0x18 */
    uint32_t vpch;          /* +0x1c virtual track id */
    int tool;               /* +0x20 pTool: 0 none, 1 the performance's output tool, 2 an application's tool (in ext) */
    uint32_t type;          /* +0x28 */
    uint32_t voice;         /* +0x2c */
    uint32_t group;         /* +0x30 */
    void *user;             /* +0x34 punkUser (a segment state for notifications) */
    int userref;            /* user holds a reference (released when the message is freed) */
    const void *stopseg, *stopss;   /* an application's STOP: its punkUser as a segment or a state (compared only) */
    /* NOTE */
    mtime_t n_dur;          /* +0x38 */
    uint16_t n_musicval;    /* +0x3c */
    uint16_t n_measure;     /* +0x3e */
    int16_t n_offset;       /* +0x40 */
    uint8_t n_beat, n_grid, n_vel, n_flags, n_timerange, n_durrange, n_velrange, n_playmode, n_subchord, n_midival;
    int8_t n_transpose;
    /* MIDI (status, data1, data2), PATCH (instrument, msb, lsb) */
    uint8_t m_status, m_b1, m_b2;
    /* TRANSPOSE */
    int16_t t_transpose;
    uint16_t t_merge;
    /* CHANNEL_PRIORITY */
    uint32_t priority;
    /* TEMPO; internal tempo map entries also keep the master tempo (hdr+0x58) */
    double tempo;
    float master;
    /* CURVE */
    mtime_t c_dur;          /* +0x38 */
    mtime_t c_origstart;    /* +0x3c */
    mtime_t c_resetdur;     /* +0x40 */
    int16_t c_start, c_end, c_reset;    /* +0x44 +0x46 +0x48 */
    uint16_t c_measure;     /* +0x4a (the output tool's step interval) */
    int16_t c_offset;       /* +0x4c */
    uint8_t c_beat, c_grid, c_type, c_shape, c_cc, c_flags;
    uint16_t c_param, c_merge;
    /* SYSEX */
    uint32_t sx_len;
    uint8_t *sx_data;
    /* NOTIFICATION / TIMESIG */
    dm_guid nf_guid;
    uint32_t nf_option, nf_field1, nf_field2;
    uint8_t ts_bpm, ts_beat;
    uint16_t ts_grids;
    /* WAVE (DMUS_WAVE_PMSG) */
    rtime_t w_startoff;     /* +0x38 */
    rtime_t w_dur;          /* +0x40 */
    int32_t w_offset;       /* +0x48 */
    int32_t w_vol;          /* +0x4c */
    int32_t w_pitch;        /* +0x50 */
    uint8_t w_flags;        /* +0x54 DMUS_WAVEF_* */
    struct dm_wvoice *w_voice;      /* punkUser: the port's voice */
    /* the application's view of the message (the host's DMUS_PMSG, with pTool, pGraph and data the engine does not
     * keep): made when the message first reaches the application, freed with it (dm_toolops) */
    void *ext;
};
#define WAVEF_OFF 1
#define WAVEF_STREAMING 2
#define WAVEF_NOINVALIDATE 4
#define WAVEF_NOPREROLL 8
#define WAVEF_IGNORELOOPS 0x20

typedef struct { dm_pmsg *head, *hint; } dm_queue;

/* ------------------------------------------------------------------ loaded objects */
typedef struct dm_collection dm_collection;     /* a DLS collection (dmdls.c) */

/* a track's mute track answers by PChannel (dmime 7731e1ff) */
typedef struct dm_mutenode { mtime_t next; uint32_t pch, map; int32_t mute; struct dm_mutenode *link; } dm_mutenode;
void dm_mutes_free(dm_mutenode *n);

/* sequence track */
typedef struct { mtime_t mt, dur; uint32_t pch; int16_t off; uint8_t status, b1, b2; } dm_seqitem;
typedef struct { mtime_t start, dur, resetdur; uint32_t pch; int16_t off, sval, eval, rval;
                 uint8_t type, shape, cc, flags; uint16_t param, merge; } dm_curveitem;
typedef struct { uint32_t pch; dm_seqitem *ev; int nev; dm_curveitem *cv; int ncv;
                 int evcap, cvcap; } dm_seqpart;     /* (caps: the arrays' sizes while load_seq grows them) */
typedef struct {
    dm_seqpart *parts; int nparts;     /* in part-list order (reverse of first appearance) */
    uint32_t *pchs; int npchs;         /* first-appearance order (SetPChannelsUsed) */
    struct dm_mutenode *mutes;         /* +0x3c the mute track's answers, by PChannel (7731e1ff) */
} dm_seqtrack;

typedef struct { mtime_t mt; double tempo; } dm_tempoitem;
typedef struct { dm_tempoitem *items; int n; int active, setbyparam; uint32_t version; } dm_tempotrack;

typedef struct { mtime_t mt; uint8_t bpm, beat; uint16_t grids; } dm_tsitem;
typedef struct { dm_tsitem *items; int n; int active, setbyparam; } dm_tstrack;

/* band instrument (dmband INST) */
/* an instrument's download to a port (dmband keys these on the port object: each performance's is its own) */
typedef struct dm_dlrec { struct dm_dlrec *next; void *dl; uint32_t port; int refs; } dm_dlrec;
typedef struct {
    uint32_t patch, assign, priority;
    uint8_t pan, vol; int16_t transpose;
    uint32_t pch, flags, ranges[4];
    int16_t pbrange;
    dm_collection *coll;
    dm_dlrec *dl;
    int notinfile;                      /* MIDI file import: a default instrument, neither sent nor downloaded */
    int smf; uint32_t sendpatch;        /* GUID_StandardMIDIFile: downloads take the GM program, the band still sends sendpatch */
} dm_inst;
typedef struct dm_band {
    int refs;                           /* references beyond the first (dm_band_release) */
    uint16_t name[64]; dm_guid guid; int hasguid;   /* its UNFO name and 'guid' */
    mtime_t logical, physical;
    dm_inst *inst; int ninst;          /* list order = reverse of the file's lbin order */
    uint32_t groupbits;
    int mode;
} dm_band;
typedef struct {
    dm_band **bands; int nbands;       /* sorted by logical time; equal times in reverse load order */
    int autodl, lockautodl;
    uint32_t validate;
} dm_bandtrack;

/* ------------------------------------------------------------------ waves (dmwave.c: dswave CDirectSoundWave) */
typedef struct dm_wave {
    int refs;
    uint16_t channels, bits;
    uint32_t rate, frames;          /* PCM as played: interleaved 8-bit unsigned or 16-bit */
    uint8_t *data;
    uint32_t filerate, fileframes, skip;   /* the file's own format (the length in ms comes from these) */
    int streaming, nopreroll;       /* GetStreamingParms: DMUS_WAVEF_STREAMING, DMUS_WAVEF_NOPREROLL */
    rtime_t readahead;
    dm_guid guid; int hasguid;
    uint32_t vers[2]; int hasvers;
    char name[64];
    void *wrapper;                  /* the COM object (weak) */
} dm_wave;
/* a compressed format's decoder (the host's ACM): fills ch, rate and bits unless set (the 'wavu' format) */
typedef int (*dm_wave_decoder)(const uint8_t *wfx, uint32_t wfxlen, const uint8_t *in, uint32_t inlen,
                               uint8_t **out, uint32_t *outlen, uint16_t *ch, uint32_t *rate, uint16_t *bits);
void dm_wave_set_decoder(dm_wave_decoder fn);
/* the length of a compressed wave without a 'fact' chunk from its decoded samples (dswave counts compressed blocks,
 * which decides streaming and a .wav segment's length wrongly) */
void dm_wave_set_fix_length(int on);
dm_wave *dm_wave_load(const void *data, size_t size);
void dm_wave_addref(dm_wave *w);
void dm_wave_release(dm_wave *w);
uint32_t dm_wave_length_ms(const dm_wave *w);

/* wave track (dmime CWavTrack 77328647): parts sorted by PChannel, items in play order */
typedef struct dm_dlnode { struct dm_dlnode *next; void *dl; } dm_dlnode;
typedef struct dm_waveitem {
    struct dm_waveitem *next;   /* +0x50 */
    int64_t rt;                 /* +0x00 rtTime (a music time unless the track plays in clock time) */
    int32_t vol, pitch;         /* +0x08 +0x0c */
    uint32_t variations;        /* +0x10 */
    int64_t startoff;           /* +0x18 rtStartOffset (reference time) */
    int64_t dur;                /* +0x20 rtDuration (a music time unless clock time) */
    mtime_t logical;            /* +0x28 */
    uint32_t flags;             /* +0x2c */
    dm_wave *wave;              /* +0x30 */
    dm_dlnode *dls;             /* +0x34 the streaming downloads made for it */
    uint16_t volrange, pitchrange;  /* +0x38 */
    int streaming, nopreroll;   /* +0x3c +0x40 */
    uint32_t loopstart, loopend;    /* +0x44 +0x48 */
    int32_t index;              /* +0x4c voice slot */
} dm_waveitem;
typedef struct dm_wavepart {
    struct dm_wavepart *next;
    uint32_t pch, index;
    int32_t vol;
    uint32_t variations, lock, flags;
    dm_waveitem *items;
} dm_wavepart;
typedef struct dm_wavetrack {
    int32_t vol; uint32_t flags;            /* +0x30 +0x34 DMUS_WAVETRACKF_SYNC_VAR 1, PERSIST_CONTROL 2 */
    uint32_t nparts; uint32_t *pchs;        /* +0x38 +0x3c */
    dm_wavepart *parts;                     /* +0x40 */
    uint32_t version;                       /* +0x48 */
    uint32_t aud[6];                        /* +0x50 audition: variation, pchannel, index, lock, by part, by lock */
    int autodl, autodl_set;                 /* +0x68 +0x6c */
    uint32_t *persistvar, *persistused;     /* +0x70 +0x74 */
    uint32_t nitems;                        /* +0x78 */
    struct wsdl *sdl;                       /* +0x80 streaming downloads in use, by state */
    struct dm_mutenode *mutes;              /* +0x4c the mute track's answers, by PChannel (7731e1ff) */
} dm_wavetrack;

enum { TRK_OTHER = 0, TRK_SEQ, TRK_TEMPO, TRK_TIMESIG, TRK_BAND, TRK_SYSEX, TRK_WAVE, TRK_MARKER,
       TRK_LYRICS, TRK_SEGTRIG, TRK_PARAMCTL,
       TRK_CHORD, TRK_COMMAND, TRK_MUTE, TRK_STYLE, TRK_MOTIF, TRK_PATTERN,   /* TRK_CHORD on are dmstyle's (dmsty.h) */
       TRK_CHORDMAP, TRK_SIGNPOST,        /* dmcompos's (dmcomp.h) */
       TRK_SCRIPT };                      /* dmscript's */
/* the marker track (dmime CMarkerTrack 77321d13): valid start points ('vals') and play markers ('play'), sorted */
typedef struct dm_marker { struct dm_marker *next; mtime_t t; } dm_marker;
typedef struct { dm_marker *starts, *plays; } dm_markertrack;
/* the 'MARK' list's chunks (the data after the list type) */
dm_markertrack *dm_markertrack_load(const uint8_t *p, size_t n, int32_t *hr);
void dm_markertrack_free(dm_markertrack *T);
/* the lyrics track (dmime 77310adb): 'lyre' events, sorted by logical time; the text as written (UTF-16) */
typedef struct dm_lyric { struct dm_lyric *next; uint32_t flags, timing; mtime_t logical, physical; uint16_t *text; uint32_t len; } dm_lyric;
typedef struct { dm_lyric *items; uint32_t gen; } dm_lyricstrack;
/* the segment trigger track (dmime 77310aa3): 'lseg' events (a segment, or a style's motif, played with the flags) */
struct dm_segment;
typedef struct dm_segtrig { struct dm_segtrig *next; mtime_t logical, physical; uint32_t playflags, flags; struct dm_segment *seg; } dm_segtrig;
typedef struct { dm_segtrig *items; uint32_t gen, hflags; int depth; } dm_segtrigtrack;
dm_lyricstrack *dm_lyricstrack_load(const uint8_t *p, size_t n, int32_t *hr);   /* the 'lyrt' list's data */
void dm_lyricstrack_free(dm_lyricstrack *T);
void dm_segtrigtrack_free(dm_segtrigtrack *T);
/* the script track (dmscript CDirectMusicScriptTrack): 'scre' events (a routine of a script, called at the event's
 * physical time), sorted by logical time; the script is the COM object (IDirectMusicScript, one reference: the COM
 * layer's dm_unk_ref) */
typedef struct dm_scriptev { struct dm_scriptev *next; uint32_t flags; mtime_t logical, physical; void *script; uint16_t *routine; } dm_scriptev;
typedef struct { dm_scriptev *items; uint32_t gen; int errnotify; } dm_scripttrack;
extern void (*dm_unk_ref)(void *unk, int add);     /* AddRef (add) / Release of a COM object the engine holds */
void dm_scripttrack_free(dm_scripttrack *T);
/* the parameter control track (dmime 77310eae): objects in the path ('proh', DMUS_IO_PARAMCONTROLTRACK_OBJECTHEADER)
 * with parameters ('prph') and their curves ('prcc', DMUS_IO_PARAMCONTROLTRACK_CURVEINFO); both lists newest first
 * (the reverse of the file), as the original keeps them */
typedef struct { int32_t start, end; float v0, v1; uint32_t curve, flags; } dm_pccurve;
typedef struct dm_pcparam { struct dm_pcparam *next; uint32_t flags, index; dm_pccurve *c; int n; } dm_pcparam;
typedef struct dm_pcobj {
    struct dm_pcobj *next;
    uint32_t flags; dm_guid fmt; uint32_t pch, stage, buffer; dm_guid obj; uint32_t index;
    dm_pcparam *params;
} dm_pcobj;
typedef struct { dm_pcobj *objs; int nobj, nparam; uint32_t gen; } dm_paramtrack;
dm_paramtrack *dm_paramtrack_load(const uint8_t *p, size_t n, int32_t *hr);    /* the 'prmt' list's data */
void dm_paramtrack_free(dm_paramtrack *T);
typedef struct { mtime_t mt; uint32_t len; uint8_t *data; } dm_sysexitem;
typedef struct { dm_sysexitem *items; int n; uint32_t validate; } dm_sysextrack;
/* a track object (IDirectMusicTrack): shared by the segments it was inserted in and the states playing it */
typedef struct dm_track {
    int refs;
    int kind;
    dm_guid clsid;
    void *data;
    int notify;             /* AddNotificationType accepted (time signature track: GUID_NOTIFICATION_MEASUREANDBEAT) */
    void *wrapper;          /* the COM object (weak) */
    void *users;            /* the performance's states playing it (dmperf.c's sstrack list) */
} dm_track;
/* called around a track's data being replaced by its Load (after = 0 before, 1 after); set by the performance */
extern void (*dm_track_replace_hook)(dm_track *t, int after);
/* a segment's entry for a track (dmime's track list item): the segment's own group, config, position, priority */
typedef struct dm_segtrack {
    dm_track *t;
    uint32_t position, group, config, priority;
} dm_segtrack;

/* a segment's notification types (dmime 7731322f): fromperf = added because the performance has it */
typedef struct { dm_guid g; int fromperf; } dm_ntype;

typedef struct dm_segment {
    int refs;
    uint32_t repeats, resolution, ioflags;
    rtime_t rtlength, rtloopstart, rtloopend, rtplaystart;
    mtime_t length, playstart, loopstart, loopend;
    dm_segtrack *tracks; int ntracks;  /* segment track order */
    uint32_t *pchs; int npchs;
    uint32_t version;
    char name[64];
    dm_ntype *ntypes; int nntypes;
    void *wrapper;          /* the COM object (weak) */
    int partial;            /* a track failed to load and was left out (DMUS_S_PARTIALLOAD) */
    int nohdr;              /* loaded from a form without 'segh': the header is the segment's from before */
    int32_t loaderr;        /* what failed the Load (a track header naming neither a chunk nor a list) */
} dm_segment;

/* notification types (dmusici.h) */
static const dm_guid GUID_NOTIFICATION_SEGMENT_ = { 0xd2ac2899, 0xb39b, 0x11d1, { 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd } };
static const dm_guid GUID_NOTIFICATION_MEASUREANDBEAT_ = { 0xd2ac289a, 0xb39b, 0x11d1, { 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd } };
static const dm_guid GUID_NOTIFICATION_CHORD_ = { 0xd2ac289b, 0xb39b, 0x11d1, { 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd } };
static const dm_guid GUID_NOTIFICATION_RECOMPOSE_ = { 0xd348372b, 0x945b, 0x45ae, { 0xa5, 0x22, 0x45, 0x0f, 0x12, 0x5b, 0x84, 0xa5 } };
static const dm_guid GUID_NOTIFICATION_COMMAND_ = { 0xd2ac289c, 0xb39b, 0x11d1, { 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd } };
/* dmstyle's chord track tells the performance of a chord change with a notification of this type (dmime 7730e5b7) */
static const dm_guid GUID_NOTIFICATION_PRIVATE_CHORD_ = { 0xf5c19571, 0x7e1e, 0x4fff, { 0xb9, 0x49, 0x7f, 0x74, 0xa6, 0x6f, 0xdf, 0xc0 } };
static const dm_guid GUID_NOTIFICATION_PERFORMANCE_ = { 0x81f75bc5, 0x4e5d, 0x11d2, { 0xbc, 0xc7, 0x00, 0xa0, 0xc9, 0x22, 0xe6, 0xeb } };
/* DMUS_NOTIFICATION_* options */
enum { NOTIF_SEGSTART = 0, NOTIF_SEGEND, NOTIF_SEGALMOSTEND, NOTIF_SEGLOOP, NOTIF_SEGABORT };
enum { NOTIF_MUSICSTARTED = 0, NOTIF_MUSICSTOPPED, NOTIF_MUSICALMOSTEND };
/* IDirectMusicSegment::AddNotificationType / RemoveNotificationType (fromperf: on behalf of the performance) */
int dm_segment_add_notification(dm_segment *s, const dm_guid *g, int fromperf);
int dm_segment_remove_notification(dm_segment *s, const dm_guid *g, int fromperf);
int dm_segment_has_notification(const dm_segment *s, const dm_guid *g);
int dm_track_add_notification(dm_track *t, const dm_guid *g);      /* a track's own (S_FALSE: not one it sends) */
int dm_track_remove_notification(dm_track *t, const dm_guid *g);

/* segment loading: resolve a DLS reference (DMRF) of a band instrument; NULL guid/file means the default GM set */
typedef dm_collection *(*dm_getcoll_fn)(void *ctx, const dm_guid *guid, const char *file);
dm_segment *dm_segment_load(const void *data, size_t size, dm_getcoll_fn getcoll, void *ctx);
/* with wave references too (a wave track's DMRF: guid, file, name); a RIFF WAVE file loads as a one-wave segment */
typedef dm_wave *(*dm_getwave_fn)(void *ctx, const dm_guid *guid, const char *file, const char *name);
dm_segment *dm_segment_load_ex(const void *data, size_t size, dm_getcoll_fn getcoll, dm_getwave_fn getwave, void *ctx);
/* time(NULL) for the seeds (tests fix it); a style track's creation reseeds the application thread's rand() */
void dm_set_time_source(long (*fn)(void));
void dm_style_srand(void);
uint32_t *dm_app_rand_state(void);
/* with style references too (a style track's DMRF: guid, file, name; the style comes with a reference) */
struct dms_style;
typedef struct dms_style *(*dm_getstyle_fn)(void *ctx, const dm_guid *guid, const char *file, const char *name);
typedef struct dmc_chordmap *(*dm_getcmap_fn)(void *ctx, const dm_guid *guid, const char *file, const char *name);
/* a segment trigger track's segment reference (a segment, with a reference) */
typedef struct dm_segment *(*dm_getseg_fn)(void *ctx, const dm_guid *guid, const char *file, const char *name);
typedef struct { dm_getcoll_fn getcoll; dm_getwave_fn getwave; dm_getstyle_fn getstyle; void *ctx; dm_getcmap_fn getcmap;
                 dm_getseg_fn getseg;
                 void *(*getscript)(void *ctx, const dm_guid *guid, const char *file, const char *name, int32_t *hr);
                 int (*hasclass)(void *ctx, const dm_guid *clsid);  /* a COM class that can be made (a track's) */
               } dm_loadcb;
dm_segtrigtrack *dm_segtrigtrack_load(const uint8_t *p, size_t n, const dm_loadcb *cb, int32_t *hr);   /* 'segt' data */
dm_scripttrack *dm_scripttrack_load(const uint8_t *p, size_t n, const dm_loadcb *cb, int32_t *hr);   /* 'scrt' data */
dm_segment *dm_segment_new(void);
dm_segment *dm_segment_load_cb(const void *data, size_t size, const dm_loadcb *cb);
dm_segment *dm_segment_from_wave(dm_wave *w);
/* a band's 'DMBD' form (the data after the form type), as dmband loads it */
dm_band *dm_band_load(const void *data, size_t size, dm_getcoll_fn getcoll, void *ctx);
void dm_band_addref(dm_band *b);
void dm_band_release(dm_band *b);
/* a band into a band track (dmband 7720271c: before the first at its time or later; the caller's reference) */
void dm_bandtrack_add(dm_bandtrack *t, dm_band *b);
/* a copy of a band (one reference; the instruments in reverse order, as dmband copies them) */
dm_band *dm_band_copy(const dm_band *b);
/* dmband 7720322d IDirectMusicBand::CreateSegment: a segment with a band track holding the band (auto-download off) */
dm_segment *dm_band_segment(dm_band *b);
/* a Standard MIDI File (or RMID) as dmime imports it (dmsmf.c) */
dm_segment *dm_segment_from_midi(const void *data, size_t size, dm_getcoll_fn getcoll, void *ctx);
int dm_is_midi(const void *data, size_t size);
/* dmseg.c internals the MIDI importer builds on */
/* a new track object of the kind with its data (one reference; the track owns the data, and frees it when there is
 * no memory for the track); add / drop references */
dm_track *dm_track_new(int kind, const dm_guid *clsid, void *data);
void dm_track_addref(dm_track *t);
void dm_track_release(dm_track *t);
/* a track of a track class on its own (CoCreateInstance): its kind (-1: not one reDM has), the empty track, its
 * IPersistStream::Load from its chunk (the chunk header included) */
int dm_track_class_kind(const dm_guid *clsid);
dm_track *dm_track_create(const dm_guid *clsid);
int dm_track_can_play(const dm_track *t);
int dm_track_load_chunk(dm_track *t, const uint8_t *p, size_t n, const dm_loadcb *cb);
/* the same in two steps: the parse (without the performance's lock: it calls the loader), then the swap (with it) */
int dm_track_parse_chunk(const dm_track *t, const uint8_t *p, size_t n, const dm_loadcb *cb, void **out);
void dm_track_set_data(dm_track *t, void *d);
/* Clone: a track's data in [start, end) moved to 0 (77..: per kind); a segment's tracks cloned (77313a27).
 * dm_set_clone_fix: keep what the original's clones lose (wave item ranges, a band carried over without a later band) */
dm_track *dm_track_clone(const dm_track *t, mtime_t start, mtime_t end, int *hr);
dm_segment *dm_segment_clone(const dm_segment *s, mtime_t start, mtime_t end, int *hr);
/* IDirectMusicTrack8::Join: `other` (a track of the same kind) appended at mtjoin, in place or into *result (a new
 * track holding [0, mtjoin) of t); ctx is the segment whose time signatures count the measures */
dm_track *dm_track_clone(const dm_track *t, mtime_t start, mtime_t end, int *hr);
int dm_track_join(dm_track *t, const dm_track *other, mtime_t mtjoin, dm_segment *ctx, uint32_t group, dm_track **result);
void dm_set_clone_fix(int on);
/* insert in segment track order (position, then sysex before band before the rest); takes over one reference */
/* takes the caller's reference; 0 when there was no memory (the track was released) */
int dm_segment_insert_track(dm_segment *s, dm_track *t, uint32_t position, uint32_t group, uint32_t config, uint32_t priority);
void dm_segment_release(dm_segment *s);

#endif
