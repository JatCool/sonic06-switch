// Splits a console's pgo.bin (MARATHON_SWITCH_PGO=generate) into .gcda files for the compiler: node pgo_finish.js <pgo.bin> <folder>
// The console writes no summary, and without the largest count of the program (sum_max) GCC takes every block that ran
// at least once for a hot one. (gcov-tool merge-stream drops the summary, so it is of no use here.)
const fs = require('fs');
const [, , input, out] = process.argv, b = fs.readFileSync(input), u = i => b.readUInt32LE(i);
let i = 0, max = 0n, functions = 0, ran = 0; const hot = [], files = [];
while (i < b.length) {
    if (u(i) !== 0x6763666e) throw `no "gcfn" at ${i}`; // magic, version, length, name
    const name = b.toString('latin1', i + 12, i + 12 + u(i + 8)).replace(/\0+$/, ''); i += 12 + u(i + 8);
    if (u(i) !== 0x67636461) throw `no "gcda" at ${i}`; files.push([name, i]); i += 16; // magic, version, stamp, checksum
    for (; i < b.length && u(i) !== 0 && u(i) !== 0x6763666e; ) {
        const tag = u(i), length = b.readInt32LE(i + 4), data = i + 8; i = data + Math.max(length, 0); // negative: all zero
        if (tag === 0x01000000) functions++;
        else if (tag === 0x01a10000) { let most = 0n; for (let k = data; k < i; k += 8) { const v = b.readBigUInt64LE(k); if (v > most) most = v; } if (most) ran++; if (most > max) { max = most; hot.push(`${most} in ${name}`); } }
        else throw `tag ${tag.toString(16)} at ${data - 8}`;
    }
    if (i < b.length && u(i) === 0) i += 4; // end of a gcda
    files.at(-1).push(i);
}
const summary = Buffer.alloc(16); // after the header: tag, length, runs, sum_max
[0xa1000000, 8, 1, Number(max > 0xFFFFFFFFn ? 0xFFFFFFFFn : max)].forEach((v, k) => summary.writeUInt32LE(v, k * 4));
fs.mkdirSync(out, { recursive: true });
for (const [name, from, to] of files) fs.writeFileSync(out + '/' + name, Buffer.concat([b.subarray(from, from + 16), summary, b.subarray(from + 16, to)]));
console.log(`${files.length} files, ${functions} functions, ${ran} ran, largest count ${hot.at(-1)}, ${b.length} bytes`);
