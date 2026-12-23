// Reads the game's archives and text books, and the translation. Used by extract.js, build.js and check.js.
const fs = require('fs'), path = require('path'), zlib = require('zlib');

const root = path.join(__dirname, '../..');
exports.englishFile = path.join(root, 'out/uk/english.json');
exports.othersFile = path.join(root, 'out/uk/others.json');
exports.fontFiles = path.join(root, 'out/uk/fonts');
exports.textDir = path.join(__dirname, 'text');

// U8 archive with zlib entries: node = type and name offset, offset, packed size, size.
exports.readArchive = (file, filter) => {
    const data = fs.readFileSync(file), nodes = data.readUInt32BE(4), count = data.readUInt32BE(nodes + 8), names = nodes + count * 16;
    const directories = [{ end: count, name: '' }], result = new Map();
    for (let i = 1; i < count; i++) {
        while (i >= directories.at(-1).end) directories.pop();
        const node = nodes + i * 16, start = names + (data.readUInt32BE(node) & 0xffffff);
        const name = data.toString('latin1', start, data.indexOf(0, start));
        const [offset, packed, size] = [4, 8, 12].map(o => data.readUInt32BE(node + o));
        if (data[node]) { directories.push({ end: packed, name }); continue; }
        const full = [...directories.map(d => d.name).filter(Boolean), name].join('/');
        if (!filter.test(full)) continue;
        const entry = data.subarray(offset, offset + packed);
        result.set(full, size && size !== packed ? zlib.inflateSync(entry) : entry);
    }
    return result;
};

// Text book (.mst): BINA header, then WTXT, name, count, and {key, text, variables} for each line.
exports.readBook = file => {
    const data = file.subarray(32);
    if (data.toString('latin1', 0, 4) !== 'WTXT') throw Error('not a text book');
    const ascii = o => data.toString('latin1', o, data.indexOf(0, o));
    const wide = o => { let s = '', c; for (; c = data.readUInt16BE(o); o += 2) s += String.fromCharCode(c); return s; };
    const lines = {};
    for (let i = 0; i < data.readUInt32BE(8); i++) {
        const [key, text, variables] = [0, 4, 8].map(o => data.readUInt32BE(12 + i * 12 + o));
        lines[ascii(key)] = { text: wide(text), variables: variables ? ascii(variables) : '' };
    }
    return { name: ascii(data.readUInt32BE(4)), lines };
};

// text/<book>[.<part>].json: { key: translation }. Returns { "book/key": translation }.
exports.readTranslation = () => {
    const result = {};
    for (const file of fs.readdirSync(exports.textDir).filter(f => f.endsWith('.json'))) {
        const lines = JSON.parse(fs.readFileSync(path.join(exports.textDir, file), 'utf8'));
        for (const [key, text] of Object.entries(lines)) {
            const name = file.split('.')[0] + '/' + key;
            if (name in result) throw Error(`${file}: ${name} is translated twice`);
            result[name] = text;
        }
    }
    return result;
};

// A translator's file: { number: translation }; the numbers and keys are in the .txt next to it. Returns { "book/key": translation }.
exports.batchDir = path.join(root, 'out/uk/batches');
exports.readBatch = file => {
    const lines = JSON.parse(fs.readFileSync(file, 'utf8')), result = {}, missing = [];
    for (const [, number, keys] of fs.readFileSync(file.replace(/\.uk\.json$/, '.txt'), 'utf8').matchAll(/^#(\d+) ([^{\n]+)/gm)) {
        if (!lines[number]) missing.push(number);
        else for (const key of keys.trim().split(' ')) result[key] = lines[number];
    }
    if (missing.length) throw Error(`${file}: no translation for ${missing.join(' ')}`);
    return result;
};
