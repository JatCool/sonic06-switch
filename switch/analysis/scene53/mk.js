// perf53: the game's own scene code (create, register objects, query, remove) with more than 4096 objects.
// closure.js of heap45 with another output file makes scene.inc, see run.sh. FIX=0: the game as it was, FIX=1: with scene_limits_switch.cpp.
const fs=require('fs');const S='switch/analysis/heap45/',D='out/analysis/scene53/';let h=fs.readFileSync(D+'scene.inc','utf8');
for(const n of ['sub_825903C8','sub_825B9388','sub_8258D360','sub_824583A8'])h=h.replace(`PPC_FUNC(${n}) {`,`PPC_FUNC(__imp__${n}) {`).replace(`PPC_FUNC(${n});`,`PPC_FUNC(${n});\nPPC_FUNC(__imp__${n});`);
h=h.replace('PPC_FUNC(sub_82536FC0) {','PPC_FUNC(game_82536FC0) {');
const g=fs.readFileSync('MarathonRecomp/os/switch/scene_limits_switch.cpp','utf8').replace('#include "ppc_context.h"\n#include <atomic>','').replace(/PPC_FUNC_IMPL\((\w+)\);/g,'');
let m=fs.readFileSync(S+'main.inc','utf8');m=m.slice(0,m.indexOf('static size_t maxUcr'));
const missing='RtlInitAnsiString RtlNtStatusToDosError NtWaitForSingleObjectEx NtWriteFile NtSetInformationFile NtQueryInformationFile NtFlushBuffersFile KeBugCheck KeTlsGetValue KeTlsSetValue'.split(' ');
fs.writeFileSync(D+'t.cpp',fs.readFileSync(S+'head.inc','utf8').replace(/void TestCall\(PPCContext&, uint8_t\*[^\n]*/,'')+h+m
 +missing.map(n=>`DIE(__imp__${n})`).join(' ')+`
static uint32_t s_heap; PPC_FUNC(sub_82536FC0) { ctx.r3.u64 = s_heap; }
`+(process.argv[2]==='1'?g:`PPC_FUNC(sub_825903C8) { __imp__sub_825903C8(ctx, base); } PPC_FUNC(sub_825B9388) { __imp__sub_825B9388(ctx, base); } PPC_FUNC(sub_8258D360) { __imp__sub_8258D360(ctx, base); } PPC_FUNC(sub_824583A8) { __imp__sub_824583A8(ctx, base); } void SwitchSceneObjects(uint32_t& a, uint32_t& b, uint32_t& c) { a = b = c = 0; }`)+fs.readFileSync('switch/analysis/scene53/test.inc','utf8'));
