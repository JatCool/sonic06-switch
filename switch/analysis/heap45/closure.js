const fs=require('fs');const G='out/analysis/gen42/on/';const fn={};
for(const f of fs.readdirSync(G).filter(x=>/^ppc_recomp\.\d+\.cpp$/.test(x))){const t=fs.readFileSync(G+f,'utf8');const re=/PPC_FUNC_IMPL\(__imp__(\w+)\) \{[\s\S]*?\n\}/g;let m;while(m=re.exec(t))fn[m[1]]=m[0]}
const roots=process.argv.slice(2),seen=new Set(),miss=new Set(),q=[...roots];
while(q.length){const n=q.pop();if(seen.has(n))continue;if(!fn[n]){miss.add(n);continue}seen.add(n);for(const m of fn[n].matchAll(/\b(\w+)\(ctx, base\)/g))q.push(m[1])}
let h='',b='';for(const n of [...seen].sort()){h+=`PPC_FUNC(${n});\n`;b+=fn[n].replace(`PPC_FUNC_IMPL(__imp__${n})`,`PPC_FUNC(${n})`)+'\n'}
fs.writeFileSync('out/analysis/heap45/heap.inc',h+b);console.log(seen.size,'functions; missing:',[...miss].join(' '));
const callers={};for(const n in fn)for(const m of fn[n].matchAll(/\b(sub_\w+)\(ctx, base\)/g))(callers[m[1]]??=new Set).add(n);
for(const n of ['sub_82534E78','sub_82534FE0','sub_82534860','sub_82536420','sub_82536708','sub_82535B38'])console.log(n,'<-',[...(callers[n]||[])].join(' '));
