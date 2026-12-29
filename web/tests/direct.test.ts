// A match without the server: the texts the two players hand each other, the address helpers, and the host's own seat
// (src/net/invite.ts, direct.ts). The connection itself is a browser's: it is tried in one, not here.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { kindOf, seal, trim, unseal } from '../src/net/invite.ts'
import { Hearth, helpers } from '../src/net/direct.ts'
import { Room, seat, type Lobby } from '../src/net/link.ts'

const store = new Map<string, string>(), box = { getItem: (k: string) => store.get(k) ?? null, setItem: (k: string, v: string) => void store.set(k, v), removeItem: (k: string) => void store.delete(k) }
for (const k of ['sessionStorage', 'localStorage']) Object.defineProperty(globalThis, k, { value: box, configurable: true })
Object.defineProperty(globalThis, 'window', { value: globalThis, configurable: true })
const wait = (ms: number) => new Promise((r) => setTimeout(r, ms))
const SDP = 'v=0\r\no=- 1642405923658454237 2 IN IP4 127.0.0.1\r\ns=-\r\nt=0 0\r\na=group:BUNDLE 0\r\na=extmap-allow-mixed\r\na=msid-semantic: WMS\r\nm=application 9 UDP/DTLS/SCTP webrtc-datachannel\r\na=candidate:2003729751 1 udp 2113937151 cacb5add-1fda-4701-b3e4-8f322e522665.local 51458 typ host generation 0 network-cost 999\r\na=candidate:1 1 tcp 1518280447 192.168.1.2 9 typ host tcptype active\r\na=ice-pwd:example-example-example\r\na=mid:0\r\n'

test('an invite comes through a chat whole: broken lines, small letters, words around it, a link', async () => {
  const s = trim(SDP), t = await seal('invite', { c: 'K7QM2X', n: 'Ann é', v: '9-abc', s })
  assert.match(t, /^SRINVITE[A-Z2-7]+$/); assert.ok(t.length < 700, `${t.length} letters`)
  assert.ok(!/ tcp |extmap|generation/.test(s) && s.includes('cacb5add') && s.endsWith('\r\n'))
  for (const x of [t, t.toLowerCase(), t.replace(/(.{40})/g, '$1\r\n  '), `Come and play: ${t}`, `https://game.example/play/#${t}`]) { assert.equal(kindOf(x), 'invite'); assert.deepEqual(await unseal('invite', x), { c: 'K7QM2X', n: 'Ann é', v: '9-abc', s }) }
})
test('what is not whole, or the wrong one of the two, is told in words', async () => {
  const i = { c: 'K7QM2X', n: 'Ann', v: '1', s: trim(SDP) }, t = await seal('invite', i), r = await seal('reply', i)
  await assert.rejects(unseal('invite', t.slice(0, -20)), /not whole/); await assert.rejects(unseal('invite', t.slice(0, 60) + 'QQ' + t.slice(62)), /not whole/)
  await assert.rejects(unseal('reply', t), /That is an invite/); await assert.rejects(unseal('invite', r), /That is a reply/); await assert.rejects(unseal('reply', 'hello'), /no reply/)
  await assert.rejects(unseal('invite', await seal('invite', { ...i, s: 'x' })), /not whole/); assert.equal(kindOf('K7QM2X'), null)
})
test('address helpers: none by itself, a STUN server, a relay with its name and password', () => {
  assert.deepEqual(helpers('  '), []); assert.deepEqual(helpers('stun.example.org:3478'), [{ urls: 'stun:stun.example.org:3478' }])
  assert.deepEqual(helpers('stun:10.0.0.5 turn:ann:example@relay.example.org:3478?transport=tcp'), [{ urls: 'stun:10.0.0.5' }, { urls: 'turn:relay.example.org:3478?transport=tcp', username: 'ann', credential: 'example' }])
  for (const bad of ['http://x', 'turn:relay.example.org', 'stun:a b:c:d']) assert.throws(() => helpers(bad), /helper is written/)
})
test('the host at his own room: lobby, turns, orders, and an end that leaves nothing running', async () => {
  const own = new Hearth(() => [100, 200]), r = new Room(() => own.own(), { t: 'make', name: 'Ann' }); let l: Lobby | null = null, begun = false, song = -1
  r.onLobby = (x) => { l = x }; r.onStart = () => { begun = true }; r.onSong = (n) => { song = n }
  await wait(50); assert.equal(r.way, 'host'); assert.equal(l!.players[0].name, 'Ann'); assert.equal(seat(), null, 'nothing to come back to')
  r.tell({ t: 'start' }); r.tell({ t: 'level', difficulty: 2 }); await wait(500); assert.ok(begun && song >= 0); r.send({ c: 'yield' }); await wait(250)
  let turns = 0, mine = 0; for (let g; (g = r.next()); ) { turns++; for (const x of g) mine += x.cmds.length } assert.ok(turns >= 8 && mine === 1, `${turns} steps, ${mine} orders`)
  r.leave(); await wait(50); assert.equal((own as unknown as { done: boolean }).done, true)
})
