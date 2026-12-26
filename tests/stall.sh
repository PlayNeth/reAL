#!/bin/sh
# stall.sh <ms|real> [stall|stall2|stall3|stall4|stall5|same] [seconds]: acttest's, under Microsoft's DLLs or reAL's, the
# PulseAudio sink stopped for that long (0.5; stall5: 0) 4.3 s in, and how long after each click its note is heard
# (same: the gaps in the sound; the stop itself makes one of 0.1 s at most)
#   seconds 0: without a stop
#   BUILD, MS_PREFIX, REAL_PREFIX  as tests/comcmp.sh's;  SINK the PulseAudio sink (nul);  STALL_DIR where it runs
here=$(cd "$(dirname "$0")" && pwd)
B=$(cd "${BUILD:-$here/../build}" && pwd) || exit 2
S=${STALL_DIR:-/tmp/real/sp/stall}; sink=${SINK:-nul}; mode=${2:-stall}; len=${3:-0.5}
[ "$mode" != stall5 ] || len=${3:-0}
mkdir -p "$S"; cd "$S" || exit 2
cp "$B/acttest.exe" . || exit 2
printf '[default]\nlog=1\nredm=1\n' > reAL.ini
if [ "$1" = ms ]; then
    rm -f dsound.dll
    export WINEPREFIX="${MS_PREFIX:-/tmp/real/sp/msprefix}"
    export WINEDLLOVERRIDES="dsound=n;dmusic,dmime,dmloader,dmsynth,dmband,dswave,dmstyle,dmcompos,dmscript,dsdmo=n"
else
    cp "$B/dsound.dll" . || exit 2
    export WINEPREFIX="${REAL_PREFIX:-/tmp/real/sp/realprefix}" WINEDLLOVERRIDES="dsound=n,b"
fi
export WINEDEBUG=-all
rec=; run=
finish() { pactl suspend-sink "$sink" 0; kill $rec $run 2>/dev/null; }
trap 'finish; exit 1' INT TERM
parec -d "$sink.monitor" --latency-msec=20 --format=s16le --rate=44100 --channels=2 > rec.raw & rec=$!
sleep 0.5; : > out.txt
timeout 60 wine acttest.exe "$mode" > out.txt 2>/dev/null & run=$!
i=0; until grep -q start out.txt || [ $i -gt 300 ]; do sleep 0.1; i=$((i + 1)); done
grep -q start out.txt || { echo "acttest did not start"; cat out.txt; finish; exit 1; }
sleep 4.3
[ "$len" = 0 ] || { pactl suspend-sink "$sink" 1; sleep "$len"; pactl suspend-sink "$sink" 0; }
wait $run; kill $rec; wait $rec 2>/dev/null
tr -d '\r' < out.txt; python3 "$here/stall.py" rec.raw $([ "$mode" = same ] && echo same)
