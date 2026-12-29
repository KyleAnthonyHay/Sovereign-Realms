// The enemy commander: each of his systems does what it is for, at every difficulty, and the same in every browser.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { hyp } from '../src/core/det.ts'
import { NavGrid } from '../src/core/nav.ts'
import { type Difficulty, type UnitKind } from '../src/core/rules.ts'
import { sum } from '../src/net/orders.ts'
import { Commander } from '../src/sim/ai.ts'
import { launch } from '../src/sim/ai/attack.ts'
import type { Place, Pt } from '../src/sim/ai/chart.ts'
import { middle } from '../src/sim/ai/commander.ts'
import { World, type Unit } from '../src/sim/world.ts'
import { loadMap } from './load.ts'

const map = loadMap()
const start = (level: Difficulty, seed = 5, both = false, level0: Difficulty = level) => {
  const w = new World(map, { difficulty: level, seed, heroes: [false, false] }), c = new Commander(w, 1, level), o = both ? new Commander(w, 0, level0) : null
  const step = () => { w.step(); o?.step(0.05); c.step(0.05); w.events.length = 0 }
  const run = (s: number, each?: () => boolean | void) => { for (let i = 0; i < s * 20 && w.over < 0; i++) { step(); if (each?.()) return true } return false }
  const men = (k?: UnitKind, team = 1) => w.units.filter((u) => u.team === team && !u.dead && (!k || u.kind === k))
  const raise = (k: UnitKind, n: number, at: Pt, team = 1) => { const out: Unit[] = []; for (let i = 0; i < n; i++) { const p = c.chart.snap({ x: at.x + (i % 5) * 1.6 - 3.2, y: at.y + ((i / 5) | 0) * 1.6 }, 12); out.push(w.spawn(k, team, p.x, p.y)) } return out }
  return { w, c, o, step, run, men, raise }
}
/** no man in two squads, none but the living and his own */
const sound = (c: Commander) => {
  const has = new Set<number>()
  for (const s of c.squads) for (const id of s.units) { assert.ok(!has.has(id), `${id} serves in two squads`); has.add(id); const u = c.w.units.find((q) => q.id === id); if (u) { assert.equal(u.team, c.team); assert.notEqual(u.kind, 'builder') } }
}

test('two commanders at war: they build, expand, change their plans, attack, raid, fall back; no man serves twice', () => {
  const plans = new Set<string>(), roles = new Set<string>(); let told = 0, most = 0, n = 0
  const war = (seed: number) => { const g = start(1, seed, true, 2); g.run(24 * 60, () => {
    if (++n % 20 === 0) { for (const c of [g.o!, g.c]) { sound(c); plans.add(c.posture); for (const s of c.squads) if (s.units.length) roles.add(s.role); if (c.attacking) told++; most = Math.max(most, c.army.length) } }
  }); return g }
  const g = war(7)
  // (not every battle brings every plan: another one then)
  if (!plans.has('defend') || !roles.has('raid')) war(6)
  for (const p of ['expand', 'attack', 'regroup']) assert.ok(plans.has(p), `never ${p}: ${[...plans]}`)
  assert.ok(plans.has('contest') || plans.has('harass'), `${[...plans]}`); assert.ok(plans.has('defend'), `${[...plans]}`)
  for (const r of ['field', 'patrol', 'guard', 'raid']) assert.ok(roles.has(r), `no ${r}: ${[...roles]}`)
  const d = [g.o!.did, g.c.did], all = (k: keyof typeof d[0]) => d[0][k] + d[1][k]
  assert.ok(d[0].attacks >= 2 && d[1].attacks >= 2, JSON.stringify(d)); assert.ok(all('raids') >= 1 && all('ended') >= 2 && all('focus') > 10 && all('kites') > 0 && all('pulled') > 0, JSON.stringify(d))
  assert.ok(told > 30); assert.ok(most >= 20, `${most}`); assert.equal(d[0].crossings + d[1].crossings, 0)
  for (const t of [0, 1]) if (g.w.over < 0) for (const k of ['barracks', 'range', 'farm'] as const) assert.ok(g.w.buildings.some((b) => b.team === t && b.kind === k), `${t} has no ${k}`)
  assert.ok(g.w.realms[0].dealt + g.w.realms[1].dealt > 1500 && g.w.realms[0].lost > 10 && g.w.realms[1].lost > 10)
})

test('the same battle in two browsers, whoever commands', () => {
  const a = start(2, 9, true, 1), b = start(2, 9, true, 1)
  for (let m = 0; m < 14; m++) { a.run(30); b.run(30); assert.equal(sum(a.w), sum(b.w), `at ${m / 2} min`) }
})

// (a foe never seen counts for half as many as he has himself: with a first wave of 8 the odds are bad for Normal till all of them go
// at 25:00, as in the original; Hard needs less, Easy goes when its houses are full)
test('at each difficulty he makes an army and strikes even one who sits still and is never seen', () => {
  const at = ([0, 1, 2] as const).map((d) => { const g = start(d, 5); assert.ok(g.run(28 * 60, () => g.c.did.attacks > 0), `${d}: no attack in 28 minutes`); assert.ok(g.c.attacking); const f = g.c.squad('field')!; assert.ok(f.units.length >= 4 && f.target > 0); return g.w.time / 60 })
  assert.ok(at[0] > 7 && at[0] > at[2] && at[2] > 2.4 && at[2] < 12, at.map((t) => t.toFixed(1)).join())
})

test('till then the field army holds his end of the crossing, a patrol walks its round, a guard stands by the Temple', () => {
  const g = start(2); g.run(60)
  const f = g.c.squad('field')!, p = g.c.squad('patrol')!, q = g.c.squad('guard')!
  assert.equal(f.task, 'hold'); assert.ok(f.units.length >= 3); const o = g.c.outpost(), at = middle(g.c.men(f.units)); assert.ok(hyp(at.x - o.x, at.y - o.y) < 45, `${hyp(at.x - o.x, at.y - o.y)} m off`)
  assert.ok(hyp(at.x - g.c.home!.x, at.y - g.c.home!.y) > 40)
  assert.equal(p.task, 'patrol'); const a = middle(g.c.men(p.units)); g.run(15); const b = middle(g.c.men(p.units)); assert.ok(hyp(a.x - b.x, a.y - b.y) > 5)
  assert.equal(q.task, 'guard'); assert.ok(g.c.men(q.units).every((u) => g.w.command.guarding(u) > 0))
  assert.ok(!g.c.attacking)
})

test('he knows only what his side has seen', () => {
  const a = start(1), b = start(1), far = { x: a.c.theirs!.x, y: a.c.theirs!.y }
  a.run(20); b.run(20); b.raise('swordsman', 30, far, 0); a.run(30); b.run(30)
  assert.equal(b.c.seen.size, 0); assert.equal(a.c.estimate, b.c.estimate); assert.equal(a.c.posture, b.c.posture)
  // (a few before his gate are seen, and remembered for a while when they have gone)
  const s = b.raise('swordsman', 3, b.c.muster(), 0); b.run(3); assert.ok(b.c.seen.size >= 3); for (const u of s) { u.x = u.px = far.x; u.y = u.py = far.y }
})

test('foes at his Temple call all of his to the defence, an attack too; once they are gone he goes on', () => {
  const g = start(1); g.run(90); g.raise('swordsman', 14, g.c.outpost()); g.run(3)
  const m = g.c.muster(), foes = g.raise('swordsman', 9, { x: m.x, y: m.y }, 0)
  assert.ok(g.run(8, () => g.c.posture === 'defend' && g.c.squad('field')?.task === 'defend'), `${g.c.posture} ${g.c.squad('field')?.task}`)
  g.run(45); assert.ok(foes.filter((u) => u.dead).length >= 6, `${foes.filter((u) => u.dead).length} fell`)
  for (const u of foes) if (!u.dead) g.w.dismiss(u)
  assert.ok(g.run(60, () => g.c.posture !== 'defend' && g.c.squad('field')?.task !== 'defend'))
})

test('an attack that meets too many turns back before it is wiped out, and waits before the next', () => {
  const g = start(1); g.run(60); const p = g.c.outpost(); g.raise('swordsman', 24, p); g.run(2)
  let f = g.c.squad('field')!; g.c.nextWave = 0; g.c.waves = 6          // (its size grows by the waves before it)
  assert.ok(g.run(60, () => g.c.posture === 'attack' || g.c.attacking), g.c.posture); assert.ok(g.run(40, () => g.c.attacking), `${g.c.squad('field')?.task}`)
  f = g.c.squad('field')!; const n = f.units.length, was = g.c.did.ended; assert.ok(n >= 8)
  g.run(8); const at = middle(g.c.men(f.units)); g.raise('swordsman', 60, at, 0)
  assert.ok(g.run(60, () => g.c.did.ended > was)); assert.ok(!g.c.attacking); assert.ok(g.c.nextWave > g.c.clock + 30, `${g.c.nextWave - g.c.clock}`)
  assert.ok(g.c.ends.outmatched || g.c.ends['wiped out'], JSON.stringify(g.c.ends))
})

test('a farm with hardly a guard is raided, by a few', () => {
  const g = start(2); g.run(60); g.raise('swordsman', 10, g.c.outpost()); g.c.nextRaid = 0; g.c.nextWave = 1e6
  const h = g.c.home!, t = g.c.theirs!, p = g.c.chart.snap({ x: t.x + (h.x - t.x) * 0.42, y: t.y + (h.y - t.y) * 0.42 }), lone = g.w.addBuilding('farm', 0, p.x, p.y, 0, true)
  assert.ok(g.run(120, () => g.c.did.raids > 0)); const r = g.c.squad('raid')!; assert.ok(r.units.length >= 4 && r.units.length <= 5); assert.ok(g.c.attacking); assert.equal(r.target, lone.id)
})

test('the badly hurt leave the fight and guard the Temple; bows take the same foe', () => {
  const g = start(2); g.run(30); const p = g.c.outpost(), us = g.raise('swordsman', 6, p), bows = g.raise('archer', 5, { x: p.x, y: p.y + 4 }); g.run(4)
  g.raise('swordsman', 6, { x: p.x + 2, y: p.y - 14 }, 0); g.run(4); const u = us.find((q) => !q.dead)!; u.hp = u.r.hp * 0.12; u.struckAt = g.w.time
  assert.ok(g.run(3, () => g.c.did.pulled > 0)); assert.ok(u.dead || g.c.squad('guard')!.units.includes(u.id)); g.run(4); assert.ok(g.c.did.focus > 0, 'no focus fire'); assert.ok(bows.length === 5)
})

test('the towers the map gave are not of his number; his realm has no king to wait for', () => {
  const w = new World(map, { difficulty: 1, seed: 3, heroes: [true, false] }), c = new Commander(w, 1), R = w.realms[1]
  const n = w.buildings.filter((b) => b.team === 1 && b.kind === 'tower').length; assert.ok(n > 0); assert.equal(w.counts(w.buildings.find((b) => b.team === 1 && b.kind === 'tower')!), false)
  for (let i = 0; i < 20 * 400; i++) { w.step(); c.step(0.05); w.events.length = 0 }
  assert.ok(!w.units.some((u) => u.team === 1 && (u.kind === 'king' || u.kind === 'jonathan' || u.r.mount))); assert.equal(w.units.filter((u) => u.team === 0 && u.kind === 'king').length, 1); assert.ok(R.castle)
})

test('without a mine and without the gold for one he pulls towers down for it', () => {
  const g = start(1); g.run(300); const R = g.w.realms[1]
  for (const b of [...g.w.buildings]) if (b.team === 1 && b.kind === 'mine') g.w.demolish(b)
  R.gold = 120; const towers = () => g.w.buildings.filter((b) => b.team === 1 && b.kind === 'tower').length, was = towers()
  assert.ok(g.run(400, () => { R.gold = Math.min(R.gold, 400); return g.w.buildings.some((b) => b.team === 1 && b.kind === 'mine') }) && towers() < was, `gold ${R.gold | 0}, towers ${was} -> ${towers()}`)
})

test('his first steps: a mine, the Barracks, the Range; the scout boat and a galleon wait for none of them', () => {
  const g = start(2), order: string[] = [], was = new Set(g.w.buildings.map((b) => b.id))
  g.run(260, () => { for (const b of g.w.buildings) if (b.team === 1 && !was.has(b.id)) { was.add(b.id); order.push(b.kind) } })
  assert.deepEqual(order.slice(0, 3), ['mine', 'barracks', 'range'])
})

test('while he saves for a galleon, with eight men who are not outnumbered, he trains nobody and builds only what must be', () => {
  const g = start(1); g.run(200); g.raise('swordsman', 8, g.c.outpost()); const R = g.w.realms[1], b = g.w.buildings.filter((q) => q.team === 1).length
  const save = { gold: 500, food: 300 }; Object.defineProperty(g.c.navy, 'save', { get: () => save, set() {} })
  for (const q of g.w.buildings) q.queue.length = 0
  R.gold = 420; R.food = 500; g.run(2); for (const q of g.w.buildings) q.queue.length = 0; const n = g.c.army.length
  g.run(20, () => { R.gold = 420; R.food = 500 }); assert.ok(g.c.army.length <= n && g.w.buildings.every((q) => q.team !== 1 || !q.queue.some((k) => k !== 'builder' && k !== 'spy')), 'trains'); assert.ok(g.w.buildings.filter((q) => q.team === 1).length <= b + 1)
  save.gold = 0; g.run(20); assert.ok(g.w.buildings.some((q) => q.team === 1 && q.queue.length) || g.c.army.length > n)
})

test('no wave is larger than its size: those over it wait in reserve', () => {
  const g = start(2); g.run(60); g.raise('swordsman', 26, g.c.outpost()); g.c.waves = 2; g.c.nextWave = 0
  const size = g.c.p.cap + 2 * g.c.p.grow
  assert.ok(g.run(120, () => g.c.did.attacks > 0), g.c.posture); assert.equal(g.c.squad('field')!.units.length, size); assert.ok(g.c.squad('reserve')!.units.length > 0)
})

test('hard: a second body goes round by a side bridge, and the main one leaves so that both arrive together', () => {
  const g = start(2); g.run(20); const h = g.c.home!, f = g.c.theirs!, C = g.c.chart
  // (no land of today has one: a way round the middle, some way off the line between the Temples)
  const mx = (h.x + f.x) / 2, my = (h.y + f.y) / 2, spot = C.places.filter((q) => q.kind !== 'crossing').map((q) => ({ x: q.x, y: q.y })).sort((a, b) => hyp(a.x - mx, a.y - my) - hyp(b.x - mx, b.y - my))[0]
  const near = C.snap({ x: spot.x, y: spot.y - 8 }, 20), other = C.snap({ x: spot.x, y: spot.y + 8 }, 20)
  C.places.push({ kind: 'flank', x: spot.x, y: spot.y, value: 0.3, along: 0.5, off: 100, end: [other, near], mine: -1 } as Place)
  g.raise('swordsman', 20, g.c.outpost()); g.run(3); g.c.nextWave = 1e6
  let went = false
  for (let i = 0; i < 40 && !went; i++) { g.run(0.6); const s = g.c.squad('field')!; if (s.task !== 'hold' && s.task !== 'idle') continue; went = launch(g.c, s) }
  assert.ok(went, 'it never set out'); const r = g.c.squad('flank')
  assert.ok(r && r.units.length >= 3 && r.via.length >= 1, 'no flank'); const m = g.c.squad('field')!; assert.ok(m.departs > g.c.clock && m.task !== 'attack'); assert.ok(g.c.attacking)
  assert.ok(g.run(60, () => g.c.squad('field')?.task === 'attack' || g.c.posture === 'regroup' || g.c.posture === 'defend'))
})

test('on a map of two lands his attacks go over by ship; on one land the ferry lies idle', () => {
  const one = start(1); one.run(30); assert.equal(one.c.chart.several, false); assert.equal(one.c.ferry.stage, 'idle'); assert.equal(one.w.shores.size, 1); assert.equal(one.w.lands[0], one.w.lands[1])
  // a trench right across the land, in the ground from the start
  const build = NavGrid.build, cut = -20
  NavGrid.build = (m, ...more) => {
    const g = build.call(NavGrid, m, ...more), n = g.n
    for (let j = 0; j < n; j++) if (Math.abs(j + 0.5 - g.half - cut) <= 3) for (let i = 0; i < n; i++) {
      const k = j * n + i; g.open[k] = 0
      const step = [1, n, -1, -n, n + 1, n - 1, -n - 1, -n + 1]
      step.forEach((o, b) => { const q = k + o, back = b < 4 ? (b + 2) & 3 : 4 + ((b - 2) & 3); if (q >= 0 && q < n * n) { g.conn[q] &= ~(1 << back); if (b < 4) g.hop[q] &= ~(0x11 << back) } })
      g.conn[k] = 0; g.hop[k] = 0
    }
    ;(g as unknown as { regions(): void }).regions(); return g
  }
  try {
    const g = start(1); assert.ok(g.c.chart.several); assert.ok(!g.w.joined(g.w.lands[0], g.w.lands[1]))
    assert.ok(g.run(13 * 60, () => g.c.ferry.trips > 0), `${g.c.ferry.stage}`); assert.ok(g.c.did.crossings > 0); assert.equal(g.c.did.attacks, 0)
    assert.ok(g.c.ferry.ashore.length >= 4 || g.w.realms[1].dealt > 500, `${g.c.ferry.ashore.length} ashore`)
    for (const u of g.c.men(g.c.ferry.ashore)) assert.ok(g.c.over(g.c.home!, u))
  } finally { NavGrid.build = build }
})
