#!/usr/bin/env python3
"""Ground truth for tests/test_alrv_params.c: ALchemy 2.4.2.1's EAX 1.0 -> reverb property conversion
(fn 0x1004a050) and parameter computation (CHRvbParamUpdate, fn 0x10060c50, at 48 kHz) in the emulator.
   gen_params_gt.py <out.bin> [count] [pan]
Records (packed): int32 env (-1: a random property block), float volume, decay, damping, the property block
(0x60 bytes) and the parameter block (0x15c).  'pan': every record a random property block with panning."""
import os, sys, struct, random
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from emu import Emu, dll_path
from rvemu import Reverb

def rand_props(rnd, base):
    """a random property block in the engine's units (base: the environment's, for the fields left alone)"""
    v = list(struct.unpack('<23f', base[:0x5c]))
    U = rnd.uniform
    decay = U(0.1, 20.0)
    v[1:11] = [U(0, 1), U(0, 1), U(0, 1), U(0, 1), U(0, 1), decay, decay * U(0.1, 2.0), decay * U(0.1, 2.0),
               U(0, 3.16), U(0, 0.3)]
    v[13:15] = [U(0, 10.0), U(0, 0.1)]
    v[17:23] = [U(0.075, 0.25), U(0, 1), U(0.04, 4.0), U(0, 1), U(1000, 20000), U(20, 1000)]
    return v

def main():
    out = sys.argv[1]; count = int(sys.argv[2]) if len(sys.argv) > 2 else 400; pan = 'pan' in sys.argv[3:]
    dll = dll_path()
    rnd = random.Random(2 if pan else 1)
    with open(out, 'wb') as fo:
        for i in range(count):
            e = Emu(dll); r = Reverb(e, 48000)
            if not pan and i % 3 != 2:     # two in three: an EAX 1.0 listener
                env = rnd.randrange(26) if i >= 26 else i
                vol, decay, damp = rnd.choice([0.0, 1.0, rnd.uniform(0, 1)]), rnd.uniform(0.1, 20.0), rnd.uniform(0, 2.0)
                r.eax1(env, vol, decay, damp)
            else:
                env, vol, decay, damp = -1, 0.0, 0.0, 0.0
                v = rand_props(rnd, r.eax1(rnd.randrange(26), 0.5, 1.49, 1.0))
                if pan or rnd.random() < 0.5:
                    v[11:13] = [rnd.uniform(-180, 180), rnd.choice([0.0, 1.0, rnd.uniform(0, 1)])]
                    v[15:17] = [rnd.uniform(-180, 180), rnd.choice([0.0, 1.0, rnd.uniform(0, 1)])]
                r.set_props(struct.unpack('<23I', struct.pack('<23f', *v)))
            r.process([0.0] * 128)
            if r.params is None: raise RuntimeError('record %d: no parameters computed' % i)
            fo.write(struct.pack('<i3f', env, vol, decay, damp) + r.props[:0x5c] + b'\0\0\0\0' + r.params)
    print('%d records written to %s' % (count, out))

if __name__ == '__main__':
    main()
