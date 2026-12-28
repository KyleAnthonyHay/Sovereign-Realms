// The commander's realm: what he raises, whom he trains, his engines and his Spy (Recruit, ManageUpgrades, ManageBuilding,
// TryBuild, ManageSiege and ManageSpy of VLEnemyAI.cpp).
import { cos, hyp, sin } from '../../core/det.ts'
import { BUILDINGS, RULES, SINGLE, TROOPS, farmLimit, type BuildingKind, type UnitKind } from '../../core/rules.ts'
import type { Building, Unit } from '../world.ts'
import type { Pt } from './chart.ts'
import type { Commander } from './commander.ts'
import { clamp, share } from './profile.ts'
import { safe } from './watch.ts'

const TAU = 6.283185
const price = (k: BuildingKind) => BUILDINGS[k].levels[0]
const queued = (c: Commander, k: UnitKind) => { let n = 0; for (const b of c.w.buildings) if (b.team === c.team) for (const q of b.queue) if (q === k) n++; return n }
/** his Builders on his castle's land */
export const builders = (c: Commander) => c.w.units.filter((u) => u.team === c.team && !u.dead && u.kind === 'builder' && !u.rider && u.order.t !== 'board' && !(c.home && c.over(c.home, u)))

// ---------------------------------------------------------------- upgrades
/** the Temple when the houses or the store are full; then, with gold to spare, the rest */
export function upgrades(c: Commander) {
  const w = c.w, R = c.realm, home = c.home!, save = c.navy.save.gold
  // (its corners are mended once it is left alone)
  const corner = w.cornerCost(home)
  if (corner && w.time - home.hurtAt > 10 && R.gold >= corner + 100) w.payCorners(home)
  if (!w.canUpgrade(home)) {
    const cost = w.upgradeCost(home)!.gold, saving = save > 0 && R.gold - cost < save && R.goldCap >= save
    if ((R.pop + 3 >= R.popCap || R.gold >= R.goldCap * 0.85) && !saving && R.gold >= cost + 60) w.upgrade(home)
  }
  if (!c.p.upgrades || R.gold < R.goldCap * 0.7 || save > 0 || c.count('mine') < 2) return
  const pressed = c.clock - c.lastFoe < 60 || c.clock - c.raided < 90
  const rank = (b: Building) => (pressed && b.kind === 'tower' ? -1 : b.kind === 'mine' ? 0 : b.kind === 'barracks' || b.kind === 'range' ? 1 : b.kind === 'farm' ? 2 : 3)
  let best: Building | null = null
  for (const b of w.buildings) if (b.team === c.team && b.kind !== 'castle' && !w.canUpgrade(b) && (!best || rank(b) < rank(best) || (rank(b) === rank(best) && b.level < best.level))) best = b
  if (best) w.upgrade(best)
}

// ---------------------------------------------------------------- troops
/** one order at a look: a Builder, an engine, or the kind the army lacks, which waits for its price */
export function recruit(c: Commander) {
  const w = c.w, p = c.p, R = c.realm, home = c.home!
  const crew = builders(c).length + queued(c, 'builder')
  if (crew < Math.min(p.builders, RULES.maxBuilders[R.castleLevel - 1]) && (!crew || (c.count('barracks') > 0 && c.count('range') > 0)) && !w.train(home, 'builder')) return
  let blades = 0, bows = 0, engines = 0
  const tell = (k: UnitKind) => { if (k === 'catapult') engines++; else if (k !== 'spy' && k !== 'builder' && k !== 'horse') TROOPS[k].ranged ? bows++ : blades++ }
  for (const u of w.units) if (u.team === c.team && !u.dead && !u.r.mount) tell(u.kind)
  const m = c.muster(), schools: Building[] = []
  for (const b of w.buildings) {
    if (b.team !== c.team || !b.done || (b.kind !== 'barracks' && b.kind !== 'range' && b.kind !== 'workshop')) continue
    b.queue.forEach(tell); schools.push(b)
    if (!b.rally || hyp(b.rally.x - m.x, b.rally.y - m.y) > 1.5) b.rally = { x: m.x, y: m.y }
  }
  if (!schools.length) return
  const queue = p.queue + (c.ratio < 0.8 && p.adapt > 0 ? 1 : 0), core = blades + bows, S = c.navy.save
  // (saving for a galleon with an army that will do: only what its price leaves. The original asks the same of his gold; his line
  // troops cost none, and with one mine he then trained nobody for minutes on end)
  const poor = S.gold > 0 && core >= 8 && c.ratio >= 0.8 && !c.atHome && c.posture !== 'defend'
  if (poor && R.food < S.food + 100) return
  const E = TROOPS.catapult
  if (core >= 8 && !(poor && R.gold < S.gold + 100) && engines < 1 + (c.count('tower', c.foe) >= 2 ? 1 : 0) + (c.clock > 900 ? 1 : 0) && R.gold >= E.gold + 150 && R.food >= E.food + 100)
    for (const b of schools) if (b.kind === 'workshop' && !b.queue.length && !w.train(b, 'catapult')) return
  const swords = core === 0 || blades / core < c.blades
  for (const k of swords ? (['barracks', 'range'] as const) : (['range', 'barracks'] as const)) {
    let best: Building | null = null
    for (const b of schools) if (b.kind === k && b.queue.length < queue && (!best || b.queue.length < best.queue.length)) best = b
    if (!best) continue
    const third = best.level >= 3 && (k === 'range' ? bows : blades) % 3 === 2
    if (!third || w.train(best, k === 'range' ? 'longbowman' : 'spearman')) w.train(best, k === 'range' ? 'archer' : 'swordsman')
    break
  }
}

/** the engines follow the army that is out; else they wait at the muster */
export function siege(c: Commander) {
  const w = c.w
  if (c.clock < c.siegeAt) return
  c.siegeAt = c.clock + 3
  const us = w.units.filter((u) => u.team === c.team && !u.dead && u.r.siege && !u.rider && !u.ctrl)
  if (!us.length) return
  let goal: Building | null = null
  for (const s of c.squads) { const b = s.task === 'attack' ? w.building(s.target) : null; if (b && (!goal || s.role === 'field')) goal = b }
  if (goal) {
    const id = goal.id, go = us.filter((u) => !(u.order.t === 'attack' && u.order.id === id))
    if (go.length) w.attack(go, id, false, 0, false, { auto: true })
    return
  }
  const m = c.muster(), back = us.filter((u) => c.idle(u) && hyp(u.x - m.x, u.y - m.y) > 25)
  if (back.length) w.move(back, m.x, m.y, false, false, undefined, 1, true, true)
}

/** his one Spy, from place to place about the foe's walls, out of the way of men and towers */
export function spy(c: Commander) {
  const w = c.w, s = w.units.find((u) => u.team === c.team && !u.dead && u.kind === 'spy')
  if (!s && c.p.adapt > 0 && c.army.length >= 6 && !queued(c, 'spy') && !w.canTrain(c.home!, 'spy')) w.train(c.home!, 'spy')
  if (!s || c.clock < c.spyAt || s.rider || s.ctrl) return
  c.spyAt = c.clock + 16 + w.random() * 12
  let to = c.muster()
  if (share(s) >= 0.6) {
    const all = w.buildings.filter((b) => b.team === c.foe), castle = c.theirs, b = castle && (!all.length || w.random() < 0.4) ? castle : all[Math.floor(w.random() * all.length)]
    if (b) {
      const out = clamp(Math.max(w.level(b).range ?? 0, 20.5) * 0.45 + 5, 9, 27), a = w.random() * TAU, h = w.half(b), r = out + Math.max(h.hw, h.hd)
      to = c.snap({ x: b.cx + cos(a) * r, y: b.cy + sin(a) * r })
    }
  }
  if (hyp(s.x - to.x, s.y - to.y) >= 3) w.move([s], to.x, to.y, false, false, undefined, 1, true, true)
}

// ---------------------------------------------------------------- buildings
interface Want { k: BuildingKind; step: boolean; near: Pt | null }
type Spot = { x: number; y: number; yaw: number } | { mine: number } | null
/** a place looked for, a few tries at each step */
export interface Search { list: Want[]; at: number; go: Generator<void, Spot> }
const ORDER: BuildingKind[] = ['farm', 'barracks', 'range', 'farm', 'tower']
const limit = (k: BuildingKind, castle: number) => (k === 'farm' ? farmLimit(castle) : k === 'tower' ? RULES.maxTowers[castle - 1] : k === 'cattower' ? RULES.maxCatTowers : SINGLE.includes(k) ? 1 : 1e9)

export function build(c: Commander) {
  const w = c.w, R = c.realm
  if (c.search || c.clock < c.buildAt) return
  c.buildAt = c.clock + 1
  const home = c.home!, crew = builders(c).length, sites = w.buildings.filter((b) => b.team === c.team && !b.done && !c.over(home, { x: b.hx, y: b.hy })).length
  if (!(crew + queued(c, 'builder')) || sites >= Math.max(1, crew)) return
  const barracks = c.count('barracks'), ranges = c.count('range'), farms = c.count('farm'), mines = c.count('mine'), towers = c.count('tower'), { gold, food, pop, popCap: cap } = R
  if (!mines && broke(c)) return
  while (c.buildStep < ORDER.length && ((ORDER[c.buildStep] === 'barracks' && barracks) || (ORDER[c.buildStep] === 'range' && ranges))) c.buildStep++
  const past = c.buildStep >= ORDER.length, list: Want[] = []
  const want = (k: BuildingKind, step = false, near: Pt | null = null) => {
    // (the farms of the map count toward their limit, its towers do not)
    let n = 0; for (const b of w.buildings) if (b.team === c.team && b.kind === k && w.counts(b)) n++
    if (n >= limit(k, R.castleLevel)) { if (step) c.buildStep++; return }
    if ((c.blocked.get(k) ?? 0) <= c.clock && !list.some((q) => q.k === k)) list.push({ k, step, near })
  }
  // (the original starts from a mine on its first maps. Here nobody has one and the Temple gives no gold: with Farm and Barracks
  // paid the Range could never be, and the whole list would wait for it for ever. So a mine comes before all while he has none)
  if (!mines) want('mine')
  if (!farms && c.buildStep > 0) want('farm')
  if (!barracks && c.buildStep > 0) want('barracks')
  if (!ranges && c.buildStep > 0) want('range')
  if (c.clock - c.raided < 90 && towers < 6 && !w.buildings.some((b) => b.team === c.team && b.kind === 'tower' && hyp(b.cx - c.raidedAt.x, b.cy - c.raidedAt.y) < 22)) want('tower', false, c.raidedAt)
  if (c.foeAttacks >= 2 && !towers && c.clock - c.lastFoe < 120) want('tower')
  if (c.ratio < 0.8 && c.clock > 300 && gold > 250 && barracks && ranges) {
    if (barracks < 2 && c.blades >= 0.5) want('barracks')
    if (ranges < 2) want('range')
    if (barracks < 2) want('barracks')
  }
  const held = c.chart.places[c.contested]
  if (c.posture === 'contest' && held && c.chart.places.some((q) => q.kind === 'vein' && c.freeVein(q.mine) && hyp(q.x - held.x, q.y - held.y) < 40)) want('mine', false, held)
  // (and up to two of them in any quiet posture, for the same reason: where a realm starts with mines, holding the middle of the
  // map leaves it with them; here he would sit on one for the whole battle)
  if (past && c.veins > 0 && (c.posture === 'expand' ? mines < farms + 1 : mines < 2 && c.posture !== 'defend' && c.posture !== 'regroup')) want('mine')
  if (!past) want(ORDER[c.buildStep], true)
  else {
    if (cap < R.ceiling && pop >= cap - 2) want('farm')
    if (food < 200 && gold > 300) want('farm')
    if (farms > mines * 2 + 1 || gold < 150 * 1.25) want('mine')          // (its price went up by a quarter since that 150 was set: at 175 it was never both wanted and paid for)
    if (towers < 1 + Math.floor(mines / 2) + Math.min(c.foeAttacks, 2)) want('tower')
    if (food > 450 && barracks < 2) want('barracks')
    if (food > 450 && ranges < 2) want('range')
    if (!c.count('granary') && food >= R.foodCap * 0.8) want('granary')
    if (!c.count('treasury') && gold >= R.goldCap * 0.8) want('treasury')
    if (!c.count('workshop') && R.castleLevel >= BUILDINGS.workshop.needsCastle! && barracks && ranges && c.clock > 480 && gold > 300) want('workshop')
    if (!c.count('cattower') && towers && R.castleLevel >= (BUILDINGS.cattower.needsCastle ?? 1) && gold > price('cattower').gold + 125) want('cattower')
    want('farm')
    if (gold > 600) { want('mine'); want('tower') }
  }
  if (list.length) next(c, list, 0)
}
/** his last mine lost and no gold for another: nothing would ever come in again. He pulls down what he can best spare for what
 *  comes back of its price (the original's commander sat there for good) */
function broke(c: Commander): boolean {
  const w = c.w, R = c.realm, need = price('mine').gold
  if (R.gold >= need || c.veins <= 0 || c.atHome) return false
  const rank = (b: Building) => (b.kind === 'tower' ? 1 : b.kind === 'farm' ? (c.count('farm') > 1 ? 2 : 9) : b.kind === 'castle' ? 9 : (b.kind === 'barracks' || b.kind === 'range') && c.count(b.kind) < 2 ? (b.kind === 'range' ? 3 : 4) : 0)
  const spare = w.buildings.filter((b) => b.team === c.team && b.done && rank(b) < 9).sort((a, b) => rank(a) - rank(b) || a.level - b.level || a.id - b.id)
  if (R.gold + spare.reduce((s, b) => s + w.works.refund(b).gold, 0) < need) return false
  const b = spare.find((q) => w.works.refund(q).gold > 0)
  if (!b) return false
  w.demolish(b); c.buildAt = c.clock + 5
  return true
}
/** the next of his wants he can pay for: what is wanted most is saved for, nothing else bought meanwhile */
function next(c: Commander, list: Want[], at: number) {
  c.search = null
  const q = list[at], R = c.realm
  if (!q) return
  const L = price(q.k), left = R.gold - L.gold, S = c.navy.save.gold
  if (R.gold < L.gold || R.food < L.food) return
  const urgent = q.step || ((q.k === 'farm' || q.k === 'barracks' || q.k === 'range') && !c.count(q.k)) || (q.k === 'mine' && !c.count('mine'))
  // (a mine, too, while he saves for a galleon: it has paid for itself in two minutes, and he starts without one here)
  if (S > 0 && !urgent && q.k !== 'treasury' && q.k !== 'mine' && left < S) return
  // (with one mine or none he keeps the price of the next in hand, once the first houses stand)
  if (c.buildStep >= ORDER.length && c.count('mine') < 2 && q.k !== 'mine' && !urgent && left < price('mine').gold) return
  if (c.ferry.saves && q.k !== 'mine' && !urgent && left < price('mine').gold) return
  c.search = { list, at, go: look(c, q.k, q.near) }
}
export function runSearch(c: Commander) {
  const s = c.search!, q = s.list[s.at], r = s.go.next()
  if (!r.done) return
  c.search = null
  const w = c.w, spot = r.value, L = price(q.k)
  if (spot) {
    // (the gold went elsewhere while he looked)
    if (c.realm.gold < L.gold || c.realm.food < L.food) return
    let who: Unit[] = []
    if (c.chart.several) {
      const p = 'mine' in spot ? w.mineFront(w.map.meta.mines[spot.mine]) : spot
      who = builders(c).filter((u) => !(u.order.t === 'build' && w.building(u.order.id)?.done === false) && !u.queue.length).sort((a, b) => hyp(a.x - p.x, a.y - p.y) - hyp(b.x - p.x, b.y - p.y) || a.id - b.id).slice(0, 1)
    }
    const b = 'mine' in spot ? w.claim(c.team, spot.mine, who) : w.place(c.team, q.k, spot.x, spot.y, spot.yaw, who)
    if (typeof b !== 'string') { if (q.step) c.buildStep++; c.buildAt = c.clock + c.p.cadence; return }
  }
  if (q.step) c.buildStep++
  c.blocked.set(q.k, c.clock + 25)
  next(c, s.list, s.at + 1)
}

/** rings round a point, a try every six metres: the first spot that will do */
function* near(c: Commander, k: BuildingKind, at: Pt, r: number, most: number): Generator<void, { x: number; y: number; yaw: number } | null> {
  const w = c.w, h = c.home, dx = h ? h.x - at.x : 0, dy = h ? h.y - at.y : 0
  // (its gate toward the Temple, to the quarter turn)
  const yaw = Math.abs(dx) > Math.abs(dy) ? (dx > 0 ? Math.PI / 2 : -Math.PI / 2) : dy > 0 ? Math.PI : 0
  let n = 0
  for (let R = 0; R <= r; R += 6) {
    const m = R ? Math.max(6, Math.floor((TAU * R) / 6)) : 1, a0 = w.random() * TAU
    for (let i = 0; i < m; i++) {
      if (n++ >= most) return null
      if (n % 10 === 0) yield
      const a = a0 + (TAU * i) / m, x = Math.round((at.x + cos(a) * R) * 2) / 2, y = Math.round((at.y + sin(a) * R) * 2) / 2
      if (!w.canPlace(k, x, y, yaw, c.team)) return { x, y, yaw }
    }
  }
  return null
}
/** where such a thing belongs */
function* look(c: Commander, k: BuildingKind, by: Pt | null): Generator<void, Spot> {
  const w = c.w, base = c.home, r = (a: number, b: number) => a + w.random() * (b - a)
  if (!base) return null
  const f = c.forward(), at = (p: Pt, fwd: number, side: number): Pt => ({ x: p.x + f.x * fwd - f.y * side, y: p.y + f.y * fwd + f.x * side })
  if (k === 'mine') {
    let best = -1, bs = -1
    w.map.meta.mines.forEach((m, i) => {
      const p = w.mineFront(m)
      if (!c.freeVein(i) || c.over(base, p)) return
      const d = hyp(p.x - base.x, p.y - base.y), mine = !!by && hyp(p.x - by.x, p.y - by.y) < 40
      if (d > 380 || (!mine && (!safe(c, p) || c.reach(p, 3)))) return
      const s = 1 / (1 + d / 90) + (mine ? 2 : 0) + (c.field.at(c.field.own, p.x, p.y) > c.field.at(c.field.foe, p.x, p.y) ? 0.2 : 0)
      if (s > bs) { bs = s; best = i }
    })
    return best < 0 ? null : { mine: best }
  }
  if (k === 'tower') {
    for (let i = 0; i < 6; i++) {
      let p = at(base, r(20, 36), r(-30, 30))
      if (by && i < 4) p = at(by, 7, r(-7, 7))
      else if (i % 2 && c.foeAttacks > 0) { const all = w.buildings.filter((b) => b.team === c.team && (b.kind === 'mine' || b.kind === 'farm')); if (all.length) { const b = all[Math.floor(w.random() * all.length)]; p = at({ x: b.cx, y: b.cy }, 9, 0) } }
      const s = yield* near(c, k, p, 15, 30)
      if (s && safe(c, s) && !w.buildings.some((b) => b.team === c.team && b.kind === 'tower' && hyp(b.cx - s.x, b.cy - s.y) < 15)) return s
    }
    return null
  }
  const side = () => (w.random() < 0.5 ? -1 : 1) * r(24, 32)
  const p = k === 'farm' ? at(base, -18, r(-25, 25)) : k === 'barracks' || k === 'workshop' || k === 'range' ? at(base, 6, side()) : k === 'cattower' ? at(base, 22, r(-12, 12)) : { x: base.x, y: base.y }
  const s = yield* near(c, k, p, k === 'cattower' ? 30 : 45, 70)
  if (s && safe(c, s)) return s
  // (the sea or a cliff there: to either side of the Temple, then anywhere about it)
  for (let i = 0; i < 3; i++) { const q = yield* near(c, k, i < 2 ? at(base, -6, i ? -30 : 30) : base, i < 2 ? 45 : 75, i < 2 ? 50 : 90); if (q && safe(c, q)) return q }
  return null
}
