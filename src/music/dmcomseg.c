/* reDM, included by dmcom.c: segments, track parameters (Get/SetParam) and waves. */
/* ------------------------------------------------------------------ segments */
static IDirectMusicSegment8Vtbl seg_vtbl;
static rm_segment *sgm(IDirectMusicSegment8 *i) { return impl_from(i, rm_segment, IDirectMusicSegment8_iface); }
static rm_segment *unsafe_segment(IUnknown *u)
{
    IDirectMusicSegment8 *s = rm_ours(u, &IID_IDirectMusicSegment, &seg_vtbl);   /* (not 8: that raises its version) */
    return s ? sgm(s) : NULL;
}

#define S_ZOMBIE_SEG ((HRESULT)0x08781216)     /* DMUS_S_GARBAGE_COLLECTED: every method but these, InitPlay and
                                                 * IPersistStream's Save and GetSizeMax */
static HRESULT WINAPI seg_qi(IDirectMusicSegment8 *i, REFIID riid, void **out)
{
    rm_segment *s = sgm(i);
    if (IsEqualIID(riid, &IID_IDirectMusicSegment2) || IsEqualIID(riid, &IID_IDirectMusicSegment8)) {
        int v = IsEqualIID(riid, &IID_IDirectMusicSegment8) ? 8 : 2;
        dm_engine_lock();
        s->ver = v;
        if (s->seg) s->seg->dxver = (uint32_t)v;
        dm_engine_unlock();
        *out = &s->IDirectMusicSegment8_iface;
    }
    else if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDirectMusicSegment)) *out = &s->IDirectMusicSegment8_iface;
    else if (IsEqualIID(riid, &IID_IDirectMusicObject)) *out = &s->IDirectMusicObject_iface;
    else if (IsEqualIID(riid, &IID_IPersistStream) || IsEqualIID(riid, &IID_IPersist)) *out = &s->IPersistStream_iface;
    else if (IsEqualIID(riid, &RM_IID_ObjectP)) *out = &s->IDirectMusicObjectP_iface;
    else if (IsEqualIID(riid, &IID_IDispatch)) {
        if (!rm_auto_once(&s->autod, (IUnknown *)&s->IDirectMusicSegment8_iface, RM_AUTO_SEGMENT)) { *out = NULL; return E_OUTOFMEMORY; }
        *out = s->autod;
    }
    else { return rm_noiface(__func__, riid, out); }
    InterlockedIncrement(&s->ref);
    return S_OK;
}
static ULONG WINAPI seg_addref(IDirectMusicSegment8 *i) { return InterlockedIncrement(&sgm(i)->ref); }
static ULONG WINAPI seg_release(IDirectMusicSegment8 *i)
{
    rm_segment *s = sgm(i);
    LONG r = InterlockedDecrement(&s->ref);
    LOG_CALL("music: Segment::Release(%p) -> %ld", (void *)i, (long)r);
    if (!r) {
        /* under the lock: the engine thread reads the wrapper (and its graph) and counts the segment under it */
        dm_engine_lock();
        if (s->seg && s->seg->wrapper == s) s->seg->wrapper = NULL;
        dm_segment_release(s->seg);
        dm_engine_unlock();
        if (s->graph) IDirectMusicGraph_Release(s->graph);
        if (s->apcfg) IUnknown_Release(s->apcfg);
        rm_auto_free(s->autod);
        free(s);
    }
    return r;
}
/* reAL: the engine segment read with the engine lock held: a Load on another thread replaces (and may free) it */
#define SEG_GET(i, field, out) do { dm_engine_lock(); dm_segment *g_ = sgm(i)->seg; (out) = g_ ? g_->field : 0; dm_engine_unlock(); } while (0)
#define SEG_SET(i, field, v) do { dm_engine_lock(); dm_segment *g_ = sgm(i)->seg; if (g_) g_->field = (v); dm_engine_unlock(); } while (0)
static HRESULT WINAPI seg_getlength(IDirectMusicSegment8 *i, MUSIC_TIME *t) { if (sgm(i)->zombie) return S_ZOMBIE_SEG; if (!t) return E_POINTER; SEG_GET(i, length, *t); return S_OK; }
/* 77311636: not at or before the start point, nor before the loop's end */
static HRESULT WINAPI seg_setlength(IDirectMusicSegment8 *i, MUSIC_TIME t)
{
    if (sgm(i)->zombie) return S_ZOMBIE_SEG;
    if (t <= 0) return E_INVALIDARG;
    HRESULT hr = S_OK;
    dm_engine_lock();
    dm_segment *g = sgm(i)->seg;
    if (g) { if (t <= g->playstart || t < g->loopend) hr = DMUS_E_OUT_OF_RANGE; else g->length = t; }
    dm_engine_unlock();
    return hr;
}
static HRESULT WINAPI seg_getrepeats(IDirectMusicSegment8 *i, DWORD *r) { if (sgm(i)->zombie) return S_ZOMBIE_SEG; if (!r) return E_POINTER; SEG_GET(i, repeats, *r); return S_OK; }
static HRESULT WINAPI seg_setrepeats(IDirectMusicSegment8 *i, DWORD r) { if (sgm(i)->zombie) return S_ZOMBIE_SEG; SEG_SET(i, repeats, r); return S_OK; }
static HRESULT WINAPI seg_getres(IDirectMusicSegment8 *i, DWORD *r) { if (sgm(i)->zombie) return S_ZOMBIE_SEG; if (!r) return E_POINTER; SEG_GET(i, resolution, *r); return S_OK; }
static HRESULT WINAPI seg_setres(IDirectMusicSegment8 *i, DWORD r) { if (sgm(i)->zombie) return S_ZOMBIE_SEG; SEG_SET(i, resolution, r); return S_OK; }
static HRESULT WINAPI seg_gettrack(IDirectMusicSegment8 *i, REFGUID g, DWORD gb, DWORD n, IDirectMusicTrack **t);
static HRESULT WINAPI seg_gettrackgroup(IDirectMusicSegment8 *i, IDirectMusicTrack *t, DWORD *g);
static HRESULT WINAPI seg_inserttrack(IDirectMusicSegment8 *i, IDirectMusicTrack *t, DWORD g);
static HRESULT WINAPI seg_removetrack(IDirectMusicSegment8 *i, IDirectMusicTrack *t);
static HRESULT WINAPI seg_initplay(IDirectMusicSegment8 *i, IDirectMusicSegmentState **s, IDirectMusicPerformance *p, DWORD f);
/* 77311edc GetGraph, 77311f48 SetGraph: a segment state starts with a clone of the graph (tops_state_graph) */
static HRESULT WINAPI seg_getgraph(IDirectMusicSegment8 *i, IDirectMusicGraph **g)
{
    if (sgm(i)->zombie) return S_ZOMBIE_SEG;
    if (IsBadWritePtr(g, sizeof(*g))) return E_POINTER;
    rm_segment *s = sgm(i);
    dm_engine_lock();
    IDirectMusicGraph *x = s->graph;
    if (x) { *g = x; IDirectMusicGraph_AddRef(x); }
    dm_engine_unlock();
    return x ? S_OK : DMUS_E_NOT_FOUND;
}
static HRESULT WINAPI seg_setgraph(IDirectMusicSegment8 *i, IDirectMusicGraph *g)
{
    if (sgm(i)->zombie) return S_ZOMBIE_SEG;
    if (g && (IsBadReadPtr(g, 4) || IsBadReadPtr(*(void **)g, 4) || IsBadCodePtr(**(FARPROC **)g))) return E_POINTER;
    rm_segment *s = sgm(i);
    if (g) IDirectMusicGraph_AddRef(g);
    dm_engine_lock();
    IDirectMusicGraph *o = s->graph;
    s->graph = g;
    dm_engine_unlock();
    if (o) IDirectMusicGraph_Release(o);
    return S_OK;
}
/* the segment's notification types are read by the performance thread: changed under the engine lock */
static HRESULT seg_notif(IDirectMusicSegment8 *i, REFGUID g, int add)
{
    rm_segment *s = sgm(i);
    if (!g || IsBadReadPtr(g, sizeof(GUID))) return E_POINTER;
    if (!s->seg) return S_OK;
    dm_engine_lock();
    int hr = add ? dm_segment_add_notification(s->seg, (const dm_guid *)g, 0) : dm_segment_remove_notification(s->seg, (const dm_guid *)g, 0);
    dm_engine_unlock();
    return hr;
}
static HRESULT WINAPI seg_addnotif(IDirectMusicSegment8 *i, REFGUID g) { if (sgm(i)->zombie) return S_ZOMBIE_SEG; return seg_notif(i, g, 1); }
static HRESULT WINAPI seg_remnotif(IDirectMusicSegment8 *i, REFGUID g) { if (sgm(i)->zombie) return S_ZOMBIE_SEG; return seg_notif(i, g, 0); }
/* ------------------------------------------------------------------ Get/SetParam */
#define DMG(n, a, b, c, d0, d1, d2, d3, d4, d5, d6, d7) static const GUID n = { a, b, c, { d0, d1, d2, d3, d4, d5, d6, d7 } }
DMG(G_TempoParam, 0xd2ac28a5, 0xb39b, 0x11d1, 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd);
DMG(G_TimeSignature, 0xd2ac28a4, 0xb39b, 0x11d1, 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd);
DMG(G_EnableTempo, 0x45fc707e, 0x1db4, 0x11d2, 0xbc, 0xac, 0x00, 0xa0, 0xc9, 0x22, 0xe6, 0xeb);
DMG(G_DisableTempo, 0x45fc707d, 0x1db4, 0x11d2, 0xbc, 0xac, 0x00, 0xa0, 0xc9, 0x22, 0xe6, 0xeb);
DMG(G_EnableTimeSig, 0x45fc707c, 0x1db4, 0x11d2, 0xbc, 0xac, 0x00, 0xa0, 0xc9, 0x22, 0xe6, 0xeb);
DMG(G_DisableTimeSig, 0x45fc707b, 0x1db4, 0x11d2, 0xbc, 0xac, 0x00, 0xa0, 0xc9, 0x22, 0xe6, 0xeb);
DMG(G_Download, 0xd2ac28a7, 0xb39b, 0x11d1, 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd);
DMG(G_Unload, 0xd2ac28a8, 0xb39b, 0x11d1, 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd);
DMG(G_DownloadToAudioPath, 0x9f2c0341, 0xc5c4, 0x11d3, 0x9b, 0xd1, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00);
DMG(G_UnloadFromAudioPath, 0x9f2c0342, 0xc5c4, 0x11d3, 0x9b, 0xd1, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00);
DMG(G_EnableAutoDownload, 0xd2ac28a9, 0xb39b, 0x11d1, 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd);
DMG(G_DisableAutoDownload, 0xd2ac28aa, 0xb39b, 0x11d1, 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd);
DMG(G_ClearAllBands, 0xd2ac28ab, 0xb39b, 0x11d1, 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd);
DMG(G_IDirectMusicBand, 0xd2ac28ac, 0xb39b, 0x11d1, 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd);
DMG(G_BandParam, 0x02bb1938, 0xcb8b, 0x11d2, 0x8b, 0xb9, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xb6);
DMG(G_StandardMIDIFile, 0x06621075, 0xe92e, 0x11d1, 0xa8, 0xc5, 0x00, 0xc0, 0x4f, 0xa3, 0x72, 0x6e);
DMG(G_ConnectToDLSCollection, 0x1db1ae6b, 0xe92e, 0x11d1, 0xa8, 0xc5, 0x00, 0xc0, 0x4f, 0xa3, 0x72, 0x6e);
DMG(G_MuteParam, 0xd2ac28af, 0xb39b, 0x11d1, 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd);
DMG(G_ChordParam, 0xd2ac289e, 0xb39b, 0x11d1, 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd);
DMG(G_RhythmParam, 0xd2ac289f, 0xb39b, 0x11d1, 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd);
DMG(G_CommandParam, 0xd2ac289d, 0xb39b, 0x11d1, 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd);
DMG(G_CommandParam2, 0x28f97ef7, 0x9538, 0x11d2, 0x97, 0xa9, 0x00, 0xc0, 0x4f, 0xa3, 0x6e, 0x58);
DMG(G_CommandParamNext, 0x472afe7a, 0x281b, 0x11d3, 0x81, 0x7d, 0x00, 0xc0, 0x4f, 0xa3, 0x6e, 0x58);
DMG(G_IDirectMusicStyle, 0xd2ac28a1, 0xb39b, 0x11d1, 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd);
DMG(G_SeedVariations, 0x65b76fa5, 0xff37, 0x11d2, 0x81, 0x4e, 0x00, 0xc0, 0x4f, 0xa3, 0x6e, 0x58);
DMG(G_StyleTimeSig, 0x76612507, 0x4f37, 0x4b35, 0x80, 0x92, 0x50, 0x48, 0x4e, 0xd4, 0xba, 0x92);
DMG(G_ValidStartTime, 0x7f6b1760, 0x1fdb, 0x11d3, 0x82, 0x26, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00);
DMG(G_PlayMarker, 0xd8761a41, 0x801a, 0x11d3, 0x9b, 0xd1, 0xda, 0xf7, 0xe1, 0xc3, 0xd8, 0x34);
DMG(G_IDirectMusicChordMap_, 0xd2ac28ad, 0xb39b, 0x11d1, 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd);
DMG(G_PerfMasterGrooveLevel, 0xd2ac28b2, 0xb39b, 0x11d1, 0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd);
DMG(G_Variations, 0x11f72cce, 0x26e6, 0x4ecd, 0xaf, 0x2e, 0xd6, 0x68, 0xe6, 0x67, 0x07, 0xd8);
DMG(G_PatternStyle, 0x689821f4, 0xb3bc, 0x44dd, 0x80, 0xd4, 0x0c, 0xf3, 0x2f, 0xe4, 0xd2, 0x1b);    /* dmstyle's private */
DMG(G_ScriptTrackNotify, 0x1cc7e0bf, 0x981c, 0x4b9f, 0xbe, 0x17, 0xd5, 0x72, 0xfc, 0x5f, 0xa9, 0x33);     /* dmscript's */
DMG(G_PatternPart, 0x09f25101, 0x505d, 0x4c7c, 0xbe, 0x15, 0x66, 0x2b, 0x33, 0xe7, 0x8a, 0x7c);     /* dmstyle's private */
DMG(G_PrivateTempo, 0xe8dbd832, 0xbcf0, 0x4c8c, 0xa0, 0x75, 0xa3, 0xf1, 0x5e, 0x67, 0xfd, 0x63);
static const struct { const GUID *g; int prm; } s_params[] = {
    { &G_TempoParam, PRM_TEMPO }, { &G_TimeSignature, PRM_TIMESIG }, { &G_EnableTempo, PRM_ENABLETEMPO },
    { &G_DisableTempo, PRM_DISABLETEMPO }, { &G_EnableTimeSig, PRM_ENABLETIMESIG }, { &G_DisableTimeSig, PRM_DISABLETIMESIG },
    { &G_Download, PRM_DOWNLOAD }, { &G_Unload, PRM_UNLOAD }, { &G_DownloadToAudioPath, PRM_DOWNLOAD_AP },
    { &G_UnloadFromAudioPath, PRM_UNLOAD_AP }, { &G_EnableAutoDownload, PRM_ENABLE_AUTODL },
    { &G_DisableAutoDownload, PRM_DISABLE_AUTODL }, { &G_ClearAllBands, PRM_CLEARBANDS }, { &G_IDirectMusicBand, PRM_IBAND },
    { &G_BandParam, PRM_BANDPARAM }, { &G_StandardMIDIFile, PRM_SMF }, { &G_ConnectToDLSCollection, PRM_CONNECTDLS },
    { &G_MuteParam, PRM_MUTE }, { &G_PrivateTempo, PRM_PRIVTEMPO }, { &G_ChordParam, PRM_CHORD }, { &G_RhythmParam, PRM_RHYTHM },
    { &G_CommandParam, PRM_COMMAND }, { &G_CommandParam2, PRM_COMMAND2 }, { &G_CommandParamNext, PRM_COMMANDNEXT },
    { &G_IDirectMusicStyle, PRM_STYLE }, { &G_SeedVariations, PRM_SEEDVAR }, { &G_StyleTimeSig, PRM_STYLETS }, { &G_ValidStartTime, PRM_VALIDSTART }, { &G_PlayMarker, PRM_PLAYMARKER }, { &G_IDirectMusicChordMap_, PRM_CHORDMAP },
    { &G_Variations, PRM_VARIATIONS }, { &G_PatternStyle, PRM_PATSTYLE }, { &G_PatternPart, PRM_PATPART }, { &G_ScriptTrackNotify, PRM_SCRIPTNOTIFY }, { &GUID_NULL, PRM_ANY },
};
static int prm_of(REFGUID g)
{
    for (size_t k = 0; k < sizeof(s_params) / sizeof(s_params[0]); k++) if (IsEqualGUID(g, s_params[k].g)) return s_params[k].prm;
    return PRM_OTHER;
}
static int prm_takes_target(int prm)
{
    return prm == PRM_DOWNLOAD || prm == PRM_UNLOAD || prm == PRM_DOWNLOAD_AP || prm == PRM_UNLOAD_AP;
}
static rm_collection *col_of(IUnknown *u);
static struct dms_style *style_hold_of(void *p);       /* dmcomsty.c: with a reference */
void dms_style_release(struct dms_style *s);            /* (dmsty.h) */
static dm_band *band_hold_of(void *p);
static struct dmc_chordmap *chordmap_engine_of(void *p);     /* dmcomcmp.c */
static void prm_out(int prm, int hr, void *p);
static rm_perf *perf_from_unknown(IUnknown *u);
static rm_path *unsafe_path(IUnknown *u);

/* the engine data a SetParam passes: a performance / audiopath for the download parameters, a collection for
 * ConnectToDLSCollection, a style, chord map or band (used under the engine lock); the collection, style and band
 * with a reference: prm_drop once the engine took its own (a Load on another thread may replace them) */
static HRESULT prm_data(int prm, void *p, dm_dltarget *dt, void **data)
{
    *data = p;
    if (prm_takes_target(prm)) {
        if (!p) return E_POINTER;
        rm_perf *pf = perf_from_unknown(p);
        if (!pf || !pf->host) return E_NOINTERFACE;
        rm_path *a = unsafe_path(p);
        dt->pf = dm_host_perf(pf->host); dt->ap = a ? a->ap : NULL;
        *data = dt;
    } else if (prm == PRM_CONNECTDLS) {
        if (!p) return E_POINTER;
        rm_collection *c = col_of(p);
        if (!c || !(*data = col_hold(c))) return E_NOINTERFACE;
    } else if (prm == PRM_STYLE) {
        if (!p) return E_POINTER;
        if (!(*data = style_hold_of(p))) return E_NOINTERFACE;
    } else if (prm == PRM_CHORDMAP) {
        if (!p) return E_POINTER;
        if (!(*data = chordmap_engine_of(p))) return E_NOINTERFACE;
    } else if (prm == PRM_IBAND) {
        if (!p) return E_POINTER;
        if (!(*data = band_hold_of(p))) return E_NOINTERFACE;
    } else if (prm == PRM_BANDPARAM) {
        if (!p || IsBadReadPtr(p, 8)) return E_POINTER;
        const DMUS_BAND_PARAM *bp = p;
        if (!(dt->bp.band = band_hold_of(bp->pBand))) return E_NOINTERFACE;
        dt->bp.physical = bp->mtTimePhysical;
        *data = &dt->bp;
    }
    return S_OK;
}
static void prm_drop(int prm, dm_dltarget *dt, void *data)
{
    if (prm == PRM_CONNECTDLS) dls_release(data);
    else if (prm == PRM_STYLE) dms_style_release(data);
    else if (prm == PRM_IBAND) dm_band_release(data);
    else if (prm == PRM_BANDPARAM) dm_band_release(dt->bp.band);
}

static HRESULT WINAPI seg_getparam(IDirectMusicSegment8 *i, REFGUID g, DWORD gb, DWORD n, MUSIC_TIME t, MUSIC_TIME *nx, void *p)
{
    if (sgm(i)->zombie) return S_ZOMBIE_SEG;
    char b[64];
    if (!g || IsBadReadPtr(g, sizeof(GUID))) return E_POINTER;
    if (!sgm(i)->seg) return DMUS_E_TRACK_NOT_FOUND;
    int prm = prm_of(g);
    if ((prm == PRM_TEMPO || prm == PRM_TIMESIG) && !p) return E_POINTER;
    mtime_t next = nx ? *nx : 0;      /* untouched when no track answers */
    dm_engine_lock();
    int hr = dm_segment_getparam(sgm(i)->seg, prm, gb, n, t, nx ? &next : NULL, p);
    dm_engine_unlock();
    prm_out(prm, hr, p);
    if (nx) *nx = next;
    LOG_CALL("music: Segment::GetParam(%s, %lx, %lx, %ld) -> %08x", guidstr(g, b), (unsigned long)gb, (unsigned long)n, (long)t, hr);
    return hr;
}
static HRESULT WINAPI seg_setparam(IDirectMusicSegment8 *i, REFGUID g, DWORD gb, DWORD n, MUSIC_TIME t, void *p)
{
    if (sgm(i)->zombie) return S_ZOMBIE_SEG;
    char b[64];
    if (!g || IsBadReadPtr(g, sizeof(GUID))) return E_POINTER;
    if (!sgm(i)->seg) return DMUS_E_TRACK_NOT_FOUND;
    int prm = prm_of(g);
    dm_dltarget dt; void *data;
    HRESULT hr = prm_data(prm, p, &dt, &data);
    if (FAILED(hr)) return hr;
    dm_engine_lock();
    hr = dm_segment_setparam(sgm(i)->seg, prm, gb, n, t, data);
    dm_engine_unlock();
    prm_drop(prm, &dt, data);
    if (prm == PRM_OTHER) LOG_INFO("music: Segment::SetParam(%s) -> %08x (not supported)", guidstr(g, b), (unsigned)hr);
    else LOG_CALL("music: Segment::SetParam(%s, %lx, %lx, %ld) -> %08x", guidstr(g, b), (unsigned long)gb, (unsigned long)n, (long)t, (unsigned)hr);
    return hr;
}
static HRESULT WINAPI seg_clone(IDirectMusicSegment8 *i, MUSIC_TIME a, MUSIC_TIME b, IDirectMusicSegment **o);
static HRESULT WINAPI seg_setstart(IDirectMusicSegment8 *i, MUSIC_TIME t)
{
    if (sgm(i)->zombie) return S_ZOMBIE_SEG;
    HRESULT hr = S_OK;
    dm_engine_lock();
    dm_segment *s = sgm(i)->seg;
    if (!s) hr = E_FAIL;
    else if (t < 0 || t >= s->length) hr = DMUS_E_OUT_OF_RANGE;
    else s->playstart = t;
    dm_engine_unlock();
    return hr;
}
static HRESULT WINAPI seg_getstart(IDirectMusicSegment8 *i, MUSIC_TIME *t) { if (sgm(i)->zombie) return S_ZOMBIE_SEG; if (!t) return E_POINTER; SEG_GET(i, playstart, *t); return S_OK; }
static HRESULT WINAPI seg_setloop(IDirectMusicSegment8 *i, MUSIC_TIME a, MUSIC_TIME b)
{
    if (sgm(i)->zombie) return S_ZOMBIE_SEG;
    HRESULT hr = S_OK;
    dm_engine_lock();
    dm_segment *s = sgm(i)->seg;
    if (!s) hr = E_FAIL;
    else if (a < 0 || b > s->length || a > b) hr = DMUS_E_OUT_OF_RANGE;      /* 773127da */
    else { s->loopstart = a; s->loopend = b; }
    dm_engine_unlock();
    return hr;
}
static HRESULT WINAPI seg_getloop(IDirectMusicSegment8 *i, MUSIC_TIME *a, MUSIC_TIME *b)
{
    if (sgm(i)->zombie) return S_ZOMBIE_SEG;
    if (!a || !b) return E_POINTER;
    SEG_GET(i, loopstart, *a); SEG_GET(i, loopend, *b);
    return S_OK;
}
static HRESULT WINAPI seg_setpch(IDirectMusicSegment8 *i, DWORD n, DWORD *p)
{
    if (sgm(i)->zombie) return S_ZOMBIE_SEG;
    if (!n) return S_OK;
    if (!p) return E_INVALIDARG;
    if (n > 0x3fffffff || IsBadReadPtr(p, n * sizeof(DWORD))) return E_POINTER;    /* (a count whose size wraps) */
    if (!sgm(i)->seg) return S_OK;
    dm_engine_lock();
    HRESULT hr = dm_segment_add_pchannels(sgm(i)->seg, (const uint32_t *)p, n);
    dm_engine_unlock();
    return hr;
}
static HRESULT WINAPI seg_settrackcfg(IDirectMusicSegment8 *i, REFGUID g, DWORD gb, DWORD n, DWORD on, DWORD off)
{
    if (!g || IsBadReadPtr(g, sizeof(GUID))) return E_POINTER;
    if (IsEqualGUID(g, &GUID_NULL)) return E_INVALIDARG;       /* (7731245b: both before the zombie test) */
    if (sgm(i)->zombie) return S_ZOMBIE_SEG;
    if (!sgm(i)->seg) return DMUS_E_TRACK_NOT_FOUND;
    dm_engine_lock();
    HRESULT hr = dm_segment_set_trackconfig(sgm(i)->seg, (const dm_guid *)g, gb, n, on, off);
    dm_engine_unlock();
    return hr;
}
/* 77312572 */
static HRESULT WINAPI seg_getapconfig(IDirectMusicSegment8 *i, IUnknown **c)
{
    if (sgm(i)->zombie) return S_ZOMBIE_SEG;
    if (!c) return E_POINTER;
    dm_engine_lock();               /* (a Load on another thread may replace it) */
    IUnknown *cfg = sgm(i)->apcfg;
    if (cfg) IUnknown_AddRef(cfg);
    dm_engine_unlock();
    if (!cfg) return DMUS_E_NO_AUDIOPATH_CONFIG;
    HRESULT hr = IUnknown_QueryInterface(cfg, &IID_IUnknown, (void **)c);
    IUnknown_Release(cfg);
    return hr;
}
static rm_segment *new_segment(dm_segment *g);
/* Segment.Recompose (dmcompos 77287974 with flags 0, on the application's thread and rand()) */
HRESULT rm_segment_recompose(IUnknown *u)
{
    rm_segment *s = unsafe_segment(u);
    if (!s || !s->seg) return E_INVALIDARG;
    dm_engine_lock();
    int r = dmc_recompose(s->seg, dm_app_rand_state(), 1);
    dm_engine_unlock();
    return r;
}
/* 773150d0: the composing tracks composed (into a clone of the segment when one is asked for) */
static HRESULT WINAPI seg_compose(IDirectMusicSegment8 *i, MUSIC_TIME t, IDirectMusicSegment *a, IDirectMusicSegment *b, IDirectMusicSegment **c)
{
    if (sgm(i)->zombie) return S_ZOMBIE_SEG;
    if ((a && (IsBadReadPtr(a, 4) || IsBadReadPtr(*(void **)a, 4))) || (b && (IsBadReadPtr(b, 4) || IsBadReadPtr(*(void **)b, 4))) ||
        (c && IsBadWritePtr(c, 4)))
        return E_POINTER;
    rm_segment *s = sgm(i), *fa = a ? unsafe_segment((IUnknown *)a) : NULL, *fb = b ? unsafe_segment((IUnknown *)b) : NULL;
    if ((a && !fa) || (b && !fb)) return rm_notimpl("Segment::Compose from or to a segment not made by reDM");
    if (!s->seg) return DMUS_E_NOT_INIT;
    dm_engine_lock();
    int hr = DM_OK;
    dm_segment *g = s->seg;
    if (c) { g = dm_segment_clone(s->seg, 0, s->seg->length, &hr); if (!g) hr = E_OUTOFMEMORY; }
    if (g) hr = dmc_segment_compose_ex(g, t, fa ? fa->seg : NULL, fb ? fb->seg : NULL);
    /* (a failed composition still hands out its segment, as dmime's: comptest join) */
    if (c && g) {
        rm_segment *o = new_segment(g);
        if (!o) dm_segment_release(g);  /* (under the lock, as the engine's other releases) */
        else {                          /* (77313a27: a clone has the descriptor, the configuration and the graph) */
            o->desc = s->desc;
            o->ver = s->ver;            /* (77313be0) */
            g->dxver = (uint32_t)o->ver;
            if ((o->apcfg = s->apcfg)) IUnknown_AddRef(o->apcfg);
            if ((o->graph = s->graph)) IDirectMusicGraph_AddRef(o->graph);
        }
        dm_engine_unlock();
        if (!o) return E_OUTOFMEMORY;
        HRESULT r = seg_qi(&o->IDirectMusicSegment8_iface, &IID_IDirectMusicSegment, (void **)c);
        seg_release(&o->IDirectMusicSegment8_iface);
        if (FAILED(r)) return r;
    } else dm_engine_unlock();
    LOG_CALL("music: Segment::Compose -> %08x", hr);
    return hr;
}
/* 77312338 / 773123e7: SetParam(GUID_DownloadToAudioPath / GUID_UnloadFromAudioPath) on every track; a segment
 * without such tracks succeeds */
static HRESULT WINAPI seg_download(IDirectMusicSegment8 *i, IUnknown *target)
{
    if (sgm(i)->zombie) return S_ZOMBIE_SEG;
    if (!target) return E_POINTER;
    HRESULT hr = seg_setparam(i, &G_DownloadToAudioPath, 0xffffffff, DM_SEG_ALLTRACKS, 0, target);
    if (hr == DMUS_E_TRACK_NOT_FOUND) hr = S_OK;
    LOG_CALL("music: Segment::Download -> %08x", (unsigned)hr);
    return hr;
}
static HRESULT WINAPI seg_unload(IDirectMusicSegment8 *i, IUnknown *target)
{
    if (sgm(i)->zombie) return S_ZOMBIE_SEG;
    if (!target) return E_POINTER;
    HRESULT hr = seg_setparam(i, &G_UnloadFromAudioPath, 0xffffffff, DM_SEG_ALLTRACKS, 0, target);
    return hr == DMUS_E_TRACK_NOT_FOUND ? S_OK : hr;
}
/* IDirectMusicObjectP: the loader's Zombie, 77313061 -> 77312fe5(1): the tracks, the audiopath configuration and the
 * graph let go of (what kept a cycle of objects alive), and every method answering DMUS_S_GARBAGE_COLLECTED from then */
static rm_segment *sgz(IUnknown *i) { return impl_from(i, rm_segment, IDirectMusicObjectP_iface); }
static HRESULT WINAPI sgz_qi(IUnknown *i, REFIID r, void **o) { return seg_qi(&sgz(i)->IDirectMusicSegment8_iface, r, o); }
static ULONG WINAPI sgz_addref(IUnknown *i) { return seg_addref(&sgz(i)->IDirectMusicSegment8_iface); }
static ULONG WINAPI sgz_release(IUnknown *i) { return seg_release(&sgz(i)->IDirectMusicSegment8_iface); }
static void WINAPI sgz_zombie(IUnknown *i)
{
    rm_segment *s = sgz(i);
    dm_engine_lock();                   /* (as RemoveTrack lets go of a track) */
    dm_segment *g = s->seg;
    while (g && g->ntracks) dm_track_release(g->tracks[--g->ntracks].t);
    IUnknown *cfg = s->apcfg;
    IDirectMusicGraph *gr = s->graph;
    s->apcfg = NULL; s->graph = NULL;
    s->zombie = TRUE;
    dm_engine_unlock();
    if (cfg) IUnknown_Release(cfg);
    if (gr) IDirectMusicGraph_Release(gr);
}
static const struct { void *qi, *addref, *release, *zombie; } sgz_vtbl = { sgz_qi, sgz_addref, sgz_release, sgz_zombie };

static IDirectMusicSegment8Vtbl seg_vtbl = { seg_qi, seg_addref, seg_release, seg_getlength, seg_setlength, seg_getrepeats,
    seg_setrepeats, seg_getres, seg_setres, seg_gettrack, seg_gettrackgroup, seg_inserttrack, seg_removetrack, seg_initplay,
    seg_getgraph, seg_setgraph, seg_addnotif, seg_remnotif, seg_getparam, seg_setparam, seg_clone, seg_setstart, seg_getstart,
    seg_setloop, seg_getloop, seg_setpch, seg_settrackcfg, seg_getapconfig, seg_compose, seg_download, seg_unload };

static rm_segment *sgo(IDirectMusicObject *i) { return impl_from(i, rm_segment, IDirectMusicObject_iface); }
static HRESULT WINAPI sgo_qi(IDirectMusicObject *i, REFIID r, void **o) { return seg_qi(&sgo(i)->IDirectMusicSegment8_iface, r, o); }
static ULONG WINAPI sgo_addref(IDirectMusicObject *i) { return seg_addref(&sgo(i)->IDirectMusicSegment8_iface); }
static ULONG WINAPI sgo_release(IDirectMusicObject *i) { return seg_release(&sgo(i)->IDirectMusicSegment8_iface); }
static HRESULT WINAPI sgo_getdesc(IDirectMusicObject *i, LPDMUS_OBJECTDESC d) { if (sgo(i)->zombie) return S_ZOMBIE_SEG; return rm_desc_get(&sgo(i)->desc, &CLSID_DirectMusicSegment, d); }
static HRESULT WINAPI sgo_setdesc(IDirectMusicObject *i, LPDMUS_OBJECTDESC d) { if (sgo(i)->zombie) return S_ZOMBIE_SEG; return rm_desc_set(&sgo(i)->desc, d, TRUE); }
/* 773136a4: a segment form's descriptor ('DMSG' or 'AASE' chunks), a wave's (what the wave class says of it), a MIDI
 * file's (the class only); the flags start from none */
static HRESULT wave_parse(IStream *st, DMUS_OBJECTDESC *d);
static HRESULT WINAPI sgo_parse(IDirectMusicObject *i, LPSTREAM s, LPDMUS_OBJECTDESC d)
{
    if (sgo(i)->zombie) return S_ZOMBIE_SEG;
    if (!s || !d) return E_POINTER;
    if (!d->dwSize) d->dwSize = sizeof(DMUS_OBJECTDESC);                    /* 77313700 */
    else if (d->dwSize < sizeof(DMUS_OBJECTDESC)) return E_INVALIDARG;
    BYTE *b; DWORD n;
    LARGE_INTEGER at = { .QuadPart = 0 };
    ULARGE_INTEGER pos = { .QuadPart = 0 };
    d->dwValidData = 0;
    IStream_Seek(s, at, STREAM_SEEK_CUR, &pos);
    if (!read_stream(s, &b, &n)) return E_FAIL;
    HRESULT hr = S_OK;
    if (n >= 12 && !memcmp(b, "RIFF", 4) && (!memcmp(b + 8, "DMSG", 4) || !memcmp(b + 8, "AASE", 4)))
        rm_desc_from_form(b + 12, n - 12, d);
    else if (n >= 12 && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WAVE", 4)) {
        at.QuadPart = (LONGLONG)pos.QuadPart;
        if (SUCCEEDED(hr = IStream_Seek(s, at, STREAM_SEEK_SET, NULL))) hr = wave_parse(s, d);      /* 7731389f */
    }
    else if (!dm_is_midi(b, n)) hr = E_FAIL;                                /* 7731375a */
    free(b);
    if (FAILED(hr)) return hr;
    d->dwValidData |= DMUS_OBJ_CLASS;
    d->guidClass = CLSID_DirectMusicSegment;
    return S_OK;
}
static IDirectMusicObjectVtbl sgo_vtbl = { sgo_qi, sgo_addref, sgo_release, sgo_getdesc, sgo_setdesc, sgo_parse };

static dm_collection *loader_getcoll(void *ctx, const dm_guid *g, const char *file);
static dm_wave *loader_getwave(void *ctx, const dm_guid *g, const char *file, const char *name);
static struct dms_style *loader_getstyle(void *ctx, const dm_guid *g, const char *file, const char *name);
static struct dmc_chordmap *loader_getcmap(void *ctx, const dm_guid *g, const char *file, const char *name);
static dm_segment *loader_getseg(void *ctx, const dm_guid *g, const char *file, const char *name);
static void *loader_getscript(void *ctx, const dm_guid *g, const char *file, const char *name, int32_t *hr);
/* 77312a3e: CoCreateInstance of the track's class; reDM's own classes always can be */
static int loader_hasclass(void *ctx, const dm_guid *g)
{
    IClassFactory *f = NULL;
    if (FAILED(CoGetClassObject((REFCLSID)g, CLSCTX_INPROC_SERVER, NULL, &IID_IClassFactory, (void **)&f)) || !f) return 0;
    IClassFactory_Release(f);
    return 1;
}
/* a RIFF or LIST's chunks, all the way down: whether any runs past `end` (dmusic's collection reads each by its own
 * size, so one that does fails to descend: DMUS_E_DESCEND_CHUNK_FAIL) */
static int chunks_overrun(const BYTE *p, const BYTE *e, const BYTE *end, int depth)
{
    while (p + 8 <= e) {
        uint32_t sz; memcpy(&sz, p + 4, 4);
        if (sz > (size_t)(end - p) - 8) return 1;
        if (depth < 8 && sz >= 4 && (!memcmp(p, "LIST", 4) || !memcmp(p, "RIFF", 4)) && chunks_overrun(p + 12, p + 8 + sz, end, depth + 1))
            return 1;
        p += 8 + sz + (sz & 1);
    }
    return 0;
}
/* 77314430: an RMID file, chunk by chunk. A 'data' chunk holding a MIDI file is loaded (each one that does, the
 * last winning); a 'DLS ' form, RIFF or LIST, becomes a collection (Microsoft's dmusic reads either header; the last
 * one wins), which the segment then connects to as GUID_ConnectToDLSCollection, group 0xffffffff. A collection that
 * doesn't load fails the Load with the collection's error, keeping what was loaded before it. No MIDI file in it: the
 * segment loads empty. */
static dm_segment *segment_from_rmid(const BYTE *b, DWORD n, IDirectMusicLoader8 *l)
{
    uint32_t left; memcpy(&left, b + 4, 4);
    if (left > n - 8) left = n - 8;
    left = left > 4 ? left - 4 : 0;                 /* (past 'RMID') */
    const BYTE *q = b + 12;
    dm_segment *g = NULL;
    dm_collection *c = NULL;
    int32_t err = 0;
    while (left > 8 && (size_t)(b + n - q) >= 8) {
        uint32_t sz; memcpy(&sz, q + 4, 4);
        left -= 8;
        const BYTE *d = q + 8;
        const size_t have = (size_t)(b + n - d);
        if (!memcmp(q, "data", 4) && have >= 4 && !memcmp(d, "MThd", 4)) {
            dm_segment *m = dm_segment_from_midi(d, sz < have ? sz : have, loader_getcoll, l);
            if (!m) { err = DMUS_E_UNSUPPORTED_STREAM; break; }
            if (g) { dm_engine_lock(); dm_segment_release(g); dm_engine_unlock(); }
            g = m;
        } else if ((!memcmp(q, "RIFF", 4) || !memcmp(q, "LIST", 4)) && have >= 4 && !memcmp(d, "DLS ", 4)) {
            if (sz > have || chunks_overrun(d + 4, d + sz, b + n, 0)) { err = DMUS_E_DESCEND_CHUNK_FAIL; break; }
            const size_t len = sz;
            BYTE *f = malloc(len + 8);              /* (dls_load reads a RIFF form: a LIST's header made one) */
            dm_collection *k = NULL;
            if (!f) { err = E_OUTOFMEMORY; break; }
            memcpy(f, "RIFF", 4); memcpy(f + 4, &sz, 4); memcpy(f + 8, d, len);
            if (!(k = dls_load_owned(f, len + 8, 0))) { err = DMUS_E_NOTADLSCOL; break; }
            dls_release(c);
            c = k;
        }
        if (sz >= left || sz >= have) break;        /* (the last, or one running past the file) */
        if (sz & 1) sz++;
        if (sz >= left) break;
        left -= sz;
        q = d + sz;
    }
    if (err) {                                      /* (what loaded before it stays, as in dmime) */
        dls_release(c);
        if (!g && (g = dm_segment_new())) g->nohdr = 1;
        if (g) g->loaderr = err;
        return g;
    }
    if (!g) {
        dls_release(c);
        if ((g = dm_segment_new())) g->nohdr = 1;
        return g;
    }
    if (c) {
        dm_segment_setparam(g, PRM_CONNECTDLS, 0xffffffff, 0, 0, c);
        dls_release(c);
    }
    return g;
}
static dm_segment *segment_from_data(const BYTE *b, DWORD n, IDirectMusicLoader8 *l)
{
    if (n >= 12 && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "RMID", 4)) return segment_from_rmid(b, n, l);
    if (dm_is_midi(b, n)) return dm_segment_from_midi(b, n, loader_getcoll, l);
    if (n >= 12 && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WAVE", 4)) {      /* a wave as a segment */
        dm_wave *w = dm_wave_load(b, n);
        if (!w) return NULL;
        dm_segment *g = dm_segment_from_wave(w);
        dm_wave_release(w);
        return g;
    }
    dm_loadcb cb = { loader_getcoll, loader_getwave, loader_getstyle, l, loader_getcmap, loader_getseg, loader_getscript,
                     loader_hasclass };
    /* (without the performance's lock: the loader is called; the style tracks sort a shared style again under it,
     * through dms_resort_hook) */
    return dm_segment_load_cb(b, n, &cb);
}
static rm_segment *sgp(IPersistStream *i) { return impl_from(i, rm_segment, IPersistStream_iface); }
static HRESULT WINAPI sgp_qi(IPersistStream *i, REFIID r, void **o) { return seg_qi(&sgp(i)->IDirectMusicSegment8_iface, r, o); }
static ULONG WINAPI sgp_addref(IPersistStream *i) { return seg_addref(&sgp(i)->IDirectMusicSegment8_iface); }
static ULONG WINAPI sgp_release(IPersistStream *i) { return seg_release(&sgp(i)->IDirectMusicSegment8_iface); }
static HRESULT WINAPI sgp_getclass(IPersistStream *i, CLSID *c) { if (sgp(i)->zombie) return S_ZOMBIE_SEG; if (!c) return E_POINTER; *c = CLSID_DirectMusicSegment; return S_OK; }
static HRESULT WINAPI sgp_isdirty(IPersistStream *i) { return sgp(i)->zombie ? S_ZOMBIE_SEG : S_FALSE; }   /* 773129ea */
/* a segment form's ('DMSG') first RIFF form of the type, as a stream of its own; NULL with *res S_OK for none */
static IStream *segment_form(const BYTE *b, DWORD n, const char *type, HRESULT *res)
{
    *res = S_OK;
    if (n < 12 || memcmp(b, "RIFF", 4) || memcmp(b + 8, "DMSG", 4)) return NULL;
    DWORD fsz = riff_u32(b + 4), end = fsz > n - 8 ? n : 8 + fsz;
    for (DWORD off = 12; off + 12 <= end; ) {
        DWORD sz = riff_u32(b + off + 4);
        if (sz > end - off - 8) break;          /* (a chunk past the form's end: the last; no wrapping round) */
        if (!memcmp(b + off, "RIFF", 4) && !memcmp(b + off + 8, type, 4)) {
            HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, 8 + sz);
            IStream *st = NULL;
            if (!hg) { *res = E_OUTOFMEMORY; return NULL; }
            memcpy(GlobalLock(hg), b + off, 8 + sz);
            GlobalUnlock(hg);
            if (FAILED(*res = CreateStreamOnHGlobal(hg, TRUE, &st))) { GlobalFree(hg); return NULL; }
            return st;
        }
        off += 8 + sz + (sz & 1);
    }
    return NULL;
}
/* 77314148 / 77312ab9: a segment file's tool graph (a 'DMTG' form in the 'DMSG' form): a new graph loads it (its
 * tools are created by class, so they must be registered) and becomes the segment's; if it fails, so does the
 * segment's Load */
static IDirectMusicGraph *segment_graph_from_data(const BYTE *b, DWORD n, HRESULT *res)
{
    IStream *st = segment_form(b, n, "DMTG", res);
    IDirectMusicGraph *g = NULL;
    if (!st) return NULL;
    if (SUCCEEDED(*res = rm_graph_create(&IID_IDirectMusicGraph, (void **)&g)) && FAILED(*res = rm_graph_load(g, st)))
        LOG_INFO("music: a segment's tool graph: Load %08lx", *res);
    IStream_Release(st);
    return g;
}
/* 77312b28: a segment form's audiopath configuration ('DMAP'), made and loaded; NULL with *res S_OK for none */
static IUnknown *segment_apcfg_from_data(const BYTE *b, DWORD n, HRESULT *res)
{
    IStream *st = segment_form(b, n, "DMAP", res);
    IPersistStream *ps = NULL;
    if (!st) return NULL;
    if (SUCCEEDED(*res = rm_apcfg_create(&IID_IPersistStream, (void **)&ps)) && FAILED(*res = IPersistStream_Load(ps, st))) {
        IPersistStream_Release(ps);
        ps = NULL;
    }
    IStream_Release(st);
    return (IUnknown *)ps;
}
/* 77313c61: a segment form's embedded containers ('DMCN' forms), loaded through the loader from the segment's own
 * stream so that the objects in them can be found while the tracks load; let go of when the segment is loaded */
static int segment_containers(IStream *st, ULONGLONG at, const BYTE *b, DWORD n, IDirectMusicLoader8 *l,
                              IDirectMusicObject ***out)
{
    *out = NULL;
    if (!l || n < 12 || memcmp(b, "RIFF", 4) || memcmp(b + 8, "DMSG", 4)) return 0;
    DWORD fsz = riff_u32(b + 4), end = fsz > n - 8 ? n : 8 + fsz;
    int k = 0;
    for (DWORD off = 12; off + 12 <= end; ) {
        DWORD sz = riff_u32(b + off + 4);
        if (!memcmp(b + off, "RIFF", 4) && !memcmp(b + off + 8, "DMCN", 4)) {
            LARGE_INTEGER p; p.QuadPart = (LONGLONG)(at + off);
            DMUS_OBJECTDESC d;
            memset(&d, 0, sizeof(d));
            d.dwSize = sizeof(d);
            d.dwValidData = DMUS_OBJ_CLASS | DMUS_OBJ_STREAM;
            d.guidClass = CLSID_DirectMusicContainer;
            d.pStream = st;
            IDirectMusicObject *o = NULL;
            if (SUCCEEDED(IStream_Seek(st, p, STREAM_SEEK_SET, NULL)) &&
                SUCCEEDED(IDirectMusicLoader8_GetObject(l, &d, &IID_IDirectMusicObject, (void **)&o)) && o) {
                IDirectMusicObject **a = realloc(*out, (k + 1) * sizeof(*a));
                if (a) { *out = a; a[k++] = o; }
                else { IDirectMusicLoader8_ReleaseObject(l, o); IDirectMusicObject_Release(o); }    /* (as the others are, after) */
            }
        }
        if (sz > end - off - 8) break;          /* (past the form's end: the last; no wrapping round) */
        off += 8 + sz + (sz & 1);
    }
    return k;
}
/* 77314212. The segment is emptied first (77312fe5: its tracks, graph, notification types and PChannels), so a Load
 * that fails leaves it so; its header (length, repeats, start, loop, resolution) is written only from a 'segh', so
 * without one, or after a failure, it stays what it was. A RIFF form of no kind it knows loads as nothing, S_OK. */
static void header_keep(dm_segment *to, const dm_segment *from)
{
    to->repeats = from->repeats; to->length = from->length; to->playstart = from->playstart;
    to->loopstart = from->loopstart; to->loopend = from->loopend; to->resolution = from->resolution;
    to->rtlength = from->rtlength; to->ioflags = from->ioflags; to->rtloopstart = from->rtloopstart;
    to->rtloopend = from->rtloopend; to->rtplaystart = from->rtplaystart;
}
static HRESULT WINAPI sgp_load(IPersistStream *i, IStream *st)
{
    if (sgp(i)->zombie) return S_ZOMBIE_SEG;
    rm_segment *s = sgp(i);
    BYTE *b = NULL; DWORD n = 0;
    LARGE_INTEGER z = { { 0, 0 } };
    ULARGE_INTEGER at;
    if (!st) return E_POINTER;
    if (FAILED(IStream_Seek(st, z, STREAM_SEEK_CUR, &at)) || !read_stream(st, &b, &n)) { b = NULL; n = 0; }
    HRESULT hr = S_OK, ghr = S_OK;
    dm_segment *g = NULL;
    IDirectMusicGraph *gr = NULL;
    IUnknown *cfg = NULL;
    HRESULT chr = S_OK;
    const int riff = n >= 12 && !memcmp(b, "RIFF", 4);
    const int midi = n >= 4 && dm_is_midi(b, n);
    if (n < 4) hr = DMUS_E_CANNOTREAD;                                      /* 77314ae5 */
    else if (riff && memcmp(b + 8, "DMSG", 4) && memcmp(b + 8, "WAVE", 4) && !dm_is_midi(b, n)) hr = S_OK;
    else {
        IDirectMusicLoader8 *l = rm_stream_loader(st);
        IDirectMusicObject **cont;
        int ncont = segment_containers(st, at.QuadPart, b, n, l, &cont);
        g = segment_from_data(b, n, l);
        gr = g ? segment_graph_from_data(b, n, &ghr) : NULL;
        cfg = g ? segment_apcfg_from_data(b, n, &chr) : NULL;
        for (int k = 0; k < ncont; k++) {
            IDirectMusicLoader8_ReleaseObject(l, cont[k]);
            IDirectMusicObject_Release(cont[k]);
        }
        free(cont);
        if (!g) hr = DMUS_E_UNSUPPORTED_STREAM;
        else if (g->loaderr) hr = g->loaderr;
        else if (FAILED(ghr)) hr = ghr;
        else if (FAILED(chr)) hr = chr;                 /* (77312b28: its configuration's failure is the Load's) */
        if (FAILED(hr)) {
            if (gr) IDirectMusicGraph_Release(gr);
            gr = NULL;
            if (cfg) IUnknown_Release(cfg);
            cfg = NULL;
            const int rmid = n >= 12 && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "RMID", 4);
            if (g && !rmid) {               /* (what it had read of the header by then stays; an RMID keeps it all,
                                             * its MIDI data loaded before the collection that failed) */
                dm_segment *e = dm_segment_new();
                if (e) { header_keep(e, g); e->nohdr = g->nohdr; }
                dm_engine_lock(); dm_segment_release(g); dm_engine_unlock();
                g = e;
            }
        }
    }
    const int loaded = SUCCEEDED(hr);
    const int partial = g && g->partial;
    /* (a WAV file's guid, name and version stay out of the segment's descriptor, through the loader or not: dmime's
     * Load takes a segment form's only; its ParseDescriptor gives the WAV's, segtest load) */
    if (g && loaded && riff && !memcmp(b + 8, "DMSG", 4)) rm_desc_from_form(b + 12, n - 12, &s->desc);
    free(b);
    if (!g) {                               /* (nothing loaded: the segment emptied) */
        if (!(g = dm_segment_new())) return E_OUTOFMEMORY;
        g->nohdr = 1;
    }
    dm_engine_lock();                       /* (the old segment may be playing: its count and wrapper under the lock) */
    if (s->seg) {
        if (g->nohdr) header_keep(g, s->seg);
        else if (midi && loaded) {      /* (a MIDI file gives the length only: segtest load) */
            const mtime_t len = g->length;
            header_keep(g, s->seg);
            g->length = len;
        }
        if (s->seg->wrapper == s) s->seg->wrapper = NULL;
        dm_segment_release(s->seg);
    }
    g->nohdr = 0;
    s->seg = g;
    g->wrapper = s;
    IDirectMusicGraph *og = s->graph;
    s->graph = gr;
    IUnknown *oc = s->apcfg;
    s->apcfg = cfg;
    if (cfg && s->ver < 8) s->ver = 8;      /* (77312b85: a segment with one is a DirectX 8 one) */
    g->dxver = (uint32_t)s->ver;
    dm_engine_unlock();
    if (og) IDirectMusicGraph_Release(og);
    if (oc) IUnknown_Release(oc);
    if (loaded) s->desc.dwValidData |= DMUS_OBJ_LOADED;
    return FAILED(hr) ? hr : partial ? DMUS_S_PARTIALLOAD : S_OK;
}
static HRESULT WINAPI sgp_save(IPersistStream *i, IStream *s, BOOL c) { return rm_notimpl(__func__); }
static HRESULT WINAPI sgp_getsize(IPersistStream *i, ULARGE_INTEGER *s) { return rm_notimpl(__func__); }
static IPersistStreamVtbl sgp_vtbl = { sgp_qi, sgp_addref, sgp_release, sgp_getclass, sgp_isdirty, sgp_load, sgp_save, sgp_getsize };

static rm_segment *new_segment(dm_segment *g)
{
    rm_segment *s = calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->IDirectMusicSegment8_iface.lpVtbl = &seg_vtbl;
    s->IDirectMusicObject_iface.lpVtbl = &sgo_vtbl;
    s->IPersistStream_iface.lpVtbl = &sgp_vtbl;
    s->IDirectMusicObjectP_iface.lpVtbl = (IUnknownVtbl *)&sgz_vtbl;
    s->ref = 1;
    s->seg = g;
    if (g) g->wrapper = s;
    s->desc.dwSize = sizeof(s->desc);
    s->desc.dwValidData = g ? DMUS_OBJ_LOADED : 0;
    s->desc.guidClass = CLSID_DirectMusicSegment;
    return s;
}


/* ------------------------------------------------------------------ waves (dswave CDirectSoundWave): IDirectMusicObject
 * and IPersistStream; segments and wave tracks take the dm_wave inside */
static rm_wave *wvo(IDirectMusicObject *i) { return impl_from(i, rm_wave, IDirectMusicObject_iface); }
static rm_wave *wvp(IPersistStream *i) { return impl_from(i, rm_wave, IPersistStream_iface); }
static IDirectMusicObjectVtbl wvo_vtbl;
#define WAVE_DESC (DMUS_OBJ_OBJECT | DMUS_OBJ_NAME | DMUS_OBJ_VERSION)      /* what a wave has of a descriptor */
static HRESULT WINAPI wvo_qi(IDirectMusicObject *i, REFIID riid, void **out)
{
    rm_wave *w = wvo(i);
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDirectMusicObject)) *out = &w->IDirectMusicObject_iface;
    else if (IsEqualIID(riid, &IID_IPersistStream) || IsEqualIID(riid, &IID_IPersist)) *out = &w->IPersistStream_iface;
    else return rm_noiface("Wave::QueryInterface", riid, out);
    InterlockedIncrement(&w->ref);
    return S_OK;
}
static ULONG WINAPI wvo_addref(IDirectMusicObject *i) { return InterlockedIncrement(&wvo(i)->ref); }
static ULONG WINAPI wvo_release(IDirectMusicObject *i)
{
    rm_wave *w = wvo(i);
    LONG r = InterlockedDecrement(&w->ref);
    if (!r) { dm_wave_release(w->w); free(w); }
    return r;
}
/* 6c782466 / 6c782523 */
static HRESULT WINAPI wvo_getdesc(IDirectMusicObject *i, LPDMUS_OBJECTDESC d)
{
    const DMUS_OBJECTDESC *w = &wvo(i)->desc;
    if (!d || IsBadReadPtr(d, sizeof(DWORD)) || d->dwSize < sizeof(*d) || IsBadWritePtr(d, d->dwSize)) return E_INVALIDARG;
    memset(d, 0, sizeof(*d));
    d->dwSize = sizeof(*d);
    d->dwValidData = DMUS_OBJ_CLASS | (w->dwValidData & (DMUS_OBJ_LOADED | WAVE_DESC));
    d->guidClass = RM_CLSID_DirectSoundWave;
    if (w->dwValidData & DMUS_OBJ_OBJECT) d->guidObject = w->guidObject;
    if (w->dwValidData & DMUS_OBJ_NAME) memcpy(d->wszName, w->wszName, sizeof(d->wszName));
    if (w->dwValidData & DMUS_OBJ_VERSION) d->vVersion = w->vVersion;
    return S_OK;
}
static HRESULT WINAPI wvo_setdesc(IDirectMusicObject *i, LPDMUS_OBJECTDESC d)
{
    rm_wave *w = wvo(i);
    if (!d || IsBadWritePtr(d, sizeof(*d))) return E_POINTER;
    if (d->dwSize < sizeof(*d)) return E_INVALIDARG;
    const DWORD v = d->dwValidData, took = v & (DMUS_OBJ_CLASS | DMUS_OBJ_LOADED | WAVE_DESC);
    if (v & DMUS_OBJ_OBJECT) w->desc.guidObject = d->guidObject;
    if (v & DMUS_OBJ_NAME) memcpy(w->desc.wszName, d->wszName, sizeof(d->wszName));
    if (v & DMUS_OBJ_VERSION) w->desc.vVersion = d->vVersion;
    w->desc.dwValidData |= v & WAVE_DESC;
    if (took == v) return S_OK;
    d->dwValidData = took;
    return S_FALSE;
}

/* dswave's RIFF reader (6c783c59 / 6c783e53): a stream's chunks one after the other, a level of them inside another.
 * Only the headers are read and the data stepped over, so a wave whose data is not all there still has its say */
typedef struct wchunk { DWORD id, size, type; LONG pos; struct wchunk *in; } wchunk;
typedef struct { IStream *st; wchunk *c; BOOL first; } wriff;
static void wr_enter(wriff *r, wchunk *c) { memset(c, 0, sizeof(*c)); c->in = r->c; r->c = c; r->first = TRUE; }   /* 6c783c89 */
static void wr_leave(wriff *r) { r->c = r->c->in; }                                 /* 6c783cb4 (the level's `next` goes on from here) */
static HRESULT wr_read(wriff *r, void *p, LONG n)                                   /* 6c783e03: no more than the chunk has */
{
    if (r->c->pos + n > (LONG)r->c->size) n = (LONG)(r->c->size - (DWORD)r->c->pos);
    HRESULT hr = n < 0 ? E_FAIL : IStream_Read(r->st, p, (ULONG)n, NULL);
    if (SUCCEEDED(hr)) r->c->pos += n;
    return hr;
}
static HRESULT wr_skip(wriff *r)                                                    /* 6c783d6a: the rest of the chunk */
{
    wchunk *c = r->c, *in = c->in;
    const LONG size = (LONG)(c->size + (c->size & 1));
    HRESULT hr = S_OK;
    if (in) {
        in->pos = (LONG)((DWORD)in->pos + (DWORD)size + 8);
        if (in->pos > (LONG)(in->size + (in->size & 1))) hr = DMUS_E_DESCEND_CHUNK_FAIL;
    }
    if (c->pos < size) {
        LARGE_INTEGER d;
        d.QuadPart = (LONGLONG)size - c->pos;
        hr = IStream_Seek(r->st, d, STREAM_SEEK_CUR, NULL);
        /* (the last chunk's end, or its padding, may be missing) */
        if (FAILED(hr) && (in ? (LONG)in->size >= (LONG)((DWORD)in->pos - 1) : (c->size & 1) != 0)) hr = S_OK;
    }
    return hr;
}
static BOOL wr_next(wriff *r, HRESULT *hr)                                          /* 6c783e53 */
{
    wchunk *c = r->c;
    if (FAILED(*hr)) { wr_skip(r); return FALSE; }
    if (r->first) r->first = FALSE;
    else *hr = wr_skip(r);
    if (!(c->in ? c->in->pos < (LONG)(c->in->size - 8) : c->pos == 0) || FAILED(*hr)) return FALSE;
    /* (dswave takes a header read short for the last one over again; here it ends the file) */
    ULONG got = 0;
    if (FAILED(*hr = IStream_Read(r->st, c, 8, &got))) return FALSE;
    if (got < 8) return FALSE;
    c->pos = 0;
    if (c->id == FOURCC_RIFF || c->id == FOURCC_LIST) {
        if (FAILED(*hr = IStream_Read(r->st, &c->type, 4, NULL))) return FALSE;
        c->pos = 4;
    }
    return TRUE;
}
/* 6c7825e2: a wave file's guid, name and version, put to what the descriptor has (its class isn't said) */
static HRESULT wave_parse(IStream *st, DMUS_OBJECTDESC *d)
{
    wriff r = { st, NULL, FALSE };
    wchunk form, c, sub;
    HRESULT hr = S_OK;
    wr_enter(&r, &form);
    if (!wr_next(&r, &hr) || form.type != mmioFOURCC('W', 'A', 'V', 'E')) return DMUS_E_CHUNKNOTFOUND;
    wr_enter(&r, &c);
    while (wr_next(&r, &hr)) {
        if (c.id == mmioFOURCC('g', 'u', 'i', 'd')) {
            if (SUCCEEDED(hr = wr_read(&r, &d->guidObject, sizeof(GUID)))) d->dwValidData |= DMUS_OBJ_OBJECT;
        } else if (c.id == mmioFOURCC('v', 'e', 'r', 's')) {
            if (SUCCEEDED(hr = wr_read(&r, &d->vVersion, 8))) d->dwValidData |= DMUS_OBJ_VERSION;
        } else if (c.id == FOURCC_LIST && c.type == mmioFOURCC('I', 'N', 'F', 'O')) {
            wr_enter(&r, &sub);
            while (wr_next(&r, &hr)) {
                char name[DMUS_MAX_NAME + 1] = { 0 };
                if (sub.id != mmioFOURCC('I', 'N', 'A', 'M') || FAILED(hr = wr_read(&r, name, DMUS_MAX_NAME))) continue;
                name[DMUS_MAX_NAME - 1] = 0;    /* (dswave reads on past 64 characters) */
                MultiByteToWideChar(CP_ACP, 0, name, -1, d->wszName, DMUS_MAX_NAME);
                d->dwValidData |= DMUS_OBJ_NAME;
            }
            wr_leave(&r);
        }
    }
    return hr;
}
static HRESULT WINAPI wvo_parse(IDirectMusicObject *i, LPSTREAM st, LPDMUS_OBJECTDESC d)
{
    if (!st || !d || IsBadWritePtr(d, sizeof(*d))) return E_POINTER;
    return wave_parse(st, d);
}
static IDirectMusicObjectVtbl wvo_vtbl = { wvo_qi, wvo_addref, wvo_release, wvo_getdesc, wvo_setdesc, wvo_parse };
static HRESULT WINAPI wvp_qi(IPersistStream *i, REFIID r, void **o) { return wvo_qi(&wvp(i)->IDirectMusicObject_iface, r, o); }
static ULONG WINAPI wvp_addref(IPersistStream *i) { return wvo_addref(&wvp(i)->IDirectMusicObject_iface); }
static ULONG WINAPI wvp_release(IPersistStream *i) { return wvo_release(&wvp(i)->IDirectMusicObject_iface); }
static HRESULT WINAPI wvp_getclass(IPersistStream *i, CLSID *c) { if (!c) return E_POINTER; *c = RM_CLSID_DirectSoundWave; return S_OK; }
static HRESULT WINAPI wvp_isdirty(IPersistStream *i) { return S_FALSE; }
static void wave_desc(rm_wave *o)
{
    dm_wave *w = o->w;
    o->desc.dwValidData |= DMUS_OBJ_LOADED;
    if (w->hasguid) { memcpy(&o->desc.guidObject, &w->guid, sizeof(GUID)); o->desc.dwValidData |= DMUS_OBJ_OBJECT; }
    if (w->name[0]) { MultiByteToWideChar(CP_ACP, 0, w->name, -1, o->desc.wszName, DMUS_MAX_NAME); o->desc.dwValidData |= DMUS_OBJ_NAME; }
    if (w->hasvers) { o->desc.vVersion.dwVersionMS = w->vers[0]; o->desc.vVersion.dwVersionLS = w->vers[1]; o->desc.dwValidData |= DMUS_OBJ_VERSION; }
}
static HRESULT WINAPI wvp_load(IPersistStream *i, IStream *st)
{
    rm_wave *o = wvp(i);
    BYTE *b; DWORD n;
    if (!st) return E_INVALIDARG;
    if (!read_stream(st, &b, &n)) return E_FAIL;
    dm_wave *w = dm_wave_load(b, n);
    free(b);
    if (!w) return E_INVALIDARG;
    dm_engine_lock();                   /* (loader_getwave reads o->w under it) */
    dm_wave *old = o->w;
    o->w = w;
    wave_desc(o);
    dm_engine_unlock();
    dm_wave_release(old);
    return S_OK;
}
static HRESULT WINAPI wvp_save(IPersistStream *i, IStream *s, BOOL c) { return rm_notimpl(__func__); }
static HRESULT WINAPI wvp_getsize(IPersistStream *i, ULARGE_INTEGER *s) { return rm_notimpl(__func__); }
static IPersistStreamVtbl wvp_vtbl = { wvp_qi, wvp_addref, wvp_release, wvp_getclass, wvp_isdirty, wvp_load, wvp_save, wvp_getsize };

static rm_wave *new_wave(dm_wave *w)
{
    rm_wave *o = calloc(1, sizeof(*o));
    if (!o) return NULL;
    o->IDirectMusicObject_iface.lpVtbl = &wvo_vtbl;
    o->IPersistStream_iface.lpVtbl = &wvp_vtbl;
    o->ref = 1;
    o->desc.dwSize = sizeof(o->desc);
    o->desc.dwValidData = DMUS_OBJ_CLASS;
    o->desc.guidClass = RM_CLSID_DirectSoundWave;
    if (w) { o->w = w; wave_desc(o); }
    return o;
}

/* compressed waves (dswave decodes through ACM: 6c783750): the whole file to PCM, in the format 'wavu' named or
 * acmFormatSuggest picks */
static int acm_decode(const uint8_t *wfx, uint32_t wfxlen, const uint8_t *in, uint32_t inlen, uint8_t **out,
                      uint32_t *outlen, uint16_t *ch, uint32_t *rate, uint16_t *bits)
{
    uint32_t need = wfxlen < 18 ? 18 : wfxlen;
    WAVEFORMATEX *src = calloc(1, need + 64);
    if (!src) return 0;
    memcpy(src, wfx, wfxlen);
    if (wfxlen < 18) src->cbSize = 0;
    else if (src->cbSize > wfxlen - 18) src->cbSize = (WORD)(wfxlen - 18);    /* (the codec reads only what the file has) */
    WAVEFORMATEX dst;
    memset(&dst, 0, sizeof(dst));
    dst.wFormatTag = WAVE_FORMAT_PCM;
    if (*ch) {
        dst.nChannels = *ch; dst.nSamplesPerSec = *rate; dst.wBitsPerSample = *bits;
        dst.nBlockAlign = (WORD)(dst.nChannels * dst.wBitsPerSample / 8);
        dst.nAvgBytesPerSec = dst.nSamplesPerSec * dst.nBlockAlign;
    } else if (acmFormatSuggest(NULL, src, &dst, sizeof(dst), ACM_FORMATSUGGESTF_WFORMATTAG)) { free(src); return 0; }
    HACMSTREAM has;
    if (acmStreamOpen(&has, NULL, src, &dst, NULL, 0, 0, ACM_STREAMOPENF_NONREALTIME)) { free(src); return 0; }
    DWORD osize = 0;
    if (acmStreamSize(has, inlen, &osize, ACM_STREAMSIZEF_SOURCE) || !osize || osize > 0x7fffffffu - dst.nBlockAlign) {
        acmStreamClose(has, 0); free(src); return 0;    /* (a codec's size near 4 GB wrapped the buffer's below) */
    }
    uint8_t *ib = malloc(inlen ? inlen : 1), *ob = malloc(osize + dst.nBlockAlign);
    if (!ib || !ob) { free(ib); free(ob); acmStreamClose(has, 0); free(src); return 0; }
    memcpy(ib, in, inlen);
    ACMSTREAMHEADER hd;
    memset(&hd, 0, sizeof(hd));
    hd.cbStruct = sizeof(hd); hd.pbSrc = ib; hd.cbSrcLength = inlen; hd.pbDst = ob; hd.cbDstLength = osize;
    int ok = 0;
    if (!acmStreamPrepareHeader(has, &hd, 0)) {
        ok = !acmStreamConvert(has, &hd, ACM_STREAMCONVERTF_BLOCKALIGN | ACM_STREAMCONVERTF_START | ACM_STREAMCONVERTF_END);
        acmStreamUnprepareHeader(has, &hd, 0);
    }
    acmStreamClose(has, 0);
    free(ib); free(src);
    if (!ok) { free(ob); return 0; }
    *out = ob; *outlen = hd.cbDstLengthUsed;
    *ch = dst.nChannels; *rate = dst.nSamplesPerSec; *bits = dst.wBitsPerSample;
    return 1;
}
