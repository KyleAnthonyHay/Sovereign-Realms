// Trees as they are felled, after VLTrees.cpp: three degrees of lean while the Builders are at it, then over away from them in
// 1.1 s and into the ground; and the land made up under buildings (src/sim/pads.ts), drawn with the ground's own material.
import * as THREE from 'three'
import type { GameMap } from '../core/map.ts'
import type { World } from '../sim/world.ts'
import type { Fx } from './fx.ts'
import { Batches, type Models } from './models.ts'

export interface Trunk { m: string; x: number; y: number; z: number; yaw: number; s: number; h: number; tree: number }
const SECONDS = 1.1, DOWN = 86 * Math.PI / 180, LEAN = 3 * Math.PI / 180
export class Felling {
  private batch: Batches; private models: Models
  private falls: { t: Trunk; at: number; dir: number }[] = []
  /** trees the batch of standing ones leaves out */
  readonly out = new Set<number>()
  private used = false
  /** a tree lies: the thud is heard there (map x, y) */
  thud: ((x: number, y: number) => void) | null = null
  /** seconds to the next chips off a trunk that is worked at (VLTrees.cpp: every 0.55 s) */
  private chips = new Map<number, { t: number; left: number }>()
  constructor(models: Models, scene: THREE.Scene) { this.models = models; this.batch = new Batches(models, scene) }
  topple(t: Trunk, dir: number) { this.out.delete(t.tree); if (this.falls.length < 24) this.falls.push({ t, at: 0, dir }) }
  clear() { this.falls.length = 0; this.out.clear() }
  /** true when the standing trees must be drawn anew */
  update(world: World, trees: Trunk[], down: Uint8Array, dt: number, fx: Fx | null): boolean {
    const chop = world.works.chop; let changed = false
    for (const i of this.out) if (!chop.has(i) || down[i]) { this.out.delete(i); changed = true }
    for (const i of chop.keys()) if (i >= 0 && !down[i] && !this.out.has(i)) { this.out.add(i); changed = true }
    if (!this.out.size && !this.falls.length) { if (this.used) { this.used = false; this.batch.clear(); this.batch.done() } return changed }
    this.used = true; const V = this.batch; V.clear()
    const put = (t: Trunk, dir: number, angle: number, sink: number) => V.get(t.m, this.models.level(t.m, 30), 'fall').add(t.x, t.z - sink, -t.y, t.yaw, t.s, dir, 1, angle)
    for (const i of this.out) {
      const c = chop.get(i)!, t = trees[i]; put(t, (i * 2.4) % 6.28, LEAN * Math.min(1, c.t / (world.fells[i] || 12)), 0)
      // (chips and a little dust off the trunk, 0.4 m up, while the work goes on)
      let q = this.chips.get(i); if (!q) this.chips.set(i, (q = { t: c.t, left: 0 }))
      if (c.t > q.t) { q.left -= c.t - q.t; q.t = c.t; if (q.left <= 0) { q.left = 0.55; if (fx) { fx.chips(t.x, t.z + 0.4, -t.y, 3, [0.5, 0.36, 0.22], 1.8, 0.07); fx.dust(t.x, t.z + 0.4, -t.y, 2, 0.7, [0.66, 0.58, 0.44], 0.3, 0.5) } } }
    }
    if (this.chips.size > this.out.size) for (const i of this.chips.keys()) if (!this.out.has(i)) this.chips.delete(i)
    this.falls = this.falls.filter((f) => {
      // (as it goes: a puff of eight up the lower half of the trunk)
      if (fx && !f.at) for (let q = 0; q < 8; q++) fx.dust(f.t.x, f.t.z + f.t.h * 0.5 * (q / 8), -f.t.y, 1, 0.9, [0.66, 0.58, 0.44], 0.32, f.t.h * 0.12)
      f.at += dt; const k = f.at / SECONDS, t = f.t
      if (k >= 1) return false
      put(t, f.dir, DOWN * Math.min(1, k * k * 1.15), k > 0.6 ? t.h * 0.35 * ((k - 0.6) / 0.4) ** 2 : 0)
      if (k > 0.93 && (f.at - dt) / SECONDS <= 0.93) this.thud?.(t.x + Math.cos(f.dir) * t.h * 0.55, t.y + Math.sin(f.dir) * t.h * 0.55)
      if (fx && k > 0.93 && (f.at - dt) / SECONDS <= 0.93) for (let q = 1; q < 4; q++) fx.dust(t.x + Math.cos(f.dir) * t.h * q * 0.24, t.z + 0.2, -(t.y + Math.sin(f.dir) * t.h * q * 0.24), 3, 1)
      return true
    })
    V.done(); return changed
  }
}

/** the raised columns as one mesh: their tops, and their sides down to what lies beside them */
export class Ground {
  readonly mesh: THREE.Mesh; readonly dep: THREE.Mesh
  private version = -1; private world: World | null = null
  constructor(mat: { main: THREE.Material; depth: THREE.Material }) {
    this.mesh = new THREE.Mesh(new THREE.BufferGeometry(), mat.main); this.dep = new THREE.Mesh(this.mesh.geometry, mat.depth)
    for (const m of [this.mesh, this.dep]) { m.frustumCulled = false; m.matrixAutoUpdate = false; m.visible = false }
  }
  /** true when it has changed since */
  update(world: World, map: GameMap): boolean {
    if (world === this.world && world.pads.version === this.version) return false
    this.world = world; this.version = world.pads.version
    const at = world.pads.at, n = map.n, H = map.half, pos: number[] = [], nor: number[] = [], top: number[] = [], idx: number[] = []
    const quad = (p: number[], nx: number, ny: number, nz: number, d: number) => {
      const v = top.length; pos.push(...p)
      for (let i = 0; i < 4; i++) { nor.push(nx * 127, ny * 127, nz * 127, (ny ? 1 : i < 2 ? 0.55 : 0.85) * 127); top.push(ny ? -1 : i < 2 ? d : 0) }
      idx.push(v, v + 1, v + 2, v, v + 2, v + 3)
    }
    for (const [k, z] of at) {
      const i = k % n, j = (k - i) / n, x = i / 2 - H, y = j / 2 - H, X = x + 0.5, Y = y + 0.5
      quad([x, z, -y, X, z, -y, X, z, -Y, x, z, -Y], 0, 1, 0, 0)
      const side = (q: number, a: number[], b: number[], nx: number, nz: number) => { const lo = Math.max(at.get(q) ?? -1e9, Math.min(map.h[q], map.h[k])) - 0.02; if (lo < z - 0.03) quad([a[0], lo, a[1], b[0], lo, b[1], b[0], z, b[1], a[0], z, a[1]], nx, 0, nz, z - lo) }
      side(k + 1, [X, -y], [X, -Y], 1, 0); side(k - 1, [x, -Y], [x, -y], -1, 0); side(k + n, [X, -Y], [x, -Y], 0, -1); side(k - n, [x, -y], [X, -y], 0, 1)
    }
    const g = new THREE.BufferGeometry()
    g.setAttribute('position', new THREE.BufferAttribute(new Float32Array(pos), 3)); g.setAttribute('aN', new THREE.BufferAttribute(new Int8Array(nor), 4, true)); g.setAttribute('aT', new THREE.BufferAttribute(new Float32Array(top), 1)); g.setIndex(new THREE.BufferAttribute(new Uint32Array(idx), 1))
    this.mesh.geometry.dispose(); this.mesh.geometry = this.dep.geometry = g; this.mesh.visible = this.dep.visible = idx.length > 0
    return true
  }
}
