/* test_perf <segment.sgt> <out.log> <ms> [flags]: play a segment through reDM's performance with the threads
 * scheduled in virtual time the way tools/dmgt (DMGT_VTIME=1) schedules Microsoft's, and log every event handed to
 * the port as "<rt> <group> <bytes>" (same format as dmgt perf). */
#include "../src/music/dmperf.h"
#include "../src/music/dmdls.h"
#include "../src/music/dmsty.h"
#include "../src/music/dmi.h"
#include "../src/music/dmcomp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int64_t g_now = 100000000;
static FILE *g_out;
/* TP_NOTIFY=<file>: request notifications (TP_NTYPES letters: s segment, p performance, m measure/beat; default all)
 * and log every delivered one: "<rt> <mt> <type> <option> <field1> <field2> <state> <vtrack>" */
static FILE *g_nf;
static dm_segstate *g_ss1, *g_ss2;
static void drain_notifications(dm_perf *pf)
{
    dm_pmsg *m;
    while (g_nf && (m = dm_perf_get_notification(pf))) {
        const char *ty = m->nf_guid.d1 == 0xd2ac2899 ? "SEGMENT" : m->nf_guid.d1 == 0xd2ac289a ? "MEASUREANDBEAT" :
                         m->nf_guid.d1 == 0x81f75bc5 ? "PERFORMANCE" : "OTHER";
        const char *us = !m->user ? "-" : m->user == g_ss1 ? "s1" : m->user == g_ss2 ? "s2" : "s?";
        fprintf(g_nf, "%lld %d %s %u %u %u %s %u\n", (long long)m->rt, m->mt, ty, m->nf_option, m->nf_field1, m->nf_field2, us,
                m->vpch);
        dm_perf_free_pmsg(pf, m);
    }
}
static int g_sig[2];

static rtime_t h_clock(void *c) { return g_now; }
static uint32_t h_msec(void *c) { return (uint32_t)(g_now / 10000); }
static void h_signal(void *c, int t) { g_sig[t] = 1; }
static int p_latency(void *c, rtime_t *t) { *t = g_now; return 1; }
static int g_events;
static void p_count(void *c, const dm_event *ev, int n) { g_events += n; }
static void p_play(void *c, const dm_event *ev, int n)
{
    for (int i = 0; i < n; i++) {
        fprintf(g_out, "%lld %u", (long long)ev[i].rt, ev[i].group);
        for (uint32_t k = 0; k < ev[i].len; k++) fprintf(g_out, " %02x", ev[i].data[k]);
        fprintf(g_out, "\n");
    }
}

/* collections, as dmgt has them: the GM set (TP_GM, default the Wine prefix's gm.dls) and DLS files next to the
 * segment; downloads go to a sink that accepts everything (the download path decides patches the bands send) */
static char g_dir[1024];
static struct { char name[256]; dm_collection *c; } g_colls[64];
static dm_collection *load_coll(const char *path, int gm)
{
    /* (getcoll gives the caller a reference; the cache keeps the first) */
    for (int k = 0; k < 64; k++) if (g_colls[k].c && !strcmp(g_colls[k].name, path)) { dls_addref(g_colls[k].c); return g_colls[k].c; }
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    void *b = malloc(n);
    dm_collection *c = fread(b, 1, n, f) == (size_t)n ? dls_load(b, n, gm) : NULL;
    fclose(f); free(b);
    for (int k = 0; k < 64; k++) if (!g_colls[k].c) { snprintf(g_colls[k].name, 256, "%s", path); g_colls[k].c = c; dls_addref(c); break; }
    return c;
}
static dm_collection *getcoll(void *ctx, const dm_guid *g, const char *file)
{
    char path[1400];
    if (!file) {
        const char *gm = getenv("TP_GM");
        if (!gm) { snprintf(path, sizeof(path), "%s/.wine/drive_c/windows/system32/drivers/gm.dls", getenv("HOME") ? getenv("HOME") : "/root"); gm = path; }
        return load_coll(gm, 1);
    }
    snprintf(path, sizeof(path), "%s/%s", g_dir, file);
    for (char *p = path + strlen(g_dir) + 1; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32;
    return load_coll(path, 0);
}
static int s_dl(void *c, const void *b, uint32_t n, void **h) { *h = (void *)1; return 0; }
static void s_ul(void *c, void *h) {}
static dls_port *g_dls;
static void *p_download(void *c, dm_collection *coll, uint32_t patch, int sp, uint32_t np, const uint32_t *r, int nr, int *hr)
{
    return dls_port_download(g_dls, coll, patch, sp, np, r, nr, hr);
}
static void p_unload(void *c, void *h) { dls_port_unload(g_dls, h); }

/* waves: logged as dmgt's DMGT_WAVE does ("W ..." lines, objects numbered in order of appearance; downloads before
 * the segment plays are numbered but not logged, as dmgt's log is not open yet then) */
static void *g_wobj[1024]; static int g_nwobj, g_wlog;
static int wid(void *o) { for (int i = 0; i < g_nwobj; i++) if (g_wobj[i] == o) return i; if (g_nwobj < 1024) g_wobj[g_nwobj] = o; return g_nwobj++; }
static int g_hn;
static void *w_download(void *c, dm_wave *w, rtime_t hint, int *hr)
{
    void *d = (void *)(intptr_t)(0x10000 + ++g_hn);
    int a = wid(w), b = wid(d);
    if (g_wlog) fprintf(g_out, "W download w%d -> d%d hint %lld -> %08x\n", a, b, (long long)hint, 0);
    *hr = 0;
    return d;
}
static void w_unload(void *c, void *d) { int a = wid(d); if (g_wlog) fprintf(g_out, "W unload d%d\n", a); }
static void *w_alloc(void *c, void *d, uint32_t ch, uint32_t grp, rtime_t rt, uint32_t ls, uint32_t le, int *hr)
{
    void *v = (void *)(intptr_t)(0x10000 + ++g_hn);
    int a = wid(d), b = wid(v);
    fprintf(g_out, "W alloc d%d ch %u grp %u rt %lld loop %u %u -> v%d %08x\n", a, ch, grp, (long long)rt, ls, le, b, 0);
    *hr = 0;
    return v;
}
static int w_play(void *c, void *v, rtime_t rt, int32_t pitch, int32_t vol)
{
    fprintf(g_out, "W play v%d rt %lld pitch %d vol %d -> %08x\n", wid(v), (long long)rt, pitch, vol, 0);
    return 0;
}
static int w_stop(void *c, void *v, rtime_t rt) { fprintf(g_out, "W stop v%d rt %lld -> %08x\n", wid(v), (long long)rt, 0); return 0; }
static void w_free(void *c, void *v) {}
static dm_wave *getwave(void *ctx, const dm_guid *g, const char *file, const char *name)
{
    static struct { char name[1200]; dm_wave *w; } cache[64];
    static int n;
    if (!file) return NULL;
    char path[1200];
    snprintf(path, sizeof(path), "%s/%s", g_dir, file);
    for (int i = 0; i < n; i++) if (!strcmp(cache[i].name, path)) { dm_wave_addref(cache[i].w); return cache[i].w; }
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    void *b = malloc(sz);
    if (fread(b, 1, sz, f) != (size_t)sz) { fclose(f); free(b); return NULL; }
    fclose(f);
    dm_wave *w = dm_wave_load(b, sz);
    free(b);
    if (w && n < 64) { snprintf(cache[n].name, sizeof(cache[n].name), "%s", path); cache[n++].w = w; dm_wave_addref(w); }
    return w;
}

/* style references: the file next to the segment ('DMST' form), loaded once */
static dms_style *getstyle(void *ctx, const dm_guid *g, const char *file, const char *name)
{
    static struct { char name[1200]; dms_style *s; } cache[16];
    static int n;
    if (!file) return NULL;
    char path[1200];
    snprintf(path, sizeof(path), "%s/%s", g_dir, file);
    for (int i = 0; i < n; i++) if (!strcmp(cache[i].name, path)) { dms_style_addref(cache[i].s); return cache[i].s; }
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc(sz);
    if (fread(b, 1, sz, f) != (size_t)sz || sz < 12 || memcmp(b + 8, "DMST", 4)) { fclose(f); free(b); return NULL; }
    fclose(f);
    int32_t hr;
    dms_style *s = dms_style_load(b + 12, (size_t)sz - 12, getcoll, NULL, &hr);
    free(b);
    if (s && n < 16) { snprintf(cache[n].name, sizeof(cache[n].name), "%s", path); cache[n++].s = s; dms_style_addref(s); }
    return s;
}

static long g_fixtime;
static long fixed_time(void) { return g_fixtime; }
static FILE *g_randlog;
static void randhook(int app, int v, void *caller)
{
    (void)caller;
    fprintf(g_randlog, "R %s %lld %d\n", app ? "app" : "tr", (long long)g_now, v);
}

/* TP_RELOAD: each track of the segment loaded again from its own chunk in the file (as IPersistStream::Load on the
 * track while the segment plays) */
static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static int reload_tracks(dm_segment *seg, const uint8_t *b, size_t n, const dm_loadcb *cb)
{
    int done = 0, seen[64] = { 0 };
    for (size_t i = 12; i + 12 <= n; i++) {
        if (memcmp(b + i, "RIFF", 4) || memcmp(b + i + 8, "DMTK", 4)) continue;
        uint32_t len = rd32(b + i + 4);
        size_t end = len > n - i - 8 ? n : i + 8 + len;     /* (a size past the file's end: the sum may not fit) */
        const uint8_t *cls = NULL;
        for (size_t p = i + 12; p + 8 <= end; ) {
            uint32_t sz = rd32(b + p + 4);
            if (sz > end - p - 8) break;
            if (!memcmp(b + p, "trkh", 4) && sz >= 16) cls = b + p + 8;
            else if (memcmp(b + p, "trkx", 4) && memcmp(b + p, "guid", 4) && memcmp(b + p, "vers", 4) &&
                     !(!memcmp(b + p, "LIST", 4) && sz >= 4 && !memcmp(b + p + 8, "UNFO", 4)) && cls) {
                for (int t = 0; t < seg->ntracks && t < 64; t++) {
                    if (seen[t] || memcmp(&seg->tracks[t].t->clsid, cls, 16)) continue;
                    seen[t] = 1;      /* (the first track of that class not reloaded yet) */
                    if (dm_track_load_chunk(seg->tracks[t].t, b + p, 8 + sz, cb) >= 0) done++;
                    break;
                }
                break;
            }
            p += 8 + sz + (sz & 1);
        }
        i = end - 1;
    }
    return done;
}

/* a performance on one port for the checks below, its first transport pass made */
static dm_perf *self_perf(uint32_t fixes, const dm_toolops *to)
{
    dm_hostops ho = { h_clock, h_msec, h_signal };
    dm_perf *pf = dm_perf_new(&ho, NULL);
    dm_portops po = { p_latency, p_count, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL };
    dm_perf_set_fixes(pf, fixes);
    if (to) dm_perf_set_toolops(pf, to, NULL);
    dm_perf_transport(pf);
    dm_perf_assign_block(pf, 0, dm_perf_add_port(pf, &po, NULL), 1);
    return pf;
}
static void self_run(dm_perf *pf, int ms)
{
    for (int i = 0; i < ms; i += 10) { g_now += 100000; dm_perf_transport(pf); dm_perf_realtime(pf); }
}

/* beats notified up to the last music time there is: the step past it wrapped, and the notifications had no end */
static int g_beats;
static int beat_stamp(void *ctx, void *graph, int owner, void *obj, dm_pmsg *p)
{
    (void)ctx; (void)graph; (void)owner; (void)obj;
    if (p->type == PT_NOTIFICATION && ++g_beats > 1000) { printf("FAIL test_perf: beat notifications without end\n"); exit(1); }
    return DMUS_S_LAST_TOOL;
}
static int self_beats(void)
{
    static const dm_guid ts = { 0xd2ac2888, 0xb39b, 0x11d1, { 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd } };
    static const uint8_t sig[] = { 't', 'i', 'm', 's', 12, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 4, 4, 4, 0 };
    dm_toolops to = { 0 };
    to.stamp = beat_stamp;
    dm_perf *pf = self_perf(0x7f, &to);
    dm_perf_set_graph(pf, (void *)2);
    dm_segment *s = dm_segment_new();
    s->length = 0x7fffffff; s->playstart = 0x7ffffc00;
    dm_track *t = dm_track_create(&ts);
    dm_track_load_chunk(t, sig, sizeof(sig), NULL);
    dm_segment_insert_track(s, t, 0, 1, 0x38, 0);
    dm_perf_add_notification_type(pf, &GUID_NOTIFICATION_MEASUREANDBEAT_);
    dm_segstate *ss = NULL;
    dm_perf_play(pf, s, 0, 0, NULL, &ss);
    self_run(pf, 1500);
    int ok = g_beats == 1;              /* (0x7ffffe00: the only one of the 768 ticks' beats after the start) */
    if (!ok) printf("FAIL test_perf: %d beats at the end of time\n", g_beats);
    dm_segstate_release(ss); dm_segment_release(s); dm_perf_free(pf);
    return !ok;
}

/* a CloseDown while a script track's Init has let the lock go: the play fails, and nothing plays after the next Init */
static dm_perf *g_selfpf;
static void close_init(void *ctx, dm_segstate *ss, dm_track *t, uint32_t vid)
{
    (void)ctx; (void)ss; (void)t; (void)vid;
    dm_perf_end_states(g_selfpf);
    dm_perf_drop_all_messages(g_selfpf);
}
static int self_closed(void)
{
    static const dm_guid sc = { 0x4108fa85, 0x3586, 0x11d3, { 0x8b, 0xd7, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xb6 } };
    static const dm_guid sq = { 0xd2ac2886, 0xb39b, 0x11d1, { 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd } };
    uint8_t seq[8 + 8 + 4 + 20] = { 's', 'e', 'q', 't', 32, 0, 0, 0, 'e', 'v', 't', 'l', 24, 0, 0, 0, 20 };
    seq[20 + 4] = 100; seq[20 + 14] = 0x90; seq[20 + 15] = 60; seq[20 + 16] = 100;    /* (a note at 0) */
    dm_toolops to = { 0 };
    to.script_init = close_init;
    dm_perf *pf = g_selfpf = self_perf(0x7f, &to);
    dm_segment *s = dm_segment_new();
    s->length = 768;
    dm_track *t = dm_track_create(&sq);
    dm_track_load_chunk(t, seq, sizeof(seq), NULL);
    dm_segment_insert_track(s, t, 0, 1, 0x38, 0);
    dm_segment_insert_track(s, dm_track_create(&sc), 0, 1, 0x38, 0);
    dm_segstate *ss = NULL;
    int a = dm_perf_play(pf, s, 0, 0, NULL, &ss);
    int b = dm_perf_play(pf, s, 0, 0, NULL, &ss);       /* (closed already) */
    dm_perf_reopen(pf);
    dm_perf_assign_block(pf, 0, 0, 1);
    g_events = 0;
    self_run(pf, 2000);
    int ok = a == DMUS_E_NO_MASTER_CLOCK && b == a && !ss && !g_events && s->refs == 1;
    if (!ok) printf("FAIL test_perf: closed while playing: %08x %08x, %d events, %d refs\n", a, b, g_events, s->refs);
    dm_segment_release(s); dm_perf_free(pf);
    return !ok;
}

/* the next play marker (DMUS_SEGF_MARKER) against a walk of every repeat: the passes left out may not change it */
static dm_track *marker_track(int n, int span)
{
    static const dm_guid mk = { 0x55a8fd00, 0x4288, 0x11d3, { 0x9b, 0xd1, 0x8a, 0x0d, 0x61, 0xc8, 0x88, 0x35 } };
    uint8_t b[12 + 8 + 4 + 4 * 3] = "LIST....MARKplay....\4";
    uint32_t v[3], sz = 4 + 4 * n, all = 12 + sz;
    for (int i = 0; i < n; i++) v[i] = (uint32_t)(rand() % span);
    for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) if (v[j] < v[i]) { uint32_t x = v[i]; v[i] = v[j]; v[j] = x; }
    memcpy(b + 4, &all, 4); memcpy(b + 16, &sz, 4); memcpy(b + 24, v, 4 * n);
    dm_track *t = dm_track_create(&mk);
    dm_track_load_chunk(t, b, 24 + 4 * n, NULL);
    return t;
}
static dm_segment *marker_segment(void)
{
    dm_segment *s = dm_segment_new();
    s->length = 1500 + rand() % 3000;
    if (rand() % 3) {
        s->loopstart = rand() % 700; s->loopend = s->loopstart + 24 + rand() % 700;
        s->repeats = 1 + rand() % 60;
    }
    if (rand() % 4 == 0) s->playstart = rand() % 600;
    dm_segment_insert_track(s, marker_track(rand() % 4, s->length), 0, 1, 0x38, 0);
    return s;
}
static mtime_t marker_walk(dm_perf *pf, mtime_t mt)
{
    mtime_t next = 0, d = 0, t = mt;
    if (dm_perf_getparam(pf, PRM_PLAYMARKER, 0, 0xffffffff, 0, mt, &next, &d) < 0) return mt;
    while (next) {
        t += next;
        if (dm_perf_getparam(pf, PRM_PLAYMARKER, 0, 0xffffffff, 0, t, &next, &d) < 0) break;
        if (d == 0) return t;
    }
    return mt;
}
static int self_markers(void)
{
    int bad = 0, moved = 0;
    srand(1);
    for (int i = 0; i < 400 && !bad; i++) {
        dm_perf *pf = self_perf(i & 1 ? 0x7f : 0, NULL);
        dm_segment *s[3];
        for (int k = 0; k < 3; k++) s[k] = marker_segment();
        dm_segstate *ss[3] = { NULL };
        dm_perf_play(pf, s[0], 0, 0, NULL, &ss[0]);
        if (i % 3 == 1) dm_perf_play(pf, s[1], SEGF_QUEUE, 0, NULL, &ss[1]);
        if (i % 4 >= 2) dm_perf_play(pf, s[2], SEGF_SECONDARY | SEGF_CONTROL, i % 4 == 2 ? 0 : 2000 + rand() % 9000, NULL, &ss[2]);
        for (int k = 0; k < 6; k++) {
            self_run(pf, 200 + rand() % 900);
            const rtime_t rt = g_now + rand() % 20000000;
            mtime_t mt;
            rtime_t want;
            dm_perf_r2m(pf, rt, &mt);
            const mtime_t w = marker_walk(pf, mt);
            dm_perf_m2r(pf, w, &want);
            moved += w != mt;
            if (dm_perf_resolved_time(pf, rt, SEGF_MARKER | SEGF_REFTIME) != want) bad = i + 1;
        }
        for (int k = 0; k < 3; k++) { dm_segstate_release(ss[k]); dm_segment_release(s[k]); }
        dm_perf_free(pf);
    }
    if (bad || moved < 100) { printf("FAIL test_perf: play markers (case %d, %d found)\n", bad, moved); return 1; }
    return 0;
}

static int g_st_hits, g_pf_hits;
static void *st_graph(void *ctx, dm_segstate *ss) { return (void *)1; }
static void st_graph_rel(void *ctx, void *g) {}
static int st_stamp(void *ctx, void *graph, int owner, void *obj, dm_pmsg *p)
{
    (void)ctx; (void)graph; (void)obj; (void)p;
    if (owner == DM_GRAPH_STATE) { g_st_hits++; return DMUS_S_LAST_TOOL; }
    if (owner == DM_GRAPH_PERF) { g_pf_hits++; return DM_OK; }
    return DM_OK;
}
/* MIDIToMusic with the keys that sent the walk over the octaves round for ever (the test hangs if they still do) */
static int theory_test(void)
{
    dm_chord_key k = { .nsub = 1, .scale = 0xab5ab5, .sub[0] = { 0x891, 0xab5ab5, 0xffffff, 0xffffffff, 12, 0, { 0 } } };
    for (int key = 240; key < 256; key++)
        for (int pm = 3; pm < 16; pm++)
            for (int m = 0; m < 128; m++) {
                uint16_t mv;
                k.key = (uint8_t)key;
                dmt_midi_to_music((uint8_t)m, &k, (uint8_t)pm, 1, &mv);
            }
    k.key = 12;                         /* (an ordinary one still goes there and back) */
    uint16_t mv = 0;
    uint8_t m = 0;
    return dmt_midi_to_music(64, &k, 14, 1, &mv) == 0 && dmt_music_to_midi(mv, &k, 14, 1, &m) == 0 && m == 64;
}

/* a pattern track's 'DMPT' chunk: a style header, and a pattern of one part with a note a beat */
static size_t pattern_chunk(uint8_t *b)
{
    size_t n = 0;
#define U4(v) do { uint32_t v_ = (v); memcpy(b + n, &v_, 4); n += 4; } while (0)
#define ID(s) do { memcpy(b + n, s, 4); n += 4; } while (0)
#define ENDS(at) do { uint32_t v_ = (uint32_t)(n - (at) - 4); memcpy(b + (at), &v_, 4); } while (0)
    ID("RIFF"); size_t form = n; U4(0); ID("DMPT");
    ID("styh"); U4(12); U4(0x00040404); double tempo = 120; memcpy(b + n, &tempo, 8); n += 8;
    ID("LIST"); size_t pttn = n; U4(0); ID("pttn");
    ID("ptnh"); U4(16); U4(0x00040404); U4(0x6401); U4(0x64010001); U4(0);
    ID("LIST"); size_t part = n; U4(0); ID("part");
    ID("prth"); U4(0xa0); size_t h = n; memset(b + n, 0, 0xa0); n += 0xa0;
    b[h] = b[h + 1] = b[h + 2] = 4; memset(b + h + 4, 0xff, 128);
    b[h + 0x84] = 1; b[h + 0x94] = 1; b[h + 0x96] = 10; b[h + 0x97] = 127;
    ID("note"); U4(4 + 4 * 0x18); U4(0x18);
    for (int i = 0; i < 4; i++) { U4(4 * i); U4(0xffffffff); U4(600); U4((60 + i) << 16); U4(100); U4(0); }
    ENDS(part);
    ID("LIST"); size_t pref = n; U4(0); ID("pref");
    ID("prfc"); U4(0x1c); U4(1); U4(0); U4(0); U4(0); U4(0x01000000); U4(100); U4(0);
    ENDS(pref); ENDS(pttn); ENDS(form);
    return n;
}
static int g_notes, g_mbeats;
static void play_ms(dm_perf *pf, int ms)
{
    for (int i = 0; i < ms; i++) {
        g_now += 10000;
        dm_perf_transport(pf); dm_perf_realtime(pf);
        for (dm_pmsg *m; (m = dm_perf_get_notification(pf)); dm_perf_free_pmsg(pf, m))
            g_mbeats += m->nf_guid.d1 == 0xd2ac289a;
    }
}
static void note_play(void *ctx, const dm_event *ev, int n)
{
    for (int i = 0; i < n; i++) g_notes += ev[i].len >= 3 && (ev[i].data[0] & 0xf0) == 0x90 && ev[i].data[2];
}
/* a pattern track while it plays: SetPatternByName lets go of the patterns it replaced, and a Load keeps what the
 * application set (dmstyle 77414f43 loads into the same track info) */
static int pattern_test(void)
{
    static const dm_guid clsid = { 0xd2ac2897, 0xb39b, 0x11d1, { 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd } };
    uint8_t b[1024];
    size_t n = pattern_chunk(b);
    dm_track *t = dm_track_create(&clsid);
    if (!t || dm_track_load_chunk(t, b, n, NULL) < 0) return 0;
    dms_pattern *src = dms_pattern_copy(((dms_styletrack *)t->data)->motif);
    dms_part *part = src->prefs->part;
    dm_segment *s = dm_segment_new();
    s->length = 100 * 3072;
    dm_track_addref(t);
    dm_segment_insert_track(s, t, 0, 1, 0x38, 0);
    dm_hostops ho = { h_clock, h_msec, h_signal };
    dm_portops po = { p_latency, note_play };
    dm_perf *pf = dm_perf_new(&ho, NULL);
    dm_perf_set_fixes(pf, 0x7f);
    dm_perf_assign_block(pf, 0, dm_perf_add_port(pf, &po, NULL), 1);
    dm_perf_add_notification_type(pf, &GUID_NOTIFICATION_MEASUREANDBEAT_);
    dm_perf_play(pf, s, 0, 0, NULL, NULL);
    g_notes = g_mbeats = 0;
    play_ms(pf, 3000);
    int ok = g_notes > 3 && g_mbeats > 3, refs = part->refs;
    mtime_t len;
    for (int i = 0; i < 100; i++) { dms_patterntrack_set_pattern(t, NULL, src, &len); if (i % 10 == 0) play_ms(pf, 50); }
    play_ms(pf, 1000);                  /* (the state takes the last one) */
    ok = ok && len == 3072 && part->refs == refs;
    dms_styletrack *T = t->data;
    T->seed = 7; T->tsset = 1; T->tsenabled = 1;
    dms_patterntrack_set_variation(t, NULL, 1, 0);
    if (dm_track_load_chunk(t, b, n, NULL) < 0) ok = 0;
    T = t->data;
    ok = ok && T->notify && T->seed == 7 && T->tsset && T->tsenabled && T->au_flags == 1 && !T->au_byguid && !T->au_all;
    g_notes = g_mbeats = 0;
    play_ms(pf, 3000);
    ok = ok && g_notes > 3 && g_mbeats > 3;
    dm_perf_end_states(pf);
    dm_segment_release(s);
    dm_track_release(t);
    ok = ok && src->refs == 1 && part->refs == 1;
    dms_pattern_release(src);
    dm_perf_free(pf);
    return ok;
}

/* ChangeChordMap keeps the chords' order and times (its list is built from the tail) */
static int chordmap_test(void)
{
    dmc_chordmap *m = dmc_chordmap_new();
    dmc_sub sub = { .chordpat = 0x91, .scalepat = 0xab5ab5, .invpat = 0xffffff, .levels = 0xffffffff };
    dmc_subnode sn = { &sub, NULL };
    dmc_palchord pc[24];
    memset(pc, 0, sizeof(pc));
    for (int i = 0; i < 24; i++) {
        pc[i].c.hasname = 1; pc[i].c.name[0] = (uint16_t)('A' + i); pc[i].c.subs = &sn;
        m->palette[i] = &pc[i];
    }
    m->scale = 0xab5ab5;
    static const dm_guid chordid = { 0xd2ac288b, 0xb39b, 0x11d1, { 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd } };
    static const dm_guid styleid = { 0xd2ac288d, 0xb39b, 0x11d1, { 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd } };
    dm_segment *s = dm_segment_new();
    dm_track *ct = dm_track_create(&chordid), *st = dm_track_create(&styleid);
    dms_style *y = calloc(1, sizeof(*y));
    y->refs = 1; y->ts[0] = y->ts[1] = y->ts[2] = 4;
    dm_track_setparam(st, PRM_STYLE, 0, y);
    dms_style_release(y);
    enum { N = 1000 };
    dms_chord **pp = &((dms_chordtrack *)ct->data)->chords;
    for (int i = 0; i < N; i++) {
        dms_chord *c = calloc(1, sizeof(*c));
        c->t = i * 768; c->measure = (uint16_t)(i / 4); c->beat = (uint8_t)(i % 4);
        c->sub = calloc(1, sizeof(*c->sub)); c->nsub = 1; c->sub[0].chord = 0x91; c->sub[0].chordroot = (uint8_t)(i % 12);
        *pp = c; pp = &c->next;
    }
    dm_segment_insert_track(s, ct, 0, 1, 0x38, 0);
    dm_segment_insert_track(s, st, 0, 1, 0x38, 0);
    int ok = dmc_change_chordmap(s, 0, m) >= 0, i = 0;
    for (const dms_chord *c = ((dms_chordtrack *)ct->data)->chords; c; c = c->next, i++)
        ok = ok && c->t == i * 768 && c->measure == i / 4 && c->beat == i % 4 && c->name[0] == 'A' + i % 12;
    memset(m->palette, 0, sizeof(m->palette));
    dmc_chordmap_release(m);
    dm_segment_release(s);
    return ok && i == N;
}

static int self_test(void)
{
    int c3 = theory_test(), c4 = pattern_test(), c5 = chordmap_test();
    if (!c3 || !c4 || !c5) {
        printf("FAIL test_perf styles: MIDIToMusic %d, pattern track %d, chord map %d\n", c3, c4, c5);
        return 1;
    }
    dm_hostops ho = { h_clock, h_msec, h_signal };
    dm_perf *pf = dm_perf_new(&ho, NULL);
    dm_portops po = { p_latency, p_play, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL };
    int port = dm_perf_add_port(pf, &po, NULL);
    dm_perf_assign_block(pf, 0, port, 1);
    dm_toolops to = { 0 };
    to.stamp = st_stamp; to.state_graph = st_graph; to.graph_release = st_graph_rel;
    dm_perf_set_toolops(pf, &to, NULL);
    dm_perf_set_graph(pf, (void *)2);

    dm_segment *s6 = dm_segment_new(), *s7 = dm_segment_new();
    s6->dxver = 0; s7->dxver = 2;
    s6->length = s7->length = 768;
    dm_segstate *ss6 = NULL, *ss7 = NULL;
    dm_perf_play(pf, s6, 0, 0, NULL, &ss6);
    dm_perf_play(pf, s7, 0, 0, NULL, &ss7);
    dm_pmsg *m = dm_perf_alloc_pmsg(pf, sizeof(*m));
    g_st_hits = g_pf_hits = 0;
    dm_segstate_stamp(ss6, m);
    int c1 = (g_st_hits == 1 && g_pf_hits == 0);
    g_st_hits = g_pf_hits = 0;
    dm_segstate_stamp(ss7, m);
    int c2 = (g_st_hits == 1 && g_pf_hits == 1);
    dm_perf_free_pmsg(pf, m);
    dm_segstate_release(ss6);
    dm_segstate_release(ss7);
    dm_segment_release(s6);
    dm_segment_release(s7);
    dm_perf_free(pf);
    if (!c1 || !c2) { printf("FAIL test_perf DX6 LAST_TOOL: c1=%d c2=%d\n", c1, c2); return 1; }
    if (self_beats() || self_closed() || self_markers()) return 1;
    printf("test_perf --self: all passed\n");
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--self")) return self_test();
    if (getenv("TP_APPSEED")) { g_fixtime = strtol(getenv("TP_APPSEED"), NULL, 0); dm_set_time_source(fixed_time); }
    if (getenv("TP_RANDLOG")) { g_randlog = fopen(getenv("TP_RANDLOG"), "w"); dm_rand_hook = randhook; }
    if (argc < 4) { fprintf(stderr, "usage: test_perf seg.sgt out.log ms [flags]\n"); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    void *buf = malloc(sz);
    if (fread(buf, 1, sz, f) != (size_t)sz) return 1;
    fclose(f);
    snprintf(g_dir, sizeof(g_dir), "%s", argv[1]);
    { char *sl = strrchr(g_dir, '/'); if (sl) *sl = 0; else strcpy(g_dir, "."); }
    dm_getcoll_fn gc = getenv("TP_NOCOLL") ? NULL : getcoll;
    dls_sink sk = { s_dl, s_ul };
    g_dls = dls_port_new(&sk, NULL);
    g_out = fopen(argv[2], "w");
    dm_segment *seg = NULL;
    if (dm_is_midi(buf, sz)) seg = dm_segment_from_midi(buf, sz, gc, NULL);
    else if (sz > 12 && !memcmp((char *)buf + 8, "WAVE", 4)) { dm_wave *w = dm_wave_load(buf, sz); if (w) { wid(w); seg = dm_segment_from_wave(w); dm_wave_release(w); } }
    else { dm_loadcb cb = { gc, getwave, getstyle, NULL }; seg = dm_segment_load_cb(buf, sz, &cb); }
    if (!seg) { fprintf(stderr, "load failed\n"); return 1; }
    if (getenv("TP_REPEATS")) seg->repeats = strtoul(getenv("TP_REPEATS"), NULL, 0);     /* (as SetRepeats) */
    int ms = atoi(argv[3]);
    uint32_t flags = argc > 4 ? strtoul(argv[4], NULL, 0) : 0;
    const char *order = getenv("TP_ORDER");      /* realtime thread first on a shared tick (TP_ORDER=tr: transport first) */
    int rtfirst = !(order && !strcmp(order, "tr"));

    dm_hostops ho = { h_clock, h_msec, h_signal };
    dm_perf *pf = dm_perf_new(&ho, NULL);
    /* Init starts the threads: each runs one pass at the start time */
    int64_t dl[2];
    dl[0] = g_now + (int64_t)dm_perf_transport(pf) * 10000;
    dl[1] = g_now + (int64_t)dm_perf_realtime(pf) * 10000;
    dm_portops po = { p_latency, p_play, NULL, p_download, p_unload, NULL, w_download, w_unload, w_alloc, w_play, w_stop, w_free };
    dm_perf_set_app_precision(pf, getenv("TP_PREC") ? atoi(getenv("TP_PREC")) : 1);     /* dmgt main thread: 64-bit x87 */
    if (getenv("TP_FIX")) dm_perf_set_fixes(pf, strtoul(getenv("TP_FIX"), NULL, 0));
    if (getenv("TP_SEED")) dm_perf_set_seed(pf, strtoul(getenv("TP_SEED"), NULL, 0));
    int port = dm_perf_add_port(pf, &po, NULL);
    dm_perf_assign_block(pf, 0, port, 1);
    g_sig[0] = g_sig[1] = 0;
    if (getenv("TP_SMF")) dm_segment_setparam(seg, PRM_SMF, 0xffffffff, 0, 0, NULL);    /* as dmgt with DMGT_SMF */
    if (getenv("TP_CLONE") && *getenv("TP_CLONE")) {       /* as dmgt with DMGT_CLONE */
        long a = 0, b = 0; int hr;
        sscanf(getenv("TP_CLONE"), "%ld:%ld", &a, &b);
        if (getenv("TP_CLONEFIX")) dm_set_clone_fix(1);
        dm_segment *c = dm_segment_clone(seg, a, b, &hr);
        fprintf(stderr, "clone(%ld, %ld): %08x\n", a, b, hr);
        if (c) { dm_segment_release(seg); seg = c; }
    }
    dm_segment_download(pf, seg);       /* as dmgt: Segment::Download before playing */
    if (getenv("TP_NOTIFY")) {
        static const dm_guid gs = { 0xd2ac2899, 0xb39b, 0x11d1, { 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd } };
        static const dm_guid gm = { 0xd2ac289a, 0xb39b, 0x11d1, { 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd } };
        static const dm_guid gp = { 0x81f75bc5, 0x4e5d, 0x11d2, { 0xbc, 0xc7, 0x00, 0xa0, 0xc9, 0x22, 0xe6, 0xeb } };
        const char *ty = getenv("TP_NTYPES") ? getenv("TP_NTYPES") : "spm";
        g_nf = fopen(getenv("TP_NOTIFY"), "w");
        if (strchr(ty, 's')) dm_perf_add_notification_type(pf, &gs);
        if (strchr(ty, 'p')) dm_perf_add_notification_type(pf, &gp);
        if (strchr(ty, 'm')) dm_perf_add_notification_type(pf, &gm);
    }
    dm_segstate *ss;
    g_wlog = 1;
    int hr = dm_perf_play(pf, seg, flags, getenv("TP_STARTMT") ? atoi(getenv("TP_STARTMT")) : 0, NULL, &ss);
    g_ss1 = ss;
    if (hr < 0) { fprintf(stderr, "play %08x\n", hr); return 1; }
    /* TP_STOP=<ms>: stop the segment (as dmgt DMGT_STOP); TP_NEXT=<ms>:<segment>: play a second segment */
    int stop_ms = getenv("TP_STOP") && *getenv("TP_STOP") ? atoi(getenv("TP_STOP")) : -1, next_ms = -1;
    dm_segment *seg2 = NULL;
    if (getenv("TP_NEXT") && *getenv("TP_NEXT")) {
        char *p;
        next_ms = strtol(getenv("TP_NEXT"), &p, 0);
        char *colon = strrchr(p + 1, ':');
        if (colon && colon > p + 3) {       /* <ms>:<style file>:<motif> (as dmgt) */
            *colon = 0;
            const char *base = strrchr(p + 1, '/');
            dms_style *st = getstyle(NULL, NULL, base ? base + 1 : p + 1, NULL);
            if (!st) { fprintf(stderr, "no style %s\n", p + 1); return 1; }
            for (int k = 0; k < st->nmotifs && !seg2; k++) {
                char nm[64]; int j;
                for (j = 0; j < 63 && st->motifs[k]->name[j]; j++) nm[j] = (char)st->motifs[k]->name[j];
                nm[j] = 0;
                if (!strcasecmp(nm, colon + 1)) seg2 = dms_motif_segment(st, st->motifs[k]);
            }
            if (!seg2) { fprintf(stderr, "no motif %s\n", colon + 1); return 1; }
        } else {
            FILE *g = fopen(p + 1, "rb");
            if (!g) { perror(p + 1); return 1; }
            fseek(g, 0, SEEK_END); long n2 = ftell(g); fseek(g, 0, SEEK_SET);
            void *b2 = malloc(n2);
            if (fread(b2, 1, n2, g) != (size_t)n2) return 1;
            fclose(g);
            dm_loadcb cb2 = { gc, getwave, getstyle, NULL };
            seg2 = dm_segment_load_cb(b2, n2, &cb2);
        }
        if (seg2) dm_segment_download(pf, seg2);
    }
    for (int t = 0; t <= ms + 1500; t++) {
        for (int phase = 0; phase < 2; phase++) {
            if (phase == 0 && t) g_now += 10000;
            if (phase == 1) {
                drain_notifications(pf);
                if (getenv("TP_RELOAD") && t == atoi(getenv("TP_RELOAD"))) {
                    dm_loadcb cbr = { gc, getwave, getstyle, NULL };
                    fprintf(stderr, "reloaded %d tracks\n", reload_tracks(seg, buf, sz, &cbr));
                }
                if (t == stop_ms) {      /* as MC2: Stop(segment, state), StopEx(segment), StopEx(state) */
                    dm_perf_stop(pf, seg, ss, 0, 0); dm_perf_stop(pf, seg, NULL, 0, 0); dm_perf_stop(pf, NULL, ss, 0, 0);
                }
                if (t == next_ms && seg2) {
                    dm_segstate *s2;
                    uint32_t f2 = getenv("TP_FLAGS2") && *getenv("TP_FLAGS2") ? strtoul(getenv("TP_FLAGS2"), NULL, 0) : flags;
                    dm_perf_play(pf, seg2, f2, 0, NULL, &s2); g_ss2 = s2;
                }
            }
            for (int pass = 0; pass < 8; pass++) {
                int ran = 0;
                for (int j = 0; j < 2; j++) {
                    int th = rtfirst ? 1 - j : j;
                    if (g_sig[th] || (phase == 0 && dl[th] <= g_now)) {
                        g_sig[th] = 0;
                        uint32_t w = th ? dm_perf_realtime(pf) : dm_perf_transport(pf);
                        dl[th] = g_now + (int64_t)w * 10000;
                        ran = 1;
                    }
                }
                if (!ran) break;
            }
        }
    }
    mtime_t mt;
    rtime_t rt;
    dm_segstate_start_time(ss, &mt);
    dm_perf_m2r(pf, mt, &rt);
    fprintf(g_out, "# start mt %d rt %lld\n", mt, (long long)rt);
    if (g_nf) fclose(g_nf);
    if (getenv("TP_TMAP")) dm_perf_debug_tmap(pf);
    if (getenv("TP_M2R")) { rtime_t r2; dm_perf_m2r(pf, atoi(getenv("TP_M2R")), &r2); fprintf(stderr, "m2r(%s) = %lld\n", getenv("TP_M2R"), (long long)r2); }
    fclose(g_out);
    return 0;
}
