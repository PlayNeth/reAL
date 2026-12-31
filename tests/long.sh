#!/bin/sh
# long.sh [hours (1)] [words of the parts' names]: hours of sound through each part of the mixer, as fast as the machine can
# (tests/test_long.c says what for).  An hour takes about three minutes on one processor, a day a little over one hour.
here=$(cd "$(dirname "$0")" && pwd); cd "$here/.." || exit 2
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
${HOST_CC:-cc} -O2 $(uname -m | grep -q 86 && echo -msse2) -std=gnu11 -fwrapv -ffp-contract=off -w -o "$T/test_long" tests/test_long.c src/mixcore.c src/speakers.c src/cmss3.c \
    src/virt.c src/spatial.c src/reverb.c src/alrv.c src/alrv_params.c src/eax.c src/eax4fx.c src/hrtf.c src/limiter.c src/wavecore.c src/dsfx.c src/i3dl2.c \
    src/music/wavesrev.c src/music/msynth.c -lm || exit 2
"$T/test_long" "$@"
