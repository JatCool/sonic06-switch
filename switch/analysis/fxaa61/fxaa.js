// usage: node fxaa.js <fxaa.frag.glsl> <out.html> [picture.jpg]; open out.html in a browser.
// Runs the Switch build's FXAA shader in WebGL on slanted rectangles drawn without smoothing and prints how far the edges
// are from properly smoothed ones (before, after; perf62: 3.56 and 1.92). With a picture, also shows it before and after,
// and counts texture reads per pixel: the average, and the average of the worst pixel in every 8x4 block (the GPU runs
// pixels in groups of 32 that wait for the slowest one).
const fs = require('fs');
const [glsl, out, picture] = process.argv.slice(2);
const shader = fs.readFileSync(glsl, 'utf8')
    .replace(/#version 460\s*#extension[^\n]*\n/, `#version 300 es
precision highp float;precision highp int;uniform sampler2D T;uniform bool countReads;int reads=0;
vec4 readT(vec2 p,float lod){reads++;return textureLod(T,p,lod);}
vec4 gatherT(vec2 p,int c){reads++;ivec2 z=textureSize(T,0),i=ivec2(floor(p*vec2(z)-0.5));
#define G(x,y) texelFetch(T,clamp(i+ivec2(x,y),ivec2(0),z-1),0)[c]
return vec4(G(0,1),G(1,1),G(1,0),G(0,0));}
`)
    .replace(/layout\(std140, binding = 4\)[^}]*\} g_PushConstants;/, '')
    .replace(/sampler2D\(uvec2\(\(g_PushConstants\.ResourceDescriptorIndex\)[^)]*?(?:\(0\) << 20u\)?)?, 0u\)\)/g, 'T')
    .replace(/textureLod\(T, /g, 'readT(').replace(/textureGather\(T, /g, 'gatherT(')
    .replace(/\}\s*$/, 'if(countReads)out_var_SV_Target=vec4(vec3(float(reads)/255.0),1);}');
if (shader.includes('g_PushConstants')) throw new Error('texture reference not replaced');

function page(shader, picture) {
    const canvas = (w, h) => Object.assign(document.createElement('canvas'), { width: w, height: h });
    const pixels = (image, w, h) => { const c = canvas(w, h).getContext('2d'); c.drawImage(image, 0, 0); return c.getImageData(0, 0, w, h).data; };
    function fxaa(image, w, h, count) {
        const c = canvas(w, h), gl = c.getContext('webgl2', { preserveDrawingBuffer: true }), program = gl.createProgram();
        for (const [type, source] of [[gl.VERTEX_SHADER, '#version 300 es\nvoid main(){gl_Position=vec4(gl_VertexID==1?3.:-1.,gl_VertexID==2?3.:-1.,0,1);}'], [gl.FRAGMENT_SHADER, shader]]) {
            const s = gl.createShader(type); gl.shaderSource(s, source); gl.compileShader(s); gl.attachShader(program, s);
            if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s));
        }
        gl.linkProgram(program); gl.useProgram(program);
        gl.bindTexture(gl.TEXTURE_2D, gl.createTexture()); gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, 1);
        gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE, image);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
        gl.uniform1i(gl.getUniformLocation(program, 'countReads'), count ? 1 : 0);
        gl.viewport(0, 0, w, h); gl.drawArrays(gl.TRIANGLES, 0, 3);
        return c;
    }
    const S = 8, w = 320, h = 180, big = canvas(w * S, h * S), x = big.getContext('2d');
    x.fillStyle = '#557799'; x.fillRect(0, 0, w * S, h * S);
    ['#eeeeee', '#222222', '#cc8844', '#224488', '#ddddaa', '#eeeeee', '#222222', '#cc8844', '#224488', '#ddddaa'].forEach((color, i) => {
        x.save(); x.translate((32 + i % 5 * 64) * S, (45 + (i / 5 | 0) * 90) * S); x.rotate(i * Math.PI / 10 * 0.97 + 0.06);
        x.fillStyle = color; x.fillRect(-26 * S, -14 * S, 52 * S, 28 * S); x.restore();
    });
    const all = x.getImageData(0, 0, w * S, h * S).data, jagged = new ImageData(w, h), smooth = new Float32Array(w * h * 4);
    for (let j = 0; j < h; j++) for (let i = 0; i < w; i++) for (let k = 0; k < 4; k++) {
        let sum = 0;
        for (let v = 0; v < S; v++) for (let u = 0; u < S; u++) sum += all[((j * S + v) * w * S + i * S + u) * 4 + k];
        smooth[(j * w + i) * 4 + k] = sum / S / S;
        jagged.data[(j * w + i) * 4 + k] = all[((j * S + 4) * w * S + i * S + 4) * 4 + k];
    }
    const source = canvas(w, h); source.getContext('2d').putImageData(jagged, 0, 0);
    const result = fxaa(source, w, h);
    const error = data => Math.sqrt(data.reduce((sum, value, i) => sum + (value - smooth[i]) ** 2, 0) / w / h / 3).toFixed(2);
    const before = error(jagged.data), after = error(pixels(result, w, h));
    const text = document.createElement('p'); text.id = 'result';
    text.textContent = (after < before * 0.7 ? 'OK' : 'FAIL') + ': edge error before ' + before + ', after ' + after;
    document.body.append(text, source, result);
    if (picture) { const p = new Image(); p.onload = () => {
        const w = p.width, h = p.height, reads = pixels(fxaa(p, w, h, true), w, h);
        let sum = 0, worst = 0;
        for (let y = 0; y < h; y += 4) for (let x = 0; x < w; x += 8) {
            let most = 0;
            for (let j = y; j < Math.min(y + 4, h); j++) for (let i = x; i < Math.min(x + 8, w); i++) { const r = reads[(j * w + i) * 4]; sum += r; most = Math.max(most, r); }
            worst += most;
        }
        text.textContent += '; reads per pixel ' + (sum / w / h).toFixed(2) + ', worst in block ' + (worst / Math.ceil(w / 8) / Math.ceil(h / 4)).toFixed(2);
        document.body.append(p, fxaa(p, w, h));
    }; p.src = picture; }
}
fs.writeFileSync(out, `<body><script>(${page})(${JSON.stringify(shader)}, ${JSON.stringify(picture ? 'data:image/jpeg;base64,' + fs.readFileSync(picture).toString('base64') : null)})</script>`);
