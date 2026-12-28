// What stands on the land: trees, grass, flowers, the map's props and both realms' buildings, batched by model and distance.
import { ME } from '../core/me.ts'
import * as THREE from 'three'
import type { GameMap } from '../core/map.ts'
import { BUILDINGS } from '../core/rules.ts'
import type { Building, World } from '../sim/world.ts'
import { Batches, GHOST, type Models } from './models.ts'

interface Item { m: string; x: number; y: number; z: number; yaw: number; s: number; r: number; h: number; team: number; far: number; tree: number }
const CELL = 24, RAD = Math.PI / 180
const TREE = /Pine|Blossom|Tree2/

export class Scenery {
  private models: Models
  private map: GameMap
  private view: Batches
  private cast: Batches
  private ghost: Batches
  private items: Item[] = []
  private grass: { m: string; far: number; cells: Map<number, Float32Array> }[] = []
  private last = new THREE.Matrix4()
  private down: Uint8Array
  private dead = new Set<number>()        // grass cells under buildings are thinned by asking the nav grid
  dirty = true
  detail = 1
  /** x, y, radius of every trunk */
  readonly trees: Float32Array
  lights: { x: number; y: number; z: number; id: number }[] = []

  constructor(models: Models, map: GameMap, scatter: Uint8Array, scene: THREE.Scene, shadow: THREE.Scene) {
    this.models = models; this.map = map
    this.view = new Batches(models, scene); this.cast = new Batches(models, shadow, true); this.ghost = new Batches(models, scene)
    const dv = new DataView(scatter.buffer, scatter.byteOffset), H = map.half, trunks: number[] = []
    for (const k of map.meta.scatter) {
      const tree = TREE.test(k.mesh), bush = /Bush/.test(k.mesh), info = models.index[k.mesh]
      if (!info) continue
      const cells = new Map<number, number[]>()
      for (let i = 0; i < k.count; i++) {
        const o = k.offset + i * 6, x = dv.getUint16(o, true) / 64 - H, y = dv.getUint16(o + 2, true) / 64 - H, yaw = (scatter[o + 4] / 255) * Math.PI * 2, s = scatter[o + 5] / 100
        const z = map.ground(x, y)
        if (tree || bush) {
          this.items.push({ m: k.mesh, x, y, z: z - 0.05, yaw, s, r: Math.max(info.hi[0], info.hi[2]) * s, h: info.hi[1] * s, team: 2, far: tree ? 1e9 : 260, tree: tree ? trunks.length / 3 : -1 })
          if (tree) trunks.push(x, y, 0.6 * s)
        } else {
          const c = Math.floor((y + H) / CELL) * 64 + Math.floor((x + H) / CELL)
          let l = cells.get(c); if (!l) cells.set(c, (l = []))
          l.push(x, z - 0.03, -y, yaw, s)
        }
      }
      if (cells.size) this.grass.push({ m: k.mesh, far: /Grass|Weed/.test(k.mesh) ? 78 : 110, cells: new Map([...cells].map(([c, l]) => [c, new Float32Array(l)])) })
    }
    this.trees = new Float32Array(trunks); this.down = new Uint8Array(trunks.length / 3)
    for (const p of [...map.meta.props, ...map.meta.petals]) {
      const info = models.index[p.m]
      if (!info) { console.warn('no model', p.m); continue }
      const big = Math.max(info.hi[0] - info.lo[0], info.hi[1] - info.lo[1], info.hi[2] - info.lo[2]) * p.s
      const water = /Dock|Port|Ship|Pier|Wharf|SeaRock|Bridge|Rowboat|SnowCap|Portal|Lintel/.test(p.m)
      let z = p.p[2]
      if (!water && Math.abs(z - map.ground(p.p[0], p.p[1])) < 1.2) z = map.ground(p.p[0], p.p[1]) - 0.02
      if (/Port_/.test(p.m)) z = p.p[2]
      this.items.push({ m: p.m, x: p.p[0], y: p.p[1], z, yaw: p.y * RAD, s: p.s, r: big * 0.7, h: big, team: p.t, far: big > 12 ? 1e9 : big > 3 ? 420 : /Wheat/.test(p.m) ? 170 : 190, tree: -1 })
      for (const l of info.lights ?? []) if (/Lantern/.test(p.m)) this.lights.push({ x: p.p[0] + l[0], y: z + l[1], z: -p.p[1] + l[2], id: 0 })
    }
  }
  fell(i: number) { this.down[i] = 1; this.dirty = true }

  // Coarse half-metre surface cells shared by every copy of the same building.
  // The rectangular build plot also contains open yards, stairs and gates.
  private shells = new Map<string, { cells: Set<number>; roofs: number[][] }>()
  private shell(name: string) {
    const cached = this.shells.get(name)
    if (cached) return cached
    const model = this.models.index[name], geo = this.models.geometry(name, model.lods.length - 1)
    const data = geo.getAttribute('aV').array, indices = geo.index!.array
    const cells = new Set<number>(), tops = new Map<number, number>()
    const unit = model.step * 2
    for (let i = 0; i < indices.length; i += 3) {
      let x0 = Infinity, y0 = Infinity, z0 = Infinity, x1 = -Infinity, y1 = -Infinity, z1 = -Infinity
      for (let j = i; j < i + 3; j++) {
        const k = indices[j] * 4
        const x = Math.floor((data[k] << 16 >> 16) * unit), y = Math.floor((data[k] >> 16) * unit), z = Math.floor((data[k+1] << 16 >> 16) * unit)
        x0 = Math.min(x0,x); y0 = Math.min(y0,y); z0 = Math.min(z0,z)
        x1 = Math.max(x1,x); y1 = Math.max(y1,y); z1 = Math.max(z1,z)
      }
      for (let z = z0; z <= z1; z++) for (let x = x0; x <= x1; x++) {
        const col = x + 256 * z
        for (let y = y0; y <= y1; y++) cells.add(col + 65536 * y)
        if (y1 > (tops.get(col) ?? 4)) tops.set(col, y1)
      }
    }
    const roofs: number[][] = []
    for (const [col, y] of tops) {
      const z = Math.round(col / 256)
      if (y < model.hi[1] * 1.92) roofs.push([(col - z * 256 + .5) / 2, y / 2, (z + .5) / 2])
    }
    const shell = { cells, roofs }
    this.shells.set(name, shell)
    return shell
  }

  roof(name: string, fraction: number) {
    const list = this.shell(name).roofs
    return list[Math.floor(list.length * fraction)]
  }

  /** Test only nearby trunks and buildings while tracing the shoulder camera. */
  cameraObstacles(world: World, x: number, y: number) {
    const near: number[] = [], t = this.trees
    for (let i = 0; i < t.length; i += 3) {
      if (!this.down[i / 3] && Math.abs(x - t[i]) < 8 && Math.abs(y - t[i + 1]) < 8) near.push(i)
    }
    const houses = world.buildings.filter(b => b.kind !== 'mine' && b.known[ME.team] && world.gapTo(b, x, y) < 7)
      .map(b => ({ b, c: Math.cos(b.yaw), s: Math.sin(b.yaw), cells: this.shell(b.model).cells }))
    return (px: number, py: number, z: number) => {
      for (const i of near) if (Math.hypot(px - t[i], py - t[i + 1]) < t[i + 2] + .55) return true
      for (const { b, c, s, cells } of houses) {
        const dx = px - b.x, dz = -py + b.y
        if (!b.done && z > b.z + b.built * BUILDINGS[b.kind].h + .4) continue
        const col = Math.floor(2 * (dx*c - dz*s)) + Math.floor(2 * (dx*s + dz*c)) * 256 + Math.floor(2 * (z - b.z)) * 65536
        if (cells.has(col) || cells.has(col-1) || cells.has(col+1) || cells.has(col-256) || cells.has(col+256)) return true
      }
      return false
    }
  }

  /** all the trees up again */
  stand() { this.down.fill(0); this.dirty = true }

  private lod(m: string, d: number, s: number) { return this.models.level(m, d / (this.detail * Math.max(0.7, s))) }

  update(cam: THREE.PerspectiveCamera, fr: THREE.Frustum, world: World, placing: { b: { kind: Building['kind']; x: number; y: number; z: number; yaw: number }; ok: boolean } | null) {
    const m = cam.matrixWorld, moved = !m.equals(this.last)
    // (sites rise and buildings are struck: those are written every frame with the rest)
    const busy = world.buildings.some((b) => !b.done || world.time - b.hurtAt < 0.4)
    if (moved || this.dirty || busy) {
      this.last.copy(m); this.dirty = false
      const V = this.view, sp = new THREE.Sphere(), cp = cam.position
      V.clear()
      for (const t of this.items) {
        if (t.tree >= 0 && this.down[t.tree]) continue
        sp.center.set(t.x, t.z + t.h * 0.5, -t.y); sp.radius = Math.max(t.r, t.h * 0.6)
        const d = cp.distanceTo(sp.center)
        if (d > t.far || !fr.intersectsSphere(sp)) continue
        V.get(t.m, this.lod(t.m, d, t.s)).add(t.x, t.z, -t.y, t.yaw, t.s, t.team === 1 - ME.team ? 1 : 0, 1, 0)
      }
      for (const b of world.buildings) {
        if (!b.known[ME.team] || b.kind === 'mine') continue
        const info = this.models.index[b.model]
        sp.center.set(b.cx, b.z + 5, -b.cy); sp.radius = 17
        if (!fr.intersectsSphere(sp)) continue
        this.put(V, b, this.lod(b.model, cp.distanceTo(sp.center), 1), info.hi[1])
      }
      // grass and flowers near the eye, thinning out with distance
      const far = 78 * this.detail, H = this.map.half
      const look = new THREE.Vector3(0, 0, -1).applyQuaternion(cam.quaternion), gy = cp.y - this.map.ground(cp.x, -cp.z)
      const ox = cp.x + look.x * Math.min(30, gy * 0.6), oz = cp.z + look.z * Math.min(30, gy * 0.6)
      if (gy < 95 && this.detail > 0) for (const g of this.grass) {
        const R = (g.far / 78) * far, b = V.get(g.m, 0, /Grass|Fern|Weed/.test(g.m) ? 'card' : 'plain')
        const i0 = Math.floor((ox - R + H) / CELL), i1 = Math.floor((ox + R + H) / CELL), j0 = Math.floor((-oz - R + H) / CELL), j1 = Math.floor((-oz + R + H) / CELL)
        for (let j = j0; j <= j1; j++) for (let i = i0; i <= i1; i++) {
          const l = g.cells.get(j * 64 + i)
          if (!l) continue
          sp.center.set((i + 0.5) * CELL - H, l[1] + 0.5, -((j + 0.5) * CELL - H)); sp.radius = CELL * 0.75
          if (!fr.intersectsSphere(sp)) continue
          for (let k = 0; k < l.length; k += 5) {
            const d = Math.hypot(l[k] - ox, l[k + 2] - oz)
            if (d > R) continue
            if (this.dead.size && this.dead.has(world.nav.cell(l[k], -l[k + 2]))) continue
            b.add(l[k], l[k + 1], l[k + 2], l[k + 3], l[k + 4] * Math.min(1, (R - d) / (R * 0.3)), 2, 1, 0)
          }
        }
      }
      V.done()
    }
    this.ghost.clear()
    if (placing) {
      const r = BUILDINGS[placing.b.kind], same = world.buildings.filter((b) => b.kind === placing.b.kind && b.team === ME.team).length, name = r.models ? r.models[same % r.models.length] : r.model
      GHOST.set(placing.ok ? 0.32 : 0.95, placing.ok ? 0.95 : 0.25, placing.ok ? 0.5 : 0.2, 0.6)
      this.ghost.get(name, this.models.level(name, 1e8) - 1, 'ghost').add(placing.b.x, placing.b.z, -placing.b.y, placing.b.yaw, 1, 0, 1, 0)
    }
    this.ghost.done()
  }
  private put(V: Batches, b: Building, lod: number, top: number) {
    // a site rises course by course
    V.get(b.model, lod).add(b.x, b.z - 0.02, -b.y, b.yaw, 1, b.team === ME.team ? 0 : 1, b.done ? 1 : 0.5, b.done ? 0 : 0.35 + (top + 0.2) * Math.min(1, b.built))
  }
  /** the ground under buildings carries no grass */
  covered(world: World) { this.dead.clear(); for (const b of world.buildings) if (b.kind !== 'mine') for (const k of b.cells) this.dead.add(k); this.dirty = true }

  casters(at: THREE.Vector3, r: number, world: World) {
    const V = this.cast, big = r > 190
    V.clear()
    for (const t of this.items) {
      if ((t.tree >= 0 && this.down[t.tree]) || t.h < (big ? 2.2 : 0.7) || /Wheat|Petal|Rails|SnowCap/.test(t.m)) continue
      if (Math.hypot(t.x - at.x, -t.y - at.z) > r * 1.35 + t.h) continue
      const n = this.models.index[t.m].lods.length
      V.get(t.m, n === 4 ? (big ? 3 : 2) : n - 1).add(t.x, t.z, -t.y, t.yaw, t.s, 0, 1, 0)
    }
    for (const b of world.buildings) if (b.known[ME.team] && b.kind !== 'mine') this.put(V, b, this.models.index[b.model].lods.length - (big ? 1 : 2), this.models.index[b.model].hi[1])
    V.done()
  }
  get drawn() { return this.view.drawn }
}
