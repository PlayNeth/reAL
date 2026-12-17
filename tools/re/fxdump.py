"""Lists a test_fx capture: rates, property records (floats where they look like floats) and block sizes.
   fxdump.py <file> [case]"""
import sys, struct
f = open(sys.argv[1], 'rb'); want = int(sys.argv[2]) if len(sys.argv) > 2 else None
case = 0; blk = 0
def show(w):
    if w == 0 or w < 0x10000 or w > 0xfff00000: return str(w if w < 0x80000000 else w - (1 << 32))
    return '%.6g' % struct.unpack('<f', struct.pack('<I', w))[0]
while True:
    h = f.read(4)
    if not h: break
    k = struct.unpack('<I', h)[0]
    if k == 0:
        rate = struct.unpack('<I', f.read(4))[0]; case += 1
        if want in (None, case): print('case', case, 'rate', rate)
    elif k == 1:
        p = struct.unpack('<16I', f.read(64))
        if want in (None, case): print('  blk', blk, 'props', ' '.join(show(w) for w in p[:11]))
    else:
        n = struct.unpack('<I', f.read(4))[0]; f.seek(16 * n, 1)
        if want in (None, case): print('  blk', blk, 'n', n)
        blk += 1
