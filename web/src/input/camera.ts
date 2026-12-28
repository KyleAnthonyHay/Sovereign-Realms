// The ways of looking: the overview from above, over the hero's shoulder, and through his eyes.
import * as THREE from 'three'
import type { GameMap } from '../core/map.ts'

/** metres from his feet to his eyes */
const EYES = 1.67
/** who the view belongs to: `up` how high a saddle lifts him over the mount's feet; `arm` how far back the camera hangs; `free`: in the air, or on a mount;
 *  `eyes`, `ahead`: a beast's own; `nod`: how a hard landing presses the view down (radians) */
export interface Who { x: number; y: number; z: number; jump?: number; up?: number; arm?: number; free?: boolean; eyes?: number; ahead?: number; nod?: number }

export class Eye {
  readonly cam = new THREE.PerspectiveCamera(42, 1, 0.3, 2400)
  readonly focus = new THREE.Vector3()        // on the ground, three's axes
  private map: GameMap
  x = 0; y = 0; dist = 62; yaw = 0; pitch = 0.94
  private tx = 0; private ty = 0; private td = 62; private tyaw = 0
  private gz = 0
  private clearance = 0
  /** over the shoulder: where he looks */
  hero = false; hyaw = 0; hpitch = 0.16; private hd = 4.6; private blend = 0; shake = 0
  /** through his eyes; `lens`: how wide they see (degrees, up and down), `running`: a little wider still */
  /** the spyglass at his eye, 0..1: eight times nearer */
  glass = 0
  first = false; lens = 70; running = false; private span01 = 0.55; private stepZ = 0; private lastZ = 0; private eyes = new THREE.Vector3()
  private was = new THREE.Vector3(); private wasQ = new THREE.Quaternion()
  private _p = new THREE.Vector3(); private _q = new THREE.Quaternion(); private _m = new THREE.Matrix4()
  private _aim = new THREE.Vector3(); private _up = new THREE.Vector3(0, 1, 0); private _ndc = new THREE.Vector2()
  static MIN = 16; static MAX = 330
  constructor(map: GameMap) { this.map = map }

  go(x: number, y: number, now = false, dist?: number) { this.tx = x; this.ty = y; if (dist) this.td = dist; if (now) { this.x = x; this.y = y; this.dist = this.td; this.gz = this.map.stand(x, y); this.clearance = 0 } this.clampT() }
  pan(dx: number, dy: number) { const c = Math.cos(this.yaw), s = Math.sin(this.yaw); this.tx += dx * c - dy * s; this.ty += dx * s + dy * c; this.clampT() }
  zoom(f: number) { this.td = Math.min(Eye.MAX, Math.max(Eye.MIN, this.td * f)) }
  turn(a: number) { this.tyaw += a }
  face(a: number) { this.yaw = this.tyaw = a }
  north() { this.tyaw = Math.round(this.tyaw / (Math.PI * 2)) * Math.PI * 2 }
  private clampT() { const H = this.map.half - 40; this.tx = Math.min(H, Math.max(-H, this.tx)); this.ty = Math.min(H, Math.max(-H, this.ty)) }
  get target() { return { x: this.tx, y: this.ty } }
  /** metres of ground the view takes in, about */
  get span() { return this.hero ? 70 : this.dist * 1.12 }

  blocked?: (x: number, y: number, z: number, tight?: boolean) => boolean
  /** what turns or shortens the arm behind him for a ship's masts and castles (src/input/deckcam.ts) */
  bend?: { keep(px: number, py: number, pz: number, eye: THREE.Vector3, dt: number): boolean; way: { x: number; y: number; z: number } }
  /** so near his head that he must not be drawn */
  get close() { return this.hero && (this.first || this.blend < 1 ? this.cam.position.distanceTo(this.eyes) < 1.15 : this.hd < 1.15) }
  /** the view is his own: what he holds is shown */
  get seeing() { return this.hero && this.first && this.blend > 0.7 }

  private glide(s: number) { this.blend = 0; this.span01 = s; this.was.copy(this.cam.position); this.wasQ.copy(this.cam.quaternion) }
  enter(on: boolean, yaw = 0) { if (this.hero === on) return; this.hero = on; this.glide(0.55); if (on) { this.hyaw = yaw; this.hpitch = 0.24 } else this.first = false; this.near() }
  /** into his eyes, or back behind his shoulder */
  through(on: boolean) { if (this.first === on) return; this.first = on; this.glide(0.25); this.hpitch = on ? 0.07 : 0.24; this.stepZ = 0; this.lastZ = NaN; this.near() }
  look(dx: number, dy: number) { const [a, b] = this.first ? [-1.4, 1.4] : [-0.55, 1.1]; const f = 1 - 0.86 * this.glass; this.hyaw -= dx * 0.0024 * f; this.hpitch = Math.max(a, Math.min(b, this.hpitch + dy * 0.002 * f)) }
  // (walls stand nearer to the eyes than to a camera behind him)
  private near() { const n = this.first ? 0.12 : 0.3; if (this.cam.near !== n) { this.cam.near = n; this.cam.updateProjectionMatrix() } }

  update(dt: number, aspect: number, who: Who | null) {
    const cam = this.cam, k = 1 - Math.exp(-dt * 13)
    if (cam.aspect !== aspect) { cam.aspect = aspect; cam.updateProjectionMatrix() }
    const p = this._p, q = this._q, m = this._m, aim = this._aim, upw = this._up
    const up = who?.up ?? 0, ah = who?.ahead ?? 0
    if (this.hero && who) this.eyes.set(who.x + Math.cos(this.hyaw) * ah, who.z + (who.jump ?? 0) + up + (who.eyes ?? EYES), -(who.y + Math.sin(this.hyaw) * ah))
    if (this.hero && who && this.first) {
      // a step of the ground is ridden over, not jolted at
      const dz = who.z - this.lastZ; this.lastZ = who.z
      this.stepZ = Math.abs(dz) <= 0.65 && !who.free ? Math.min(0.7, Math.max(-0.7, this.stepZ - dz)) * Math.exp(-dt * 11) : 0
      const cy = Math.cos(this.hyaw), sy = Math.sin(this.hyaw), low = this.hpitch + (who.nod ?? 0), cp = Math.cos(low), sp = Math.sin(low)
      p.copy(this.eyes); p.y += this.stepZ
      m.lookAt(p, aim.set(p.x + cy * cp, p.y - sp, p.z - sy * cp), upw); q.setFromRotationMatrix(m)
      this.hd = 0.1
      this.focus.set(who.x + cy * 18, who.z, -(who.y + sy * 18)); this.x = this.tx = who.x; this.y = this.ty = who.y; this.yaw = this.tyaw = this.hyaw - Math.PI / 2
    } else if (this.hero && who) {
      const arm = who.arm ?? 4.6; who = { x: who.x, y: who.y, z: who.z + (who.jump ?? 0) - (up || who.free ? 0 : 0.3 * Math.min(1.2, who.jump ?? 0)) + up }
      const cy = Math.cos(this.hyaw), sy = Math.sin(this.hyaw), cp = Math.cos(this.hpitch), sp = Math.sin(this.hpitch)
      // a pivot at his right shoulder; the camera slides in along its arm where rock or wall stands in the way
      const px = who.x + sy * 0.62, py = who.y - cy * 0.62, pz = who.z + 1.98
      let free = arm
      for (let d = 0.2; d <= arm + 0.01; d += 0.2) {
        const lateral = .62 * Math.min(1, d / 1.15)
        const x = who.x + sy * lateral - cy * cp * d, y = who.y - cy * lateral - sy * cp * d, z = pz + sp * d
        if (z < this.map.stand(x, y) + 0.42 || this.blocked?.(x, y, z, d < 1.3)) {   // (close to him without a margin: he may be leaning on a wall)
          free = Math.max(0.08, d - 0.4)
          break
        }
      }
      this.hd = free < this.hd ? free : this.hd + (free - this.hd) * (1 - Math.exp(-dt * 4))
      const x = px - cy * cp * this.hd, y = py - sy * cp * this.hd, z = pz + sp * this.hd
      const centre = 1 - Math.min(1, this.hd / 1.15)
      p.set(x - sy * .62 * centre, z, -y - cy * .62 * centre)
      aim.set(px + cy * 20 * cp, pz - sp * 20, -(py + sy * 20 * cp))
      if (this.bend?.keep(px, py, pz, p, dt)) { const w = this.bend.way; aim.set(px - w.x * 20, pz - w.z * 20, -(py - w.y * 20)) }
      m.lookAt(p, aim, upw)
      q.setFromRotationMatrix(m)
      this.focus.set(who.x + cy * 18, who.z, -(who.y + sy * 18)); this.x = this.tx = who.x; this.y = this.ty = who.y; this.yaw = this.tyaw = this.hyaw - Math.PI / 2
    } else {
      this.x += (this.tx - this.x) * k; this.y += (this.ty - this.y) * k; this.dist += (this.td - this.dist) * (1 - Math.exp(-dt * 9)); this.yaw += (this.tyaw - this.yaw) * (1 - Math.exp(-dt * 9))
      const g = Math.max(0, this.map.stand(this.x, this.y)); this.gz += (g - this.gz) * (1 - Math.exp(-dt * 4))
      // near the ground the eye comes down with it
      const near = Math.min(1, Math.max(0, (this.dist - 16) / 60)); this.pitch = 0.62 + 0.33 * near + 0.06 * Math.min(1, this.dist / 330)
      const fx = -Math.sin(this.yaw), fy = Math.cos(this.yaw)
      // Swing up around the focus if a ridge crosses the arm. Measuring only
      // at the eye misses narrow ridges and the overhangs of the snow caps.
      let required = this.pitch
      const reach = Math.cos(this.pitch) * this.dist
      for (let d = 3; d <= reach; d += Math.max(.65, reach / 48)) {
        const rise = this.map.stand(this.x - fx * d, this.y - fy * d) - this.gz
        if (rise > 3) required = Math.max(required, Math.min(1.42, Math.atan2(rise + 2, d)))
      }
      this.clearance = this.clearance ? this.clearance + (required - this.clearance) * (1 - Math.exp(-dt * (required > this.clearance ? 18 : 6))) : required
      this.pitch = Math.max(this.pitch, this.clearance)
      const h = Math.cos(this.pitch) * this.dist
      const x = this.x - fx * h, y = this.y - fy * h
      let z = this.gz + Math.sin(this.pitch) * this.dist
      z = Math.max(z, this.map.stand(x, y) + 5)
      p.set(x, z, -y)
      m.lookAt(p, aim.set(this.x, this.gz, -this.y), upw); q.setFromRotationMatrix(m)
      this.focus.set(this.x, this.gz, -this.y)
    }
    if (this.blend < 1) { this.blend = Math.min(1, this.blend + dt / this.span01); const b = this.blend * this.blend * (3 - 2 * this.blend); cam.position.lerpVectors(this.was, p, b); cam.quaternion.slerpQuaternions(this.wasQ, q, b) } else { cam.position.copy(p); cam.quaternion.copy(q) }
    if (this.shake > 0) { this.shake = Math.max(0, this.shake - dt * 2.4); const s = this.shake * this.shake * 0.22; cam.position.x += (Math.random() - 0.5) * s; cam.position.y += (Math.random() - 0.5) * s }
    const wide = !this.hero ? 42 : this.first ? this.lens * (this.running ? 1.057 : 1) : 58, fov = this.glass > 0.5 ? wide * 0.125 : wide; if (Math.abs(cam.fov - fov) > 0.05) { cam.fov += (fov - cam.fov) * (1 - Math.exp(-dt * 7)); cam.updateProjectionMatrix() }
    cam.updateMatrixWorld()
  }

  private ray = new THREE.Raycaster()
  /** the ground under a point of the screen (-1..1), map axes */
  pick(nx: number, ny: number): { x: number; y: number; z: number } | null {
    this.ray.setFromCamera(this._ndc.set(nx, ny), this.cam)
    const o = this.ray.ray.origin, d = this.ray.ray.direction
    if (d.y > -0.002 && o.y > 180) return null
    let t = 0, last = 0
    for (let i = 0; i < 900 && t < 1600; i++) {
      const x = o.x + d.x * t, y = o.y + d.y * t, z = o.z + d.z * t, g = Math.max(0, this.map.stand(x, -z))
      if (y <= g) { let a = last, b = t; for (let k = 0; k < 10; k++) { const c = (a + b) / 2; if (o.y + d.y * c <= Math.max(0, this.map.stand(o.x + d.x * c, -(o.z + d.z * c)))) b = c; else a = c } return { x: o.x + d.x * b, y: -(o.z + d.z * b), z: o.y + d.y * b } }
      last = t; t += Math.max(0.3, (y - g) * 0.32)
      if (Math.abs(x) > 1200 || Math.abs(z) > 1200) return null
    }
    return null
  }
  /** where a point of the world lies on the screen in pixels; z > 1 = behind */
  project(x: number, y: number, z: number, w: number, h: number, out: THREE.Vector3) { out.set(x, z, -y).project(this.cam); out.x = (out.x * 0.5 + 0.5) * w; out.y = (0.5 - out.y * 0.5) * h; return out }
}
