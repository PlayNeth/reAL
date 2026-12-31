#!/bin/bash
# suite.sh [quick]: everything that can be run on this machine to see that a build is good, on a copy of it, so that
# building can go on meanwhile (once san.sh is through: that one compiles the sources as they are).
#
#   tests/san.sh      the platform independent parts, under the sanitizers           about 6 minutes
#   tests/long.sh 0.5 half an hour of sound through each part, as fast as it goes    2
#   tests/a3d.sh      A3D under Wine                                                 4
#   tests/dsreg.sh    DirectSound, DirectMusic, waveOut and MIDI under Wine          2
#   tests/stress.sh   all of it at once, for leaks, hangs, crashes and calls that fail  3
#   tests/stress.sh 4 soak  the same with sounds that never stop, reAL's clocks running over  4
#   tests/move.sh     following the default output device, under Wine                 1
#   tests/cfgui.sh    the configurator's Games page, under Wine                      1
#   tests/cfgcheck.sh the configurator's texts, settings and pages in every language  2
#   tests/regress.sh  against Microsoft's DLLs (left out with "quick")               45
#   tests/dlsacm.sh   compressed DLS waves, against Microsoft's (the same)            1
#
#   BUILD   the build (build/)
#   OUT     where each one's output goes (/tmp/real/sp/suite)
#   REAL_GT the ALchemy captures of tools/re, for san.sh; without them it says so
#   MS_PREFIX, REAL_PREFIX  the Wine prefixes (tests/mkprefix.sh)
#
# What is missing (Wine, a prefix) is said and counts as a failure: what a part left out is in its line.  Starts a display
# and a silent sound output where there is none.
here=$(cd "$(dirname "$0")" && pwd)
. "$here/lib.sh"
B=$(cd "${BUILD:-$here/../build}" && pwd) || exit 2
export REAL_PREFIX=${REAL_PREFIX:-/tmp/real/sp/realprefix} MS_PREFIX=${MS_PREFIX:-/tmp/real/sp/msprefix}
O=$(cd "${OUT:-/tmp/real/sp/suite}" 2>/dev/null && pwd)
case "$B/" in "${O:-/nowhere}"/*) echo "BUILD is inside OUT, which is emptied first"; exit 2 ;; esac
OUT=$(fresh "${OUT:-/tmp/real/sp/suite}") || exit 2
mkdir "$OUT/build" "$OUT/build/dmgt" && cp "$B"/*.dll "$B"/*.exe "$OUT/build/" && cp "$B"/dmgt/*.exe "$OUT/build/dmgt/" || exit 2
export BUILD=$OUT/build
echo "dsound.dll $(sha256sum "$BUILD/dsound.dll" | cut -c1-16), winmm.dll $(sha256sum "$BUILD/winmm.dll" | cut -c1-16)"
xv=
if [ -z "$DISPLAY" ]; then
    n=77; while [ -e "/tmp/.X$n-lock" ]; do n=$((n + 1)); done
    Xvfb ":$n" -screen 0 1000x800x24 >/dev/null 2>&1 & xv=$!
    export DISPLAY=:$n; sleep 2
fi
trap '[ -z "$xv" ] || kill $xv' EXIT
if ! pactl info >/dev/null 2>&1; then
    pulseaudio --daemonize=yes --exit-idle-time=-1 --disallow-exit -n --load="module-null-sink sink_name=nul" \
        --load="module-native-protocol-unix" 2>/dev/null
    sleep 1; pactl set-default-sink nul 2>/dev/null
fi
WINEPREFIX=$REAL_PREFIX wineserver -k 2>/dev/null      # (one left from another display has no windows)
bad=0
run() {     # <name> <command>
    local name=$1; shift
    local t=$SECONDS
    if "$@" > "$OUT/$name.txt" 2>&1; then echo "ok    $name ($((SECONDS - t)) s): $(tail -1 "$OUT/$name.txt")"
    else echo "FAIL  $name: $(tail -1 "$OUT/$name.txt")   ($OUT/$name.txt)"; bad=1; fi
}
run san env SAN_OUT="$OUT/san" sh "$here/san.sh"
run long sh "$here/long.sh" 0.5
if command -v wine >/dev/null && [ -d "$REAL_PREFIX/drive_c" ]; then
    run a3d env WINEPREFIX="$REAL_PREFIX" sh "$here/a3d.sh"
    run dsreg env OUT="$OUT/dsreg" bash "$here/dsreg.sh"
    run stress bash "$here/stress.sh"
    run soak bash "$here/stress.sh" 4 soak
    run move bash "$here/move.sh"
    run cfgui bash "$here/cfgui.sh"
    run cfgcheck sh "$here/cfgcheck.sh"
    [ "$1" = quick ] || run regress env OUT="$OUT/regress" bash "$here/regress.sh"
    [ "$1" = quick ] || run dlsacm sh "$here/dlsacm.sh"
else echo "FAIL  a3d, dsreg, stress, soak, move, cfgui, cfgcheck, regress and dlsacm not run: no Wine, or no prefix (tests/mkprefix.sh)"; bad=1; fi
[ $bad = 0 ] && echo "suite: all passed" || echo "suite: FAILED"
exit $bad
