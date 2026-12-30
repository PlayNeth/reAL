#!/bin/sh
# The A3D kit as a zip, $1: a CD image with the two programs, an empty floppy for the results, the recorders.
# After build.sh; needs genisoimage, mtools and zip.
set -e
k=$(cd "$(dirname "$0")" && pwd)
case $1 in /*) out=$1 ;; *) out=$PWD/$1 ;; esac
T=$(mktemp -d); mkdir "$T/cd" "$T/a3d-kit"
sh "$k/build98.sh" "$T/cd"
cp "$k/run.bat" "$T/cd/RUN.BAT"; cp "$k/check.bat" "$T/cd/CHECK.BAT"; cp "$k/run2.bat" "$T/cd/RUN2.BAT"; cp "$k/run3.bat" "$T/cd/RUN3.BAT"; cp "$k/run4.bat" "$T/cd/RUN4.BAT"
genisoimage -quiet -J -V A3DKIT -o "$T/a3d-kit/A3DKIT.ISO" "$T/cd"
mformat -C -f 1440 -v A3DOUT -i "$T/a3d-kit/A3DOUT.IMG" ::
cp "$k/record.bat" "$k/record.sh" "$k/../../build/kitrun.exe" "$T/a3d-kit/"
sed 's/$/\r/' "$k/README.txt" > "$T/a3d-kit/README.txt"
(cd "$T" && zip -qr kit.zip a3d-kit)
mv "$T/kit.zip" "$out"
echo "$out"
