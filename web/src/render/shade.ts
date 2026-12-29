// What every material shares: the sun, its shadows, the sight of the player's realm, haze, and the film.
import * as THREE from 'three'

export const G = {
  uTime: { value: 0 },
  uSun: { value: new THREE.Vector3(0.4, 0.8, 0.3) },
  uSunCol: { value: new THREE.Color(2.75, 2.3, 1.62) },
  uSky: { value: new THREE.Color(0.5, 0.66, 0.92) },
  uGround: { value: new THREE.Color(0.36, 0.33, 0.22) },
  uHaze: { value: new THREE.Color(0.62, 0.74, 0.84) },
  uHazeFar: { value: 1400 },
  // (from very far out the haze steps back)
  uFar: { value: 1 },
  // what stands between the eye and what it looks at gives way: that point, and how far round it (0: nothing does)
  uCut: { value: new THREE.Vector4(0, 0, 0, 0) },
  // (the hour: src/render/day.ts)
  uSunAt: { value: new THREE.Vector3(0.4, 0.8, 0.3) },
  uDark: { value: 0 },
  uZenith: { value: new THREE.Color(0.16, 0.38, 0.74) },
  uCloud: { value: new THREE.Color(0.95, 0.97, 1.02) },
  uVeil: { value: new THREE.Color(1, 1, 1) },
  uRimA: { value: new THREE.Color(1.5, 1.02, 0.5) },
  uRimB: { value: new THREE.Color(0.3, 0.5, 1.05) },
  // (fires and lamps: src/render/lamps.ts)
  uLamps: { value: null as THREE.Texture | null },
  uLampAt: { value: new THREE.Vector4(0, 0, 100, 0) },
  uLampK: { value: 0 }, uLampQ: { value: 0 },
  uExposure: { value: 0.92 },
  uBlocks: { value: null as THREE.Texture | null },
  uPlants: { value: null as THREE.Texture | null },
  uNoise: { value: null as THREE.Texture | null },
  // (the shore: src/render/shore.ts; the water that moves about the focus, its middle, its width, 1 = on: src/render/fluid.ts)
  uShore: { value: null as THREE.Texture | null },
  uRip: { value: null as THREE.Texture | null },
  uRipAt: { value: new THREE.Vector4(0, 0, 64, 0) },
  uRipK: { value: new THREE.Vector4(1 / 512, 1, 1, 6) },
  uSight: { value: null as THREE.Texture | null },
  uSightOn: { value: 1 },
  uHalf: { value: 360 },
  uShadowA: { value: null as THREE.DepthTexture | null },
  uShadowB: { value: null as THREE.DepthTexture | null },
  uMatA: { value: new THREE.Matrix4() },
  uMatB: { value: new THREE.Matrix4() },
  uTexelA: { value: new THREE.Vector2(1 / 2048, 0.05) },
  uTexelB: { value: new THREE.Vector2(1 / 1024, 0.05) },
  uFocus: { value: new THREE.Vector4(0, 0, 0, 100) },
  uSoft: { value: 1 },
  // (where fire has blackened a wall: place and reach; src/render/life.ts)
  uScorch: { value: Array.from({ length: 12 }, () => new THREE.Vector4()) },
  uScorchN: { value: 0 },
  // (how much further the haze begins from high up; the clouds' shadows on the ground; where the fog of war's mist ends on the peaks: src/render/view.ts)
  uHazeK: { value: 1 },
  uCloudK: { value: 0.2 },
  uFogTop: { value: 1e4 },
}

export const HEAD = /* glsl */ `
precision highp float; precision highp int; precision highp sampler2DArray; precision highp sampler2DShadow;
uniform float uTime, uHazeFar, uFar, uExposure, uHalf, uSightOn, uSoft, uHazeK, uCloudK, uFogTop;
uniform vec3 uSun, uSunCol, uSky, uGround, uHaze, uSunAt, uZenith, uCloud, uVeil, uRimA, uRimB;
uniform float uDark, uLampK, uLampQ; uniform vec4 uLampAt;
uniform vec4 uFocus, uCut;
`
export const LIGHT = /* glsl */ `
uniform sampler2D uSight, uNoise, uLamps;
uniform sampler2DShadow uShadowA, uShadowB;
uniform mat4 uMatA, uMatB;
uniform vec2 uTexelA, uTexelB;
float hash1(vec3 p){ p = fract(p * .1031); p += dot(p, p.zyx + 31.32); return fract((p.x + p.y) * p.z); }
float lit(vec3 p, vec3 n, float ndl){
  if (ndl <= 0.) return 0.;
  float s = 1., k = 1.6 - ndl;
  vec4 a = uMatA * vec4(p + n * uTexelA.y * k, 1.);
  vec3 e = abs(a.xyz - .5);
  if (max(e.x, max(e.y, e.z)) < .497) {
    float t = uTexelA.x * 1.1, b = .0004;
    a.z -= b;
    if (uSoft > .5) {
      s = .25 * (texture(uShadowA, a.xyz + vec3(-t, -.4 * t, 0.)) + texture(uShadowA, a.xyz + vec3(.4 * t, -t, 0.)) + texture(uShadowA, a.xyz + vec3(t, .4 * t, 0.)) + texture(uShadowA, a.xyz + vec3(-.4 * t, t, 0.)));
    } else {
      s = texture(uShadowA, a.xyz);
    }
    s = mix(s, 1., smoothstep(.44, .497, max(e.x, e.y)));
  }
  vec4 b = uMatB * vec4(p + n * uTexelB.y * k, 1.);
  e = abs(b.xyz - .5);
  if (max(e.x, max(e.y, e.z)) < .497) {
    b.z -= .0004;
    if (uSoft > .5) {
      float t = uTexelB.x * .9;
      s = min(s, .5 * (texture(uShadowB, b.xyz + vec3(-t, t, 0.) * .5) + texture(uShadowB, b.xyz + vec3(t, -t, 0.) * .5)));
    } else {
      s = min(s, texture(uShadowB, b.xyz));
    }
  }
  return s * smoothstep(0., .12, ndl);
}
// what the torches and lamps about it throw on a face
vec3 lamps(vec3 n, vec3 p){
  if (uLampK < .5) return vec3(0.);
  vec2 q = (p.xz - uLampAt.xy) / uLampAt.z;
  if (max(abs(q.x), abs(q.y)) > .99) return vec3(0.);
  vec4 t = texture2D(uLamps, q * .5 + .5);
  if (t.r < .002) return vec3(0.);
  // (packed into bytes where no float picture can be drawn: see lamps.ts)
  if (uLampQ > .5) t = vec4(t.r * 4., (t.g * 2. - t.r) * 64., (t.b * 2. - t.r) * 64., (t.a * 2. - t.r) * 64.);
  vec3 to = vec3(t.g / t.r, t.a / t.r + uLampAt.w - p.y, t.b / t.r); float d2 = dot(to, to);
  float face = .34 + .66 * max(0., dot(n, to) / sqrt(d2 + .02));
  float k = t.r * face / (1. + to.y * to.y * .09);
  return vec3(1., .37, .11) * 2.6 * k / (1. + .55 * k);
}
// (sunlit, with the sky above and the light the ground gives back below)
vec3 lightOn(vec3 n, vec3 p, float ao){
  float ndl = dot(n, uSun), s = lit(p, n, ndl);
  vec3 amb = mix(uGround, uSky, .5 + .5 * n.y) * ao;
  float back = .16 * max(0., -ndl);
  // faint shadows of the clouds drift over the land by day
  float cs = 1. - uCloudK * (1. - uDark) * smoothstep(.5, .7, texture2D(uNoise, p.xz * .004 + uTime * vec2(.012, .005)).r);
  return uSunCol * (max(ndl, 0.) * s * cs) + amb * (1.02 + back) + lamps(n, p);
}
vec3 film(vec3 c){
  c *= uExposure;
  float l = dot(c, vec3(.2126, .7152, .0722));
  vec3 t = c * (1. + c / 5.5) / (1. + c);
  float tl = l * (1. + l / 5.5) / (1. + l);
  c = mix(c * tl / max(l, 1e-4), t, .62);
  c = mix(vec3(dot(c, vec3(.2126, .7152, .0722))), c, 1.04);
  c = clamp(c, 0., 1.);
  return mix(c * 12.92, 1.055 * pow(max(c, 1e-5), vec3(1. / 2.4)) - .055, step(.0031308, c));
}
// where the realm has eyes: as it is; where it had: greyer, under a thin mist; where it never was: dark and grey under a bank of
// mist 17.5 m deep, thick along a low look and thin from above (the original's VLFog.cpp)
vec3 seen(vec3 c, vec3 p){
  if (uSightOn < .5) return c;
  vec2 uv = vec2(p.x + uHalf, uHalf - p.z) / (2. * uHalf);
  vec2 s = texture2D(uSight, uv).rg;
  vec2 q = p.xz * .0042 + vec2(p.y * .002, 0.);
  float n = texture2D(uNoise, q + uTime * vec2(.0011, .0006)).r * .62 + texture2D(uNoise, q * 3.1 - uTime * vec2(.0019, -.0012)).g * .38;
  float known = smoothstep(.22, .72, s.g + (n - .5) * .34), now = smoothstep(.2, .8, s.r);
  if (known > .998 && now > .998) return c;
  float l = dot(c, vec3(.3, .59, .11));
  vec3 dim = mix(vec3(l), c, .55) * vec3(.62, .66, .74), dark = mix(c, vec3(l), .6) * vec3(.54, .58, .66);
  vec3 g = mix(dark, mix(dim, c, now), known);
  vec3 v = cameraPosition - p; float far = length(v), sl = max(v.y / far, .02), path = min(17.5 / sl, far);
  float dens = mix(.16, .035, known) * (1. - now * known) * mix(1., .12, smoothstep(.105, .545, sl)) * (1. - smoothstep(uFogTop, uFogTop + 8., p.y));
  float thick = smoothstep(.3, .72, n), m = 1. - exp(-dens * path * (.55 + .9 * thick));
  return mix(g, mix(vec3(.5, .54, .61), vec3(.72, .74, .78), thick) * uVeil, m);
}
vec4 finish(vec3 c, vec3 p){
  c = seen(c, p);
  float d = distance(p, cameraPosition), h = 1. - exp(-pow(d / (uHazeFar * uFar * uHazeK), 2.));
  c = mix(c, uHaze, h * .85);
  // by moonlight the eye sees little colour, and what it sees is blue; what fire lights keeps its own
  float dim = dot(c, vec3(.25, .6, .15)); c = mix(c, dim * vec3(.66, .95, 1.5), uDark * .42 * (1. - smoothstep(.16, .6, max(c.r, dim))));
  return vec4(film(c), 1.);
}
`

export let soft = true
export function setSoft(on: boolean) { soft = on; G.uSoft.value = on ? 1 : 0 }

/** a lit material and, for what throws a shadow, its twin that writes only depth */
export function material(vs: string, fs: string, opt: { uniforms?: Record<string, THREE.IUniform>; defines?: Record<string, unknown>; side?: THREE.Side; transparent?: boolean; depthWrite?: boolean; cut?: boolean; polygonOffset?: number; blending?: THREE.Blending } = {}) {
  const uniforms = { ...G, ...opt.uniforms } as Record<string, THREE.IUniform>
  const main = new THREE.ShaderMaterial({ uniforms, defines: { ...opt.defines }, vertexShader: HEAD + vs, fragmentShader: HEAD + LIGHT + fs, side: opt.side ?? THREE.FrontSide, transparent: !!opt.transparent, depthWrite: opt.depthWrite ?? true })
  if (opt.blending) main.blending = opt.blending
  if (opt.polygonOffset) { main.polygonOffset = true; main.polygonOffsetFactor = opt.polygonOffset; main.polygonOffsetUnits = opt.polygonOffset }
  const depth = new THREE.ShaderMaterial({ uniforms, defines: { ...opt.defines, DEPTH: 1 }, vertexShader: HEAD + vs, fragmentShader: opt.cut ? HEAD + LIGHT + fs : 'void main(){ }', side: THREE.DoubleSide, colorWrite: false })
  return { main, depth }
}

/** soft tiling noise, two kinds in two channels */
export function noiseTexture() {
  const n = 256, d = new Uint8Array(n * n * 4)
  let s = 1234567
  const rnd = () => ((s = (Math.imul(s, 1103515245) + 12345) & 0x7fffffff) / 0x7fffffff)
  const layer = (oct: number[]) => {
    const out = new Float32Array(n * n)
    let sum = 0
    for (const [k, f] of oct.entries()) {
      const g = Float32Array.from({ length: f * f }, rnd), a = 0.55 ** k; sum += a
      for (let y = 0; y < n; y++) for (let x = 0; x < n; x++) {
        const u = (x / n) * f, v = (y / n) * f, i = Math.floor(u), j = Math.floor(v), p = u - i, q = v - j, sp = p * p * (3 - 2 * p), sq = q * q * (3 - 2 * q)
        const at = (a: number, b: number) => g[((j + b) % f) * f + ((i + a) % f)]
        out[y * n + x] += a * ((at(0, 0) * (1 - sp) + at(1, 0) * sp) * (1 - sq) + (at(0, 1) * (1 - sp) + at(1, 1) * sp) * sq)
      }
    }
    return out.map((v) => v / sum)
  }
  const A = layer([4, 8, 16, 32, 64]), B = layer([8, 16, 32, 64]), C = layer([64, 128])
  for (let i = 0; i < n * n; i++) { d[i * 4] = Math.min(255, Math.max(0, (A[i] - 0.5) * 1.9 * 255 + 128)); d[i * 4 + 1] = Math.min(255, Math.max(0, (B[i] - 0.5) * 1.9 * 255 + 128)); d[i * 4 + 2] = C[i] * 255; d[i * 4 + 3] = rnd() * 255 }
  const t = new THREE.DataTexture(d, n, n, THREE.RGBAFormat)
  t.wrapS = t.wrapT = THREE.RepeatWrapping; t.magFilter = THREE.LinearFilter; t.minFilter = THREE.LinearMipmapLinearFilter; t.generateMipmaps = true; t.needsUpdate = true
  return t
}
