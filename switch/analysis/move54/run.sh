#!/bin/sh
# From the repository root, after a build; needs out/analysis/dump/image.bin. "mut" as the argument also runs broken versions: each must be BAD.
set -e
D=out/analysis/move54; G=out/build/switch-Release/MarathonRecompLib/generated/ppc; mkdir -p $D/new $D/fast
for d in new fast; do cp $G/ppc_config.h $G/ppc_recomp_shared.h $D/$d/; done; cp tools/XenonRecomp/XenonUtils/ppc_context.h $D/new/
(cd $D; node ../../../switch/analysis/gsk46/mkfast.js > /dev/null)
F="-std=gnu++20 -O1 -g -w -fpermissive -march=x86-64-v2 -fno-strict-aliasing -ffp-contract=off -frounding-math -I../../../tools/XenonRecomp/thirdparty/simde -I../../../tools/XenonRecomp/XenonUtils"
node switch/analysis/move54/mk.js; cd $D
g++ $F -Inew t.cpp -o exact.exe & g++ $F -DPPC_VMX_FAST_DOT -Ifast t.cpp -o fast.exe & wait
for s in 1 2 3 4; do for x in exact fast; do (echo "$x $s $(./$x.exe 1000000 $s)") & done; done; wait
[ "$1" = mut ] || exit 0
cd ../../..; i=0
while IFS= read -r m; do i=$((i+1)); node switch/analysis/move54/mk.js "$m" m$i.cpp; (cd $D; g++ $F -DPPC_VMX_FAST_DOT -Ifast m$i.cpp -o m$i.exe && echo "$(./m$i.exe 200000 9 | tail -1 | cut -c1-3) $m") & done <<'M'
-factor >= 0.0f=>-factor > 1.0f
linearSquared > maxLinear * maxLinear=>linearSquared > maxLinear
step * 0.5f=>step * 0.4999999f
if (!(0.9f - maxAngle >= 0.0f))=>if (false)
0x3D35E52Au=>0x3D35E52Bu
body + 92, PPC_LOAD_U32(info)=>body + 92, PPC_LOAD_U32(info + 12)
double(beforeW) * cosine=>beforeW * cosine
1.0f - (zz + xx)=>1.0f - zz - xx
angle = maxAngle * maxAngle;=>angle = maxAngle;
simde_mm_add_ps(turn, turn)=>turn
M
wait
