#!/usr/bin/env python3
"""Ground truth for tests/test_fx.c: ALchemy 2.4.2.1's EAX 4 effect DSP run in the emulator (fxemu.py), with
random valid properties changed between random-length blocks of noise and tones.
   gen_fx_gt.py <effect> <out.bin> [seed]
Records (little-endian): 0 rate | 1 props[16] (the effect's values in EAX order, then for effects whose test
applies them by mask, the mask) | 2 n L[n] R[n] outL[n] outR[n]."""
import os, sys, struct, random, math
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from emu import Emu, dll_path
from fxemu import Fx

F = lambda lo, hi, d: ('f', lo, hi, d)
I = lambda lo, hi, d: ('i', lo, hi, d)
U = lambda lo, hi, d: ('u', lo, hi, d)
SPEC = {   # the SDK ranges, and ALchemy's defaults (the SDK's but the flanger delay, 0.0002 s); masked: the test
           # applies the properties by the mask in p[n]
    'agc': ([U(0, 1, 1)], False),
    'autowah': ([F(0.0001, 1, 0.06), F(0.0001, 1, 0.06), I(600, 6000, 6000), I(-9000, 9000, 2100)], True),
    'chorus': ([U(0, 1, 1), I(-180, 180, 90), F(0, 10, 1.1), F(0, 1, 0.1), F(-1, 1, 0.25), F(0, 0.016, 0.016)], True),
    'distortion': ([F(0, 1, 0.2), I(-6000, 0, -2600), F(80, 24000, 8000), F(80, 24000, 3600), F(80, 24000, 3600)], False),
    'echo': ([F(0, 0.207, 0.1), F(0, 0.404, 0.1), F(0, 0.99, 0.5), F(0, 1, 0.5), F(-1, 1, -1.0)], True),
    'eq': ([I(-1800, 1800, 0), F(50, 800, 200), I(-1800, 1800, 0), F(200, 3000, 500), F(0.01, 1, 1),
            I(-1800, 1800, 0), F(1000, 8000, 3000), F(0.01, 1, 1), I(-1800, 1800, 0), F(4000, 16000, 6000)], True),
    'flanger': ([U(0, 1, 1), I(-180, 180, 0), F(0, 10, 0.27), F(0, 1, 1.0), F(-1, 1, -0.5), F(0, 0.004, 0.0002)], True),
    'fshift': ([F(0, 24000, 0), U(0, 2, 0), U(0, 2, 0)], False),
    'pshift': ([I(-12, 12, 12), I(-50, 50, 0)], True),
    'ringmod': ([F(0, 8000, 440), F(0, 24000, 800), U(0, 2, 0)], False),
    'vmorph': ([U(0, 29, 0), I(-24, 24, 0), U(0, 29, 10), I(-24, 24, 0), U(0, 2, 0), F(0, 10, 1.41)], True),
}

def word(f, v):
    if f[0] == 'f': return struct.unpack('<I', struct.pack('<f', v))[0]
    return int(v) & 0xffffffff

def rand_value(f):
    k, lo, hi, d = f
    r = random.random()
    if r < 0.1: v = lo
    elif r < 0.2: v = hi
    elif r < 0.3: v = d
    else: v = random.uniform(lo, hi)
    if k != 'f': v = int(round(v))
    return v

def main():
    name, out = sys.argv[1], sys.argv[2]
    random.seed(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    spec, masked = SPEC[name]
    n = len(spec)
    dll = dll_path()
    # each plug's own rate range (+0x34 / +0x38): chorus, flanger and pitch shifter take 22.05 to 48 kHz only
    # (above, ALchemy's graph refuses them)
    narrow = [44100, 48000, 22050]
    rates = {'chorus': narrow, 'flanger': narrow, 'pshift': narrow}.get(name, [44100, 48000, 96000, 22050])
    with open(out, 'wb') as fo:
        for rate in rates:
            for case in range(3):
                e = Emu(dll)
                fx = Fx(e, name, rate)
                fo.write(struct.pack('<II', 0, rate))
                vals = [s[3] for s in spec]
                def apply(mask):
                    w = [word(s, v) for s, v in zip(spec, vals)]
                    fx.set(w, mask)
                    rec = w + ([mask] if masked else [])
                    fo.write(struct.pack('<I', 1) + struct.pack('<16I', *(rec + [0] * (16 - len(rec)))))
                apply((1 << n) - 1)
                ph = random.random() * 6.28; freq = random.uniform(50, 4000) / rate * 6.283
                for blk in range(24):
                    if blk and random.random() < 0.4:
                        mask = 0
                        for _ in range(random.randint(1, 3)):
                            i = random.randrange(n); vals[i] = rand_value(spec[i]); mask |= 1 << i
                        apply(mask if masked else (1 << n) - 1)
                    m = random.choice([8, 64, 256, 440, 480, 1024, 2048, 4096])     # whole 8-frame steps: ALchemy ramps in 8s (its mixer never gives less)
                    L, R = [], []
                    amp = random.choice([0.0, 0.1, 0.5, 1.0])
                    for i in range(m):
                        ph += freq
                        L.append(amp * (0.7 * math.sin(ph) + 0.3 * (random.random() * 2 - 1)))
                        R.append(amp * (0.7 * math.cos(ph * 1.01) + 0.3 * (random.random() * 2 - 1)))
                    L = list(struct.unpack('<%df' % m, struct.pack('<%df' % m, *L)))
                    R = list(struct.unpack('<%df' % m, struct.pack('<%df' % m, *R)))
                    ol, orr = fx.process(L, R)
                    fo.write(struct.pack('<II', 2, m) + struct.pack('<%df' % m, *L) + struct.pack('<%df' % m, *R) +
                             struct.pack('<%df' % m, *ol) + struct.pack('<%df' % m, *orr))
    print('%s: written %s' % (name, out))

if __name__ == "__main__":
    main()
