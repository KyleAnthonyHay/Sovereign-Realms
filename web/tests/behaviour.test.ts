import { test } from 'node:test'
import assert from 'node:assert/strict'
import { loadMap } from './load.ts'
import { World, type Unit } from '../src/sim/world.ts'
import type { UnitKind } from '../src/core/rules.ts'
import { Orders } from '../src/net/orders.ts'

const map = loadMap()
/** an empty field before the first castle: only those a test puts there */
const field = () => {
  const w = new World(map, { seed: 11 }), o = new Orders(w), c = w.realms[0].castle!, notes: string[] = []
  for (const u of w.units) { u.hp = 0; u.dead = 0.01; w.forget(u.id) }
  w.units.length = 0
  for (const b of [...w.buildings]) if (b.kind !== 'castle') w.hurtBuilding(b, 1e6, 0, 0)
  // the widest open ground on the way between the castles
  const n = w.nav, d = w.realms[1].castle!; let best = [0, 0, -1]
  for (let t = 0.12; t < 0.88; t += 0.01) for (let s = -60; s <= 60; s += 6) { const l = Math.hypot(d.x - c.x, d.y - c.y), x = c.x + (d.x - c.x) * t - ((d.y - c.y) / l) * s, y = c.y + (d.y - c.y) * t + ((d.x - c.x) / l) * s; if (n.region[n.cell(x, y)] !== w.region) continue; let r = 60; for (let a = 0; a < 24; a++) { let q = 0; while (q < r && n.clear(x, y, x + Math.cos(a * 0.262) * (q + 3), y + Math.sin(a * 0.262) * (q + 3))) q += 3; r = Math.min(r, q) } if (r > best[2]) best = [x, y, r] }
  const run = (s: number, f?: () => boolean | void) => { for (let i = 0; i < Math.round(s * 20); i++) { o.step(); w.step(); for (const e of w.events) if (e.e === 'note') notes.push(e.text); w.events.length = 0; if (f?.()) return true } return false }
  const [X, Y, R] = best, put = (k: UnitKind, t: number, x: number, y: number) => w.spawn(k, t, X + x, Y + y), ids = (us: Unit[]) => us.map((u) => u.id), row = (k: UnitKind, t: number, n: number, x: number, y: number) => Array.from({ length: n }, (_, i) => put(k, t, x, y + (i - (n - 1) / 2) * 1.4))
  return { w, o, c, d, X, Y, R, run, put, ids, row, notes, gap: (a: Unit, b: { x: number; y: number }) => Math.hypot(a.x - b.x, a.y - b.y) }
}
test('the field is wide enough', () => { assert.ok(field().R >= 21, `${field().R}`) })

test('stances: who steps out how far, who stays, and who walks home', () => {
  const { w, run, put, gap } = field()
  const bold = put('swordsman', 0, -18, 0); let foe = put('builder', 1, 18, 0)
  assert.ok(run(12, () => bold.target === foe.id), 'a foe at 36 m is noticed'); assert.ok(run(20, () => !!foe.dead), 'and run down')
  run(6); assert.ok(gap(bold, { x: bold.homeX, y: bold.homeY }) < 0.1 || gap(bold, foe) < 6, 'bold ones stay where the fight ended')
  w.dismiss(bold)
  const calm = put('swordsman', 0, -20, 0); calm.stance = 'hold'; foe = put('builder', 1, 6, 0); run(3); assert.equal(calm.target, 0, 'beyond the ground he holds')
  w.dismiss(foe); foe = put('builder', 1, -6, 0); assert.ok(run(10, () => !!foe.dead), 'he steps out'); assert.ok(run(12, () => gap(calm, { x: calm.homeX, y: calm.homeY }) < 1.6 && calm.order.t === 'idle')); assert.ok(Math.hypot(calm.x - calm.homeX, calm.y - calm.homeY) < 1.6, 'and goes back')
  w.dismiss(calm)
  const bow = put('archer', 0, -18, 0), x = bow.x; bow.stance = 'hold'; foe = put('builder', 1, 17, 0); run(5); assert.equal(foe.hp, foe.r.hp); assert.equal(bow.x, x, 'a holding bow does not move')
  bow.stance = 'aggressive'; assert.ok(run(12, () => foe.hp < foe.r.hp || !!foe.dead), 'a bold one steps up to her reach'); assert.ok(bow.x > x + 1)
})
test('friends come to help, bows share out their marks, and one ordered at a wall fights off who strikes him and goes on', () => {
  const { w, o, run, put, ids, row, gap, c } = field()
  const a = put('swordsman', 0, 0, 0), b = put('swordsman', 0, -18, 4); b.stance = 'defensive'
  const foe = put('spearman', 1, 1.8, 0); assert.ok(run(8, () => b.target === foe.id && gap(b, foe) < 3), 'the friend came')
  for (const u of [a, b, foe]) w.dismiss(u)
  const bows = row('archer', 0, 6, -12, 0), marks = row('builder', 1, 3, 12, 0); run(0.6)
  const on = marks.map((m) => bows.filter((q) => q.target === m.id).length); assert.ok(on.filter((n) => n > 0).length >= 2, `on each: ${on}`)
  for (const u of [...bows, ...marks]) w.dismiss(u)
  const men = Array.from({ length: 2 }, (_, i) => w.spawn('swordsman', 1, c.hx + 6 + i * 2, c.hy + (c.hy - c.y) * 0.4)); o.apply(1, 2, { c: 'attack', u: ids(men), id: c.id })
  run(6); const guard = w.spawn('swordsman', 0, men[0].x + 1, men[0].y + 1); guard.hp = 90
  assert.ok(run(8, () => men.some((m) => m.target === guard.id)), 'turned on him'); assert.ok(run(20, () => !!guard.dead)); const hp = c.hp + c.corners.reduce((s, q) => s + q.hp, 0); run(8)
  assert.ok(men.some((m) => m.order.t === 'attack' && m.order.id === c.id) && c.hp + c.corners.reduce((s, q) => s + q.hp, 0) < hp, 'and on with the wall')
})
test('an archer shoots as she walks and does not stop for it; her arrow strikes whoever stands in its way', () => {
  const { w, o, run, put, ids, X, Y } = field()
  const bow = put('archer', 0, -18, -8), foe = put('spearman', 1, 0, 14); foe.stance = 'hold'; foe.hp = 5000; w.sight[0].fill(1)
  o.apply(0, 1, { c: 'move', u: ids([bow]), x: X + 14, y: Y - 8 }); let still = 0
  run(14, () => { if (bow.order.t === 'move' && Math.hypot(bow.vx, bow.vy) < 0.5) still++; if (Math.hypot(foe.x - X, foe.y - Y - 14) > 3) { foe.x = X; foe.y = Y + 14 } return bow.order.t === 'idle' })
  assert.ok(foe.hp < 5000, 'struck on the way'); assert.ok(still < 8, `stood ${still} steps`)
  w.dismiss(foe); w.dismiss(bow)
  const J = put('jonathan', 0, 0, 0), far = put('builder', 1, 14, 0), mid = put('builder', 1, 11, 0), own = put('builder', 0, 5, 0); put('builder', 0, 12, 8); run(0.3); far.hp = mid.hp = 1000; J.stance = 'hold'
  o.apply(0, 1, { c: 'attack', u: ids([J]), id: far.id }); run(2.2); assert.ok(mid.hp < 1000, 'the one between takes it'); assert.equal(far.hp, 1000); assert.equal(own.hp, own.r.hp, 'not one of her own')
})
test('higher ground lengthens a bow', () => { const { w } = field(); assert.equal(w.reach(30, 0, 0), 30); assert.equal(w.reach(30, 5.5, 0), 33); assert.equal(w.reach(30, 90, 0), 39); assert.equal(w.reach(30, 0, 9), 30) })

test('one order after another: together to the first, then to the second, then at the foe', () => {
  const { w, o, run, ids, row, put, X, Y } = field()
  const us = [...row('swordsman', 0, 4, -14, 0), ...row('spearman', 0, 2, -16, 0)], u = ids(us), foe = put('builder', 1, 16, 16); foe.hp = 300; w.sight[0].fill(0)
  o.apply(0, 1, { c: 'patrol', u, p: [[X, Y], [X - 10, Y]] }); run(1)
  o.apply(0, 1, { c: 'move', u, x: X, y: Y - 12, q: 1 }); assert.equal(w.command.patrolOf(us[0]), null, 'the patrol ends')
  o.apply(0, 1, { c: 'move', u, x: X + 14, y: Y - 10, q: 1, s: 1 }); o.apply(0, 1, { c: 'attack', u, id: foe.id, q: 1 })
  const at: string[] = [], near = (x: number, y: number) => us.every((q) => Math.hypot(q.x - x, q.y - y) < 6)
  assert.ok(run(60, () => { if (!at.length && near(X, Y - 12)) at.push('a'); if (at.length === 1 && near(X + 14, Y - 10)) at.push('b'); return !!foe.dead }), 'the foe falls at last'); assert.deepEqual(at, ['a', 'b'])
  assert.ok(run(6, () => !w.command.chainOf(us[0])), 'nothing left to do')
})
test('ordered at a foe far off they come in their formation and break off near him', () => {
  const { w, o, run, ids, row, put } = field()
  const us = row('swordsman', 0, 8, -20, 0), foe = put('builder', 1, 20, 0); foe.hp = 2000
  o.apply(0, 1, { c: 'attack', u: ids(us), id: foe.id, s: 1 }); run(1.5)
  assert.ok(w.command.approachOf(us[0]), 'on the march'); assert.ok(us.every((u) => u.order.t === 'move')); let wide = 0
  run(12, () => { const x = us.map((u) => u.x), on = us.filter((u) => u.order.t === 'move').length; if (on === 8 && w.tick % 10 === 0) wide = Math.max(wide, Math.max(...x) - Math.min(...x)); return on === 0 })
  assert.ok(wide < 9, `strung out over ${wide} m`); assert.ok(run(8, () => foe.hp < 2000)); assert.ok(run(4, () => new Set(us.map((u) => u.place)).size >= 6), 'each has his own place round him')
})
test('besiegers have places all round the walls', () => {
  const { w, o, run, ids, X, Y, row } = field(), b = w.addBuilding('farm', 1, X + 6, Y, 0, true); b.hp = 1e6
  const us = row('swordsman', 0, 24, -18, 0); w.sight[0].fill(1); o.apply(0, 1, { c: 'attack', u: ids(us), id: b.id }); run(25)
  const k = us.filter((u) => w.gapTo(b, u.x, u.y) <= 2.2); assert.ok(k.length >= 18, `${k.length} at the wall`)
  for (const u of k) for (const v of k) if (u !== v) assert.ok(Math.hypot(u.x - v.x, u.y - v.y) > 0.6)
})
test('platoons: a leader, one stance, the flag for recruits, the guard of a platoon, and the King back at its head', () => {
  const { w, o, c, run, put, ids, row, notes, gap } = field()
  const us = row('swordsman', 0, 4, 0, 0), king = put('king', 0, 2, 0), P = w.platoons
  o.apply(0, 1, { c: 'platoon', u: ids(us), n: 2 }); assert.equal(P.leader(0, 2), us[0], 'the longest-serving'); o.apply(0, 1, { c: 'pstance', n: 2, s: 'defensive' })
  o.apply(0, 1, { c: 'platoon', u: [king.id], n: 2 }); assert.equal(P.leader(0, 2), king); assert.equal(king.stance, 'defensive')
  o.apply(0, 1, { c: 'lead', id: us[1].id }); assert.equal(P.leader(0, 2), king, 'nobody takes it from him')
  o.apply(0, 1, { c: 'flag', n: 2 }); c.queue.push('builder'); const yard = w.addBuilding('barracks', 0, c.hx + 30, c.hy + 12, 0, true); yard.queue.push('swordsman'); yard.train = 0.999; run(1)
  const fresh = w.units[w.units.length - 1]; assert.equal(fresh.platoon, 2); assert.equal(w.command.following(fresh), king.id, 'the recruit falls in behind the leader')
  const watch = row('spearman', 0, 3, -8, 0); o.apply(0, 1, { c: 'guard', u: ids(watch), id: 0, n: 2 }); assert.equal(w.command.guarding(watch[0]), king.id)
  w.hurt(king, 1e6, 1, 0); run(0.6); assert.ok(notes.includes('The leader of platoon 2 has fallen'), notes.join()); assert.equal(P.leader(0, 2), null); assert.ok(us.some((u) => u.id === w.command.guarding(watch[0])), 'the ring passes to another')
  run(101); const risen = w.units.find((u) => u.kind === 'king' && u.team === 0 && !u.dead)!; assert.equal(risen.platoon, 2); assert.equal(P.leader(0, 2), risen)
  o.apply(0, 1, { c: 'disband', n: 2 }); assert.equal(us[0].platoon, 0); assert.equal(P.flag[0], 0); assert.ok(gap(us[0], us[1]) < 40)
})
test('a platoon keeps together: whoever stands off runs to its fight; the played hero has the free ones with him', () => {
  const { w, o, run, put, ids, row, gap } = field()
  const near = row('swordsman', 0, 3, -2, 0), off = put('swordsman', 0, -20, 0), all = [...near, off]; o.apply(0, 1, { c: 'platoon', u: ids(all), n: 1 }); run(1)
  off.r = { ...off.r, acquire: 5 }      // (he does not see it for himself)
  const foe = put('spearman', 1, 14, 0); foe.hp = 4000; assert.ok(run(14, () => gap(off, foe) < 10), 'he came'); w.dismiss(foe); run(3)
  const j = put('jonathan', 0, 0, -6); o.apply(0, 1, { c: 'platoon', u: [j.id], n: 1 }); assert.equal(w.platoons.leader(0, 1), j)
  const hero = (x: number) => o.apply(0, 1, { c: 'hero', id: j.id, x, y: 0, r: 0, h: 0, a: 0 }); hero(0); run(1); assert.equal(w.command.followers(j.id).length, 4)
  o.apply(0, 1, { c: 'call', id: j.id, u: [], on: 0 }); run(2); assert.equal(w.command.followers(j.id).length, 0, 'told to stay'); o.apply(0, 1, { c: 'call', id: j.id, u: [], on: 1 }); assert.equal(w.command.followers(j.id).length, 4)
  o.apply(0, 1, { c: 'move', u: [off.id], x: off.x - 6, y: off.y }); run(5); assert.equal(w.command.following(off), 0, 'one sent away is left to it')
})
test('men on foot jump low ledges, and step off them', () => {
  const { w, o, run } = field(), n = w.nav
  let from = -1, to = -1
  for (let k = 0; k < n.n * n.n && from < 0; k++) for (const s of [1, -1, n.n, -n.n]) { const q = k + s, a = k - s, b = q + s; if (n.ledge(k, q) === 1 && n.region[k] === w.region && n.free(q) && n.steps(a, k) && n.steps(q, b) && !n.clear(n.cx(a), n.cy(a), n.cx(b), n.cy(b)) && Math.abs(w.map.stand(n.cx(q), n.cy(q)) - w.map.stand(n.cx(k), n.cy(k))) > 0.65) { from = a; to = b; break } }
  assert.ok(from >= 0, 'a ledge on this map')
  const u = w.spawn('swordsman', 0, n.cx(from), n.cy(from)); let top = 0
  o.apply(0, 1, { c: 'move', u: [u.id], x: n.cx(to), y: n.cy(to) }); const up = run(20, () => { top = Math.max(top, u.jump); return u.order.t === 'idle' })
  assert.ok(up && Math.hypot(u.x - n.cx(to), u.y - n.cy(to)) < 1.5, `he is ${Math.hypot(u.x - n.cx(to), u.y - n.cy(to)).toFixed(1)} m off`)
  o.apply(0, 1, { c: 'move', u: [u.id], x: n.cx(from), y: n.cy(from) }); assert.ok(run(20, () => u.order.t === 'idle' && Math.hypot(u.x - n.cx(from), u.y - n.cy(from)) < 1.5), 'and down again')
})
test('one who is sent away is nobody\'s loss, and Jonathan does not rise again', () => {
  const { w, o, run, put } = field(), j = put('jonathan', 0, 0, 0), lost = w.realms[0].lost, killed = w.realms[1].killed
  o.apply(0, 1, { c: 'dismiss', u: [j.id] }); assert.ok(j.dead); assert.equal(w.realms[0].lost, lost); assert.equal(w.realms[1].killed, killed); run(110); assert.ok(!w.units.some((u) => u.kind === 'jonathan'))
})
test('recruits wait in ranks in the yard, facing out', () => {
  const { w, run, c } = field(), b = w.addBuilding('barracks', 0, c.hx + 30, c.hy + 12, 0.5, true)
  for (let i = 0; i < 5; i++) { b.queue.push('swordsman'); b.train = 0.999; run(6) }
  run(12); const us = w.units.filter((u) => u.kind === 'swordsman'); assert.equal(us.length, 5)
  assert.ok(us.every((u) => u.order.t === 'idle' && w.gapTo(b, u.x, u.y) === 0), us.map((u) => w.gapTo(b, u.x, u.y).toFixed(1)).join()); for (const u of us) for (const v of us) if (u !== v) assert.ok(Math.hypot(u.x - v.x, u.y - v.y) > 1)
})

test('one in a pocket from which there is no way is taken back to the last good ground, a played one sooner', () => {
  const { w, o, run, put, gap } = field(), n = w.nav, k = n.region.findIndex((g, i) => g > 0 && !w.joined(g, w.region) && n.free(i))
  assert.ok(k >= 0, 'the mountain has such ledges')
  for (const played of [false, true]) {
    const u = put('king', 0, 0, 0); run(0.5)
    const was = { x: u.x, y: u.y }
    if (played) o.apply(0, 0, { c: 'hero', id: u.id, x: 0, y: 0, r: 0, h: 0, a: 0 })
    u.x = u.px = n.cx(k); u.y = u.py = n.cy(k); u.z = w.map.stand(u.x, u.y)
    run(played ? 5 : 18); assert.ok(gap(u, was) > 5, 'not at once')
    assert.ok(run(4, () => gap(u, was) < 2), 'he is back')
    w.dismiss(u); w.forget(u.id); w.units.splice(w.units.indexOf(u), 1)
  }
})
