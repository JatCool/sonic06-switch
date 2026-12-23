// The port's two menu fonts with our letters in them, as ukrainian_patches.cpp puts them together. For check_fonts.js and ../boot_screen.
const fs = require('fs'), path = require('path');
const root = path.join(__dirname, '../..'), font = path.join(root, 'MarathonRecompResources/font');
const atlas = fs.readFileSync(path.join(font, 'im_font_atlas.bin')), texels = fs.readFileSync(path.join(font, 'im_font_atlas.dds')).subarray(148);
const code = fs.readFileSync(path.join(root, 'MarathonRecomp/patches/ukrainian_patches.cpp'), 'utf8');

const constant = name => parseFloat(code.match(new RegExp(`\\b${name} = ([\\d.]+)f?`))[1]);
const ALPHA = constant('ALPHA') / 255, SCALE = constant('SCALE'), PADDING = constant('PADDING'), CELL_BASELINE = constant('BASELINE');
const twin = name => [...JSON.parse('"' + code.match(new RegExp(`\\b${name} += u"([^"]+)"`))[1] + '"')];
const latin = twin('LATIN'), twins = Object.fromEntries(twin('CYRILLIC').map((c, i) => [c, latin[i]]));

// uk_fonts.bin: font, font2, font3 (the game's), rodin, newrodin (the port's)
const bin = fs.readFileSync(path.join(__dirname, 'uk_fonts.bin')), count = bin.readUInt16LE(0);
const letters = Array.from({ length: count }, (_, i) => String.fromCharCode(bin.readUInt16LE(2 + i * 2)));
const sheets = [];
for (let o = 2 + count * 2; o < bin.length;) {
    const w = bin.readUInt16LE(o), h = bin.readUInt16LE(o + 2), size = w * h, pixels = o + 4 + count * 2, advances = o + 4;
    sheets.push({ w, h, advance: c => bin.readUInt16LE(advances + letters.indexOf(c) * 2) / 64, pixel: (c, x, y) => x < 0 || y < 0 || x >= w || y >= h ? 0 : bin[pixels + letters.indexOf(c) * size + y * w + x] });
    o = pixels + size * count;
}

// The atlas: a 40-byte ImFontGlyph for each character, from the space on; its second font is Rodin, the third New Rodin.
const starts = [];
for (let o = 0; o + 120 < atlas.length; o += 4)
    if ([32, 33, 34].every((c, i) => atlas.readUInt32LE(o + i * 40) >>> 2 === c)) starts.push(o);

const median = (a, b, c) => Math.max(Math.min(a, b), Math.min(Math.max(a, b), c));
function bilinear(u, v, read) {
    const x = Math.floor(u - 0.5), y = Math.floor(v - 0.5), fx = u - 0.5 - x, fy = v - 0.5 - y;
    return read(x, y) * (1 - fx) * (1 - fy) + read(x + 1, y) * fx * (1 - fy) + read(x, y + 1) * (1 - fx) * fy + read(x + 1, y + 1) * fx * fy;
}

function portFont(isBold) {
    const latinGlyphs = {}, sheet = sheets[isBold ? 4 : 3], baseline = constant(isBold ? 'NEW_RODIN_BASELINE' : 'RODIN_BASELINE');
    for (let o = starts[isBold ? 2 : 1], c; c = atlas.readUInt32LE(o) >>> 2, c < 0x100 && !latinGlyphs[c]; o += 40)
        latinGlyphs[c] = Array.from({ length: 9 }, (_, i) => atlas.readFloatLE(o + 4 + i * 4));

    // Box in font units (24 to the size) and the value of the distance field, 0..1, at a point of it. own: our drawing even if the game has the letter.
    const glyph = (c, own) => {
        const g = latinGlyphs[(!own && twins[c] || c).charCodeAt(0)];
        if (g) {
            const [advance, x0, y0, x1, y1, u0, v0, u1, v1] = g;
            const alpha = texels[(Math.floor((v0 + v1) * 512) * 2048 + Math.floor((u0 + u1) * 1024)) * 4 + 3] / 255;
            return { alpha, advance, x0, y0, x1, y1, at: (u, v) => median(...[0, 1, 2].map(i => bilinear((u0 + (u1 - u0) * u) * 2048, (v0 + (v1 - v0) * v) * 1024, (x, y) => texels[(y * 2048 + x) * 4 + i] || 0))) / 255 };
        }
        const x0 = -PADDING / SCALE, y0 = baseline - CELL_BASELINE - PADDING / SCALE;
        return { alpha: ALPHA, advance: sheet.advance(c) / SCALE, x0, y0, x1: x0 + sheet.w / SCALE, y1: y0 + sheet.h / SCALE, at: (u, v) => bilinear(u * sheet.w, v * sheet.h, (x, y) => sheet.pixel(c, x, y)) / 255 };
    };

    // Returns the width; put(x, y, coverage) for each pixel.
    const text = (string, size, x, y, put) => {
        const s = size / 24, begin = x;
        for (const c of string) {
            const g = glyph(c);
            if (put && c !== ' ')
                for (let py = Math.floor(y + g.y0 * s); py < y + g.y1 * s; py++)
                    for (let px = Math.floor(x + g.x0 * s); px < x + g.x1 * s; px++) {
                        const u = (px + 0.5 - x - g.x0 * s) / ((g.x1 - g.x0) * s), v = (py + 0.5 - y - g.y0 * s) / ((g.y1 - g.y0) * s);
                        if (u >= 0 && u <= 1 && v >= 0 && v <= 1) put(px, py, Math.min(1, Math.max(0, (g.at(u, v) - 0.5) * 2 * PADDING * s / SCALE + 0.5)) * g.alpha);
                    }
            x += g.advance * s;
        }
        return x - begin;
    };
    return { glyph, text };
}
module.exports = { portFont, sheets, letters, twins };
