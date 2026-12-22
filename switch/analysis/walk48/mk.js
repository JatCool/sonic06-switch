// t.cpp = recompiled walkers (from gen42/walk/t.cpp) + native ones from guest_math_switch.cpp + test
const fs=require('fs');const old=fs.readFileSync('out/analysis/gen42/walk/t.cpp','utf8').replace(/\r\n/g,'\n');const g=fs.readFileSync('MarathonRecomp/os/switch/guest_math_switch.cpp','utf8').replace(/\r\n/g,'\n');
const a=g.indexOf('// The long lists (scene objects'),b=g.indexOf("// Havok's MOPP ray cast");if(a<0||b<0)throw 1;
const top=old.slice(0,old.indexOf('// Effect manager walks'));let nat=g.slice(a,b);
if(process.argv[2]==='mut')nat=nat.replace(process.argv[3],()=>process.argv[4]);
fs.writeFileSync(process.argv[5]||'out/analysis/walk48/t.cpp','#include <algorithm>\n#include <atomic>\n#include <mutex>\n#include <chrono>\n'+top.replace('../off/','../gen42/off/')+nat+fs.readFileSync('out/analysis/walk48/main.inc','utf8'));
