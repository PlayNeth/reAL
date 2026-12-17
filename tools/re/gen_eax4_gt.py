#!/usr/bin/env python3
"""Ground truth for tests/test_eax4.c: ALchemy 2.4.2.1's EAX 4.0 context and source property handlers (the
whole request path, 0x10028260 / 0x10027400) on random get / set sequences, and the source conversion
(0x1004e7e0) on random states, in the emulator (eaxemu.Eax4).
   gen_eax4_gt.py <out.bin> [sequences] [conversions]
Records: u32 kind, then
  0: reset (the context's and the source's defaults)
  1 / 2 (context / source op): u32 flags (1 get, 2 set), id, len, payload[256], u32 ok, u32 length handed back,
        the data after the call[256], the context block (0x24), the source block (0xfc)
  3 (conversion): context block (0x24), source block (0xfc), 4 x {u32 slot flags, effect type, f decay,
        HF ratio, air absorption HF, HF reference, room roll-off, u32 reverb flags}, {f x, cone factor,
        u32 inside, outside, i32 outside volume, f distance factor, rolloff, doppler factor}, f gains[10]"""
import os, sys, struct, random
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from emu import Emu, dll_path
from eaxemu import Eax4

def f32(v): return struct.pack('<f', v)
def i32(v): return struct.pack('<i', int(v))

def num(rnd, kind, lo, hi, valid):
    r = rnd.random()
    if valid: v = lo if r < 0.1 else hi if r < 0.2 else rnd.uniform(lo, hi)
    else:
        span = (hi - lo) or 1
        if kind == 'f':
            v = lo - rnd.uniform(1e-3, span) if r < 0.45 else hi + rnd.uniform(1e-3, span) if r < 0.9 else float('nan')
        else:   # (whole numbers outside the range, not rounded back into it)
            v = lo - rnd.randint(1, max(1, int(span))) if r < 0.5 else hi + rnd.randint(1, max(1, int(span)))
    if kind == 'f': return f32(v)
    return i32(round(v))

SRC = [None, None, None, None, None, ('i', -10000, 1000), ('i', -10000, 0), ('i', -10000, 1000), ('i', -10000, 0),
       ('i', -10000, 0), ('f', 0, 1), ('i', -10000, 0), ('f', 0, 1), ('f', 0, 10), ('f', 0, 10), ('i', -10000, 0),
       ('f', 0, 1), ('i', -10000, 0), ('f', 0, 10), ('f', 0, 10), ('f', 0, 10), ('f', 0, 10)]
SEND = {0x17: [('i', -10000, 1000), ('i', -10000, 0)],
        0x18: [('i', -10000, 1000), ('i', -10000, 0), ('i', -10000, 0), ('f', 0, 1), ('f', 0, 10), ('f', 0, 10),
               ('i', -10000, 0), ('f', 0, 1)],
        0x19: [('i', -10000, 0), ('f', 0, 1), ('f', 0, 10), ('f', 0, 10)],
        0x1a: [('i', -10000, 0), ('f', 0, 1)]}

def guid(rnd, x, ctx=False):
    r = rnd.random()
    if r < 0.15: return bytes(16)
    if r < 0.25: return x.primary()
    if r < 0.9: return x.guid(rnd.randrange(4))
    return bytes(rnd.getrandbits(8) for _ in range(16))

def src_payload(rnd, x, pid, valid):
    if pid == 1: return b''.join(num(rnd, *SRC[i], valid or rnd.random() < 0.9) for i in range(5, 22)) + \
        struct.pack('<I', rnd.choice([0, 7, rnd.randrange(8), 8]))
    if pid == 2: return num(rnd, 'i', -10000, 0, valid) + num(rnd, 'f', 0, 1, valid)
    if pid == 3: return num(rnd, 'i', -10000, 0, valid) + num(rnd, 'f', 0, 1, valid) + num(rnd, 'f', 0, 10, valid) + num(rnd, 'f', 0, 10, valid)
    if pid == 4: return num(rnd, 'i', -10000, 0, valid) + num(rnd, 'f', 0, 1, valid)
    if 5 <= pid <= 21: return num(rnd, *SRC[pid], valid)
    if pid == 22: return struct.pack('<I', rnd.choice([0, 7, rnd.randrange(8), 8, 0x80]))
    if pid in SEND:
        n = rnd.choice([1, 1, 2, 4, 5])
        return b''.join(guid(rnd, x) + b''.join(num(rnd, *t, valid or rnd.random() < 0.9) for t in SEND[pid]) for _ in range(n))
    if pid == 0x1b: return b''.join(guid(rnd, x) for _ in range(rnd.choice([1, 2, 2, 3])))
    return struct.pack('<I', rnd.getrandbits(32))

def ctx_payload(rnd, x, pid, valid):
    df = lambda: f32(rnd.choice([1.0, rnd.uniform(0.01, 10), 0.0, -1.0, float('inf')]) if not valid else rnd.uniform(0.01, 10))
    if pid == 1: return guid(rnd, x) + df() + num(rnd, 'f', -100, 0, valid) + num(rnd, 'f', 1000, 20000, valid)
    if pid == 2: return guid(rnd, x)
    if pid == 3: return df()
    if pid == 4: return num(rnd, 'f', -100, 0, valid)
    if pid == 5: return num(rnd, 'f', 1000, 20000, valid)
    return struct.pack('<I', rnd.getrandbits(32))

def op_record(rnd, x):
    kind = 1 if rnd.random() < 0.23 else 2
    get = rnd.random() < 0.2
    if kind == 1: pid = rnd.choice([0, 1, 1, 2, 2, 3, 4, 5, 6, 6, 7])
    else: pid = rnd.choice(list(range(0, 0x1c)) + [0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c])
    if rnd.random() < 0.05: pid |= 0x80000000
    p = (ctx_payload if kind == 1 else src_payload)(rnd, x, pid & 0x7fffffff, rnd.random() < 0.8)
    length = len(p) if rnd.random() < 0.85 else rnd.choice([0, 4, max(0, len(p) - 4), len(p) + 8, 256])
    if get: p = bytes(rnd.getrandbits(8) for _ in range(min(len(p), 64)))
    flags = 1 if get else 2
    ok, ret, out = x.op(kind, flags, pid, p, length)
    c, s = x.state()
    return struct.pack('<4I', kind, flags, pid, length) + p.ljust(256, b'\0')[:256] + struct.pack('<2I', int(ok), ret) + out[:256] + c + s

def conversion(rnd, x):
    c = bytearray(x.state()[0]); s = bytearray(x.state()[1])
    # context: primary slot, distance factor, air absorption, HF reference
    c[0:16] = rnd.choice([bytes(16)] + [x.guid(i) for i in range(4)] * 2)
    c[16:28] = struct.pack('<3f', rnd.choice([1.0, rnd.uniform(0.1, 5)]), rnd.uniform(-100, 0), rnd.uniform(1000, 20000))
    # source properties, sends, active slots
    p = b''.join(num(rnd, *SRC[i], True) for i in range(5, 22)) + struct.pack('<I', rnd.randrange(8))
    s[0:0x48] = p
    for i in range(4):
        s[0x48 + 0x20 * i:0x68 + 0x20 * i] = b''.join(num(rnd, *t, True) for t in SEND[0x18])
    s[0xc8:0xe8] = b''.join(rnd.choice([bytes(16), x.primary()] + [x.guid(i) for i in range(4)]) for _ in range(2))
    slots = []
    for i in range(4):
        typ = rnd.choice([0, 10, 10, 10, 3, 5])
        slots.append((rnd.choice([0, 1, 1]), typ, rnd.uniform(0.1, 20), rnd.uniform(0.1, 2), rnd.uniform(-100, 0),
                      rnd.uniform(1000, 20000), rnd.uniform(0, 10), rnd.choice([0x3f, 0x1f, 0x20, rnd.randrange(256)])))
    slots = [tuple(struct.unpack('<f', f32(v))[0] if isinstance(v, float) else v for v in sl) for sl in slots]
    inner = rnd.randrange(361); outer = rnd.randrange(inner, 361)
    geom = (rnd.choice([0.0, rnd.uniform(0, 2), rnd.uniform(0, 50)]), rnd.choice([0.0, 1.0, rnd.uniform(0, 1)]), inner, outer,
            rnd.randint(-10000, 0), rnd.choice([1.0, rnd.uniform(0.1, 5)]), rnd.choice([0.0, 1.0, rnd.uniform(0, 10)]))
    geom = tuple(struct.unpack('<f', f32(v))[0] if isinstance(v, float) else v for v in geom)
    dop = struct.unpack('<f', f32(rnd.choice([1.0, rnd.uniform(0, 10)])))[0]
    g = x.gains(bytes(c), bytes(s), slots, geom, dop)
    return struct.pack('<I', 3) + bytes(c) + bytes(s) + b''.join(struct.pack('<2I5fI', *sl) for sl in slots) + \
        struct.pack('<2f2Ii3f', *geom, dop) + g

def main():
    out = sys.argv[1]
    nseq = int(sys.argv[2]) if len(sys.argv) > 2 else 60
    nconv = int(sys.argv[3]) if len(sys.argv) > 3 else 3000
    dll = dll_path()
    rnd = random.Random(5)
    with open(out, 'wb') as fo:
        for i in range(nseq):
            x = Eax4(Emu(dll))
            fo.write(struct.pack('<I', 0))
            for _ in range(130): fo.write(op_record(rnd, x))
        for i in range(nconv):
            if i % 100 == 0: x = Eax4(Emu(dll))
            fo.write(conversion(rnd, x))
    print('written', out)

if __name__ == '__main__':
    main()
