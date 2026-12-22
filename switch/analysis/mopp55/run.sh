#!/bin/sh
# From the repository root, after a build. "mut" as the argument also runs broken versions: each must be BAD.
D=out/analysis/mopp55; G=out/build/switch-Release/MarathonRecompLib/generated/ppc; mkdir -p $D
cp $G/ppc_config.h $G/ppc_recomp_shared.h $G/ppc_context.h $D/
F="-std=gnu++20 -O1 -g -w -fpermissive -march=x86-64-v2 -fno-strict-aliasing -include functional -include algorithm -I. -I../../../tools/XenonRecomp/thirdparty/simde -I../../../tools/XenonRecomp/XenonUtils"
node switch/analysis/mopp55/mk.js && (cd $D && g++ $F t.cpp -o t.exe) || exit 1
for s in 1 2 3 4; do (cd $D; ./t.exe 300000 $s) & done; wait
[ "$1" = mut ] || exit 0
i=0; while IFS= read -r m; do i=$((i+1)); node switch/analysis/mopp55/mk.js "$m" m$i.cpp && (cd $D; g++ $F m$i.cpp -o m$i.exe && echo "$(timeout 60 ./m$i.exe 100000 9 | tail -1 | cut -c1-3) $m") & done <<'M'
end <= low=>end < low
start >= high=>start > high
start < high)=>start <= high)
e[op - 32] <= int32_t(b1)=>e[op - 32] < int32_t(b1)
s[op - 32] <= int32_t(b1)=>s[op - 32] < int32_t(b1)
s[op - 38] >= int32_t(b2)=>s[op - 38] > int32_t(b2)
e[op - 38] < int32_t(b1)=>e[op - 38] <= int32_t(b1)
) + 1 - q.offset[i]=>) - q.offset[i]
start = s[1] - e[2] + s[0]=>start = s[1] - e[2] - s[0]
start = s[0] - e[2] - e[1]=>start = s[0] - s[2] - e[1]
low = b2 * 3; high=>low = b2 * 2; high
Leaf(q.key + (b1 << 16=>Leaf(q.key + (b1 << 17
M
wait
