// profile.bin keeps every profile of a run (sample / 1000 = its number): writes one file per profile.
// node split_profile.js <profile.bin> <output prefix>   ->   <prefix>0.bin, <prefix>1.bin, ...
const fs = require('fs'), [,, input, prefix] = process.argv, data = fs.readFileSync(input), profiles = [];
for (let p = 0; p + 68 <= data.length; p += 68)
    (profiles[Math.floor(data.readUInt32LE(p) / 1000)] ??= []).push(data.subarray(p, p + 68));
profiles.forEach((records, i) => { fs.writeFileSync(`${prefix}${i}.bin`, Buffer.concat(records)); console.log(`${prefix}${i}.bin`, records.length, 'stacks'); });
