"""dlsbad.py - t.dls bad.dls at n: the collection with n bytes at `at` of each compressed wave's format set to 0 (tests/dlsacm.sh)"""
import re, struct, sys
d = bytearray(open(sys.argv[1], "rb").read()); at, n = int(sys.argv[3]), int(sys.argv[4])
f = [m.end() + 4 for m in re.finditer(b"fmt ", d) if struct.unpack_from("<H", d, m.end() + 4)[0] in (2, 17)]
assert f, "no compressed wave"
for p in f: d[p + at:p + at + n] = bytes(n)
open(sys.argv[2], "wb").write(d)
