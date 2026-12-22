// Builds t.cpp: original functions (suffix _o, everything the kernel reaches) + the native section of guest_math_switch.cpp + a differential test.
const fs=require('fs');const D='out/analysis/gsk46/';let g=fs.readFileSync(D+'gsk.inc','utf8');
const over=['sub_8287E970','sub_8287D378','sub_8282CC60','sub_82ABDA58','sub_82ABA848'];
const names=[...new Set([...g.matchAll(/^PPC_FUNC\((\w+)\);/gm)].map(m=>m[1]))];
const body=n=>fs.readFileSync(D+n+'.cpp','utf8').replace(`PPC_FUNC_IMPL(__imp__${n})`,`PPC_FUNC(${n})`);
for(const n of ['sub_8282CC60','sub_82ABDA58','sub_82ABA848'])if(!names.includes(n)){names.push(n);g=`PPC_FUNC(${n});\n`+g+'\n'+body(n)}
const ren=(t,f)=>t.replace(/\bsub_[0-9A-F]{8}\b/g,m=>names.includes(m)?f(m):m);
// original world: every function gets _o. native world: helpers the native code calls are the originals, but D5D0 must call the native D378.
let o=ren(g,m=>m+'_o');
const nat=ren(g,m=>m+'_n').split(/(?=^PPC_FUNC\(\w+\) \{)/m);const keep=nat.filter(b=>{const m=b.match(/^PPC_FUNC\((\w+)_n\) \{/);return m&&!over.includes(m[1])}).join('');
const decl=names.map(n=>`PPC_FUNC(${n}_n);`).join('\n')+'\n';
let s=fs.readFileSync('MarathonRecomp/os/switch/guest_math_switch.cpp','utf8').replace(/\r\n/g,'\n');
const helpers=s.slice(s.indexOf('static inline simde_float32x4_t LoadGuestVec4'),s.indexOf('// *result = a * b (row vectors)'));
let sec=s.slice(s.indexOf("\n// Havok's GSK"));sec=sec.replace('PPC_FUNC_IMPL(__imp__sub_82ABA848);','').replace('__imp__sub_82ABA848(ctx, base)','(fallbacks++, sub_82ABA848_o(ctx, base))');
sec=ren(sec,m=>m+'_n');if(process.argv[2])sec=eval(process.argv[2])(sec);
let head=fs.readFileSync('out/analysis/heap45/head.inc','utf8').replace('#include <windows.h>','').replace(/^void TestCall\(PPCContext&, uint8_t\*, unsigned t\).*$/m,'').replace('../gen42/on/','new/');
fs.writeFileSync(D+(process.argv[3]||'t.cpp'),head+`#include <windows.h>\n#include <bit>\n#include <arm_neon_stub.h>\nstatic size_t fallbacks;\nvoid __imp__KeTlsGetValue(PPCContext& ctx, uint8_t*) { ctx.r3.u64 = 0; }\nvoid __imp__KeTlsSetValue(PPCContext& ctx, uint8_t*) { ctx.r3.u64 = 1; }\n`.replace('#include <arm_neon_stub.h>\n','#include <arm/neon.h>\n')+'#undef PPC_EXTERN_FUNC\n#define PPC_EXTERN_FUNC(x) PPC_FUNC(x)\n'+o+'\n'+decl+keep+helpers+sec+fs.readFileSync(D+'main.inc','utf8'));
