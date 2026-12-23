// Our letters have to stand on the same line, be as high, as wide and as thick as the Latin letters next to them.
//   node check_fonts.js [folder with the game's "win32", "xenon" and "common"]   (without it only the port's own fonts)
// Also draws lines with both alphabets to out/uk/fonts.pgm: look at them, numbers do not show everything.
const fs = require('fs'), path = require('path');
const { portFont, sheets, letters, twins } = require('./fonts.js');
const game = process.argv[2];
let errors = 0;

function compare(font, pairs, tolerance, measure) {
    for (const [ours, latin] of pairs) {
        const a = measure(ours), b = measure(latin);
        for (const key in b) {
            const bad = !(Math.abs(a[key] - b[key]) <= tolerance);
            errors += bad;
            if (bad) console.log(`ERROR ${font}: ${key} of "${ours}" is ${a[key].toFixed(2)}, of Latin "${latin}" ${b[key].toFixed(2)}`);
        }
    }
}
// Н, п and х are drawn only to be compared: the game shows its own H and x. All other straight letters are drawn with the same numbers.
const PAIRS = [['Н', 'H'], ['п', 'n']];

const STEP = 0.1;
for (const isBold of [false, true]) {
    const { glyph } = portFont(isBold), name = isBold ? 'newrodin' : 'rodin';
    const measure = c => {
        const g = glyph(c, true), inside = (x, y) => g.at((x - g.x0) / (g.x1 - g.x0), (y - g.y0) / (g.y1 - g.y0)) > 0.5;
        let top = Infinity, bottom = -Infinity, left = Infinity, right = -Infinity, stem = 0;
        for (let y = g.y0; y < g.y1; y += STEP)
            for (let x = g.x0; x < g.x1; x += STEP)
                if (inside(x, y)) { top = Math.min(top, y); bottom = Math.max(bottom, y); left = Math.min(left, x); right = Math.max(right, x); }
        for (let x = left; inside(x + STEP, bottom - 3); x += STEP) stem += STEP;
        return { top, bottom, left, right, stem, alpha: g.alpha * 10, 'space after': g.advance - right };
    };
    compare(name, PAIRS, 0.4, measure);

    // Every other letter: on the line (a tail may hang below it) and not higher than the capital with its mark.
    const H = measure('H');
    for (const c of letters.filter(c => /[а-яєґї]/i.test(c))) {
        const m = measure(c), hangs = /[дцщруфҐґ]/i.test(c);
        if (m.bottom < H.bottom - 0.4 || !hangs && m.bottom > H.bottom + 0.6) { errors++; console.log(`ERROR ${name}: "${c}" ends at ${m.bottom.toFixed(2)}, the line is at ${H.bottom.toFixed(2)}`); }
    }
}

if (game) {
    [['font', 'fontmap', 'pf20_ff'], ['font2', 'font2map', 'pf20_ff2'], ['font3', 'font3map', 'pf20_ff3']].forEach(([texture, map, widths], i) => {
        const dds = fs.readFileSync(path.join(game, 'win32/text', texture + '.dds')), ftm = fs.readFileSync(path.join(game, 'xenon/text', map + '.ftm')).subarray(32);
        const pfi = fs.readFileSync(path.join(game, 'common/text', widths + '.pfi')), { w, h, advance, pixel } = sheets[i], page = ftm.readUInt32BE(20);
        compare(texture, PAIRS, 0.75, c => {
            const isOurs = letters.includes(c), code = c.charCodeAt(0), column = ftm[page + code * 4], row = ftm[page + code * 4 + 1];
            const at = isOurs ? (x, y) => pixel(c, x, y) / 255 : (x, y) => dds[128 + (row * h + y) * dds.readUInt32LE(16) + column * w + x] / 255;
            let column1 = 0, first = 0;
            while (![...Array(h).keys()].some(y => at(column1, y) > 0.5)) column1++;
            const stem = [...Array(h).keys()].map(y => at(column1 + 1, y)), height = stem.reduce((sum, v) => sum + v);
            while (stem[first] < 0.02) first++;
            const top = first + 1 - stem[first], line = Math.round(top + height) - 3;
            let ink = 0, left = -1, right = 0;
            for (let x = 0; x < w; x++) {
                const value = at(x, line);
                ink += value;
                if (value > 0.02 && left < 0) left = x + 1 - value;
                if (value > 0.02) right = x + value;
            }
            return { top, bottom: top + height, left, right, 'both stems': ink, width: isOurs ? Math.round(advance(c)) : pfi[16 + code - 32] };
        });
    });
}

const W = 1000, H = 44, LINES = ['ЗАВАНТАЖЕННЯ LOADING ПРОДОВЖИТИ OPTIONS', 'Їжак ґречно з’їв щось: Ґанок, Йод Hedgehog', 'АБВГҐДЕЄЖЗИІЇЙКЛМНОПРСТУФХЦЧШЩЬЮЯ', 'абвгґдеєжзиіїйклмнопрстуфхцчшщьюя abcdefgh'];
const image = Buffer.alloc(W * H * LINES.length * 2);
[false, true].forEach((isBold, f) => LINES.forEach((line, i) => portFont(isBold).text(line, 27, 6, (f * LINES.length + i) * H + 8, (x, y, a) => { if (x < W && y >= 0) image[y * W + x] = Math.max(image[y * W + x], a * 255); })));
const out = path.join(__dirname, '../../out/uk');
fs.mkdirSync(out, { recursive: true });
fs.writeFileSync(path.join(out, 'fonts.pgm'), Buffer.concat([Buffer.from(`P5 ${W} ${image.length / W} 255\n`), image]));

console.log(`${errors} errors in ${game ? 5 : 2} fonts, picture: out/uk/fonts.pgm`);
process.exit(errors ? 1 : 0);
