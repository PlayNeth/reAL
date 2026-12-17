#!/usr/bin/env python3
"""Ground truth for tests/test_alrv.c: ALchemy 2.4.2.1's reverb run in the emulator (rvemu.py) at 48 kHz.
   gen_rv_gt.py <out dir> [case...]
Per case: <case>.E the property block (0x60 bytes), <case>.P the parameter block ALchemy computed from it
(0x15c), <case>.in mono input (float32), <case>.out the engine's 8 outputs, planar (FL FR FC BL BR Cx SL SR).
Cases: envNN = EAX 1.0 environment NN (volume 0.5, the preset's decay, damping 1); pan_* = environment 0 with
EAX 3 reflections / reverb panning (angle in degrees, spread 0 = one direction .. 1 = all around)."""
import os, sys, struct, random
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from emu import Emu, dll_path
from rvemu import Reverb, BLOCK

PRESETS = 0x100a8280      # ALchemy's EAX 3 environment table, 0x70 bytes each (decay at +0x18)
PAN = {   # case: (reflections angle, spread, reverb angle, spread)
    'pan_mix': (40.0, 0.3, -110.0, 0.5), 'pan_mix2': (-150.0, 0.0, 75.0, 0.2),
    'pan_r30': (0.0, 1.0, 30.0, 0.0), 'pan_l60': (0.0, 1.0, -60.0, 0.0)}
DEFAULT = ['env00', 'env01', 'env02', 'env07', 'env12', 'env19', 'env22', 'env25'] + list(PAN)

def f2w(v): return struct.unpack('<I', struct.pack('<f', v))[0]

def run(dll, out, case, frames=72 * BLOCK * 8):
    e = Emu(dll)
    r = Reverb(e, 48000)
    env = int(case[3:]) if case.startswith('env') else 0
    decay = struct.unpack('<f', e.rbytes(PRESETS + 0x70 * env + 0x18, 4))[0]
    E = bytearray(r.eax1(env, 0.5, decay, 1.0))
    if case in PAN:
        ra, rs, va, vs = PAN[case]
        for off, v in ((0x2c, ra), (0x30, rs), (0x3c, va), (0x40, vs)): E[off:off + 4] = struct.pack('<f', v)
        r.set_props(struct.unpack('<23I', bytes(E[:0x5c])))
    rnd = random.Random(case)
    x = list(struct.unpack('<%df' % frames, struct.pack('<%df' % frames, *[rnd.uniform(-0.5, 0.5) for _ in range(frames)])))
    outs = [[] for _ in range(8)]
    for i in range(0, frames, BLOCK):
        for c, v in enumerate(r.process(x[i:i + BLOCK])): outs[c] += v
    if r.props is not None: E = bytearray(r.props)      # what the parameter computation read
    open(os.path.join(out, case + '.E'), 'wb').write(bytes(E[:0x5c]) + b'\0\0\0\0')
    open(os.path.join(out, case + '.P'), 'wb').write(r.params)
    open(os.path.join(out, case + '.in'), 'wb').write(struct.pack('<%df' % frames, *x))
    open(os.path.join(out, case + '.out'), 'wb').write(b''.join(struct.pack('<%df' % frames, *o) for o in outs))
    print(case, 'written')

def main():
    out = sys.argv[1]; os.makedirs(out, exist_ok=True)
    dll = dll_path()
    for case in sys.argv[2:] or DEFAULT: run(dll, out, case)

if __name__ == '__main__':
    main()
