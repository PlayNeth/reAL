#!/bin/sh
# cfgcheck.sh: the configurator looked over without anyone looking.
#   tests/cfglang.py   every text has its translation, with the same places to fill in
#   tests/cfgkeys.py   its settings, their limits, choices and defaults are reAL's own
#   tests/cfgcheck.c   under Wine: each page in each language, for several screens and fonts: nothing cut off, on top of something
#                      else or outside the window; and every field saved and read again
#
#   BUILD        a build to test (build/)
#   REAL_PREFIX  a plain Wine prefix (/tmp/real/sp/realprefix, made by tests/mkprefix.sh); a copy of it is used
#   SELAWIK      selawk.ttf, of github.com/microsoft/Selawik's releases: Segoe UI's widths, as on Windows.  Without it another font
#                stands for it, and it is said
#   SHOTS        a folder for a picture of each page
here=$(cd "$(dirname "$0")" && pwd); B=$(cd "${BUILD:-$here/../build}" && pwd) || exit 2
bad=0 said=
python3 "$here/cfglang.py" || bad=1
python3 "$here/cfgkeys.py" || bad=1
T=$(mktemp -d)
cp -a "${REAL_PREFIX:-/tmp/real/sp/realprefix}" "$T/pfx" && cp "$B/cfgcheck.exe" "$T/" && cd "$T" || exit 2
python3 "$here/cfglang.py" status > status.txt
# (a screen that the largest window fits on, 200% on a 3840 one)
n=177; while [ -e "/tmp/.X$n-lock" ]; do n=$((n + 1)); done
Xvfb ":$n" -screen 0 4096x2304x24 >/dev/null 2>&1 & xv=$!
export DISPLAY=":$n" WINEPREFIX="$T/pfx" WINEDEBUG=-all
sleep 2
set -- status.txt
[ -n "$SELAWIK" ] && cp "$SELAWIK" selawk.ttf && set -- "$@" font=selawk.ttf
[ -n "$SHOTS" ] && set -- "$@" shots
timeout 600 wine cfgcheck.exe "$@" </dev/null 2>/dev/null | tr -d '\r' > out.txt
wineserver -k; kill $xv
grep -v ' wide$' out.txt
grep -q '^cfgcheck: .*: all passed$' out.txt || bad=1
grep -q '^without Selawik' out.txt && said=' (not with Segoe UI'"'"'s widths: no SELAWIK)'
[ -z "$SHOTS" ] || { mkdir -p "$SHOTS"; cp ./*.bmp "$SHOTS/"; }
cd /; rm -rf "$T"
[ $bad = 0 ] && echo "cfgcheck: all passed$said" || echo "cfgcheck: FAILED"
exit $bad
