// node check.js: compares the translation with the English text from extract.js. Exit code 1 if anything is wrong.
const fs = require('fs'), path = require('path'), lib = require('./lib');

const english = JSON.parse(fs.readFileSync(lib.englishFile, 'utf8'));
const batch = process.argv.find(arg => arg.endsWith('.uk.json')); // one translator's file instead of everything
const translation = batch ? lib.readBatch(batch) : lib.readTranslation();
const OWN_BOOKS = ['port', 'config', 'achievements'];
const others = JSON.parse(fs.readFileSync(lib.othersFile, 'utf8')); // widest row is what fits for sure
const MAX_WIDTH = 690, MAX_ROWS = 4; // of the dialogue window, main font

// Character widths of the main font: the game's, then ours.
const pfi = fs.readFileSync(path.join(lib.fontFiles, 'pf20_ff.pfi')), widths = {};
for (let c = pfi.readUInt16BE(12); c <= pfi.readUInt16BE(14); c++) widths[c] = pfi[pfi.readUInt32BE(4) + c - pfi.readUInt16BE(12)];
const fonts = fs.readFileSync(path.join(__dirname, 'uk_fonts.bin')), count = fonts.readUInt16LE(0);
for (let i = 0; i < count; i++) widths[fonts.readUInt16LE(2 + i * 2)] = Math.round(fonts.readUInt16LE(2 + count * 2 + 4 + i * 2) / 64);
const width = row => [...row].reduce((sum, c) => sum + (widths[c.charCodeAt(0)] ?? 28), 0);
const widest = text => Math.max(...text.split(/[\n\f]/).map(width));
const rows = text => Math.max(...text.split('\f').map(page => page.trimEnd().split('\n').length));

// One-row lines sit in boxes whose size we don't know. What surely fits: the widest line of the same kind
// (same book, same case, same key without its number) in the languages of the game.
const kind = (book, key, text) => [book, text === text.toUpperCase(), key.endsWith('_c'), book === 'msg_system' && key.replace(/\d.*|_(360|ps3).*/, '')].join();
const room = {};
for (const [book, lines] of Object.entries(others))
    for (const [key, texts] of Object.entries(lines))
        for (const text of texts) if (rows(text) === 1) room[kind(book, key, text)] = Math.max(room[kind(book, key, text)] ?? 0, widest(text));

let errors = 0;
const tight = [];
const fail = (name, message) => { errors++; console.log(`${name}: ${message}`); };

for (const [name, text] of Object.entries(translation)) {
    const [book, key] = name.split('/');
    for (const c of new Set(text)) if (c > '\x7e' && !widths[c.charCodeAt(0)]) fail(name, `no letter in the font: ${c}`);
    if (/[ыэъёЫЭЪЁ]/.test(text)) fail(name, 'Russian letters');
    if (/[А-ЩЬЮЯҐЄІЇа-щьюяґєії][A-Za-z]|[A-Za-z][А-ЩЬЮЯҐЄІЇа-щьюяґєії]/.test(text)) fail(name, 'Latin and Cyrillic letters in one word');
    if (/[а-щьюяґєії]['`][а-щьюяґєії]/i.test(text)) fail(name, 'use ’ as the apostrophe');
    if (OWN_BOOKS.includes(book)) continue;

    const original = english[book]?.[key]?.text;
    if (original === undefined) { fail(name, 'no such line in the game'); continue; }
    if (text.split('$').length !== original.split('$').length) fail(name, 'different number of $');
    if (rows(text) > Math.max(MAX_ROWS, rows(original))) fail(name, `${rows(text)} rows on a page`);
    if (widest(text) > Math.max(MAX_WIDTH, widest(original))) fail(name, `${widest(text)} px wide`);

    const most = Math.max(room[kind(book, key, text)] ?? 0, widest(original));
    if (rows(text) === 1 && widest(text) > most) tight.push(`${name}: ${widest(text)} px, others up to ${most}: ${text}`);
}

if (process.argv.includes('--fit')) console.log(tight.join('\n'));

let total = 0, done = 0;
for (const [book, lines] of Object.entries(english)) {
    const keys = Object.keys(lines), ready = keys.filter(key => `${book}/${key}` in translation).length;
    total += keys.length; done += ready;
    if (process.argv.includes('--progress')) console.log(`${book}: ${ready}/${keys.length}`);
}
console.log(`${done} of ${total} lines translated, ${errors} errors, ${tight.length} wider than in other languages (--fit)`);
process.exitCode = errors ? 1 : 0;
