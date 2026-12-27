#!/usr/bin/env python3
"""Ground truth for tests/test_eax.c: ALchemy 2.4.2.1's EAX 2.0 / 3.0 listener setters and conversions, source
conversions and voice low-pass coefficient, run in the emulator (eaxemu.py).
   gen_eax_gt.py <out.bin> [listener sequences per version] [source cases per version] [coefficients]
Records: u32 type, n, 0, then
  2 / 3 (EAX 2 / 3 listener): n x {u32 id, u32 ok, payload[0x70]}, the listener block (0xc0), the properties (0x60)
  12 / 13 (EAX 2 / 3 source): listener block (0xc0), buffer block (0x50), {f x, cone factor, u32 inside,
        outside, i32 outside volume, f distance factor, rolloff}, f gains[4]
  11 (EAX 1 source): {f reverb mix, distance, minimum distance, distance factor, rolloff, gain by distance, by cone},
        f direct, send
  20: {f gain, f/fs, i32 Q15 coefficient}"""
import os, sys, struct, random, math
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from emu import Emu, dll_path
from eaxemu import Eax

I = lambda lo, hi: ('i', lo, hi)
F = lambda lo, hi: ('f', lo, hi)
U = lambda lo, hi: ('u', lo, hi)
# listener properties, by id (1 = all of them, as the struct)
EAX3L = [None, None, U(0, 25), F(1, 100), F(0, 1), I(-10000, 0), I(-10000, 0), I(-10000, 0), F(0.1, 20), F(0.1, 2),
         F(0.1, 2), I(-10000, 1000), F(0, 0.3), 'vec', I(-10000, 2000), F(0, 0.1), 'vec', F(0.075, 0.25), F(0, 1),
         F(0.04, 4), F(0, 1), F(-100, 0), F(1000, 20000), F(20, 1000), F(0, 10), U(0, 0xff)]
EAX3_ALL = [EAX3L[i] for i in (2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12)] + ['vec3'] + [EAX3L[i] for i in (14, 15)] + ['vec3'] + \
           [EAX3L[i] for i in range(17, 26)]
EAX2L = [None, None, I(-10000, 0), I(-10000, 0), F(0, 10), F(0.1, 20), F(0.1, 2), I(-10000, 1000), F(0, 0.3),
         I(-10000, 2000), F(0, 0.1), U(0, 25), F(1, 100), F(0, 1), F(-100, 0), U(0, 0xff)]
EAX2_ALL = EAX2L[2:]
EAX2B = [I(-10000, 1000), I(-10000, 0), I(-10000, 1000), I(-10000, 0), F(0, 10), I(-10000, 0), F(0, 1), I(-10000, 0),
         F(0, 1), F(0, 10), I(-10000, 0), F(0, 10), U(0, 7)]
EAX3B = [I(-10000, 1000), I(-10000, 0), I(-10000, 1000), I(-10000, 0), I(-10000, 0), F(0, 1), I(-10000, 0), F(0, 1),
         F(0, 10), F(0, 10), I(-10000, 0), F(0, 1), I(-10000, 0), F(0, 10), F(0, 10), F(0, 10), F(0, 10), U(0, 7)]

def value(rnd, t, valid=True):
    k, lo, hi = t
    r = rnd.random()
    if valid or r < 0.6:
        v = lo if r < 0.08 else hi if r < 0.16 else rnd.uniform(lo, hi)
    else:
        span = (hi - lo) or 1
        if k == 'f':
            v = (lo - rnd.uniform(0, span) - 1e-3) if r < 0.8 else (hi + rnd.uniform(0, span) + 1e-3)
            if r > 0.97: v = float('nan')
        else:   # (whole numbers outside the range, not rounded back into it)
            v = lo - rnd.randint(1, max(1, int(span))) if r < 0.8 else hi + rnd.randint(1, max(1, int(span)))
    if k == 'f': return struct.pack('<f', v)
    v = int(round(v))
    return struct.pack('<i' if k == 'i' else '<I', v & 0xffffffff if k == 'u' else v)

def vec(rnd):
    if rnd.random() < 0.15: return struct.pack('<3f', 0, 0, 0)
    v = [rnd.uniform(-1, 1) for _ in range(3)]
    s = rnd.choice([0.0, 0.5, 1.0, rnd.uniform(0, 1.5)]) / (math.sqrt(sum(a * a for a in v)) or 1)
    return struct.pack('<3f', *[a * s for a in v])

def payload(rnd, ver, pid, valid):
    table = EAX3L if ver == 3 else EAX2L
    if pid == 1:
        return b''.join(vec(rnd) if t == 'vec3' else value(rnd, t, valid or rnd.random() < 0.9)
                        for t in (EAX3_ALL if ver == 3 else EAX2_ALL))
    if pid >= len(table) or pid == 0: return struct.pack('<I', rnd.getrandbits(32))
    t = table[pid]
    return vec(rnd) if t == 'vec' else value(rnd, t, valid)

def listener_seq(rnd, x, ver):
    x.reset(ver, rnd.randrange(26) if ver == 3 else None)
    ops = []
    n = rnd.randint(1, 16)
    top = len(EAX3L if ver == 3 else EAX2L)
    for _ in range(n):
        pid = rnd.randrange(1, top) if rnd.random() < 0.95 else rnd.choice([0, top, top + 3])
        p = payload(rnd, ver, pid, rnd.random() < 0.85)
        ok = x.set(ver, pid, p)
        ops.append((pid, int(ok), p))
    st, props = x.apply(ver)
    return ops, st, props

def main():
    out = sys.argv[1]
    nl = int(sys.argv[2]) if len(sys.argv) > 2 else 400
    ns = int(sys.argv[3]) if len(sys.argv) > 3 else 1500
    nc = int(sys.argv[4]) if len(sys.argv) > 4 else 3000
    dll = dll_path()
    rnd = random.Random(1)
    with open(out, 'wb') as fo:
        for ver in (3, 2):
            for i in range(nl):
                x = Eax(Emu(dll))
                ops, st, props = listener_seq(rnd, x, ver)
                fo.write(struct.pack('<3I', ver, len(ops), 0))
                for pid, ok, p in ops: fo.write(struct.pack('<2I', pid, ok) + p.ljust(0x70, b'\0'))
                fo.write(st + props)
        for ver in (3, 2):
            x = Eax(Emu(dll))
            for i in range(ns):
                if i % 25 == 0: _, st, _ = listener_seq(rnd, x, ver)
                fields = EAX3B if ver == 3 else EAX2B
                buf = b''.join(value(rnd, t) for t in fields).ljust(0x50, b'\0')
                inner = rnd.randrange(361); outer = rnd.randrange(inner, 361)
                geom = (rnd.choice([0.0, rnd.uniform(0, 2), rnd.uniform(0, 50)]), rnd.choice([0.0, 1.0, rnd.uniform(0, 1)]),
                        inner, outer, rnd.randint(-10000, 0), rnd.choice([1.0, rnd.uniform(0.1, 5)]),
                        rnd.choice([0.0, 1.0, rnd.uniform(0, 10)]))
                geom = tuple(struct.unpack('<f', struct.pack('<f', v))[0] if isinstance(v, float) else v for v in geom)
                g = x.source(ver, st, buf, geom)
                fo.write(struct.pack('<3I', 10 + ver, 0, 0) + st + buf + struct.pack('<2f2Ii2f', *geom) + g)
        x = Eax(Emu(dll))
        for i in range(nc):
            g = rnd.choice([0.0, 1.0, rnd.uniform(0, 1), rnd.uniform(0, 0.01)])
            r = rnd.choice([0.0, 0.5, rnd.uniform(0, 0.5), rnd.uniform(0.4, 0.7)])
            g, r = (struct.unpack('<f', struct.pack('<f', v))[0] for v in (g, r))
            fo.write(struct.pack('<3I', 20, 0, 0) + struct.pack('<2fi', g, r, x.lp_coef(g, r)))
        for i in range(ns):
            if i % 200 == 0: x = Eax(Emu(dll))
            c = (rnd.choice([-1.0, -1.0, rnd.uniform(0, 1), 0.0, 1.0]), rnd.uniform(0, 300), rnd.choice([1.0, rnd.uniform(0.1, 50)]),
                 rnd.choice([1.0, rnd.uniform(0.01, 3)]), rnd.choice([1.0, rnd.uniform(0, 10)]), rnd.random(), rnd.random())
            p = struct.pack('<7f', *c)
            fo.write(struct.pack('<3I', 11, 0, 0) + p + x.source1(*struct.unpack('<7f', p)))
    print('written', out)

main()
