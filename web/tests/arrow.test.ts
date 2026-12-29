import test from 'node:test'
import assert from 'node:assert/strict'
import { bodyHit, launchPoint, type BowView } from '../src/sim/arrow.ts'
import { World } from '../src/sim/world.ts'
import { Orders } from '../src/net/orders.ts'
import { loadMap } from './load.ts'
import { hullOnPath } from '../src/sim/deckfire.ts'

const map = loadMap()
const start = () => {
  const w = new World(map, { seed: 5 }), o = new Orders(w), c = w.realms[0].castle!
  for (const u of w.units) w.dismiss(u)
  const x = c.hx + Math.sin(c.yaw) * 30, y = c.hy - Math.cos(c.yaw) * 30, u = w.spawn('jonathan', 0, x, y)
  const set = (v: BowView, b: 0 | 1 = 0) => o.apply(0, 1, { c: 'hero', id: u.id, x: 0, y: 0, r: 0, h: 0, a: 0, e: 1, p: [x + 25, y, u.z + 1.5], v, b })
  const run = (n = 1) => { while (n-- > 0) { o.step(); w.step() } }
  return { w, u, x, y, set, run }
}
test('a missed arrow goes past its mark but never flies for over six seconds', () => {
  const { w, u, x, y, run } = start()
  w.atGround(0, x, y, 300, x + 5, y, 1, 1, u.id)
  const s = w.shots[0]
  s.z1 = s.z0; s.arc = 0; s.t = 5.94
  run(); assert.equal(w.shots.length, 1)
  run(); assert.equal(w.shots.length, 0)
})
test('an accepted rest moves the physical shot, while a remote or malformed rest is ignored', () => {
  const { u, w, x, y, run, set } = start(), view: BowView = [0, 0, 1.65, 0.52, -0.25, 1.47]
  set([0, 0, 1.65, 6, 0, 1.6]); run(); assert.equal(u.ctrl?.view, undefined)
  set([0, 0, NaN, 0, 0, 1.5]); assert.equal(u.ctrl?.view, undefined)
  set(view, 1); run(22); set(view); run()
  const s = w.shots.find((q) => q.from === u.id)!
  assert.ok(s && Math.abs(s.x0 - x - 0.52) < 0.001 && Math.abs(s.y0 - y + 0.25) < 0.001 && Math.abs(s.z0 - u.z - 1.47) < 0.001)
})
test('a portal post across the rest shifts the origin to the clear half of the aim ray', () => {
  const { w, u } = start()
  u.x = -17.5; u.y = 282.6; u.z = 48
  const p = launchPoint(w, u, [0, 0, 1.6, 0.5, -0.4, 1.6], -15, 282.6, 49.6, 121, 1)
  assert.ok(Math.abs(p[1] - 282.4) < 0.01, String(p))
})
test('capsules catch steep shots, respect jump height and have one radius for intended and incidental hits', () => {
  const { u, x, y } = start(), z = u.z
  assert.ok(bodyHit(u, x, y, z + 5, 0, 0, -6) < 1)
  assert.ok(bodyHit(u, x - 4, y + u.r.r + 0.13, z + 1, 8, 0, 0) < 1)
  assert.equal(bodyHit(u, x - 4, y + u.r.r + 0.15, z + 1, 8, 0, 0), 2)
  u.jump = 2.5; assert.equal(bodyHit(u, x - 4, y, z + 1, 8, 0, 0), 2)
})
test('hulls intercept enemy shots at each ship’s rail height only', () => {
  const { w } = start()
  for (const [i, kind] of (['troopship', 'scout', 'galleon', 'hulk'] as const).entries()) {
    const s = w.fleet.add(kind, 0, i * 40, 0, 0)
    const z = s.z + s.plan.railZ - 0.4
    assert.equal(hullOnPath(w, s.team, s.x, s.y, z - 0.01, 0.2, 0, 0), null)
    assert.equal(hullOnPath(w, 1 - s.team, s.x, s.y, z + 0.01, 0.2, 0, 0), null)
    assert.equal(hullOnPath(w, 1 - s.team, s.x, s.y, z - 0.01, 0.2, 0, 0)?.ship, s)
  }
})
