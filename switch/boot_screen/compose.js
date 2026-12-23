// Draws the still part of the Switch boot screen (os/switch/boot_screen_switch.cpp) from the port's own menu textures and font.
//   node compose.js   (needs ffmpeg) -> boot_screen.bin: 1280x720 RGBA, then the two "loading" lines, 640x40, 8-bit alpha
const fs = require('fs'), path = require('path'), { execFileSync } = require('child_process');
const res = path.join(__dirname, '../../MarathonRecompResources');
const W = 1280, H = 720, TW = 640, TH = 40;

const image = file => execFileSync('ffmpeg', ['-loglevel', 'error', '-i', path.join(res, file), '-pix_fmt', 'rgba', '-f', 'rawvideo', '-'], { maxBuffer: 1 << 26 });
const menu = image('images/common/main_menu1.dds'), icon = image('images/game_icon_256.bmp');
const out = Buffer.alloc(W * H * 4);

function blend(x, y, r, g, b, a) { // a: 0..1
    if (x < 0 || y < 0 || x >= W || y >= H || a <= 0) return;
    const o = (y * W + x) * 4, below = out[o + 3] / 255, sum = a + below * (1 - a);
    [r, g, b].forEach((v, i) => out[o + i] = Math.round((v * a + out[o + i] * below * (1 - a)) / sum));
    out[o + 3] = Math.round(sum * 255);
}
// The same calls as in CommonMenu::Draw: texture pixels (x, y, width, height) to screen pixels.
function draw(sx, sy, sw, sh, x0, y0, x1, y1, colour = [255, 255, 255], flip = false) {
    for (let y = Math.round(y0); y < Math.round(y1); y++)
        for (let x = Math.round(x0); x < Math.round(x1); x++) {
            const u = (x + 0.5 - x0) / (x1 - x0), v = (y + 0.5 - y0) / (y1 - y0);
            const tx = Math.floor(sx + (flip ? 1 - u : u) * sw), ty = Math.floor(sy + v * sh);
            if (tx < 0 || ty < 0) continue;
            const o = (ty * 1024 + tx) * 4;
            blend(x, y, menu[o] * colour[0] / 255, menu[o + 1] * colour[1] / 255, menu[o + 2] * colour[2] / 255, menu[o + 3] / 255);
        }
}
const red = [168, 15, 15], cover = [0, 23, 57];
draw(0, 301, 300, 50, -43.5, 81.5, 256.5, 131.5, red);
draw(300, 301, 300, 50, 256.5, 81.5, W, 131.5, red);
draw(0, 154, 250, 144, -46, 0, 204, 145);
draw(250, 154, 750, 144, 204, 0, W, 145);
for (let y = 570; y < 616; y++)
    for (let x = 128; x < W - 128; x++) blend(x, y, ...cover, 0.6);
draw(801, 400, 150, 150, 0, 553.6, 149.5, 703.6, cover);
draw(950, 400, 50, 150, 149.5, 553.6, W - 149.5, 703.6, cover);
draw(801, 400, 150, 150, W - 149.5, 553.6, W, 703.6, cover, true);
draw(1, -17, 700, 145, -60, 587, 640, 732);
draw(1, -17, 700, 145, 640, 587, 1340, 732, undefined, true);

// The icon in a thin double frame.
const ix = (W - 256) / 2, iy = 212;
for (let y = -5; y < 261; y++)
    for (let x = -5; x < 261; x++) {
        const o = (y * 256 + x) * 4, edge = Math.max(-x, -y, x - 255, y - 255);
        edge <= 0 ? blend(ix + x, iy + y, icon[o], icon[o + 1], icon[o + 2], 1) : edge <= 2 ? blend(ix + x, iy + y, 0, 23, 57, 1) : blend(ix + x, iy + y, 235, 240, 248, 1);
    }

const { text } = require('../localization/fonts.js').portFont(true);
text('SONIC 2006 SWITCH EDITION', 33, 151.5, 85, (x, y, a) => blend(x, y, 255, 255, 255, a));

const lines = ['NOW LOADING', 'ЗАВАНТАЖЕННЯ'].map(string => {
    const mask = Buffer.alloc(TW * TH), left = (TW - text(string, 27, 0, 0)) / 2;
    text(string, 27, left, 6, (x, y, a) => { if (y >= 0 && y < TH) mask[y * TW + x] = Math.max(mask[y * TW + x], Math.round(a * 255)); });
    return mask;
});
fs.writeFileSync(path.join(__dirname, 'boot_screen.bin'), Buffer.concat([out, ...lines]));
