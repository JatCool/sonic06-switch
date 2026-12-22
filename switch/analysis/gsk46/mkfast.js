// new/ppc_context.h with the console's fast vmsum compiled for the PC (its NEON intrinsics through simde)
const fs=require('fs');let t=fs.readFileSync('new/ppc_context.h','utf8').replace(/\r\n/g,'\n');const i=t.indexOf('template <uint32_t Terms>\ninline float32x4_t PPCVmxDotProductNeonFast');const e=t.indexOf('\n}\n',i)+3;if(i<0)throw 1;
const f=t.slice(i,e).replace(/\b(v[a-z]+q?_[a-z0-9_]+|float(?:32|64)x[0-9]_t)\b/g,'simde_$1');
const a='#if defined(__aarch64__) && defined(PPC_VMX_FAST_DOT)\n';const j=t.lastIndexOf('template <uint32_t Terms>',t.indexOf(a));
t=t.slice(0,j)+'#include <arm/neon.h>\n'+f+'\n'+t.slice(j).replace(a,'#if 1\n');fs.writeFileSync('fast/ppc_context.h',t);console.log(f);
