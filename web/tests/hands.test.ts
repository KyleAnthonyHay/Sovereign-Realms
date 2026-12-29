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

test('command mode releases a held draw, cancels a lock, and the menu cancels a second shot', () => {
  const { w, o, run, x, y, hold, shots } = start(), j = w.spawn('jonathan', 0, x, y)
  const lower = (locked?: 1) => o.apply(0, 1, { c: 'lower', id: j.id, locked })
  hold(j, 0, 0); run(0.1); hold(j, 0, 1); run(1); lower(1); hold(j, 0, 0); run(0.05)
  assert.equal(shots(), 1)
  hold(j, 0, 1); run(0.05); lower(); hold(j, 0, 0); run(1); assert.equal(shots(), 1)
  hold(j, 0, 1); run(1); hold(j, 1, 1); run(0.05); assert.equal(j.bow, 3)
  lower(1); hold(j, 0, 0); run(1); assert.equal(shots(), 1)
  hold(j, 0, 1); run(1); o.drop(1); assert.equal(j.bow, 0); assert.equal(j.swing, -1)
})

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
test('the bow in hand: a press while the arrow leaves is the next shot; a blow turns nobody; he faces his mark before he looses; a weak arrow flies slower and higher', () => {
  const { w, run, x, y, hold, shots } = start(), j = w.spawn('jonathan', 0, x, y)
  hold(j, 0, 0); run(0.05); hold(j, 0, 1); run(1); hold(j, 0, 0); run(0.1); assert.equal(shots(), 1)
  hold(j, 0, 1); run(0.05); hold(j, 0, 0); run(1.3); assert.equal(shots(), 2, 'a tap in the loose'); run(2); assert.equal(shots(), 2)
  // (drawn towards the east, let go as he is turned about: the arrow leaves once he has come round)
  hold(j, 0, 1); run(1); hold(j, 0, 0, { a: 3, p: [j.x - 20, j.y, j.z + 1] }); run(0.1); assert.equal(shots(), 2); run(0.35); assert.equal(shots(), 3); assert.ok(Math.abs(Math.cos(j.yaw) + 1) < 0.02)
  run(1); const was = j.yaw; hold(j, 1, 0, { a: 0 }); run(0.3); assert.equal(j.yaw, was)
  const fly = (kind: 'spy' | 'archer', s: number) => { const g = start(), u = g.w.spawn(kind, 0, g.x, g.y), at = [g.x + 25, g.y, 40]; g.hold(u, 0, 0, { p: at }); g.run(0.1); g.hold(u, 0, 1, { p: at }); g.run(s); g.hold(u, 0, 0, { p: at }); for (let i = 0; i < 40 && !g.w.shots.length; i++) { g.o.step(); g.w.step() } return g.w.shots[0] }
  const full = fly('spy', 1.2), weak = fly('spy', 0.65); assert.ok(weak.dmg < full.dmg * 0.8 && weak.T > full.T * 1.2); const k = weak.T / full.T; assert.ok(Math.abs(weak.arc / full.arc - k * k) < 0.05 * k * k, `${weak.arc} ${full.arc} ${k}`)
})
test('an arrow at the ground comes down within three tenths of a degree of the crosshair', () => {
  const g = start(), u = g.w.spawn('jonathan', 0, g.x, g.y), n = g.w.map
  let px = 0, py = 0; for (let a = 0; a < 6.28 && !px; a += 0.2) { const X = g.x + Math.cos(a) * 20, Y = g.y + Math.sin(a) * 20; if (Math.abs(n.stand(X, Y) - u.z) < 0.4 && !g.w.buildings.some((b) => g.w.gapTo(b, X, Y) < 3)) { px = X; py = Y } }
  const p = [px, py, n.stand(px, py)]; g.hold(u, 0, 0); g.run(0.1)
  for (let i = 0; i < 12; i++) { g.hold(u, 0, 1, { p, a: 0 }); g.run(1.2); g.hold(u, 0, 0, { p }); for (let k = 0; k < 40 && !g.w.shots.length; k++) { g.o.step(); g.w.step() } const s = g.w.shots.pop()!; assert.ok(Math.hypot(s.x1 - px, s.y1 - py) < 0.11, `${Math.hypot(s.x1 - px, s.y1 - py)}`); assert.ok(Math.abs(s.z1 - n.stand(s.x1, s.y1)) < 0.13); g.run(0.5) }
})
test('the Spy goes up a tree by pairs of jumps, stands in its crown, and falls when he walks off it', () => {
  const p = start(), trees = new Float32Array([p.x + 0.5, p.y, 0.6]), q = start({ trees, crowns: new Float32Array([7, 2.2]) }), s = q.w.spawn('spy', 0, q.x, q.y)
  q.hold(s, 0, 0); q.run(0.1); q.o.apply(0, 1, { c: 'jump', id: s.id }); q.run(0.2); q.o.apply(0, 1, { c: 'jump', id: s.id }); q.run(0.4); assert.ok(s.vz > 0 && s.jump > 2 && s.jump < 4.5, 'one pair does not take him all the way')
  for (let i = 0; i < 2; i++) { q.o.apply(0, 1, { c: 'jump', id: s.id }); q.run(0.1) } q.run(3)
  assert.ok(s.jump > 4, `up at ${s.jump.toFixed(1)} m`); assert.equal(s.vz, 0)
  q.hold(s, 0, 0, { x: 1, y: 0, r: 1 }); q.run(2.5); assert.equal(s.jump, 0)
})
