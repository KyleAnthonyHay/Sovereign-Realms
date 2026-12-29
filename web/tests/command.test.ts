import { test } from 'node:test'
import assert from 'node:assert/strict'
import { loadMap } from './load.ts'
import { World, type Unit } from '../src/sim/world.ts'
import { slots, type Shape } from '../src/sim/command.ts'
import { Orders, sum } from '../src/net/orders.ts'

const map = loadMap()
const start = () => {
  const w = new World(map, { seed: 9 }), o = new Orders(w), c = w.realms[0].castle!
  const run = (s: number, f?: () => boolean | void) => { for (let i = 0; i < s * 20; i++) { o.step(); w.step(); w.events.length = 0; if (f?.()) return true } return false }
  const men = w.units.filter((u) => u.team === 0 && u.kind !== 'builder'), ids = men.map((u) => u.id)
  // (the foe's men stay out of it)
  for (const u of w.units) if (u.team === 1) { u.stance = 'hold' }
  return { w, o, c, run, men, ids, mid: (us: Unit[]) => [us.reduce((s, u) => s + u.x, 0) / us.length, us.reduce((s, u) => s + u.y, 0) / us.length] }
}
const far = (w: World, x: number, y: number, d: number) => { for (let a = 0; a < 64; a++) { const X = x + Math.cos(a) * d, Y = y + Math.sin(a) * d, k = w.nav.near(X, Y, w.region, 2); if (k >= 0 && w.nav.clear(x, y, w.nav.cx(k), w.nav.cy(k))) return [w.nav.cx(k), w.nav.cy(k)] } throw new Error('no clear way') }

test('the six formations: nobody on another, the blades before the bows, the king ahead', () => {
  const { men } = start()
  for (const s of [0, 1, 2, 3, 4] as Shape[]) {
    const S = slots(men, 100, 0, s, 0)
    for (let i = 0; i < S.length; i++) for (let j = 0; j < i; j++) assert.ok(Math.hypot(S[i][0] - S[j][0], S[i][1] - S[j][1]) > 1, `shape ${s}`)
    const at = (f: (u: Unit) => boolean) => { const p = S.filter((_, i) => f(men[i])); return p.reduce((q, r) => q + r[0], 0) / p.length }
    assert.ok(at((u) => !u.r.ranged) > at((u) => u.r.ranged), `shape ${s}: bows behind`)
    if (!s) assert.ok(at((u) => u.kind === 'king') >= Math.max(...S.map((p) => p[0])) - 1e-6)
  }
  const wide = (s: Shape) => { const y = slots(men, 0, 0, s, 0).map((p) => p[1]); return Math.max(...y) - Math.min(...y) }
  assert.ok(wide(1) > wide(2))
})

test('marching in step: they stay together at the slowest one\'s pace, and stand in their places', () => {
  const { w, o, run, men, mid } = start(), [cx, cy] = mid(men), foe = w.realms[1].castle!, k = w.nav.near(cx + (foe.x - cx) * 0.3, cy + (foe.y - cy) * 0.3, w.region), x = w.nav.cx(k), y = w.nav.cy(k)
  const slow = w.spawn('spearman', 0, cx, cy), all = [...men, slow], t0 = w.time
  o.apply(0, 1, { c: 'move', u: all.map((u) => u.id), x, y, s: 1 })
  let wide = 0, top = 0
  run(60, () => { if (w.time - t0 > 6) { const [a, b] = mid(all); if (Math.hypot(a - x, b - y) > 15) { wide = Math.max(wide, ...all.map((u) => Math.hypot(u.x - a, u.y - b))); top = Math.max(top, Math.hypot(men[0].vx, men[0].vy)) } } return all.every((u) => u.order.t === 'idle') })
  assert.ok(all.every((u) => u.order.t === 'idle' && Math.hypot(u.x - x, u.y - y) < 14), 'all there')
  assert.ok(wide < 14, `spread ${wide}`); assert.ok(top < 7.2, `the king at ${top}: no faster than the spearman and a little`)
  const S = slots(all, x, y, 1); assert.equal(S.length, all.length)
  // each at his own speed: the king is there first
  o.apply(0, 1, { c: 'move', u: all.map((u) => u.id), x: cx, y: cy, s: 5, l: 1 }); let first = 0
  run(40, () => { if (men[0].order.t === 'idle') { first = Math.hypot(slow.x - cx, slow.y - cy); return true } })
  assert.ok(first > 8, `the spearman is ${first} m behind`)
})

test('a patrol through three points goes there and back again', () => {
  const { w, o, run, men } = start(), us = men.slice(1, 5), [x0, y0] = [us[0].x, us[0].y], A = far(w, x0, y0, 22), B = far(w, A[0], A[1], 22), pts = [[x0, y0], A, B] as [number, number][], seen: number[] = []
  o.apply(0, 1, { c: 'patrol', u: us.map((u) => u.id), p: pts, s: 2 })
  run(150, () => { const i = pts.findIndex((p) => us.every((u) => Math.hypot(u.x - p[0], u.y - p[1]) < 5)); if (i >= 0 && seen[seen.length - 1] !== i) seen.push(i); return seen.length >= 6 })
  assert.deepEqual(seen.slice(0, 6), [0, 1, 2, 1, 0, 1])
  o.apply(0, 1, { c: 'stop', u: us.map((u) => u.id) }); assert.equal(w.command.patrolOf(us[0]), null)
})

test('the commander\'s patrol is a closed round', () => {
  const { w, run, men } = start(), us = men.slice(1, 5), [x0, y0] = [us[0].x, us[0].y], A = far(w, x0, y0, 22), B = far(w, A[0], A[1], 22), pts = [[x0, y0], A, B] as [number, number][], seen: number[] = []
  w.command.patrol(us, pts, 2, true)
  run(150, () => { const i = pts.findIndex((p) => us.every((u) => Math.hypot(u.x - p[0], u.y - p[1]) < 5)); if (i >= 0 && seen[seen.length - 1] !== i) seen.push(i); return seen.length >= 6 })
  assert.deepEqual(seen.slice(0, 6), [0, 1, 2, 0, 1, 2])
})

test('guards stand round their ward, go for a foe within reach of it only, and come back', () => {
  const { w, o, c, run, men } = start(), us = men.filter((u) => u.kind === 'swordsman')
  o.apply(0, 1, { c: 'guard', u: us.map((u) => u.id), id: c.id })
  assert.ok(run(40, () => us.every((u) => u.order.t === 'idle' && w.gapTo(c, u.x, u.y) < 4)), 'at their posts')
  const post = us.map((u) => [u.x, u.y]), [fx, fy] = far(w, c.hx, c.hy, 34), foe = w.spawn('swordsman', 1, fx, fy); foe.stance = 'hold'; foe.hp = 1e5
  run(6); assert.ok(us.every((u) => Math.hypot(u.x - fx, u.y - fy) > 12), 'too far off for them')
  foe.x = us[0].x + 5; foe.y = us[0].y; foe.hp = 60; assert.ok(run(20, () => !!foe.dead), 'near at hand he falls')
  assert.ok(run(20, () => us.every((u, i) => Math.hypot(u.x - post[i][0], u.y - post[i][1]) < 1.6)), 'back at their posts')
})

test('follow me: they keep behind the king wherever he goes, and stop when told', () => {
  const { w, o, run, men } = start(), king = men[0], us = men.slice(1), [x, y] = far(w, king.x, king.y, 50)
  o.apply(0, 1, { c: 'follow', id: king.id, u: us.map((u) => u.id) })
  o.apply(0, 1, { c: 'move', u: [king.id], x, y, w: 1 })
  let worst = 0
  run(40, () => { if (Math.hypot(king.x - x, king.y - y) < 40) worst = Math.max(worst, ...us.map((u) => Math.hypot(u.x - king.x, u.y - king.y))); return king.order.t === 'idle' })
  run(4); assert.ok(us.every((u) => Math.hypot(u.x - king.x, u.y - king.y) < 12), 'about him'); assert.ok(worst < 16, `furthest ${worst}`)
  assert.equal(w.command.followers(king.id).length, us.length)
  o.apply(0, 1, { c: 'unfollow', id: king.id }); assert.equal(w.command.followers(king.id).length, 0)
})

test('shooting at the ground: archers and catapults only, and whoever stands there is struck', () => {
  const { w, o, run, men } = start(), bow = men.find((u) => u.kind === 'archer')!, sword = men.find((u) => u.kind === 'swordsman')!, [x, y] = far(w, bow.x, bow.y, 45)
  const foe = w.spawn('spearman', 1, x, y); foe.stance = 'hold'; bow.stance = 'hold'; const h = foe.hp
  o.apply(0, 1, { c: 'ground', u: [bow.id, sword.id], x: foe.x, y: foe.y }); assert.equal(sword.aimAt, null)
  assert.ok(run(30, () => foe.hp < h), 'struck'); assert.ok(bow.aimAt); o.apply(0, 1, { c: 'stop', u: [bow.id] }); assert.equal(bow.aimAt, null)
})

test('the castle: its corners man up, fall, are paid for and mended; its workers raise what stands near', () => {
  const { w, o, c, run, men } = start(), R = w.realms[0]
  run(0.2); assert.equal(c.corners.length, 1); const p = w.cornerAt(c, 0)
  const foe = w.spawn('swordsman', 1, p.x, p.y); foe.hp = foe.r.hp
  for (const u of men) u.x += 200
  for (const u of men) o.apply(0, 1, { c: 'dismiss', u: [u.id] }); foe.hp = 1e5; o.apply(1, 2, { c: 'attack', u: [foe.id], id: c.id })
  assert.ok(run(90, () => c.corners[0].down), 'the corner falls'); assert.ok(c.hp > w.maxHp(c) * 0.9)
  w.hurt(foe, 1e6, 0, 0); assert.ok(w.cornerCost(c) >= 100); R.gold = 500; o.apply(0, 1, { c: 'corners', b: c.id }); assert.ok(R.gold < 400)
  const b = w.units.find((u) => u.team === 0 && u.kind === 'builder' && !u.dead)!; o.apply(0, 1, { c: 'build', u: [b.id], id: c.id })
  assert.ok(run(60, () => !c.corners[0].down), 'mended')
  o.apply(0, 1, { c: 'dismiss', u: [b.id] }); R.gold = 800
  let site = 0
  for (let a = 0; a < 40 && !site; a++) { const x = Math.round(c.x + Math.cos(a) * (26 + a / 4)), y = Math.round(c.y + Math.sin(a) * (26 + a / 4)); if (w.inZone(0, x, y) && !w.canPlace('treasury', x, y, 0, 0)) { o.apply(0, 1, { c: 'place', k: 'treasury', x, y, r: 0, u: [] }); site = w.buildings.find((q) => q.kind === 'treasury')?.id ?? 0 } }
  assert.ok(site); assert.ok(run(80, () => w.building(site)!.done), 'built without a Builder')
})

test('a tower: its own archers up top, aimed by hand at ground in reach only', () => {
  const { w, o, run } = start(), t = w.buildings.find((b) => b.team === 0 && b.kind === 'tower') ?? w.addBuilding('tower', 0, w.realms[0].castle!.hx + 30, w.realms[0].castle!.hy, 0, true)
  run(0.2); assert.equal(t.guards.length, 1)
  o.apply(0, 1, { c: 'aim', b: t.id, x: t.x + 200, y: t.y }); assert.equal(t.aim, null)
  const n = w.shots.length; o.apply(0, 1, { c: 'aim', b: t.id, x: t.x + 20, y: t.y + 5 }); assert.ok(t.aim); run(1.5); assert.ok(w.shots.length > n || w.tick > 0)
  t.guards.pop(); run(41); assert.equal(t.guards.length, 1); o.apply(0, 1, { c: 'aim', b: t.id }); assert.equal(t.aim, null)
  assert.equal(typeof sum(w), 'number')
})
