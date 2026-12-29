// A yard's rail fence stands a metre high: one whom a player leads jumps it, the armies go round by the gate.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import type { BuildingKind, UnitKind } from '../src/core/rules.ts'
import { Orders } from '../src/net/orders.ts'
import { World } from '../src/sim/world.ts'
import { localOf, spotIn } from '../src/sim/works.ts'
import { loadMap } from './load.ts'

const map = loadMap()
/** a building on the nearest ground to the Temple's side where it may stand */
const raise = (w: World, kind: BuildingKind) => {
  const c = w.realms[0].castle!
  for (let r = 24; r < 90; r += 2) for (let i = 0; i < 24; i++) { const x = c.hx + r * Math.cos(i * 0.2618), y = c.hy + r * Math.sin(i * 0.2618); if (w.nav.region[w.nav.cell(x, y)] === w.region && !w.canPlace(kind, x, y, 0.5, 0, { bare: true })) return w.addBuilding(kind, 0, x, y, 0.5, true) }
  throw new Error(`no place for a ${kind}`)
}
/** leads one from a spot of the building's own axes along a way, jumping when he is held or not at all; where he comes to, and how high his feet were at the most */
const lead = (kind: BuildingKind, man: UnitKind, from: [number, number], way: [number, number], o: { jump?: boolean; run?: boolean; steps?: number; horse?: boolean } = {}) => {
  const w = new World(map, { seed: 5 }), orders = new Orders(w); for (const u of [...w.units]) w.dismiss(u)
  const b = raise(w, kind), p = spotIn(b, ...from), q = spotIn(b, from[0] + way[0], from[1] + way[1]), u = w.spawn(man, 0, p.x, p.y)
  u.x = u.px = p.x; u.y = u.py = p.y; if (o.horse) assert.ok(w.mounts.board(u, w.mounts.bring('horse', 0, p.x, p.y, 0)))
  let was = u.x, wasY = u.y, high = 0, leapt = 0
  for (let i = 0; i < (o.steps ?? 60); i++) {
    orders.apply(0, 1, { c: 'hero', id: u.id, x: q.x - p.x, y: q.y - p.y, r: o.run ? 1 : 0, h: 0, a: 0 }); if (o.jump && u.jump <= 0 && i > 6) w.hands.jump(u)
    orders.step(); w.step(); w.events.length = 0
    leapt = Math.max(leapt, Math.hypot(u.x - was, u.y - wasY)); was = u.x; wasY = u.y; high = Math.max(high, u.z + u.jump - b.z)
  }
  return { ...localOf(b, u.x, u.y), high, leapt, u, w, b }
}
test('over the barracks\' fence from either side, at a walk or a run, and not without a jump', () => {
  for (const man of ['king', 'jonathan'] as const) for (const run of [false, true]) {
    const steps = run ? 20 : 26, into = lead('barracks', man, [12, 5], [-1, 0], { jump: true, run, steps }), out = lead('barracks', man, [6, 5], [1, 0], { jump: true, run, steps })
    assert.ok(into.x < 8, `${man} ${run ? 'runs' : 'walks'} in: ${into.x.toFixed(2)}`); assert.ok(out.x > 10, `${man} ${run ? 'runs' : 'walks'} out: ${out.x.toFixed(2)}`)
    for (const r of [into, out]) { assert.ok(r.leapt < 0.6, `a leap of ${r.leapt}`); r.u.ctrl!.x = r.u.ctrl!.y = 0; for (let i = 0; i < 40; i++) r.w.step(); assert.ok(Math.abs(r.u.z - r.w.floor(r.u.x, r.u.y)) < 0.7 && r.u.jump === 0 && !r.u.roof, `${r.u.z} ${r.w.floor(r.u.x, r.u.y)} ${r.u.jump} ${r.u.roof} ${r.x} ${r.z}`) }
    assert.ok(lead('barracks', man, [12, 5], [-1, 0], { run }).x > 9.2); assert.ok(lead('barracks', man, [6, 5], [1, 0], { run }).x < 9)
  }
})
test('on a horse as well; the hall\'s wall stops everyone, however he jumps', () => {
  assert.ok(lead('barracks', 'king', [15, 5], [-1, 0], { jump: true, horse: true, run: true, steps: 34 }).x < 8)
  const r = lead('barracks', 'king', [-4, 3], [0, -1], { jump: true, run: true }); assert.ok(r.z > -1.3 && r.high < 2, `${r.z} ${r.high}`)
  const s = lead('barracks', 'king', [-12, -5], [1, 0], { jump: true, run: true }); assert.ok(s.x < -8, `${s.x}`)
})
test('the range\'s fence and the farm\'s; a troop on an order still goes by the gate', () => {
  assert.ok(lead('range', 'king', [0 - 6, 11], [0, -1], { jump: true, run: true, steps: 40 }).z < 5.5); assert.ok(lead('range', 'king', [-6, 11], [0, -1], { run: true, steps: 40 }).z > 5.5)
  const { w, b, u } = lead('barracks', 'swordsman', [12, 5], [-1, 0], { steps: 1 }); u.ctrl = null; const p = spotIn(b, 6, 5); w.give(u, { t: 'move', x: p.x, y: p.y, f: w.fieldTo(p.x, p.y, w.regionOf(u)) })
  let gate = false; for (let i = 0; i < 400; i++) { w.step(); w.events.length = 0; const l = localOf(b, u.x, u.y); if (Math.abs(l.x) < 2 && l.z > 7 && l.z < 10.5) gate = true; assert.equal(u.jump, 0) }
  const l = localOf(b, u.x, u.y); assert.ok(gate && Math.hypot(l.x - 6, l.z - 5) < 2, `${gate} ${l.x} ${l.z}`)
})
test('let go of while over the fence: he gets down and goes where he is sent', () => {
  let on = 0
  for (let steps = 12; steps < 24; steps++) {
    const { w, b, u } = lead('barracks', 'king', [12, 5], [-1, 0], { jump: true, steps }), p = spotIn(b, 14, 2); if (u.roof) on++
    w.hands.free(u); w.give(u, { t: 'move', x: p.x, y: p.y, f: w.fieldTo(p.x, p.y, w.regionOf(u)) })
    for (let i = 0; i < 300; i++) { w.step(); w.events.length = 0 }
    assert.ok(Math.hypot(u.x - p.x, u.y - p.y) < 2 && !u.roof && u.jump === 0, `let go after ${steps}: ${JSON.stringify(localOf(b, u.x, u.y))} ${u.roof}`)
  }
  assert.ok(on > 0)
})
