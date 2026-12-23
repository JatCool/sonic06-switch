// node build.js: text/*.json -> uk_text.bin ("book/key\0text\0" repeated), embedded in the game by CMake.
const fs = require('fs'), path = require('path'), lib = require('./lib');

const lines = Object.entries(lib.readTranslation()).sort(([a], [b]) => (a < b ? -1 : 1));
fs.writeFileSync(path.join(__dirname, 'uk_text.bin'), lines.map(([name, text]) => `${name}\0${text}\0`).join(''));
console.log(lines.length, 'lines');
