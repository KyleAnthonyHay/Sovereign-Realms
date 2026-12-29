import assert from 'node:assert/strict'
import test from 'node:test'
import { loadMap } from './load.ts'
import { World } from '../src/sim/world.ts'
import { Orders } from '../src/net/orders.ts'
import { THING, TRUNK } from '../src/sim/line.ts'

const map = loadMap()
const start = () => {
  const w = new World(map, { seed: 5, trees: new Float32Array([78.75, -224.3125, 0.55]), crowns: new Float32Array([10, 4]) }), o = new Orders(w)
  for (const u of w.units) w.dismiss(u)
  const run = (n: number) => { while (n-- > 0) { o.step(); w.step() } }
  return { w, o, run }
}
test('a solid rail, gaps for arrows, and air under the bridge', () => {
  const { w, o, run } = start()
  for (const d of map.decks.filter((d) => !d.pier)) {
    const u = w.spawn('king', 0, d.x, d.y), x = -d.sin, y = d.cos
    o.apply(0, 1, { c: 'hero', id: u.id, x, y, r: 1, h: 0, a: 0 }); run(16)
    assert.ok((u.x - d.x) * x + (u.y - d.y) * y < (d.hl > 10 ? 1.7 : 1.4))
    assert.ok(Math.abs(u.z - d.z) < 0.2); w.dismiss(u)
    if (d.hl > 10) {
      assert.equal(w.lines.trace(d.x, d.y, d.z + 1, 0, 0, -2)?.what, THING)
      assert.equal(w.lines.trace(d.x, d.y, d.z - 5, x * 3, y * 3, 0), null)
      assert.equal(w.lines.trace(d.x, d.y, d.z + 0.605, x * 3, y * 3, 0)?.what, THING)
      assert.equal(w.lines.trace(d.x, d.y, d.z + 0.8, x * 3, y * 3, 0), null)
      const cross = (a: number, h: number) => w.lines.trace(d.x + a * d.cos, d.y + a * d.sin, d.z + h, x * 3, y * 3, 0)
      assert.equal(cross(-23.45, 0.385)?.what, THING)
      assert.equal(cross(-23.45, 0.8), null)
      assert.equal(cross(-20, -2.2)?.what, THING)
      assert.equal(cross(-12.5, -10)?.what, THING)
    }
  }
})
test('a free dismount spot beyond a trunk is rejected on the way across', () => {
  const c = new World(map, { seed: 5 }).realms[0].castle!, x = c.hx + Math.sin(c.yaw) * 30, y = c.hy - Math.cos(c.yaw) * 30
  for (const alive of [0, 1]) {
    const w = new World(map, { seed: 5, trees: new Float32Array([x, y - 0.775, 0.12]), crowns: new Float32Array([8, 2]) })
    for (const u of w.units) w.dismiss(u)
    w.treeUp[0] = alive
    const u = w.spawn('king', 0, x, y); u.yaw = 0
    assert.ok(w.mounts.board(u, w.mounts.bring('horse', 0, x, y, 0)))
    assert.ok(w.mounts.down(u))
    assert.ok(Math.abs(u.y - y - (alive ? 1.55 : -1.55)) < 0.001)
  }
})
test('a live trunk blocks walking, mounting and shots until it falls', () => {
  const { w, o, run } = start(), x = w.trees[0], y = w.trees[1], z = map.ground(x, y)
  const u = w.spawn('king', 0, x - 2, y)
  o.apply(0, 1, { c: 'hero', id: u.id, x: 1, y: 0, r: 1, h: 0, a: 0 }); run(14)
  assert.ok(u.x < x - 0.8)
  const m = w.mounts.bring('horse', 0, x + 1, y, 0)
  assert.equal(w.mounts.near(u, false), null)
  assert.equal(w.lines.trace(x - 2, y, z + 1, 4, 0, 0)?.what, TRUNK)
  w.treeUp[0] = 0
  assert.equal(w.mounts.near(u, false), m)
  w.dismiss(m); run(14); assert.ok(u.x > x + 1)
})
test('the mine frame blocks both channels, hidden prop boxes bear feet only', () => {
  const { w } = start()
  assert.equal(w.lines.at(-17, 282.13, 48.35), THING)
  assert.equal(w.lines.trace(-15.9, 284, 49.3, 0, 0, 2)?.what, THING)
  assert.equal(w.lines.trace(-17.6, 282.75, 50.34, 1.2, 0, 0)?.what, THING)
  assert.equal(w.lines.trace(-17.6, 284, 49.3, 6.8, 0, 0)?.what, THING)
  assert.equal(w.solids.blocked(-18, 282.13, -16, 282.13, 48, 0.4), true)
  for (const [m, h] of [['Crate_A', 0.62], ['Barrel', 0.95], ['Boulder_A', 1.6], ['SeaRock_A', 1.6], ['GoldCart', 1]] as const) {
    const { p: [x, y, z], s } = map.meta.props.find((p) => p.m === 'SM_RD_' + m)!
    assert.ok(w.solids.blocked(x, y, x, y, z, 0.4), m)
    assert.ok(Math.abs(w.solids.above(x, y, z + h * s, 0.2).top - z - h * s) < 0.001, m)
    assert.equal(w.solids.ray(x, y, z + 0.35), null, m)
  }
})
test('two moving Temple leaves block the ray at the same places as their panels', () => {
  const { w } = start(), b = w.realms[0].castle!, g = w.temples.gates[0]
  assert.ok(w.temples.panel(b, 0, 5.85, b.z + 3))
  g.travel = 0.5; g.swing = 1
  assert.ok(w.temples.panel(b, 1.2, 6.4, b.z + 3))
  assert.ok(!w.temples.panel(b, 0, 5.85, b.z + 3))
  g.travel = 1
  assert.ok(!w.temples.panel(b, 0, 5.85, b.z + 3))
  assert.ok(w.temples.panel(b, 1.8, 6.6, b.z + 3))
})
