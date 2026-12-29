// The Lion of Judah and the horses: every joint worked out each frame, as VLLion.cpp and VLHorse.cpp do it, and written into
// one row of a picture per beast; the troops' own shader reads it back. Lengths here are the original's centimetres,
// in a frame with x to the left, y up and z ahead.
import * as THREE from 'three'
import { ME } from '../core/me.ts'
import { hopOf, type Unit, type World } from '../sim/world.ts'
import { MOUNT } from '../sim/mounts.ts'
import type { Fx } from './fx.ts'
import { Batch, type Models } from './models.ts'
import { UNIT_FS, UNIT_VS, flashOf } from './troops.ts'
import { material } from './shade.ts'
import { GOLD, GOLD_FAR, UNITS, goldOf } from './gold.ts'
import type { Steps } from './steps.ts'

const PARTS = 25, W = PARTS * 3, D = Math.PI / 180
const BODY = 0, HEAD = 1, JAW = 2, TAIL = 3, THIGH = 7, CALF = 11, PAW = 15, WING = 19
type V = THREE.Vector3; type Q = THREE.Quaternion
interface Frame { p: V; q: Q }
const clamp = (x: number, a: number, b: number) => Math.min(b, Math.max(a, x))
const mix = (a: number, b: number, t: number) => a + (b - a) * t
const smooth = (a: number, b: number, x: number) => { const t = clamp((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t) }
const S = Math.sin, C = Math.cos, PI = Math.PI
/** scratch vectors and turns: a pose takes a few hundred, and leaves none behind */
const vs: V[] = [], qs: Q[] = []; let nv = 0, nq = 0
const raw = (x: number, y: number, z: number) => { const v = vs[nv] ?? (vs[nv] = new THREE.Vector3()); nv++; return v.set(x, y, z) }
const quat = () => { const q = qs[nq] ?? (qs[nq] = new THREE.Quaternion()); nq++; return q.identity() }
/** a place or a way in the original's own axes: ahead, right, up */
const at = (x: number, y: number, z: number) => raw(-y, z, x)
const UP = new THREE.Vector3(0, 1, 0), DOWN = new THREE.Vector3(0, -1, 0), AX = new THREE.Vector3(1, 0, 0), AZ = new THREE.Vector3(0, 0, 1), basis = new THREE.Matrix4(), t1 = new THREE.Quaternion()
/** the original's rotator: pitch (nose up), yaw (to the right), roll (right side down), in degrees */
const rot = (p: number, y: number, r: number) => quat().setFromAxisAngle(UP, -y * D).multiply(t1.setFromAxisAngle(AX, -p * D)).multiply(t1.setFromAxisAngle(AZ, r * D))
const vec = (v: V, f: Frame) => raw(v.x, v.y, v.z).applyQuaternion(f.q).add(f.p)
const join = (p: V, q: Q, f: Frame): Frame => ({ p: vec(p, f), q: quat().copy(f.q).multiply(q) })

interface Look {
  clock: number; seen: number; spread: number; run: number; cycle: number; air: V; turn: number; bank: number; yaw: number; press: number; spring: number; flare: number; pounce: number; wasAir: boolean
  tail: number[]; flex: number[][][]; planted: boolean[]; row: number; saddle: Frame; peak: number; lion: boolean; dip: number
}
export class Beasts {
  private models: Models
  private data = new Float32Array(W * 32 * 4); private rows = 32
  private tex: THREE.DataTexture
  private mats = new Map<string, { main: THREE.ShaderMaterial; depth: THREE.ShaderMaterial }>()
  private view = new Map<string, Batch>(); private cast = new Map<string, Batch>()
  private looks = new Map<number, Look>()
  private gold = new Map<string, Batch>()
  steps: Steps | null = null
  /** through a hero's eyes nothing is shown through anything */
  close = false
  /** round his own eyes: a beast of his that stands there is not drawn (as render/troops.ts `clear`) */
  clear: { x: number; y: number; r: number } | null = null; private cleared = new Set<number>()
  private scene: THREE.Scene; private shadow: THREE.Scene
  private sp = new THREE.Sphere(new THREE.Vector3(), 2.4)
  hasCasters = false
  constructor(models: Models, scene: THREE.Scene, shadow: THREE.Scene) {
    this.models = models; this.scene = scene; this.shadow = shadow; this.tex = this.sheet()
    for (const n of ['U_Lion', 'U_Horse']) {
      const uniforms = { uStep: { value: models.index[n].step }, uPose: { value: this.tex }, uPivot: { value: Array.from({ length: PARTS }, () => new THREE.Vector3()) } }, defines = { PIV: PARTS }
      this.mats.set(n, material(UNIT_VS, UNIT_FS, { uniforms, defines, side: THREE.DoubleSide }))
      const g = new Batch(models.geometry(n, 3), goldOf(UNIT_VS, uniforms, defines), true); g.mesh.renderOrder = GOLD; this.gold.set(n, g); scene.add(g.mesh)
      for (const l of [2, 3]) { this.batch(false, n, l); this.batch(true, n, l) }
    }
  }
  private sheet() { const t = new THREE.DataTexture(this.data, W, this.rows, THREE.RGBAFormat, THREE.FloatType); t.magFilter = t.minFilter = THREE.NearestFilter; t.needsUpdate = true; return t }
  private batch(depth: boolean, n: string, l: number) {
    const set = depth ? this.cast : this.view, k = n + l
    let b = set.get(k)
    if (!b) { const m = this.mats.get(n)!; b = new Batch(this.models.geometry(n, l), depth ? m.depth : m.main, true); if (!depth) b.mesh.renderOrder = UNITS; set.set(k, b); (depth ? this.shadow : this.scene).add(b.mesh) }
    return b
  }
  fresh() { this.looks.clear() }

  /** where a rider's hips are, over the mount's feet: ahead, right, up in metres, and how the saddle is tilted */
  seat(mount: number): { x: number; y: number; z: number; pitch: number; roll: number } | null {
    const l = this.looks.get(mount)
    if (!l) return null
    const { p, q } = l.saddle, fy = 2 * (q.y * q.z - q.w * q.x), ry = -2 * (q.x * q.y + q.z * q.w)       // (how far its nose, and its right side, point up)
    return { x: p.z / 100, y: -p.x / 100, z: p.y / 100, pitch: Math.asin(clamp(fy, -1, 1)), roll: Math.asin(clamp(-ry, -1, 1)) }
  }
  /** 0 on the ground to 1 with wings spread, and how the last landing presses it down */
  pressed(mount: number) { return this.looks.get(mount)?.press ?? 0 }
  spread(mount: number) { return this.looks.get(mount)?.spread ?? 0 }
  /** a lion's nod, its snap at a foe, its dip in a dive and its bank, for its rider's eyes */
  gait(mount: number) {
    const l = this.looks.get(mount); if (!l?.lion) return null
    const g = this.nod; g.nod = l.run * S(l.cycle) + l.spread * S(l.clock * 5); g.snap = smooth(0.1, 0.32, l.pounce) - smooth(0.32, 0.64, l.pounce); g.dip = l.dip; g.bank = l.bank
    return g
  }
  private nod = { nod: 0, snap: 0, dip: 0, bank: 0 }
  /** through its rider's eyes the lion itself is not drawn: the view shows its mane (hand.ts) */
  under = 0

  update(world: World, k: number, dt: number, cam: THREE.PerspectiveCamera, fr: THREE.Frustum, hidden: number, detail: number, shadowFr: THREE.Frustum, fx: Fx) {
    for (const b of this.view.values()) b.clear()
    for (const b of this.cast.values()) b.clear()
    for (const b of this.gold.values()) b.clear()
    this.hasCasters = false
    const now = world.time - (1 - k) * 0.05, cp = cam.position, sp = this.sp
    let row = 0
    for (const u of world.units) {
      if (!u.r.mount) continue
      if (u.team !== ME.team && !u.dead && !world.sees(ME.team, u)) continue
      if (u.dead && u.team !== ME.team && !world.spots1(ME.team, u.x, u.y)) continue
      const age = u.dead ? now - u.dead : 0
      if (age > 6) continue
      const x = u.px + (u.x - u.px) * k, y = u.py + (u.y - u.py) * k, z = u.dead ? Math.max(world.map.stand(u.x, u.y), u.z - 9.5 * age * age) : u.pz + (u.z - u.pz) * k + hopOf(u, k)
      let dy = u.yaw - u.pyaw; if (dy > PI) dy -= 2 * PI; if (dy < -PI) dy += 2 * PI
      const yaw = u.pyaw + dy * k, lion = u.kind === 'lion', name = lion ? 'U_Lion' : 'U_Horse'
      sp.center.set(x, z + 1.3, -y); sp.radius = lion ? 3.6 : 2
      const own = u.id === hidden, C = this.clear, near = !!C && !own && u.id !== this.under && u.team === ME.team && !u.dead && Math.hypot(x - C.x, y - C.y) < C.r + (this.cleared.has(u.id) ? 0.3 : 0), vis = !near && (!own || lion) && (!lion || u.id !== this.under) && fr.intersectsSphere(sp), sh = shadowFr.intersectsSphere(sp), d = cp.distanceTo(sp.center)
      if (near) this.cleared.add(u.id); else this.cleared.delete(u.id)
      let l = this.looks.get(u.id)
      if (!l) this.looks.set(u.id, (l = { clock: (u.id * 1.37) % 9, seen: 0, spread: 0, run: 0, cycle: 0, air: new THREE.Vector3(), turn: 0, bank: 0, yaw, press: 0, spring: 0, flare: 0, pounce: 1, wasAir: false, tail: new Array(8).fill(0), flex: [0, 1].map(() => [0, 1, 2].map(() => [0, 0, 0])), planted: [true, true, true, true], row: 0, saddle: { p: new THREE.Vector3(0, 140, 0), q: new THREE.Quaternion() }, peak: 0, lion, dip: 0 }))
      l.seen = now
      if (!vis && !sh && !own && !u.under) continue
      if (row + 1 >= this.rows) this.grow()
      l.row = row; nv = nq = 0
      const step = Math.min(dt, 0.1)
      l.clock += step
      if (lion) this.lion(u, l, x, y, z, yaw, k, step, age, world, vis && d < 90 ? fx : null)
      else this.horse(u, l, x, y, z, step, age, vis && d < 60 ? fx : null)
      const flash = u.dead ? 0 : flashOf((now - u.hurtAt) / 0.16)
      // (through its own eyes it sees its forelegs and its wings, not its trunk and head: a second row, without them)
      if (own && lion) { const o = row * W * 4, d = this.data; d.copyWithin(o + W * 4, o, o + W * 4); d.fill(0, o + W * 4, o + W * 4 + (JAW + 1) * 12) }
      const write = (q: Batch, r = row) => { const o = q.add(x, z, -y, yaw + PI / 2, r, r, 0, 0), c = q.c!; c[o] = 1; c[o + 1] = u.team === ME.team ? 0 : 1; c[o + 2] = flash; c[o + 3] = 0 }
      if (vis) write(this.batch(false, name, this.models.level(name, d / detail)), own ? row + 1 : row)
      if (vis && !this.close && u.team === ME.team && !u.dead && d < GOLD_FAR) write(this.gold.get(name)!)
      if (sh) { write(this.batch(true, name, d < 45 && detail > 1 ? 2 : 3)); this.hasCasters = true }
      row += own && lion ? 2 : 1
    }
    if (row) this.tex.needsUpdate = true
    for (const b of this.view.values()) b.done()
    for (const b of this.cast.values()) b.done()
    for (const b of this.gold.values()) b.done()
    if (this.looks.size > 40) for (const [id, l] of this.looks) if (now - l.seen > 20) this.looks.delete(id)
  }
  private grow() {
    this.rows *= 2; const d = new Float32Array(W * this.rows * 4); d.set(this.data); this.data = d; this.tex.dispose(); this.tex = this.sheet()
    for (const m of this.mats.values()) for (const s of [m.main, m.depth]) s.uniforms.uPose.value = this.tex
    for (const g of this.gold.values()) (g.mesh.material as THREE.ShaderMaterial).uniforms.uPose.value = this.tex
  }
  /** a part's place, its turn, and its stretch along its own axes (left, up, ahead) */
  private put(l: Look, part: number, p: V, q: Q, sx = 1, sy = 1, sz = 1) {
    const o = (l.row * W + part * 3) * 4, d = this.data, { x, y, z, w } = q
    const xx = x * x, yy = y * y, zz = z * z, xy = x * y, xz = x * z, yz = y * z, wx = w * x, wy = w * y, wz = w * z
    d[o] = (1 - 2 * (yy + zz)) * sx; d[o + 1] = 2 * (xy - wz) * sy; d[o + 2] = 2 * (xz + wy) * sz; d[o + 3] = p.x / 100
    d[o + 4] = 2 * (xy + wz) * sx; d[o + 5] = (1 - 2 * (xx + zz)) * sy; d[o + 6] = 2 * (yz - wx) * sz; d[o + 7] = p.y / 100
    d[o + 8] = 2 * (xz - wy) * sx; d[o + 9] = 2 * (yz + wx) * sy; d[o + 10] = (1 - 2 * (xx + yy)) * sz; d[o + 11] = p.z / 100
  }
  private press(l: Look, dt: number) { for (let left = dt; left > 0; left -= 0.008) { const h = Math.min(left, 0.008); l.spring -= (310 * l.press + 21 * l.spring) * h; l.press += l.spring * h } }
  /** how hard it came down, in metres fallen */
  landed(id: number, drop: number) { const l = this.looks.get(id); if (l) l.spring = 145 + 660 * clamp(Math.sqrt((drop * 100) / 2400), 0, 1) }

  // ---------------------------------------------------------------- the lion
  private lion(u: Unit, l: Look, x: number, y: number, z: number, yaw: number, k: number, dt: number, age: number, world: World, fx: Fx | null) {
    const f = u.fly!, air = f.air && !u.dead, T = l.clock, tau = 2 * PI
    const vx = u.vx * 100, vy = u.vy * 100, vz = air ? f.vz * 100 : 0, pace = Math.hypot(vx, vy), fast = clamp(pace / 1450, 0, 1)
    const stroke = air && f.powered ? f.stroke - (1 - k) * 0.05 : 2
    l.pounce = u.swing >= 0 ? Math.max(0, u.swing - (1 - k) * 0.05) : Math.min(1, l.pounce + dt)
    const near = air && f.vz < 0 ? z - world.map.stand(x, y) : 9
    l.flare += ((air ? 1 - smooth(0.5, 2.2, near) : 0) - l.flare) * Math.min(1, dt * (air ? 16 : 5))
    this.press(l, dt)
    l.dip += ((air && (f.diving || f.pull > 0) ? smooth(200, 1500, -vz) * (1 - l.flare) : 0) - l.dip) * Math.min(1, dt * 9)
    const fall = u.dead ? smooth(0.02, 0.62, age) : 0, sink = u.dead ? smooth(5, 5.7, age) : 0
    const swipeTurn = smooth(0, 0.22, l.pounce) - smooth(0.43, 0.8, l.pounce)
    const topple = rot(-9 * fall, (-f.swipe / D) * swipeTurn, 79 * fall), pivot = at(0, 0, 108), fallen = at(0, 96 * fall, -50 * fall - 250 * sink)
    l.spread += ((air ? 1 : 0) - l.spread) * Math.min(1, dt * (air ? 10 : 5))
    l.run += ((air ? 0 : clamp(pace / 320, 0, 1)) - l.run) * Math.min(1, dt * 11)
    const spread = l.spread, run = l.run, gallop = smooth(440, 1080, pace), stride = mix(245, 460, Math.min(pace / 1100, 1))
    // (three puffs of dust at each footfall of its run)
    { const was = l.cycle; l.cycle = (l.cycle + (tau * dt * pace) / stride) % tau; if (fx && !air && pace > 420 && Math.floor(was / PI) !== Math.floor(l.cycle / PI)) fx.dust(x, z + 0.05, -y, 3, 0.3, [0.83, 0.65, 0.42], 0.3, 0.3) }
    const cy = l.cycle
    // the breeze, and the wind of its own way
    const gust = 1 + 0.35 * S(T * 1.73) + 0.17 * S(T * 3.41), wx = 110 * gust - vx, wy = 40 * gust - vy, c = C(yaw), s = S(yaw)
    const ahead = wx * c + wy * s, right = wx * s - wy * c, e7 = 1 - Math.exp(-7 * dt)
    l.air.x += (ahead - l.air.x) * e7; l.air.y += (right - l.air.y) * e7; l.air.z += (-vz - l.air.z) * e7
    let turned = l.yaw - yaw; if (turned > PI) turned -= tau; if (turned < -PI) turned += tau; l.yaw = yaw
    const slip = clamp(-right / 1550, -0.6, 0.6)
    l.turn = clamp(slip + (l.turn - slip) * Math.exp(-3.1 * dt) + turned / D / 62, -1, 1)
    l.bank += (l.turn * 20 * spread - l.bank) * Math.min(1, dt * 6)
    const headwind = clamp(-l.air.x / 1600, -0.65, 1), cross = clamp(l.air.y / 500, -1, 1), updraft = clamp(l.air.z / 750, -1, 1), breath = S(2.2 * T), dive = smooth(500, 1750, l.air.z) * (1 - l.flare)
    const load = S(cy * 2), flare = l.flare, turn = l.turn, bank = l.bank
    const heave = 3.5 * spread * S(T * 5) + 1.1 * breath + run * mix(3 * S(cy), 3 - 6 * load, gallop) - l.press
    const pitch = flare * 8 + spread * clamp(vz * 0.014, -8, 13) - 29 * dive * spread + run * mix(2 * C(cy), -6 * S(cy + 0.64), gallop)
    const ph = (a: number, b: number) => smooth(a, b, l.pounce)
    const gather = ph(0, 0.14) - ph(0.14, 0.27), lunge = ph(0.13, MOUNT.contact) - ph(0.39, 0.74), gape = ph(0.06, 0.23) - ph(0.245, MOUNT.contact), pull = ph(0.34, 0.46) - ph(0.46, 0.76)
    const bound = (ph(0.1, 0.255) - ph(0.255, 0.48)) * (1 - spread), plant = ph(0.385, 0.48) - ph(0.48, 0.7), swipe = ph(0.225, 0.425), extend = ph(0.1, 0.25) - ph(0.41, 0.62)
    const F: Frame = { q: rot(pitch + 8 * bound - 10 * lunge, 12 * extend * (1 - 2 * swipe), bank - 7 * extend), p: at(17 * lunge - 9 * gather, 0, 108 + heave - 14 * gather + 36 * bound - 10 * plant) }
    const still = !fall && !swipeTurn
    const place = (i: number, p: V, q: Q, sx = 1, sy = 1, sz = 1) => { if (still) this.put(l, i, p, q, sx, sy, sz); else this.put(l, i, raw(p.x, p.y, p.z).sub(pivot).applyQuaternion(topple).add(pivot).add(fallen), quat().copy(topple).multiply(q), sx, sy, sz) }
    place(BODY, F.p, F.q)
    const skull = join(at(78 + 21 * lunge - 5 * gather, 0, 53 - 10 * lunge + 6 * pull), rot(-pitch * 0.55 - breath + 12 * gape - 14 * lunge + 8 * pull, 1.8 * breath + 6 * gather - 7 * pull, -bank * 0.6 - 8 * pull), F)
    place(HEAD, skull.p, skull.q)
    const jaw = join(at(51, 0, -12), rot(-17 * gape, 0, 0), skull); place(JAW, jaw.p, jaw.q)
    { const a = join(at(-8, 0, 42), quat(), F); l.saddle.p.copy(a.p); l.saddle.q.copy(a.q) }
    // the tail: four links, each trailing the one before
    const root = at(-97, 0, 3)
    let wantX = 23 - 16 * run - 19 * spread - 20 * updraft * spread - 12 * dive + 6 * load * run, wantY = (1 - fall) * (13 * S(T * 2.3) - 31 * turn - 24 * cross + 4 * S(T * 5.3) * gust)
    for (let j = 0; j < 4; j++) {
      const e = dt > 0 ? 1 - Math.exp(-(17 - j * 2.5) * dt) : 1, b = l.tail
      b[j * 2] += (wantX - b[j * 2]) * e; b[j * 2 + 1] += (wantY - b[j * 2 + 1]) * e; wantX = b[j * 2]; wantY = b[j * 2 + 1]
      const q = rot(wantX - j * (6 + 3 * S(T * 2.2 - j * 0.45)) * (1 - 0.7 * spread), wantY * (0.65 + j * 0.24), 0), a = join(root, q, F)
      place(TAIL + j, a.p, a.q); root.add(at(-27, 0, 0).applyQuaternion(q))
    }
    // the paws sweep back at the ground's own speed while they stand
    for (let i = 0; i < 4; i++) {
      const side = i & 1 ? 1 : -1, front = i < 2, offset = (front ? 0 : 0.5) + (i & 1 ? mix(0.25, 0.085, gallop) : 0), phase = (cy / tau + 1 - offset) % 1, contact = mix(0.41, 0.165, gallop)
      const swing = clamp((phase - contact) / (1 - contact), 0, 1), lift = S(PI * swing) ** 2, sweep = stride * (0.5 * contact - phase + smooth(0, 1, swing)), limit = 0.5 * contact * stride, over = Math.max(0, Math.abs(sweep) - limit)
      const reach = sweep - (Math.sign(sweep) * over * over) / (over + 11), drive = run * gallop * S(tau * (0.25 - phase))
      const hip = vec(at((front ? 69 : -69) + drive * 8, 24 * side, -16), F), foot = at((front ? 76 : -78) + run * reach, side * 25, 11 + lift * (21 + gallop * 21) * run)
      foot.lerp(vec(at(front ? 77 : -119, side * 26, front ? -54 : -62), F), spread * (1 - flare))
      if (i === 1) foot.lerp(at(43 + 42 * S(PI * swipe), 49 - 79 * swipe, 22 - 80 * swipe).add(hip), extend); else foot.lerp(at(front ? 53 : -54, 0, -63).add(hip), bound)
      this.limb(place, i, hip, foot, 46, mix(front ? 0.26 : 0.56, 1, Math.max(run, spread, extend)), front ? -1 : 1, 1.18)
      place(PAW + i, foot, rot(-20 * spread - 12 * lift * run - (i === 1 ? 32 * extend * swipe : 0), i === 1 ? -23 * extend : 0, 0), 1.18, 1, 1.16)
      // the pounce: a pale ribbon off the striking paw's claws while it sweeps (VLLion.cpp PawMist: 0.11 to 0.49 s, on the ground)
      if (i === 1 && fx && !air && u.swing >= 0 && l.pounce >= 0.11 && l.pounce < 0.49) fx.trails.feed(u.id * 4 + 2, x + ((foot.z + 28) * c - foot.x * s) / 100, z + foot.y / 100, -(y + ((foot.z + 28) * s + foot.x * c) / 100), 0.24, 0.09, 0.9, 0.95, 1.05, 1.14)
      const down = !air && phase <= contact && spread < 0.2
      if (down && !l.planted[i] && pace > 460 && fx) fx.dust(x + (foot.z * c - foot.x * s) / 100, z + 0.06, -(y + (foot.z * s + foot.x * c) / 100), 1, 0.34, [0.62, 0.56, 0.42], 0.2, 0.15)
      if (down && !l.planted[i] && run > 0.25 && dt > 0) this.steps?.add(u, x, y, z, gallop, 0, false, true)
      l.planted[i] = down
    }
    // three spans a wing, each a little behind the last, so that a beat runs out to the feathers
    for (let i = 0; i < 2; i++) {
      const side = i ? 1 : -1, joint = at(43, side * 37, 23)
      for (let j = 0; j < 3; j++) {
        const t = stroke - 0.054 * j, power = smooth(0, 0.145, t) - smooth(0.145, 0.41, t), back = smooth(0.145, 0.41, t) - smooth(0.41, MOUNT.beat - 0.108, t)
        const open = 19 - j * 12 + power * (42 + 5 * j) - back * (40 + 3 * j) + (12 - fast * 5) * S(T * 5 - 0.53 * j)
        const span = j === 0 ? at(-0.56 * side, 0.7, side * (0.44 + 0.03 * breath)) : j === 1 ? at(-0.95 * side, 0.18, 0.29 * side) : at(-0.87 * side, 0.12, -0.47 * side)
        const fold = this.lay(span, j === 0 ? at(1, 0, 0.25) : at(0, 0, 1))
        const wide = rot(flare * 12, side * (2 + 11 * j + dive * (12 + j * 7)), -side * (open + 21 * flare))
        const reach = 0.28 + 0.36 * j, buffet = (S(T * 6.1 - j * 0.83 + side * 0.64) + 0.38 * S(T * 11.3 - j * 1.2 + side)) * (0.9 + fast * 2.6 + 1)
        const bend = 8 * headwind + 12 * updraft - side * (9 * turn + 7 * cross) + buffet, sweep = 18 * headwind + side * (12 * turn - 8 * cross), twist = 11 * updraft - 5 * headwind + side * 7 * turn + buffet
        const to = [mix(3 * fast + buffet, twist, spread), mix(-side * (7 * fast + buffet) - 5 * cross - 7 * turn, side * sweep, spread), mix(-side * (2 * fast + buffet) - 4 * cross, -side * bend, spread)], r = l.flex[i][j], e = 1 - Math.exp(-dt * (16 - j * 5))
        for (let a = 0; a < 3; a++) r[a] += (to[a] * reach * (1 - fall) - r[a]) * e
        const q = rot(r[0], r[1], r[2]).multiply(fold.slerp(wide, spread)), len = mix(0.69, 1, spread), a = join(joint, q, F)
        place(WING + 2 * j + i, a.p, a.q, len, 1, 1)
        joint.add(at(0, side * len * (j === 0 ? 91 : 94), 0).applyQuaternion(q))
      }
    }
    // fast through the air on still wings: a thread of mist off each tip
    // whenever it flies: a pale ribbon off each tip, from 2.4 m/s, whole at 14.5, longer and brighter in a dive
    if (fx && air && pace > 240) for (let i = 0; i < 2; i++) {
      const o = (l.row * W + (WING + 4 + i) * 3) * 4, d = this.data, px = i ? -1.95 : 1.95, lx = d[o] * px + d[o + 3], ly = d[o + 4] * px + d[o + 7], lz = d[o + 8] * px + d[o + 11], g = clamp((pace - 240) / 1210, 0, 1)
      fx.trails.feed(u.id * 4 + i, x + lz * c - lx * s, z + ly, -(y + lz * s + lx * c), 0.55 + 0.63 * dive, 0.06, (0.019 + 0.039 * dive) * 8 * g, 0.95, 1.05, 1.14)
    }
    if (fx && air && f.powered && spread > 0.72 && pace > 900 && stroke >= MOUNT.beat && (f.diving || f.boost > 0.05) && Math.random() < dt * 60) for (let i = 0; i < 2; i++) {
      const o = (l.row * W + (WING + 4 + i) * 3) * 4, d = this.data, px = i ? -1.95 : 1.95, lx = d[o] * px + d[o + 3], ly = d[o + 4] * px + d[o + 7], lz = d[o + 8] * px + d[o + 11]
      fx.wisp(x + lz * c - lx * s, z + ly, -(y + lz * s + lx * c))
    }
  }
  /** the turn that lays the wing's own span along one way and its leading edge near another */
  private lay(span: V, edge: V): Q {
    const Y = span.normalize(), Z = raw(0, 0, 0).crossVectors(Y, edge).normalize(), X = raw(0, 0, 0).crossVectors(Z, Y).normalize()
    // (left = -Y; up = Z of the original's own frame; ahead = X)
    return quat().setFromRotationMatrix(basis.makeBasis(raw(-Y.x, -Y.y, -Y.z), Z, X))
  }
  private limb(place: (i: number, p: V, q: Q, sx?: number, sy?: number, sz?: number) => void, i: number, hip: V, foot: V, len: number, fold: number, way: number, thick: number) {
    const sx = foot.x - hip.x, sy = foot.y - hip.y, sz = foot.z - hip.z, n = Math.hypot(sy, sz) || 1, b = (way * fold * Math.sqrt(Math.max(0, len * len - (sx * sx + sy * sy + sz * sz) * 0.25))) / n
    const knee = raw((hip.x + foot.x) / 2, (hip.y + foot.y) / 2 + sz * b, (hip.z + foot.z) / 2 - sy * b)
    const bone = (part: number, a: V, c: V) => { const d = raw(c.x - a.x, c.y - a.y, c.z - a.z), h = d.length(); place(part, a, quat().setFromUnitVectors(DOWN, d.divideScalar(h || 1)), thick, h / len, thick) }
    bone(THIGH + i, hip, knee); bone(CALF + i, knee, foot)
  }

  // ---------------------------------------------------------------- the horse
  private horse(u: Unit, l: Look, x: number, y: number, z: number, dt: number, age: number, fx: Fx | null) {
    const pace = Math.hypot(u.vx, u.vy) * 100, T = l.clock, tau = 2 * PI, air = u.jump > 0.02
    l.run += (clamp(pace / 380, 0, 1) - l.run) * Math.min(1, dt * 12)
    if (l.wasAir && !air) l.spring = 145 + 660 * clamp(Math.sqrt((l.peak * 100) / 2400), 0, 1)
    l.peak = air ? Math.max(l.peak, u.jump) : 0; l.wasAir = air
    this.press(l, dt)
    const gallop = smooth(470, 910, pace), stride = mix(270, 495, gallop)
    l.cycle = (l.cycle + (dt * pace * tau) / stride) % tau
    l.spread += ((air ? 1 : 0) - l.spread) * Math.min(1, dt * 10)
    const cy = l.cycle, spread = l.spread, go = l.run * (1 - spread), breath = S(T * 1.9)
    const bounce = go * mix(-2.5 * S(cy * 2), 5 * S(cy), gallop), pitch = go * gallop * 4 * C(cy) + spread * clamp(u.vz * 2.2, -11, 12), fall = u.dead ? smooth(0.03, 0.65, age) : 0, sink = u.dead ? smooth(5, 5.7, age) * 120 : 0
    const F: Frame = { q: rot(pitch, 0, 85 * fall), p: at(0, 0, 120 + breath * 0.75 + bounce - l.press - 83 * fall - sink) }
    const place = (i: number, p: V, q: Q, sx = 1, sy = 1, sz = 1) => this.put(l, i, p, q, sx, sy, sz)
    place(BODY, F.p, F.q)
    { const a = join(at(-5, 0, 47), quat(), F); l.saddle.p.copy(a.p); l.saddle.q.copy(a.q) }
    // the neck dips into each forefoot at a walk and reaches once a stride at the canter; the poll steadies the gaze
    const neck = 0.85 * breath - go * mix(5 * C(2 * cy - 2.5), 4 + 8 * C(cy - 1.4), gallop) - spread * 5 - l.press * 0.45, side = go * (1 - gallop) * 2.2 * S(cy)
    const withers = join(at(50, 0, 29), rot(neck, side, 0), F); place(JAW, withers.p, withers.q)
    const nod = mix(S(2 * cy - 2.5), S(cy - 1.4), gallop), skull = join(at(39, 0, 57), rot(breath - 0.55 * neck - go * 3 * nod - 0.45 * pitch, breath - 0.5 * side, 0), withers)
    place(HEAD, skull.p, skull.q)
    // the reins run from the pommel to the bit
    for (let i = 0; i < 2; i++) {
      const Y = i ? 22 : -22, a = vec(at(24, Y, 65), F), b = vec(at(28, Y, -34), skull).sub(a), n = b.length()
      place(WING + i, a, quat().setFromUnitVectors(AZ, b.divideScalar(n)), 1, 1, n / Math.sqrt(93 * 93 + 13 * 13))
    }
    const root = at(-81, 0, 22)
    for (let j = 0; j < 4; j++) { const q = rot(-42 + j * 13 - l.run * 35 + 5 * S(T * 3 - j * 0.7), 0, 9 * S(T * 2 - j * 0.55)), a = join(root, q, F); place(TAIL + j, a.p, a.q); root.add(at(0, 0, -25).applyQuaternion(q)) }
    for (let i = 0; i < 4; i++) {
      const front = i < 2, sd = i % 2 ? 1 : -1, offset = mix(i === 1 || i === 2 ? 0.5 : 0, [0, 0.16, 0.51, 0.66][i], gallop), phase = (cy / tau + offset) % 1, contact = mix(0.39, 0.235, gallop)
      const rec = clamp((phase - contact) / (1 - contact), 0, 1), reach = phase < contact ? 0.5 - phase / contact : smooth(0, 1, rec) - 0.5, lift = S(PI * rec) ** 2
      const hip = vec(at(front ? 61 : -62, sd * 22, -3), F), foot = at((front ? 64 : -71) + stride * contact * go * reach + sd * 4 - spread * 28, sd * 22, 15.5 + go * lift * 35 + spread * (front ? 47 : 26))
      if (fall) foot.lerp(vec(at(front ? 65 : -74, sd * 22, -85), F), fall)
      this.limb(place, i, hip, foot, 52, front ? 0.25 + 0.75 * Math.max(lift * go, spread) : 1, front ? 1 : -1, 1)
      place(PAW + i, foot, rot(-lift * go * 28 - spread * 42, 0, 85 * fall))
      const down = phase < contact && go > 0.25 && !air
      if (down && !l.planted[i] && fx && gallop > 0.3) fx.dust(x, z + 0.05, -y, 1, 0.3, [0.62, 0.56, 0.42], 0.18, 0.5)
      if (down && !l.planted[i] && dt > 0) this.steps?.add(u, x, y, z, gallop, 0, false, true)
      l.planted[i] = down
    }
  }
}
