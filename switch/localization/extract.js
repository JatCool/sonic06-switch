// node extract.js <folder with game/xenon and game/win32>  ->  out/uk (not in git: game text)
const fs = require('fs'), path = require('path'), lib = require('./lib');

const game = process.argv[2];
if (!game) { console.error('usage: node extract.js <game folder>'); process.exit(1); }

const english = {}, others = {};
const add = (data, isEnglish) => {
    const book = lib.readBook(data);
    if (!isEnglish) {
        for (const [key, line] of Object.entries(book.lines)) ((others[book.name] ??= {})[key] ??= []).push(line.text);
        return;
    }
    for (const [key, line] of Object.entries(book.lines)) (english[book.name] ??= {})[key] = line;
};

fs.mkdirSync(lib.fontFiles, { recursive: true });
for (const platform of ['xenon', 'win32'])
    for (const archive of ['text.arc', 'event.arc']) {
        const file = path.join(game, platform, 'archives', archive);
        if (!fs.existsSync(file)) continue;
        for (const [name, data] of lib.readArchive(file, /\.[efgis]\.mst$|\.(pfi|ftm)$/)) {
            if (!name.endsWith('.mst')) fs.writeFileSync(path.join(lib.fontFiles, path.basename(name)), data);
            else if (!/msg_hint_ps3|staff/.test(name)) add(data, name.endsWith('.e.mst'));
        }
    }

fs.writeFileSync(lib.englishFile, JSON.stringify(english, null, 1));
fs.writeFileSync(lib.othersFile, JSON.stringify(others));
for (const [book, lines] of Object.entries(english)) console.log(book, Object.keys(lines).length);
