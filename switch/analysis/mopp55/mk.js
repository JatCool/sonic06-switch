// perf55: sub_82ABE640 (Havok's box query of a collision tree), recompiled against the native one in guest_math_switch.cpp. See run.sh.
// argv[2]: optional "from=>to", breaks the native code on purpose; argv[3]: name of the output.
const fs=require('fs');const G='out/build/switch-Release/MarathonRecompLib/generated/ppc/';const D='out/analysis/mopp55/';
const want=['sub_82ABE640','sub_82ABDE48'];let o='';for(const f of fs.readdirSync(G).filter(x=>/^ppc_recomp\.\d+\.cpp$/.test(x))){const t=fs.readFileSync(G+f,'utf8');for(const n of want){const m=t.match(new RegExp(`PPC_FUNC_IMPL\\(__imp__${n}\\) \\{[\\s\\S]*?\\n\\}`));if(m)o+=m[0].replace(`PPC_FUNC_IMPL(__imp__${n})`,`PPC_FUNC(${n}_o)`).replace(/(sub_82ABE640|sub_82ABDE48)\(ctx/g,'$1_o(ctx')+'\n'}}
const s=fs.readFileSync('MarathonRecomp/os/switch/guest_math_switch.cpp','utf8').replace(/\r\n/g,'\n');const i=s.indexOf('PPC_FUNC_IMPL(__imp__sub_82ABE640);');if(i<0)throw 'native';
let n=s.slice(i).replace('PPC_FUNC_IMPL(__imp__sub_82ABE640);\nPPC_EXTERN_FUNC(sub_82ABDE48);','').replace(/sub_82ABDE48\(ctx/g,'sub_82ABDE48_o(ctx').replace('PPC_FUNC(sub_82ABE640)','PPC_FUNC(sub_82ABE640_n)').replace('__imp__sub_82ABE640(ctx','sub_82ABE640_o(ctx');
if(process.argv[2]){const [a,b]=process.argv[2].split('=>');if(n.split(a).length!==2)throw 'mutation: '+a;n=n.replace(a,()=>b)}
fs.writeFileSync(D+(process.argv[3]||'t.cpp'),fs.readFileSync('switch/analysis/heap45/head.inc','utf8').replace('../gen42/on/','')+'\nPPC_FUNC(sub_82ABE640_o); PPC_FUNC(sub_82ABDE48_o);\n'+o+n+fs.readFileSync('switch/analysis/mopp55/test.inc','utf8'));
