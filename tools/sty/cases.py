#!/usr/bin/env python3
"""cases.py <outdir> [case...]: write the style test cases (<case>.sgt, plus the .sty files they reference)."""
import os, sys, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from stygen import *

MAJOR, MINOR, MAJ7, DOM7 = 0x91, 0x89, 0x891, 0x491
CMAJ_SCALE = 0xab5ab5
BAR = 4 * 768

def chord(t, m, b, name, root, pattern=MAJOR, scale=CMAJ_SCALE, scaleroot=0, levels=0xffffffff, inv=0xffffff,
          flags=0):
    return (t, m, b, name, flags, [(pattern, scale, inv, levels, root, scaleroot)])

def basic_style(name='basic', playmode=DMUS_PLAYMODE_NORMALCHORD, notes=None, variations=(0xffffffff,)):
    st = Style('8f6d1a10-0000-4000-8000-0000000000%02x' % (len(name) & 0xff), name)
    p = st.part('8f6d1a10-0001-4000-8000-000000000001', measures=1, variations=variations, playmode=playmode)
    for i, mv in enumerate(notes or [music_value(4, 0, 0), music_value(4, 1, 0), music_value(4, 2, 0),
                                     music_value(5, 0, 0)]):
        p.note(grid=i * 4, var=0xffffffff, dur=600, music=mv, vel=100, playmode=DMUS_PLAYMODE_NONE)
    pt = st.pattern('main', measures=1, groove=(1, 100))
    pt.partref(p, pchannel=0)
    return st

def case_basic(out):
    st = basic_style()
    seg = Segment('8f6d1a10-1000-4000-8000-000000000001', 'basic', 2 * BAR)
    seg.tempo([(0, 120.0)])
    seg.timesig([(0, 4, 4, 4)])
    seg.style([(0, 'basic.sty', st.guid, st.name)])
    seg.chords(0x00ab5ab5, [chord(0, 0, 0, 'C', 0), chord(BAR, 1, 0, 'F', 5)])
    return {'basic.sty': st.build(), 'basic.sgt': seg.build()}

def case_params(out):
    """chord, command and mute tracks for GetParam / SetParam / Clone (tests/styletest.c)"""
    seg = Segment('8f6d1a10-1000-4000-8000-000000000002', 'params', 8 * BAR)
    seg.timesig([(0, 4, 4, 4)])
    subs2 = [(MAJOR, CMAJ_SCALE, 0xffffff, 1, 0, 0), (MAJ7, 0xad5ad5, 0x0f0f0f, 6, 12, 2), (0x491, 0, 0, 0, 7, 0)]
    seg.chords(0x07ab5ab5, [
        chord(2 * BAR, 2, 0, 'G7', 7, DOM7),
        chord(0, 0, 0, 'C', 0),
        (BAR + 768, 1, 1, 'Dm', 0, [(MINOR, CMAJ_SCALE, 0xffffff, 0xffffffff, 2, 0)]),
        (BAR, 1, 0, 'Am', 1, [(MINOR, CMAJ_SCALE, 0xffffff, 0xffffffff, 9, 0)]),
        (3 * BAR + 1536, 3, 2, 'multi', 0, subs2),
        (5 * BAR, 5, 0, 'FFFFFFFFFFFFFFFF', 0, [(MAJOR, CMAJ_SCALE, 0xffffff, 0xffffffff, 5, 0)]),
        (5 * BAR + 768, 5, 1, 'silent', 1, [(MINOR, 0, 0, 0, 4, 0)]),
    ])
    seg.commands([(0, 0, 0, 0, 50, 10, 0), (BAR, 1, 0, 1, 0, 0, 2), (2 * BAR, 2, 0, 0, 80, 120, 7),
                  (3 * BAR + 20, 3, 0, 3, 0, 5, 1), (BAR + 1536, 1, 2, 2, 70, 20, 3), (6 * BAR, 6, 0, 4, 99, 0, 4)])
    seg.mutes([(BAR, 0, 3), (0, 1, 0xffffffff), (2 * BAR, 0, 0xffffffff), (BAR // 2, 0, 5), (3 * BAR, 2, 2)])
    return {'params.sgt': seg.build()}

def mix_style(name, gseed=0):
    """several patterns by groove and embellishment, parts with several variations in each variation mode"""
    import random
    R = random.Random(gseed)
    st = Style('8f6d1a10-0000-4000-8000-0000000001%02x' % gseed, name)
    parts = []
    modes = [0, 1, 2, 3, 4, 1]
    for k in range(6):
        nv = 1 + k % 4 + (k // 3)
        vars_ = []
        for v in range(nv):
            vars_.append(R.choice([0xffffffff, 0x7fffffff, 0x3fffffff, 0x20000000 | R.getrandbits(29),
                                   R.getrandbits(14), 0x101 | R.getrandbits(15), 0x60000000 | R.getrandbits(29)]))
        p = st.part('8f6d1a10-0002-4000-8000-0000000000%02x' % k, measures=1 + (k == 2), variations=vars_,
                    playmode=[DMUS_PLAYMODE_NORMALCHORD, DMUS_PLAYMODE_PEDALPOINT, DMUS_PLAYMODE_MELODIC,
                              DMUS_PLAYMODE_FIXED, DMUS_PLAYMODE_ALWAYSPLAY, DMUS_PLAYMODE_PEDALPOINTCHORD][k],
                    inv_lower=[0, 40, 0, 0, 30, 0][k], inv_upper=[127, 70, 127, 100, 60, 127][k])
        for n in range(6 + 2 * k):
            grid = R.randrange(0, 16 * p.measures)
            mv = music_value(R.randrange(3, 6), R.randrange(0, 4), R.randrange(0, 3), R.choice([0, 0, 1, 15]))
            if k == 3: mv = R.randrange(36, 90)
            pm = R.choice([DMUS_PLAYMODE_NONE] * 3 + [DMUS_PLAYMODE_NORMALCHORD, DMUS_PLAYMODE_SCALE_INTERVALS,
                                                      DMUS_PLAYMODE_CHORD_ROOT | 8, DMUS_PLAYMODE_KEY_ROOT | 4])
            p.note(grid=grid, var=R.choice([0xffffffff, (1 << nv) - 1, R.getrandbits(nv) or 1]), dur=R.randrange(50, 900),
                   music=mv, vel=R.randrange(40, 127), offset=R.randrange(-20, 20),
                   timerange=R.choice([0, 0, 0, 5, 200]), durrange=R.choice([0, 0, 10]), velrange=R.choice([0, 0, 20]),
                   inversion=R.choice([0, 0, 0, 1, 2]) if k in (1, 4) else 0, playmode=pm)
        if k == 5:
            p.curve(grid=2, var=0xffffffff, dur=700, reset_dur=0, start=0, end=127, etype=4, cc=7)
            p.curve(grid=9, var=0xffffffff, dur=300, reset_dur=0, start=8192, end=12000, etype=3)
        parts.append((p, modes[k]))
    defs = [('slow', 1, (1, 40), 0), ('mid', 1, (30, 70), 0), ('fast', 2, (60, 100), 0), ('fill', 1, (1, 100), 1),
            ('brk', 1, (1, 100), 2), ('intro', 1, (1, 100), 4), ('end', 1, (1, 100), 8), ('mid2', 1, (35, 65), 0)]
    for i, (pn, meas, gr, emb) in enumerate(defs):
        pt = st.pattern(pn, measures=meas, groove=gr, embellish=emb, rhythm=[R.choice([1, 5, 0x11, 0xf]) for _ in range(meas)])
        for j, (p, mode) in enumerate(parts):
            if (i + j) % 3 == 2: continue
            pt.partref(p, pchannel=j, lock=1 if j in (1, 4) and i % 2 else 0, subchord=R.choice([0, 1, 2]), random=mode)
    return st

def mix_chords(R, nbars):
    roots = [0, 5, 7, 9, 2, 4, 11, 3]
    items = []
    for b in range(nbars):
        for beat in ([0] if b % 2 else [0, 2]):
            r = R.choice(roots)
            pat = R.choice([MAJOR, MINOR, MAJ7, DOM7, 0x49])
            subs = [(pat, CMAJ_SCALE, R.choice([0xffffff, 0x0f0f0f, 0x1000000]), 0xffffffff, r, 0)]
            if R.random() < 0.3:
                subs.append((R.choice([MAJOR, MINOR]), CMAJ_SCALE, 0xffffff, 6, (r + 7) % 24, 0))
            items.append((b * BAR + beat * 768, b, beat, 'c%d' % b, 0, subs))
    return items

def case_mix(out, seed=1):
    import random
    R = random.Random(seed)
    st = mix_style('mix%d' % seed, seed)
    n = 12
    seg = Segment('8f6d1a10-1000-4000-8000-0000000000%02x' % (16 + seed), 'mix', n * BAR)
    seg.tempo([(0, 120.0)])
    seg.timesig([(0, 4, 4, 4)])
    seg.style([(0, 'mix%d.sty' % seed, st.guid, st.name)])
    seg.chords(0x00ab5ab5, mix_chords(R, n))
    cmds = []
    for b in range(n):
        if b == 0 or R.random() < 0.5:
            cmds.append((b * BAR, b, 0, R.choice([0, 0, 0, 1, 2, 3, 4]), R.randrange(1, 100), R.choice([0, 10, 40]),
                         R.choice([0, 1, 2, 3, 4, 5])))
    seg.commands(cmds)
    return {'mix%d.sty' % seed: st.build(), 'mix%d.sgt' % seed: seg.build()}

def case_markers(out, seed=4):
    """parts that change variation at markers (DMUS_PARTF_USE_MARKERS) and with the chords (ALIGN_CHORDS)"""
    import random
    R = random.Random(seed)
    st = mix_style('mark', seed)
    for i, p in enumerate(st.parts):
        p.flags = [1, 3, 2, 1, 0, 3][i]
        nv = sum(1 for v in p.variations if v)
        for g in range(0, 16 * p.measures, R.choice([2, 4, 6])):
            p.marker(grid=g, var=R.getrandbits(nv) or 1, flags=R.choice([1, 2, 3, 6, 7]))
    n = 10
    seg = Segment('8f6d1a10-1000-4000-8000-000000000031', 'markers', n * BAR)
    seg.tempo([(0, 120.0)])
    seg.timesig([(0, 4, 4, 4)])
    seg.style([(0, 'mark.sty', st.guid, st.name)])
    seg.chords(0x00ab5ab5, mix_chords(R, n))
    seg.commands([(b * BAR, b, 0, R.choice([0, 0, 1]), R.randrange(1, 100), 20, R.choice([0, 1, 2])) for b in range(0, n, 2)])
    return {'mark.sty': st.build(), 'markers.sgt': seg.build()}

def case_dx7(out, seed=5):
    """a DirectX 7 style (patterns at random, the DX7 variation flags)"""
    import random
    R = random.Random(seed)
    st = mix_style('dx7', seed)
    for p in st.parts: p.dx7 = True
    n = 10
    seg = Segment('8f6d1a10-1000-4000-8000-000000000032', 'dx7', n * BAR)
    seg.tempo([(0, 120.0)])
    seg.timesig([(0, 4, 4, 4)])
    seg.style([(0, 'dx7.sty', st.guid, st.name)])
    seg.chords(0x00ab5ab5, mix_chords(R, n))
    seg.commands([(b * BAR, b, 0, R.choice([0, 0, 1, 2]), R.randrange(1, 100), 20, 0) for b in range(0, n, 2)])
    return {'dx7.sty': st.build(), 'dx7.sgt': seg.build()}

def case_twostyles(out, seed=6):
    """two styles (the second in 3/4) on the style track, no time signature track"""
    import random
    R = random.Random(seed)
    a = mix_style('twoa', seed)
    b = mix_style('twob', seed + 1)
    b.ts = (3, 4, 4)
    for p in b.parts: p.ts = (3, 4, 4)
    for p in b.patterns: p.ts = (3, 4, 4)
    seg = Segment('8f6d1a10-1000-4000-8000-000000000033', 'twostyles', 4 * BAR + 6 * 3 * 768)
    seg.tempo([(0, 100.0)])
    seg.style([(0, 'twoa.sty', a.guid, a.name), (4 * BAR, 'twob.sty', b.guid, b.name)])
    seg.chords(0x00ab5ab5, mix_chords(R, 8))
    seg.commands([(0, 0, 0, 0, 50, 10, 0), (4 * BAR, 4, 0, 0, 80, 10, 2)])
    return {'twoa.sty': a.build(), 'twob.sty': b.build(), 'twostyles.sgt': seg.build()}

def case_twots(out, seed=6):
    d = case_twostyles(out, seed)
    import random
    R = random.Random(seed)
    a = mix_style('twoa', seed)
    b = mix_style('twob', seed + 1)
    seg = Segment('8f6d1a10-1000-4000-8000-000000000036', 'twots', 4 * BAR + 6 * 3 * 768)
    seg.tempo([(0, 100.0)])
    seg.timesig([(0, 4, 4, 4), (4 * BAR, 3, 4, 4)])
    seg.style([(0, 'twoa.sty', a.guid, a.name), (4 * BAR, 'twob.sty', b.guid, b.name)])
    seg.chords(0x00ab5ab5, mix_chords(R, 8))
    seg.commands([(0, 0, 0, 0, 50, 10, 0), (4 * BAR, 4, 0, 0, 80, 10, 2)])
    d['twots.sgt'] = seg.build()
    return d

def case_mute(out, seed=7):
    """the mute track: parts muted and moved to other PChannels"""
    import random
    R = random.Random(seed)
    st = mix_style('mute', seed)
    n = 8
    seg = Segment('8f6d1a10-1000-4000-8000-000000000034', 'mute', n * BAR)
    seg.tempo([(0, 120.0)])
    seg.timesig([(0, 4, 4, 4)])
    seg.style([(0, 'mute.sty', st.guid, st.name)])
    seg.chords(0x00ab5ab5, mix_chords(R, n))
    seg.mutes([(BAR, 0, 0xffffffff), (2 * BAR, 0, 0), (BAR + 768, 2, 7), (3 * BAR, 3, 0xffffffff), (5 * BAR, 3, 3),
               (2 * BAR + 100, 4, 9), (4 * BAR, 1, 0xffffffff), (6 * BAR, 1, 1)])
    return {'mute.sty': st.build(), 'mute.sgt': seg.build()}

def case_long(out, seed=8):
    """patterns of several measures, parts shorter (repeating) and longer than their pattern, repeats"""
    import random
    R = random.Random(seed)
    st = mix_style('long', seed)
    for i, p in enumerate(st.parts): p.measures = [1, 3, 2, 1, 4, 2][i]
    for i, pt in enumerate(st.patterns):
        pt.measures = [2, 3, 1, 4, 2, 1, 2, 3][i]
        pt.rhythm = [R.choice([1, 5, 0xf]) for _ in range(pt.measures)]
    n = 14
    seg = Segment('8f6d1a10-1000-4000-8000-000000000035', 'long', n * BAR, repeats=1)
    seg.tempo([(0, 140.0)])
    seg.timesig([(0, 4, 4, 4)])
    seg.style([(0, 'long.sty', st.guid, st.name)])
    seg.chords(0x00ab5ab5, mix_chords(R, n))
    seg.commands([(b * BAR, b, 0, R.choice([0, 0, 0, 1, 3]), R.randrange(1, 100), 30, R.choice([0, 1, 2, 3, 4, 5]))
                  for b in range(0, n, 3)])
    return {'long.sty': st.build(), 'long.sgt': seg.build()}

def case_loop(out, seed=9):
    """a short segment repeated (the patterns start again at each loop)"""
    import random
    R = random.Random(seed)
    st = mix_style('loop', seed)
    n = 3
    seg = Segment('8f6d1a10-1000-4000-8000-000000000037', 'loop', n * BAR, repeats=2)
    seg.tempo([(0, 150.0)])
    seg.timesig([(0, 4, 4, 4)])
    seg.style([(0, 'loop.sty', st.guid, st.name)])
    seg.chords(0x00ab5ab5, mix_chords(R, n))
    seg.commands([(0, 0, 0, 0, 40, 20, 2), (BAR, 1, 0, 1, 60, 20, 1), (2 * BAR, 2, 0, 0, 70, 20, 0)])
    return {'loop.sty': st.build(), 'loop.sgt': seg.build()}

def case_comstyle(out, seed=10):
    """a style with bands and motifs for the COM interfaces (tests/stylecom.c)"""
    st = mix_style('comstyle', seed)
    st.bands.append(band('8f6d1a10-0005-4000-8000-000000000001', 'Default Band',
                         [(0, 0x000000, 100, 64, None), (1, 0x000018, 90, 30, None), (2, 0x000021, 80, 100, None)]))
    st.bands.append(band('8f6d1a10-0005-4000-8000-000000000002', 'Second Band',
                         [(0, 0x000005, 127, 64, None), (3, 0x000038, 70, 64, None)]))
    st.parts[0].marker(grid=4, var=0xffffffff, flags=1)
    st.parts[0].marker(grid=12, var=0xffffffff, flags=3)
    m = st.pattern('Motif A', measures=2, groove=(1, 100), embellish=0x10)
    m.motif = (1, 0, 0, 768 * 4, 0)
    m.band = band('8f6d1a10-0005-4000-8000-000000000003', 'Motif Band', [(9, 0x000030, 110, 20, None)])
    m.partref(st.parts[0], pchannel=9)
    m2 = st.pattern('Motif B', measures=1, groove=(1, 100), embellish=0x10)
    m2.motif = (0, 0, 0, 0, 0)
    m2.partref(st.parts[1], pchannel=10)
    st.pattern('Custom', measures=3, groove=(1, 100), embellish=0x0700).partref(st.parts[2], pchannel=2)
    seg = Segment('8f6d1a10-1000-4000-8000-000000000038', 'comstyle', 8 * BAR)
    seg.tempo([(0, 120.0)])
    seg.style([(0, 'comstyle.sty', st.guid, st.name), (4 * BAR, 'mix1.sty', None, None)])
    return {'comstyle.sty': st.build(), 'comstyle.sgt': seg.build()}

def case_seqmute(out, seed=11):
    """the mute track on a sequence track's parts (muted and remapped)"""
    seg = Segment('8f6d1a10-1000-4000-8000-000000000039', 'seqmute', 6 * BAR)
    seg.tempo([(0, 120.0)])
    seg.timesig([(0, 4, 4, 4)])
    ev = []
    for b in range(6 * 4):
        for p in range(4):
            ev.append((b * 768 + p * 10, 300, p, 0x90 | p, 48 + p * 5 + b % 7, 90))
        ev.append((b * 768 + 384, 0, 2, 0xb2, 10, b * 5 % 128))
    seg.seq(ev, curves=[(BAR, 1000, 3, 4, 7, 0, 127), (3 * BAR, 500, 0, 3, 0, 0, 8000)])
    seg.mutes([(BAR, 0, 0xffffffff), (2 * BAR, 0, 0), (BAR + 768, 2, 7), (3 * BAR, 3, 0xffffffff), (4 * BAR, 3, 1),
               (2 * BAR + 100, 1, 9), (5 * BAR, 1, 1)])
    return {'seqmute.sgt': seg.build()}

def case_wavemute(out, seed=12):
    """the mute track on a wave track's parts"""
    import math
    pcm = b''.join(struct.pack('<h', int(8000 * math.sin(i * 0.05))) for i in range(22050 // 4))
    wav = b'RIFF' + struct.pack('<I', 36 + len(pcm)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 1, 1, 22050, 44100, 2, 16) + \
        b'data' + struct.pack('<I', len(pcm)) + pcm
    seg = Segment('8f6d1a10-1000-4000-8000-00000000003a', 'wavemute', 6 * BAR)
    seg.tempo([(0, 120.0)])
    seg.timesig([(0, 4, 4, 4)])
    seg.waves([(p, [(b * 768 + p * 7, 600, 'tone.wav') for b in range(24)]) for p in range(3)])
    seg.mutes([(BAR, 0, 0xffffffff), (2 * BAR, 0, 0), (BAR + 768, 2, 5), (3 * BAR, 1, 0xffffffff), (4 * BAR, 1, 1)])
    return {'tone.wav': wav, 'wavemute.sgt': seg.build()}

def case_pattern(out, seed=13, flags=None):
    """a pattern track: one pattern with its parts embedded, played over chords (no inversions)"""
    import random
    R = random.Random(seed)
    st = mix_style('pat', seed)
    pt = Pattern('ptrack', (4, 4, 4), 2, (1, 100), 0, [0x11, 5])
    for j, p in enumerate(st.parts):
        if flags: p.flags = flags[j]
        pt.parts.append(p)
        pt.partref(p, pchannel=j, subchord=R.choice([0, 1]), random=[0, 1, 2, 3, 4, 1][j])
    if flags:
        st.parts[0].marker(grid=6, var=0xffffffff, flags=1)
        st.parts[1].marker(grid=20, var=0xffffffff, flags=5)
    n = 8
    seg = Segment('8f6d1a10-1000-4000-8000-00000000003b', 'pattern', n * BAR)
    seg.tempo([(0, 120.0)])
    seg.timesig([(0, 4, 4, 4)])
    seg.pattern(pt)
    seg.chords(0x00ab5ab5, mix_chords(R, n))
    return {'pattern.sgt' if not flags else 'patmark.sgt': seg.build()}

MIN, DIM = 0x89, 0x49
def cmap1(name='cmap1', guid='8f6d1a10-0006-4000-8000-000000000001', loadname=None):
    sc = CMAJ_SCALE
    subs = [(MAJOR, sc, 0xffffff, 0, 0, 0, 0xffffffff), (MIN, sc, 0xffffff, 2, 0, 0, 0xffffffff),
            (MIN, sc, 0xffffff, 4, 0, 0, 0xffffffff), (MAJOR, sc, 0xffffff, 5, 0, 0, 0xffffffff),
            (MAJOR, sc, 0xffffff, 7, 0, 0, 0xffffffff), (MIN, sc, 0xffffff, 9, 0, 0, 0xffffffff),
            (DOM7, sc, 0x0f0f0f, 7, 0, 0, 0xffffffff), (DIM, sc, 0xffffff, 11, 0, 0, 0xffffffff),
            (MAJ7, sc, 0xffffff, 0, 0, 0, 0xffffffff), (MAJOR, 0xad5ad5, 0xffffff, 2, 2, 0, 0xffffffff)]
    names = ['C', 'Dm', 'Em', 'F', 'G', 'Am', 'G7', 'Bdim', 'Cmaj7', 'D']
    C = lambda i: (names[i], [i, i, i, i])
    pal = [C([0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 7][r % 12]) for r in range(24)]
    pal[13] = ('LongChordName1', [8, 8, 8, 8])
    E = lambda i, cid, fl, nx: (fl, cid, C(i), nx)
    # a layered graph (no path can come back to an entry: dmcompos loops forever on a path that does)
    ent = [E(0, 1, 2, [(0, 20, 1, 4, 2), (0, 30, 2, 4, 4), (0, 10, 1, 2, 6), (0, 20, 2, 8, 3)]),     # C
           E(4, 5, 2, [(0, 30, 1, 4, 2), (0, 20, 2, 4, 6), (0, 25, 1, 2, 3), (0, 10, 1, 4, 4)]),     # G
           E(1, 2, 0, [(0, 50, 1, 4, 10), (0, 30, 1, 2, 7), (0, 20, 2, 4, 12), (0, 10, 1, 1, 8)]),   # Dm
           E(3, 4, 2, [(0, 40, 1, 4, 10), (0, 20, 2, 4, 9), (0, 20, 1, 2, 13), (0, 15, 1, 4, 7)]),   # F (may begin)
           E(5, 6, 2, [(0, 30, 1, 4, 9), (0, 30, 2, 2, 12), (0, 10, 1, 4, 13), (0, 5, 1, 1, 8)]),    # Am (may begin)
           E(2, 3, 0, [(0, 40, 2, 4, 13), (0, 20, 1, 4, 9), (0, 10, 1, 2, 11)]),                     # Em
           E(6, 7, 4, [(0, 80, 1, 4, 11)]),                                                          # G7 (may end)
           E(7, 8, 0, [(0, 50, 1, 2, 9), (0, 10, 1, 4, 11)]),                                        # Bdim
           E(0, 9, 4, [(0, 50, 1, 4, 11)]),                                                          # C (may end)
           E(4, 10, 4, [(0, 50, 1, 4, 11), (0, 0, 1, 1, 0)]),                                        # G (may end)
           E(8, 11, 4, []),                                                                          # Cmaj7 (may end)
           E(3, 12, 4, [(0, 40, 1, 2, 11)]),                                                         # F (may end)
           E(5, 13, 4, [(0, 40, 1, 2, 11)]),                                                         # Am (may end)
           E(9, 14, 2 | 4, [])]                                                                      # D, unreached
    sps = [(0x0001 | 0x0100, 0, C(0), []), (0x0001, 2, C(0), [C(6)]), (0x0002 | 0x0400, 0, C(3), []),
           (0x0004 | 0x1000, 4, C(4), [C(1)]), (0x0100, 6, C(0), [C(3), C(4)]), (0x0002 | 0x8000, 2, C(5), [C(4)]),
           (0x0008, 0, C(8), []), (0x0002, 0, C(3), [])]
    return chordmap(guid, name, 0x00ab5ab5, subs, pal, ent, sps, loadname=loadname)

def case_compose(out, seed=15):
    """a chord map, a style that refers to it, and a template (signposts, commands, the chord map track)"""
    st = basic_style('compsty')
    st.chordmaps = [('cmap1.cdm', '8f6d1a10-0006-4000-8000-000000000001', 'cmap1'),
                    ('cmap2.cdm', '8f6d1a10-0006-4000-8000-000000000002', 'cmap2'),
                    ('cmap1.cdm', None, 'cmap1')]
    seg = Segment('8f6d1a10-1000-4000-8000-00000000003c', 'template', 12 * BAR)
    seg.tempo([(0, 120.0)])
    seg.timesig([(0, 4, 4, 4)])
    seg.style([(0, 'compsty.sty', st.guid, st.name)])
    seg.commands([(0, 0, 0, 0, 40, 0, 0), (4 * BAR, 4, 0, 1, 70, 0, 0), (8 * BAR, 8, 0, 0, 90, 0, 0)])
    seg.signposts([(0, 0x0101, 0), (2 * BAR, 0x0002, 2), (4 * BAR, 0x0004, 4), (6 * BAR, 0x0400, 6),
                   (8 * BAR, 0x8002, 8), (10 * BAR, 0x0100, 10)])
    seg.chordmaps([(0, 'cmap1.cdm', '8f6d1a10-0006-4000-8000-000000000001', 'cmap1'),
                   (6 * BAR, 'cmap2.cdm', '8f6d1a10-0006-4000-8000-000000000002', 'cmap2')])
    return {'cmap1.cdm': cmap1(),
            'cmap2.cdm': cmap1('cmap2', '8f6d1a10-0006-4000-8000-000000000002', loadname='Second Map'),
            'compsty.sty': st.build(), 'template.sgt': seg.build()}

def cmap_dag(name, guid, seed, layers=10, width=3, scale=0x00ab5ab5, flags=1, holes=(), back=0.0):
    """a layered chord map (connections only go deeper, so no path comes back to an entry, unless `back` adds
    connections to earlier layers: cycles), with signposts and cadences for the common chords"""
    import random
    R = random.Random(seed)
    sc = CMAJ_SCALE
    kinds = [(MAJOR, 0), (MIN, 2), (MIN, 4), (MAJOR, 5), (MAJOR, 7), (MIN, 9), (DOM7, 7), (DIM, 11), (MAJ7, 0), (MIN, 2)]
    names = ['C', 'Dm', 'Em', 'F', 'G', 'Am', 'G7', 'Bdim', 'Cmaj7', 'Dm7']
    subs = [(pat, sc, R.choice([0xffffff, 0x0f0f0f]), root, 0, 0, 0xffffffff) for pat, root in kinds]
    C = lambda i: (names[i], [i, i, i, i] if R.random() < 0.8 else [i, i, (i + 3) % 10, i])
    main = [0, 3, 4, 5, 1, 2]
    ents, cid = [], 1
    layer_ids = []
    for L in range(layers):
        ids = []
        chords = R.sample(range(10), width) if L else main[:width + 1]
        if 2 <= L: chords += R.sample(main, 2)
        for ci in chords:
            fl = (2 if L <= 2 else 0) | (4 if L >= 3 and ci in main else 0)
            ents.append([fl, cid, ci, []])
            ids.append(len(ents) - 1)
            cid += 1
        layer_ids.append(ids)
    for L in range(layers - 1):
        for e in layer_ids[L]:
            targets = R.sample(layer_ids[L + 1], min(len(layer_ids[L + 1]), R.choice([1, 2, 3])))
            if L + 2 < layers and R.random() < 0.3: targets.append(R.choice(layer_ids[L + 2]))
            if back and L and R.random() < back: targets.append(R.choice(layer_ids[R.randrange(L)]))
            for t in targets:
                mn = R.choice([1, 1, 2])
                ents[e][3].append((0, R.randrange(1, 60), mn, mn + R.choice([0, 1, 2, 3]), ents[t][1]))
    entries = [(fl, cid, C(ci), nx) for fl, cid, ci, nx in ents]
    pal = [C(R.randrange(10)) for r in range(24)]
    groups = [0x0101, 0x0001, 0x0002, 0x0004, 0x0008, 0x0010, 0x0020, 0x0200, 0x0400, 0x1000, 0x2000, 0x0102, 0x8001, 0x8002,
              0x8004, 0x0100]
    sps = []
    for g in groups:
        ci = R.choice(main)
        fl = R.choice([0, 0, 2, 4, 6])
        cads = []
        if fl & 2: cads.append(C(R.choice([4, 6, 1])))
        if fl & 4: cads.append(C(R.choice([4, 3, 1, 6])))
        sps.append((g, fl, C(ci), cads))
    # the last signpost's chord has a name the loader cannot read (at the file's end): keep a plain one there
    sps.append((0x4000, 0, C(0), []))
    pal = [c if r not in holes else None for r, c in enumerate(pal)]
    return chordmap(guid, name, scale, subs, pal, entries, sps, flags=flags)

def comp_template(name, guid, R, nbars, style, cmaps, ts=(4, 4, 4), spconfig=None, timesig=True, cmconfig=None):
    bar = 768 * ts[0] * 4 // ts[1]
    seg = Segment(guid, name, nbars * bar)
    seg.tempo([(0, 100.0)])
    if timesig: seg.timesig([(0, ts[0], ts[1], ts[2])])
    seg.style([(0, style + '.sty', None, style)])
    cmds, m = [], 0
    while m < nbars:
        cmds.append((m * bar, m, 0, R.choice([0, 0, 0, 1, 2, 3, 4]), R.randrange(1, 100), 0, 0))
        m += R.choice([1, 2, 3, 4])
    seg.commands(cmds)
    sp, m = [], 0
    groups = [0x0101, 0x0001, 0x0002, 0x0004, 0x0008, 0x0010, 0x0020, 0x0200, 0x0400, 0x1000, 0x2000, 0x8001, 0x8002, 0x0100]
    while m < nbars:
        sp.append((m * bar, R.choice(groups), m))
        m += R.choice([1, 2, 2, 3, 4])
    seg.signposts(sp, config=spconfig)
    seg.chordmaps([(t * bar, f + '.cdm', None, f) for t, f in cmaps], config=cmconfig)
    return seg.build()

def case_compose2(out, seed=16):
    """layered chord maps and templates for the composer (tests/comptest.c t1..t5)"""
    import random
    R = random.Random(seed)
    files = {'cmapa.cdm': cmap_dag('cmapa', '8f6d1a10-0006-4000-8000-00000000000a', 1),
             'cmapb.cdm': cmap_dag('cmapb', '8f6d1a10-0006-4000-8000-00000000000b', 2, layers=12, width=4),
             'cmapc.cdm': cmap_dag('cmapc', '8f6d1a10-0006-4000-8000-00000000000c', 3, layers=8, width=2)}
    st = basic_style('compsty')
    st.chordmaps = [('cmapa.cdm', None, 'cmapa')]
    files['compsty.sty'] = st.build()
    st3 = Style('8f6d1a10-0000-4000-8000-0000000000f3', 'compsty3', timesig=(3, 4, 4))
    p = st3.part('8f6d1a10-0001-4000-8000-0000000000f3', measures=1, playmode=DMUS_PLAYMODE_NORMALCHORD)
    p.note(grid=0, var=0xffffffff, dur=600, music=music_value(4, 0, 0))
    st3.pattern('main', measures=1).partref(p, pchannel=0)
    files['compsty3.sty'] = st3.build()
    files['t1.sgt'] = comp_template('t1', '8f6d1a10-1000-4000-8000-000000000041', R, 16, 'compsty', [(0, 'cmapa')])
    files['t2.sgt'] = comp_template('t2', '8f6d1a10-1000-4000-8000-000000000042', R, 24, 'compsty', [(0, 'cmapa'), (8, 'cmapb'), (16, 'cmapc')])
    files['t3.sgt'] = comp_template('t3', '8f6d1a10-1000-4000-8000-000000000043', R, 12, 'compsty3', [(0, 'cmapb')], ts=(3, 4, 4))
    files['t4.sgt'] = comp_template('t4', '8f6d1a10-1000-4000-8000-000000000044', R, 20, 'compsty', [(0, 'cmapc'), (5, 'cmapa')])
    files['t5.sgt'] = comp_template('t5', '8f6d1a10-1000-4000-8000-000000000045', R, 32, 'compsty', [(0, 'cmapb')])
    # composing signpost tracks (Segment::Compose)
    files['c1.sgt'] = comp_template('c1', '8f6d1a10-1000-4000-8000-000000000046', R, 16, 'compsty', [(0, 'cmapa')], spconfig=0x238)
    files['c2.sgt'] = comp_template('c2', '8f6d1a10-1000-4000-8000-000000000047', R, 24, 'compsty', [(0, 'cmapb'), (10, 'cmapc')], spconfig=0x238)
    files['c3.sgt'] = comp_template('c3', '8f6d1a10-1000-4000-8000-000000000048', R, 12, 'compsty3', [(0, 'cmapc')], ts=(3, 4, 4), spconfig=0x238)
    # shapes (ComposeSegmentFromShape): a style with a default band and intro, fill, break and end embellishments
    sh = basic_style('shapesty')
    sh.bands.append(band('8f6d1a10-0005-4000-8000-000000000011', 'Default Band', [(0, 0x000000, 100, 64, None)]))
    for nm, ms, emb in (('intro', 2, 4), ('fill', 1, 1), ('break', 2, 2), ('end', 3, 8)):
        sh.pattern(nm, measures=ms, groove=(1, 100), embellish=emb).partref(sh.parts[0], pchannel=0)
    files['shapesty.sty'] = sh.build()
    # Segment::Compose from and to segments: no time signature track (not an IDirectMusicTrack8, it fails the joins)
    R2 = random.Random(seed + 1)
    files['c4.sgt'] = comp_template('c4', '8f6d1a10-1000-4000-8000-000000000049', R2, 12, 'compsty', [(0, 'cmapa')], spconfig=0x238, timesig=False)
    files['c5.sgt'] = comp_template('c5', '8f6d1a10-1000-4000-8000-00000000004a', R2, 10, 'compsty', [(0, 'cmapb'), (4, 'cmapc')], spconfig=0x238, timesig=False, cmconfig=0x838)
    files['c6.sgt'] = comp_template('c6', '8f6d1a10-1000-4000-8000-00000000004b', R2, 9, 'compsty3', [(0, 'cmapc')], ts=(3, 4, 4), spconfig=0x238, timesig=False, cmconfig=0x1038)
    files['c7.sgt'] = comp_template('c7', '8f6d1a10-1000-4000-8000-00000000004d', R2, 4, 'compsty', [(0, 'cmapa')], spconfig=0x2b8)
    files['c8.sgt'] = comp_template('c8', '8f6d1a10-1000-4000-8000-00000000004e', R2, 2, 'compsty', [(0, 'cmapb')], spconfig=0x338)
    files['t6.sgt'] = comp_template('t6', '8f6d1a10-1000-4000-8000-00000000004c', R2, 14, 'compsty', [(0, 'cmapb')], timesig=False)
    # ChangeChordMap: another key and scale, the old (not DMUS_CHORDMAPF_VERSION8) transposition, a palette with holes
    files['cmapd.cdm'] = cmap_dag('cmapd', '8f6d1a10-0006-4000-8000-00000000000d', 4, scale=0x00ad5ad5, flags=0)
    files['cmape.cdm'] = cmap_dag('cmape', '8f6d1a10-0006-4000-8000-00000000000e', 5, scale=0x0756b56b, flags=1)
    files['cmapf.cdm'] = cmap_dag('cmapf', '8f6d1a10-0006-4000-8000-00000000000f', 6, scale=0x00056b56, flags=0, holes=(3, 9, 16))
    sh3 = Style('8f6d1a10-0000-4000-8000-0000000000f4', 'shapesty3', timesig=(3, 4, 4))
    p = sh3.part('8f6d1a10-0001-4000-8000-0000000000f4', measures=1, playmode=DMUS_PLAYMODE_NORMALCHORD)
    p.note(grid=0, var=0xffffffff, dur=600, music=music_value(4, 0, 0))
    sh3.pattern('main', measures=1).partref(p, pchannel=0)
    sh3.pattern('end', measures=1, embellish=8).partref(p, pchannel=0)
    sh3.bands.append(band('8f6d1a10-0005-4000-8000-000000000012', 'Default Band', [(0, 0x000005, 90, 64, None)]))
    files['shapesty3.sty'] = sh3.build()
    # chord maps with cycles: on cmapg's the paths come back to entries but Microsoft's composer gets through; on
    # cmaph's it reads a path back round a cycle for ever (c10: reDM only, with its fixes)
    files['cmapg.cdm'] = cmap_dag('cmapg', '8f6d1a10-0006-4000-8000-000000000010', 107, layers=6, back=0.9)
    files['c9.sgt'] = comp_template('c9', '8f6d1a10-1000-4000-8000-00000000004f', random.Random(7), 16, 'compsty', [(0, 'cmapg')], spconfig=0x238)
    files['cmaph.cdm'] = cmap_dag('cmaph', '8f6d1a10-0006-4000-8000-000000000011', 100, layers=6, back=0.9)
    files['c10.sgt'] = comp_template('c10', '8f6d1a10-1000-4000-8000-000000000050', random.Random(0), 16, 'compsty', [(0, 'cmaph')], spconfig=0x238)
    return files

def case_align(out):
    """the performance's start times (tests/comptest.c align): a primary with play markers, segments with valid
    start times or without, one with a start point and a loop"""
    def note_seg(name, guid, length, ts, starts=None, plays=None, repeats=0):
        seg = Segment(guid, name, length, repeats=repeats)
        seg.tempo([(0, 100.0)])
        seg.timesig([(0,) + ts])
        seg.seq([(t, 100, 0, 0x90, 60, 100) for t in range(0, length, 768)])
        if starts is not None or plays is not None: seg.markers(starts or (), plays or ())
        return seg.build()
    return {'aprim.sgt': note_seg('aprim', '8f6d1a10-1100-4000-8000-000000000001', 16 * 3072, (4, 4, 4), plays=(1000, 5000, 9000, 9100, 20000)),
            'aprim3.sgt': note_seg('aprim3', '8f6d1a10-1100-4000-8000-000000000002', 16 * 2304, (3, 4, 2), plays=(2304, 6912)),
            'avs.sgt': note_seg('avs', '8f6d1a10-1100-4000-8000-000000000003', 8 * 3072, (4, 4, 4), starts=(700, 1500, 3100, 6000, 9300)),
            'anovs.sgt': note_seg('anovs', '8f6d1a10-1100-4000-8000-000000000004', 8 * 3072, (4, 4, 4)),
            'aloop.sgt': note_seg('aloop', '8f6d1a10-1100-4000-8000-000000000005', 4 * 3072, (4, 4, 4), starts=(0, 2500, 4000), repeats=3)}

def case_pattrack(out, seed=13):
    """IDirectMusicPatternTrack (tests/comptest.c pattrack): the pattern case's pattern over two chords far apart (what
    GUID_Variations gives depends on the state's next chord), and the style it came from"""
    import random
    R = random.Random(seed)
    st = mix_style('pat', seed)
    pt = Pattern('ptrack', (4, 4, 4), 2, (1, 100), 0, [0x11, 5])
    for j, p in enumerate(st.parts):
        pt.parts.append(p)
        pt.partref(p, pchannel=j, subchord=R.choice([0, 1]), random=[0, 1, 2, 3, 4, 1][j])
    seg = Segment('8f6d1a10-1000-4000-8000-00000000003e', 'pattrk', 8 * BAR)
    seg.tempo([(0, 120.0)])
    seg.timesig([(0, 4, 4, 4)])
    seg.pattern(pt)
    ch = [it for it in mix_chords(R, 8) if it[0] in (0, 4 * BAR)]
    seg.chords(0x00ab5ab5, ch)
    return {'pattrk.sgt': seg.build(), 'pat.sty': mix_style('pat', 13).build()}

def case_regen(out):
    """notes held across chord changes: regenerated (DMUS_NOTEF_REGENERATE), kept while they fit the new scale or
    chord (NOINVALIDATE_INSCALE / _INCHORD), or left alone, each on its own PChannel.  At 60 bpm, each chord well
    after the notes it falls in start (they sound already) or shortly after one waiting to start, whatever the
    output's latency"""
    st = Style('8f6d1a10-0000-4000-8000-0000000000e1', 'regen', tempo=60.0)
    pat = st.pattern('main', measures=1, groove=(1, 100))
    for k, fl in enumerate((0x10, 0x04, 0x08, 0, 0x10 | 0x04)):
        p = st.part('8f6d1a10-0001-4000-8000-0000000000%02x' % (0xe1 + k), measures=1, playmode=DMUS_PLAYMODE_NORMALCHORD)
        p.note(grid=0, var=0xffffffff, dur=2900, music=music_value(4, k % 4, 0), noteflags=fl)
        p.note(grid=8, var=0xffffffff, dur=1400, music=music_value(5, (k + 1) % 4, 0), noteflags=fl)
        pat.partref(p, pchannel=k)
    seg = Segment('8f6d1a10-1000-4000-8000-0000000000e1', 'regen', 4 * BAR)
    seg.tempo([(0, 60.0)])
    seg.timesig([(0, 4, 4, 4)])
    seg.style([(0, 'regen.sty', st.guid, st.name)])
    seg.chords(0x00ab5ab5, [chord(0, 0, 0, 'C', 0), chord(1536 + 200, 0, 2, 'Dm', 2, MINOR),
                            chord(BAR + 1536 + 250, 1, 2, 'Am', 9, MINOR), chord(2 * BAR + 1536 + 200, 2, 2, 'E', 4, scale=0x00ad5ad5),
                            chord(3 * BAR + 1536 + 220, 3, 2, 'G', 7)])
    return {'regen.sty': st.build(), 'regen.sgt': seg.build()}

def case_tracks(out):
    """dmime's lyrics and segment trigger tracks (tests/trktest.c)"""
    def notes(name, guid, bars, pch, step, note, lyr=None, trig=None, trigflags=0):
        seg = Segment(guid, name, bars * BAR)
        seg.tempo([(0, 120.0)])
        seg.timesig([(0, 4, 4, 4)])
        seg.seq([(t, 200, pch, 0x90, note + (t // step) % 5, 100) for t in range(0, bars * BAR, step)])
        if lyr is not None: seg.lyrics(lyr)
        if trig is not None: seg.segtrigger(trig, flags=trigflags)
        return seg.build()
    lyr = [(0, 0, 3000, 3000, 'three thousand'), (0, 0, 0, 0, 'zero'), (0, 0x10, 768, 900, 'late'),
           (1, 4, 768, 700, 'early'), (0, 8, 768, 768, 'same'), (0, 0, 6200, 6100, 'six one'), (0, 0, 9216, 9300, 'last'),
           (0, 0, 12500, 12500, 'past the end')]
    files = {'lyr.sgt': notes('lyr', '8f6d1a10-1200-4000-8000-000000000001', 4, 0, 768, 60, lyr=lyr),
             'lyrbad.sgt': notes('lyrbad', '8f6d1a10-1200-4000-8000-000000000002', 1, 0, 768, 60,
                                 lyr=[(0, 1, 0, 0, 'reference time')]),
             'trgA.sgt': notes('trgA', '8f6d1a10-1200-4000-8000-000000000003', 1, 1, 384, 70),
             'trgB.sgt': notes('trgB', '8f6d1a10-1200-4000-8000-000000000004', 2, 2, 512, 50)}
    files.update(case_comstyle(out))
    trig = [(768, 800, 0x80 | 0x1000, 0, 'trgA.sgt'), (3072, 3072, 0x80, 0, 'trgB.sgt'), (3000, 3100, 0x80, 0, 'trgA.sgt'),
            (5000, 5000, 0x80, 1, ('comstyle.sty', 'motif b')), (6144, 6200, 0x80 | 0x2000, 0, 'trgA.sgt')]
    files['trig.sgt'] = notes('trig', '8f6d1a10-1200-4000-8000-000000000005', 4, 0, 1536, 40, trig=trig, trigflags=0)
    files['trigbad.sgt'] = notes('trigbad', '8f6d1a10-1200-4000-8000-000000000006', 1, 0, 1536, 40,
                                 trig=[(0, 0, 0x80, 1, ('comstyle.sty', 'no such motif'))])
    return files

def case_paramctl(out):
    """dmime's parameter control track (tests/trktest.c param): envelopes to two fxprobe effects in an audiopath's
    buffer, one object in reference time, one in music time (which the probe refuses), one not found; 125 bpm, so a
    tick is 6250 reference time units"""
    probe, buf = '5e1d2c3b-7a4f-4c61-9d2e-0f8a1b6c4d55', '11111111-2222-3333-4444-555566667701'
    files = {'pctl.aud': audiopath_config([(buf, 2, [(probe, None), (probe, None)])])}
    seg = Segment('8f6d1a10-1300-4000-8000-000000000001', 'pctl', 4 * BAR)
    seg.tempo([(0, 125.0)])
    seg.timesig([(0, 4, 4, 4)])
    seg.seq([(t, 200, 0, 0x90, 60, 100) for t in range(0, 4 * BAR, 768)])
    p0 = [(0, 1000, 0.25, 0.75, 2, 0), (1500, 4000, 0, 100, 4, 0), (5000, 5000, 3, 3, 1, 0), (6000, 9000, 10, 20, 0x10, 1),
          (9500, 12000, 1, 2, 8, 2)]
    p1 = [(100, 200, 5, 6, 1, 0), (3000, 3100, 7, 8, 2, 0)]
    objs = [('ref', 0, 0x6100, 0, probe, 0, [(0, 0, p0), (0, 3, p1), (0, 7, None)]),
            ('music', 0, 0x6100, 0, probe, 1, [(0, 2, [(0, 600, 1, 2, 2, 0)])]),
            ('ref', 0, 0x6100, 0, probe, 5, [(0, 1, [(0, 600, 1, 2, 2, 0)])])]
    seg.paramcontrol(objs)
    files['pctl.sgt'] = seg.build()
    bad = Segment('8f6d1a10-1300-4000-8000-000000000002', 'pctlbad', BAR)
    bad.paramcontrol([('1111aaaa-5b04-4b15-a542-ae282030117b', 0, 0x6100, 0, probe, 0, [(0, 0, [(0, 600, 1, 2, 2, 0)])])])
    files['pctlbad.sgt'] = bad.build()
    return files

def case_container(out):
    """dmloader's containers (tests/trktest.c container): embedded objects and references, aliases, the KEEP and
    NOLOADS flags, a segment with a container of its own whose segment trigger track finds its segment by GUID"""
    SEG = CLSID['segment']
    def seg(name, guid, note):
        g = Segment(guid, name, BAR)
        g.tempo([(0, 120.0)])
        g.seq([(t, 200, 0, 0x90, note, 100) for t in range(0, BAR, 768)])
        return g.build()
    files = {'trgA.sgt': seg('trgA', '8f6d1a10-1200-4000-8000-000000000003', 70)}
    inner = seg('inner', '8f6d1a10-1400-4000-8000-000000000001', 60)
    kept = seg('kept', '8f6d1a10-1400-4000-8000-000000000002', 62)
    files['box.con'] = container('8f6d1a10-1400-4000-8000-0000000000c1', 'box', [
        (SEG, 0, 'alias one', inner),
        (SEG, 1, None, kept),
        (SEG, 0, 'by file', objref(SEG, file='trgA.sgt')),
        (SEG, 0, None, objref(SEG, guid='8f6d1a10-1400-4000-8000-0000000000ff', name='missing'))])
    lazy = seg('lazy', '8f6d1a10-1400-4000-8000-000000000003', 64)
    files['lazy.con'] = container('8f6d1a10-1400-4000-8000-0000000000c2', 'lazy', [(SEG, 0, None, lazy)], flags=2)
    host = Segment('8f6d1a10-1400-4000-8000-000000000010', 'host', 2 * BAR)
    host.tempo([(0, 120.0)])
    host.seq([(0, 200, 0, 0x90, 50, 100)])
    hidden = seg('hidden', '8f6d1a10-1400-4000-8000-000000000011', 66)
    host.extra = [container(None, None, [(SEG, 0, None, hidden)])]
    host.segtrigger([(768, 768, 0x80, 0, objref(SEG, guid='8f6d1a10-1400-4000-8000-000000000011'))])
    files['host.sgt'] = host.build()
    return files

def case_script(out):
    """scripts (tests/scrtest.c): content in the script's container (loaded with the script or on demand, and
    downloaded), a script inside a script, errors reported with the script's file name"""
    SEG, SCR = CLSID['segment'], '810b5013-e88d-11d2-8bc1-00600893b1b6'
    def seg(name, guid, note):
        g = Segment(guid, name, BAR)
        g.tempo([(0, 120.0)])
        g.seq([(t, 200, 0, 0x90, note, 100) for t in range(0, BAR, 768)])
        return g.build()
    inner = script('8f6d1a10-1500-4000-8000-000000000020', 'inner', """
Dim Count
Sub Bump
    Count = Count + 1
End Sub
""")
    src = """' content
Dim Result
Dim Obj
Sub LoadOne
    Lazy.Load
End Sub
Sub LoadTwice
    Lazy.Load
    Lazy.Load
End Sub
Sub GetSeg
    Set Obj = Tune
End Sub
Sub SetSeg
    Tune = 5
End Sub
Sub IsSame
    If Obj Is Tune Then
        Result = 1
    Else
        Result = 2
    End If
End Sub
Sub CallInner
    Inner.Bump
    Inner.Bump
    Result = Inner.Count
End Sub
Sub LoadMissing
    Missing.Load
End Sub
"""
    items = [(SEG, 0, 'Tune', seg('tune', '8f6d1a10-1500-4000-8000-000000000001', 60)),
             (SEG, 0, 'Lazy', seg('lazy', '8f6d1a10-1500-4000-8000-000000000002', 62)),
             (SCR, 0, 'Inner', inner),
             (SEG, 0, 'Missing', objref(SEG, file='nothere.sgt'))]
    files = {}
    for f, fl in (('content0.spt', 0), ('content1.spt', 1), ('content3.spt', 3)):
        files[f] = script('8f6d1a10-1500-4000-8000-0000000000%02x' % (0x10 + fl), 'content', src,
                          items if not fl else items[:3], flags=fl)
    files['content1m.spt'] = script(None, 'content', src, items, flags=1)
    files['synerr.spt'] = script('8f6d1a10-1500-4000-8000-000000000030', 'synerr', "Dim A\nSub X\n  A = (1 + \nEnd Sub\n")
    files['rterr.spt'] = script('8f6d1a10-1500-4000-8000-000000000031', 'rterr', "Dim A\nSub X\n  A = 1\n  A = A \\ 0\nEnd Sub\nSub Y\n  X\nEnd Sub\n")
    files['nosrc.spt'] = script(None, None, None)
    files['vbs.spt'] = script(None, 'vbs', "Sub X\nEnd Sub\n", lang='VBScript')
    files['vbload.spt'] = script('8f6d1a10-1500-4000-8000-000000000032', 'vbload',
                                 "Dim N\nSub Go\n  For I = 1 To 300\n    Lazy.Load\n    N = N + 1\n  Next\nEnd Sub\n", items[1:2],
                                 lang='VBScript')
    files['nolang.spt'] = script(None, 'nolang', "Sub X\nEnd Sub\n", lang='NoSuchLanguage')
    return files

def case_scriptref(out):
    """scripts whose source is a reference to a text file (tests/scrtest.c ref): dmscript takes one with a class of
    GUID_NULL and neither an object GUID nor a name"""
    NUL, SCR = '00000000-0000-0000-0000-000000000000', '810b5013-e88d-11d2-8bc1-00600893b1b6'
    files = {}
    files['refsrc.txt'] = b"Dim V\r\nSub X\r\n  V = 7\r\nEnd Sub\r\n"
    files['refok.spt'] = script(None, 'refok', objref(NUL, file='refsrc.txt'))
    files['refname.spt'] = script(None, 'refname', objref(NUL, name='refsrc', file='refsrc.txt'))
    files['refguid.spt'] = script(None, 'refguid', objref(NUL, guid='8f6d1a10-1500-4000-8000-000000000040', file='refsrc.txt'))
    files['refclass.spt'] = script(None, 'refclass', objref(SCR, file='refsrc.txt'))
    files['refmiss.spt'] = script(None, 'refmiss', objref(NUL, file='nosuch.txt'))
    files['refnofile.spt'] = script(None, 'refnofile', objref(NUL))
    return files

def case_segpath(out):
    """a segment with its own audiopath configuration ('DMAP') (tests/playtest.c usepath), and one whose
    configuration fails to load"""
    g = Segment('8f6d1a10-1800-4000-8000-000000000001', 'segpath', 768 * 4)
    g.tempo([(0, 120.0)])
    g.seq([(0, 700, 0, 0x90, 60, 100), (768, 700, 0, 0x90, 64, 100)])
    g.extra = [audiopath_config([('186cc541-db29-11d3-9bd1-0080c7150a74', 2, [])])]
    files = {'segpath.sgt': g.build()}
    b = Segment('8f6d1a10-1800-4000-8000-000000000002', 'segpathbad', 768 * 4)
    b.extra = [RIFF('DMAP', chunk('guid', b'short'))]
    files['segpathbad.sgt'] = b.build()
    return files

def case_clocktracks(out):
    """tracks playing in clock time (tests/clocktest.c): a segment in clock time (DMUS_SEGIOF_CLOCKTIME, 2 s) and a
    segment in music time whose tracks are set to play in clock time (DMUS_TRACKCONFIG_PLAY_CLOCKTIME, 0x40), each
    with tempo, sequence (notes, a controller, a curve) and lyrics tracks; times in them are milliseconds"""
    class ClockSegment(Segment):
        cfg = 0x78
        def track(self, clsid, ckid, fcctype, data, group=1, position=0, extras=None):
            Segment.track(self, clsid, ckid, fcctype, data, group, position, extras or (self.cfg, 0))
    files = {}
    for name, flags in (('clockseg', 2), ('clockcfg', 0)):
        g = ClockSegment('8f6d1a10-1700-4000-8000-00000000000%d' % flags, name, 768 * 8, flags=flags)
        g.rtlength = 20000000 if flags & 2 else 0
        g.tempo([(0, 90.0), (1000, 150.0)])
        g.seq([(500, 300, 0, 0x90, 60, 100), (700, 0, 0, 0xb0, 7, 90), (1500, 100, 0, 0x90, 64, 80)],
              [(900, 200, 0, 3, 10, 0, 127)])
        g.lyrics([(0, 0, 800, 800, 'hello'), (0, 0, 1200, 1250, 'there')])
        if not flags & 2:           # and one sequence track left in music time, for comparison
            g.cfg = 0x38
            g.seq([(768, 100, 1, 0x90, 67, 70)])
        files[name + '.sgt'] = g.build()
    return files

def case_scripttrack(out):
    """segments with a script track (tests/scrtest.c track)"""
    SEG = CLSID['segment']
    def seg(name, guid, note):
        g = Segment(guid, name, BAR)
        g.seq([(t, 200, 0, 0x90, note, 100) for t in range(0, BAR, 768)])
        return g.build()
    src = """' the track's
Dim N
Sub One
    N = N + 1
    Trace "one"
End Sub
Sub Two
    Trace "two"
End Sub
Sub Boom
    N = N \\ 0
End Sub
Sub PlayIt
    Short.Play IsSecondary
    Trace "played"
End Sub
"""
    files = {'trk.spt': script('8f6d1a10-1700-4000-8000-000000000010', 'trk', src,
                               [(SEG, 0, 'Short', seg('short', '8f6d1a10-1700-4000-8000-000000000002', 64))], flags=3),
             'bad.spt': script('8f6d1a10-1700-4000-8000-000000000011', 'bad', "Dim A\nSub One\n  A = (1 + \nEnd Sub\n")}
    def tseg(guid, name, items, length=3 * BAR):
        g = Segment(guid, name, length)
        g.tempo([(0, 120.0)])
        g.scripttrack(items)
        return g.build()
    files['trk.sgt'] = tseg('8f6d1a10-1700-4000-8000-000000000001', 'trk', [
        (0, 0, 0, 'trk.spt', 'One'), (0, 768, 768, 'trk.spt', 'Two'), (1, 1536, 1536, 'trk.spt', 'One'),
        (2, 2304, 2304, 'trk.spt', 'Boom'), (4, 3072, 3072, 'trk.spt', 'Two'), (0, 3840, 3840, 'trk.spt', 'NoSuch'),
        (0, 4800, 4800, 'trk.spt', 'PlayIt'), (0, 6144, 5376, 'trk.spt', 'One'), (0, 5400, 5900, 'trk.spt', 'Two')])
    # (PlayIt not a second - the prepare time - after the routine called at its time: the transport thread would
    # reach the one as the realtime thread reaches the other, and either may come first, in dmime too)
    files['trkbad.sgt'] = tseg('8f6d1a10-1700-4000-8000-000000000003', 'trkbad', [(0, 0, 0, 'bad.spt', 'One')], BAR)
    files['noname.sgt'] = tseg('8f6d1a10-1700-4000-8000-000000000004', 'noname', [(0, 0, 0, 'trk.spt', None)], BAR)
    files['nohdr.sgt'] = tseg('8f6d1a10-1700-4000-8000-000000000005', 'nohdr', [(None, 0, 0, 'trk.spt', 'One')], BAR)
    files['noref.sgt'] = tseg('8f6d1a10-1700-4000-8000-000000000006', 'noref', [(0, 0, 0, None, 'One')], BAR)
    files['missing.sgt'] = tseg('8f6d1a10-1700-4000-8000-000000000007', 'missing', [(0, 0, 0, 'nothere.spt', 'One')], BAR)
    files['vbtrk.spt'] = script('8f6d1a10-1700-4000-8000-000000000012', 'vbtrk',
                                "Dim n\nn = 5\nTrace \"vb loaded\"\nSub Hello\n  n = n + 1\n  Trace \"vb hello \" & n\nEnd Sub\n",
                                lang='VBScript')
    files['trkvbs.sgt'] = tseg('8f6d1a10-1700-4000-8000-000000000009', 'trkvbs',
                               [(0, 0, 0, 'vbtrk.spt', 'Hello'), (0, 768, 768, 'vbtrk.spt', 'Hello')], BAR)
    files['empty.sgt'] = tseg('8f6d1a10-1700-4000-8000-000000000008', 'empty', [], BAR)
    return files

def case_scriptcycle(out):
    """scripts whose content, a segment with a script track, calls them (tests/scrtest.c cycle): of no known language and
    without source, which fail to load after their content, and one that loads"""
    def cyc(k, name, source, lang='AudioVBScript'):
        g = Segment('8f6d1a10-1900-4000-8000-00000000000%d' % k, name, BAR)
        g.tempo([(0, 120.0)])
        g.scripttrack([(0, 0, 0, name + '.spt', 'One')])
        return script('8f6d1a10-1900-4000-8000-00000000001%d' % k, name, source,
                      [(CLSID['segment'], 0, 'Short', g.build())], flags=1, lang=lang)
    src = 'Sub One\nEnd Sub\n'
    return {'cyc.spt': cyc(1, 'cyc', src, 'NoSuchLanguage'), 'cycnosrc.spt': cyc(2, 'cycnosrc', None),
            'cycok.spt': cyc(3, 'cycok', src)}

def case_scriptauto(out):
    """scripts driving segments, segment states, audiopaths and an audiopath configuration (tests/scrtest.c auto)"""
    SEG, CFG = CLSID['segment'], 'ee0b9ca0-a81e-11d3-9bd1-0080c7150a74'
    def seg(name, guid, note, bars=2):
        g = Segment(guid, name, bars * BAR)
        g.tempo([(0, 120.0)])
        g.timesig([(0, 4, 4, 4)])
        g.seq([(t, 200, 0, 0x90, note, 100) for t in range(0, bars * BAR, 768)])
        return g.build()
    src = """' automation
Dim SS
Dim SS2
Dim P
Dim R
Dim V
Sub PlayIt
    Set SS = Tune.Play
End Sub
Sub PlayAgain
    Set SS2 = Tune.Play(AtImmediate)
End Sub
Sub PlaySecondary
    Set SS2 = Short.Play(IsSecondary + AtBeat)
End Sub
Sub PlayControl
    Short.Play IsControl + AtMeasure
End Sub
Sub PlayAligned
    Set SS2 = Short.Play(IsSecondary + AlignToBar)
End Sub
Sub PlayQueued
    Set SS2 = Short.Play(AtFinish)
End Sub
Sub PlayNoCutoff
    Set SS2 = Tune.Play(NoCutoff + AtImmediate)
End Sub
Sub PlayFrom
    Set SS2 = Short.Play(AtImmediate, Nothing, Nothing, SS)
End Sub
Sub PlayTransition
    Set SS2 = Tune.Play(AtImmediate, Nothing, Short)
End Sub
Sub DoFill
    Set SS2 = Tune.Play(PlayFill)
End Sub
Sub DoEnd
    Tune.Stop PlayEnd
End Sub
Sub PlayBad
    Tune.Play IsSecondary + PlayFill
End Sub
Sub PlayBadPath
    Tune.Play 0, Tune
End Sub
Sub PlayBadFlags
    Tune.Play "x"
End Sub
Sub IsIt
    R = SS.IsPlaying
    V = SS2.IsPlaying()
End Sub
Sub StopState
    SS.Stop
End Sub
Sub StopStateNow
    SS2.Stop AtImmediate
End Sub
Sub StopSeg
    Tune.Stop
End Sub
Sub StopSegNow
    Tune.Stop AtImmediate
    Short.Stop AtImmediate
End Sub
Sub MakePath
    Set P = Cfg.Create
    P.SetVolume -600
    R = P.GetVolume
    P.SetVolume -20000, 100
    V = P.GetVolume
End Sub
Sub PathPlay
    Set SS = Tune.Play(AtImmediate, P)
End Sub
Sub Download
    Tune.DownloadSoundData
    Tune.DownloadSoundData P
    Tune.UnloadSoundData P
    Tune.UnloadSoundData
End Sub
Sub Recomp
    Tune.Recompose
End Sub
Sub Loads
    Tune.Load
    Cfg.Load
    Short.Load
End Sub
Sub NothingState
    Set SS = Nothing
    R = SS.IsPlaying
End Sub
Sub BadMethod
    Tune.Pause
End Sub
Sub CfgVolume
    Cfg.SetVolume 0
End Sub
"""
    items = [(SEG, 0, 'Tune', seg('tune', '8f6d1a10-1600-4000-8000-000000000001', 60, 16)),
             (SEG, 0, 'Short', seg('short', '8f6d1a10-1600-4000-8000-000000000002', 64, 8)),
             (CFG, 0, 'Cfg', audiopath_config([('11111111-2222-3333-4444-555566667711', 2, [])], guid='8f6d1a10-1600-4000-8000-000000000003', name='cfg'))]
    return {'auto.spt': script('8f6d1a10-1600-4000-8000-000000000010', 'auto', src, items, flags=3)}

def case_toolgraph(out):
    """a segment file's tool graph ('DMTG') with two tools of tests/testtool.c's class (tooltest filetool): one
    loading from a chunk ('tdat': transpose by 12) on PChannel 0 at index 0, one from a LIST form ('tlst': 5) on
    every PChannel appended"""
    tool = '8f6d1a10-7001-4000-8000-000000000001'
    def tolh(index, pchs, ckid, fcc):
        return chunk('tolh', guid_bytes(tool) + struct.pack('<iI', index, len(pchs)) + (ckid or b'\0\0\0\0') +
                     (fcc or b'\0\0\0\0') + b''.join(struct.pack('<I', p) for p in (pchs or [0])))
    a = RIFF('DMTL', tolh(0, [0], b'tdat', None), chunk('tdat', struct.pack('<i', 12)))
    b = RIFF('DMTL', tolh(-1, [], None, b'tlst'), LIST('tlst', chunk('bdat', struct.pack('<i', 5))))
    graph = RIFF('DMTG', chunk('guid', guid_bytes('8f6d1a10-7001-4000-8000-000000000002')),
                 chunk('vers', struct.pack('<II', 0x10000, 0)), unfo('file graph'), LIST('toll', a, b))
    seg = Segment('8f6d1a10-7001-4000-8000-000000000003', 'tgraph', 2 * BAR)
    seg.tempo([(0, 120.0)])
    seg.timesig([(0, 4, 4, 4)])
    seg.seq([(t, 200, (t // 384) % 3, 0x90, 60 + (t // 384) % 4, 100) for t in range(0, 2 * BAR, 384)])
    seg.extra = [graph]
    return {'tgraph.sgt': seg.build()}

def case_zombie(out):
    """two segments whose segment trigger tracks refer to each other by file (tests/segtest.c zombie): a cycle the
    loader's garbage collection breaks by zombieing both"""
    SEG = CLSID['segment']
    def seg(name, guid, other):
        g = Segment(guid, name, BAR)
        g.tempo([(0, 120.0)])
        g.seq([(0, 200, 0, 0x90, 60, 100)])
        g.segtrigger([(768, 768, 0x80, 0, objref(SEG, file=other))])
        return g.build()
    return {'zA.sgt': seg('zA', '8f6d1a10-1500-4000-8000-000000000001', 'zB.sgt'),
            'zB.sgt': seg('zB', '8f6d1a10-1500-4000-8000-000000000002', 'zA.sgt')}

def case_sound(out):
    """two segments to be heard, with nothing left to chance: one plays a style over chords, one a sequence with curves,
    each with a band half a bar in (what is
    due at the very start can be late in Microsoft's) of General MIDI instruments and one of sound.dls (tools/mkdls.py sound.dls whole; the last channel)"""
    st = Style('8f6d1a10-0000-4000-8000-0000000002f0', 'sound')
    mel = st.part('8f6d1a10-0001-4000-8000-0000000002f1', playmode=DMUS_PLAYMODE_NORMALCHORD)
    low = st.part('8f6d1a10-0001-4000-8000-0000000002f2', playmode=DMUS_PLAYMODE_PEDALPOINT)
    drm = st.part('8f6d1a10-0001-4000-8000-0000000002f3', playmode=DMUS_PLAYMODE_FIXED)
    for i in range(8): mel.note(i * 2, 0xffffffff, 300, music_value(5, i % 4, 0), vel=70 + 6 * i)
    for i in range(2): low.note(i * 8, 0xffffffff, 1400, music_value(3, 0, 0), vel=100)
    mel.curve(0, 0xffffffff, BAR, 0, 127, 60, etype=4, cc=11)
    for i, k in enumerate((36, 42, 38, 42)): drm.note(i * 4, 0xffffffff, 100, k, vel=100)
    pt = st.pattern('main', groove=(1, 100))
    for part, ch in ((mel, 0), (low, 1), (drm, 9)): pt.partref(part, pchannel=ch)
    insts = [(0, 0, 100, 40, None), (1, 33, 110, 64, None), (2, 48, 90, 90, None), (9, 0x80000000, 100, 64, None),
             (3, 0, 90, 64, 'sound.dls')]
    bands = [(BAR // 2, band('8f6d1a10-0005-4000-8000-0000000002f4', 'sound', insts, gm=True))]
    a = Segment('8f6d1a10-1000-4000-8000-0000000002f5', 'sndstyle', 5 * BAR)
    a.style([(0, 'sound.sty', st.guid, st.name)])
    a.chords(0x00ab5ab5, [chord(0, 0, 0, 'C', 0), chord(BAR, 1, 0, 'F', 5), chord(2 * BAR, 2, 0, 'G7', 7, DOM7),
                          chord(3 * BAR, 3, 0, 'Am', 9, MINOR), chord(4 * BAR, 4, 0, 'C', 0)])
    b = Segment('8f6d1a10-1000-4000-8000-0000000002f6', 'sndseq', 5 * BAR)
    ev = []
    for bar in range(4):
        t = (bar + 1) * BAR
        for i in range(4): ev.append((t + i * 768, 600, (0, 1, 2, 3)[bar], 0x90, 60 + (0, 4, 7, 12)[i], 100))
        ev.append((t, 100, 9, 0x90, 36, 100))
    # (volume on the first bar with notes, pan on the second, the bend on the third)
    b.seq(ev, curves=[(BAR, BAR, 0, 4, 7, 127, 40), (2 * BAR, BAR, 1, 4, 10, 0, 127), (3 * BAR, BAR, 2, 3, 0, 0x2000, 0x3fff)])
    for g in (a, b): g.tempo([(0, 120.0)]); g.timesig([(0, 4, 4, 4)]); g.bands(bands)
    return {'sound.sty': st.build(), 'sndstyle.sgt': a.build(), 'sndseq.sgt': b.build()}

CASES = {'sound': case_sound, 'zombie': case_zombie, 'toolgraph': case_toolgraph, 'segpath': case_segpath, 'clocktracks': case_clocktracks, 'scripttrack': case_scripttrack, 'scriptref': case_scriptref, 'scriptauto': case_scriptauto, 'scriptcycle': case_scriptcycle, 'script': case_script, 'container': case_container, 'paramctl': case_paramctl, 'compose2': case_compose2, 'tracks': case_tracks, 'regen': case_regen, 'align': case_align, 'pattrack': case_pattrack, 'compose': case_compose, 'pattern': case_pattern, 'patmark': lambda o: case_pattern(o, 14, [1, 3, 2, 1, 0, 3]),
         'wavemute': case_wavemute, 'seqmute': case_seqmute, 'comstyle': case_comstyle, 'loop': case_loop, 'markers': case_markers, 'dx7': case_dx7, 'twostyles': case_twostyles, 'twots': case_twots, 'mute': case_mute, 'long': case_long,
'basic': case_basic, 'params': case_params, 'mix1': lambda o: case_mix(o, 1), 'mix2': lambda o: case_mix(o, 2),
         'mix3': lambda o: case_mix(o, 3)}

if __name__ == '__main__':
    outdir = sys.argv[1]
    os.makedirs(outdir, exist_ok=True)
    for name in sys.argv[2:] or CASES:
        for f, data in CASES[name](outdir).items():
            open(os.path.join(outdir, f), 'wb').write(data)
        print(name)
