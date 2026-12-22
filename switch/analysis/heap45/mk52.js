// perf52: the heap with the guard from os/switch/heap_guard_switch.cpp. Run closure.js first (it writes heap.inc), then from the
// repository root: node switch/analysis/heap45/mk52.js && g++ -std=c++20 -O2 -march=x86-64-v2 -I tools/XenonRecomp/thirdparty/simde -DHEAP_FLAGS=2 -DHEAP_RESERVE=0x100000
// -DHEAP_COMMIT=0x10000 -DDAMAGE=0 -DSECONDS=20 -o out/analysis/heap45/g52 out/analysis/heap45/g52.cpp; run it in out/analysis/heap45 with a seed.
// DAMAGE 0: any "heap:" line is a false alarm. 1: vectors written over the header of a used block. 2: a block freed twice.
const fs=require('fs');const D='out/analysis/heap45/',S='switch/analysis/heap45/';let h=fs.readFileSync(D+'heap.inc','utf8');
for(const n of ['sub_82533F70','sub_82534090','sub_82536420','sub_82534320'])h=h.replace(`PPC_FUNC(${n}) {`,`PPC_FUNC(__imp__${n}) {`).replace(`PPC_FUNC(${n});`,`PPC_FUNC(${n});\nPPC_FUNC(__imp__${n});`);
let g=fs.readFileSync('MarathonRecomp/os/switch/heap_guard_switch.cpp','utf8').replace('#include "ppc_context.h"','').replace('#include <kernel/memory.h>','static constexpr uint32_t PPC_VIRTUAL_MEMORY_BEGIN = 0x20000, PPC_VIRTUAL_MEMORY_END = 0x70000000; static bool PageCommitted(uint32_t a); static struct { bool IsVirtualCommitted(uint32_t a) { return PageCommitted(a); } } g_memory;').replace(/PPC_FUNC_IMPL\((\w+)\);/g,'').replace('extern "C" char _start[];','');
g=g.replace(/void SwitchHostStack\([^]*?\n\}/,'void SwitchHostStack(uint32_t* f, uint32_t n) { memset(f, 0, n * 4); }');
let m=fs.readFileSync(S+'main.inc','utf8').replace('static uint32_t L(','static bool PageCommitted(uint32_t a) { return committed[a >> 16]; }\nstatic uint32_t L(').replace('< 25)','< SECONDS)');
m=m.replace('while (std::chrono',`size_t hurt = 0;\n    while (std::chrono`).replace('if (!(++ops & 7))',`if (DAMAGE && ops % 20000 == 19999 && hurt < 200 && live.size() > 100) { size_t i = g() % live.size(); B b = live[i]; if (PPC_LOAD_U8(b.p - 11) & 8) { ops++; continue; } hurt++;
            if (DAMAGE == 1) { static const float f[] = { 0.7f, -0.5f, -1.0f, 0.25f, -0.9f, 0.1f }; for (int k = 0; k < 4; k++) { float v = f[g() % 6]; uint32_t u; memcpy(&u, &v, 4); PPC_STORE_U32(b.p - 16 + k * 4, u); } }
            else { live[i] = live.back(); live.pop_back(); bytes -= b.n; call(sub_82536420, heap, 0, b.p); call(sub_82536420, heap, 0, b.p); } }
        if (!(++ops & 7))`).replace('printf("OK','printf("damaged %zu; ", hurt); printf("OK');
// a damaged last block makes the heap refuse memory it has just committed: harmless
m=m.replace('if (committed[p]) return "UCR page committed"','if (committed[p] && DAMAGE != 1) return "UCR page committed"');
fs.writeFileSync(D+'g52.cpp',fs.readFileSync(S+'head.inc','utf8')+h+g+m);
