// The foe's buildings as this player last saw them: out of sight one keeps its level, its scars and its place, and is gone
// or new only once the ground is seen again (vl.Fog.Remember). What the picture, the map and the panel show; the rules have their own.
import { ME } from '../core/me.ts'
import type { Building, World } from '../sim/world.ts'

interface Memo { b: Building; live: boolean; shown: Building }
const books = new WeakMap<World, { tick: number; team: number; foes: Map<number, Memo>; list: Building[]; ver: number }>()
const copy = (b: Building): Building => ({ ...b, queue: [], cells: b.cells, corners: b.corners.map((c) => ({ ...c })), guards: [], aim: null, workers: 0, hurtAt: -99, up: 0 })
const book = (w: World) => { let k = books.get(w); if (!k) books.set(w, (k = { tick: -1, team: ME.team, foes: new Map(), list: [], ver: 0 })); return k }

/** what is remembered, to be kept with a battle (net/snapshot.ts) */
export const memory = (w: World): unknown => book(w)
/** every building this player knows of, as he knows it: his own, those in sight, and the others as they were */
export function houses(w: World): Building[] {
  const k = book(w)
  if (k.tick === w.tick && k.team === ME.team) return k.list
  if (k.team !== ME.team) { k.foes.clear(); k.team = ME.team }
  k.tick = w.tick
  const S = w.sight[ME.team], out: Building[] = [], foes = k.foes
  for (const b of w.buildings) {
    if (b.team === ME.team) { out.push(b); continue }
    if (!b.known[ME.team]) continue
    let m = foes.get(b.id)
    if (!m) { foes.set(b.id, (m = { b, live: true, shown: b })); k.ver++ }
    const see = S[w.seeCell(b.cx, b.cy)] === 1
    if (see !== m.live) { m.live = see; m.shown = see ? b : copy(b); k.ver++ }
    out.push(m.shown)
  }
  // fallen out of sight: it stands in his mind until he looks there
  for (const [id, m] of foes) {
    if (w.building(id)) continue
    if (m.live || S[w.seeCell(m.b.cx, m.b.cy)] === 1) { foes.delete(id); k.ver++ } else out.push(m.shown)
  }
  k.list = out
  return out
}
/** goes up when what is remembered changes: the picture's fixed parts are made again */
export const housesVersion = (w: World) => { houses(w); return book(w).ver }
export const house = (w: World, id: number): Building | null => houses(w).find((b) => b.id === id) ?? null
/** is this what he sees, not what he remembers */
export const inView = (w: World, b: Building) => b.team === ME.team || w.building(b.id) === b
