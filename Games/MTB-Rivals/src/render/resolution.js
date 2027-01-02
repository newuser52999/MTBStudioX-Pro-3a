// Render resolution (what the 3D scene is drawn at) and output resolution (the picture sent to the screen).
// Render above output = downscale (supersampling: cleaner edges, finer detail). Render below output = upscale.
import * as THREE from 'three';

// 16:9 widths; height follows the window's shape.
export const RES = [
  { id: '720p', name: '720p', w: 1280 },
  { id: '1080p', name: '1080p', w: 1920 },
  { id: '2k', name: '2K 1440p', w: 2560 },
  { id: '4k', name: '4K', w: 3840 },
  { id: '6k', name: '6K', w: 5760 },
  { id: '8k', name: '8K', w: 7680 },
  { id: '10k', name: '10K', w: 10240 },
  { id: '12k', name: '12K', w: 11520 },
  { id: '16k', name: '16K', w: 15360 },
];
export const OUTPUTS = [{ id: 'screen', name: 'SCREEN' }, ...RES];
export const resById = (id) => RES.find((r) => r.id === id);

// Largest width this GPU can really draw at the window's shape.
export function gpuMaxWidth(gl, aspect) {
  const tex = gl.getParameter(gl.MAX_TEXTURE_SIZE), rb = gl.getParameter(gl.MAX_RENDERBUFFER_SIZE);
  const vp = gl.getParameter(gl.MAX_VIEWPORT_DIMS);
  const lim = Math.min(tex, rb, vp[0], vp[1] * aspect);
  return Math.floor(aspect >= 1 ? lim : lim * aspect);
}

// GPU memory the render buffers need, per rendered pixel: two half-float colour targets (8 B each),
// depth (4 B), bloom mip chain (~6 B), plus MSAA samples when they are used (4 x 8 B).
export const bytesPerPixel = (msaa) => 26 + (msaa ? 32 : 0);
// Memory allowed for render buffers. Browsers report device RAM in GB, capped at 8; most GPUs share or
// mirror it, so a quarter of it (at most 2 GB) keeps the tab alive.
export const memoryBudget = (deviceGB = 4) => Math.min(2048, Math.max(512, deviceGB * 256)) * 1024 * 1024;

// Sizes for a render/output pair at a window size. Pure, so it can be tested in node.
export function plan(renderId, outputId, winW, winH, dpr, maxW, budget = memoryBudget(4)) {
  const aspect = winW / winH;
  const want = resById(renderId) || resById('1080p');
  let rw = Math.min(want.w, maxW);
  // cap by memory: no MSAA when supersampling (downscaling already smooths edges)
  const msaaFor = (w) => w <= (outputId === 'screen' ? winW * dpr : resById(outputId)?.w || w) * 1.2;
  while (rw > 1280 && (rw * (rw / aspect)) * bytesPerPixel(msaaFor(rw)) > budget) rw = Math.floor(rw * 0.9);
  const rh = Math.round(rw / aspect);
  const ow = outputId === 'screen' || !resById(outputId) ? Math.round(winW * dpr) : Math.min(resById(outputId).w, maxW);
  const oh = Math.round(ow / aspect);
  return { render: [rw, rh], output: [ow, oh], capped: rw < want.w, msaa: msaaFor(rw), mode: rw > ow ? 'downscale' : rw < ow ? 'upscale' : 'native', ratio: rw / ow };
}

// Shadow detail follows the render resolution.
export const shadowSize = (renderW) => (renderW >= 7680 ? 8192 : renderW >= 3840 ? 4096 : renderW >= 1920 ? 2048 : 1024);

// Resampling pass: an area filter when shrinking (every rendered pixel counts), smooth + lightly sharpened when enlarging.
export function makeResampler() {
  const mat = new THREE.ShaderMaterial({
    uniforms: { src: { value: null }, srcSize: { value: new THREE.Vector2(1, 1) }, ratio: { value: 1 } },
    vertexShader: 'varying vec2 vUv; void main(){ vUv = uv; gl_Position = vec4(position.xy, 0.0, 1.0); }',
    fragmentShader: `
      uniform sampler2D src; uniform vec2 srcSize; uniform float ratio; varying vec2 vUv;
      void main() {
        vec2 px = 1.0 / srcSize;
        if (ratio > 1.0) {
          // box filter over the footprint of one output pixel (up to 8x8 taps, bilinear each = up to 16x16 texels)
          float n = min(8.0, ceil(ratio / 2.0));
          vec2 step = px * ratio / n; vec2 base = vUv - step * (n - 1.0) * 0.5;
          vec4 acc = vec4(0.0);
          for (int y = 0; y < 8; y++) { if (float(y) >= n) break;
            for (int x = 0; x < 8; x++) { if (float(x) >= n) break;
              vec4 t = texture2D(src, base + step * vec2(float(x), float(y))); acc += vec4(pow(t.rgb, vec3(2.2)), t.a); } }
          acc /= (n * n); gl_FragColor = vec4(pow(acc.rgb, vec3(1.0 / 2.2)), acc.a); // average in linear light
        } else {
          vec4 c = texture2D(src, vUv);
          if (ratio < 0.99) { // mild sharpen to counter the upscale blur
            vec4 b = (texture2D(src, vUv + vec2(px.x, 0.0)) + texture2D(src, vUv - vec2(px.x, 0.0)) + texture2D(src, vUv + vec2(0.0, px.y)) + texture2D(src, vUv - vec2(0.0, px.y))) * 0.25;
            c = clamp(c + (c - b) * 0.35, 0.0, 1.0);
          }
          gl_FragColor = c;
        }
      }`,
    depthTest: false, depthWrite: false,
  });
  const quad = new THREE.Mesh(new THREE.PlaneGeometry(2, 2), mat);
  const scene = new THREE.Scene(); scene.add(quad);
  return { mat, scene, camera: new THREE.Camera() };
}
