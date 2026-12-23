// Splits the untranslated lines into batches for translators and puts their work back. Equal lines are given once.
// node batch.js make <name> <book,book...> <words per batch>  ->  out/uk/batches/<name>NN.txt
//   A translator writes <name>NN.uk.json next to it: { "number": "translation" }. Check it: node check.js <file.uk.json>
// node batch.js merge <file.uk.json>...  ->  text/<book>.json
const fs = require('fs'), path = require('path'), lib = require('./lib');
const [command, ...args] = process.argv.slice(2);
const english = JSON.parse(fs.readFileSync(lib.englishFile, 'utf8'));
const translation = lib.readTranslation();

const save = lines => {
    const books = {};
    for (const [name, text] of Object.entries(lines)) (books[name.split('/')[0]] ??= {})[name.split('/')[1]] = text;
    for (const [book, added] of Object.entries(books)) {
        const file = path.join(lib.textDir, book + '.json');
        const all = { ...(fs.existsSync(file) ? JSON.parse(fs.readFileSync(file, 'utf8')) : {}), ...added };
        const order = Object.keys(english[book]);
        const sorted = Object.keys(all).sort((a, b) => order.indexOf(a) - order.indexOf(b));
        fs.writeFileSync(file, JSON.stringify(Object.fromEntries(sorted.map(key => [key, all[key]])), null, 1) + '\n');
    }
    console.log(Object.keys(lines).length, 'lines saved');
};

if (command === 'make') {
    const [name, books, words] = args;
    const others = JSON.parse(fs.readFileSync(lib.othersFile, 'utf8')), groups = new Map();
    for (const book of books.split(','))
        for (const [key, line] of Object.entries(english[book]))
            if (!(`${book}/${key}` in translation) && line.text.trim()) {
                const group = groups.get(line.text) ?? { keys: [], line, french: others[book]?.[key]?.[0] };
                group.keys.push(`${book}/${key}`);
                groups.set(line.text, group);
            }
    const batches = [[]];
    let size = 0, number = 0;
    for (const [text, { keys, line, french }] of groups) {
        const count = text.split(/\s+/).length;
        if (size && size + count > words) { batches.push([]); size = 0; }
        size += count;
        const variables = line.variables.split(/,(?![^(]*\))/).filter(v => v && !v.startsWith('sound'));
        batches.at(-1).push(`#${++number} ${keys.join(' ')}${variables.length ? ' {' + variables + '}' : ''}\nEN ${JSON.stringify(text)}\nFR ${JSON.stringify(french ?? '')}\n`);
    }
    fs.mkdirSync(lib.batchDir, { recursive: true });
    batches.forEach((batch, i) => fs.writeFileSync(path.join(lib.batchDir, `${name}${String(i + 1).padStart(2, '0')}.txt`), batch.join('')));
    console.log(`${name}: ${number} lines, ${batches.length} batches`);
} else if (command === 'merge') {
    for (const file of args) save(lib.readBatch(file));
} else if (command === 'same') { // lines equal to ones already translated
    const known = {}, lines = {};
    for (const [name, text] of Object.entries(translation)) { const [book, key] = name.split('/'); if (english[book]?.[key]) known[english[book][key].text] ??= text; }
    for (const [book, all] of Object.entries(english)) for (const [key, line] of Object.entries(all))
        if (!(`${book}/${key}` in translation) && line.text in known) lines[`${book}/${key}`] = known[line.text];
    save(lines);
} else { console.error('usage: see the top of the file'); process.exitCode = 1; }
