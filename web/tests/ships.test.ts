import assert from 'node:assert/strict'
import test from 'node:test'
import { hyp } from '../src/core/det.ts'
import { holdClear, holdDoor, SHIPS } from '../src/core/ships.ts'
import { Orders } from '../src/net/orders.ts'
import type { Ship } from '../src/sim/fleet.ts'
import { groupGoals, hullGap } from '../src/sim/hull.ts'
import { wadePace } from '../src/sim/wade.ts'
import { World, type Unit } from '../src/sim/world.ts'
import { loadMap } from './load.ts'

const make = () => { const w = new World(loadMap(), { difficulty: 1, seed: 5 }); return { w, o: new Orders(w), F: w.fleet } }
const run = (w: World, o: Orders, until: () => boolean, most: number, each?: () => void) => { const t = w.time; while (!until() && w.time - t < most) { o.step(); w.step(); each?.(); w.events.length = 0 } return until() }
const gap = (a: Ship, b: Ship) => hullGap(a.plan, a.x, a.y, a.yaw, b.plan, b.x, b.y, b.yaw)
/** open water with room, some way off a harbour */
const sea = (w: World, team: number, far: number) => { const h = w.fleet.harbour(team)!; return w.fleet.sea.nearestOpen(h.x + h.ox * 30, h.y + h.oy * 30, h.x + h.ox * far, h.y + h.oy * far, 60)! }
const seat = (w: World, s: Ship, u: Unit) => { const i = s.seats.indexOf(0); s.seats[i] = u.id; const p = [...s.plan.main, ...s.plan.fore, ...s.plan.stern][i]; u.rider = { ship: s.id, st: 'seat', x: p[0], y: p[1], z: p[2], yaw: 0, plank: 0, t: 0, goal: null, path: [], idle: 0, push: 0, wait: 0, deck: true } as Unit['rider']; w.fleet.ride(u) }

test('a crowd of ships sent one way keeps clear of one another', () => {
  const { w, o, F } = make(), a = sea(w, 0, 70), us: Ship[] = []
  for (let i = 0; i < 5; i++) { const p = F.sea.nearestOpen(a.x, a.y, a.x + (i % 3) * 32 - 32, a.y + Math.floor(i / 3) * 34, 40); if (p && us.every((s) => hyp(s.x - p.x, s.y - p.y) > 26)) us.push(F.add(i % 2 ? 'troopship' : 'galleon', 0, p.x, p.y, 0)) }
  assert.ok(us.length >= 3)
  const to = sea(w, 0, 190)
  o.apply(0, 1, { c: 'sail', s: us.map((s) => s.id), x: to.x, y: to.y })
  let least = 99
  run(w, o, () => us.every((s) => !s.sailing), 120, () => { for (const p of us) for (const q of us) if (p !== q) least = Math.min(least, gap(p, q)) })
  assert.ok(least > -0.6, `the hulls stay apart (${least.toFixed(2)})`)
  assert.ok(us.every((s) => !s.sailing), 'all arrive')
  for (const p of us) for (const q of us) if (p !== q) assert.ok(gap(p, q) > 0.4, 'each to his own water')
})

test('ships laid on one another draw apart', () => {
  const { w, o, F } = make(), a = sea(w, 0, 90), p = F.add('galleon', 0, a.x, a.y, 0), q = F.add('hulk', 0, a.x + 3, a.y + 2, 0.4)
  assert.ok(gap(p, q) < 0)
  assert.ok(run(w, o, () => gap(p, q) > 0.35, 40), `they are ${gap(p, q).toFixed(2)} m apart`)
})

test('four to a row, the foremost in front; and each ship its own patrol', () => {
  const { w, o, F } = make(), a = sea(w, 0, 90), us = [0, 1, 2, 3, 4].map((i) => F.add('scout', 0, a.x + i * 14 - 28, a.y, 0)), g = groupGoals(us, a.x, a.y + 100)
  for (let i = 0; i < 5; i++) for (let j = 0; j < i; j++) assert.ok(hyp(g[i].x - g[j].x, g[i].y - g[j].y) > 12)
  o.apply(0, 1, { c: 'cruise', s: [us[0].id, us[1].id], x: a.x + 10, y: a.y + 40 })
  assert.ok(us[0].patrol && us[1].patrol)
  const p = us[0].patrol!.at(-1)!, q = us[1].patrol!.at(-1)!
  assert.ok(hyp(p.x - q.x, p.y - q.y) > 8)
})

test('the DOCK order brings a ship to the berth in reach, within a second and a half', () => {
  const { w, o, F } = make(), s = w.ships.find((q) => q.team === 0)!, h = F.harbour(0)!
  const out = F.sea.nearestOpen(s.x, s.y, h.x + h.ox * 45, h.y + h.oy * 45, 30)!
  o.apply(0, 1, { c: 'sail', s: [s.id], x: out.x, y: out.y })
  assert.ok(run(w, o, () => !s.sailing && !s.landed, 60))
  if (!F.berthNear(s)) { const n = F.sea.nearestOpen(s.x, s.y, h.x + h.ox * 24, h.y + h.oy * 24, 20)!; o.apply(0, 1, { c: 'sail', s: [s.id], x: n.x, y: n.y }); run(w, o, () => !s.sailing, 40) }
  if (s.landed) return
  assert.ok(F.berthNear(s), 'a berth is in reach')
  o.apply(0, 1, { c: 'dock', s: s.id })
  const t = w.time
  assert.ok(run(w, o, () => s.landed, 30)); assert.ok(w.time - t < 12)
})

test('archers aboard shoot at the shore, a bow ashore gets a man on deck, and the hull stops low arrows', () => {
  const { w, o, F } = make(), s = w.ships.find((q) => q.team === 0)!, p = s.planks[0], c = w.nav.near(p.x, p.y, w.region)
  const bows = Array.from({ length: 6 }, () => w.spawn('archer', 0, w.nav.cx(c), w.nav.cy(c)))
  bows.forEach((u) => seat(w, s, u))
  const inland = w.nav.near(p.x + (p.x - s.x) * 3, p.y + (p.y - s.y) * 3, w.region), foe = w.spawn('swordsman', 1, w.nav.cx(inland), w.nav.cy(inland)); foe.stance = 'hold'
  assert.ok(run(w, o, () => foe.dead > 0, 40), 'they bring him down from the deck')
  const bow = w.spawn('archer', 1, w.nav.cx(inland), w.nav.cy(inland)), hp = s.hp, men = () => bows.reduce((n, u) => n + Math.max(0, u.hp), 0), was = men()
  bow.hp = 1e5; bow.stance = 'hold'
  run(w, o, () => men() < was && s.hp < hp, 60)
  assert.ok(men() < was || s.hp < hp, 'her arrows reach men or hull')
  void F
})

test('storming: anyone but an engine, no more than there is room for, and the crew ashore throws them out', () => {
  const { w, o, F } = make(), s = w.ships.find((q) => q.team === 0)!, p = s.planks[0], c = w.nav.near(p.x, p.y, w.region), at = (k: Unit['kind'], t: number) => w.spawn(k, t, w.nav.cx(c), w.nav.cy(c))
  const own = Array.from({ length: s.plan.cap - 2 }, () => at('builder', 0)); own.forEach((u) => seat(w, s, u))
  const foes = ['swordsman', 'swordsman', 'swordsman', 'archer', 'catapult'].map((k) => at(k as Unit['kind'], 1))
  assert.equal(F.storm(foes, s), 2, 'two places free')
  const notes: string[] = []; w.events.length = 0
  F.storm([foes[2]], s); for (const e of w.events) if (e.e === 'note') notes.push(e.text)
  assert.ok(notes.includes('The boat is full: no room aboard to storm it'))
  assert.notEqual(foes[4].order.t, 'board')
  for (const u of own.slice(4)) { s.seats[s.seats.indexOf(u.id)] = 0; u.rider = null; w.hurt(u, 1e6, 1, 0) }
  assert.ok(run(w, o, () => foes.some((u) => u.rider?.st === 'raid' && u.rider.deck), 30))
  const crew = Array.from({ length: 6 }, () => at('swordsman', 0))
  o.apply(0, 1, { c: 'storm', u: crew.map((u) => u.id), s: s.id })
  assert.ok(crew.some((u) => u.order.t === 'board' || u.rider))
  assert.ok(run(w, o, () => !w.units.some((u) => !u.dead && u.team === 1 && u.rider?.ship === s.id), 60), 'the deck is clear')
  assert.equal(s.team, 0)
  assert.ok(run(w, o, () => crew.every((u) => u.dead || !u.rider), 30), 'and they go down again')
})

test('unloading: only ground they can walk to; the nearest rank clear of the plank; nobody left at its foot', () => {
  const { w, o, F } = make(), s = w.ships.find((q) => q.team === 0)!, p = s.planks[0], c = w.nav.near(p.x, p.y, w.region)
  const us = Array.from({ length: 24 }, (_, i) => w.spawn(i % 2 ? 'swordsman' : 'archer', 0, w.nav.cx(c), w.nav.cy(c))); us.forEach((u) => seat(w, s, u))
  w.events.length = 0
  o.apply(0, 1, { c: 'unload', s: s.id, x: s.x + (s.x - p.x) * 6, y: s.y + (s.y - p.y) * 6 })
  assert.ok(w.events.some((e) => e.e === 'note' && e.text === 'Unload: click ground the troops can walk to')); assert.ok(!s.landing.length)
  o.apply(0, 1, { c: 'unload', s: s.id })
  assert.equal(s.landing.length, 24)
  for (const l of s.landing) assert.ok(hyp(l.x - p.x, l.y - p.y) > 2.2, 'clear of the foot')
  const at = s.landing.map((l) => ({ ...l }))
  assert.ok(run(w, o, () => !s.landing.length, 95))
  assert.equal(us.filter((u) => u.rider).length, 0)
  const near = us.filter((u) => { const l = at.find((q) => q.u === u.id)!; return hyp(u.x - l.x, u.y - l.y) < 2.5 }).length
  assert.ok(near >= 20, `${near} of 24 stand where they were sent`)
  void F
})

test('a ship let go takes its men with it quietly, and nobody has killed them', () => {
  const { w, o } = make(), s = w.ships.find((q) => q.team === 0)!, us = [0, 1, 2].map(() => w.spawn('swordsman', 0, 0, 0)); us.forEach((u) => seat(w, s, u))
  const k = w.realms[1].killed; w.events.length = 0
  o.apply(0, 1, { c: 'scuttle', s: s.id })
  assert.ok(us.every((u) => u.dead && u.rider?.quiet)); assert.equal(w.realms[1].killed, k)
  assert.ok(!w.events.some((e) => e.e === 'death')); assert.ok(w.events.some((e) => e.e === 'note' && / dismissed: 3 troops lost with it/.test(e.text)))
})

test('both broadsides fire at once, and a ball hurts every wall and man it lands by', () => {
  const { w, o, F } = make(), a = sea(w, 0, 120), g = F.add('galleon', 0, a.x, a.y, 0)
  const L = F.world(g, 0, 22), R = F.world(g, 0, -22), p = F.add('scout', 1, L[0], L[1], 0), q = F.add('scout', 1, R[0], R[1], 0); g.hold = p.hold = q.hold = true
  assert.ok(run(w, o, () => !!g.ripple[0] && !!g.ripple[1], 3), 'port and starboard')
  const b = w.buildings.find((x) => x.team === 1 && x.kind === 'farm')!, hp = b.hp, h = w.half(b), m = w.spawn('swordsman', 1, b.cx + h.hw + 1.4, b.cy), mh = m.hp
  w.step(); F.land1(0, m.x, m.y, m.z + 0.5, g.id)
  assert.ok(m.hp < mh, 'the man'); assert.ok(b.hp < hp || w.gapTo(b, m.x, m.y) > 1.8, 'and the wall')
})

test('the Hulk: aft through the cabin door, down the stairs behind the bookcase, into the hold and back', () => {
  const { w, o, F } = make(), a = sea(w, 0, 90), s = F.add('hulk', 0, a.x, a.y, 0.3), k = w.units.find((u) => u.team === 0 && u.kind === 'king')!
  assert.ok(holdDoor(-6.05, 0, -6.12, 0, -1)); assert.ok(!holdClear(0.5, 0, true), 'the mast')
  k.rider = { ship: s.id, st: 'seat', x: -5, y: 0.1, z: s.plan.walk.z, yaw: 0, plank: 0, t: 0, goal: null, path: [], idle: 0, push: 0, wait: 0, deck: true } as Unit['rider']
  // (his keys, in the ship's frame)
  const go = (x: number, y: number, until: () => boolean) => run(w, o, until, 12, () => { const r = k.rider!, l = hyp(x - r.x, y - r.y) || 1, c = F.world(s, (x - r.x) / l, (y - r.y) / l); o.apply(0, 1, { c: 'hero', id: k.id, x: c[0] - s.x, y: c[1] - s.y, r: 0, h: 0, a: 0 }) })
  assert.ok(go(-9.7, 0.1, () => k.rider!.x < -9.5), 'in the cabin'); assert.equal(k.rider!.hold, 1)
  assert.ok(go(-9.7, 1.8, () => k.rider!.y > 1.6)); assert.ok(go(-5.6, 1.8, () => k.rider!.x > -5.8)); assert.equal(k.rider!.hold, 2)
  assert.ok(Math.abs(k.rider!.z - 0.375) < 0.01, 'on the hold\'s floor')
  assert.ok(go(-5.5, 0, () => k.rider!.y < 0.2)); assert.ok(go(-1, 0, () => k.rider!.x > -1.3), 'in the hold')
  assert.ok(go(-5.5, 0, () => k.rider!.x < -5.3)); assert.ok(go(-5.5, 1.8, () => k.rider!.y > 1.6)); assert.ok(go(-9.7, 1.8, () => k.rider!.x < -9.5)); assert.ok(go(-9.7, 0.1, () => k.rider!.y < 0.3)); assert.ok(go(-4, 0.1, () => !k.rider!.hold), 'and out on deck')
})

test('wading: nothing in a hand of water, 28 in a hundred at the deepest', () => {
  const { w } = make(), u = w.spawn('swordsman', 0, 0, 0), n = w.nav
  let least = 1, most = 0
  for (let k = 0; k < n.open.length; k += 3) { if (!n.open[k]) continue; u.x = n.cx(k); u.y = n.cy(k); const p = wadePace(w, u, 1, 0); least = Math.min(least, p); if (w.map.water(u.x, u.y) > -50) most = Math.max(most, p) }
  assert.ok(least >= 0.72 && least < 0.8, String(least)); assert.equal(most, 1)
})

test('a harbour mends only what lies in it, is paid again for new hurts, and launches only into a free slip', () => {
  const { w, o, F } = make(), h = F.harbour(0)!, R = w.realms[0], s = w.ships.find((q) => q.team === 0)!
  R.goldCap = R.foodCap = 1e5; R.gold = R.food = 1e4
  assert.ok(F.inHarbour(h, s)); s.hp = s.plan.hp - 400; s.hurtAt = -99
  const left = R.gold; o.apply(0, 1, { c: 'mend', s: s.id })
  assert.equal(left - R.gold, 20); assert.equal(F.canMend(s), 'Being repaired')
  s.hp -= 300; assert.equal(F.mendCost(s), 15, 'the new hurt alone'); assert.equal(F.canMend(s), null)
  o.apply(0, 1, { c: 'mend', s: s.id }); assert.equal(left - R.gold, 35); assert.ok(Math.abs(s.mend - 700) < 1e-6)
  // away from the harbour it waits, and what is paid is kept
  const at = { x: s.x, y: s.y, slip: s.slip }, far = sea(w, 0, 150), hp = s.hp
  s.x = far.x; s.y = far.y; s.slip = -1; s.landed = false
  run(w, o, () => false, 2); assert.equal(s.hp, hp); assert.ok(s.mend > 0)
  s.x = at.x; s.y = at.y; s.slip = at.slip; s.landed = true
  assert.ok(run(w, o, () => s.hp === s.plan.hp, 9)); assert.equal(s.mend, 0)
  // two on order: the second is ready after both
  w.events.length = 0
  o.apply(0, 1, { c: 'launch', k: 'troopship' }); o.apply(0, 1, { c: 'launch', k: 'scout' })
  const notes = w.events.flatMap((e) => (e.e === 'note' ? [e.text] : [])), sum = SHIPS.troopship.time + SHIPS.scout.time
  assert.ok(notes.some((t) => t.endsWith(`ready in ${sum} s`)), notes.join())
  // every slip taken: she waits, and it is said once; a boat moved out lets her in
  const free = F as unknown as { slipFree: (...a: unknown[]) => boolean }, was = free.slipFree
  free.slipFree = () => false
  const n = w.ships.length; let told = 0
  h.built = 1; run(w, o, () => false, 10, () => { for (const e of w.events) if (e.e === 'note' && e.text.startsWith('Harbour full')) told++ })
  assert.equal(w.ships.length, n); assert.equal(told, 1)
  free.slipFree = was; const out = w.ships.filter((q) => q.team === 0); out.forEach((q, i) => { const p = sea(w, 0, 120 + i * 30); q.x = p.x; q.y = p.y; q.slip = -1 })
  assert.ok(run(w, o, () => w.ships.length > n, 5)); const one = w.ships.at(-1)!; assert.ok(F.inHarbour(h, one) && hyp(one.x - h.x, one.y - h.y) < 62)
})
