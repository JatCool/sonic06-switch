#!/bin/sh
# From the repository root; needs out/analysis/gen42/on (generated code) and out/analysis/dump/image.bin.
set -e
D=out/analysis/scene53; mkdir -p $D; sed "s#out/analysis/heap45/heap.inc#$D/scene.inc#" switch/analysis/heap45/closure.js > $D/closure.js
node $D/closure.js sub_8258F680 sub_825903C8 sub_8258D360 sub_8258FFF0 sub_825B8C08 sub_82535588 sub_82535B38 sub_82536420 sub_824583A8 > /dev/null
for x in 0 1; do node switch/analysis/scene53/mk.js $x; cp $D/t.cpp $D/t$x.cpp; done; cd $D
for x in 0 1; do g++ -std=gnu++20 -O1 -g -w -fpermissive -march=x86-64-v2 -fno-strict-aliasing -include algorithm -include atomic -I../../../tools/XenonRecomp/thirdparty/simde -I../../../tools/XenonRecomp/XenonUtils t$x.cpp -o t$x.exe & done; wait
for x in 0 1; do echo "FIX=$x"; timeout 50 ./t$x.exe || true; done
