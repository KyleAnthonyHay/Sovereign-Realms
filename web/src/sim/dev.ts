// The original's DEV tools (F10), as orders like any other, so that a kept battle that used them runs the same again.
import { hyp } from '../core/det.ts'
import { BUILDINGS } from '../core/rules.ts'
import type { Unit, World } from './world.ts'

export type DevTool = 'gold' | 'food' | 'rich' | 'quick' | 'eyes' | 'finish' | 'heal' | 'lion' | 'horse' | 'unstick' | 'hold' | 'sky'
export interface Cheat { rich: [boolean, boolean]; quick: [boolean, boolean]; eyes: [boolean, boolean]; hold: [boolean, boolean]; rush: Map<number, number>; was: (Uint8Array | null)[] }

export function dev(w: World, team: number, k: DevTool, us: Unit[], both = false) {
  // (between players the host's tools serve both realms alike)
  if (both && k !== 'lion' && k !== 'horse' && k !== 'unstick') { for (let t = 0; t < 2; t++) { const c = w.cheat; if (t && c && (k === 'rich' || k === 'quick' || k === 'eyes')) c[k][1] = c[k][0]; else dev(w, t, k, us) } return }
  const R = w.realms[team], c = (w.cheat ??= { rich: [false, false], quick: [false, false], eyes: [false, false], hold: [false, false], rush: new Map(), was: [null, null] })
  if (k === 'gold' || k === 'food') R[k] += 1000
  else if (k === 'rich' || k === 'quick' || k === 'eyes' || k === 'hold') {
    // (a battle begun without the fog has none to lift: it comes down now, over all of it)
    if (k === 'eyes' && !w.fog) { w.fog = true; for (const E of w.explored) E.fill(0); return }
    c[k][team] = !c[k][team]
    // (with the fog back, what was never seen is dark again)
    if (k === 'eyes') { const E = w.explored[team], was = c.was[team]; if (c.eyes[team]) c.was[team] = E.slice(); else if (was) { E.set(was); c.was[team] = null } }
  } else if (k === 'finish') { finish(w, team); for (const b of w.buildings) if (b.team === team && b.queue.length) c.rush.set(b.id, b.queue.length) }
  else if (k === 'heal') {
    for (const u of w.units) if (u.team === team && !u.dead) u.hp = u.r.hp
    for (const b of w.buildings) if (b.team === team && !b.dead) { const m = w.maxHp(b); b.hp = b.done ? m : m * b.built; for (const q of b.corners) { q.hp = w.cornerMax(b); q.down = q.paid = false } }
    for (const s of w.ships) if (s.team === team && !s.dead) s.hp = s.plan.hp
  } else if (k === 'lion' || k === 'horse') {
    const u = us.find((q) => q.r.hero) ?? w.units.find((q) => q.kind === 'king' && q.team === team && !q.dead)
    if (!u || u.on || u.rider || u.under) return
    const m = (k === 'lion' && w.units.find((q) => q.kind === 'lion' && q.team === team && !q.dead && !q.under)) || w.mounts.bring(k, team, u.x, u.y, u.yaw)
    m.x = m.px = u.x; m.y = m.py = u.y; m.z = m.pz = u.z
    w.mounts.board(u, m)
  } else for (const u of us) if (!u.rider && !u.on) {
    // (back along its own trail, to the latest good point a metre and a half away; it goes on with what it was at)
    const n = w.nav, at = n.cell(u.x, u.y), T = u.trail, free = (x: number, y: number) => { const c = n.cell(x, y); return n.free(c) && n.region[c] === w.region && hyp(x - u.x, y - u.y) >= 1.5 }
    const set = (x: number, y: number) => { u.x = u.px = u.heldX = x; u.y = u.py = u.heldY = y; u.z = u.pz = w.map.stand(x, y); u.vx = u.vy = 0; u.stuck = 0; u.wayAt = -99; u.heldAt = w.time; if ('way' in u.order) u.order.way = undefined }
    let i = T.length - 2; while (i >= 0 && !free(T[i], T[i + 1])) i -= 2
    if (i >= 0) { set(T[i], T[i + 1]); T.length = i + 2; continue }
    if (free(u.safeX, u.safeY)) { set(u.safeX, u.safeY); continue }
    // (nothing of it will do: the nearest open ground that is not where it stands)
    for (let r = 1; r < 12; r++) { let k1 = -1; for (let d = 0; d < 8 && k1 < 0; d++) { const q = n.near(u.x + [1, 0, -1, 0, 1, -1, -1, 1][d] * r * 1.5, u.y + [0, 1, 0, -1, 1, 1, -1, -1][d] * r * 1.5, w.region, 1); if (q >= 0 && q !== at) k1 = q } if (k1 >= 0) { set(n.cx(k1), n.cy(k1)); break } }
  }
}
function finish(w: World, team: number) {
  for (const b of w.buildings) if (b.team === team && !b.dead) {
    if (!b.done) { b.hp = BUILDINGS[b.kind].levels[0].hp; b.built = 1; b.done = true; w.emit({ e: 'built', team, b }); w.census() }
    else if (b.up > 0) b.up = 0.999999
  }
  w.fleet.hurry(team)
}
export function cheats(w: World) {
  const c = w.cheat!
  for (let t = 0; t < 2; t++) { const R = w.realms[t]; if (c.rich[t]) { R.gold = Math.max(R.gold, R.goldCap, 10000); R.food = Math.max(R.food, R.foodCap, 10000) } if (c.quick[t]) finish(w, t) }
  // those in training, one a step from each building
  for (const b of w.buildings) { const n = c.rush.get(b.id) ?? 0; if (!b.queue.length) c.rush.delete(b.id); else if (n > 0 || c.quick[b.team]) { if (b.train < 1) { b.train = 1; c.rush.set(b.id, n - 1) } } }
}
