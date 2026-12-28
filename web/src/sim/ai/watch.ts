// What the commander sees, remembers and makes of it (Observe, TrackEvents, UpdateInfluence and Adapt of VLEnemyAI.cpp). He
// knows of the foe's troops only what came near his men, walls and ships.
import { hyp, sq } from '../../core/det.ts'
import type { Unit } from '../world.ts'
import type { Pt } from './chart.ts'
import type { Commander } from './commander.ts'
import { EYE, FORGET, MEMORY, NEAR, SCOUT_EYE, SHIP_EYE, SPY_EYE, clamp, notice, power, wallPower, worth } from './profile.ts'

/** a troop of the foe's where he last saw it */
export interface Sighting { id: number; x: number; y: number; power: number; ranged: boolean; time: number }
/** a body of the foe's just now: open: far from its Temple and its towers; home: near his own walls */
export interface Group { x: number; y: number; power: number; count: number; open: boolean; home: boolean }
export interface Loss { t: number; power: number }

const LINE = (k: string) => k === 'archer' || k === 'longbowman' || k === 'swordsman' || k === 'spearman'
/** the cells of 26 m his eyes stand in, so that each foe asks only those about it */
const CELL = 26, W = 4096

export function observe(c: Commander) {
  const w = c.w, t = c.clock, eyes = new Map<number, number[]>(), wide: number[] = []
  const eye = (x: number, y: number, r: number) => {
    if (r > CELL) { wide.push(x, y, r); return }
    const k = Math.floor((y + w.map.half) / CELL) * W + Math.floor((x + w.map.half) / CELL), l = eyes.get(k)
    if (l) l.push(x, y); else eyes.set(k, [x, y])
  }
  for (const u of w.units) if (u.team === c.team && !u.dead) eye(u.x, u.y, u.kind === 'spy' ? SPY_EYE : EYE)
  for (const b of w.buildings) if (b.team === c.team) eye(b.cx, b.cy, EYE)
  for (const s of w.ships) if (s.team === c.team && !s.dead) eye(s.x, s.y, s.kind === 'scout' ? SCOUT_EYE : SHIP_EYE)
  const visible = (u: Unit) => {
    const n = notice(u.kind), r2 = sq(EYE * n), i = Math.floor((u.x + w.map.half) / CELL), j = Math.floor((u.y + w.map.half) / CELL)
    for (let b = j - 1; b <= j + 1; b++) for (let a = i - 1; a <= i + 1; a++) { const l = eyes.get(b * W + a); if (l) for (let k = 0; k < l.length; k += 2) if (sq(l[k] - u.x) + sq(l[k + 1] - u.y) < r2) return true }
    for (let k = 0; k < wide.length; k += 3) if (sq(wide[k] - u.x) + sq(wide[k + 1] - u.y) < sq(wide[k + 2] * n)) return true
    return false
  }
  const theirs = w.units.filter((u) => u.team === c.foe && !u.dead && u.kind !== 'horse')
  for (const u of theirs) {
    if (u.under || !visible(u)) continue
    const s = c.seen.get(u.id)
    if (s) { s.x = u.x; s.y = u.y; s.power = power(u); s.time = t } else c.seen.set(u.id, { id: u.id, x: u.x, y: u.y, power: power(u), ranged: u.r.ranged, time: t })
  }
  let now = 0, bows = 0, all = 0
  for (const [id, s] of c.seen) {
    const u = w.unit(id)
    if (!u || t - s.time > MEMORY) { c.seen.delete(id); continue }
    now += s.power
    if (LINE(u.kind)) { all++; if (u.r.ranged) bows++ }
  }
  if (all >= 3) c.foeBows += (bows / all - c.foeBows) * 0.25
  // (the most he has seen of it, slowly forgotten; unseen, it has kept up with his own by half at least)
  c.estimate = Math.max(now, c.estimate * FORGET[c.level], c.strength * 0.5)
  bodies(c)
  doorstep(c, theirs)
}

/** what was seen in the last seconds, friends of friends within 18 m together */
function bodies(c: Commander) {
  const w = c.w, fresh: Sighting[] = [], taken = new Set<number>(), castle = c.theirs
  for (const s of c.seen.values()) if (c.clock - s.time < 5 && s.power > 0.1) fresh.push(s)
  c.groups = []
  for (let i = 0; i < fresh.length; i++) {
    if (taken.has(i)) continue
    const m = [i]; taken.add(i)
    for (let k = 0; k < m.length; k++) for (let j = 0; j < fresh.length; j++) if (!taken.has(j) && sq(fresh[m[k]].x - fresh[j].x) + sq(fresh[m[k]].y - fresh[j].y) < 324) { taken.add(j); m.push(j) }
    let x = 0, y = 0, p = 0
    for (const k of m) { x += fresh[k].x / m.length; y += fresh[k].y / m.length; p += fresh[k].power }
    const at = c.snap({ x, y }, 10)
    c.groups.push({
      x: at.x, y: at.y, power: p, count: m.length, open: (!castle || hyp(castle.x - at.x, castle.y - at.y) > 45) && !c.reach(at, 3),
      home: w.buildings.some((b) => b.team === c.team && w.gapTo(b, at.x, at.y) < NEAR) && !(c.home && c.over(c.home, at)),
    })
  }
}

/** is the foe at his door? each place where they come is a front of its own; the worst of them calls */
function doorstep(c: Commander, theirs: Unit[]) {
  const w = c.w, home = c.home, own = w.buildings.filter((b) => b.team === c.team), fronts: { x: number; y: number; power: number }[] = []
  for (const u of theirs) {
    const p = power(u)
    if (p <= 0 || u.under || u.rider || (home && c.over(home, u))) continue
    const r = EYE * notice(u.kind)
    if (!own.some((b) => Math.abs(b.cx - u.x) < r + 24 && Math.abs(b.cy - u.y) < r + 24 && w.gapTo(b, u.x, u.y) < r)) continue
    const f = fronts.find((q) => sq(q.x - u.x) + sq(q.y - u.y) <= 324)
    if (f) f.power += p; else fronts.push({ x: u.x, y: u.y, power: p })
  }
  let best: (typeof fronts)[0] | null = null, bs = 0
  for (const f of fronts) {
    const s = f.power * (1 + (home && w.gapTo(home, f.x, f.y) < NEAR ? 0.5 : 0) + (c.atHome && sq(c.threatAt.x - f.x) + sq(c.threatAt.y - f.y) <= 324 ? c.p.commit : 0))
    if (s > bs) { bs = s; best = f }
  }
  c.threat = best ? best.power : 0
  if (best) c.threatAt = c.snap(best, 10)
  const at = c.threat > 0.2
  if (at && !c.atHome && c.clock - c.lastFoe > 30) c.foeAttacks++
  if (at) { c.lastFoe = c.clock; if (c.threatSince < 0) c.threatSince = c.clock } else if (c.clock - c.lastFoe > 4) c.threatSince = -1
  c.atHome = at
}

/** his walls struck, his men lost */
export function track(c: Commander) {
  const w = c.w, home = c.home
  for (const b of w.buildings) {
    if (b.team !== c.team) continue
    const was = c.hits.get(b.id)
    if (was === undefined) { c.hits.set(b.id, b.hurtAt); continue }
    if (b.hurtAt <= was + 0.01) continue
    c.hits.set(b.id, b.hurtAt)
    if (b.hurtAt - was > 8 && w.time - b.hurtAt < 3 && (b.kind === 'farm' || b.kind === 'mine') && (!home || w.gapTo(home, b.cx, b.cy) > 35)) { c.raided = c.clock; c.raidedAt = { x: b.cx, y: b.cy } }
  }
  for (const id of c.hits.keys()) if (!w.building(id)) c.hits.delete(id)
  for (const [id, p] of c.roll) if (!w.unit(id)) { c.losses.push({ t: c.clock, power: p }); c.roll.delete(id) }
  for (const u of c.army) if (!u.dead) c.roll.set(u.id, Math.max(power(u), (u.r.ranged ? 1.019 : 1) * 0.545))
  c.losses = c.losses.filter((e) => c.clock - e.t <= 240)
}
export const lost = (c: Commander, window: number) => { let s = 0; for (const e of c.losses) if (c.clock - e.t < window) s += e.power; return s }

/** who is strong where; and what mix of troops answers the foe's */
export function reckon(c: Commander) {
  const w = c.w, F = c.field, home = c.theirs
  F.clear()
  for (const u of w.units) if (u.team === c.team && !u.dead && worth(u.kind)) F.stamp(F.own, u.x, u.y, power(u), 22)
  let known = 0
  for (const s of c.seen.values()) { known += s.power; F.stamp(F.foe, s.x, s.y, s.power * clamp(1 - (c.clock - s.time) / MEMORY, 0.25, 1), 22) }
  for (const b of w.buildings) if (b.done && (b.kind === 'tower' || b.kind === 'castle')) F.stamp(b.team === c.team ? F.own : F.foe, b.cx, b.cy, wallPower(w, b) * 1.6, w.level(b).range! + 9)
  // (what he has not seen is about the foe's Temple, he thinks)
  if (home) F.stamp(F.foe, home.x, home.y, Math.max(0, c.estimate - known) * 0.6, 45)
  let want = 0.55
  if (c.foeBows > 0.55) want += (c.foeBows - 0.55) * 1.2
  if (c.foeBows < 0.3) want -= (0.3 - c.foeBows) * 1.1
  want += Math.min(c.count('tower', c.foe), 4) * 0.03
  want = 0.55 + (clamp(want, 0.3, 0.8) - 0.55) * c.p.adapt
  c.blades += (want - c.blades) * Math.min(1, 0.5 * c.p.think)
}
/** may a Builder be sent there: the foe is not clearly the stronger */
export const safe = (c: Commander, p: Pt) => { const f = c.field.at(c.field.foe, p.x, p.y); return (f < c.field.at(c.field.own, p.x, p.y) + 1 || f < 0.6) && !(c.home && c.over(c.home, p)) }

