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
  uExposure: { value: 0.92 },
  uBlocks: { value: null as THREE.Texture | null },
  uPlants: { value: null as THREE.Texture | null },
  uNoise: { value: null as THREE.Texture | null },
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
}

export const HEAD = /* glsl */ `
precision highp float; precision highp int; precision highp sampler2DArray; precision highp sampler2DShadow;
uniform float uTime, uHazeFar, uExposure, uHalf, uSightOn;
uniform vec3 uSun, uSunCol, uSky, uGround, uHaze;
uniform vec4 uFocus;
`
export const LIGHT = /* glsl */ `
uniform sampler2D uSight, uNoise;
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
    #ifdef SOFT
    s = .25 * (texture(uShadowA, a.xyz + vec3(-t, -.4 * t, 0.)) + texture(uShadowA, a.xyz + vec3(.4 * t, -t, 0.)) + texture(uShadowA, a.xyz + vec3(t, .4 * t, 0.)) + texture(uShadowA, a.xyz + vec3(-.4 * t, t, 0.)));
    #else
    s = texture(uShadowA, a.xyz);
    #endif
    s = mix(s, 1., smoothstep(.44, .497, max(e.x, e.y)));
  }
  vec4 b = uMatB * vec4(p + n * uTexelB.y * k, 1.);
  e = abs(b.xyz - .5);
  if (max(e.x, max(e.y, e.z)) < .497) {
    b.z -= .0004;
    #ifdef SOFT
    float t = uTexelB.x * .9;
    s = min(s, .5 * (texture(uShadowB, b.xyz + vec3(-t, t, 0.) * .5) + texture(uShadowB, b.xyz + vec3(t, -t, 0.) * .5)));
    #else
    s = min(s, texture(uShadowB, b.xyz));
    #endif
  }
  return s * smoothstep(0., .12, ndl);
}
// (sunlit, with the sky above and the light the ground gives back below)
vec3 lightOn(vec3 n, vec3 p, float ao){
  float ndl = dot(n, uSun), s = lit(p, n, ndl);
  vec3 amb = mix(uGround, uSky, .5 + .5 * n.y) * ao;
  float back = .16 * max(0., -ndl);
  return uSunCol * (max(ndl, 0.) * s) + amb * (1.02 + back);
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
// where the realm has eyes: as it is; where it had: greyer, dimmer; where it never was: under cloud
vec3 seen(vec3 c, vec3 p){
  if (uSightOn < .5) return c;
  vec2 uv = vec2(p.x + uHalf, uHalf - p.z) / (2. * uHalf);
  vec2 s = texture2D(uSight, uv).rg;
  vec2 q = p.xz * .0042 + vec2(p.y * .002, 0.);
  float n = texture2D(uNoise, q + uTime * vec2(.0011, .0006)).r * .62 + texture2D(uNoise, q * 3.1 - uTime * vec2(.0019, -.0012)).g * .38;
  float known = smoothstep(.22, .72, s.g + (n - .5) * .34), now = smoothstep(.2, .8, s.r);
  float l = dot(c, vec3(.3, .59, .11));
  vec3 dim = mix(vec3(l), c, .55) * vec3(.56, .6, .68);
  c = mix(dim, c, now);
  float thick = smoothstep(.3, .72, n);
  vec3 cloud = mix(vec3(.17, .2, .26), vec3(.62, .67, .74), thick);
  vec3 under = mix(vec3(l) * vec3(.42, .47, .55) + .03, cloud, .46 + .42 * thick);
  return mix(under, c, known);
}
vec4 finish(vec3 c, vec3 p){
  c = seen(c, p);
  float d = distance(p, cameraPosition), h = 1. - exp(-pow(d / uHazeFar, 2.));
  c = mix(c, uHaze, h * .85);
  return vec4(film(c), 1.);
}
`

const variants: THREE.ShaderMaterial[] = []
export let soft = true
export function setSoft(on: boolean) { soft = on; for (const m of variants) { if (on) m.defines.SOFT = 1; else delete m.defines.SOFT; m.needsUpdate = true } }

/** a lit material and, for what throws a shadow, its twin that writes only depth */
export function material(vs: string, fs: string, opt: { uniforms?: Record<string, THREE.IUniform>; defines?: Record<string, unknown>; side?: THREE.Side; transparent?: boolean; depthWrite?: boolean; cut?: boolean; polygonOffset?: number; blending?: THREE.Blending } = {}) {
  const uniforms = { ...G, ...opt.uniforms } as Record<string, THREE.IUniform>
  const main = new THREE.ShaderMaterial({ uniforms, defines: { ...opt.defines, ...(soft ? { SOFT: 1 } : {}) }, vertexShader: HEAD + vs, fragmentShader: HEAD + LIGHT + fs, side: opt.side ?? THREE.FrontSide, transparent: !!opt.transparent, depthWrite: opt.depthWrite ?? true })
  if (opt.blending) main.blending = opt.blending
  if (opt.polygonOffset) { main.polygonOffset = true; main.polygonOffsetFactor = opt.polygonOffset; main.polygonOffsetUnits = opt.polygonOffset }
  variants.push(main)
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
