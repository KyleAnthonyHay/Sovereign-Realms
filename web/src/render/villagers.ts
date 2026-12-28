// The townsfolk about each castle: they go out to bushes and trees, look about, and run for the door when war comes near.
// Only for the eye (each player's machine has its own): nothing here touches the battle. What they do is the original's (VLVillagers.cpp, VLVillagerArt.cpp).
import { ME } from '../core/me.ts'
import * as THREE from 'three'
import { DX, DY, Dial } from '../core/nav.ts'
import { BUILDINGS } from '../core/rules.ts'
import type { Building, World } from '../sim/world.ts'
import type { Scenery } from './scenery.ts'
import { material } from './shade.ts'
import { BLOCKS, OFFSETS } from './villagers.data.ts'

const PARTS = 7, MAX = 16, D = Math.PI / 180
// ---- the original's turns: x ahead, y right, z up; rows are where x, y and z go, then the place
type M = number[]
const turn = (pitch: number, yaw: number, roll: number, x = 0, y = 0, z = 0): M => {
  const cp = Math.cos(pitch * D), sp = Math.sin(pitch * D), cy = Math.cos(yaw * D), sy = Math.sin(yaw * D), cr = Math.cos(roll * D), sr = Math.sin(roll * D)
  return [cp * cy, cp * sy, sp, sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, -sr * cp, -(cr * sp * cy + sr * sy), cy * sr - cr * sp * sy, cr * cp, x, y, z]
}
const dir = (m: M, x: number, y: number, z: number) => [x * m[0] + y * m[3] + z * m[6], x * m[1] + y * m[4] + z * m[7], x * m[2] + y * m[5] + z * m[8]]
const point = (m: M, x: number, y: number, z: number) => { const p = dir(m, x, y, z); return [p[0] + m[9], p[1] + m[10], p[2] + m[11]] }
/** first a, then b */
const then = (a: M, b: M): M => [...dir(b, a[0], a[1], a[2]), ...dir(b, a[3], a[4], a[5]), ...dir(b, a[6], a[7], a[8]), ...point(b, a[9], a[10], a[11])]

const VS = /* glsl */ `
attribute vec4 iA; attribute vec4 iB; attribute vec4 aC; uniform highp sampler2D uPose; varying vec3 wP, wN, vC; varying float vH;
void main(){
  int b = int(aC.w) * 3, r = int(iB.x); vec4 x = texelFetch(uPose, ivec2(b, r), 0), y = texelFetch(uPose, ivec2(b + 1, r), 0), z = texelFetch(uPose, ivec2(b + 2, r), 0), p1 = vec4(position, 1.);
  vec3 p = vec3(dot(x, p1), dot(y, p1), dot(z, p1)), n = vec3(dot(x.xyz, normal), dot(y.xyz, normal), dot(z.xyz, normal));
  float c = cos(iA.w), s = sin(iA.w); wP = vec3(p.x * c + p.z * s, p.y, -p.x * s + p.z * c) + iA.xyz; wN = vec3(n.x * c + n.z * s, n.y, -n.x * s + n.z * c); vC = aC.rgb; vH = p.y;
  gl_Position = projectionMatrix * viewMatrix * vec4(wP, 1.);
}`
const FS = /* glsl */ `varying vec3 wP, wN, vC; varying float vH;
void main(){
  vec3 n = normalize(wN), v = normalize(cameraPosition - wP), c = vC * 1.12;
  float rim = pow(1. - max(dot(n, v), 0.), 2.6), side = dot(n, normalize(vec3(uSun.x, .25, uSun.z)));
  c = c * lightOn(n, wP, .66 + .34 * smoothstep(0., 1.1, vH)) + rim * (.05 + c) * mix(uRimB, uRimA, smoothstep(-.4, .5, side)) * .6;
  gl_FragColor = finish(c, wP);
}`

/** one kind's blocks; `fine`: with the original's worn edges */
function shape(kind: number, fine: boolean) {
  const pos: number[] = [], nor: number[] = [], col: number[] = [], idx: number[] = [], ink = new THREE.Color()
  const face = (q: number[][], n: number[], part: number) => {
    const o = pos.length / 3
    // (x ahead, y right, z up in centimetres -> x left, y up, z ahead in metres)
    for (const p of q) { pos.push(-p[1] / 100, p[2] / 100, p[0] / 100); nor.push(-n[1], n[2], n[0]); col.push(ink.r, ink.g, ink.b, part) }
    idx.push(o, o + 1, o + 2, o, o + 2, o + 3)
  }
  for (let part = 0; part < PARTS; part++) for (let j = OFFSETS[kind * PARTS + part]; j < OFFSETS[kind * PARTS + part + 1]; j++) {
    const [rgb, x, y, z, dx, dy, dz, pitch, yaw, roll] = BLOCKS.slice(j * 10, j * 10 + 10), m = turn(pitch, yaw, roll, x, y, z), e = [dx / 2, dy / 2, dz / 2], worn = Math.min(0.75, Math.min(...e) * 0.21)
    ink.set(rgb)
    for (let ax = 0; ax < 3; ax++) for (const sg of [-1, 1]) {
      const u = (ax + 1) % 3, v = (ax + 2) % 3
      const at = (su: number, sv: number, cut: number) => { const p = [0, 0, 0]; p[ax] = sg * (e[ax] + (cut ? cut * 0.55 : 0)); p[u] = su * (e[u] - cut); p[v] = sv * (e[v] - cut); return point(m, p[0], p[1], p[2]) }
      const S = [[-1, -1], [1, -1], [1, 1], [-1, 1]], way = (a: number, b: number) => { const n = [0, 0, 0], l = Math.hypot(1, a, b); n[ax] = sg / l; n[u] = a / l; n[v] = b / l; return dir(m, n[0], n[1], n[2]) }
      const rim = S.map(([a, b]) => at(a, b, fine ? worn : 0)); face(rim, way(0, 0), part)
      if (fine) { const out = S.map(([a, b]) => at(a, b, 0)), t = [[0, -0.55], [0.55, 0], [0, 0.55], [-0.55, 0]]; for (let i = 0; i < 4; i++) { const k = (i + 1) % 4; face([rim[i], rim[k], out[k], out[i]], way(t[i][0], t[i][1]), part) } }
    }
  }
  const g = new THREE.InstancedBufferGeometry(); g.setIndex(idx)
  g.setAttribute('position', new THREE.Float32BufferAttribute(pos, 3)); g.setAttribute('normal', new THREE.Float32BufferAttribute(nor, 3)); g.setAttribute('aC', new THREE.Float32BufferAttribute(col, 4))
  return g
}

const Do = { Idle: 0, Visit: 1, Work: 2, Return: 3, Flee: 4, Shelter: 5 } as const
type Do = (typeof Do)[keyof typeof Do]
interface One { x: number; y: number; z: number; yaw: number; hx: number; hy: number; fx: number; fy: number; path: number[]; next: number; style: number; action: number; task: Do; clock: number; stride: number; gait: number; wait: number; whole: number; row: number }
interface Town { hall: number; dx: number; dy: number; nx: number; ny: number; calm: number; alarm: boolean; people: One[] }
const smooth = (a: number, b: number, x: number) => { const t = Math.min(1, Math.max(0, (x - a) / (b - a))); return t * t * (3 - 2 * t) }
const rnd = (a: number, b: number) => a + Math.random() * (b - a)

export class Villagers {
  private towns: Town[] = [0, 1].map(() => ({ hall: 0, dx: 0, dy: 0, nx: 0, ny: 0, calm: 0, alarm: false, people: [] }))
  private pose = new Float32Array(PARTS * 3 * 4 * MAX * 2)
  private tex = new THREE.DataTexture(this.pose, PARTS * 3, MAX * 2, THREE.RGBAFormat, THREE.FloatType)
  private sets: { view: THREE.Mesh; geo: THREE.InstancedBufferGeometry; a: THREE.InstancedBufferAttribute; b: THREE.InstancedBufferAttribute; n: number }[] = []
  private scenery: Scenery
  private check = 0
  private was = -1
  private readonly dial = new Dial()
  private sp = new THREE.Sphere(new THREE.Vector3(), 1.3)
  hasCasters = false
  constructor(scenery: Scenery, scene: THREE.Scene, shadow: THREE.Scene) {
    this.scenery = scenery; this.tex.magFilter = this.tex.minFilter = THREE.NearestFilter
    const m = material(VS, FS, { uniforms: { uPose: { value: this.tex } }, side: THREE.DoubleSide })
    // (near and far for the eye, then the far one again for the shadows)
    for (const [fine, deep] of [[true, false], [false, false], [false, true]] as const) for (let k = 0; k < 3; k++) {
      const geo = shape(k, fine), a = new THREE.InstancedBufferAttribute(new Float32Array(MAX * 8), 4).setUsage(THREE.DynamicDrawUsage), b = new THREE.InstancedBufferAttribute(new Float32Array(MAX * 8), 4).setUsage(THREE.DynamicDrawUsage)
      geo.setAttribute('iA', a); geo.setAttribute('iB', b); geo.instanceCount = 0
      const view = new THREE.Mesh(geo, deep ? m.depth : m.main); view.frustumCulled = false; view.visible = false; (deep ? shadow : scene).add(view)
      this.sets.push({ view, geo, a, b, n: 0 })
    }
  }
  fresh() { for (const t of this.towns) { t.hall = 0; t.people.length = 0; t.alarm = false; t.calm = 0 } this.was = -1 }

  private route(w: World, p: One, x: number, y: number, task: Do) {
    const n = w.nav, a = n.near(p.x, p.y, w.region, 6), b = n.near(x, y, w.region, 6)
    if (a < 0 || b < 0 || Math.hypot(n.cx(b) - x, n.cy(b) - y) > 2.2) return false
    const D = this.dial; D.begin(n, [b], false, 1320, D.dist)
    while (D.D <= D.dist[a] && !D.run(n, 4000)) { /* only as far as he stands */ }
    const f = D.dist; if (f[a] > 1300) return false
    const way: number[] = []; let k = a
    for (let i = 0; i < 400 && k !== b; i++) {
      let best = -1, bd = f[k]
      for (let d = 0; d < 8; d++) if (n.conn[k] & (1 << d)) { const q = k + DX[d] + DY[d] * n.n; if (f[q] < bd && n.steps(k, q)) { bd = f[q]; best = q } }
      if (best < 0) return false
      k = best; way.push(k)
    }
    // (straight where the ground lets them go straight)
    p.path = []; let x0 = p.x, y0 = p.y
    for (let i = 0; i < way.length;) { let j = Math.min(way.length - 1, i + 14); while (j > i && !n.clear(x0, y0, n.cx(way[j]), n.cy(way[j]))) j--; x0 = n.cx(way[j]); y0 = n.cy(way[j]); p.path.push(x0, y0); i = j + 1 }
    p.next = 0; p.task = task; p.wait = 0
    return true
  }

  private refresh(w: World, t: Town, team: number, now: number) {
    const hall = w.buildings.find((b) => b.kind === 'castle' && b.team === team && !b.dead)
    if (!hall) { t.people.length = 0; t.hall = 0; return }
    if (hall.id !== t.hall) {
      t.people.length = 0; t.hall = hall.id; t.nx = Math.sin(hall.yaw); t.ny = -Math.cos(hall.yaw)
      const d = -BUILDINGS.castle.d[0] + 0.45, k = w.nav.near(hall.x + t.nx * d, hall.y + t.ny * d, w.region, 20); if (k < 0) { t.hall = 0; return }
      t.dx = w.nav.cx(k); t.dy = w.nav.cy(k)
    }
    let danger = w.buildings.some((b: Building) => b.team === team && w.time - b.hurtAt < 2 && (b === hall || Math.hypot(b.x - hall.x, b.y - hall.y) < 60))
    if (!danger) danger = w.units.some((u) => !u.dead && !u.rider && (u.team === team ? w.time - u.hurtAt < 2 && Math.hypot(u.x - hall.x, u.y - hall.y) < 32 : Math.hypot(u.x - hall.x, u.y - hall.y) < 21))
    if (danger) t.calm = now + 8
    t.alarm = now < t.calm
    const count = Math.min(MAX, 3 + Math.floor(((Math.max(1, hall.level) - 1) * 3) / 2))
    if (t.people.length > count) t.people.length = count
    if (t.people.length === count) return
    // one at a time, each with a resting place of his own
    const i = t.people.length, ahead = rnd(4.5, 14), aside = ((i % 3) - 1) * 5.3 + rnd(-1.6, 1.6), k = w.nav.near(t.dx + t.nx * ahead - t.ny * aside, t.dy + t.ny * ahead + t.nx * aside, w.region, 9)
    if (k < 0) return
    const hx = w.nav.cx(k), hy = w.nav.cy(k), x = t.alarm ? t.dx : hx, y = t.alarm ? t.dy : hy
    t.people.push({ x, y, z: w.map.stand(x, y), yaw: Math.atan2(t.ny, t.nx), hx, hy, fx: x, fy: y, path: [], next: 0, style: i % 3, action: 0, task: t.alarm ? Do.Shelter : Do.Idle, clock: rnd(0, 6), stride: 0, gait: 0, wait: rnd(0.6, 2.2), whole: 1, row: team * MAX + i })
  }

  private visit(w: World, p: One) {
    const tree = p.style === 2, S = this.scenery, spots = S.plants(p.hx, p.hy, tree ? 82 : 25, tree)
    if (tree) spots.sort((a, b) => Math.hypot(a[0] - p.hx, a[1] - p.hy) - Math.hypot(b[0] - p.hx, b[1] - p.hy))
    const tries = Math.min(spots.length, tree ? 6 : 3)
    for (let j = 0; j < tries + 2; j++) {
      const plant = j < tries, a = rnd(0, 6.283), r = rnd(5.2, 17.5), s = plant ? spots[tree ? j : Math.floor(rnd(0, spots.length))] : [p.hx + Math.cos(a) * r, p.hy + Math.sin(a) * r], L = Math.hypot(p.hx - s[0], p.hy - s[1]) || 1, off = plant ? (tree ? 0.98 : 0.74) + (s[2] ?? 0) * 0.4 : 0
      const k = w.nav.near(s[0] + ((p.hx - s[0]) / L) * off, s[1] + ((p.hy - s[1]) / L) * off, w.region, plant ? 2 : 6); if (k < 0) continue
      const x = w.nav.cx(k), y = w.nav.cy(k)
      if (plant && Math.hypot(x - s[0], y - s[1]) > 2 + (s[2] ?? 0) * 0.4) continue
      if (!this.route(w, p, x, y, Do.Visit)) continue
      p.fx = s[0]; p.fy = s[1]; p.action = plant ? (tree ? 2 : 1) : 3
      return
    }
    p.wait = 2
  }

  private step(w: World, t: Town, p: One, dt: number) {
    p.clock += dt; p.wait -= dt
    if (t.alarm && p.task !== Do.Shelter && p.task !== Do.Flee) { p.path = []; p.next = 0; p.task = Do.Flee; p.wait = 0 }
    if (p.task === Do.Shelter && !t.alarm) { p.task = Do.Return; p.wait = rnd(0.1, 2.3) }
    if (p.task === Do.Work && p.wait <= 0) p.task = Do.Return
    if (!p.path.length && p.wait <= 0) {
      if (p.task === Do.Idle) this.visit(w, p)
      else if (p.task === Do.Flee || p.task === Do.Return) {
        const flee = p.task === Do.Flee
        if (!this.route(w, p, flee ? t.dx : p.hx, flee ? t.dy : p.hy, p.task)) { p.wait = rnd(0.6, 1.3); if (!flee) { p.hx = p.x; p.hy = p.y; p.task = Do.Idle } }
      }
    }
    const run = p.task === Do.Flee, x0 = p.x, y0 = p.y
    let go = dt * (run ? 5.35 : 1.47 + p.style * 0.09)
    while (p.next < p.path.length && go > 0) {
      const ax = p.path[p.next] - p.x, ay = p.path[p.next + 1] - p.y, L = Math.hypot(ax, ay)
      if (L > go) { p.x += (ax * go) / L; p.y += (ay * go) / L; go = 0 } else { p.x += ax; p.y += ay; p.next += 2; go -= L }
    }
    const mx = p.x - x0, my = p.y - y0, far = Math.hypot(mx, my), walking = far > 1e-4
    if (walking) { p.z = w.map.stand(p.x, p.y); p.stride = (p.stride + far * (run ? 2.5 : 4.1)) % (2 * Math.PI) }
    if (p.path.length && p.next >= p.path.length) {
      p.path = []
      if (run) p.task = Do.Shelter
      else if (p.task === Do.Visit) { p.task = Do.Work; p.whole = p.wait = p.action === 2 ? 4.6 : rnd(2.5, 4.3) }
      else { p.task = Do.Idle; p.wait = rnd(1.4, 4.6) }
    }
    const work = p.task === Do.Work, vx = work ? p.fx - p.x : mx, vy = work ? p.fy - p.y : my
    if (work || walking) { let d = Math.atan2(vy, vx) - p.yaw; d -= Math.round(d / (2 * Math.PI)) * 2 * Math.PI; p.yaw += d * Math.min(1, dt * 9) }
    p.gait += ((walking ? (run ? 2 : 1) : 0) - p.gait) * Math.min(1, dt * 12)
  }

  /** the original's movements, part by part */
  private stand(p: One) {
    const act = p.task === Do.Flee ? 4 : p.task === Do.Work ? p.action : 0, T = p.task === Do.Work ? Math.min(1, Math.max(0, 1 - p.wait / p.whole)) : 0
    const walk = Math.min(1, p.gait), run = Math.max(0, p.gait - 1), wave = Math.sin(p.stride), breath = Math.sin(p.clock * 1.95), ease = smooth(0, 0.19, T) * (1 - smooth(0.8, 1, T))
    const look = act === 1 ? ease : 0, glance = act === 3 ? ease * Math.sin(2 * Math.PI * T) : 0, work = act === 2 && p.style === 2 ? ease : 0, beat = (T * 3) % 1
    const up = work * (smooth(0.02, 0.49, beat) - smooth(0.49, 0.66, beat)), hit = work * (smooth(0.51, 0.67, beat) - smooth(0.68, 1, beat)), swing = wave * (walk * 17 + run * 13)
    const twist = 4 * wave * walk + 12 * glance - 17 * work + 8 * up - 11 * hit, pitch = 0.7 * breath - 7 * run - 25 * look - 5 * work + 7 * up - 13 * hit
    const bob = 0.53 * breath - walk * wave * wave * 2.2 + run * Math.sin(2 * p.stride) * 1.6 - hit * 2, trunk = turn(pitch, twist, 2 * walk * wave, 0, 0, 79 + bob)
    const put = (i: number, m: M) => {
      // (rows for x left, y up, z ahead, metres)
      const o = (p.row * PARTS + i) * 12, d = this.pose
      d[o] = m[4]; d[o + 1] = -m[7]; d[o + 2] = -m[1]; d[o + 3] = -m[10] / 100
      d[o + 4] = -m[5]; d[o + 5] = m[8]; d[o + 6] = m[2]; d[o + 7] = m[11] / 100
      d[o + 8] = -m[3]; d[o + 9] = m[6]; d[o + 10] = m[0]; d[o + 11] = m[9] / 100
    }
    put(0, trunk)
    const back = act === 4 ? -run * 28 * Math.max(0, Math.sin(p.clock * 2.6)) ** 4 : 0
    put(1, then(turn(-pitch * 0.4 - 18 * look - 11 * work + breath, 26 * glance + back + 5 * Math.sin(p.clock * 0.9), 5 * look, 0, 0, 46), trunk))
    for (const side of [-1, 1]) {
      const right = side > 0, st = side * swing, lift = Math.max(0, side * Math.cos(p.stride)) * (4 * walk + 8 * run), r = st * D
      put(right ? 5 : 4, turn(st, 0, 0, 0, side * 10, 69 * Math.cos(r) - 3 * Math.sin(r) + 11.5 * Math.abs(Math.sin(r)) + lift))
      const carry = p.style === 1 || right, ap = (carry ? -pitch * 0.58 - st * 0.19 : -st * 0.98 + 10 * look) + (right ? 63 * up - 30 * hit : 26 * hit - 12 * up)
      const arm = then(turn(ap, 0, side * (carry ? 0 : -5 * run), 0, 21 * side, 29), trunk); put(right ? 3 : 2, arm)
      if (right) { const g = point(arm, 27, 3, -23), q = p.style === 0 ? turn(0.22 * swing, twist, 2 * breath) : arm.slice(), o = dir(q, -3, 24, 1); q[9] = g[0] - o[0]; q[10] = g[1] - o[1]; q[11] = g[2] - o[2]; put(6, q) }
    }
  }

  update(world: World, k: number, dt: number, cam: THREE.PerspectiveCamera, fr: THREE.Frustum, shadowFr: THREE.Frustum) {
    const now = world.time - (1 - k) * 0.05, go = this.was < 0 ? 0 : Math.min(0.1, Math.max(0, now - this.was)); this.was = now
    this.check -= dt; const look = this.check <= 0; if (look) this.check = 0.32
    for (const s of this.sets) s.n = 0
    this.hasCasters = false
    let any = false
    this.towns.forEach((t, team) => {
      if (look && world.over < 0) this.refresh(world, t, team, now)
      for (const p of t.people) {
        if (go) this.step(world, t, p, go)
        if (p.task === Do.Shelter || (p.task === Do.Return && p.wait > 0) || (team !== ME.team && !world.spots1(ME.team, p.x, p.y))) continue
        const sp = this.sp; sp.center.set(p.x, p.z + 0.9, -p.y)
        const vis = fr.intersectsSphere(sp), dark = shadowFr.intersectsSphere(sp), d = cam.position.distanceTo(sp.center)
        if (!vis && !dark) continue
        this.stand(p); any = true
        const put = (s: (typeof this.sets)[0]) => { s.a.setXYZW(s.n, p.x, p.z, -p.y, p.yaw + Math.PI / 2); s.b.setXYZW(s.n++, p.row, 0, 0, 0) }
        if (vis && d < 260) put(this.sets[(d < 34 ? 0 : 3) + p.style])
        if (dark && d < 150) { put(this.sets[6 + p.style]); this.hasCasters = true }
      }
    })
    if (any) this.tex.needsUpdate = true
    for (const s of this.sets) { s.geo.instanceCount = s.n; s.view.visible = s.n > 0; if (s.n) s.a.needsUpdate = s.b.needsUpdate = true }
  }
}
