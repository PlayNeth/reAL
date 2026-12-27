#!/bin/bash
# cfgui.sh: reALcfg.exe's Games page used through its own buttons and fields (tests/cfgui.c), under Wine.  In a folder made
# for it, which goes again; the overrides Install sets for its made-up game go with Uninstall.
#
#   BUILD        a build to test (build/)
#   REAL_PREFIX  a plain Wine prefix (/tmp/real/sp/realprefix, made by tests/mkprefix.sh), its wineserver started with a display
here=$(cd "$(dirname "$0")" && pwd)
B=$(cd "${BUILD:-$here/../build}" && pwd) || exit 2
[ -n "$DISPLAY" ] || { echo "cfgui: no display"; exit 2; }
export WINEDEBUG=-all WINEPREFIX="${REAL_PREFIX:-/tmp/real/sp/realprefix}" WINEDLLOVERRIDES="winmm,dsound=b"
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
cp "$B/cfgui.exe" "$B/reALcfg.exe" "$B/dsound.dll" "$B/winmm.dll" "$W/"; cd "$W" || exit 2
timeout 120 wine cfgui.exe games install </dev/null | tr -d '\r' > out.txt
cat out.txt
if grep -qx '== 0 failure(s)' out.txt; then echo "cfgui: all passed"; else echo "cfgui: FAILED"; exit 1; fi
