import { test } from 'node:test'
import assert from 'node:assert/strict'
import { loadMap } from './load.ts'
import { World, type Event, type Unit } from '../src/sim/world.ts'
import { Orders, sum, type Cmd } from '../src/net/orders.ts'
import { dummiesOf } from '../src/sim/dummies.ts'
import { BUILDINGS } from '../src/core/rules.ts'

/** a finished Barracks with its yard, laid where the map has room */
const yard = () => {
  const w = new World(loadMap(), { seed: 4 }), q = new Orders(w), c = w.realms[0].castle!, R = w.realms[0]; R.goldCap = R.foodCap = 1e5; R.gold = R.food = 1e4
  let b = null as (typeof w.buildings)[0] | null
  for (let r = 24; r < 70 && !b; r += 4) for (let a = 0; a < 24 && !b; a++) { const n = w.buildings.length; w.place(0, 'barracks', c.cx + Math.cos(a / 3.82) * r, c.cy + Math.sin(a / 3.82) * r, 0, []); if (w.buildings.length > n) b = w.buildings[n] }
  assert.ok(b, 'room for a Barracks'); b!.built = 1; b!.done = true; b!.hp = BUILDINGS.barracks.levels[0].hp; b!.model = 'SM_BarracksYard'
  w.step(); const seen: Event[] = [], run = (s: number) => { for (let i = 0; i < s * 20; i++) { q.step(); w.step(); seen.push(...w.events); w.events.length = 0 } }
  for (const u of w.units) u.stance = 'hold'
  return { w, q, b: b!, seen, run, at: dummiesOf(b!), act: (m: Cmd, t = 0) => q.apply(t, t + 1, m) }
}
const near = (w: World, k: Unit['kind'], t: number, x: number, y: number) => { const c = w.nav.near(x, y, w.region); return w.spawn(k, t, w.nav.cx(c), w.nav.cy(c)) }

test('fighters sent at a practice dummy strike it on and on, each from a place of his own, until told otherwise', () => {
  const { w, b, seen, run, at, act } = yard(); assert.ok(at.length >= 2)
  const us = [0, 1, 2].map((i) => near(w, 'swordsman', 0, at[0] + 9 + i, at[1] + 9)), hp = b.hp
  act({ c: 'dummy', u: us.map((u) => u.id), b: b.id, i: 0 }); run(12)
  const blows = seen.filter((e) => e.e === 'blow'); assert.ok(blows.length >= 12, `${blows.length} blows`); for (const u of us) assert.ok(blows.some((e) => 'id' in e && e.id === u.id))
  for (const u of us) { assert.ok(Math.hypot(u.x - at[0], u.y - at[1]) <= u.r.reach + 0.01); for (const v of us) if (u !== v) assert.ok(Math.hypot(u.x - v.x, u.y - v.y) > 0.6) }
  assert.equal(b.hp, hp); const n = seen.length; run(6); assert.ok(seen.slice(n).some((e) => e.e === 'blow'), 'on and on')
  act({ c: 'stop', u: us.map((u) => u.id) }); run(1); const k = seen.length; run(3); assert.ok(!seen.slice(k).some((e) => e.e === 'blow'))
})
test('bows shoot at it from their reach and their arrows stick in it; an engine throws at it; anyone may, but no Builder', () => {
  const { w, b, seen, run, at, act } = yard()
  const a = near(w, 'archer', 1, at[0] - 14, at[1] - 14), c = near(w, 'catapult', 0, at[0] - 20, at[1] - 20), m = near(w, 'builder', 0, at[0] + 8, at[1])
  act({ c: 'dummy', u: [a.id], b: b.id, i: 0 }, 1); act({ c: 'dummy', u: [c.id, m.id], b: b.id, i: 0 }); assert.equal(m.order.t, 'idle')
  a.hp = 1e6; a.r = { ...a.r, hp: 1e6 }; run(20)
  assert.ok(seen.some((e) => e.e === 'arrowWood' && e.kind === 'dummy'), 'an arrow in it'); assert.ok(seen.some((e) => e.e === 'boom'), 'a stone by it')
  // the yard goes, and with it the target
  w.hurtBuilding(b, 1e9, 1, 0); run(1); assert.equal(a.order.t, 'idle'); assert.equal(c.order.t, 'idle')
})
test('nonsense is refused, and two worlds agree', () => {
  const g = [yard(), yard()]
  for (const q of g) { const u = near(q.w, 'swordsman', 0, q.at[0] + 6, q.at[1]); for (const i of [-1, 99, 0.5, NaN]) q.act({ c: 'dummy', u: [u.id], b: q.b.id, i }); assert.equal(u.order.t, 'idle'); q.act({ c: 'dummy', u: [u.id], b: q.b.id, i: 1 }); assert.equal(u.order.t, 'dummy'); q.run(8) }
  assert.equal(sum(g[0].w), sum(g[1].w))
})
