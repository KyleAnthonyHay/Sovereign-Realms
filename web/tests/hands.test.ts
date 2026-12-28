import { test } from 'node:test'
import assert from 'node:assert/strict'
import { loadMap } from './load.ts'
import { World, type Unit } from '../src/sim/world.ts'
import { Orders } from '../src/net/orders.ts'

const map = loadMap()
const start = (opt = {}) => {
  const w = new World(map, { seed: 5, ...opt }), o = new Orders(w), c = w.realms[0].castle!, seen: string[] = []
  // (nobody else about: friends would come to help)
  for (const u of w.units) w.dismiss(u)
  for (const b of [...w.buildings]) if (b.kind === 'tower') w.hurtBuilding(b, 1e6, 0, 0)
  const run = (s: number) => { for (let i = 0; i < Math.round(s * 20); i++) { o.step(); w.step(); for (const e of w.events) seen.push(e.e); w.events.length = 0 } }
  const x = c.hx + Math.sin(c.yaw) * 30, y = c.hy - Math.cos(c.yaw) * 30
  const hold = (u: Unit, h: 0 | 1, b: 0 | 1, more = {}) => o.apply(0, 1, { c: 'hero', id: u.id, x: 0, y: 0, r: 0, h, a: 0, b, d: 14, ...more })
  return { w, o, run, x, y, hold, seen, shots: () => seen.filter((e) => e === 'bow').length }
}

test('Jonathan in hand: held he keeps it drawn, let go he looses, early he finishes the draw, locked he waits', () => {
  const { w, run, x, y, hold, shots } = start(), j = w.spawn('jonathan', 0, x, y), foe = w.spawn('builder', 1, x + 14, y)
  hold(j, 0, 0); run(0.05); hold(j, 0, 1); run(3)
  assert.equal(shots(), 0, 'nothing flies while the button is down')
  hold(j, 0, 0); run(0.8); assert.equal(shots(), 1); assert.ok(foe.hp < foe.r.hp || foe.dead, 'and it strikes the man in line')
  hold(j, 0, 1); run(0.2); hold(j, 0, 0); run(0.3); assert.equal(shots(), 1, 'let go early: not yet'); run(0.8); assert.equal(shots(), 2, 'but as soon as it is drawn')
  hold(j, 0, 1); run(1); hold(j, 1, 1); run(0.1); hold(j, 0, 0); run(2); assert.equal(shots(), 2, 'locked'); hold(j, 0, 1); run(0.3); assert.equal(shots(), 3, 'the next press looses'); run(2); assert.equal(shots(), 3, 'and draws nothing more')
})
test('a blow with the bow, and the Spy: a tap finishes the draw, let go as the string moves it leaves at once and weaker, nothing by the left button', () => {
  const { w, run, x, y, hold, shots } = start(), j = w.spawn('jonathan', 0, x, y), foe = w.spawn('swordsman', 1, x + 1.6, y)
  hold(j, 0, 0); run(0.05); hold(j, 1, 0); run(0.35); assert.equal(Math.round(foe.r.hp - foe.hp), 10); assert.equal(shots(), 0)
  const b = start(), s = b.w.spawn('spy', 0, b.x, b.y)
  b.hold(s, 1, 0); b.run(1); assert.equal(b.shots(), 0); b.hold(s, 0, 0); b.run(0.1); b.hold(s, 0, 1); b.run(0.7); b.hold(s, 0, 0); b.run(0.1); assert.equal(b.shots(), 1, 'it leaves at once'); assert.ok(s.hand!.pull < 0.9 && s.hand!.pull > 0.4)
  b.run(1); b.hold(s, 0, 1); b.run(0.2); b.hold(s, 0, 0); b.run(0.3); assert.equal(b.shots(), 1, 'a tap: the draw is finished'); b.run(0.5); assert.equal(b.shots(), 2); assert.equal(s.hand!.pull, 1)
})
test('the Spy goes up a tree by pairs of jumps, stands in its crown, and falls when he walks off it', () => {
  const p = start(), trees = new Float32Array([p.x + 0.5, p.y, 0.6]), q = start({ trees, crowns: new Float32Array([7, 2.2]) }), s = q.w.spawn('spy', 0, q.x, q.y)
  q.hold(s, 0, 0); q.run(0.1); q.o.apply(0, 1, { c: 'jump', id: s.id }); q.run(0.2); q.o.apply(0, 1, { c: 'jump', id: s.id }); q.run(0.4); assert.ok(s.vz > 0 && s.jump > 2 && s.jump < 4.5, 'one pair does not take him all the way')
  for (let i = 0; i < 2; i++) { q.o.apply(0, 1, { c: 'jump', id: s.id }); q.run(0.1) } q.run(3)
  assert.ok(s.jump > 4, `up at ${s.jump.toFixed(1)} m`); assert.equal(s.vz, 0)
  q.hold(s, 0, 0, { x: 1, y: 0, r: 1 }); q.run(2.5); assert.equal(s.jump, 0)
})
