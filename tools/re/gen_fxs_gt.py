#!/usr/bin/env python3
"""Ground truth for tests/test_fx.c's slots: ALchemy 2.4.2.1's EAX 4 effects (fxemu.py) set before their first sound, while
it plays, after it has stopped and as another one starts.
   gen_fxs_gt.py <effect> <out.bin> [seed]
Records: 0 rate | 1 props[16] | 2 n in[n] outL[n] outR[n] | 3 state (3: sounds are sent to the slot, 2: none are; one is
stopped to begin with).  A stopped effect's blocks are its tail, in full."""
import os, sys, struct, random
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from emu import Emu, dll_path
from fxemu import Fx
from gen_fx_gt import SPEC, word, rand_value

def main():
    name, out = sys.argv[1], sys.argv[2]
    random.seed(int(sys.argv[3]) if len(sys.argv) > 3 else 5)
    spec = SPEC[name][0]
    n = len(spec)
    dll = dll_path()
    with open(out, 'wb') as fo:
        for case in range(8):
            rate = 48000 if case & 1 else 44100
            fx = Fx(Emu(dll), name, rate, started=False)
            fo.write(struct.pack('<II', 0, rate))
            w = [word(s, s[3]) for s in spec]
            def apply(mask):
                fx.set(w, mask)
                fo.write(struct.pack('<I', 1) + struct.pack('<16I', *(w + [0] * (16 - n))))
            def change():       # some properties to other values, as a slot's Sets
                mask = 0
                for i in random.sample(range(n), random.randint(1, min(3, n))):
                    v = word(spec[i], rand_value(spec[i]))
                    if v != w[i]: w[i] = v; mask |= 1 << i
                if mask: apply(mask)
            def block(loud):
                m = random.choice([64, 256, 480, 1024])
                L = [random.random() * 0.5 - 0.25 if loud else 0.0 for _ in range(m)]
                L = list(struct.unpack('<%df' % m, struct.pack('<%df' % m, *L)))
                l, r = fx.process(L)
                fo.write(struct.pack('<II', 2, m) + struct.pack('<%df' % m, *L) + struct.pack('<%df' % m, *l) + struct.pack('<%df' % m, *r))
            def state(s):
                fx.set_state(s)
                fo.write(struct.pack('<II', 3, s))
            apply((1 << n) - 1)                         # (its defaults, as LOADEFFECT)
            for _ in range(case % 4): change()
            for sound in range(3):
                state(3)
                for b in range(6):
                    if b and random.random() < 0.3: change()
                    block(True)
                state(2)
                if fx.tail() > 0 and sound != 1:        # (the second sound's is cut short by the third one)
                    if random.random() < 0.5: change()
                    left = fx.tail()
                    if left > 30000: break
                    while fx.tail() > 0: block(False)
                elif fx.tail() > 0: block(False)
                for _ in range(random.randint(0, 2)): change()
    print('%s: written %s' % (name, out))

if __name__ == '__main__':
    main()
