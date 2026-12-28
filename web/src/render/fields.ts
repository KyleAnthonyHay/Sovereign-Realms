// The land's own wheat fields with their fences: each belongs to the nearest farm the map gave, and goes with it when it
// falls (VLConstruction.cpp TakeLevelScenery, TickWither): the wheat browns and slumps flat, fence and lantern posts sink.
import * as THREE from 'three'
import type { GameMap } from '../core/map.ts'
import type { World } from '../sim/world.ts'
import { Batches, type Models } from './models.ts'

interface Piece { m: string; x: number; y: number; z: number; yaw: number; s: number; h: number; prop?: number; gone?: boolean }
interface Field { farm: number; wheat: Piece[]; fence: Piece[]; lamps: { x: number; y: number; z: number }[] }
/** a field is its nearest farm's within this, in metres; fewer tufts than this are no field; the fence stands this near its wheat */
const REACH = 70, TUFTS = 10, FENCE = 2, LINK = 1.6
/** the fall itself, and nine tenths of a second */
const SECONDS = 3.5
const ease = (a: number, b: number, x: number) => { x = Math.min(1, Math.max(0, (x - a) / (b - a))); return x * x * (3 - 2 * x) }

/** the fields among a map's props, with the place of their farm in the order the map gives buildings */
export function fieldsOf<P extends { m: string; x: number; y: number }>(map: Pick<GameMap, 'meta'>, items: Iterable<P>): { farm: number; wheat: P[]; fence: P[] }[] {
  const all = [...items], wheat = all.filter((p) => p.m.startsWith('SM_Wheat')), root = wheat.map((_, i) => i)
  const find = (i: number) => { while (root[i] !== i) i = root[i] = root[root[i]]; return i }
  for (let i = 0; i < wheat.length; i++) for (let j = 0; j < i; j++) if ((wheat[i].x - wheat[j].x) ** 2 + (wheat[i].y - wheat[j].y) ** 2 <= LINK * LINK) root[find(i)] = find(j)
  const farms: { n: number; x: number; y: number }[] = []; let n = 0
  for (const t of map.meta.teams) { n++; for (const b of t.buildings) { if (/Farm/.test(b.m)) farms.push({ n, x: b.p[0], y: b.p[1] }); n++ } }
  const sets = new Map<number, P[]>()
  wheat.forEach((w, i) => { const r = find(i), l = sets.get(r); if (l) l.push(w); else sets.set(r, [w]) })
  const out: { farm: number; wheat: P[]; fence: P[] }[] = []
  for (const l of sets.values()) {
    if (l.length < TUFTS) continue
    const xs = l.map((w) => w.x), ys = l.map((w) => w.y), x0 = Math.min(...xs), x1 = Math.max(...xs), y0 = Math.min(...ys), y1 = Math.max(...ys)
    let best = -1, near = REACH
    for (const f of farms) { const d = Math.hypot((x0 + x1) / 2 - f.x, (y0 + y1) / 2 - f.y); if (d < near) { near = d; best = f.n } }
    if (best >= 0) out.push({ farm: best, wheat: l, fence: all.filter((p) => p.m.startsWith('SM_Fence') && p.x > x0 - FENCE && p.x < x1 + FENCE && p.y > y0 - FENCE && p.y < y1 + FENCE) })
  }
  return out
}

export class Fields {
  private list: Field[]; private batch: Batches; private models: Models
  private going: { f: Field; at: number }[] = []
  private used = false
  /** lamps that went into the ground with their posts */
  readonly dark = new Set<object>()
  constructor(map: GameMap, models: Models, scene: THREE.Scene, items: Iterable<Piece>, lamps: { x: number; y: number; z: number }[]) {
    this.models = models; this.batch = new Batches(models, scene)
    this.list = fieldsOf(map, items).map((f) => ({ ...f, lamps: lamps.filter((l) => f.fence.some((p) => /Lantern/.test(p.m) && Math.hypot(l.x - p.x, -l.z - p.y) < 1.5)) }))
  }
  /** a building fell before the eye */
  fell(world: World, id: number) { for (const f of this.list) if (world.given[f.farm] === id && !this.going.some((g) => g.f === f)) { this.going.push({ f, at: 0 }); this.lay(f, true) } }
  private lay(f: Field, gone: boolean) { for (const p of f.wheat) p.gone = gone; for (const p of f.fence) p.gone = gone; for (const l of f.lamps) if (gone) this.dark.add(l); else this.dark.delete(l) }
  /** as the battle has it (a new one, or a kept one caught up) */
  settle(world: World) { const up = new Set(world.buildings.map((b) => b.id)); for (const f of this.list) this.lay(f, !up.has(world.given[f.farm])) }
  clear() { this.going.length = 0; for (const f of this.list) this.lay(f, false) }
  update(dt: number) {
    if (!this.going.length) { if (this.used) { this.used = false; this.batch.clear(); this.batch.done() } return }
    this.used = true; const V = this.batch; V.clear()
    this.going = this.going.filter((g) => {
      g.at += dt; if (g.at >= SECONDS) return false
      const w = Math.min(1, g.at / SECONDS), flat = ease(0.3, 1, w)
      for (const p of g.f.wheat) V.get(p.m, this.models.level(p.m, 30), 'fall').add(p.x, p.z - 0.35 * flat, -p.y, p.yaw, p.s, 0, 1 - w, 0)
      g.f.fence.forEach((p, i) => { const late = (i % 7) * 0.05, t = ease(0.1, 1, (g.at - late) / (SECONDS - late)); V.get(p.m, this.models.level(p.m, 30), 'fall').add(p.x, p.z - Math.min(6, Math.max(0.6, p.h + 0.2)) * t, -p.y, p.yaw, p.s, 0, 1, 0) })
      return true
    })
    V.done()
  }
}
