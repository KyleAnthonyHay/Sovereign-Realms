import assert from 'node:assert/strict'
import test from 'node:test'
import { BUILDINGS, RULES, TROOPS, farmLimit } from '../src/core/rules.ts'
import { Orders, sum } from '../src/net/orders.ts'
import { Commander } from '../src/sim/ai.ts'
import { localOf, spotIn } from '../src/sim/works.ts'
import { World, type Building } from '../src/sim/world.ts'
import { loadMap } from './load.ts'

const map = loadMap()
const start = (opt: ConstructorParameters<typeof World>[1] = {}) => {
  const w = new World(map, { seed: 5, heroes: [true, false], ...opt }), o = new Orders(w), c = w.realms[0].castle!, said: string[] = []
  const run = (s: number, f?: () => boolean) => { for (let i = 0; i < s * 20; i++) { o.step(); w.step(); for (const e of w.events) if (e.e === 'note' && e.team === 0) said.push(e.text); w.events.length = 0; if (f?.()) return true } return false }
  w.realms[0].gold = w.realms[0].food = 5000; w.realms[0].goldCap = w.realms[0].foodCap = 5000
  /** a free spot for a building, nearest to so far from the Temple */
  const spot = (k: Building['kind'], r0 = 30, bare = false) => { for (let r = r0; r < 110; r += 2) for (let a = 0; a < 24; a++) { const x = Math.round(c.cx + Math.cos(a / 3.82) * r), y = Math.round(c.cy + Math.sin(a / 3.82) * r); if (!w.canPlace(k, x, y, 0, 0, { bare })) return { x, y } } throw new Error('no room') }
  const men = (k: string, t = 0) => w.units.filter((u) => !u.dead && u.team === t && u.kind === k)
  return { w, o, c, run, spot, men, said }
}
const raise = (g: ReturnType<typeof start>, k: Building['kind'], level = 1) => { const p = g.spot(k), b = g.w.addBuilding(k, 0, p.x, p.y, 0, true); b.level = level; b.hp = g.w.maxHp(b); return b }

test('prices, limits and names are the original\'s', () => {
  assert.deepEqual([1, 2, 7].map(farmLimit), [3, 4, 9])
  assert.deepEqual(BUILDINGS.tower.levels.map((l) => [l.gold, l.food, l.time]), [[200, 0, 108], [315, 0, 120], [465, 0, 160]])
  assert.deepEqual([BUILDINGS.church.levels[0].gold, BUILDINGS.church.levels[0].time, BUILDINGS.church.levels[0].hp], [175, 64, 1500]); assert.equal(BUILDINGS.castle.name, 'Temple')
})

test('only a side with a player has a king', () => { const g = start(); assert.equal(g.men('king', 0).length, 1); assert.equal(g.men('king', 1).length, 0) })

test('the queue has no end, ten at a time, and comes back only when one pulls the building down oneself', () => {
  const g = start(), b = raise(g, 'barracks'); g.w.realms[0].popCap = 200
  g.o.apply(0, 0, { c: 'train', b: b.id, k: 'swordsman', n: 10 }); assert.equal(b.queue.length, Math.min(10, g.w.realms[0].popCap - g.w.realms[0].pop + b.queue.length))
  const n = b.queue.length; assert.ok(n > 5)
  const back = g.w.works.refund(b); assert.equal(back.food, n * TROOPS.swordsman.food); assert.equal(back.gold, Math.round(BUILDINGS.barracks.levels[0].gold * RULES.demolishRefund))
  g.w.realms[0].food = 100; g.w.hurtBuilding(b, 1e6, 1, 0); assert.equal(g.w.realms[0].food, 100); assert.equal(g.w.realms[0].lostBuildings, 1); assert.equal(g.w.realms[1].razed, 1)
  g.w.realms[0].gold = 9999; const t = raise(g, 'treasury'); g.w.demolish(t); assert.equal(g.w.realms[0].gold, g.w.realms[0].goldCap)
})

test('auto-train orders one more whenever the queue is empty, and waits in silence', () => {
  const g = start(), b = raise(g, 'barracks'), had = g.men('swordsman').length
  g.o.apply(0, 0, { c: 'auto', b: b.id, k: 'spearman' }); assert.equal(b.auto, null)      // (not before level 3)
  g.o.apply(0, 0, { c: 'auto', b: b.id, k: 'swordsman' }); for (const f of g.w.buildings) if (f.kind === 'farm') f.hp = 0.01, g.w.hurtBuilding(f, 9, 1, 0)
  g.w.realms[0].food = TROOPS.swordsman.food * 2; const f0 = g.said.length; g.run(60)
  assert.ok(g.men('swordsman').length >= had + 2); assert.equal(b.auto, 'swordsman'); assert.ok(!g.said.slice(f0).some((s) => /Not enough/.test(s)))
  g.o.apply(0, 0, { c: 'auto', b: b.id, k: 'swordsman' }); assert.equal(b.auto, null)
})

test('recruits stand in ranks in the yard, facing its gate; one who leaves gives up his place', () => {
  const g = start(), b = raise(g, 'barracks'); g.w.realms[0].food = 5000
  g.o.apply(0, 0, { c: 'train', b: b.id, k: 'swordsman', n: 3 }); const old = new Set(g.men('swordsman').map((u) => u.id))
  g.run(70); g.run(6)
  const us = g.men('swordsman').filter((u) => !old.has(u.id)); assert.equal(us.length, 3)
  for (const u of us) { const l = localOf(b, u.x, u.y); assert.ok(l.x > -8.6 && l.x < 2 && l.z > 0 && l.z < 8, `in the yard (${l.x.toFixed(1)}, ${l.z.toFixed(1)})`); assert.ok(Math.cos(u.yaw - Math.atan2(-Math.cos(b.yaw), Math.sin(b.yaw))) > 0.95, 'faces the gate') }
  const far = spotIn(b, 0, 30); g.w.move([us[0]], far.x, far.y, false); g.run(12); assert.ok(g.w.gapTo(b, us[0].x, us[0].y) > 8, 'out by the gate')
})

test('a site away from the Temple gets the nearest free Builder; with Shift they queue; near the Temple none is sent', () => {
  const g = start(), p = g.spot('treasury', 45), u = g.men('builder')[0]
  g.o.apply(0, 0, { c: 'place', k: 'treasury', x: p.x, y: p.y, r: 0, u: [] }); assert.equal(u.order.t, 'build')
  const q = g.spot('farm', 45); g.o.apply(0, 0, { c: 'place', k: 'farm', x: q.x, y: q.y, r: 0.4, u: [u.id], q: 1 }); assert.equal(u.queue.length, 1)
  const f = g.w.buildings.at(-1)!; assert.equal(f.yaw, 0)          // (a quarter turn)
  const z = g.spot('granary', 24); assert.ok(g.w.inZone(0, z.x, z.y)); const was = u.order; g.o.apply(0, 0, { c: 'place', k: 'granary', x: z.x, y: z.y, r: 0, u: [] }); assert.equal(u.order, was); assert.equal(u.queue.length, 1)
  const e = g.spot('church', 60); g.run(0.2); g.o.apply(0, 0, { c: 'place', k: 'church', x: e.x, y: e.y, r: 0, u: [] }); g.run(0.1); assert.ok(g.said.includes('The Church waits for a Builder'))
})

test('an idle Builder finds work near him; X sends him to what is hurt; what is being mended is out of action', () => {
  const g = start(), b = raise(g, 'farm'), u = g.men('builder')[0]
  u.x = b.hx; u.y = b.hy; g.w.stop([u]); b.hp *= 0.5; b.hurtAt = g.w.time; g.run(5); assert.equal(u.order.t, 'idle')         // (not while it is being struck)
  assert.ok(g.run(10, () => u.order.t === 'build')); g.run(4); assert.ok(b.mending); const pay = b.pay; g.run(1); assert.equal(b.pay, pay)
  g.w.stop([u]); b.hp = g.w.maxHp(b) * 0.95; g.run(3); assert.equal(u.order.t, 'idle'); g.o.apply(0, 0, { c: 'repair', u: [u.id] }); assert.equal(u.order.t, 'build')
  assert.ok(g.run(20, () => b.hp >= g.w.maxHp(b))); g.run(1); g.o.apply(0, 0, { c: 'repair', u: [u.id] }); g.run(0.1); assert.ok(g.said.includes('Nothing of yours needs repair'))
})

test('a finished building is turned where it stands, with those in its yard; the map\'s own are not', () => {
  const g = start(), b = raise(g, 'barracks'), n = g.w.nav, before = [...b.inner], p = spotIn(b, -3, 4), u = g.w.spawn('swordsman', 0, p.x, p.y), l0 = localOf(b, u.x, u.y)
  assert.equal(g.w.works.turn(b), null); assert.equal(b.yaw, -Math.PI / 2)
  const l = localOf(b, u.x, u.y); assert.ok(Math.hypot(l.x - l0.x, l.z - l0.z) < 1.6)
  assert.ok(before.some((k) => !b.inner.has(k) && n.solid[k] > 0)); for (const k of b.cells) if (!b.inner.has(k)) assert.ok(n.solid[k] > 0)
  const own = g.w.buildings.find((q) => q.team === 0 && q.kind === 'farm')!; assert.match(g.w.works.turn(own)!, /map's own/); assert.match(g.w.works.turn(g.c)!, /Temple cannot/)
})

test('placing: a metre of room, no foe, no slope over 30 cm; trees by the plot go', () => {
  const p0 = start().spot('farm', 40), trees = new Float32Array([p0.x + 11.5 + 1.2, p0.y, 0.6, p0.x + 11.5 + 2.2, p0.y, 0.6]), g = start({ trees })
  assert.equal(g.w.canPlace('farm', p0.x, p0.y, 0, 0), null)
  const f = g.w.spawn('swordsman', 1, p0.x, p0.y); assert.equal(g.w.canPlace('farm', p0.x, p0.y, 0, 0), 'Enemy troops stand there'); f.dead = 1
  assert.ok(typeof g.w.place(0, 'farm', p0.x, p0.y, 0, []) !== 'string'); assert.deepEqual([...g.w.treeUp], [0, 1])
  assert.ok(Array.from({ length: 24 }, (_, a) => g.w.canPlace('granary', Math.round(p0.x + Math.cos(a / 3.82) * 21), Math.round(p0.y + Math.sin(a / 3.82) * 21), 0, 0)).includes('Too close to the Farm'))
  const plates: { ok: boolean; foot: boolean; x: number; y: number; z: number }[] = []; g.w.canPlace('tower', p0.x, p0.y, 0, 0, { plates }); assert.ok(plates.some((q) => q.foot && !q.ok))
})

test('trees by their kind and size, rocks in ten seconds; more hands are quicker, up to four', () => {
  const at = start().spot('church', 45), trees = new Float32Array([at.x, at.y, 0.6]), g = start({ trees, fells: new Float32Array([6]) }), u = g.men('builder')[0]
  const time = (i: number, n: number) => { const k = g.w.works.thing(i)!, us = Array.from({ length: n }, () => g.w.spawn('builder', 0, k.x + 1, k.y)); us.forEach((q) => { q.x = k.x + 0.9; q.y = k.y }); const t0 = g.w.time; g.o.apply(0, 0, { c: 'fell', u: us.map((q) => q.id), i }); g.run(30, () => !g.w.works.thing(i)); for (const q of us) q.dead = 1; return g.w.time - t0 }
  assert.ok(Math.abs(time(0, 1) - 6) < 0.6); assert.ok(u)
  const R = g.w.works.rocks; assert.ok(R.length > 2); const r = R.findIndex((q) => g.w.nav.region[g.w.nav.near(q.x, q.y, 0, 2)] === g.w.region), k = R[r].cells[0]
  const s0 = g.w.nav.solid[k]; const t = time(-1 - r, 5); assert.ok(t > 2 && t < 4.5, `four of five at a rock: ${t}`); assert.equal(g.w.nav.solid[k], s0 - 1); assert.deepEqual(g.w.works.gone, [R[r].prop])
})

test('a catapult holds its place, faces its mark first, takes the walls before men; driven by hand it throws where he looks', () => {
  const g = start(), f = g.w.buildings.find((q) => q.team === 1 && q.kind === 'farm')!, u = g.w.spawn('catapult', 0, f.hx, f.hy), s = g.w.spawn('swordsman', 1, f.hx + 10, f.hy)
  const at = g.w.nav.near(f.hx + 24, f.hy, g.w.region); u.x = g.w.nav.cx(at); u.y = g.w.nav.cy(at); u.hp = 1e6; s.stance = 'hold'; for (const e of [...g.w.units]) if (e.team === 1 && e !== s) e.dead = 1
  g.run(1); assert.equal(g.w.mark(u.target)?.team, 1); assert.ok('level' in g.w.mark(u.target)!)
  const x = u.x, y = u.y; g.run(14); assert.ok(Math.hypot(u.x - x, u.y - y) < 0.6); assert.ok(f.hp < g.w.maxHp(f) || g.w.shots.length)
  g.o.apply(0, 0, { c: 'hero', id: u.id, x: 0, y: 0, r: 0, h: 1, a: u.yaw, d: 5 }); assert.ok(u.ctrl); u.cool = 0; u.swing = -1; g.w.shots.length = 0
  assert.ok(g.run(3, () => g.w.shots.some((q) => q.kind === 'stone' && q.from === u.id))); const q = g.w.shots.find((q) => q.from === u.id)!; assert.ok(Math.abs(Math.hypot(q.x1 - u.x, q.y1 - u.y) - 12) < 2.5)
})

test('the Temple: in by the gate, the door opened by a hand and shut again, the altar inside, and nobody behind the veil', () => {
  for (const team of [0, 1]) {
    const g = start({ heroes: [true, true] }), b = g.w.realms[team].castle!, u = g.men('king', team)[0], gate = g.w.temples.gates[team]
    const put = (x: number, z: number) => { const p = spotIn(b, x, z); u.x = p.x; u.y = p.y; u.z = g.w.floor(p.x, p.y) }
    const go = (x: number, z: number, s: number, f?: () => boolean) => { const l = localOf(b, u.x, u.y), p = spotIn(b, x, z), a = Math.atan2(p.y - u.y, p.x - u.x); void l; for (let i = 0; i < s * 20; i++) { const l = localOf(b, u.x, u.y), d = Math.hypot(l.x - x, l.z - z); if (d < 0.25) return true; const q = Math.atan2(p.y - u.y, p.x - u.x); g.o.apply(team, 0, { c: 'hero', id: u.id, x: Math.cos(q), y: Math.sin(q), r: 0, h: 0, a }); g.o.step(); g.w.step(); g.w.events.length = 0; if (f?.()) return true } return false }
    put(0, 13)
    assert.ok(go(0, 10, 3), 'through the gate'); go(0, 6, 3); let l = localOf(b, u.x, u.y); assert.ok(l.z > 5.9 && l.z < 7, `stopped by the door (${l.z.toFixed(2)})`); assert.ok(Math.abs(u.z - b.z - 1.5) < 0.1)
    g.o.apply(team, 0, { c: 'door', id: u.id }); assert.ok(go(0, 0, 5), 'into the hall'); assert.ok(gate.travel > 0); assert.ok(go(1.5, -1.8, 3)); assert.ok(g.w.temples.byAltar(u))
    g.o.apply(team, 0, { c: 'hero', id: u.id, x: 0, y: 0, r: 0, h: 0, a: 0 }); g.run(5); assert.equal(gate.travel, 0, 'shut again')
    let warned = false; assert.ok(go(1.7, -3.9, 4)); go(1.7, -7, 6, () => { warned ||= u.barred; return warned && !u.barred }); assert.ok(warned, 'turned back'); l = localOf(b, u.x, u.y); assert.ok(l.z > -5.6)
    // kneels where he stands; and one sent by order walks in by himself
    g.w.realms[team].gold = g.w.realms[team].food = 3000; g.o.apply(team, 0, { c: 'free', u: [u.id] }); put(0, 20); g.o.apply(team, 0, { c: 'pray', id: u.id }); assert.ok(g.run(25, () => u.praying), 'at prayer'); assert.ok(g.w.temples.byAltar(u))
  }
})

test('the battle goes on when it is decided, and the winner stays the winner', () => {
  const g = start(), u = g.men('swordsman')[0]; g.w.hurtBuilding(g.w.realms[1].castle!, 1e6, 0, 0); assert.equal(g.w.over, 0)
  const t = g.w.nav.near(u.x + 10, u.y, g.w.region); g.o.apply(0, 0, { c: 'move', u: [u.id], x: g.w.nav.cx(t), y: g.w.nav.cy(t) }); const x = u.x; g.run(3); assert.notEqual(u.x, x)
  g.w.hurtBuilding(g.c, 1e6, 1, 0); assert.equal(g.w.over, 0); g.run(1)
})

test('a Spy is noticed at 45 parts in a hundred of a man\'s sight, and the next one waits from the order', () => {
  const g = start(), b = g.c; b.level = 3; g.w.census(); g.w.realms[0].gold = g.w.realms[0].food = 3000; g.o.apply(0, 0, { c: 'train', b: b.id, k: 'spy' }); assert.ok(g.w.realms[0].spyAt > 299)
  const a = g.men('archer')[0], s = g.w.spawn('spy', 1, a.x, a.y); for (const u of g.w.units) if (u !== a && u !== s) u.dead = 1
  const p = g.spot('church', 80); a.stance = 'hold'; a.x = p.x; a.y = p.y; const far = (d: number) => { s.x = a.x + d; s.y = a.y; s.seenAt = -99; g.w.tick = 4; g.w.step(); return s.seenAt > 0 }
  // (he sees from the middle of his cell of two metres, as far as the ground lets him)
  const R = g.w.eyes.rays(a)[0] * 0.45; assert.ok(R > 8, `${R}`); assert.ok(!far(R + 2.2)); assert.ok(far(R - 2.2))
})

test('the Test World: both sides at the utmost, the same in every browser, and the commander plays on', () => {
  const a = start({ mode: 'max' }), b = start({ mode: 'max' }); assert.equal(sum(a.w), sum(b.w))
  for (const t of [0, 1]) {
    const own = a.w.buildings.filter((q) => q.team === t), n = (k: string) => own.filter((q) => q.kind === k).length, R = a.w.realms[t]
    assert.equal(R.castleLevel, 7); assert.ok(own.every((q) => q.level === BUILDINGS[q.kind].levels.length && q.hp === a.w.maxHp(q)))
    assert.ok(n('barracks') === 2 && n('range') === 2 && n('granary') === 1 && n('treasury') === 1 && n('workshop') === 1, JSON.stringify(own.map((q) => q.kind))); assert.ok(n('farm') >= 7, `${n('farm')} farms`); assert.ok(n('tower') >= 4, `${n('tower')} towers`)
    assert.equal(a.men('king', t).length, 1); assert.equal(a.men('jonathan', t).length, 1); assert.equal(a.men('builder', t).length, 6); assert.equal(a.men('catapult', t).length, 2); assert.ok(a.men('swordsman', t).length + a.men('archer', t).length > 100); assert.equal(n('stable'), 0)
  }
  const ai = new Commander(a.w, 1); for (let i = 0; i < 400; i++) { ai.step(0.05); a.w.step(); a.w.events.length = 0 }
  const h = start({ mode: 'max', heroes: [true, true] }); assert.equal(h.men('lion').length, 1); assert.equal(h.men('horse', 1).length, 1); assert.ok(h.w.buildings.some((q) => q.kind === 'stable'))
})

test('without fog all is seen; the DEV tools\' control of the foe gives orders for his side, alone only', () => {
  const g = start({ fog: false }); g.run(0.5); assert.ok(g.w.buildings.every((b) => b.known[0])); const u = g.men('swordsman', 1)[0]
  g.o.apply(0, 0, { c: 'stance', u: [u.id], s: 'hold', t: 1 }); assert.notEqual(u.stance, 'hold'); g.o.dev = true; g.o.apply(0, 0, { c: 'stance', u: [u.id], s: 'hold', t: 1 }); assert.equal(u.stance, 'hold')
})

test('the land\'s two wheat fields belong to the nearest farm the map gave, fence and all', async () => {
  const { fieldsOf } = await import('../src/render/fields.ts'), g = start()
  const f = fieldsOf(map, map.meta.props.map((p) => ({ m: p.m, x: p.p[0], y: p.p[1] })))
  assert.equal(f.length, 2); assert.equal(f.reduce((n, q) => n + q.wheat.length, 0), 252); assert.equal(f.reduce((n, q) => n + q.fence.length, 0), 60)
  assert.deepEqual(f.map((q) => { const b = g.w.building(g.w.given[q.farm])!; return [b.kind, b.model] }), [['farm', 'SM_Farmstead_B'], ['farm', 'SM_Farmstead_B']])
})

test('where a building fell nobody walks until the fall is over: 3.6 s for one that lies as rubble, 2.6 s else', () => {
  const g = start(), solid = (b: Building) => b.cells.filter((k) => !b.inner.has(k) && g.w.nav.solid[k] > 0).length
  for (const [k, T] of [['granary', RULES.fallGrid], ['church', RULES.fall]] as const) {
    const b = raise(g, k), n = solid(b), v = g.w.navVersion; assert.ok(n > 20)
    g.w.hurtBuilding(b, 1e6, 1, 0); assert.ok(b.dead); assert.equal(solid(b), n); assert.ok(g.w.canPlace(k, b.x, b.y, 0, 0))
    g.run(T - 0.2); assert.equal(solid(b), n, 'still its fall')
    g.run(0.3); assert.equal(solid(b), 0, 'given back'); assert.ok(g.w.navVersion > v); assert.ok(!g.w.canPlace(k, b.x, b.y, 0, 0))
  }
  // a mine does not fall: it stands, nobody's
  assert.equal(g.w.falls.length, 0)
})

test('the Catapult Tower winds its arm down for 1.5 s before each throw: a shot every 8 s, and aiming it anew does not hurry the reload', () => {
  const g = start(); g.c.level = 4; g.w.realms[0].castleLevel = 4; const b = raise(g, 'cattower'), w = g.w
  let n = 0; const run = (s: number) => { for (let t = 0; t < s - 1e-6; t += 0.05) { const c = b.cool; g.run(0.05); if (b.cool > c + 1) n++ } }
  const at = { x: b.x + Math.cos(b.face) * 30, y: b.y + Math.sin(b.face) * 30, on: 0 }
  w.aimBuilding(b, at); assert.ok(b.aim, 'in its band')
  run(1.3); assert.equal(n, 0, 'still winding'); assert.ok(b.wind > 1)
  run(0.4); assert.equal(n, 1, 'thrown'); assert.equal(b.wind, 0); assert.ok(b.cool > 6 && b.cool <= 6.5)
  w.aimBuilding(b, { ...at }); assert.ok(b.cool > 6, 'the order does not reload it')
  run(7.5); assert.equal(n, 1); run(0.6); assert.equal(n, 2, 'eight seconds on')
  // the mark taken away while it winds: the arm is let up again
  run(7); assert.ok(b.wind > 0); w.aimBuilding(b, null); run(0.1); assert.equal(b.wind, 0); assert.equal(n, 2)
})

test('the practice dummies of a Barracks stand in its yard, and only once it is built', async () => {
  const { dummiesOf, DUMMY } = await import('../src/sim/dummies.ts')
  const g = start(), b = raise(g, 'barracks'), at = dummiesOf(b)
  assert.equal(at.length, 6); assert.ok(DUMMY.blade > DUMMY.bash)
  for (let i = 0; i < 6; i += 2) assert.ok(g.w.gapTo(b, at[i], at[i + 1]) <= 0, 'inside its yard')
  b.done = false; assert.equal(dummiesOf(b).length, 0)
})

test('a recruit with nowhere to go waits on open ground by the door, on its own level and off the plots', () => {
  const g = start(), w = g.w, b = w.addBuilding('workshop', 0, -0.5, 181.5, 0, true), farm = w.addBuilding('farm', 0, -13.5, 158, 0, true)
  // (the yard's middle lies at the foot of the cliff before it)
  assert.ok(w.map.stand(b.hx, b.hy - 5) < b.z - 8)
  for (let i = 0; i < 6; i++) { const u = w.spawn('catapult', 0, b.hx, b.hy); w.works.muster(b, u); const o = u.order as { x: number; y: number }; assert.ok(Math.abs(w.map.stand(o.x, o.y) - b.z) < 4 && Math.hypot(o.x - b.hx, o.y - b.hy) < 30, `near and level (${o.x.toFixed(0)}, ${o.y.toFixed(0)})`); assert.ok(w.gapTo(b, o.x, o.y) > 0 && w.gapTo(farm, o.x, o.y) > 0) }
})

test('no house of the Test World is shut in: from every gate one can walk to the Temple', () => {
  const w = new World(loadMap(), { seed: 5, mode: 'max', heroes: [true, false] }), n = w.nav
  for (const t of [0, 1]) {
    const c = w.realms[t].castle!, seen = new Set([n.near(c.hx, c.hy, w.lands[t])]), z = (k: number) => w.map.stand(n.cx(k), n.cy(k))
    for (const k of seen) for (const d of [1, -1, n.n, -n.n]) if (n.free(k + d) && Math.abs(z(k + d) - z(k)) < 1.1) seen.add(k + d)
    for (const b of w.buildings) if (b.team === t && b.kind !== 'mine') {
      let out = false
      for (let i = -2; i <= 2; i++) for (let j = -2; j <= 2; j++) { const k = n.cell(b.hx + i, b.hy + j); out ||= seen.has(k) && Math.abs(z(k) - b.z) < 1.5 }
      assert.ok(out, `${b.kind} at ${b.x}, ${b.y}`)
    }
  }
})
