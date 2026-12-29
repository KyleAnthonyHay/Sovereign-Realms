// Who comes back to a match under way gets the battle as it stands from another player's game, and both go on alike; should
// that not come, he is given every order since the beginning (server/server.ts, src/net/link.ts, src/net/snapshot.ts).
import assert from 'node:assert/strict'
import { spawn } from 'node:child_process'
import path from 'node:path'
import { after, afterEach, before, test } from 'node:test'
import WebSocket from 'ws'
import { Room, type Setup, type Shared } from '../src/net/link.ts'
import { Orders, sum } from '../src/net/orders.ts'
import { put, take } from '../src/net/snapshot.ts'
import { Commander } from '../src/sim/ai.ts'
import { World } from '../src/sim/world.ts'
import { loadMap } from './load.ts'

const PORT = 20000 + (process.pid % 2000), URL_ = `ws://127.0.0.1:${PORT}/ws`, wait = (ms: number) => new Promise((r) => setTimeout(r, ms)), map = loadMap()
const store = new Map<string, string>(), box = { getItem: (k: string) => store.get(k) ?? null, setItem: (k: string, v: string) => void store.set(k, v), removeItem: (k: string) => void store.delete(k) }
for (const k of ['sessionStorage', 'localStorage']) Object.defineProperty(globalThis, k, { value: box, configurable: true })
let server: ReturnType<typeof spawn>
before(async () => {
  server = spawn(process.execPath, [path.resolve(import.meta.dirname, '../server/server.ts')], { env: { ...process.env, PORT: String(PORT), MISSED: '20' }, stdio: 'ignore' })
  for (let i = 0; i < 60; i++) { const ok = await new Promise<boolean>((r) => { const w = new WebSocket(URL_); w.on('open', () => { w.close(); r(true) }); w.on('error', () => r(false)) }); if (ok) return; await wait(50) }
})
after(() => { server.kill() })
// (all pages here share one storage: one left at its table by a test that failed would hand the next test its own seat)
const open = new Set<Page>()
afterEach(() => { for (const p of open) p.room.leave(); open.clear(); store.clear() })

/** a player's page without its picture: his link and his battle */
class Page {
  w!: World; o!: Orders; ais: Commander[] = []; setup!: Setup; sums = new Map<number, number>(); began = -1; sent = false; gone = ''
  room: Room
  constructor(hello: ConstructorParameters<typeof Room>[1], gives = true) {
    const r = this.room = new Room(URL_, hello); open.add(this)
    r.onStart = (s, state) => this.start(s, state)
    r.onFetch = () => (gives && this.w ? { snap: take({ w: this.w, o: this.o, ais: this.ais }), sum: sum(this.w) } : null)
    r.onGone = (why) => { this.gone = why }
  }
  start(s: Setup, state?: Shared) {
    this.setup = s; this.w = new World(map, { difficulty: 2, seed: s.seed, trees: new Float32Array(0), heroes: s.heroes }); this.o = new Orders(this.w); this.ais = [0, 1].filter((t) => !s.players.some((p) => p.side === t)).map((t) => new Commander(this.w, t))
    if (state) { put(state.snap, { w: this.w, o: this.o, ais: this.ais }); assert.equal(sum(this.w), state.sum); this.sent = true; this.room.stands() }
    this.began = this.w.tick
  }
  run() { for (let g; this.w && (g = this.room.next()); ) { for (const { player, cmds } of g) { const p = this.setup.players.find((x) => x.id === player); if (p) for (const c of cmds) this.o.apply(p.side, player, c) } this.o.step(); this.w.step(); for (const a of this.ais) a.step(0.05); this.w.events.length = 0; if (this.w.tick % 5 === 0) this.sums.set(this.w.tick, sum(this.w)) } }
}
const play = async (ms: number, ...pages: Page[]) => { for (const t = Date.now(); Date.now() - t < ms; ) { for (const p of pages) p.run(); await wait(20) } }
const alike = (a: Page, b: Page) => { let n = 0; for (const [t, s] of b.sums) if (a.sums.has(t)) { assert.equal(s, a.sums.get(t), `step ${t}`); n++ } assert.ok(n > 3, `${n} moments compared`) }
const until = async (ok: () => boolean, what: string, ...pages: Page[]) => { for (let i = 0; i < 300; i++) { if (ok()) return; for (const p of pages) p.run(); await wait(20) } throw new Error('never: ' + what) }
/** the two come to stand at the same step, however slow the computer is just now */
const level = (a: Page, b: Page) => until(() => Math.abs(a.w.tick - b.w.tick) < 8, 'level with the other', a, b)
const begin = async (gives = true) => {
  const a = new Page({ t: 'make', name: 'Ann' }, gives); await until(() => !!a.room.lobby, 'a room')
  const b = new Page({ t: 'join', name: 'Ben', code: a.room.code }); await until(() => !!b.room.lobby, 'joined'); const key = JSON.parse(store.get('sr-seat')!) as { code: string; key: string }
  a.room.tell({ t: 'start' }); await until(() => !!a.w && !!b.w, 'begun')
  const men = (p: Page) => p.w.units.filter((u) => u.team === p.setup.players.find((x) => x.id === p.room.me)!.side && !u.r.mount && u.kind !== 'builder')
  await play(400, a, b); for (const p of [a, b]) p.room.send({ c: 'move', u: men(p).map((u) => u.id), x: 0, y: 0, a: 1 } as never)
  await play(3000, a, b); alike(a, b)
  return { a, b, key, end: (...more: Page[]) => { for (const p of [a, b, ...more]) p.room.leave() } }
}

test('the battle as it stands comes from the other player, and goes on alike', async () => {
  const { a, key, end } = await begin()
  const c = new Page({ t: 'again', ...key }); await until(() => !!c.w, 'back', a)
  assert.ok(c.sent && c.began > 40, `begun at step ${c.began}`)
  c.room.send({ c: 'move', u: c.w.units.filter((u) => u.team === 1).map((u) => u.id), x: 60, y: 40 } as never)
  await play(2500, a, c); alike(a, c); await level(a, c); end(c)
})
test('one who fell behind on an open page gets it in the place of his own', async () => {
  const { a, b, end } = await begin(), old = b.w
  const line = b.room as unknown as { url: string; ws: { close(): void } }; line.url = 'ws://127.0.0.1:9/ws'; line.ws.close(); b.sums.clear(); await play(3000, a); line.url = URL_
  await until(() => b.w !== old, 'a new battle', a); assert.ok(b.sent); await play(1500, a, b); alike(a, b); await level(a, b); end()
})
test('nobody can give it: every order since the beginning', async () => {
  const { a, key, end } = await begin(false)
  const c = new Page({ t: 'again', ...key }); await until(() => !!c.w, 'back', a); assert.ok(!c.sent); assert.equal(c.began, 0)
  await play(1500, a, c); alike(a, c); end(c)
})
test('a state that is not whole: he asks once more, for the orders', async () => {
  const { a, key, end } = await begin()
  const c = new Page({ t: 'again', ...key }), start = c.start.bind(c); c.room.onStart = (s, state) => { if (state) c.room.anew(); else start(s) }
  await until(() => !!c.w, 'back', a); assert.equal(c.began, 0); await play(1200, a, c); alike(a, c); end(c)
})

test('whom a player had in hand is remembered when he leaves, and the clock of a decided match stands', () => {
  const w = new World(loadMap(), { difficulty: 1, seed: 3 }), o = new Orders(w), u = w.units.find((q) => q.team === 0 && q.kind === 'king')!
  o.apply(0, 7, { c: 'hero', id: u.id, x: 0, y: 0, r: 0, h: 0, a: 0 }); o.drop(7); assert.equal(o.was.get(7), u.id); assert.equal(u.ctrl, null)
  for (let i = 0; i < 40; i++) w.step(); w.hurtBuilding(w.realms[1].castle!, 1e6, 0, 0); const t = w.played; for (let i = 0; i < 40; i++) w.step(); assert.equal(w.played, t); assert.ok(w.time > t)
})
