#!/bin/sh
# Rebuild every ALchemy ground-truth capture the native tests compare with (tests/san.sh, REAL_GT).
#   ALCHEMY_DSOUND=/path/to/dsound.dll sh tools/re/gen_all.sh [out dir, default ../re/gt]
# ALchemy's DLL is not part of reAL; it must be version 2.4.2.1 (emu.py checks).  About 20 minutes.
set -e
here=$(cd "$(dirname "$0")" && pwd)
out="${1:-../re/gt}"
mkdir -p "$out"
py="python3 -I"
for fx in distortion ringmod fshift agc eq autowah echo chorus flanger pshift vmorph; do
    $py "$here/gen_fx_gt.py" "$fx" "$out/fx_$fx.bin"
    $py "$here/gen_fxs_gt.py" "$fx" "$out/fxs_$fx.bin"
done
$py "$here/gen_rv_gt.py" "$out"
$py "$here/gen_params_gt.py" "$out/params.bin" 400
$py "$here/gen_params_gt.py" "$out/params_pan.bin" 400 pan
$py "$here/gen_eax_gt.py" "$out/eax.bin"
$py "$here/gen_eax4_gt.py" "$out/eax4.bin"
$py "$here/gen_eax4fx_gt.py" "$out/eax4fx.bin"
echo "captures in $out: REAL_GT=$out sh tests/san.sh"
