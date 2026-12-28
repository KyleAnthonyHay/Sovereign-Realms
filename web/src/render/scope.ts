// The glass of the Spy's spyglass over the finished picture: a gentle bulge towards the rim, red and blue a hair apart there, darker
// edges and a curved reflection. The original's M_SpyScope, line for line (Tools/ue/build_spy_scope.py). The ring is ui/aim.ts.
import * as THREE from 'three'

const smooth = (t: number) => { t = Math.min(1, Math.max(0, t)); return t * t * (3 - 2 * t) }
/** the glass's radius, a share of the view's height: it closes in from beyond the corners as the glass comes up */
export function scopeRadius(raise: number, aspect: number) { const q = smooth(raise), far = Math.max(0.5 * Math.hypot(aspect, 1) * 1.02, 0.468); return far + (0.468 - far) * (1 - (1 - q) ** 2) }

const VS = 'varying vec2 vUv; void main(){ vUv = position.xy * .5 + .5; gl_Position = vec4(position.xy, 0., 1.); }'
const FS = /* glsl */ `
uniform sampler2D uPic; uniform float uShare, uRadius, uAspect; varying vec2 vUv;
void main(){
  vec2 p = (vUv - .5) * vec2(uAspect, 1.) / max(uRadius, .05); float r = length(p); vec3 col = texture2D(uPic, vUv).rgb;
  if (r < 1.03) {
    float bulge = 1. + .06 * uShare * r * r * r * r, fr = .0045 * uShare * smoothstep(.7, 1., r); vec2 back = vec2(1. / uAspect, 1.) * uRadius;
    col = vec3(texture2D(uPic, clamp(.5 + p * (bulge - fr) * back, .001, .999)).r, texture2D(uPic, clamp(.5 + p * bulge * back, .001, .999)).g, texture2D(uPic, clamp(.5 + p * (bulge + fr) * back, .001, .999)).b);
    float v = smoothstep(.5, 1., r), h = smoothstep(.9, 1., r); col *= 1. - .3 * uShare * v * v; col = mix(col, vec3(.8, .88, 1.), .1 * uShare * h * h);
    float along = smoothstep(.5, .97, dot(p / max(r, .0001), normalize(vec2(-.62, .78)))), a = (r - .925) / .011, b = (r - .89) / .05;
    col += vec3(1., .985, .95) * (.55 * uShare * along * along * (.62 * exp(-a * a) + .13 * exp(-b * b)));
  }
  gl_FragColor = vec4(clamp(col, 0., 1.), 1.);
}`

export class Scope {
  private pic: THREE.FramebufferTexture | null = null
  private mat = new THREE.ShaderMaterial({ vertexShader: VS, fragmentShader: FS, uniforms: { uPic: { value: null }, uShare: { value: 0 }, uRadius: { value: 0.468 }, uAspect: { value: 1 } }, depthTest: false, depthWrite: false })
  readonly scene = new THREE.Scene(); readonly cam = new THREE.Camera(); private size = new THREE.Vector2()
  constructor() { const q = new THREE.Mesh(new THREE.PlaneGeometry(2, 2), this.mat); q.frustumCulled = false; this.scene.add(q) }
  /** `raise` 0..1; only while the glass is up does it cost anything */
  draw(gl: THREE.WebGLRenderer, raise: number) {
    if (raise <= 0.001) return
    const s = gl.getDrawingBufferSize(this.size), u = this.mat.uniforms
    if (!this.pic || this.pic.image.width !== s.x || this.pic.image.height !== s.y) { this.pic?.dispose(); this.pic = new THREE.FramebufferTexture(s.x, s.y); this.pic.minFilter = this.pic.magFilter = THREE.LinearFilter; u.uPic.value = this.pic }
    gl.copyFramebufferToTexture(this.pic)
    u.uShare.value = smooth(raise); u.uAspect.value = s.x / s.y; u.uRadius.value = scopeRadius(raise, s.x / s.y)
    gl.autoClear = false; gl.render(this.scene, this.cam); gl.autoClear = true
  }
}
