#!/bin/sh
# The two A3D test programs for Windows 98 and a processor without SSE, into $1: gcc's mingw-w64 (Ubuntu's gcc-mingw-w64-i686-win32),
# whose C runtime needs neither; llvm-mingw's needs SSE2.
set -e
cd "$(dirname "$0")/../.."
mkdir -p "$1"
for t in a3dtest:A3DTEST a3d1test:A3D1TEST; do
    ${CC98:-i686-w64-mingw32-gcc-win32} -O2 -std=gnu11 -Wall -Wno-format -Wno-misleading-indentation -march=i586 -static -s \
        -Wl,--disable-dynamicbase,--disable-nxcompat,--major-os-version,4,--minor-os-version,0,--major-subsystem-version,4,--minor-subsystem-version,0 \
        -o "$1/${t#*:}.EXE" "tests/${t%:*}.c" -lole32 -luuid -ldxguid -ldsound -lwinmm -lversion -ladvapi32 -lm
done
