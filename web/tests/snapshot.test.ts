// A battle gone on with from its kept state must be the same as one that was never put away.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { RULES } from '../src/core/rules.ts'
import { Orders, sum, type Cmd } from '../src/net/orders.ts'
import { flat, pack, put, take, unpack } from '../src/net/snapshot.ts'
import { Commander } from '../src/sim/ai.ts'
import { World } from '../src/sim/world.ts'
import { loadMap } from './load.ts'

const map = loadMap(), trees = new Float32Array(Array.from({ length: 12 }, (_, i) => [map.meta.teams[0].start[0] + 6 + (i % 4) * 2, map.meta.teams[0].start[1] + 6 + (i >> 2) * 2, 0.6]).flat())
const seat = () => { const w = new World(map, { difficulty: 2, seed: 77, trees, fells: new Float32Array(trees.length / 3).fill(5), heroes: [true, false] }), o = new Orders(w); o.dev = true; return { w, o, ais: [new Commander(w, 1)] } }
test('an engine kept in hand is released, and new control orders cannot take it', () => {
  const a = seat(), c = a.w.realms[0].castle!, u = a.w.spawn('catapult', 0, c.hx, c.hy)
  const cmd = { c: 'hero', id: u.id, x: 1, y: 0, r: 0, h: 1, a: 0 } as const
  u.ctrl = { x: 1, y: 0, run: false, hit: true, alt: false, yaw: 0, far: 30, k: 0, look: false, eyes: false, aim: null }
  u.swing = 0.2; a.o.hands.set(u.id, 0)
  const b = seat(); put(take(a), b)
  const kept = b.w.unit(u.id)!
  assert.equal(kept.ctrl, null); assert.equal(kept.swing, -1); assert.equal(b.o.hands.has(u.id), false)
  b.o.apply(0, 0, cmd); b.w.hands.jump(kept)
  assert.equal(kept.ctrl, null); assert.equal(kept.vz, 0)
})
type Seat = ReturnType<typeof seat>
const step = (s: Seat, cmds: Cmd[]) => { for (const c of cmds) s.o.apply(0, 0, JSON.parse(JSON.stringify(c)) as Cmd); s.o.step(); s.w.step(); for (const a of s.ais) a.step(0.05); s.w.events.length = 0 }
/** a player who does a little of everything: works, recruits, ships, a guard, a patrol, a hero in hand, a horse */
const orders = (w: World, i: number): Cmd[] => {
  if (i % 50) return i > 2400 && i < 7600 && i % 7 === 0 ? w.units.filter((u) => u.team === 0 && u.kind === 'king' && !u.dead).map((k): Cmd => ({ c: 'hero', id: k.id, x: i % 900 < 450 ? 0.5 : -0.5, y: i % 700 < 350 ? 0.6 : -0.6, r: 1, h: i % 35 === 0 ? 1 : 0, a: (i % 628) / 100 })) : []
  const mine = w.units.filter((u) => u.team === 0 && !u.dead), of = (k: string) => mine.filter((u) => u.kind === k).map((u) => u.id), men = [...of('swordsman'), ...of('archer')], c = w.realms[0].castle, ships = w.ships.filter((s) => s.team === 0 && !s.dead), n = i / 50
  if (!c) return []
  if (n === 2) return [{ c: 'fell', u: of('builder'), i: 3 }, { c: 'claim', i: 1, u: of('builder'), q: 1 }, { c: 'dev', k: 'rich', u: [] }]
  if (n === 4 || n === 30) return [{ c: 'dev', k: 'horse', u: [] }, { c: 'dev', k: 'lion', u: [] }, ...(['builder', 'builder', 'spy'] as const).map((k): Cmd => ({ c: 'train', b: c.id, k }))]
  if (n === 6) return [{ c: 'platoon', u: men, n: 2 }, { c: 'pform', n: 2, s: 2 }]
  if (n === 8) return [{ c: 'patrol', u: men.slice(0, 3), p: [[-40, 150], [20, 120]] }, { c: 'launch', k: 'scout' }]
  if (n === 12 && ships[0]) return [{ c: 'board', u: men, s: ships[0].id }, { c: 'launch', k: 'galleon' }]
  if (n > 40 && n % 40 === 0) return [{ c: 'cruise', s: ships.map((s) => s.id), x: (n % 80) * 4 - 330, y: 330 }, { c: 'cruise', s: ships.map((s) => s.id), x: 330, y: 300 - n, q: 1 }]
  if (n === 45 && ships[0]) return [{ c: 'dock', s: ships[0].id }]
  if (n % 60 === 20) return w.buildings.filter((b) => b.team === 0 && b.done).flatMap((b): Cmd[] => [{ c: 'upgrade', b: b.id }, ...(b.kind === 'barracks' ? [{ c: 'train', b: b.id, k: 'swordsman', n: 5 } as const] : [])])
  if (n % 60 === 25) for (let r = 24; r < 70; r += 6) for (let a = 0; a < 12; a++) { const x = c.cx + Math.round(r * [1, .87, .5, 0, -.5, -.87, -1, -.87, -.5, 0, .5, .87][a]), y = c.cy + Math.round(r * [0, .5, .87, 1, .87, .5, 0, -.5, -.87, -1, -.87, -.5][a]), k = n < 60 ? 'barracks' : 'tower'; if (!w.canPlace(k, x, y, 0, 0)) return [{ c: 'place', k, x, y, r: 0, u: of('builder') }] }
  if (n % 70 === 50) return [{ c: 'move', u: men, x: -36, y: -200, a: 1, q: 1 }]
  return []
}

test('a battle with a commander, ships and works goes on from its state as if it had never been put away', async () => {
  const a = seat(), MIN = 1200, kept: { at: number; b: Seat }[] = []
  // kept at four moments: early, with ships under way, late; the last from the third's own, kept again
  for (let i = 0; i < 12 * MIN && a.w.over < 0; i++) {
    const c = orders(a.w, i)
    step(a, c); for (const k of kept) step(k.b, c)
    if (i % 100 === 0) for (const k of kept) assert.equal(sum(k.b.w), sum(a.w), `kept at ${k.at}, step ${i}`)
    if ([700, 3 * MIN + 11, 6 * MIN + 337].includes(i)) { const s = await unpack(await pack(take(a)) as Uint8Array<ArrayBuffer>), b = seat(); put(s, b); assert.equal(sum(b.w), sum(a.w)); const t = take(b); assert.equal(t.text, take(a).text, 'and kept again it is the same'); assert.deepEqual(t.bytes, s.bytes); kept.push({ at: i, b }) }
  }
  assert.equal(kept.length, 3)
  const did = [a.w.ships.length, a.w.treeUp.filter((q) => !q).length, a.w.realms[0].trained, a.w.realms[1].trained]; assert.ok(did[0] > 2 && did[1] > 0 && did[2] > 2 && did[3] > 10, `enough went on in it: ${did}`)
  // (not only what the sum tells: everything, but for one constant they share or not)
  const all = (s: Seat) => JSON.stringify([s.w.units.map((u) => ({ ...u, r: 0 })), s.w.buildings.map((q) => ({ ...q, inner: [...q.inner] })), s.w.realms.map((r) => ({ ...r, castle: r.castle?.id })), s.w.shots])
  for (const k of kept) assert.equal(all(k.b), all(a), `kept at ${k.at}`)
})
test('a state written under other rules is still taken, and what is new gets its first value', async () => {
  const a = seat(); for (let i = 0; i < 1500; i++) step(a, orders(a.w, i))
  // (as if units had since got a new number and a building a new list; the same without packing)
  for (const u of a.w.units) delete (u as { letGo?: number }).letGo
  const b = seat(); put(await unpack(flat(take(a)) as Uint8Array<ArrayBuffer>), b, true)
  assert.ok(b.w.units.every((u) => typeof u.letGo === 'number')); for (let i = 1500; i < 2500; i++) step(b, orders(b.w, i))
  assert.ok(b.w.units.every((u) => Number.isFinite(u.x) && Number.isFinite(u.hp))); assert.equal(b.w.realms[0].goldCap, a.w.realms[0].goldCap); assert.ok(RULES.gold > 0)
  assert.throws(() => put({ ...take(a), v: 99 }, seat()))
})
