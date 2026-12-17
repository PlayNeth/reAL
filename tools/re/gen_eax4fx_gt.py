#!/usr/bin/env python3
"""Ground truth for tests/test_eax4.c (its second file): ALchemy 2.4.2.1's EAX 4 effect properties other than
the reverb, through the FX slot handler (0x10028540) in the emulator, on random get / set sequences.
   gen_eax4fx_gt.py <out.bin> [ops per effect]
Records (216 bytes): u32 type, flags (1 get, 2 set), id, len, payload[64], u32 ok, the effect's properties
after the op [64], u32 the length handed back, the data after the call [64] (a Get's answer).  type 0xff: start of a sequence, id = the effect type, ok = 1 and payload = the effect's properties as
loaded (its EAX 4 defaults)."""
import os, sys, struct, random
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from emu import Emu, dll_path
from eaxemu import Eax
from fxemu import Fx
from gen_fx_gt import SPEC

TYPES = {1: 'agc', 2: 'autowah', 3: 'chorus', 4: 'distortion', 5: 'echo', 6: 'eq', 7: 'flanger', 8: 'fshift',
         9: 'pshift', 11: 'ringmod', 12: 'vmorph'}

def word(rnd, f, valid):
    k, lo, hi, d = f
    r = rnd.random()
    if valid:
        v = lo if r < 0.1 else hi if r < 0.2 else d if r < 0.3 else rnd.uniform(lo, hi)
        if k != 'f': v = int(round(v))
    else:
        span = (hi - lo) or 1
        if k == 'f':
            v = lo - rnd.uniform(1e-3, span) if r < 0.4 else hi + rnd.uniform(1e-3, span) if r < 0.8 else \
                float('nan') if r < 0.9 else -0.0
        else:   # (whole numbers outside the range, not rounded back into it)
            v = lo - rnd.randint(1, max(1, int(span))) if r < 0.4 else hi + rnd.randint(1, max(1, int(span))) \
                if r < 0.8 else rnd.getrandbits(32) if r < 0.9 else -1
    if k == 'f': return struct.pack('<f', v)
    return struct.pack('<I', int(v) & 0xffffffff)

def main():
    out = sys.argv[1]; nops = int(sys.argv[2]) if len(sys.argv) > 2 else 720
    dll = dll_path()
    rnd = random.Random(4)
    with open(out, 'wb') as fo:
        for t, name in TYPES.items():
            spec = SPEC[name][0]; n = len(spec)
            for seq in range(nops // 60):
                e = Emu(dll); x = Eax(e); f = Fx(e, name, 48000)
                x.load(f.o)
                props = lambda: e.rbytes(f.o + 8 + f.props, 4 * n).ljust(64, b'\0')
                fo.write(struct.pack('<4I', 0xff, 0, t, 0) + props() + struct.pack('<I', 1) + bytes(64) + bytes(68))
                for _ in range(60):
                    get = rnd.random() < 0.2
                    pid = rnd.choice([1] * 2 + list(range(2, 2 + n)) * 2 + [0, 2 + n, 0x40])
                    if rnd.random() < 0.05: pid |= 0x80000000
                    base = pid & 0x7fffffff
                    if base == 1: data = b''.join(word(rnd, s, rnd.random() < 0.93) for s in spec); need = 4 * n
                    elif 2 <= base < 2 + n: data = word(rnd, spec[base - 2], rnd.random() < 0.75); need = 4
                    else: data = struct.pack('<I', rnd.getrandbits(32)); need = 4
                    length = need if rnd.random() < 0.9 else rnd.choice([0, need - 4 if need > 4 else 0, need + 4, 64])
                    ok, ret, back = x.slot_op(1 if get else 2, pid, data, length)
                    fo.write(struct.pack('<4I', t, 1 if get else 2, pid, length) + data.ljust(64, b'\0')[:64] +
                             struct.pack('<I', int(ok)) + props() + struct.pack('<I', ret) + back[:64])
    print('written', out)

if __name__ == '__main__':
    main()
