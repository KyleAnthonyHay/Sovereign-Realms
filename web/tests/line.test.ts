import { test } from 'node:test'
import assert from 'node:assert/strict'
import { loadMap } from './load.ts'
import { World, type Event, type Unit } from '../src/sim/world.ts'
import { Orders, sum, type Cmd } from '../src/net/orders.ts'
import { GUARD, TROOPS } from '../src/core/rules.ts'

const map = loadMap()
test('a shot from the hall strikes its ceiling and a shot from overhead strikes the roof', () => {
  const w = new World(map, { seed: 5 }), b = w.realms[0].castle!, { x, y, z } = b
  const up = w.lines.trace(x, y, z + 4, 0, 0, 20), down = w.lines.trace(x, y, z + 24, 0, 0, -20)
  assert.ok(up && Math.abs(4 + up.f * 20 - 10.5) < 0.23)
  assert.ok(down && Math.abs(24 - down.f * 20 - 13.3) < 0.23)
  assert.equal(w.lines.trace(x, y, z + 4, 0, 0, 5), null)
})
test('lookout posts and sloping roof stop arrows, the open lookout and sky above the finial do not', () => {
  const w = new World(map, { seed: 5 }), b = w.buildings.find((b) => b.kind === 'tower')!, L = w.lines
  L.along(b.x, b.y, b.x, b.y)
  const at = (x: number, y: number, h: number) => L.at(b.x + x * Math.cos(b.yaw) + y * Math.sin(b.yaw), b.y + x * Math.sin(b.yaw) - y * Math.cos(b.yaw), b.z + h)
  assert.equal(at(0, 0, 24), 0); assert.ok(at(0, 0, 19)); assert.equal(at(0, 0, 13.8), 0)
  assert.ok(at(3.2, 3.2, 12.6)); assert.ok(at(0, 0, 16)); assert.equal(at(3.5, 0, 16), 0)
})
/** open level ground before the first Temple; its corner archers are gone */
const start = (o: { trees?: Float32Array; crowns?: Float32Array } = {}) => {
  const w = new World(map, { seed: 9, ...o }), q = new Orders(w), c = w.realms[0].castle!, seen: Event[] = []
  for (const u of [...w.units]) if (!u.dead) { u.stance = 'hold'; u.order = { t: 'idle' }; if (u.r.ranged) u.cool = 1e9 }
  for (const b of w.buildings) { for (const k of b.corners) k.down = true; b.guards.length = 0; b.restock = 1e9 }
  const run = (s: number, each?: () => void) => { for (let i = 0; i < Math.round(s * 20); i++) { q.step(); w.step(); each?.(); seen.push(...w.events); w.events.length = 0 } }
  const fx = Math.sin(c.yaw), fy = -Math.cos(c.yaw), at = (a: number, s = 0) => ({ x: c.hx + fx * a - fy * s, y: c.hy + fy * a + fx * s })
  const put = (k: Unit['kind'], team: number, a: number, s = 0) => { const p = at(a, s), u = w.spawn(k, team, p.x, p.y); u.cool = 0; return u }
  const pin = (u: Unit) => { const x = u.x, y = u.y; return () => { u.x = u.px = x; u.y = u.py = y; u.cool = 9; u.swing = -1; u.hp = u.r.hp } }
  return { w, q, run, at, put, pin, seen, count: (e: string) => seen.filter((v) => v.e === e).length, act: (m: Cmd) => q.apply(0, 1, m) }
}
/** a clear stretch of so many metres before the Temple */
const stretch = (g: ReturnType<typeof start>, from: number, to: number) => { for (const s of [...Array.from({ length: 21 }, (_, i) => i * 3 - 30), ...Array.from({ length: 121 }, (_, i) => i - 60)]) { const a = g.at(from, s), b = g.at(to, s); if (g.w.nav.clear(a.x, a.y, b.x, b.y) && g.w.lines.clear(a.x, a.y, g.w.map.stand(a.x, a.y) + 1.35, b.x, b.y, g.w.map.stand(b.x, b.y) + 1, 68)) return s } throw new Error('no open ground') }

test('a trunk before the mark: she steps aside to a clear line, and does not shoot into it', () => {
  const g0 = start(), s = stretch(g0, 14, 38), p = g0.at(17, s), T = new Float32Array([p.x, p.y, 0.5]), C = new Float32Array([9, 3])
  const g = start({ trees: T, crowns: C }), a = g.put('archer', 0, 14, s), e = g.put('swordsman', 1, 38, s), hold = g.pin(e)
  assert.ok(!g.w.lines.sees(a, e)); assert.ok(g0.w.lines.sees(a, e), 'without the tree it is clear')
  const x = a.x, y = a.y
  g.act({ c: 'attack', u: [a.id], id: e.id }); g.run(8, hold)
  assert.ok(Math.hypot(a.x - x, a.y - y) > 1, 'she has moved'); assert.ok(g.count('arrowHit') >= 1); assert.equal(g.seen.filter((v) => v.e === 'stuck').length, 0, 'no arrow into the trunk')
})
test('holding her place she keeps her arrow; on her own she lets that foe be and takes another', () => {
  const g0 = start(), s = stretch(g0, 14, 30), p = g0.at(16, s), T = new Float32Array([p.x, p.y, 0.5]), C = new Float32Array([9, 3])
  const g = start({ trees: T, crowns: C }), a = g.put('archer', 0, 14, s), e = g.put('swordsman', 1, 30, s), hold = g.pin(e); a.stance = 'hold'; g.w.fight.take(a, e)
  const x = a.x; g.run(4, hold); assert.ok(Math.abs(a.x - x) < 0.5); assert.equal(g.count('bow'), 0); assert.ok(g.w.lines.blind(a, e.id)); assert.equal(a.target, 0)
  const f = g.put('swordsman', 1, 28, s + 8), h2 = g.pin(f); g.run(4, () => { hold(); h2() }); assert.equal(a.target, f.id); assert.ok(g.count('arrowHit') >= 1)
})
test('an arrow stays where it struck: in the ground, in a wall of either side; its own side takes no harm', () => {
  const g = start(), own = g.w.buildings.find((b) => b.team === 0 && b.kind === 'castle')!, hp = own.hp, L = g.w.lines
  const from = { x: own.cx + Math.sin(own.yaw) * 40, y: own.cy - Math.cos(own.yaw) * 40 }
  L.along(from.x, from.y, own.cx, own.cy)
  g.w.atGround(0, from.x, from.y, g.w.map.stand(from.x, from.y) + 1.35, own.cx + 6, own.cy, 48, 1, 0)
  g.run(2); const v = g.seen.find((q) => q.e === 'stuck')!; assert.ok(v && v.e === 'stuck' && v.b === own.id, 'in the Temple wall'); assert.equal(own.hp, hp)
  const s = stretch(g, 16, 36), p = g.at(18, s), q = g.at(30, s); g.seen.length = 0; g.w.atGround(0, p.x, p.y, g.w.map.stand(p.x, p.y) + 1.35, q.x, q.y, 48, 1, 0); g.run(2)
  const d = g.seen.find((n) => n.e === 'stuck')!; assert.ok(d && d.e === 'stuck' && !d.b); assert.ok(Math.hypot(d.x - q.x, d.y - q.y) < 2)
})
test('drawing on the march she goes at a fifth of a walk, and draws longer', () => {
  const g = start(), s = stretch(g, 12, 45), a = g.put('archer', 0, 12, s), e = g.put('swordsman', 1, 40, s + 6), hold = g.pin(e), to = g.at(45, s); let slow = 9, t = 0
  g.act({ c: 'move', u: [a.id], x: to.x, y: to.y }); g.run(6, () => { hold(); if (a.swing >= 0 && !a.struck) { t += 0.05; slow = Math.min(slow, Math.hypot(a.vx, a.vy)) } })
  assert.ok(g.count('bow') >= 1); assert.ok(slow < TROOPS.archer.walk * 0.25, `${slow}`); assert.ok(t / g.count('bow') > TROOPS.archer.hitAt * 1.2, `${t}`)
})
test('a rider keeps up with a foe who runs, striking as he goes; a mounted bow stays off him and shoots at the gallop', () => {
  for (const kind of ['swordsman', 'archer'] as const) {
    const g = start(), n = g.w.nav, u = g.put(kind, 0, 10), h = g.put('horse', 0, 10, 1), e = g.put('builder', 1, 14); void n
    e.hp = 1e6; g.w.mounts.board?.(u, h); if (!u.on) { u.on = h.id; h.under = u.id }
    const far = g.at(90); g.w.give(e, { t: 'move', x: far.x, y: far.y, f: g.w.wayTo(e, far.x, far.y) }); g.run(1)
    g.act({ c: 'attack', u: [u.id], id: e.id }); let fast = 0, blows = 0, was = 1e6
    g.run(14, () => { if (e.hp < was) { blows++; was = e.hp } if (u.swing >= 0 && Math.hypot(u.vx, u.vy) > 3) fast++ })
    assert.ok(blows >= (kind === 'archer' ? 1 : 3), `${kind} ${blows}`); assert.ok(fast > 6, `${kind} rode on while he struck: ${fast}`)
  }
})
test('a longbowman strikes with the bow at one who stands before her', () => {
  const g = start(), s = stretch(g, 14, 20), a = g.put('longbowman', 0, 14, s), e = g.put('swordsman', 1, 15.4, s); let hp = e.hp; const got: number[] = []
  const x = e.x, y = e.y; a.yaw = Math.atan2(y - a.y, x - a.x); g.act({ c: 'attack', u: [a.id], id: e.id })
  g.run(4, () => { e.x = x; e.y = y; e.cool = 9; e.swing = -1; if (e.hp < hp) got.push(hp - e.hp); hp = e.hp }); assert.ok(got.length >= 3 && got.every((v) => v === 20), `${got}`); assert.equal(g.count('bow'), 0)
})
test('the engines throw farther downhill, and an ordered one halts well inside its reach', () => {
  const g = start(), c = g.put('catapult', 0, 12), S = g.w.stones, f = g.put('swordsman', 1, 30); f.x = c.x + 55; f.y = c.y; const cs = S as unknown as { can(u: Unit, m: Unit): boolean }; g.w.sight[0].fill(1)
  f.z = c.z; assert.ok(!cs.can(c, f)); f.z = c.z - 12; assert.ok(cs.can(c, f), 'twelve metres down: 56.9 m'); f.hp = 0; f.dead = g.w.time
  const b = g.w.buildings.find((q) => q.team === 1 && q.kind === 'farm')!, n = g.w.nav, D = 90; b.known[0] = true
  let at = -1; for (let a = 0; a < 24 && at < 0; a++) { const x = b.cx + Math.cos(a / 4) * D, y = b.cy + Math.sin(a / 4) * D, k = n.cell(x, y); if (n.free(k) && g.w.joined(n.region[k], g.w.region)) at = k }
  const u = g.w.spawn('catapult', 0, n.cx(at), n.cy(at)); g.act({ c: 'attack', u: [u.id], id: b.id }); let top = 0, threw = -1
  g.run(60, () => { u.hp = 450; top = Math.max(top, Math.hypot(u.vx, u.vy)); if (threw < 0 && g.w.shots.some((s) => s.from === u.id)) threw = g.w.gapTo(b, u.x, u.y) })
  assert.ok(top < TROOPS.catapult.walk + 0.3, `it rolls at a walk: ${top}`); const far = g.w.reach(50, u.z, b.z); assert.ok(threw > 0 && threw <= far * 0.935, `${threw} of ${far}`)
})
test('a tower\'s own archers have their own numbers', () => {
  const g = start(), t = g.w.buildings.find((b) => b.kind === 'tower' && b.team === 0) ?? g.w.addBuilding('tower', 0, g.at(30).x, g.at(30).y, 0, true); t.manned = 0; t.guards.length = 0; g.run(0.1)
  assert.equal(t.guards[0].hp, 125); assert.equal(GUARD.dmg, 40); assert.equal(GUARD.vsBuilding, 0.5)
})
test('a short click looses a quick shot; a longer one draws in its full time', () => {
  const time = (held: number) => { const g = start(), u = g.put('jonathan', 0, 14), M = { c: 'hero', id: u.id, x: 0, y: 0, r: 0, h: 0, a: 0, d: 20 } as const; g.act(M); g.run(0.1); g.act({ ...M, b: 1 }); g.run(held); g.act(M); let t = held; g.run(2, () => { if (!g.count('bow') && !g.w.events.some((e) => e.e === 'bow')) t += 0.05 }); return t }
  const q = time(0.05), l = time(0.3); assert.ok(Math.abs(l - 0.94) < 0.11, `${l}`); assert.ok(q < l * 0.8, `${q} ${l}`)
})
test('two browsers agree on all of it', () => {
  const play = () => { const g = start(); for (let i = 0; i < 8; i++) { g.put('archer', 0, 12, i * 1.5 - 6); g.put('swordsman', 1, 45, i * 2 - 8) } const b = g.w.buildings.find((q) => q.team === 1)!; g.act({ c: 'attack', u: g.w.units.filter((u) => !u.team && u.r.ranged).map((u) => u.id), id: b.id }); g.run(20); return sum(g.w) }
  assert.equal(play(), play())
})

test('a tower attacked: its walls take the arrows; sent at the archers on it, they do, and when they are down the order is done', () => {
  for (const top of [false, true]) {
    const g = start(), p = g.at(48, 0), n0 = g.at(0, 0), t = g.w.addBuilding('tower', 1, p.x, p.y, Math.atan2(n0.y - p.y, n0.x - p.x) + Math.PI / 2, true); t.manned = 0; g.run(0.1); t.restock = 1e9
    const us = [g.put('archer', 0, 20, -2), g.put('archer', 0, 20, 2)], hp = t.hp, n = t.guards.length
    assert.ok(n > 0)
    for (const u of us) u.hp = 1e5
    g.act({ c: 'attack', u: us.map((u) => u.id), id: t.id, ...(top ? { g: 1 as const } : {}) }); g.run(30)
    if (top) { assert.equal(t.guards.length, 0, 'the archers on it are down'); assert.ok(us.every((u) => u.order.t !== 'attack'), 'and the order done') } else { assert.ok(t.hp < hp, 'the walls are hurt'); assert.ok(us.every((u) => u.order.t === 'attack')) }
  }
})
