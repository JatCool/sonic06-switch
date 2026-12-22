// Draws the Nintendo button glyphs for MarathonRecompResources/bc_diff/button_bc_diff_switch*.bin.
// Menus map face buttons by label, gameplay by position (physical B = Xbox A): the button font has both
// variants, loading tips only describe gameplay.
//   node make_switch_button_diff.js <game>/xenon/archives/text.arc <game>/win32/archives/sprite.arc <work dir>
//   tools/bc_diff (host build): bc_diff <work dir>/old <work dir>/new button_bc_diff_switch.bin
//                               bc_diff <work dir>/gameplay/old <work dir>/gameplay/new button_bc_diff_switch_gameplay.bin
// The work dir holds game textures: keep it outside the repository.
const fs = require('fs'), path = require('path'), zlib = require('zlib'), assert = require('assert');
const [textArc, spriteArc, work] = process.argv.slice(2);

function arcFile(arc, name) {
    const b = fs.readFileSync(arc), root = b.readUInt32BE(4), n = b.readUInt32BE(root + 8), names = root + n * 16;
    for (let i = 1; i < n; i++) {
        const o = root + i * 16, s = names + b.readUIntBE(o + 1, 3);
        if (b[o] || b.toString('latin1', s, b.indexOf(0, s)) !== name) continue;
        const d = b.readUInt32BE(o + 4), c = b.readUInt32BE(o + 8);
        return c ? zlib.inflateSync(b.subarray(d, d + c)) : b.subarray(d, d + b.readUInt32BE(o + 12));
    }
    throw new Error(name + ' not found in ' + arc);
}

// Stroke letters in a 1x1 box.
const arc = (cx, cy, r) => Array.from({ length: 9 }, (_, i) => [cx + r * Math.sin(i * Math.PI / 8), cy - r * Math.cos(i * Math.PI / 8)]);
const font = {
    A: [[[0, 1], [.5, 0], [1, 1]], [[.2, .65], [.8, .65]]],
    B: [[[0, 0], [0, 1]], [[0, 0], ...arc(.7, .24, .24), [0, .48]], [[0, .48], ...arc(.74, .74, .26), [0, 1]]],
    X: [[[0, 0], [1, 1]], [[1, 0], [0, 1]]],
    Y: [[[0, 0], [.5, .5], [1, 0]], [[.5, .5], [.5, 1]]],
    L: [[[.1, 0], [.1, 1], [.95, 1]]],
    R: [[[0, 1], [0, 0], ...arc(.68, .27, .27), [0, .54]], [[.5, .54], [1, 1]]],
    Z: [[[0, 0], [1, 0], [0, 1], [1, 1]]],
    '+': [[[.5, 0], [.5, 1]], [[0, .5], [1, .5]]],
    '-': [[[0, .5], [1, .5]]],
};

function segmentDistance(px, py, ax, ay, bx, by) {
    const dx = bx - ax, dy = by - ay;
    const t = Math.max(0, Math.min(1, ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy || 1)));
    return Math.hypot(px - ax - t * dx, py - ay - t * dy);
}

// Text centred on (cx, cy); returns a "is this point inked" test.
function text(str, cx, cy, w, h, gap, thick) {
    let x = cx - (str.length * w + (str.length - 1) * gap) / 2;
    const segments = [];
    for (const c of str) {
        for (const line of font[c])
            for (let i = 1; i < line.length; i++)
                segments.push([x + line[i - 1][0] * w, cy - h / 2 + line[i - 1][1] * h, x + line[i][0] * w, cy - h / 2 + line[i][1] * h]);
        x += w + gap;
    }
    return (px, py) => segments.some(s => segmentDistance(px, py, ...s) <= thick / 2);
}

// Signed distance to a box with per-corner radii [tl, tr, br, bl].
function box(x0, y0, x1, y1, radii) {
    return (px, py) => {
        const right = px > (x0 + x1) / 2, bottom = py > (y0 + y1) / 2;
        const r = radii[bottom ? (right ? 2 : 3) : (right ? 1 : 0)];
        const qx = Math.abs(px - (x0 + x1) / 2) - (x1 - x0) / 2 + r, qy = Math.abs(py - (y0 + y1) / 2) - (y1 - y0) / 2 + r;
        return Math.hypot(Math.max(qx, 0), Math.max(qy, 0)) + Math.min(Math.max(qx, qy), 0) - r;
    };
}

// 4x4 supersampled RGBA of one pixel; shade(x, y) returns [r, g, b] or null.
function sample(x, y, shade) {
    const sum = [0, 0, 0];
    let hits = 0;
    for (let j = 0; j < 4; j++)
        for (let i = 0; i < 4; i++) {
            const c = shade(x + (i + .5) / 4, y + (j + .5) / 4);
            if (c) { hits++; c.forEach((v, k) => sum[k] += v); }
        }
    return hits ? [...sum.map(v => v / hits), hits * 255 / 16] : [0, 0, 0, 0];
}

const INK = [40, 40, 46];
const face = y => { const v = 250 - 1.2 * Math.max(0, y); return [v, v, v]; };

// A light button with a dark outline, a drop shadow and a dark label.
function button(shape, label, top) {
    return (x, y) => {
        const d = shape(x, y);
        if (d <= -1.2) return label(x, y) ? INK : face((y - top) / 2);
        if (d <= 0) return [95, 95, 102];
        return shape(x, y - 1.5) <= 0 ? [20, 20, 24] : null;
    };
}

// Positions are g_buttonCropsXenon (ui/imgui_utils.cpp).
const glyphs = [];
['A', 'B', 'X', 'Y'].forEach((c, i) => glyphs.push([i * 28, 0, 28, 28, c, 'round']));
glyphs.push([112, 28, 28, 28, '+', 'round'], [140, 28, 28, 28, '-', 'round']);
glyphs.push([112, 0, 53, 28, 'L', [11, 5, 5, 5]], [168, 0, 53, 28, 'R', [5, 11, 5, 5]]);
glyphs.push([56, 29, 55, 27, 'ZL', [11, 7, 4, 4]], [0, 29, 55, 27, 'ZR', [7, 11, 4, 4]]);

function glyph([x, y, w, h, label, kind]) {
    const cx = x + w / 2, cy = y + h / 2 - 1;
    const round = kind === 'round';
    const shape = round ? (px, py) => Math.hypot(px - cx, py - cy) - 11.5 : box(x + 4, y + 2, x + w - 4, y + h - 3, kind);
    const symbol = label === '+' || label === '-';
    const ink = text(label, cx, cy, symbol ? 11 : 8, symbol ? 11 : 12, 3, 2.6);
    return button(shape, ink, y + 2);
}

const alphaValues = (a0, a1) => [a0, a1, ...(a0 > a1 ? [1, 2, 3, 4, 5, 6].map(i => ((7 - i) * a0 + i * a1) / 7)
    : [...[1, 2, 3, 4].map(i => ((5 - i) * a0 + i * a1) / 5), 0, 255])];
const to565 = p => Math.round(p[0] * 31 / 255) << 11 | Math.round(p[1] * 63 / 255) << 5 | Math.round(p[2] * 31 / 255);
const from565 = c => [(c >> 11) * 255 / 31, (c >> 5 & 63) * 255 / 63, (c & 31) * 255 / 31];
const colourValues = (c0, c1) => {
    const e0 = from565(c0), e1 = from565(c1);
    return [e0, e1, e0.map((v, k) => (2 * v + e1[k]) / 3), e0.map((v, k) => (v + 2 * e1[k]) / 3)];
};
const colourError = (a, b) => (a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 + (a[2] - b[2]) ** 2;
const nearest = (palette, dist) => palette.reduce((best, c, i) => dist(c) < dist(palette[best]) ? i : best, 0);

// BC3: 8-value alpha, colour endpoints from the pair of block colours with the least error.
function encodeBlock(pixels) {
    const out = Buffer.alloc(16);
    const alphas = pixels.map(p => Math.round(p[3]));
    const a0 = Math.max(...alphas), a1 = Math.min(...alphas);
    const alphaPalette = alphaValues(a0, a1);
    let bits = 0n;
    alphas.forEach((a, i) => bits |= BigInt(a0 === a1 ? 0 : nearest(alphaPalette, v => Math.abs(v - a))) << BigInt(3 * i));
    out[0] = a0; out[1] = a1; out.writeUIntLE(Number(bits), 2, 6);

    const visible = pixels.filter(p => p[3] > 0);
    const colours = [...new Set((visible.length ? visible : [[0, 0, 0]]).map(to565))];
    let best = { error: Infinity };
    colours.forEach((c0, i) => colours.slice(i).forEach(c1 => {
        const palette = colourValues(c0, c1);
        const error = visible.reduce((sum, p) => sum + Math.min(...palette.map(c => colourError(c, p))), 0);
        if (error < best.error) best = { error, c0, c1, palette };
    }));
    let indices = 0;
    pixels.forEach((p, i) => indices |= nearest(best.palette, c => colourError(c, p)) << (2 * i));
    out.writeUInt16LE(best.c0, 8); out.writeUInt16LE(best.c1, 10); out.writeUInt32LE(indices >>> 0, 12);
    return out;
}

// RGBA of one texel of a BC3 DDS.
function texel(dds, x, y) {
    const o = 128 + ((y >> 2) * (dds.readUInt32LE(16) / 4) + (x >> 2)) * 16, i = (y & 3) * 4 + (x & 3);
    const alpha = alphaValues(dds[o], dds[o + 1])[Number(BigInt(dds.readUIntLE(o + 2, 6)) >> BigInt(3 * i) & 7n)];
    const colour = colourValues(dds.readUInt16LE(o + 8), dds.readUInt16LE(o + 10))[dds.readUInt32LE(o + 12) >>> (2 * i) & 3];
    return [...colour, alpha];
}

function paint(dds, x0, y0, x1, y1, pixel) {
    const width = dds.readUInt32LE(16);
    assert(dds.toString('latin1', 84, 88) === 'DXT5' && x0 % 4 === 0 && y0 % 4 === 0 && x1 % 4 === 0 && y1 % 4 === 0);
    for (let by = y0; by < y1; by += 4)
        for (let bx = x0; bx < x1; bx += 4) {
            const pixels = Array.from({ length: 16 }, (_, i) => pixel(bx + i % 4, by + (i >> 2)));
            encodeBlock(pixels).copy(dds, 128 + (by / 4 * (width / 4) + bx / 4) * 16);
        }
}

function emit(name, source, edit, variant = '') {
    const patched = Buffer.from(source);
    edit(patched);
    for (const [dir, data] of [[path.join(variant, 'old'), source], [path.join(variant, 'new'), patched]]) {
        fs.mkdirSync(path.join(work, dir), { recursive: true });
        fs.writeFileSync(path.join(work, dir, name), data);
    }
}

// The whole top 56 rows hold the Xbox glyphs; the PlayStation rows below stay as they are.
const fontPicture = arcFile(textArc, 'fontpicture.dds');
for (const [variant, faces] of [['', 'ABXY'], ['gameplay', 'BAYX']]) {
    const draws = glyphs.map((g, i) => {
        const relabelled = i < 4 ? [...g.slice(0, 4), faces[i], g[5]] : g;
        return { g, shade: glyph(relabelled) };
    });
    emit('fontpicture.dds', fontPicture, dds => paint(dds, 0, 0, 256, 56, (px, py) => {
        const hit = draws.find(({ g: [x, y, w, h] }) => px >= x && px < x + w && py >= y && py < y + h);
        return hit ? sample(px, py, hit.shade) : [0, 0, 0, 0];
    }), variant);
}

// Baked face buttons of the loading tips, [Xbox button, centre x, centre y].
const pair = (b0, b1, y, x0 = 217.5, x1 = 252.5) => [[b0, x0, y], [b1, x1, y]];
const tips = {
    sonic01: [...pair('A', 'A', 156), ['X', 217.5, 335]],
    sonic02: pair('X', 'X', 244.5, 216.5, 266.5),
    sonic03: pair('A', 'X', 244, 217.5, 251),
    sonic04: [...pair('A', 'A', 156), ['X', 217.5, 335]],
    sonic05: pair('A', 'A', 156),
    shadow01: [...pair('A', 'A', 156), ...pair('A', 'A', 316, 217.5, 250.5), ...[217.5, 250.5, 282.5, 314.5, 346.5].map(x => ['A', x, 352])],
    shadow02: [...pair('A', 'X', 156, 217.5, 253.5), ...[217.5, 253.5, 291].map(x => ['X', x, 335])],
    shadow03: [],
    shadow04: [...pair('A', 'A', 156), ['X', 217.5, 335]],
    silver01: [['X', 253.5, 244]],
    silver02: pair('A', 'X', 244, 217.5, 253.5),
    silver03: pair('A', 'A', 244),
    silver04: [...pair('A', 'A', 156, 218.5, 253.5), ...pair('X', 'X', 336, 216.5, 266.5)],
};
// The "hold" tips join two X circles with a blue bar, [x0, x1, centre y].
const bars = { sonic02: [216, 267, 244.5], silver04: [216, 267, 336] };
// Baked "RT": [left, top, width, height] of the repainted blocks inside the button body, then the label centre.
const triggers = {
    silver01: [188, 236, 40, 16, 208, 243], shadow03: [188, 236, 40, 16, 209, 243], sonic05: [212, 324, 36, 20, 230, 334],
};

const POSITIONAL = { A: 'B', X: 'Y' };
const over = ([r, g, b, a], under) => [r, g, b].map((v, k) => (v * a + under[k] * (255 - a)) / 255).concat(Math.max(a, under[3]));

for (const [name, buttons] of Object.entries(tips)) {
    const source = arcFile(spriteArc, name + '.dds');
    const faces = buttons.map(([xbox, cx, cy]) => ({
        cx, cy,
        shade: button((px, py) => Math.hypot(px - cx, py - cy + .7) - 12.7, text(POSITIONAL[xbox], cx, cy - .7, 8, 12, 0, 2.6), cy - 13),
    }));
    emit(name + '.dds', source, dds => {
        const blocks = new Set();
        const add = (x0, y0, x1, y1) => {
            for (let y = Math.floor(y0 / 4) * 4; y < y1; y += 4)
                for (let x = Math.floor(x0 / 4) * 4; x < x1; x += 4) blocks.add(x + ',' + y);
        };
        faces.forEach(({ cx, cy }) => add(cx - 13, cy - 13, cx + 13, cy + 15));
        const bar = bars[name];
        if (bar) add(bar[0], bar[2] - 13, bar[1], bar[2] + 15);

        for (const block of blocks) {
            const [x, y] = block.split(',').map(Number);
            paint(dds, x, y, x + 4, y + 4, (px, py) => {
                let p = texel(source, px, py);
                if (bar && px >= bar[0] && px < bar[1] && Math.abs(py + .5 - bar[2]) < 13 && p[2] > 140 && p[0] > 60)
                    p = [150, 150, 158, p[3]];
                // Fringes of the old green/blue circle: take the background beside it.
                for (const { cx, cy } of faces) {
                    const [r, g, b] = p;
                    if (Math.hypot(px - cx, py - cy) < 16 && (g > b && g > r && g > 60 || b > 120 && r < 90))
                        p = texel(source, Math.floor(cx) - 16, py);
                }
                for (const { cx, cy, shade } of faces)
                    if (Math.abs(px - cx) < 15 && Math.abs(py - cy) < 17) p = over(sample(px, py, shade), p);
                return p;
            });
        }

        if (triggers[name]) {
            const [left, top, width, height, cx, cy] = triggers[name];
            const ink = text('ZR', cx, cy, 9, 13, 4, 3);
            paint(dds, left, top, left + width, top + height,
                (px, py) => sample(px, py, (x, y) => ink(x, y) ? INK : face(y - top)));
        }
    });
}
