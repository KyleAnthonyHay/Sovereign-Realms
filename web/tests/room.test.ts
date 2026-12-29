// The room rules (src/net/rooms.ts), kept by the server (server/server.ts) and by a host's own page (src/net/direct.ts) alike, as the original's multiplayer has them: only the host pauses, who left
// comes back with the code to his own side, sides may be drawn by lot, the host's leaving ends it.
import assert from 'node:assert/strict'
import { spawn } from 'node:child_process'
import path from 'node:path'
import { after, before, test } from 'node:test'
import WebSocket from 'ws'
import { Rooms, TURN_MS, type Ears } from '../src/net/rooms.ts'

const PORT = 18000 + (process.pid % 2000), wait = (ms: number) => new Promise((r) => setTimeout(r, ms))
type Msg = Record<string, any>
type Way = 'server' | 'page'
/** the rooms as a host's page keeps them, with lines that take a moment */
let page: Rooms, clock: ReturnType<typeof setInterval>
class One {
  got: Msg[] = []; say: (m: Msg) => void; ws: { close(): void }
  constructor(way: Way, hello: Msg) {
    const heard = (d: unknown) => { this.got.push(JSON.parse(String(d)) as Msg) }
    if (way === 'server') { const ws = this.ws = new WebSocket(`ws://127.0.0.1:${PORT}/ws`); this.say = (m) => ws.send(JSON.stringify(m)); ws.on('open', () => this.say(hello)); ws.on('message', heard); ws.on('error', () => {}); return }
    let open = true, ears: Ears; const shut = () => { if (open) { open = false; setTimeout(() => ears.gone(), 1) } }
    ears = page.meet({ get open() { return open }, send: (m) => { setTimeout(() => heard(m), 1) }, close: shut }, hello.t === 'make')
    this.ws = { close: shut }; this.say = (m) => { const t = JSON.stringify(m); setTimeout(() => { if (open) ears.hear(t) }, 1) }; this.say(hello)
  }
  last(t: string) { return this.got.filter((m) => m.t === t).pop() }
  async until(t: string, ok: (m: Msg) => boolean = () => true) { for (let i = 0; i < 100; i++) { const m = this.got.find((x) => x.t === t && ok(x)); if (m) return m; await wait(20) } throw new Error(`no ${t}; got ${this.got.slice(-4).map((m) => JSON.stringify(m).slice(0, 120)).join(' ')}`) }
}
let server: ReturnType<typeof spawn>
before(async () => { page = new Rooms({ songs: () => [] }); clock = setInterval(() => page.beat(), TURN_MS); server = spawn(process.execPath, [path.resolve(import.meta.dirname, '../server/server.ts')], { env: { ...process.env, PORT: String(PORT) }, stdio: 'ignore' }); for (let i = 0; i < 60; i++) { const ok = await new Promise<boolean>((r) => { const w = new WebSocket(`ws://127.0.0.1:${PORT}/ws`); w.on('open', () => { w.close(); r(true) }); w.on('error', () => r(false)) }); if (ok) return; await wait(100) } throw new Error('the server did not start') })
after(() => { server.kill(); clearInterval(clock) })
const two = async (way: Way) => { const a = new One(way, { t: 'make', name: 'Ann' }), code = (await a.until('lobby')).lobby.code as string, b = new One(way, { t: 'join', name: 'Ben', code }); await b.until('lobby'); return { a, b, code } }

for (const way of ['server', 'page'] as const) {
test(`${way}: a code is six of the original's letters and digits; the sides can be fixed or drawn`, async () => {
  const { a, b, code } = await two(way)
  assert.match(code, /^[A-HJKMNP-Z2-9]{6}$/)
  assert.equal(a.last('lobby')!.lobby.random, true)
  b.say({ t: 'random', on: false }); await wait(80); assert.equal(a.last('lobby')!.lobby.random, true, 'only the host decides')
  a.say({ t: 'random', on: false }); a.say({ t: 'side', side: 1, all: true })
  const l = await b.until('lobby', (m) => m.lobby.random === false && m.lobby.players[0].side === 1)
  assert.deepEqual(l.lobby.players.map((p: Msg) => p.side), [1, 0], 'the other gets the other side')
  a.say({ t: 'start' }); const s = await b.until('start'); assert.deepEqual(s.setup.players.map((p: Msg) => p.side), [1, 0])
  a.ws.close(); b.ws.close()
})
test(`${way}: only the host pauses and resumes`, async () => {
  const { a, b } = await two(way); a.say({ t: 'start' }); await b.until('turn')
  b.say({ t: 'pause', on: true }); await wait(120); assert.equal(a.last('pause'), undefined)
  a.say({ t: 'pause', on: true }); await b.until('pause', (m) => m.on === true)
  const n = b.last('turn')!.n; await wait(300); assert.equal(b.last('turn')!.n, n, 'it stands still')
  b.say({ t: 'pause', on: false }); await wait(120); assert.equal(b.last('pause')!.on, true)
  a.say({ t: 'pause', on: false }); await b.until('turn', (m) => m.n > n)
  a.ws.close(); b.ws.close()
})
test(`${way}: who left comes back with the code to his own side, and only he`, async () => {
  const { a, b, code } = await two(way); a.say({ t: 'start' }); const was = (await b.until('start')).setup.you as number
  b.say({ t: 'do', cmds: [{ c: 'x' }] }); await b.until('turn', (m) => !!m.g); b.say({ t: 'leave' }); const left = await a.until('left'); assert.equal(left.left, true); b.ws.close()
  const c = new One(way, { t: 'join', name: 'Cay', code }); assert.match((await c.until('no')).why, /only they can rejoin/)
  const d = new One(way, { t: 'join', name: 'Ben', code }), s = await d.until('start'); assert.equal(s.setup.you, was); assert.equal(s.code, code); assert.ok(s.log.length >= 1 && s.turn > 0); await a.until('back')
  // (nothing is given twice: the next turn is the one after those he was handed)
  assert.equal((await d.until('turn')).n, s.turn)
  a.say({ t: 'leave' }); assert.match((await d.until('no')).why, /host ended the match/)
  const e = new One(way, { t: 'join', name: 'Ben', code }); assert.match((await e.until('no')).why, /No match has the code/)
  for (const x of [a, c, d, e]) x.ws.close()
})
test(`${way}: a page of another build is refused with a line its player can read, whichever way he comes`, async () => {
  const a = new One(way, { t: 'make', name: 'Ann', v: '2-abc123' }), l = await a.until('lobby'), code = l.lobby.code as string
  const b = new One(way, { t: 'join', name: 'Ben', code, v: '1-abc123' }); assert.equal((await b.until('no')).why, 'Different versions: the host runs 2-abc123, this game is 1-abc123. Both players need the same build: reload the page')
  const c = new One(way, { t: 'join', name: 'Cay', code }); assert.match((await c.until('no')).why, /this game is another build/)
  const d = new One(way, { t: 'join', name: 'Dan', code, v: '2-abc123' }), k = (await d.until('lobby')).key as string; assert.equal(a.last('lobby')!.lobby.players.length, 2)
  a.say({ t: 'start' }); await d.until('start'); d.ws.close(); await a.until('left')
  const e = new One(way, { t: 'again', code, key: k, v: '3-000000' }); assert.match((await e.until('no')).why, /Different versions/)
  const f = new One(way, { t: 'again', code, key: k, v: '2-abc123' }); await f.until('start')
  for (const x of [a, b, c, d, e, f]) x.ws.close()
})
}
test('page: only the host opens a room, and the two ways say the same, word for word', async () => {
  const guest = new One('page', { t: 'join', name: 'Eve', code: 'AAAAAA' }); assert.match((await guest.until('no')).why, /No match has the code/); guest.ws.close()
  // (what is drawn by lot, the clock's numbers and the server's own address are not compared)
  const plain = (l: Msg[]) => l.filter((m) => !['turn', 'song', 'pong'].includes(m.t)).map((m) => JSON.stringify(m, (k, v: unknown) => (['key', 'code', 'seed', 'near', 'turn'].includes(k) ? undefined : v)))
  const told: string[][][] = []
  for (const way of ['server', 'page'] as const) {
    const { a, b, code } = await two(way), seen = [a, b]
    for (const m of [{ t: 'random', on: false }, { t: 'level', difficulty: 2 }, { t: 'mode', mode: 'max', fog: false }, { t: 'side', side: 1, all: true }]) { a.say(m); await wait(30) }
    b.say({ t: 'start' }); b.say({ t: 'level', difficulty: 0 }); b.say({ t: 'nonsense' }); await wait(30); a.say({ t: 'start' }); await b.until('turn')
    b.say({ t: 'do', cmds: [{ c: 'move', x: 1 }, { c: 'away' }, 7] }); const g = await a.until('turn', (m) => !!m.g); assert.deepEqual(g.g, [{ player: 1, cmds: [{ c: 'move', x: 1 }] }])
    b.ws.close(); await a.until('left'); const c = new One(way, { t: 'join', name: 'Ben', code }); seen.push(c); await c.until('start'); await a.until('back'); assert.equal((await c.until('start')).log[0][1][0].player, 1)
    a.say({ t: 'sum', tick: 5, sum: 1 }); c.say({ t: 'sum', tick: 5, sum: 2 }); await a.until('apart'); a.say({ t: 'pause', on: true }); await c.until('pause', (m) => m.on)
    a.say({ t: 'leave' }); await c.until('no'); told.push(seen.map((x) => plain(x.got))); for (const x of seen) x.ws.close()
  }
  assert.deepEqual(told[1], told[0]); assert.ok(told[0][0].length > 8)
})
