#!/bin/sh
# comcmp.sh <exe> [args]: run a COM test under Microsoft's DirectMusic and DirectSound and under reAL, diff the outputs
#   BUILD          where dsound.dll and the test programs are (build/)
#   MS_PREFIX, REAL_PREFIX  the two Wine prefixes, made by tests/mkprefix.sh (/tmp/real/sp/msprefix, .../realprefix)
#   COMCMP_DIR     where both run (/tmp/real/sp/com); ms.txt, real.txt and diff.txt are left there
#   MC2_DIR        the segments some tests play: bells1.sgt, bells.dls, fe_hard_04.sgt, fe_hard.dls, from Midtown
#                  Madness 2 (~/re/mc2dm/directmusic/pc)
#   COMCMP_TIMEOUT 900 s (trktest standalone with those segments takes longer than 120 under Microsoft's)
#   SHOW           lines of the difference to print (40)
#   NOFIXES=       (empty) for reAL with its fixes on
# reAL's rand() starts from the time the tests give Microsoft's DLLs (REDM_TIME), so what is drawn by chance is the same.
here=$(cd "$(dirname "$0")" && pwd)
B=$(cd "${BUILD:-$here/../build}" && pwd) || exit 2
S=${COMCMP_DIR:-/tmp/real/sp/com}; MC2=${MC2_DIR:-$HOME/re/mc2dm/directmusic/pc}
mkdir -p "$S"; cp "$B/$1" "$B/dsound.dll" "$S/" || exit 2
for f in bells1.sgt bells.dls fe_hard_04.sgt fe_hard.dls; do cp "$MC2/$f" "$S/" 2>/dev/null; done
cd "$S" || exit 2
exe=$1; shift
printf '[default]\nlog=1\nredm=1\n' > reAL.ini
export WINEDEBUG=-all REDM_TIME=${REDM_TIME:-1234567} REDM_NOFIXES=${NOFIXES-1}
[ -n "$REDM_NOFIXES" ] || unset REDM_NOFIXES
mv dsound.dll real_dsound.dll
WINEPREFIX=${MS_PREFIX:-/tmp/real/sp/msprefix} WINEDLLOVERRIDES="dsound=n;dmusic,dmime,dmloader,dmsynth,dmband,dswave,dmstyle,dmcompos,dmscript,dsdmo=n" \
    timeout "${COMCMP_TIMEOUT:-900}" wine "$exe" "$@" > raw.txt 2>/dev/null; msrc=$?
tr -d '\r' < raw.txt > ms.txt
mv real_dsound.dll dsound.dll
WINEPREFIX=${REAL_PREFIX:-/tmp/real/sp/realprefix} WINEDLLOVERRIDES="dsound=n,b" \
    timeout "${COMCMP_TIMEOUT:-900}" wine "$exe" "$@" > raw.txt 2>/dev/null; realrc=$?
tr -d '\r' < raw.txt > real.txt; rm raw.txt
same=1; diff ms.txt real.txt > diff.txt || same=
# (two sides that both said nothing, or were both stopped, are no match)
if [ ! -s ms.txt ] || [ ! -s real.txt ]; then echo "DIFF (nothing printed; exit codes $msrc and $realrc)"
elif [ -n "$same" ] && { [ $msrc = 124 ] || [ $realrc = 124 ]; }; then echo "DIFF (timed out; exit codes $msrc and $realrc)"
elif [ -n "$same" ]; then echo "MATCH ($(wc -l < ms.txt) lines)"; else echo "DIFF"; head -"${SHOW:-40}" diff.txt; fi
