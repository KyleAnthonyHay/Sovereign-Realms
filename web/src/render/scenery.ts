// What stands on the land: trees, grass, flowers, the map's props and both realms' buildings, batched by model and distance.
import { ME } from '../core/me.ts'
import * as THREE from 'three'
import type { GameMap } from '../core/map.ts'
import { BUILDINGS } from '../core/rules.ts'
import type { Building, World } from '../sim/world.ts'
import { houses, housesVersion } from './seen.ts'
import type { Plan } from '../sites.ts'
import { Felling } from './clearing.ts'
import { Fields } from './fields.ts'
import type { Fx } from './fx.ts'
import { Batches, GHOST, type Models } from './models.ts'

interface Item { m: string; x: number; y: number; z: number; yaw: number; s: number; r: number; h: number; team: number; far: number; tree: number; cast: boolean; prop?: number; gone?: boolean; yaw0?: number }
interface ItemCell { box: THREE.Box3; cx: number; cy: number; rad: number; items: Item[] }
const CELL = 24, ICELL = 48, RAD = Math.PI / 180
const TREE = /Pine|Blossom|Tree2/

export class Scenery {
  private models: Models
  private map: GameMap
  private view: Batches
  private blds: Batches
  private cast: Batches
  private ghost: Batches
  private items: Item[] = []
  private itemCells: ItemCell[] = []
  private grass: { m: string; card: boolean; far: number; cells: Map<number, Float32Array> }[] = []
  private last = new THREE.Matrix4()
  private lastBld = new THREE.Matrix4()
  private lastSightVer = -1
  private lastSightOn = -1
  private knownVer = -1
  /** what is known of the foe's buildings has changed: the shadows too */
  onKnown = () => {}
  private lastEff = -1
  private sp = new THREE.Sphere()
  private look = new THREE.Vector3()
  private down: Uint8Array
  private dead = new Set<number>()        // grass cells under buildings are thinned by asking the nav grid
  dirty = true
  bldsDirty = true
  detail = 1
  /** x, y, radius of every trunk */
  readonly trees: Float32Array
  /** its height and the half width of its crown */
  readonly crowns: Float32Array
  /** seconds one Builder needs to fell it (VLTrees.cpp: by its kind and size) */
  readonly fells: Float32Array
  /** free plans, drawn in blue */
  plans: Plan[] = []
  private byTree: Item[] = []; private byProp = new Map<number, Item>()
  private felling: Felling; fields: Fields
  lights: { x: number; y: number; z: number; id: number }[] = []

  constructor(models: Models, map: GameMap, scatter: Uint8Array, scene: THREE.Scene, shadow: THREE.Scene) {
    this.models = models; this.map = map; this.felling = new Felling(models, scene)
    this.view = new Batches(models, scene); this.blds = new Batches(models, scene); this.cast = new Batches(models, shadow, true); this.ghost = new Batches(models, scene)
    const dv = new DataView(scatter.buffer, scatter.byteOffset), H = map.half, trunks: number[] = [], crowns: number[] = [], fells: number[] = []
    for (const k of map.meta.scatter) {
      const tree = TREE.test(k.mesh), bush = /Bush/.test(k.mesh), info = models.index[k.mesh]
      if (!info) continue
      const cells = new Map<number, number[]>()
      for (let i = 0; i < k.count; i++) {
        const o = k.offset + i * 6, x = dv.getUint16(o, true) / 64 - H, y = dv.getUint16(o + 2, true) / 64 - H, yaw = (scatter[o + 4] / 255) * Math.PI * 2, s = scatter[o + 5] / 100
        const z = map.ground(x, y)
        if (tree || bush) {
          const h = info.hi[1] * s
          this.items.push({ m: k.mesh, x, y, z: z - 0.05, yaw, s, r: Math.max(info.hi[0], info.hi[2]) * s, h, team: 2, far: tree ? 1e9 : 260, tree: tree ? trunks.length / 3 : -1, cast: h >= 0.7 })
          if (tree) { this.byTree.push(this.items[this.items.length - 1]); trunks.push(x, y, 0.6 * s); crowns.push(h, Math.max(info.hi[0], info.hi[2]) * s); fells.push((/_D$/.test(k.mesh) ? 6 : /_C$/.test(k.mesh) ? 8 : 12) * Math.min(3, Math.max(0.3, s))) }
        } else {
          const c = Math.floor((y + H) / CELL) * 64 + Math.floor((x + H) / CELL)
          let l = cells.get(c); if (!l) cells.set(c, (l = []))
          l.push(x, z - 0.03, -y, yaw, s)
        }
      }
      if (cells.size) this.grass.push({ m: k.mesh, card: /Grass|Fern|Weed/.test(k.mesh), far: /Grass|Weed/.test(k.mesh) ? 78 : 110, cells: new Map([...cells].map(([c, l]) => [c, new Float32Array(l)])) })
    }
    this.trees = new Float32Array(trunks); this.crowns = new Float32Array(crowns); this.down = new Uint8Array(trunks.length / 3); this.fells = new Float32Array(fells)
    let prop = -1
    for (const p of [...map.meta.props, ...map.meta.petals]) {
      prop++
      if (/TroopShip$/.test(p.m) && map.meta.harbours?.length) continue          // (the fleet sails: src/render/ships.ts)
      const info = models.index[p.m]
      if (!info) { console.warn('no model', p.m); continue }
      const big = Math.max(info.hi[0] - info.lo[0], info.hi[1] - info.lo[1], info.hi[2] - info.lo[2]) * p.s
      const water = /Dock|Port|Ship|Pier|Wharf|SeaRock|Bridge|Rowboat|SnowCap|Portal|Lintel/.test(p.m)
      let z = p.p[2]
      if (!water && Math.abs(z - map.ground(p.p[0], p.p[1])) < 1.2) z = map.ground(p.p[0], p.p[1]) - 0.02
      if (/Port_/.test(p.m)) z = p.p[2]
      const cast = big >= 0.7 && !/Wheat|Petal|Rails|SnowCap/.test(p.m)
      this.items.push({ m: p.m, x: p.p[0], y: p.p[1], z, yaw: p.y * RAD, s: p.s, r: big * 0.7, h: big, team: p.t, far: big > 12 ? 1e9 : big > 3 ? 420 : /Wheat/.test(p.m) ? 170 : 190, tree: -1, cast, prop, yaw0: p.y * RAD }); this.byProp.set(prop, this.items[this.items.length - 1])
      { const c = Math.cos(p.y * RAD), s = Math.sin(p.y * RAD); for (const l of info.lights ?? []) this.lights.push({ x: p.p[0] + (l[0] * c + l[2] * s) * p.s, y: z + l[1] * p.s, z: -p.p[1] + (l[2] * c - l[0] * s) * p.s, id: this.lights.length }) }
    }
    this.fields = new Fields(map, models, scene, this.byProp.values(), this.lights)
    // Group static items into 48m spatial cells for fast frustum, fog, and shadow culling.
    const grid = new Map<number, Item[]>(), per = Math.ceil((H * 2) / ICELL)
    for (const t of this.items) {
      const ci = Math.min(per - 1, Math.max(0, Math.floor((t.x + H) / ICELL)))
      const cj = Math.min(per - 1, Math.max(0, Math.floor((t.y + H) / ICELL)))
      const key = cj * per + ci
      let list = grid.get(key); if (!list) grid.set(key, (list = []))
      list.push(t)
    }
    for (const items of grid.values()) {
      const box = new THREE.Box3()
      for (const t of items) {
        const rad = Math.max(t.r, t.h * 0.6)
        box.min.x = Math.min(box.min.x, t.x - rad); box.max.x = Math.max(box.max.x, t.x + rad)
        box.min.y = Math.min(box.min.y, t.z - 1); box.max.y = Math.max(box.max.y, t.z + t.h + 1)
        box.min.z = Math.min(box.min.z, -t.y - rad); box.max.z = Math.max(box.max.z, -t.y + rad)
      }
      const cx = (box.min.x + box.max.x) * 0.5, cy = -((box.min.z + box.max.z) * 0.5)
      const rad = Math.hypot(box.max.x - box.min.x, box.max.z - box.min.z) * 0.5
      this.itemCells.push({ box, cx, cy, rad, items })
    }
  }
  /** standing trees, or bushes, about a point: x, y, half width */
  plants(x: number, y: number, r: number, tree: boolean) {
    const out: number[][] = []
    for (const c of this.itemCells) if (Math.hypot(c.cx - x, c.cy - y) < c.rad + r) for (const t of c.items) if ((tree ? t.tree >= 0 && !this.down[t.tree] : /Bush/.test(t.m)) && Math.hypot(t.x - x, t.y - y) < r) out.push([t.x, t.y, tree ? 0.8 : t.r])
    return out
  }
  /** one goes over, toward a map direction */
  topple(i: number, yaw: number) { if (this.byTree[i]) { this.down[i] = 1; this.dirty = true; this.felling.topple(this.byTree[i], yaw) } }
  clearRock(prop: number) { const t = this.byProp.get(prop); if (t) { t.gone = true; this.dirty = true } }
  /** the frame before a mine's mouth, as it is turned */
  turnMine(b: Building) { this.frames(b.mine, b.yaw) }
  private frames(mine: number, yaw: number | null) { const m = this.map.meta.mines[mine]; for (const t of this.byProp.values()) if (/MinePortal/.test(t.m) && Math.hypot(t.x - m.p[0], t.y - m.p[1]) < 1) { t.yaw = yaw ?? t.yaw0!; this.dirty = true } }
  /** the land as the battle has it: what stands, what was cleared, how each mine is turned (all of it after a kept battle caught up) */
  settle(world: World) {
    const up = world.treeUp, fresh = world.felled.length < 40
    for (const i of world.felled) if (fresh && !this.down[i] && this.byTree[i]) { const b = world.buildings.reduce<Building | null>((a, q) => (!a || Math.hypot(q.cx - this.byTree[i].x, q.cy - this.byTree[i].y) < Math.hypot(a.cx - this.byTree[i].x, a.cy - this.byTree[i].y) ? q : a), null); this.topple(i, b ? Math.atan2(this.byTree[i].y - b.cy, this.byTree[i].x - b.cx) : i) }
    world.felled.length = 0
    for (let i = 0; i < up.length; i++) this.down[i] = up[i] ? 0 : 1
    const gone = new Set(world.works.gone); for (const r of world.works.rocks) { const t = this.byProp.get(r.prop); if (t) t.gone = gone.has(r.prop) }
    this.map.meta.mines.forEach((_, i) => this.frames(i, world.buildings.find((b) => b.mine === i)?.yaw ?? null))
    this.fields.settle(world); this.dirty = true
  }
  /** falling trees and those being worked at */
  fall(world: World, dt: number, fx: Fx) { this.fields.update(dt); if (this.felling.update(world, this.byTree, this.down, dt, fx)) this.dirty = true }
  /** the grass on land that was made up, or let down again */
  regrow(world: World) {
    const cells = new Set<number>(this.risen); this.risen.clear()
    for (const k of world.pads.at.keys()) { const x = (k % this.map.n) / 2, y = Math.floor(k / this.map.n) / 2; const c = Math.floor(y / CELL) * 64 + Math.floor(x / CELL); cells.add(c); this.risen.add(c) }
    for (const g of this.grass) for (const c of cells) { const l = g.cells.get(c); if (l) for (let i = 0; i < l.length; i += 5) { const x = l[i], y = -l[i + 2], t = world.pads.at.get(this.map.idx(x, y)); l[i + 1] = Math.max(this.map.ground(x, y), t ?? -1e9) - 0.03 } }
    this.dirty = true
  }
  private risen = new Set<number>()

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
      if (!this.down[i / 3] && Math.abs(x - t[i]) < 14 && Math.abs(y - t[i + 1]) < 14) near.push(i, this.map.ground(t[i], t[i + 1]) + this.crowns[i / 3 * 2])
    }
    const near1 = houses(world).filter(b => b.kind !== 'mine' && world.gapTo(b, x, y) < 14)
      .map(b => ({ b, c: Math.cos(b.yaw), s: Math.sin(b.yaw), cells: this.shell(b.model).cells }))
    return (px: number, py: number, z: number, tight = false) => {
      for (let q = 0; q < near.length; q += 2) { const i = near[q]; if (z < near[q + 1] && Math.hypot(px - t[i], py - t[i + 1]) < t[i + 2] + (tight ? .1 : .55)) return true }
      for (const { b, c, s, cells } of near1) {
        const dx = px - b.x, dz = -py + b.y
        // (the leaves of the Temple's door, while they are shut)
        if (b.kind === 'castle' && z < b.z + 6.3 && Math.abs(dx * s + dz * c - 5.85) < 0.2 && Math.abs(dx * c - dz * s) < 1.8 && world.temples.shut(b)) return true
        if (!b.done && z > b.z + b.built * BUILDINGS[b.kind].h + .4) continue
        const col = Math.floor(2 * (dx*c - dz*s)) + Math.floor(2 * (dx*s + dz*c)) * 256 + Math.floor(2 * (z - b.z)) * 65536
        if (cells.has(col) || !tight && (cells.has(col-1) || cells.has(col+1) || cells.has(col-256) || cells.has(col+256))) return true
      }
      return false
    }
  }

  /** all the trees up again */
  stand() { this.down.fill(0); this.felling.clear(); this.fields.clear(); this.dirty = this.bldsDirty = true }

  private lod(m: string, d: number, s: number, eff: number) { return this.models.level(m, d / (eff * Math.max(0.7, s))) }

  update(
    cam: THREE.PerspectiveCamera,
    fr: THREE.Frustum,
    world: World,
    placing: { b: { kind: Building['kind']; x: number; y: number; z: number; yaw: number }; ok: boolean; plan?: boolean } | null,
    effDetail = this.detail,
    pxPerM = 1400,
    sightOn = 0,
    explored?: (x: number, y: number, r: number) => boolean,
  ) {
    const m = cam.matrixWorld, moved = !m.equals(this.last)
    const fogChanged = sightOn !== this.lastSightOn || (sightOn > 0.5 && world.sightVersion !== this.lastSightVer)
    const effChanged = Math.abs(effDetail - this.lastEff) > 0.02
    const sp = this.sp, cp = cam.position
    if (moved || this.dirty || fogChanged || effChanged) {
      this.last.copy(m); this.dirty = false; this.lastSightVer = world.sightVersion; this.lastSightOn = sightOn; this.lastEff = effDetail
      const V = this.view
      // Tiny-prop screen-height cull threshold in pixels (subtle at full detail, stronger on medium/low).
      const minPx = this.detail >= 1 ? 1.4 : this.detail >= 0.8 ? 2.4 : 3.6
      V.clear()
      for (const cell of this.itemCells) {
        if (!fr.intersectsBox(cell.box)) continue
        const fogged = !!explored && !explored(cell.cx, cell.cy, cell.rad)
        for (const t of cell.items) {
          if (t.tree >= 0 ? this.down[t.tree] || this.felling.out.has(t.tree) : t.gone) continue
          if (fogged && t.h < 2.2) continue
          sp.center.set(t.x, t.z + t.h * 0.5, -t.y); sp.radius = Math.max(t.r, t.h * 0.6)
          const d = cp.distanceTo(sp.center)
          if (d > t.far) continue
          if (t.h * pxPerM < minPx * d) continue
          if (!fr.intersectsSphere(sp)) continue
          const lv = fogged ? this.models.index[t.m].lods.length - 1 : this.lod(t.m, d, t.s, effDetail)
          V.get(t.m, lv).add(t.x, t.z, -t.y, t.yaw, t.s, t.team === 1 - ME.team ? 1 : 0, 1, 0)
        }
      }
      // grass and flowers near the eye, thinning out with distance
      const far = 78 * this.detail, H = this.map.half
      this.look.set(0, 0, -1).applyQuaternion(cam.quaternion)
      const gy = cp.y - this.map.ground(cp.x, -cp.z)
      const ox = cp.x + this.look.x * Math.min(30, gy * 0.6), oz = cp.z + this.look.z * Math.min(30, gy * 0.6)
      if (gy < 95 && this.detail > 0) for (const g of this.grass) {
        const R = (g.far / 78) * far, R2 = R * R, invFade = 1 / (R * 0.3)
        const b = V.get(g.m, 0, g.card ? 'card' : 'plain')
        const i0 = Math.floor((ox - R + H) / CELL), i1 = Math.floor((ox + R + H) / CELL), j0 = Math.floor((-oz - R + H) / CELL), j1 = Math.floor((-oz + R + H) / CELL)
        for (let j = j0; j <= j1; j++) for (let i = i0; i <= i1; i++) {
          const l = g.cells.get(j * 64 + i)
          if (!l) continue
          const gx = (i + 0.5) * CELL - H, gyc = (j + 0.5) * CELL - H
          if (explored && !explored(gx, gyc, CELL * 0.72)) continue
          sp.center.set(gx, l[1] + 0.5, -gyc); sp.radius = CELL * 0.75
          if (!fr.intersectsSphere(sp)) continue
          for (let k = 0; k < l.length; k += 5) {
            const dx = l[k] - ox, dz = l[k + 2] - oz, d2 = dx * dx + dz * dz
            if (d2 > R2) continue
            if (this.dead.size && this.dead.has(world.nav.cell(l[k], -l[k + 2]))) continue
            const d = Math.sqrt(d2)
            b.add(l[k], l[k + 1], l[k + 2], l[k + 3], l[k + 4] * Math.min(1, (R - d) * invFade), 2, 1, 0)
          }
        }
      }
      V.done()
    }
    // Buildings are kept in a separate batch so construction/damage never rebuilds static trees & grass.
    const known = housesVersion(world); if (known !== this.knownVer) { this.knownVer = known; this.covered(world); this.onKnown() }
    const busy = world.buildings.some((b) => !b.done || world.time - b.hurtAt < 0.4)
    if (!m.equals(this.lastBld) || this.bldsDirty || busy || fogChanged || effChanged) {
      this.lastBld.copy(m); this.bldsDirty = false
      const B = this.blds
      B.clear()
      for (const b of houses(world)) {
        if (b.kind === 'mine') continue
        const info = this.models.index[b.model]
        sp.center.set(b.cx, b.z + 5, -b.cy); sp.radius = 17
        if (!fr.intersectsSphere(sp)) continue
        this.put(B, b, this.lod(b.model, cp.distanceTo(sp.center), 1, effDetail), info.hi[1])
      }
      B.done()
    }
    this.ghost.clear()
    if (placing) {
      const r = BUILDINGS[placing.b.kind], same = world.buildings.filter((b) => b.kind === placing.b.kind && b.team === ME.team).length, name = r.models ? r.models[same % r.models.length] : r.model
      GHOST.set(placing.ok ? 0.32 : 0.95, placing.ok ? 0.95 : 0.25, placing.ok ? 0.5 : 0.2, 0.6)
      this.ghost.get(name, this.models.level(name, 1e8) - 1, placing.ok && placing.plan ? 'plan' : 'ghost').add(placing.b.x, placing.b.z, -placing.b.y, placing.b.yaw, 1, 0, 1, 0)
    }
    for (const p of this.plans) this.ghost.get(p.model, this.models.level(p.model, 1e8) - 1, 'plan').add(p.x, p.z + 0.02, -p.y, p.yaw, 1, 0, 1, 0)
    this.ghost.done()
  }
  private put(V: Batches, b: Building, lod: number, top: number) {
    // a site rises course by course
    V.get(b.model, lod).add(b.x, b.z - 0.02, -b.y, b.yaw, 1, b.team === ME.team ? 0 : 1, b.done ? 1 : 0.5, b.done ? 0 : 0.35 + (top + 0.2) * Math.max(0.06, Math.floor(Math.min(1, b.built) ** 0.85 * 14) / 14))
  }
  /** the ground under buildings carries no grass */
  covered(world: World) { this.dead.clear(); for (const b of houses(world)) if (b.kind !== 'mine') for (const k of b.cells) this.dead.add(k); this.dirty = this.bldsDirty = true }

  casters(_at: THREE.Vector3, r: number, fr: THREE.Frustum, world: World, coarse = false) {
    const V = this.cast, big = r > 160 || coarse, sp = this.sp
    V.clear()
    for (const cell of this.itemCells) {
      if (!fr.intersectsBox(cell.box)) continue
      for (const t of cell.items) {
        if (!t.cast || t.gone || (t.tree >= 0 && this.down[t.tree]) || t.h < (big ? 2.2 : 0.7)) continue
        sp.center.set(t.x, t.z + t.h * 0.5, -t.y); sp.radius = Math.max(t.r, t.h * 0.6)
        if (!fr.intersectsSphere(sp)) continue
        // (a tree's crudest shape shades its own leaves, so near ones cast from the finer one unless the picture is set lighter)
        const n = this.models.index[t.m].lods.length
        V.get(t.m, n === 4 && !coarse && r <= 190 ? 2 : n - 1).add(t.x, t.z, -t.y, t.yaw, t.s, 0, 1, 0)
      }
    }
    for (const b of houses(world)) {
      if (b.kind === 'mine') continue
      sp.center.set(b.cx, b.z + 5, -b.cy); sp.radius = 17
      if (!fr.intersectsSphere(sp)) continue
      const m = this.models.index[b.model]
      this.put(V, b, m.lods.length - (big || r > 130 ? 1 : 2), m.hi[1])
    }
    V.done()
  }
  get drawn() { return this.view.drawn + this.blds.drawn }
}
