// The camera behind a hero aboard is kept out of masts, castles, bulwarks and hulls (after AVLTroopShip::KeepCameraOut):
// a ship's solid parts are a few boxes in her own frame. What hides a man on her deck from the pointer is told by them too.
import type * as THREE from 'three'
import type { ShipKind } from '../core/ships.ts'

/** x0, x1, y0, y1, z0, z1 in eighths of a metre; thin: a mast or its top, which the camera may be come close behind */
type Box = [number, number, number, number, number, number, boolean]
const box = (x0: number, x1: number, y: number, z0: number, z1: number, thin = false): Box => [x0, x1, -y, y, z0, z1, thin]
const wall = (x0: number, x1: number, a: number, b: number, z0: number, z1: number): Box[] => [[x0, x1, a, b, z0, z1, false], [x0, x1, -b, -a, z0, z1, false]]
const RAW: Record<ShipKind, Box[]> = {
  galleon: [box(-90, 90, 26, -9, 12), ...wall(-44, 86, 24, 26, 12, 20), box(-90, -44, 26, 12, 34), ...wall(-90, -44, 24, 26, 34, 39), box(-90, -88, 26, 34, 39), box(-46, -44, 26, 34, 39), box(7, 15, 4, 12, 164, true), box(2, 20, 9, 109, 120, true), box(-73, -67, 3, 34, 113, true)],
  hulk: [box(-90, 88, 28, -9, 21), ...wall(-52, 84, 26, 28, 21, 28), box(-90, -52, 28, 21, 39), ...wall(-90, -52, 26, 28, 39, 45), box(-90, -88, 28, 39, 45), box(-54, -52, 28, 39, 44), box(3, 11, 4, 21, 120, true), box(-4, 18, 11, 94, 106, true)],
  scout: [box(-40, 42, 12, -6, 8), ...wall(-40, 40, 10, 12, 8, 12), box(12, 31, 9, 8, 17), box(6, 10, 2, 8, 81, true)],
  troopship: [box(-88, 88, 24, -9, 12), ...wall(-46, 58, 22, 24, 12, 19), box(-88, -46, 24, 12, 30), ...wall(-88, -46, 22, 24, 30, 36), box(-88, -86, 24, 30, 36), box(-48, -46, 24, 30, 35), box(58, 86, 20, 12, 25), ...wall(58, 84, 18, 20, 25, 31), box(3, 11, 4, 12, 128, true), box(-3, 17, 10, 98, 109, true)],
}
for (const l of Object.values(RAW)) for (const b of l) for (let i = 0; i < 6; i++) (b[i] as number) *= 0.125

/** a hull as it is drawn now */
export interface Hull { kind: ShipKind; x: number; y: number; z: number; c: number; s: number; long: number }
const O = [0, 0, 0], V = [0, 0, 0], io = [0, 0]
/** into her frame: x to the bow, y to starboard */
function put(h: Hull, x: number, y: number, z: number, out: number[]) { const dx = x - h.x, dy = y - h.y; out[0] = dx * h.c + dy * h.s; out[1] = dx * h.s - dy * h.c; out[2] = z - h.z }
/** where the way O + V t enters and leaves a box grown by m */
function cut(b: Box, m: number): boolean {
  let t0 = -1e9, t1 = 1e9
  for (let a = 0; a < 3; a++) {
    const lo = (b[a * 2] as number) - m, hi = (b[a * 2 + 1] as number) + m
    if (Math.abs(V[a]) < 1e-6) { if (O[a] < lo || O[a] > hi) return false; continue }
    let p = (lo - O[a]) / V[a], q = (hi - O[a]) / V[a]
    if (p > q) { const k = p; p = q; q = k }
    if (p > t0) t0 = p; if (q < t1) t1 = q
    if (t0 > t1) return false
  }
  io[0] = t0; io[1] = t1; return true
}
/** does the ship herself stand between an eye and a point on her deck */
export function hides(h: Hull, ex: number, ey: number, ez: number, x: number, y: number, z: number): boolean {
  put(h, ex, ey, ez, O); put(h, x, y, z, V); for (let a = 0; a < 3; a++) V[a] -= O[a]
  for (const b of RAW[h.kind]) if (cut(b, 0) && io[0] > 0 && io[0] < 1) return true
  return false
}

const PROBE = 0.22, MARGIN = 0.5, LEAST = 1.4, R = Math.PI / 180
const to = (v: number, w: number, d: number) => v + Math.sign(w - v) * Math.min(Math.abs(w - v), d)
export class DeckCam {
  hulls: Hull[] = []
  private arm = -1; private lift = 0; private swing = 0; private behind = false
  /** the turned way from the pivot to the eye, map axes */
  readonly way = { x: 0, y: 0, z: 0 }
  private fx = 0; private fy = 0; private elev = 0; private L = 0; private px = 0; private py = 0; private pz = 0
  private turned(up: number, round: number) {
    const e = Math.min(this.elev + up, 70) * R, c = Math.cos(round * R), s = Math.sin(round * R), k = Math.cos(e), w = this.way
    w.x = (this.fx * c - this.fy * s) * k; w.y = (this.fx * s + this.fy * c) * k; w.z = Math.sin(e)
  }
  /** how far along `way` the camera may be: to the first thing in it. A mast hard by him is not come in front of, only kept out of */
  private reach(margin: number): number {
    const L = this.L, w = this.way; let far = L, inside = -1
    this.behind = false
    for (const h of this.hulls) {
      put(h, this.px, this.py, this.pz, O); put(h, this.px + w.x * L, this.py + w.y * L, this.pz + w.z * L, V); for (let a = 0; a < 3; a++) V[a] -= O[a]
      for (const b of RAW[h.kind]) {
        if (!cut(b, PROBE + margin) || io[0] < 0 || io[0] > 1) continue
        if (b[6] && io[0] * L < LEAST) { if (io[1] < 1) this.behind = true; else inside = Math.max(inside, io[1] * L); continue }
        far = Math.min(far, io[0] * L)
      }
    }
    return inside > 0 && inside < far + 1.5 && far >= L ? inside : far
  }
  private clear(up: number, round: number) { this.turned(up, round); return this.reach(MARGIN) >= 0.92 * this.L && !this.behind }
  off() { this.arm = -1; this.lift = this.swing = 0; return false }
  /** moves the eye `p` (three's axes) that hangs behind a pivot (map axes); false: it is well where it is. The view then looks along -way */
  keep(px: number, py: number, pz: number, p: THREE.Vector3, dt: number): boolean {
    const dx = p.x - px, dy = -p.z - py, dz = p.y - pz, L = Math.hypot(dx, dy, dz), flat = Math.hypot(dx, dy)
    if (!this.hulls.length || L < 1) return this.off()
    this.px = px; this.py = py; this.pz = pz; this.L = L; this.elev = Math.asin(dz / L) / R; this.fx = flat > 1e-4 ? dx / flat : 0; this.fy = flat > 1e-4 ? dy / flat : 0
    this.turned(0, 0)
    // something in the way: the least turn of the arm that shows him clear at its full length, first up over it, else round it
    let up = 0, round = 0
    if ((this.reach(MARGIN) < 0.92 * L || this.behind) && flat > 1e-4) {
      let found = false
      for (let u = 8; u <= 56 && !found; u += 8) if (this.clear(u, 0)) { up = u; found = true }
      const first = this.swing < 0 ? -1 : 1
      for (let r = 10; r <= 70 && !found; r += 10) for (const side of [first, -first]) if (!found && this.clear(0, side * r)) { round = side * r; found = true }
    }
    this.lift = to(this.lift, up, dt * (up > this.lift ? 120 : 60)); this.swing = to(this.swing, round, dt * (Math.abs(round) > Math.abs(this.swing) ? 140 : 70))
    const bent = this.lift > 0.01 || Math.abs(this.swing) > 0.01
    this.turned(this.lift, this.swing)
    // in at once, out again with ease
    const far = this.reach(0); let arm = far
    if (this.arm >= 0 && far > this.arm) { arm = this.arm + (far - this.arm) * Math.min(1, dt * 6); if (far - arm < 0.02) arm = far }
    this.arm = Math.abs(arm - L) < 0.005 ? -1 : arm
    if (this.arm < 0 && !bent) return false
    p.set(px + this.way.x * arm, pz + this.way.z * arm, -(py + this.way.y * arm))
    return true
  }
}
