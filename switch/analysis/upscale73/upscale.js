// usage: node upscale.js <out.html> <input 1280x720 png> <truth 1920x1080 png> <upscale_ps.frag.glsl>...
// Open out.html in a browser: runs the Switch build's enlarging shader (or several to compare) in WebGL on a shrunk picture and prints how far the
// result is from the original (PSNR, higher is better), next to a plain linear enlargement, and the share of pixels that
// take the short way out (flat). The .glsl files come from toolchains/engine_shader_to_dksh.ps1 -KeepGlsl.
const fs = require('fs');
const [out, input, truth, ...shaders] = process.argv.slice(2);
const convert = file => {
    const s = fs.readFileSync(file, 'utf8')
        .replace(/#version 460\s*#extension[^\n]*\n/, `#version 300 es
precision highp float;precision highp int;uniform sampler2D T;uniform bool countReads;int reads=0;
vec4 readT(vec2 p,float lod){reads++;return textureLod(T,p,lod);}
vec4 gatherT(vec2 p,int c){reads++;ivec2 z=textureSize(T,0),i=ivec2(floor(p*vec2(z)-0.5));
#define G(x,y) texelFetch(T,clamp(i+ivec2(x,y),ivec2(0),z-1),0)[c]
return vec4(G(0,1),G(1,1),G(1,0),G(0,0));}
vec4 gatherT(vec2 p){return gatherT(p,0);}
`)
        .replace(/layout\(std140, binding = 4\)[^}]*\} g_PushConstants;/, '')
        .replace(/sampler2D\(uvec2\(\(g_PushConstants\.ResourceDescriptorIndex\)[^)]*?(?:\(0\) << 20u\)?)?, 0u\)\)/g, 'T')
        .replace(/textureLod\(T, /g, 'readT(').replace(/textureGather\(T, /g, 'gatherT(')
        .replace(/(break;\s*\})/, '$1 reads++;') // the way past the early exit counts as one more read
        .replace(/\}\s*$/, 'if(countReads)out_var_SV_Target=vec4(vec3(float(reads)/255.0),1);}');
    if (s.includes('g_PushConstants')) throw new Error('texture reference not replaced in ' + file);
    return s;
};
const uri = file => 'data:image/png;base64,' + fs.readFileSync(file).toString('base64');

async function page(input, truth, shaders) {
    const load = src => new Promise((done, fail) => { const i = new Image(); i.onload = () => done(i); i.onerror = fail; i.src = src; });
    const W = 1920, H = 1080;
    const canvas = () => Object.assign(document.createElement('canvas'), { width: W, height: H });
    const pixels = image => { const c = canvas().getContext('2d'); c.drawImage(image, 0, 0); return c.getImageData(0, 0, W, H).data; };
    function run(image, shader, count) {
        const c = canvas(), gl = c.getContext('webgl2', { preserveDrawingBuffer: true }), program = gl.createProgram();
        for (const [type, source] of [[gl.VERTEX_SHADER, '#version 300 es\nvoid main(){gl_Position=vec4(gl_VertexID==1?3.:-1.,gl_VertexID==2?3.:-1.,0,1);}'], [gl.FRAGMENT_SHADER, shader]]) {
            const s = gl.createShader(type); gl.shaderSource(s, source); gl.compileShader(s); gl.attachShader(program, s);
            if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s));
        }
        gl.linkProgram(program); gl.useProgram(program);
        gl.bindTexture(gl.TEXTURE_2D, gl.createTexture()); gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, 1);
        gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE, image);
        for (const wrap of [gl.TEXTURE_WRAP_S, gl.TEXTURE_WRAP_T]) gl.texParameteri(gl.TEXTURE_2D, wrap, gl.CLAMP_TO_EDGE);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
        gl.uniform1i(gl.getUniformLocation(program, 'countReads'), count ? 1 : 0);
        gl.viewport(0, 0, W, H); gl.drawArrays(gl.TRIANGLES, 0, 3);
        return c;
    }
    const small = await load(input), full = pixels(await load(truth));
    const psnr = data => { let e = 0; for (let i = 0; i < data.length; i++) if (i % 4 < 3) e += (data[i] - full[i]) ** 2; return (10 * Math.log10(255 * 255 / (e / W / H / 3))).toFixed(2); };
    const linear = '#version 300 es\nprecision highp float;uniform sampler2D T;out vec4 o;void main(){o=textureLod(T,gl_FragCoord.xy/vec2(1920,1080),0.);}';
    const text = document.createElement('pre'); text.id = 'result'; document.body.append(text);
    const show = (name, c) => { c.id = name; document.body.append(c); };
    const l = run(small, linear); text.textContent = 'linear ' + psnr(pixels(l)); show('linear', l);
    for (const [name, shader] of shaders) {
        const e = run(small, shader), reads = pixels(run(small, shader, true));
        // The GPU runs pixels in groups of 32 (8x4 here): a group is cheap only if all of it is flat.
        const least = reads.reduce((m, v, i) => i % 4 ? m : Math.min(m, v), 255); let flat = 0, groups = 0;
        for (let i = 0; i < reads.length; i += 4) flat += reads[i] <= least;
        for (let y = 0; y < H; y += 4) for (let x = 0; x < W; x += 8) { let all = 1; for (let k = 0; k < 32; k++) all &= reads[((y + (k >> 3)) * W + x + (k & 7)) * 4] <= least; groups += all; }
        text.textContent += '\n' + name + ' ' + psnr(pixels(e)) + ', reads least ' + least + ', flat pixels ' + (100 * flat / W / H).toFixed(0) + '%, flat groups ' + (3200 * groups / W / H).toFixed(0) + '%';
        show(name, e);
    }
    text.textContent += '\ndone';
}
fs.writeFileSync(out, '<!doctype html><meta charset=utf-8><body><script>(' + page + ')(' +
    [uri(input), uri(truth), shaders.map(f => [f.replace(/^.*[\\/]/, '').split('.')[0], convert(f)])].map(v => JSON.stringify(v)).join(',') +
    ').catch(e=>{document.body.prepend("FAIL: "+e)})</script>');
