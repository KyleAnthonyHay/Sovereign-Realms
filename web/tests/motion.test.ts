import test from 'node:test'
import assert from 'node:assert/strict'
import { loadMap } from './load.ts'
import { World, type Unit } from '../src/sim/world.ts'
import { Orders } from '../src/net/orders.ts'

const map = loadMap()
function start(kind: Unit['kind'] = 'king') {
  const w = new World(map, { seed: 5 }), o = new Orders(w), c = w.realms[0].castle!
  for (const u of w.units) w.dismiss(u)
  const x = c.hx + Math.sin(c.yaw) * 30, y = c.hy - Math.cos(c.yaw) * 30
  const u = kind === 'lion' ? w.mounts.bring(kind, 0, x, y, 0) : w.spawn(kind, 0, x, y)
  const set = (x = 0, h: 0 | 1 = 0, a = 0) => o.apply(0, 1, { c: 'hero', id: u.id, x, y: 0, r: 1, h, a })
  const run = (n = 1) => { while (n-- > 0) { o.step(); w.step() } }
  const jump = () => o.apply(0, 1, { c: 'jump', id: u.id })
  set(); run(); return { u, w, o, x, y, set, run, jump }
}
test('a hero follows his waypoints and queued move until the player steers', () => {
  const { w, u, o, x, y, set, run } = start()
  o.apply(0, 1, { c: 'free', u: [u.id] })
  w.give(u, { t: 'move', x: x + 5, y, f: null, way: [[x + 3, y]] })
  w.move([u], x + 14, y, false, true)
  set(0.2); run(6)
  assert.equal(u.order.t, 'move'); assert.ok(u.x > x && w.command.chainOf(u))
  run(27); assert.ok(u.x > x + 5 && u.ctrl && w.command.chainOf(u))
  set(-1); run()
  assert.equal(u.order.t, 'idle'); assert.equal(w.command.chainOf(u), null)
})
test('a mount order cannot take a Lion out of a pilot’s hands', () => {
  const { w, u, x, y, run } = start('lion'), rider = w.spawn('king', 0, x + 1, y)
  w.mounts.order([rider], u); assert.equal(rider.order.t, 'idle')
  assert.equal(w.mounts.approach(rider, u.id), null)
  assert.equal(w.mounts.board(rider, u), false)
  run(); assert.ok(u.ctrl); assert.equal(u.under, 0)
})

test('analog pace, launch and coasting with the keys released', () => {
  const { u, set, run, jump } = start()
  set(1); run(); assert.ok(Math.abs(u.vx - 1.2) < 1e-6)
  set(0.5); run(8); assert.ok(Math.abs(u.vx - 3.8) < 0.01)
  set(1); run(8); jump(); set(); run(8)
  assert.ok(u.jump > 1 && u.vx > 4.9)
})
test('different jump heights, no jumping on wheels, one touchdown for the horse', () => {
  for (const [kind, height] of [['king', 1.21], ['spy', 1.118], ['catapult', 0], ['horse', 1.785], ['lion', 5.625]] as const) {
    const { w, u, x, y, jump, run } = start(kind === 'horse' ? 'king' : kind)
    if (kind === 'horse') w.mounts.board(u, w.mounts.bring('horse', 0, x, y, 0))
    const z = u.z
    jump(); let peak = 0
    for (let i = 0; i < 30; i++) { run(); peak = Math.max(peak, u.fly ? u.z - z : u.jump) }
    assert.ok(Math.abs(peak - height) < 0.02, kind + ' ' + peak)
    if (kind === 'horse') assert.equal(w.events.filter((e) => e.e === 'beast' && e.what === 'land').length, 1)
  }
})
test('a direct pilot can pounce in flight and has to press again to repeat', () => {
  const { w, x, y, set, run, jump } = start('lion')
  w.spawn('swordsman', 1, x + 1.95, y)
  const count = () => w.events.filter((e) => e.e === 'beast' && e.what === 'pounce').length
  run(9); assert.equal(count(), 0)
  jump(); run(5); set(0, 1); run(); assert.equal(count(), 1)
  run(55); assert.equal(count(), 1)
  set(); run(); set(0, 1); run(); assert.equal(count(), 2)
})
test('a sword keeps its bearing while the camera turns', () => {
  const { u, set, run } = start()
  set(0, 1, 0); run(); set(0, 0, Math.PI / 2); run(6)
  assert.equal(u.yaw, 0)
})
test('a Spy can ride a horse, and only Shift can request an occupied seat', () => {
  const { w, u, x, y } = start('spy'), m = w.mounts.bring('horse', 0, x + 2, y, 0)
  w.mounts.interact(u, false); assert.equal(u.on, m.id)
  u.ctrl = null
  const k = w.spawn('king', 0, x, y)
  assert.equal(w.mounts.near(k, false), null); assert.equal(w.mounts.near(k, true), m)
  w.mounts.interact(k, true); assert.equal(k.on, m.id); assert.equal(u.on, 0)
})
