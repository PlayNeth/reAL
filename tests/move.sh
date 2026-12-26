#!/bin/bash
# move.sh: the output follows the default device while a sound plays, and stays with fixes=false, as ALchemy's
# (tests/movetest.c), under Wine with PulseAudio.  Makes a second output of its own, 5.1, and takes it away again.
#
#   BUILD        a build to test (build/)
#   REAL_PREFIX  a plain Wine prefix (/tmp/real/sp/realprefix, made by tests/mkprefix.sh)
here=$(cd "$(dirname "$0")" && pwd)
B=$(cd "${BUILD:-$here/../build}" && pwd) || exit 2
command -v pactl >/dev/null && pactl info >/dev/null 2>&1 || { echo "move: no PulseAudio"; exit 2; }
export WINEDEBUG=-all WINEPREFIX="${REAL_PREFIX:-/tmp/real/sp/realprefix}" WINEDLLOVERRIDES="dsound=n,b"
KEY='HKCU\Software\Wine\Drivers\winepulse.drv'
W=$(mktemp -d); bad=0
sink=$(pactl load-module module-null-sink sink_name=real_move channels=6 \
       channel_map=front-left,front-right,rear-left,rear-right,front-center,lfe) || exit 2
back() { wine reg delete "$KEY" /v DefaultOutput /f >/dev/null 2>&1; pactl unload-module "$sink"; rm -rf "$W"; }
trap back EXIT
cp "$B/movetest.exe" "$B/dsound.dll" "$W/"; cd "$W" || exit 2
# (device 0 is PulseAudio's default, so there are two others or more: the last two in turn)
last=$(($(timeout 60 wine movetest.exe </dev/null | wc -l) - 1))
[ $last -ge 2 ] || { echo "move: FAILED (Wine lists no two outputs)"; exit 1; }
for v in true false; do
    printf '[default]\nlog=1\nfixes=%s\n' $v > reAL.ini; rm -f reAL.log
    timeout 60 wine movetest.exe $last $((last - 1)) $last </dev/null | tr -d '\r' > out.txt
    n=$(grep -c 'moved to the new default device' reAL.log)
    if [ $v = true ]; then want=3; else want=0; fi
    if grep -qx done out.txt && [ "$n" = $want ] && { [ $v = false ] || grep -q 'speakers: 5.1' reAL.log; }; then echo "ok    move fixes=$v: $n moves"
    else echo "FAIL  move fixes=$v: $n moves of $want, or never on 5.1: $(tail -1 out.txt)"; bad=1; fi
    wine reg delete "$KEY" /v DefaultOutput /f >/dev/null 2>&1
done
[ $bad = 0 ] && echo "move: all passed" || echo "move: FAILED"
exit $bad
