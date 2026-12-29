// In the great hall the camera behind a hero stops at the masonry (VLKing.cpp: inside a keep the boom's collision test is
// on and the arm at most 2.7 m). The walls are a chart of the castle's mesh at the camera's height (tools/hallcam.mjs),
// the ceilings the nave's and the aisles'.
import type * as THREE from 'three'
import { TEMPLE, floorOf, type Temples } from '../sim/temple.ts'
import { BACK, CELL, DEEP, LEFT, ROWS, WIDE } from './hall-cells.ts'
import type { Building } from '../sim/world.ts'

const BITS = ROWS.split(' ').map((r) => { const out = new Uint8Array(WIDE); for (let i = 0; i < WIDE; i++) out[i] = (parseInt(r[i >> 2], 16) >> (i & 3)) & 1; return out })
const wall = (x: number, z: number) => { const i = Math.floor((x - LEFT) / CELL), j = Math.floor((z - BACK) / CELL); return j >= 0 && j < DEEP && i >= 0 && i < WIDE && BITS[j][i] === 1 }
const STEP = 0.1, PROBE = 0.24, LEAST = 0.35
export class HallCam {
  /** the castle he stands in, and the door as it swings */
  b: Building | null = null; gates?: Temples
  private f = 1
  private solid(lx: number, lz: number, h: number): boolean {
    if (this.b && this.gates?.panel(this.b, lx, lz, h + this.b.z, PROBE)) return true
    if (wall(lx, lz)) return h < 11.6
    // (the altar of incense: he who rises from it and looks to the door had the camera inside it)
    if (h < 3.3 && Math.abs(lx) < 1.16 && lz > -4.2 && lz < -1.98) return true
    if (lz > TEMPLE.door + 0.5 || lz < -11.6 || Math.abs(lx) > 9.2) return false
    return h > (Math.abs(lx) < 5.15 ? 11.5 : 5.9) - PROBE || h < floorOf(lx, lz) + 0.12
  }
  /** the eye (three's axes) drawn in along its arm from the pivot (map axes) to before the first wall */
  readonly keep = (px: number, py: number, pz: number, eye: THREE.Vector3, dt: number) => {
    const b = this.b; if (!b) { this.f = 1; return }
    const dx = eye.x - px, dy = -eye.z - py, dz = eye.y - pz, L = Math.hypot(dx, dy, dz); if (L < 1e-3) return
    const c = Math.cos(b.yaw), s = Math.sin(b.yaw), ox = px - b.x, oy = py - b.y, n = Math.ceil(L / STEP)
    let f = 1
    for (let i = 1; i <= n; i++) {
      const t = i / n, x = ox + dx * t, y = oy + dy * t
      if (this.solid(x * c + y * s, x * s - y * c, pz + dz * t - b.z)) { f = Math.max(LEAST / L, (i - 1) / n - PROBE / L); break }
    }
    // (in at once, out again softly)
    this.f = f < this.f ? f : Math.min(f, this.f + dt * 4)
    if (this.f < 1) eye.set(px + dx * this.f, pz + dz * this.f, -(py + dy * this.f))
  }
}
