// node cube.js <old GLSL dir> <new GLSL dir> (spirv_to_dksh.ps1 -KeepGlsl before and after perf58)
// The new "cube" keeps the direction itself. That is right only if a shader does nothing to the face coordinates but
// the usual "(t, s) / |major axis| + 1.5": check it for every cube fetch of the old shaders.
const fs = require('fs'), [, , OLD, NEW] = process.argv;
let ok = 0, fetches = 0; const bad = [];
for (const f of fs.readdirSync(OLD).filter(x => x.endsWith('.frag.glsl'))) {
    const t = fs.readFileSync(`${OLD}/${f}`, 'utf8'), w = fs.readFileSync(`${NEW}/${f}`, 'utf8');
    const count = s => (s.match(/texture\(samplerCube/g) || []).length;
    if (count(t) !== count(w)) bad.push([f, 'fetches', count(t), count(w)]);
    if (!count(t)) continue;
    fetches += count(t);
    // Value of one component of a variable at `end`, through plain copies and vec4(...) constructors.
    let end = 0;
    const value = (v, c, depth = 0) => {
        if (depth > 6) return `${v}.${c}`;
        const parts = [...t.slice(0, end).matchAll(new RegExp(`\\b${v}\\.${c} = (.*);`, 'g'))].map(m => m[1]);
        const whole = [...t.slice(0, end).matchAll(new RegExp(`(?:vec4|vec3|vec2|float) ${v} = (.*);`, 'g'))].map(m => m[1]);
        const d = parts.at(-1) ?? whole.at(-1);
        if (d === undefined) return `${v}.${c}`;
        let m;
        if (/^_\d+$/.test(d)) return parts.length ? value(d, 'x', depth + 1) : value(d, c, depth + 1);
        if ((m = /^(_\d+)\.(\w)$/.exec(d))) return value(m[1], m[2], depth + 1);
        if ((m = /^vec4\(([^()]*)\)$/.exec(d))) { const a = m[1].split(',')['xyzw'.indexOf(c)].trim(), q = a.split('.'); return value(q[0], q[1] ?? 'x', depth + 1); }
        return d;
    };
    const major = [...t.matchAll(/uint\(clamp\(max\((_\d+), \1\), 0\.0, 5\.0\)\)/g)].length;
    let found = 0;
    for (const m of t.matchAll(/(?:vec4\(([^()]*)\)|(_\d+))\.(yx|xy) \* (_\d+)\.(\w)\5/g)) {
        end = m.index;
        const scale = /^clamp\(1\.0 \/ abs\((_\d+)(?:\.(\w))?\), -3\.40/.exec(value(m[4], m[5]));
        if (!scale) continue;
        const axis = m[1] ? value(m[1].split(',')[2].trim(), 'x') : value(m[2], 'z');
        if (value(scale[1], scale[2] ?? 'x') !== axis || !/1\.5/.test(t.slice(m.index, m.index + 400))) { bad.push([f, m[0], axis]); continue; }
        found++;
    }
    if (found !== major) bad.push([f, 'coordinates', found, 'faces', major]); else ok += found;
}
console.log(`cube fetches ${fetches}, standard ${ok}, other ${bad.length}`);
for (const b of bad) console.log(b.join(' | '));
process.exit(bad.length || ok !== fetches ? 1 : 0);
