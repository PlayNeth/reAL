#!/usr/bin/env python3
"""Two outputs of tests/spkprobe.c or eaxprobe.c compared: ALchemy's (run10.bat's and run11.bat's al-*.txt) with reAL's,
speaker by speaker.

  spkcmp.py <alchemy.txt> <real.txt> [dB]     lines further apart than that (0.3) are shown; ends with 1 if any are

A level below -100 dB counts as silence.  Lines that are not levels (what a call answered, an effect's properties) are
compared as text; the output's format and SPK_TRACE's calls are not."""
import re
import sys

LEVELS = re.compile(r"(F[LRC]|LF|BC|[BS][LR]|S\d|\d+)((?:\s+-?\d+\.\d){3})(?=\s|$)")
IGNORE = ("system dsound", "output opened", "  ac_", "  rc_", "  Activate", "  the system's")
FLOOR = -100.0
BANDS = ("all", "low", "high")


def read(name):
    """[(the case, {speaker: (all, low, high)} or the line itself)]"""
    out = []
    with open(name, encoding="latin-1") as f:
        for line in f:
            line = line.rstrip()
            if not line or line.startswith(IGNORE):
                continue
            first = LEVELS.search(line, 45) if len(line) > 45 else None
            if first and first.start() == 45:
                levels = {m[1]: tuple(max(float(v), FLOOR) for v in m[2].split()) for m in LEVELS.finditer(line, 45)}
                out.append((line[:45].strip(), levels))
            else:
                out.append((line, None))
    return out


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    limit = float(sys.argv[3]) if len(sys.argv) > 3 else 0.3
    a, b = read(sys.argv[1]), read(sys.argv[2])
    seen, bad, worst, at = 0, 0, 0.0, ""
    if len(a) != len(b):
        print("%d lines against %d: compared as far as both go" % (len(a), len(b)))
        bad += 1
    for (what, x), (other, y) in zip(a, b):
        if what != other or (x is None) != (y is None):
            print("-%s\n+%s" % (what, other))
            bad += 1
            continue
        if x is None:
            continue
        seen += 1
        off = []
        for who in sorted(set(x) | set(y)):
            if who not in x or who not in y:
                off.append("%s only in one" % who)
                continue
            for band, p, q in zip(BANDS, x[who], y[who]):
                d = abs(p - q)
                if d > worst:
                    worst, at = d, "%s, %s %s" % (what, who, band)
                if d > limit:
                    off.append("%s %s %.1f / %.1f" % (who, band, p, q))
        if off:
            bad += 1
            print("%-44s %s" % (what, "; ".join(off)))
    print("%d cases of levels, %d lines differ; furthest apart %.1f dB%s" % (seen, bad, worst, " (%s)" % at if at else ""))
    sys.exit(bad != 0 or seen == 0)


if __name__ == "__main__":
    main()
