// What the commander sets out to do: the worth of each of the foe's buildings, the plan of an attack, and the six postures
// weighed against one another (PickTarget, PlanAttack and ChooseStrategy).
import { hyp } from '../../core/det.ts'
import type { Building, Unit } from '../world.ts'
import type { Pt } from './chart.ts'
import { POSTURES, middle, type Commander } from './commander.ts'
import { LEAST, clamp, power, strikes, sum, wallPower } from './profile.ts'
import { lost } from './watch.ts'

/** the size he wants an attack to have */
export const wanted = (c: Commander) => Math.max(LEAST, Math.min(c.p.cap + c.p.grow * c.waves, c.p.max, 30, Math.round(0.6 * c.realm.popCap)))
/** late in the battle and not the weaker: all go at the foe's Temple */
export const last = (c: Commander) => c.clock >= c.p.push && c.ratio >= 0.9
export const pushing = (c: Commander) => { const f = c.squad('field'); return last(c) && !!f && f.task === 'attack' && !!c.theirs && f.target === c.theirs.id }

export function pick(c: Commander, from: Pt, strength: number, raid: boolean, skip: readonly number[] = []): { b: Building; defence: number } | null {
  const w = c.w, castle = c.theirs, more = c.count('mine', c.foe) > c.count('mine')
  if (!raid && castle && last(c) && !skip.includes(castle.id) && !c.over(from, castle)) return { b: castle, defence: c.defence({ x: castle.x, y: castle.y }, false) }
  const others = w.buildings.some((b) => b.team === c.foe && b.kind !== 'castle')
  let best: Building | null = null, bs = -1, bd = 0
  for (const b of w.buildings) {
    if (b.team !== c.foe || skip.includes(b.id)) continue
    if (raid && b.kind !== 'farm' && b.kind !== 'mine' && b.done) continue
    const at = { x: b.cx, y: b.cy }
    if (c.over(from, { x: b.hx, y: b.hy })) continue
    let v = b.kind === 'mine' ? (more ? 3.6 : 3) : b.kind === 'farm' ? 2.4 : b.kind === 'barracks' || b.kind === 'workshop' || b.kind === 'range' ? 2.6 : b.kind === 'tower' ? 1 : b.kind === 'cattower' ? 1.4 : b.kind === 'castle' ? 4 : b.kind === 'granary' || b.kind === 'treasury' ? 2 : 0.6
    v *= 1.6 - (0.6 * b.hp) / w.maxHp(b)
    if (!b.done) v *= 1.3
    const d = c.defence(at, raid)
    if (raid) { if (d > strength * 0.6 || (b.kind !== 'tower' && c.reach(at, 0)) || (castle && hyp(castle.x - at.x, castle.y - at.y) < 35)) continue }
    else if (b.kind === 'castle') { if (c.ratio >= 1.5 && strength >= d) v *= 2; else if (d > strength * 0.8 && others) v *= 0.3 }
    const s = v / (1 + d) / (1 + hyp(at.x - from.x, at.y - from.y) / 90)
    if (s > bs) { bs = s; best = b; bd = d }
  }
  return best && { b: best, defence: bd }
}
/** the worst of the foe along the way there; null while that way is not worked out */
export function onTheWay(c: Commander, from: Pt, to: Pt): number | null {
  const v = c.ways.find(from, to)
  if (!v) { c.asked = true; return null }
  return c.field.risk(v.pts, 8).peak
}

export interface Plan { b: Building; body: Unit[]; from: Pt; power: number; defence: number }
export function plan(c: Commander): Plan | null {
  const free: Unit[] = []
  for (const s of c.squads) if (s.role === 'field' || s.role === 'picket') for (const u of c.men(s.units)) if (!c.engaged(u)) free.push(u)
  if (!free.length) return null
  const from = middle(free), cap = Math.min(c.p.cap + c.p.grow * c.waves, c.p.max, 30), all = c.fit(free), least = last(c) ? all : all.slice(0, cap), strength = sum(least), skip: number[] = []
  for (let i = 0; i < 3; i++) {
    const t = pick(c, from, strength, false, skip)
    if (!t) return null
    const peak = onTheWay(c, from, c.door(t.b))
    if (peak === null) return null
    const met = peak * 0.8, defence = Math.max(t.defence, met), body = [...least]
    // (more than the wave's size where that would not do, up to the largest: he takes the foe he does not see for half as strong as
    // himself, so a first wave of eight out of forty never looked good enough, and a quiet foe was left in peace until the last push)
    let ours = strength
    for (let k = body.length; k < Math.min(all.length, c.p.max) && ours < defence * c.p.advantage; k++) { body.push(all[k]); ours += power(all[k]) }
    if (met <= t.defence * 1.3 || ours >= met * c.p.advantage || (last(c) && t.b === c.theirs)) return { b: t.b, body, from, power: ours, defence }
    skip.push(t.b.id)
  }
  return null
}

export function choose(c: Commander) {
  const w = c.w, p = c.p, U = c.worth, home = c.home!, R = c.realm, t = c.clock
  for (const k of POSTURES) U[k] = 0
  c.ratio = c.strength / Math.max(c.estimate, 0.5)
  let field = 0, n = 0, at = c.muster(), guard = 0
  for (const s of c.squads) {
    const us = c.men(s.units)
    if (s.role === 'field' || s.role === 'reserve' || s.role === 'picket') { field += sum(us); n += us.length; if (s.role === 'field' && us.length) at = middle(us) } else if (s.role === 'patrol' || s.role === 'guard') guard += sum(us)
  }
  // ---- foes at his walls for long enough
  const threat = c.threat > 0.25 && c.threatSince >= 0 && t - c.threatSince >= p.reaction
  if (threat) {
    let cover = guard
    for (const b of w.buildings) if (b.team === c.team && b.done && (b.kind === 'tower' || b.kind === 'castle') && w.gapTo(b, c.threatAt.x, c.threatAt.y) < strikes(w, b) + 3) cover += wallPower(w, b)
    const near = w.gapTo(home, c.threatAt.x, c.threatAt.y) < 32
    U.defend = c.threat < cover * 0.6 ? 0.3 : 0.6 + 0.4 * clamp(c.threat / Math.max(cover, 0.5) - 0.6, 0, 1) + (near ? 0.25 : 0)
    if (!near && pushing(c)) U.defend = Math.min(U.defend, 0.3)
  } else if (c.posture === 'defend' && t - c.lastFoe < 12) U.defend = 0.5
  // ---- many lost of late, or far outnumbered
  const L = lost(c, 60), part = L / Math.max(c.strength + L, 1)
  if (part > 0.3 && L > 2 && c.ratio < 1.4) U.regroup = 0.6 + 0.5 * clamp(part - 0.3, 0, 0.6) + 0.3 * clamp(1 - c.ratio, 0, 1)
  else if (c.ratio < 0.55 && t > 300) U.regroup = 0.42
  // ---- an attack: its odds, its size, the clock, full houses
  if (t >= c.nextWave && n >= LEAST) {
    const q = plan(c)
    if (q && q.body.length >= LEAST) {
      const odds = q.power / Math.max(q.defence, 0.3), full = R.pop >= R.popCap - 1, big = q.body.length >= wanted(c)
      let a = 0.25 + 0.6 * clamp((odds - 1) / Math.max(p.advantage - 1, 0.1), 0, 1.2)
      if (odds >= p.advantage) a = Math.max(a, 0.85)
      if (full) a += 0.3
      if (p.impatient && t > c.nextWave + 150 && odds >= 0.85) a = Math.max(a, 0.72)
      if (odds < 0.85 && !full) a *= 0.3
      if (!big && !full && odds < 2 * p.advantage) a *= 0.3
      if (big && last(c)) a = Math.max(a, 0.9)
      U.attack = a
    }
  }
  for (const s of c.squads) if ((s.role === 'field' || s.role === 'flank') && s.task === 'attack' && s.units.length) U.attack = Math.max(U.attack, 0.9)
  // ---- a point of the map he can hold
  const q = c.contest(field)
  c.contested = q.i
  if (q.i >= 0) U.contest = p.contest * Math.min(q.score * 1.2, 0.9) * (t < 60 ? 0.6 : 1)
  // ---- raids on what lies far from the foe's Temple
  const theirs = c.count('mine', c.foe), mines = c.count('mine')
  if (p.raids && t >= p.firstRaid * 0.8 && n >= p.raidSize + 2 && pick(c, at, p.raidSize, true)) U.harass = 0.35 + (theirs > mines ? 0.2 : 0) + (c.ratio > 0.8 && c.ratio < 1.5 ? 0.15 : 0)
  // ---- his own realm: what he falls back on
  c.veins = 0
  w.map.meta.mines.forEach((m, i) => { const f = w.mineFront(m); if (c.freeVein(i) && hyp(f.x - home.x, f.y - home.y) < 260 && c.field.at(c.field.foe, f.x, f.y) < c.field.at(c.field.own, f.x, f.y) + 1 && !c.over(home, f)) c.veins++ })
  U.expand = p.expand * (0.3 + (c.veins ? 0.15 : 0) + 0.15 * clamp(1 - t / 300, 0, 1) + (mines < theirs ? 0.12 : 0)) * (threat ? 0.5 : 1)

  // ---- the best; the present one kept a while, and while a third of the field army fights; defence at once
  let best = c.posture, bs = -1
  for (const k of POSTURES) { const v = U[k] + (k === c.posture ? p.commit : 0); if (v > bs) { bs = v; best = k } }
  if (best === c.posture || c.asked) return
  let fight = 0, all = 0
  for (const s of c.squads) if (s.role === 'field' || s.role === 'picket') for (const u of c.men(s.units)) { all++; if (c.engaged(u)) fight++ }
  if (!(best === 'defend' && U.defend >= 0.6) && (t - c.postureSince < Math.max(p.strategy * 2, 8) || fight * 3 >= Math.max(all, 1))) return
  c.posture = best; c.postureSince = t
}
