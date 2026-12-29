// First person: what he holds, drawn alone in front of the eyes (David's sword or his bare arm, Jonathan's bow, the Spy's glass
// or bow), and over the lion's saddle the crown of its mane, after the Unreal game's VLKingFirstPerson.cpp. The lens is its own, and it is drawn over the finished picture, so it never cuts into a wall.
// Here x is right, y up, z towards the eye, in metres; "deg" values are the original's.
import * as THREE from 'three'
import { Trail } from './trail.ts'
import type { Eye } from '../input/camera.ts'
import { CUTS } from '../sim/hands.ts'
import { drawOf, type Unit } from '../sim/world.ts'
import { BLOCKS, UNPACK, type Models } from './models.ts'
import { material } from './shade.ts'
import { flicker } from './lamps.ts'

const VS = UNPACK + /* glsl */ `
uniform mat4 uPart[4]; uniform int uBone[4]; uniform mat4 uEyeAt;
varying vec3 wP, wN, oP, oN; varying vec4 vT; varying float vGrip;
void main(){
  int b = vBone(), k = -1;
  for (int i = 0; i < 4; i++) if (uBone[i] == b) k = i;
  if (k < 0) { gl_Position = vec4(2., 2., 2., 1.); return; }
  oP = vPos(); oN = vNor(); vec3 t = vTint(); vT = vec4(t * t, vSlot());
  vGrip = k == 0 ? 1. : 0.;
  mat4 m = uEyeAt * uPart[k];
  wP = (m * vec4(oP, 1.)).xyz; wN = mat3(m) * oN;
  gl_Position = projectionMatrix * viewMatrix * vec4(wP, 1.);
}`
// (the bare arm is boxes: their corners are not packed)
const ARM_VS = /* glsl */ `
attribute vec3 aCol; uniform mat4 uPart[4]; uniform mat4 uEyeAt;
varying vec3 wP, wN, oP, oN; varying vec4 vT; varying float vGrip;
void main(){
  oP = position; oN = normal; vT = vec4(aCol, S_PAINT); vGrip = 0.;
  mat4 m = uEyeAt * uPart[0];
  wP = (m * vec4(oP, 1.)).xyz; wN = mat3(m) * oN;
  gl_Position = projectionMatrix * viewMatrix * vec4(wP, 1.);
}`
/** the blade's way in the sword's own frame */
const BLADE = new THREE.Vector3(0, 0.541, 0.841)
const FS = BLOCKS + /* glsl */ `
uniform float uFlash; uniform vec3 uLitAt; uniform vec4 uTorch; uniform vec3 uTorchCol;
varying vec3 wP, wN, oP, oN; varying vec4 vT; varying float vGrip;
void main(){
  vec3 n = normalize(wN), v = normalize(cameraPosition - wP); float slot = floor(vT.w + .5);
  if (dot(n, v) < 0.) n = -n;
  vec3 tint = vT.rgb;
  #ifdef BOW
  // (the iron wrap of the grip reads as a fist: here it is the bow's own dark wood)
  if (slot == S_METAL && vGrip > .5) tint = vec3(.036, .014, .004);
  #endif
  vec3 c = mix(vec3(1.), texture(uBlocks, vec3(faceUv(oP * 2., oN), slot)).rgb, .75) * tint * 1.22;
  c = mix(vec3(dot(c, vec3(.3, .59, .11))), c, .88);
  // (his own shadow would lie on it: the sun is asked for a little way off, once for the whole of it)
  float sun = lit(uLitAt, uSun, 1.), ndl = max(dot(n, uSun), 0.);
  vec3 L = uSunCol * ndl * sun + mix(uGround, uSky, .5 + .5 * n.y) + lamps(n, uLitAt) * vec3(.3, .34, .42);
  // his own torch or lantern, while it burns, is what lights the thing in his hand, and the sun and the moon do not (the original's FPLight and FPFill)
  if (uTorch.w > 0.) { float nd = dot(n, normalize(uTorch.xyz - wP)); L = mix(L, uTorchCol * (1.7 * max(nd * .7 + .3, 0.) + .1), min(1., uTorch.w)); }
  float rim = pow(1. - max(dot(n, v), 0.), 2.6), side = dot(n, normalize(vec3(uSun.x, .25, uSun.z)));
  float steel = slot == S_METAL ? 1. : slot == S_GOLD ? .7 : 0.;
  vec3 hot = uSunCol * pow(max(dot(n, normalize(uSun + v)), 0.), 28.) * sun * steel * .5;
  c = c * (L + hot) + rim * (.05 + c) * mix(uRimB, uRimA, smoothstep(-.4, .5, side)) * .5;
  gl_FragColor = finish(mix(c, vec3(2.2), max(uFlash, 0.) * .6), wP);
}`

const D = Math.PI / 180, V3 = THREE.Vector3, Q4 = THREE.Quaternion
const X = new V3(1, 0, 0), Y = new V3(0, 1, 0), Z = new V3(0, 0, 1)
const turn = (axis: THREE.Vector3, deg: number) => new Q4().setFromAxisAngle(axis, deg * D)
/** the turn that lays axes (a, b) on (p, q); b and q are squared up first */
function lay(a: THREE.Vector3, b: THREE.Vector3, p: THREE.Vector3, q: THREE.Vector3) {
  const f = (u: THREE.Vector3, v: THREE.Vector3) => { const x = u.clone().normalize(), z = x.clone().cross(v).normalize(); return new THREE.Matrix4().makeBasis(x, z.clone().cross(x), z) }
  return new Q4().setFromRotationMatrix(f(p, q).multiply(f(a, b).transpose()))
}
const smooth = (t: number) => { t = Math.min(1, Math.max(0, t)); return t * t * (3 - 2 * t) }
const clamp = (x: number, a: number, b: number) => Math.min(b, Math.max(a, x))
const backOut = (t: number) => { const c = 1.70158 * 0.8, u = clamp(t, 0, 1) - 1; return 1 + (c + 1) * u * u * u + c * u * u }

class Spring {
  x = 0; v = 0
  step(to: number, dt: number, hz: number, damp: number) {
    const w = 2 * Math.PI * hz, n = clamp(Math.ceil(dt * 120), 1, 12), h = Math.min(dt, 0.1) / n
    for (let i = 0; i < n; i++) { this.v += (w * w * (to - this.x) - 2 * damp * w * this.v) * h; this.x += this.v * h }
  }
}

/** Minecraft's held bow by its own numbers: where the middle of the string goes, and which ways the bow and its string point */
const BOW_SPAN = Math.sqrt(162) * 0.68 / 16
function bowPose(drawn: boolean) {
  const at = new V3(0.56, -0.52, -0.72), q = new Q4()
  if (drawn) { at.add(new V3(-0.2785682, 0.18344387, 0.15731531)); q.copy(turn(X, -13.935)).multiply(turn(Y, 35.3)).multiply(turn(Z, -9.785)); at.add(new V3(0, 0, 0.04).applyQuaternion(q)); q.multiply(turn(Y, -45)) }
  at.add(new V3(1.13, 3.2, 1.13).divideScalar(16).applyQuaternion(q)); q.multiply(turn(Y, -90)).multiply(turn(Z, 25))
  return { at: at.add(new V3(1, -1, 0).multiplyScalar(0.68 / 16).applyQuaternion(q)), up: new V3(1, 1, 0).normalize().applyQuaternion(q), string: new V3(1, -1, 0).normalize().applyQuaternion(q) }
}

/** a cut's turn (pitch, yaw, roll) and shift (forward, right, up) at a share of its time: out fast, back slowly */
function cut(kind: number, s: number): number[] {
  if (s < 0 || s >= 1) return [0, 0, 0, 0, 0, 0]
  const r = Math.sqrt(s), g = Math.sin(r * Math.PI), g2 = Math.sin(r * 2 * Math.PI), f = Math.sin(s * s * Math.PI), m = Math.sin(s * Math.PI)
  if (kind === 0) return [-62 * g, -34 * g - 10 * f, -30 * g, 7 * m, -11 * g, 3 * g2 - 3 * g]
  if (kind === 1) return [-78 * g, -20 * g, -14 * g - 8 * f, 9 * m, -7 * g, 4 * g2 - 5 * g]
  if (kind === 2) return [-44 * g, -40 * g + 30 * f, -46 * g + 22 * f, 6 * m, -10 * g + 6 * f, -6 * g + 7 * f]
  return [-24 * g, -60 * g, -20 * f, 20 * m, -16 * g, 12 * g2 - 4 * g]        // (the empty arm's)
}
const rot = (p: number, y: number, r: number) => turn(Y, -y).multiply(turn(X, p)).multiply(turn(Z, -r))

const PIVOT = new V3(0.48, -0.42, -0.1), SWORD_AT = new V3(0.5, -0.43, -0.52), SWORD_SIZE = 0.9, BOW_SIZE = 1.4, SWING = 0.4
const LENS = 70, NOCK_UP = 0.08, NOCK_BACK = 0.25, ARROW = 0.75, ARROW_WAY = new V3(0.044, 0.42, 0.906).normalize()
/** changing what the hand holds: seconds, and the share of them that is the way down */
const SWAP = 0.42, DOWN = 0.36

/** the bare arm, Minecraft's 4 by 4 by 12: bands of colour from the hand's end up, some standing a little proud */
const ARMS: Record<string, [number, number, number, number][]> = {
  king: [[0, 2.5, 0, 0xa85a2c], [2.5, 3.2, 0, 0x3e2a1e], [3.2, 3.7, 1, 0x8f9198], [3.7, 6.4, 1, 0xb1b3b9], [6.4, 6.9, 1, 0x8f9198], [6.9, 7.6, 1, 0xe9a013], [3.2, 7.6, 0, 0xb1b3b9], [7.6, 8.8, 0, 0xa85a2c], [8.8, 9.5, 1, 0xe9a013], [9.5, 12, 1, 0x8f9198], [8.8, 12, 0, 0x8f9198]],
}
const PX = 1 / 16
/** its boxes, along y from the shoulder's end (0) to the hand's (12 pixels) */
function armOf(bands: [number, number, number, number][]) {
  const pos: number[] = [], nor: number[] = [], col: number[] = [], c = new THREE.Color()
  for (const [from, to, proud, hex] of bands) {
    const w = (4 + proud * 1.2) * PX, near = 12 - to - (proud && to >= 12 ? 0.02 : 0), far = 12 - from, g = new THREE.BoxGeometry(w, (far - near) * PX, w).translate(0, (near + far) / 2 * PX, 0).toNonIndexed()
    pos.push(...g.attributes.position.array); nor.push(...g.attributes.normal.array); c.setHex(hex)
    for (let i = 0; i < g.attributes.position.count; i++) col.push(c.r, c.g, c.b)
    g.dispose()
  }
  const g = new THREE.BufferGeometry()
  g.setAttribute('position', new THREE.Float32BufferAttribute(pos, 3)); g.setAttribute('normal', new THREE.Float32BufferAttribute(nor, 3)); g.setAttribute('aCol', new THREE.Float32BufferAttribute(col, 3))
  return g
}
/** where it is held, by Minecraft's own numbers: the shoulder's end, how it is turned, and where the hand then is */
const ARM = (() => {
  const at = new V3(0.64, -0.6, -0.72), q = turn(Y, 45)
  at.add(new V3(-1, 3.6, 3.5).applyQuaternion(q)); q.multiply(turn(Z, 120)).multiply(turn(X, 200)).multiply(turn(Y, -135))
  at.add(new V3(5.6 - 6 / 16, 0, 0).applyQuaternion(q))
  return { at, q, hand: at.clone().add(new V3(0, 0.75, 0).applyQuaternion(q)) }
})()

interface Held { name: string; mesh: THREE.Mesh; mat: THREE.ShaderMaterial; parts: THREE.Matrix4[]; bones: number[]; lod: number }
interface Bow { up: THREE.Vector3; back: THREE.Vector3; mid: THREE.Vector3; ends: [THREE.Vector3, THREE.Vector3]; size: number; rest: { at: THREE.Vector3; q: THREE.Quaternion }; drawn: { at: THREE.Vector3; q: THREE.Quaternion } }
type Item = 'arm' | 'sword' | 'bow' | 'glass'
/** how the lion under him goes, for its mane in his view: its nod, its snap at a foe, its dip and its bank (degrees) */
export interface Gait { nod: number; snap: number; dip: number; bank: number }

export class Hand {
  readonly scene = new THREE.Scene()
  private trail = new Trail(this.scene, 0.085, 0.09); private tip = new V3(); private mid = new V3()
  readonly cam = new THREE.PerspectiveCamera(LENS, 1, 0.02, 12)
  private models: Models
  private held: Record<string, Held>
  /** what the hand shows now, how far it is on its way to another thing (-1: not), and the Spy's bow still up after a shot */
  private shown: Item | null = null; private swap = -1; private bowUp = 0; private glass = 0; private hits = 0
  private who = 0
  private clock = 0; private raise = 0; private bob = 0; private pace = 0; private pull = 0; private string = 0; private shake = 0
  private swinging = false; private flash = 0; private flashGap = 0; private hurtAt = -99; private released = true
  private yaw = 0; private pitch = 0; private yawRate = 0; private pitchRate = 0; private jumped = false; private fall = 0
  private pose = [0, 0, 0, 0, 0, 0]
  private swayY = new Spring(); private swayP = new Spring(); private swayR = new Spring(); private strafe = new Spring(); private surge = new Spring(); private heave = new Spring(); private kick = new Spring()
  // the bows, in their own axes
  private bows: Record<string, Bow>
  private swordQ: THREE.Quaternion; private glassQ: THREE.Quaternion
  private litAt = new V3(); private eyeAt = new THREE.Matrix4()
  /** his own light: where it is held, how far it burns; its colour with its flicker */
  private torch = new THREE.Vector4(); private torchCol = new V3()
  /** where a loosed arrow leaves the bow, as a point of the world */
  readonly rest = new V3()
  bowRest(id: number) { return this.who === id && this.shown === 'bow' && this.glass <= 0.75 ? this.rest : null }
  /** a lion's gait, by its id */
  gait: (mount: number) => Gait | null = () => null

  constructor(models: Models) {
    this.models = models; this.scene.matrixWorldAutoUpdate = false
    const uniforms = () => ({ uEyeAt: { value: this.eyeAt }, uLitAt: { value: this.litAt }, uFlash: { value: 0 }, uTorch: { value: this.torch }, uTorchCol: { value: this.torchCol } })
    const slots = (name: string) => `${models.slots.indexOf(name)}.`
    const make = (name: string, bones: string[], bow: boolean): Held => {
      const m = models.index[name], slot = (n: string) => `${models.slots.indexOf(n)}.`, ids = bones.map((b) => m.bones!.findIndex((q) => q.name === b)), parts = [0, 1, 2, 3].map(() => new THREE.Matrix4())
      while (ids.length < 4) ids.push(-1)
      const mat = material(VS, FS, { uniforms: { uStep: { value: m.step }, uPart: { value: parts }, uBone: { value: ids }, ...uniforms() }, defines: { S_METAL: slot('V_metal'), S_GOLD: slot('V_gold'), ...(bow ? { BOW: 1 } : {}) }, side: THREE.DoubleSide }).main
      const lod = m.lods.findIndex((l) => !l.hd), mesh = new THREE.Mesh(models.geometry(name, lod), mat)
      mesh.frustumCulled = false; mesh.matrixAutoUpdate = false; mesh.visible = false; this.scene.add(mesh)
      return { name, mesh, mat, parts, bones: ids, lod }
    }
    const arm = (kind: string): Held => {
      const parts = [new THREE.Matrix4()], mat = material(ARM_VS, FS, { uniforms: { uPart: { value: [0, 1, 2, 3].map((i) => parts[i] ?? new THREE.Matrix4()) }, ...uniforms() }, defines: { S_PAINT: slots('V_paint'), S_METAL: slots('V_metal'), S_GOLD: slots('V_gold') } }).main, mesh = new THREE.Mesh(armOf(ARMS[kind]), mat)
      mesh.frustumCulled = false; mesh.matrixAutoUpdate = false; mesh.visible = false; this.scene.add(mesh)
      return { name: '', mesh, mat, parts, bones: [], lod: 0 }
    }
    const string = ['Bow', 'BowStringU', 'BowStringL', 'Arrow']
    this.held = { 'king sword': make('U_KingB', ['Sword'], false), 'king arm': arm('king'), 'jonathan bow': make('U_Jonathan', string, true), 'spy bow': make('U_Spy', string, true), 'spy glass': make('U_Spy', ['Spyglass'], false), mane: make('U_Lion', ['P1'], false) }
    this.glassQ = lay(new V3(0.05693, 0.54166, 0.83867), X, Y, new V3(-0.7, 0, 0.7))
    // the sword: the blade straight up, its flat side half towards the eyes
    this.swordQ = lay(new V3(0, 0.541, 0.841), X, Y, new V3(-0.7, 0, 0.7))
    const bow = (name: string): Bow => {
    const at = (n: string) => new V3(...models.index[name].bones!.find((b) => b.name === n)!.pivot), grip = at('Bow')
    const ends: [THREE.Vector3, THREE.Vector3] = [at('BowStringU').sub(grip), at('BowStringL').sub(grip)], mid = ends[0].clone().add(ends[1]).multiplyScalar(0.5), up = ends[0].clone().sub(ends[1]).normalize()
    const back = mid.clone().addScaledVector(up, -mid.dot(up)).normalize(), size = BOW_SIZE * BOW_SPAN / ends[0].distanceTo(ends[1])
    const put = (drawn: boolean) => { const p = bowPose(drawn), q = lay(up, back, p.up, p.string); return { q, at: p.at.sub(mid.clone().multiplyScalar(size).applyQuaternion(q)) } }
    return { up, back, mid, ends, size, rest: put(false), drawn: put(true) }
    }
    this.bows = { jonathan: bow('U_Jonathan'), spy: bow('U_Spy') }
  }
  /** the one thing his hand holds */
  private item(u: Unit): Item | null {
    if (u.kind === 'jonathan') return 'bow'
    if (u.kind === 'spy') return this.bowUp > 0 ? 'bow' : 'glass'
    return u.kind === 'king' ? (u.hand && u.hand.drawn > 0.5 ? 'sword' : 'arm') : null
  }

  /** `dt` 0: the game is paused, everything stays as it is. `k`: how far between two steps. Returns whether there is something to draw. */
  update(u: Unit | null, eye: Eye, dt: number, k: number, now: number, fire?: { burn: number; lantern: boolean; at: THREE.Vector3; seed: number }): boolean {
    // (a torch 1 / 0.32 / 0.09, a lantern 1 / 0.40 / 0.13, a fifth of flicker, a lantern's a third of that: VLTorch.cpp LightInFirstPerson)
    if (fire && fire.burn > 0.01) { const f = 1 + 0.2 * (fire.lantern ? 0.35 : 1) * flicker(this.clock, 0.37) * 2; this.torch.set(fire.at.x, fire.at.y, fire.at.z, fire.burn); this.torchCol.set(1, fire.lantern ? 0.4 : 0.32, fire.lantern ? 0.13 : 0.09).multiplyScalar(f) } else this.torch.w = 0
    if (!u || u.dead || !this.item(u)) { this.who = 0; this.trail.clear(); for (const h of Object.values(this.held)) h.mesh.visible = false; return false }
    if (this.who !== u.id) {
      this.who = u.id; this.swap = -1; this.bowUp = 0; this.shown = this.item(u); this.hits = u.hand?.hits ?? 0; this.raise = this.pull = this.string = this.shake = this.pace = this.flash = this.yawRate = this.pitchRate = 0; this.yaw = eye.hyaw; this.pitch = eye.hpitch; this.hurtAt = u.hurtAt; this.swinging = u.swing >= 0; this.released = true; this.pose.fill(0)
      for (const s of [this.swayY, this.swayP, this.swayR, this.strafe, this.surge, this.heave, this.kick]) s.x = s.v = 0
    }
    if (dt > 0) this.move(u, eye, dt, k, now)
    const held = this.held[u.kind + ' ' + this.shown], gait = u.on ? this.gait(u.on) : null, mane = this.held.mane
    // (with the glass at his eye the picture is the glass's)
    for (const h of Object.values(this.held)) h.mesh.visible = this.glass <= 0.75 && (h === held || h === mane && !!gait)
    // the finest shape that is here
    for (const h of [held, mane]) if (h.name && h.mesh.visible) { const lod = this.models.level(h.name, 0); if (lod !== h.lod) { h.lod = lod; h.mesh.geometry = this.models.geometry(h.name, lod) } }
    this.place(held, u.kind); if (gait) this.crown(mane, gait)
    const swipe = this.shown === 'sword' && u.swing >= 0 ? (u.swing - (1 - k) * 0.05) / SWING : -1
    held.mat.uniforms.uFlash.value = mane.mat.uniforms.uFlash.value = this.flash > 0 ? 1 : 0
    // the camera stands where the eyes do, with a lens of its own
    const c = this.cam, e = eye.cam
    c.position.copy(e.position); c.quaternion.copy(e.quaternion); if (c.aspect !== e.aspect) { c.aspect = e.aspect; c.updateProjectionMatrix() }
    c.updateMatrixWorld(); this.eyeAt.copy(c.matrixWorld); this.litAt.copy(e.position).addScaledVector(held.mat.uniforms.uSun.value as THREE.Vector3, 1.7)
    // the light its blade leaves, from the wind-up to the follow-through
    this.trail.sweep(dt, this.tip.copy(BLADE).multiplyScalar(0.69).applyMatrix4(held.parts[0]).applyMatrix4(this.eyeAt), this.mid.copy(BLADE).multiplyScalar(0.29).applyMatrix4(held.parts[0]).applyMatrix4(this.eyeAt), swipe > 0.25 && swipe < 0.62)
    if (this.shown === 'bow') { const s = Math.tan(e.fov * D / 2) / Math.tan(LENS * D / 2); this.rest.copy(this.bows[u.kind].up).multiplyScalar(NOCK_UP).applyMatrix4(held.parts[0]); this.rest.x *= s; this.rest.y *= s; this.rest.applyMatrix4(this.eyeAt) }
    return true
  }

  private at = new V3(); private spin = new Q4(); private fill = 0
  private move(u: Unit, eye: Eye, dt: number, k: number, now: number) {
    // (in the saddle nothing of his own going shows)
    const archer = u.r.ranged, ease = (r: number) => 1 - Math.exp(-dt * r), up = !!u.on, speed = up ? 0 : Math.hypot(u.vx, u.vy), air = u.jump > 0 && !up
    const pulling = archer && u.swing >= 0 && !u.struck && u.bow > 0 && u.bow < 4
    this.clock += dt; this.raise = Math.min(1, this.raise + dt / 0.34); this.glass = smooth(eye.glass); this.bowUp = pulling ? 1.2 : Math.max(0, this.bowUp - dt)
    // another thing in his hand: down out of the view, up again with it
    const next = this.item(u)
    if (next !== this.shown && this.swap < 0) this.swap = 0
    if (this.swap >= 0) { this.swap += dt / SWAP; if (this.swap >= DOWN) this.shown = next; if (this.swap >= 1) this.swap = -1 }
    const bow = this.shown === 'bow'
    if (u.swing >= 0 && !this.swinging) this.released = false
    this.swinging = u.swing >= 0
    const t = u.swing >= 0 ? Math.max(0, u.swing - (1 - k) * 0.05) : -1
    const want = archer ? cut(0, u.bow === 5 && t >= 0 ? t / 0.42 : -1) : cut(this.shown === 'arm' ? 3 : Math.min(u.hand?.cut ?? 0, CUTS.length - 1), t < 0 ? -1 : t / SWING), near = ease(1 / 0.03)
    for (let i = 0; i < 6; i++) this.pose[i] += (want[i] - this.pose[i]) * near
    // the bow drawn, held, loosed
    const drawing = bow && pulling
    this.fill = drawing ? Math.min(1, t / drawOf(u.kind)) : 0
    this.pull += ((drawing ? smooth(this.fill) : 0) - this.pull) * ease(drawing ? 14 : 9)
    // (the string in three stages, the second at 0.65 and the last at 0.9 of the pull; the tremble only once it is held: VLKingFirstPerson.cpp)
    const e3 = smooth, s1 = 0.45 * e3(this.fill / 0.15), s2 = s1 + (0.78 - s1) * e3((this.fill - 0.65) / 0.08), ready = drawing && u.swing >= drawOf(u.kind) - 0.001, back = !drawing ? 0 : ready ? 1 : s2 + (1 - s2) * e3((this.fill - 0.9) / 0.06)
    this.string += (back - this.string) * ease(back > this.string ? 18 : 60)
    this.shake += ((ready ? 1 : 0) - this.shake) * ease(6)
    if (u.swing >= 0 && u.struck && u.bow !== 5 && !this.released) { this.released = true; this.kick.v += bow ? 130 : 0 }
    // (a blow that lands jolts it back)
    const hits = u.hand?.hits ?? 0; if (hits > this.hits && u.swing >= 0) this.kick.v -= 70; this.hits = hits
    // hurt: a short white flash
    this.flash = Math.max(0, this.flash - dt); this.flashGap = Math.max(0, this.flashGap - dt)
    if (u.hurtAt > this.hurtAt) { this.hurtAt = u.hurtAt; if (!this.flashGap && now - u.hurtAt < 0.3) { this.flash = 0.09; this.flashGap = 0.15 } }
    // the walk's bob
    const run = u.r.run
    this.pace += ((air ? 0 : clamp(speed / run, 0, 1)) - this.pace) * ease(6)
    if (!air) this.bob = (this.bob + 2 * Math.PI * speed * dt / (3.3 + this.pace)) % (2 * Math.PI)
    const amp = this.pace ** 0.7, still = up ? 0 : 1 - Math.min(amp * 2, 1), side = Math.sin(this.bob) * amp, cb = Math.cos(this.bob), down = (Math.sqrt(cb * cb + 0.03) - Math.sqrt(0.03)) / (Math.sqrt(1.03) - Math.sqrt(0.03)) * amp, breath = Math.sin(this.clock * 1.5) * still
    // it lags a turn of the view and springs back (degrees; right and up count up, as the original's do)
    let dy = this.yaw - eye.hyaw; dy = Math.atan2(Math.sin(dy), Math.cos(dy)) / D
    const rr = ease(20); this.yawRate += (dy / dt - this.yawRate) * rr; this.pitchRate += ((this.pitch - eye.hpitch) / D / dt - this.pitchRate) * rr
    this.yaw = eye.hyaw; this.pitch = eye.hpitch
    const lag = (r: number, f = 1) => clamp(-r * 0.014 * f, -5, 5)
    this.swayY.step(lag(this.yawRate), dt, 3.2, 0.55); this.swayP.step(lag(this.pitchRate) * 0.8, dt, 3.2, 0.55); this.swayR.step(lag(this.yawRate, 0.5) * 0.6, dt, 2.6, 0.5)
    const cy = Math.cos(eye.hyaw), sy = Math.sin(eye.hyaw)
    const gx = up ? 0 : u.vx, gy = up ? 0 : u.vy
    this.strafe.step(clamp((gx * sy - gy * cy) / run, -1, 1), dt, 2.6, 0.7); this.surge.step(clamp((gx * cy + gy * sy) / run, -1, 1), dt, 2.6, 0.7)
    // a jump, and the dip as he lands
    if (air) this.fall = Math.max(0, -u.vz * 100); else if (this.jumped) this.heave.v -= Math.min(this.fall * 0.07, 55)
    this.jumped = air; this.heave.step(air ? clamp(-u.vz * 0.7, -4, 4) : 0, dt, 3.2, 0.5); this.kick.step(0, dt, 5, 0.45)
    const s = this.swap, low = clamp(1 - backOut(this.raise) + (s < 0 ? 0 : s < DOWN ? (s / DOWN) ** 2 : 1 - backOut((s - DOWN) / (1 - DOWN))), -0.2, 1), [sp, sw, sr, tf, tr, tu] = this.pose
    // (raised to his eye the glass takes the hand up with it)
    const g = bow ? 0 : this.glass, whole = this.shown === 'arm' ? 0.8 : 0.4
    // centimetres forward, right, up; then degrees
    const f = tf + this.kick.x - this.surge.x * 1.2 - g * 10, r = side * 2.2 + this.swayY.x * 0.3 - this.strafe.x * 1.6 + tr - low * 5 - g * 16, h = -down * 3 + breath * 0.3 + this.heave.x + this.swayP.x * 0.25 - Math.abs(this.surge.x) * 0.8 + tu - low * 62 + g * 12
    this.at.set(r, h, -f).multiplyScalar(0.01)
    this.spin.copy(rot(this.swayP.x + sp * whole - down * 1.6 + Math.sin(this.clock * 1.5 + 0.8) * still * 0.35 - low * 30 + this.kick.x * 0.9 - this.heave.x * 0.8 - g * 55, this.swayY.x + sw * whole - g * 12, this.swayR.x + sr * whole + side * 2.2 + this.strafe.x * 2.8 + Math.sin(this.clock * 0.9) * still * 0.25))
  }

  /** the back of the lion's head at the lower edge of the view */
  private crown(h: Held, g: Gait) {
    const edge = 0.6 * Math.tan(LENS / 2 * D)
    h.parts[0].compose(new V3(0, -edge + (-1 + g.nod - 3 * g.snap - 2.6 * g.dip - 6 * this.fill - 16 * (1 - Math.min(1, this.raise))) / 100, -0.6 - 0.03 * g.snap), rot(-10 + 2 * g.nod - 9 * g.snap - 7 * g.dip, 0, 0.35 * g.bank).multiply(turn(Y, 180)), new V3(0.33, 0.33, 0.33))
  }
  private place(h: Held, kind: string) {
    const bare = this.shown === 'arm', bow = this.shown === 'bow', [sp, sw, sr] = this.pose, B = this.bows[kind] ?? this.bows.jonathan, one = new V3(1, 1, 1), fist = bow ? B.rest.at : bare ? ARM.hand : SWORD_AT, whole = bare ? 0.8 : 0.4
    // the turn about the elbow, out of sight, does not fling the hand away
    const arm = rot(sp * whole, sw * whole, sr * whole), from = fist.clone().sub(PIVOT), root = new THREE.Matrix4().compose(PIVOT.clone().add(this.at).add(from.clone().sub(from.clone().applyQuaternion(arm)).multiplyScalar(0.6)), this.spin, one)
    if (bare) { h.parts[0].compose(ARM.at.clone().sub(PIVOT), ARM.q, one).premultiply(root); return }
    if (!bow) { const sword = this.shown === 'sword'; h.parts[0].compose(from, rot(sp * 0.6, sw * 0.6, sr * 0.6).multiply(sword ? this.swordQ : this.glassQ), one.setScalar(sword ? SWORD_SIZE : 1)).premultiply(root); return }
    const p = this.pull, c = this.clock, up = (Math.sin(c * 41) * 0.62 + Math.sin(c * 27) * 0.38) * this.shake, side = (Math.sin(c * 33 + 1.3) * 0.6 + Math.sin(c * 19 + 0.4) * 0.4) * this.shake
    // drawn, it comes in towards the middle, its top leaning right and its face turned to the eyes
    const at = B.drawn.at.clone().add(new V3(-0.25, 0.03, 0.2)).sub(B.rest.at).multiplyScalar(p).add(from).add(new V3(side * 0.7, up, 0).multiplyScalar(0.004))
    const q = turn(Z, -25 * p + side * 0.5).multiply(turn(Y, 30 * p)).multiply(B.rest.q.clone().slerp(B.drawn.q, p))
    const frame = h.parts[0].compose(at, q, new V3().setScalar(B.size)).premultiply(root)
    // each half of the string turns about its limb's tip and stretches to the nock
    const apex = B.mid.clone().addScaledVector(B.back, Math.max(0.1, ARROW - B.mid.dot(B.back) - 0.06) * this.string)
    for (let i = 0; i < 2; i++) {
      const rest = B.mid.clone().sub(B.ends[i]), now = apex.clone().sub(B.ends[i]), l0 = rest.length(), fix = new Q4().setFromUnitVectors(rest.divideScalar(l0), Y), l1 = now.length()
      h.parts[1 + i].compose(B.ends[i], new Q4().setFromUnitVectors(rest, now.divideScalar(l1)).multiply(fix.clone().invert()), new V3(1, l1 / l0, 1)).multiply(new THREE.Matrix4().makeRotationFromQuaternion(fix)).premultiply(frame)
    }
    if (this.fill > 0) { const nock = apex.addScaledVector(B.up, NOCK_UP), way = B.up.clone().multiplyScalar(NOCK_UP).sub(nock).normalize(); h.parts[3].compose(nock.addScaledVector(way, NOCK_BACK), new Q4().setFromUnitVectors(ARROW_WAY, way), new V3(1, 1, 1)).premultiply(frame) } else h.parts[3].makeScale(0, 0, 0)
  }
}
