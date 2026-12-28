import { test } from 'node:test'
import assert from 'node:assert/strict'
import { loadMap } from './load.ts'
import { World, type Unit } from '../src/sim/world.ts'
import { Orders, sum, type Cmd } from '../src/net/orders.ts'

const map = loadMap()
const start = () => {
  pins = []
  const w = new World(map, { seed: 9 }), o = new Orders(w), c = w.realms[0].castle!, seen: { e: string; t: number }[] = []
  const run = (s: number) => { for (let i = 0; i < Math.round(s * 20); i++) { o.step(); w.step(); for (const p of pins) { const u = p.u; if (u.dead) continue; u.x = u.px = p.x; u.y = u.py = p.y; u.cool = 99; u.swing = -1 } for (const e of w.events) seen.push({ e: e.e, t: w.time }); w.events.length = 0 } }
  for (const q of c.corners) q.down = true      // (its archers would shoot at the marks)
  const x = c.hx + Math.sin(c.yaw) * 30, y = c.hy - Math.cos(c.yaw) * 30
  const hand = (u: Unit, more: Partial<Extract<Cmd, { c: 'hero' }>> = {}) => o.apply(0, 1, { c: 'hero', id: u.id, x: 0, y: 0, r: 0, h: 0, a: 0, ...more })
  const click = (u: Unit, more = {}) => { hand(u, { h: 1, ...more }); run(0.05); hand(u, more) }
  return { w, o, run, x, y, hand, click, seen, times: (e: string) => seen.filter((q) => q.e === e).map((q) => q.t) }
}
/** marks that stand where they are, whatever strikes them */
let pins: { u: Unit; x: number; y: number }[] = []
const still = (u: Unit) => { u.cool = 99; pins.push({ u, x: u.x, y: u.y }) }

test('the sword: the first click draws it, one press is one cut, clicks chain through the three cuts, at rest it goes back', () => {
  const { w, run, x, y, hand, click, seen, times } = start(), k = w.spawn('king', 0, x, y)
  hand(k); run(0.1); hand(k, { h: 1 }); run(0.3); assert.equal(times('swing').length, 0, 'still coming out of the scabbard')
  run(2); assert.equal(times('swing').length, 1, 'held down it cuts once'); assert.equal(k.hand!.cut, 0)
  hand(k); run(0.5); seen.length = 0
  click(k); run(0.1); click(k); run(0.3); click(k); run(1.2)
  const t = times('swing'); assert.equal(t.length, 3); assert.equal(k.hand!.cut, 2, 'the third is the rising cut')
  assert.ok(Math.abs(t[1] - t[0] - 0.4) < 0.051 && Math.abs(t[2] - t[1] - 0.4) < 0.051, `they follow at the chain points: ${t}`)
  click(k); run(0.7); assert.equal(k.hand!.cut, 0, 'and after the third the first again'); run(0.8); click(k); assert.equal(k.hand!.cut, 0, 'out of the stance: the first')
  run(1.6); assert.ok(k.hand!.out); run(4.5); assert.ok(!k.hand!.out && k.hand!.drawn === 0, 'back in the scabbard')
  // F
  assert.equal(w.over, -1)
})
test('a blow strikes one foe, the nearest before him, and he faces it for a while', () => {
  const { w, o, run, x, y, hand, click } = start(), k = w.spawn('king', 0, x, y), a = w.spawn('swordsman', 1, x + 1.4, y), b = w.spawn('swordsman', 1, x + 1.6, y + 1), c = w.spawn('swordsman', 1, x - 1.5, y)
  for (const u of [a, b, c]) still(u)
  hand(k); run(0.1); o.apply(0, 1, { c: 'draw', id: k.id }); run(0.6); assert.equal(k.hand!.drawn, 1, 'F draws it')
  k.yaw = Math.PI / 2; click(k); run(0.35)
  assert.equal([a, b, c].filter((u) => u.hp < u.r.hp).length, 1, 'one foe'); assert.ok(a.hp < a.r.hp); assert.ok(Math.abs(k.yaw) < 0.05)
  hand(k, { x: 0, y: 1 }); run(0.5); assert.ok(Math.abs(k.yaw) < 0.05, 'he goes sideways, his face to the foe'); run(1.5); assert.ok(k.yaw > 1.2, 'and then his own way')
  hand(k, { x: 1, y: 0, e: 1, a: 1.5 }); run(0.5); assert.ok(Math.abs(k.yaw - 1.5) < 0.05, 'through his own eyes always where he looks')
})
test('a free arrow flies to the point aimed at and strikes what it meets', () => {
  const { w, run, x, y, hand } = start(), j = w.spawn('jonathan', 0, x, y), near = w.spawn('swordsman', 1, x + 9, y), far = w.spawn('swordsman', 1, x + 20, y + 3)
  still(near); still(far); hand(j); run(0.1)
  const struck: number[] = [], hurt = w.hurt.bind(w); w.hurt = (u, d, by, from, s) => { if (from === j.id) struck.push(u.id); hurt(u, d, by, from, s) }      // (the castle shoots at them too)
  const shoot = (p: [number, number, number]) => { near.hp = far.hp = 280; hand(j, { b: 1, p }); run(1.1); hand(j, { p }); run(0.6) }
  shoot([x + 20, y + 3, far.z + 1]); assert.deepEqual(struck, [far.id], 'past the one, into the other')
  shoot([x + 20, y, near.z + 1]); assert.deepEqual(struck, [far.id, near.id], 'the man in the way takes it')
  shoot([x + 30, y - 12, j.z + 40]); run(7); assert.equal(w.shots.filter((s) => s.free).length, 0, 'every arrow comes down'); assert.equal(struck.length, 2)
})
test('a drawn bow is let down for commanding, and two hosts agree on it all', () => {
  const one = () => { const { w, o, run, x, y, hand, click, times } = start(), j = w.spawn('jonathan', 0, x, y), k = w.spawn('king', 0, x + 3, y); hand(j); run(0.1); hand(j, { b: 1, p: [x + 20, y, j.z + 1] }); run(1.2); o.apply(0, 1, { c: 'lower', id: j.id }); hand(j); run(0.5); assert.equal(times('bow').length, 0); hand(k); run(0.1); click(k); run(0.9); click(k); run(0.5); return sum(w) }
  assert.equal(one(), one())
})
