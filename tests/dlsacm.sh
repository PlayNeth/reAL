#!/bin/sh
# Compressed waves in DLS collections (Gothic 2's are MS ADPCM): the downloads dmusic.dll makes from them against reDM's,
# with the same codecs, Wine's.
#
#   MS_PREFIX=... [BUILD=build] sh tests/dlsacm.sh
#
# MS_PREFIX  the Wine prefix with Microsoft's DirectMusic (tests/mkprefix.sh)
here=$(cd "$(dirname "$0")" && pwd); B=$(cd "${BUILD:-$here/../build}" && pwd) || exit 2
export WINEPREFIX=${MS_PREFIX:-/tmp/real/sp/msprefix} WINEDEBUG=-all
[ -d "$WINEPREFIX/drive_c" ] || { echo "no Microsoft prefix: see tests/mkprefix.sh"; exit 2; }
for f in dmgt/dmgt.exe dlsacm.exe acmtest.exe; do [ -e "$B/$f" ] || { echo "no $f in $B"; exit 2; }; done
T=$(mktemp -d); bad=0
cd "$T" || exit 2
echo "0 90 3c 64" > s.txt
for seed in 1 2 3 4 5 6; do
    MKDLS_ADPCM=miwt python3 "$here/../tools/dmgt/mktestdls.py" t.dls $seed > /dev/null || exit 2
    rm -f ms.bin re.bin
    WINEDLLOVERRIDES="dmusic,dmsynth,dmloader,dmime,dmband,dmstyle,dmcompos,dmscript,dswave=n" DMGT_DLDUMP=ms.bin \
        timeout 120 wine "$B/dmgt/dmgt.exe" 'C:\windows\system32' synth t.dls ms.wav s.txt > /dev/null 2>&1
    timeout 60 wine "$B/dlsacm.exe" t.dls re.bin > /dev/null 2>&1
    python3 "$here/../tools/dmgt/dlcanon.py" ms.bin > a 2> /dev/null; python3 "$here/../tools/dmgt/dlcanon.py" re.bin > b 2> /dev/null
    if [ -s a ] && grep -q '^WAVE' a && cmp -s a b; then echo "ok    compressed DLS waves, collection $seed: $(grep -c '^WAVE' a) waves"
    else echo "FAIL  compressed DLS waves, collection $seed"; diff a b | head -5; bad=1; fi
done
# a format that would stop a codec (Wine's divide by the block and by the samples in it, and read as many samples as it says):
# the wave stays as it is, compressed, which leaves the two plain ones
for what in "2 2 0" "4 4 0" "12 2 0" "18 2 0" "18 2 65533"; do
    rm -f bad.dls re.bin
    # shellcheck disable=SC2086
    if python3 "$here/dlsbad.py" t.dls bad.dls $what && timeout 30 wine "$B/dlsacm.exe" bad.dls re.bin > /dev/null 2>&1 &&
       [ "$(python3 "$here/../tools/dmgt/dlcanon.py" re.bin 2> /dev/null | grep -c '^WAVE id [0-9]* fmt (1,')" = 2 ]
    then echo "ok    compressed DLS waves, their format with ${what##* } at byte ${what%% *}"
    else echo "FAIL  compressed DLS waves, their format with ${what##* } at byte ${what%% *}"; bad=1; fi
done
if timeout 60 wine "$B/acmtest.exe" 2> /dev/null | tr -d '\r' > a && grep -qx ok a; then echo "ok    the decoder: what it takes and refuses"; else echo "FAIL  the decoder"; cat a; bad=1; fi
rm -rf "$T"
exit $bad
