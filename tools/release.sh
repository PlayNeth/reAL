#!/bin/sh
# What is given out, from the build there is: reAL-<version>.zip and SHA256SUMS.txt beside it, with the zip's checksum and
# those of the programs in it, so that whoever has a file can see that it is reAL's own.
#   ./build.sh && tools/release.sh [where]          (where: build/release)
set -e
cd "$(dirname "$0")/.."
V=$(sed -n 's/^#define[ \t]*REAL_VERSION[ \t]*"\(.*\)"/\1/p' src/real.h)
OUT=${1:-build/release}; N=reAL-$V
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p "$T/$N/tools"
for f in dsound.dll winmm.dll reALcfg.exe; do cp -p build/$f "$T/$N/"; done
cp -p LICENSE LICENSE-HRTF README.md install.sh reAL.ini.example "$T/$N/"
cp -p src/sofa/LICENSE "$T/$N/LICENSE-libmysofa"
for f in listen.exe hrtfprobe.exe; do cp -p build/$f "$T/$N/tools/"; done
for f in clicks_to_npz.py hrtf_build.py hrtf_extract.py dsound-com-redirect.reg dsound-com-redirect-undo.reg; do cp -p tools/$f "$T/$N/tools/"; done
# (each has it in its version resource, two bytes to a letter)
for f in dsound.dll winmm.dll reALcfg.exe listen.exe hrtfprobe.exe; do
    tr -d '\000' < build/$f | grep -aq "ProductVersion$V" || { echo "release.sh: build/$f is not $V's: build.sh first" >&2; exit 1; }
done
rm -f "$OUT/$N.zip"
(cd "$T" && zip -qrXD "$OUT/$N.zip" "$N")
(cd "$OUT" && sha256sum "$N.zip" && cd "$T" && sha256sum "$N"/*.dll "$N"/*.exe "$N"/tools/*.exe) > "$OUT/SHA256SUMS.txt"
cat "$OUT/SHA256SUMS.txt"
