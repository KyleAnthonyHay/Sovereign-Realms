// The ways of looking: the overview from above, behind the hero, through his eyes, and the map's postcard.
import * as THREE from 'three'
import type { GameMap } from '../core/map.ts'
import { Spring } from './wheel.ts'

/** metres from his feet to his eyes */
const EYES = 1.67
/** the point the hero's camera hangs from, over his feet */
const PIVOT = 1.42
/** who the view belongs to: `up` how high a saddle lifts him over the mount's feet; `arm` the least the camera hangs back; `free`: in the air, or on a mount;
 *  `eyes`, `ahead`: a beast's own; `nod`: how a hard landing presses the view down (radians) */
export interface Who { x: number; y: number; z: number; jump?: number; up?: number; arm?: number; most?: number; hold?: (px: number, py: number, pz: number, eye: THREE.Vector3, dt: number) => void; free?: boolean; eyes?: number; ahead?: number; nod?: number }

/** the camera angle setting: how steeply each looks down (degrees), all the way in and all the way out: from above, and behind the hero */
export type Angle = 0 | 1 | 2
export const ANGLES = ['Classic (steep)', 'Low', 'Battlefield (shallow)'] as const
const OVER = [[26, 65], [16, 43], [5, 30.5]], HERO = [[20, 59], [11, 36], [2.5, 17]]
/** how fast the zoom's spring draws */
const ZOOM = 14
/** the drawn bow's lens behind him, all the way in: of the open one */
const BEHIND = 0.5
const NEAR = 24, FAR = 680, ARM_NEAR = 6.5, ARM_FAR = 219
/** a notch of the wheel makes the way to what is looked at so many times as long, near and far, from above and behind a hero. (The original's
 *  notch is a step on its zoom's own scale: 2 % close to the ground, 14 % at the usual height, 5 % far out. The owner found that unnatural) */
export const NOTCH = 1.15
/** how wide the lenses are, across (degrees): from above, behind the hero */
const OVER_LENS = 30, HERO_LENS = 40
const D = Math.PI / 180, S21 = Math.tan(21 * D)
const mix = (a: number, b: number, t: number) => a + (b - a) * t, clamp = (v: number, a: number, b: number) => Math.min(b, Math.max(a, v)), smooth = (a: number, b: number, v: number) => { const t = clamp((v - a) / (b - a), 0, 1); return t * t * (3 - 2 * t) }

export class Eye {
  readonly cam = new THREE.PerspectiveCamera(42, 1, 0.3, 2400)
  readonly focus = new THREE.Vector3()        // on the ground, three's axes
  private map: GameMap
  x = 0; y = 0; yaw = 0; pitch = 0.5
  /** how far out: 0 all the way in .. 1 the whole map; the hero's camera has its own */
  z = 0.18; private tz = 0.18; hz = 0.19
  angle: Angle = 2
  private tx = 0; private ty = 0; private tyaw = 0
  /** the zoom runs on springs; `lx`, `ly`: what the view still has to go sideways to keep the ground under the pointer, in step with it */
  private zs = new Spring(); private xs = new Spring(); private ys = new Spring(); private lx = 0; private ly = 0; private bs = new Spring(); private ds = new Spring()
  private share = 1; private gz = 0; private rise = 0; private riseV = 0; private soft = NaN
  private aspect = 16 / 9; private whole = 0; private wholeKey = ''
  /** behind him: where he looks; `hlook` the mouse's share of the pitch (degrees, up is more) */
  hero = false; hyaw = 0; hpitch = 0.07; private hlook = 0; private base = 0; private hd = 14; private blend = 1; private tilt = 0
  private trail = new THREE.Vector3(NaN, 0, 0)
  /** the spyglass at his eye, 0..1: eight times nearer; the lens drawn in, 0..1 of `narrow` */
  glass = 0; tele = 0; narrow = 1
  /** through his eyes; `lens`: how wide they see (degrees, up and down), `running`: a little wider still */
  first = false; lens = 70; running = false; private runs = 0; private span01 = 0.55; private stepZ = 0; private lastZ = 0; private eyes = new THREE.Vector3(); private wide = 0
  /** the map's postcard, while it is up */
  card: { at: THREE.Vector3; to: THREE.Vector3; fov: number } | null = null
  /** look speed (1: as it always was) and which ways it is turned round: 1 left and right, 2 up and down */
  speed = 1; invert = 0
  private was = new THREE.Vector3(); private wasQ = new THREE.Quaternion(); private wasF = 42
  private _t = new THREE.Quaternion(); private _x = new THREE.Vector3(1, 0, 0)
  private _p = new THREE.Vector3(); private _q = new THREE.Quaternion(); private _m = new THREE.Matrix4()
  private _aim = new THREE.Vector3(); private _up = new THREE.Vector3(0, 1, 0); private _ndc = new THREE.Vector2()
  /** the top of a building over a point of the map, if one stands there */
  roof?: (x: number, y: number) => number
  constructor(map: GameMap) { this.map = map }

  // ---------------------------------------------------------------- how far
  /** metres from the focus: the usual curve, and in the last quarter on out to where the whole map is in view */
  private far(z: number) { const d = mix(NEAR, FAR, z * z), w = this.wholeMap(); return w > FAR ? d + (w - FAR) * smooth(0.75, 1, z) : d }
  get dist() { return this.far(this.z) }
  /** where the zoom is going, in metres */
  get aimed() { return this.far(this.tz) }
  private back(d: number) {
    const z = Math.sqrt(clamp((d - NEAR) / (FAR - NEAR), 0, 1)); if (z <= 0.75 || this.wholeMap() <= FAR) return z
    let lo = 0.75, hi = 1; for (let i = 0; i < 40; i++) { const m = (lo + hi) / 2; if (this.far(m) < d) lo = m; else hi = m }
    return hi
  }
  /** the hero's arm for his own zoom, and what bounds it now: a mount's size, a hall's walls */
  private armOf(z: number) { return mix(ARM_NEAR, ARM_FAR, z * z) }
  private least = 0; private most = 1e9
  /** nothing nearer behind him: the next notch is through his eyes */
  get nearest() { return this.hz <= 0.001 || this.armOf(this.hz) <= this.least * 1.001 || this.most <= ARM_NEAR }
  /** the nearest the map's ground, turned any way, fits the view */
  private wholeMap() {
    const key = `${this.angle}|${this.aspect.toFixed(3)}`
    if (key === this.wholeKey) return this.whole
    this.wholeKey = key
    const half = (this.map.half - 24) * 1.05, th = Math.tan(OVER_LENS * D / 2) * this.fit, tv = th / this.aspect, a = OVER[this.angle][1] * D, ca = Math.cos(a), sa = Math.sin(a)
    let need = 0
    for (let y = 0; y <= 8; y++) {
      const c = Math.cos(y * 11.25 * D), s = Math.sin(y * 11.25 * D)
      let lo = NEAR, hi = half * 40
      for (let i = 0; i < 40; i++) {
        const d = (lo + hi) / 2; let ok = true
        for (let k = 0; k < 4 && ok; k++) { const X = (k & 1 ? half : -half), Y = (k & 2 ? half : -half), f = X * c + Y * s, r = -X * s + Y * c, v = f * ca + d; ok = v > 1 && Math.abs(r) <= v * th && Math.abs(f * sa) <= v * tv }
        if (ok) hi = d; else lo = d
      }
      need = Math.max(need, hi)
    }
    return (this.whole = need)
  }
  /** (a tall window: the lens keeps its width across a square, not across the narrow side) */
  private get fit() { return Math.max(1, this.aspect) === this.aspect ? 1 : this.aspect }
  private across(deg: number) { return 2 * Math.atan(Math.tan(deg * D / 2) / Math.max(1, this.aspect)) / D }

  go(x: number, y: number, now = false, dist?: number) { this.tx = x; this.ty = y; if (dist) this.tz = this.back(dist); if (now) { this.x = x; this.y = y; this.z = this.tz; this.halt(); this.gz = this.map.stand(x, y); this.rise = this.riseV = 0; this.soft = NaN } this.clampT() }
  pan(dx: number, dy: number) { const c = Math.cos(this.yaw), s = Math.sin(this.yaw); this.tx += dx * c - dy * s; this.ty += dx * s + dy * c; this.clampT() }
  private halt() { this.lx = this.ly = this.zs.v = this.xs.v = this.ys.v = 0 }
  /** the wheel over a point of the ground, which stays where it is on the screen as one comes nearer */
  zoomAt(n: number, at: { x: number; y: number } | null) {
    const d = this.aimed; this.zoom(n)
    const f = this.aimed / d; if (f > 0.999 || !at) return
    const x = this.tx, y = this.ty, dx = (at.x - x) * (1 - f), dy = (at.y - y) * (1 - f), k = Math.min(1, (d * 0.25 * Math.max(1, Math.abs(n))) / Math.max(Math.hypot(dx, dy), 1e-6))
    this.tx += dx * k; this.ty += dy * k; this.clampT(); this.lx -= this.tx - x; this.ly -= this.ty - y
  }
  /** the wheel, in notches (out is more) */
  zoom(n: number) {
    const f = NOTCH ** n
    if (!this.hero) { this.tz = this.back(this.aimed * f); return }
    // (from where the arm is, not from where it would be without its bounds: no notch is spent on nothing)
    const a = Math.max(this.armOf(this.hz), this.least); if (n > 0 && a >= this.most) return
    const d = Math.min(a, this.most) * f; this.hz = n < 0 && d <= Math.max(this.least, ARM_NEAR) ? 0 : Math.sqrt(clamp((d - ARM_NEAR) / (ARM_FAR - ARM_NEAR), 0, 1))
  }
  /** how fast the keys move the view, metres a second */
  get pace() { return mix(14, 119, this.z) }
  /** screen to ground: metres a pixel at the focus */
  get perPixel() { return (2 * Math.tan(this.cam.fov * D / 2) * this.dist) / innerHeight }
  turn(a: number) { if (this.hero) this.hyaw += a; else this.tyaw += a }
  face(a: number) { this.yaw = this.tyaw = a }
  north() { this.tyaw = Math.round(this.tyaw / (Math.PI * 2)) * Math.PI * 2 }
  level(yaw = Math.PI / 2) { this.hyaw = yaw; this.hlook = this.hpitch = 0 }
  get arm() { return this.first ? 0 : this.hd }
  restoreZoom(z: number) { this.z = this.tz = clamp(z, 0, 1); this.zs.v = 0 }
  private clampT() { const H = this.map.half - 40; this.tx = Math.min(H, Math.max(-H, this.tx)); this.ty = Math.min(H, Math.max(-H, this.ty)) }
  get target() { return { x: this.tx, y: this.ty, z: this.tz } }
  /** as it would be for a lens of 42 degrees: what is about as big on the screen */
  get near42() { return (this.hero ? this.hd : this.dist) * Math.tan(this.cam.fov * D / 2) / S21 }
  /** metres of ground the view takes in, about (a low view sees far) */
  get span() { const n = this.near42 * 1.12; return this.hero ? Math.max(70, n * 3) : n * clamp(0.62 / Math.sin(Math.max(0.05, this.pitch)), 1, 3) }

  /** what turns or shortens the arm behind him for a ship's masts and castles (src/input/deckcam.ts) */
  bend?: { keep(px: number, py: number, pz: number, eye: THREE.Vector3, dt: number): boolean; way: { x: number; y: number; z: number } }
  /** so near his head that he must not be drawn */
  get close() { return this.hero && (this.first || this.blend < 1) && this.cam.position.distanceTo(this.eyes) < 1.15 }
  /** the view is his own: what he holds is shown */
  get seeing() { return this.hero && this.first && this.blend >= 0.5 }
  /** where the crosshair stands, from the top of the screen (0..1): over him, or in the middle of his own view */
  get cross() { return 0.5 - 0.14 * (1 - this.wide) * (1 - smooth(0, 1, this.glass)) }

  /** what is to be seen past the trees: the point, and how far round it (0: they all stay) */
  cut(who: Who | null, out: THREE.Vector4) {
    if (this.card || this.glass > 0.1 || this.hero && (!who || this.first || this.blend < 1)) { out.w = 0; return }
    if (this.hero) out.set(who!.x, who!.z + (who!.jump ?? 0) + 1.1, -who!.y, clamp(0.12 * this.hd, 1.3, 9)); else out.set(this.focus.x, this.gz + 1, this.focus.z, clamp(0.14 * this.dist, 2.5, 25) * this.share)
  }
  private glide(s: number) { this.blend = 0; this.span01 = s; this.was.copy(this.cam.position); this.wasQ.copy(this.cam.quaternion); this.wasF = this.cam.fov }
  enter(on: boolean, yaw?: number) { if (this.hero === on) return; this.hero = on; this.halt(); this.glide(0.55); if (on) { if (yaw !== undefined) this.hyaw = yaw; this.hlook = 0; this.trail.x = NaN; this.soft = NaN } else { this.first = false; this.wide = 0 } this.near() }
  /** into his eyes, or back behind him */
  through(on: boolean) { if (this.first === on) return; this.first = on; this.glide(0.25); if (on) this.hpitch = 0.07; else this.trail.x = NaN; this.stepZ = 0; this.lastZ = NaN; this.near() }
  /** there at once, not gliding */
  still() { this.blend = 1 }
  /** another is in hand: the camera goes over to him, looking the same way */
  next() { this.glide(0.55); this.trail.x = NaN; this.soft = NaN; this.stepZ = 0; this.lastZ = NaN; this.near() }
  /** how he looks at the one in hand, to be kept with a battle and put back */
  get pose() { return [this.hyaw, this.hz, this.hlook, this.hpitch] }
  set pose(p: number[]) { if (p.length === 4 && p.every(Number.isFinite)) [this.hyaw, this.hz, this.hlook, this.hpitch] = p }
  /** the look level again */
  calm() { this.hlook = 0 }
  /** the postcard, or back from it */
  show(card: Eye['card']) { if (!this.card && !card) return; this.glide(card ? 0.6 : 0.4); this.card = card; this.near() }
  /** the mouse: calmer through a narrowed lens, and the further the camera hangs behind him */
  look(dx: number, dy: number) {
    const t = Math.tan(this.cam.fov * D / 2), open = Math.tan(this.open * D / 2), f = this.speed * clamp(Math.sqrt(t / open), 0.45, 1) * (this.first ? 1 : mix(1, 0.45, this.hz)), sx = this.invert & 1 ? -1 : 1, sy = this.invert & 2 ? -1 : 1
    this.hyaw -= dx * 0.0024 * f * sx
    if (this.first) this.hpitch = clamp(this.hpitch + dy * 0.00192 * f * sy, -1.4, 1.4); else this.hlook = clamp(this.hlook - dy * 0.00192 * f * sy / D, -40, 32)
  }
  /** his lens, wide open */
  private get open() { return mix(this.across(HERO_LENS), this.lens * (1 + 0.057 * this.runs), this.wide) }
  // (walls stand nearer to the eyes than to a camera behind him)
  private near() { const n = this.first && !this.card ? 0.12 : this.hero || this.card ? 0.3 : clamp(this.dist * 0.015, 0.3, 12); if (this.cam.near !== n) { this.cam.near = n; this.cam.updateProjectionMatrix() } }
  /** over the ground under it, and over a roof; the ground's steps are ridden over: up fast, down slowly */
  private above(x: number, y: number, z: number, clear: number, dt: number) {
    const here = Math.max(0, this.map.stand(x, y)), want = here
    this.soft = Number.isNaN(this.soft) ? want : this.soft + (want - this.soft) * (1 - Math.exp(-dt * (want > this.soft ? 12 : 2.5)))
    this.soft = Math.max(this.soft, here - clear * 0.55)
    return Math.max(z, this.soft + clear)
  }

  update(dt: number, aspect: number, who: Who | null) {
    const cam = this.cam, ease = (r: number) => 1 - Math.exp(-dt * r)
    if (cam.aspect !== aspect) { cam.aspect = aspect; cam.updateProjectionMatrix() }
    this.aspect = aspect
    const p = this._p, q = this._q, m = this._m, aim = this._aim, upw = this._up
    const up = who?.up ?? 0, ah = who?.ahead ?? 0
    this.wide = clamp(this.wide + (this.first ? dt : -dt) / 0.25, 0, 1); this.runs += ((this.running ? 1 : 0) - this.runs) * ease(5)
    if (this.hero && who) this.eyes.set(who.x + Math.cos(this.hyaw) * ah, who.z + (who.jump ?? 0) + up + (who.eyes ?? EYES), -(who.y + Math.sin(this.hyaw) * ah))
    if (this.card) {
      p.copy(this.card.at); m.lookAt(p, this.card.to, upw); q.setFromRotationMatrix(m); this.focus.copy(this.card.to)
    } else if (this.hero && who && this.first) {
      // a step of the ground is ridden over, not jolted at (in a jump his height is his own, whatever passes under him)
      const dz = Math.abs(who.jump ?? 0) > 1e-4 ? 0 : who.z - this.lastZ; this.lastZ = who.z
      this.stepZ = Math.abs(dz) <= 0.65 && !who.free ? Math.min(0.7, Math.max(-0.7, this.stepZ - dz)) * Math.exp(-dt * 11) : 0
      const cy = Math.cos(this.hyaw), sy = Math.sin(this.hyaw), low = this.hpitch + (who.nod ?? 0), cp = Math.cos(low), sp = Math.sin(low)
      p.copy(this.eyes); p.y += this.stepZ
      m.lookAt(p, aim.set(p.x + cy * cp, p.y - sp, p.z - sy * cp), upw); q.setFromRotationMatrix(m)
      this.focus.set(who.x + cy * 18, who.z, -(who.y + sy * 18)); this.x = this.tx = who.x; this.y = this.ty = who.y; this.yaw = this.tyaw = this.hyaw - Math.PI / 2
    } else if (this.hero && who) {
      const H = HERO[this.angle], base = mix(H[0], H[1], this.hz), arm = Math.min(this.most = who.most ?? 1e9, Math.max(this.least = who.arm ?? 0, this.armOf(this.hz))), fresh = Number.isNaN(this.trail.x)
      if (fresh) { this.base = base; this.hd = arm; this.bs.v = this.ds.v = 0 } else { this.base = this.bs.step(this.base, base, 12, dt); this.hd = this.ds.step(this.hd, arm, 12, dt) }
      // The mouse trails the hand at 6/s. Leave the wheel's springs independent.
      this.tilt = mix(this.tilt, this.base - clamp(this.base - this.hlook, -8, 80), fresh ? 1 : Math.min(1, 6 * dt))
      const down = clamp(this.base - this.tilt, -8, 80) * D + (who.nod ?? 0), cy = Math.cos(this.hyaw), sy = Math.sin(this.hyaw), cp = Math.cos(down), sp = Math.sin(down)
      // the point it hangs from trails him a little (tighter behind a mount); the spyglass looks on ahead
      const g = 26 * smooth(0, 1, this.glass), T = this.trail, l = fresh ? 1 : ease(who.free ? 22 : 7), px = who.x, py = who.y, pz = who.z + (who.jump ?? 0) + up + PIVOT
      T.x = fresh ? px : T.x + (px - T.x) * l; T.y = fresh ? py : T.y + (py - T.y) * l; T.z = fresh ? pz : T.z + (pz - T.z) * l
      const fx = T.x + cy * g, fy = T.y + sy * g, x = fx - cy * cp * this.hd, y = fy - sy * cp * this.hd, z = T.z + sp * this.hd, over = this.above(x, y, z, 0.6, dt)
      p.set(x, over, -y)
      // (lifted over the ground, it still looks at him)
      if (over > z + 1e-3) aim.set(fx, T.z, -fy); else aim.set(x + cy * cp, over - sp, -(y + sy * cp))
      // (in the great hall it stops at the masonry: input/hallcam.ts)
      if (who.hold) { const ox = p.x, oy = p.y, oz = p.z; who.hold(T.x, T.y, T.z, p, dt); aim.x += p.x - ox; aim.y += p.y - oy; aim.z += p.z - oz }
      // (aboard, masts and castles turn or shorten the arm)
      if (this.bend?.keep(T.x, T.y, T.z, p, dt)) { const w = this.bend.way; aim.set(T.x - w.x * 20, T.z - w.z * 20, -(T.y - w.y * 20)) }
      m.lookAt(p, aim, upw); q.setFromRotationMatrix(m)
      this.focus.set(who.x + cy * 18, who.z, -(who.y + sy * 18)); this.x = this.tx = who.x; this.y = this.ty = who.y; this.yaw = this.tyaw = this.hyaw - Math.PI / 2
    } else {
      // (the way to the pointer goes on the zoom's own spring; every other way goes as it always did)
      const ox = this.x - this.lx, oy = this.y - this.ly; this.lx = this.xs.step(this.lx, 0, ZOOM, dt); this.ly = this.ys.step(this.ly, 0, ZOOM, dt)
      this.x = ox + (this.tx - ox) * ease(13) + this.lx; this.y = oy + (this.ty - oy) * ease(13) + this.ly; this.z = this.z === this.tz && !this.zs.v ? this.z : this.back(Math.exp(this.zs.step(Math.log(this.dist), Math.log(this.aimed), ZOOM, dt))); this.yaw += (this.tyaw - this.yaw) * ease(9)
      // far out the focus goes to the middle of the map
      const e = this.wholeMap() > FAR ? smooth(0.75, 1, this.z) : 0, X = this.x * (1 - e), Y = this.y * (1 - e), dist = this.dist
      const g = Math.max(0, this.map.stand(X, Y)); this.gz += (g - this.gz) * ease(mix(6, 2.5, this.z))
      const A = OVER[this.angle], base = mix(A[0], A[1], this.angle === 2 ? this.z ** 1.5 : this.z) * D
      const fx = -Math.sin(this.yaw), fy = Math.cos(this.yaw)
      // the shallow view goes over the ridges and houses between it and what it looks at, by 22 degrees at the most
      const share = this.share = this.angle === 2 ? 1 - smooth(0.6, 0.75, this.z) : 0
      const want = share > 0 ? (this.clearOf(X, Y, fx, fy, base, dist) - base) * share : 0
      { const w = 2 / (want > this.rise ? 0.18 : 0.9), d = this.rise - want, k = Math.exp(-w * dt), v = this.riseV + w * d; this.riseV = (this.riseV - w * v * dt) * k; this.rise = want + (d + v * dt) * k }
      this.pitch = Math.min(1.5, base + Math.max(0, this.rise))
      const h = Math.cos(this.pitch) * dist, x = X - fx * h, y = Y - fy * h
      let z = this.above(x, y, this.gz + Math.sin(this.pitch) * dist, 1.5, dt)
      const top = this.roof?.(x, y) ?? -1; if (top > 0 && z < top + 0.75) z = top + 0.75
      p.set(x, z, -y)
      m.lookAt(p, aim.set(X, this.gz, -Y), upw); q.setFromRotationMatrix(m)
      this.focus.set(X, this.gz, -Y)
    }
    if (!this.hero && Math.abs(clamp(this.dist * 0.015, 0.3, 12) - cam.near) > 0.05 * cam.near) this.near()
    // the lens: a mount's rider, an archer or the Spy draws it in; the glass is the nearest of all
    let fov = this.card ? this.card.fov : !this.hero ? this.across(OVER_LENS) : this.open
    if (this.hero && !this.card) {
      // (measured across the picture, as the original's: 40 degrees is all the way in)
      const wide = 2 * Math.atan(Math.tan(fov * D / 2) * Math.max(1, aspect)) / D, t = this.tele, bow = mix(1, mix(BEHIND, clamp(HERO_LENS / wide, 0.2, 1) / (this.narrow > 1 ? 1.2 : 1), this.wide), t), lens = Math.min(bow, mix(1, 0.125, smooth(0, 1, this.glass)))
      const was = Math.tan(fov * D / 2); fov = this.across(wide * lens)
      // (behind him the crosshair stands over the middle: what is under it stays there as the lens closes)
      const off = (1 - 2 * this.cross) * (1 - smooth(0, 1, this.glass)); if (off > 1e-4 && t > 0) q.multiply(this._t.setFromAxisAngle(this._x, Math.atan(off * was) - Math.atan(off * Math.tan(fov * D / 2))))
    }
    if (this.blend < 1) { this.blend = Math.min(1, this.blend + dt / this.span01); const b = this.blend * this.blend * (3 - 2 * this.blend); cam.position.lerpVectors(this.was, p, b); cam.quaternion.slerpQuaternions(this.wasQ, q, b); if (!this.hero || this.span01 !== 0.25) fov = mix(this.wasF, fov, b) } else { cam.position.copy(p); cam.quaternion.copy(q) }
    const reach = this.hero ? 2400 : Math.max(2400, this.dist * 2 + 600)
    if (Math.abs(cam.fov - fov) > 0.002 || Math.abs(cam.far - reach) > 100) { cam.fov = fov; cam.far = reach; cam.updateProjectionMatrix() }
    cam.updateMatrixWorld()
  }
  /** how steep the view must be to see the focus over what stands between */
  private clearOf(X: number, Y: number, fx: number, fy: number, base: number, dist: number) {
    const flat = Math.max(1, dist * Math.cos(base)), skip = Math.max(3.5, 0.08 * flat)
    let need = Math.tan(base)
    for (let i = 1; i <= 14; i++) {
      const s = (i / 14) ** 1.5, d = flat * s; if (d < skip) continue
      const x = X - fx * d, y = Y - fy * d, roof = this.roof?.(x, y) ?? -1
      need = Math.max(need, (this.map.stand(x, y) - 1.5 - this.gz) / d); if (roof > 0) need = Math.max(need, (roof + 1.5 * s - this.gz) / d)
    }
    return clamp(Math.atan(need), base, base + 22 * D)
  }

  private ray = new THREE.Raycaster()
  /** the ray through a point of the screen (-1..1), three's axes */
  through2(nx: number, ny: number) { this.ray.setFromCamera(this._ndc.set(nx, ny), this.cam); return this.ray.ray }
  /** the ground under a point of the screen (-1..1), map axes; `from`: metres along the way before it counts */
  pick(nx: number, ny: number, from = 0): { x: number; y: number; z: number } | null {
    this.ray.setFromCamera(this._ndc.set(nx, ny), this.cam)
    const o = this.ray.ray.origin, d = this.ray.ray.direction
    if (d.y > -0.002 && o.y > 180) return null
    let t = from, last = from
    const R = this.cam.far
    for (let i = 0; i < 1200 && t < R; i++) {
      const x = o.x + d.x * t, y = o.y + d.y * t, z = o.z + d.z * t, g = Math.max(0, this.map.stand(x, -z))
      if (y <= g) { let a = last, b = t; for (let k = 0; k < 10; k++) { const c = (a + b) / 2; if (o.y + d.y * c <= Math.max(0, this.map.stand(o.x + d.x * c, -(o.z + d.z * c)))) b = c; else a = c } return { x: o.x + d.x * b, y: -(o.z + d.z * b), z: o.y + d.y * b } }
      last = t; t += Math.max(0.3, (y - g) * 0.32)
      if (y > 260 && d.y >= 0) return null
      if (t > 1700 && (Math.abs(x) > this.map.half * 2.2 || Math.abs(z) > this.map.half * 2.2) && d.y > -0.05) return null
    }
    return null
  }
  /** where a point of the world lies on the screen in pixels; z > 1 = behind */
  project(x: number, y: number, z: number, w: number, h: number, out: THREE.Vector3) { out.set(x, z, -y).project(this.cam); out.x = (out.x * 0.5 + 0.5) * w; out.y = (0.5 - out.y * 0.5) * h; return out }
}
