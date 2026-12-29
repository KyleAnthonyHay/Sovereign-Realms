import { test } from 'node:test'
import assert from 'node:assert/strict'
import { loadMap } from './load.ts'
import { World } from '../src/sim/world.ts'
import { MOUNT } from '../src/sim/mounts.ts'
import { Orders, sum } from '../src/net/orders.ts'

const map = loadMap()
const start = () => { const w = new World(map, { seed: 5 }), o = new Orders(w), run = (s: number, f?: () => boolean) => { for (let i = 0; i < s * 20; i++) { o.step(); w.step(); w.events.length = 0; if (f?.()) return true } return false }; const c = w.realms[0].castle!; const at = (k: 'lion' | 'horse', d: number) => w.mounts.bring(k, 0, c.hx + Math.sin(c.yaw) * d, c.hy - Math.cos(c.yaw) * d, 0); return { w, o, run, c, at, king: w.units.find((u) => u.team === 0 && u.kind === 'king')! } }
const hero = (id: number, x: number, y: number, k = 0, h: 0 | 1 = 0) => ({ c: 'hero' as const, id, x, y, r: 1 as const, h, a: 0, k })

test('the prayer: paid for, seven minutes on his knees, and the lion at the door', () => {
  const { w, o, run, king, c } = start()
  o.apply(0, 1, { c: 'pray', id: king.id })
  assert.equal(king.order.t, 'idle', 'no offering, no prayer')
  const R = w.realms[0]; R.gold = 2500; R.food = 1500
  o.apply(0, 1, { c: 'pray', id: king.id })
  assert.ok(run(60, () => king.praying)); assert.ok(R.gold <= 520 && R.gold >= 500, `gold ${R.gold}`)
  o.apply(0, 1, { c: 'move', u: [king.id], x: c.x, y: c.y - 60 }); run(5); assert.ok(king.praying && king.vx === 0, 'he hears no orders')
  run(410); assert.ok(king.praying); run(12)
  assert.ok(!king.praying); const l = w.unit(w.mounts.altar[0].lion)!; assert.equal(l.kind, 'lion'); assert.equal(l.hp, 1200)
  w.hurt(l, 5000, 1, 0); run(1); assert.equal(w.mounts.offering(0).gold, 2200)
})

test('the lion: up, off, seven wingbeats, a dive that turns into speed, and down again', () => {
  const { w, o, run, king, at } = start(), l = at('lion', 9)
  o.apply(0, 1, { c: 'mount', u: [king.id], id: l.id }); assert.ok(run(30, () => king.on === l.id), 'he walks up and mounts')
  const s = { x: king.x, y: king.y, z: king.z }
  o.apply(0, 1, hero(king.id, 0, 0)); o.apply(0, 1, { c: 'jump', id: king.id }); run(0.2)
  assert.ok(l.fly!.air && king.z > s.z + 1)
  o.apply(0, 1, hero(king.id, 0, 0, 1)); run(12, () => l.fly!.flaps === 0)
  const high = king.z; assert.ok(high > s.z + 15 && high < s.z + 60, `seven beats take it ${high - s.z} m up`)
  o.apply(0, 1, hero(king.id, 1, 0, 0)); run(1.5); const cruise = Math.hypot(king.vx, king.vy); assert.ok(cruise > 12 && cruise < 14, `glides at ${cruise}`)
  o.apply(0, 1, hero(king.id, 1, 0, 2)); run(0.8); const dive = Math.hypot(king.vx, king.vy), low = l.fly!.vz; assert.ok(dive > cruise + 1 && low < -12, `dives at ${dive}, ${low}`)
  o.apply(0, 1, hero(king.id, 1, 0, 0)); let climb = -99; run(1.5, () => { climb = Math.max(climb, l.fly!.vz); return false }); assert.ok(climb > 3, `pulls up at ${climb}`)
  // let go: it comes down somewhere safe by itself
  o.apply(0, 1, { c: 'free', u: [king.id] }); assert.ok(run(60, () => !l.fly!.air), 'it lands')
  assert.ok(w.nav.free(w.nav.cell(king.x, king.y))); assert.equal(l.x, king.x)
})

test('the pounce, and the rider\'s fall', () => {
  const { w, o, run, king, at } = start(), l = at('lion', 9), foe = w.spawn('swordsman', 1, l.x + 3, l.y)
  king.x = l.x + 1; king.y = l.y - 1; assert.ok(w.mounts.board(king, l)); king.yaw = 0; foe.x = king.x + 2.2; foe.y = king.y
  o.apply(0, 1, hero(king.id, 0, 0, 0, 1)); run(0.6); assert.ok(foe.hp <= 130, `struck for ${280 - foe.hp}`)
  w.hurt(l, 5000, 1, 0); run(0.2); assert.equal(king.on, 0); assert.ok(!king.dead)
})

test('horses: the stable sends them, troops ride, the blow is shared, and one can be stolen', () => {
  const { w, o, run, at, c } = start(), men = w.units.filter((u) => u.team === 0 && (u.kind === 'swordsman' || u.kind === 'archer')).slice(0, 5)
  const b = w.addBuilding('stable', 0, c.hx + Math.sin(c.yaw) * 45, c.hy - Math.cos(c.yaw) * 45, c.yaw, true); w.realms[0].food = 600
  o.apply(0, 1, { c: 'train', b: b.id, k: 'horse' }); o.apply(0, 1, { c: 'train', b: b.id, k: 'horse' }); run(125)
  const herd = w.units.filter((u) => u.kind === 'horse'); assert.equal(herd.length, 2); assert.ok(Math.hypot(herd[0].x - herd[1].x, herd[0].y - herd[1].y) > 2)
  o.apply(0, 1, { c: 'mount', u: men.map((u) => u.id), id: herd[0].id }); assert.ok(run(60, () => herd.every((h) => h.under > 0)), 'two of five ride')
  const r = w.unit(herd[0].under)!, x = r.x, y = r.y, h0 = r.hp
  w.hurt(r, 50, 1, 0); assert.equal(herd[0].hp, 650); assert.equal(r.hp, h0 - 40)
  o.apply(0, 1, { c: 'move', u: [r.id], x: c.hx, y: c.hy }); run(2); assert.ok(Math.hypot(r.x - x, r.y - y) > 13, `rode ${Math.hypot(r.x - x, r.y - y)} m in 2 s`)
  run(8); o.apply(0, 1, { c: 'dismount', u: [r.id] }); assert.equal(r.on, 0); assert.ok(w.nav.free(w.nav.cell(r.x, r.y)))
  const spare = at('horse', 14), thief = w.spawn('swordsman', 1, spare.x + 1, spare.y); assert.ok(w.mounts.board(thief, spare)); assert.equal(spare.team, 1)
  assert.equal(typeof sum(w), 'number'); assert.equal(MOUNT.speed, 11)
})

test('wherever the lion comes down it stands on clear ground, on a roof\'s foot, or wades back', () => {
  const { w, o, at, king } = start(), l = at('lion', 24)
  w.mounts.board(king, l); o.apply(0, 1, hero(king.id, 0, 0))
  let n = 0, bad: string[] = []
  for (let i = 0; i < 400; i++) {
    const a = i * 2.399963, d = Math.sqrt(i / 400) * w.map.half * 0.8, f = l.fly!
    for (const u of [king, l]) { u.x = Math.cos(a) * d; u.y = Math.sin(a) * d; u.z = Math.max(0, w.map.stand(u.x, u.y)) + 6; u.vx = Math.cos(a * 3) * 9; u.vy = Math.sin(a * 3) * 9 }
    f.air = true; f.vz = -4; f.powered = true; f.peak = king.z; f.wet = 0
    for (let k = 0; k < 400 && f.air; k++) { o.step(); w.step(); w.events.length = 0 }
    n++; const onProp = king.prop && Math.abs(w.solids.above(king.x, king.y, king.z, MOUNT.radius).top - king.z) < 0.001
    if (f.air || (!onProp && !w.nav.free(w.nav.cell(king.x, king.y)))) bad.push(`${king.x.toFixed(0)},${king.y.toFixed(0)}${f.air ? ' still in the air' : ''}`)
  }
  assert.ok(bad.length <= n * 0.01, `${bad.length} of ${n}: ${bad.slice(0, 12).join(' | ')}`)
})
