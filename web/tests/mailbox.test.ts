// The box where two games find each other by a code (src/net/mailbox.ts), and the seal on what lies in it (src/net/meet.ts).
import assert from 'node:assert/strict'
import { test } from 'node:test'
import { KEEP, post, type Note } from '../src/net/mailbox.ts'
import { keyOf } from '../src/net/meet.ts'
import { Rooms } from '../src/net/rooms.ts'

const box = () => { const m = new Map<string, Note>(); return { get: async (i: string) => m.get(i), set: async (i: string, n: Note) => { m.set(i, n) }, delete: async (i: string) => { m.delete(i) } } }
const id = 'ab'.repeat(16), mine = '12'.repeat(16), other = '34'.repeat(16), A = 'A'.repeat(60), B = 'B'.repeat(60)
test('a note is read by its mark, changed and taken back only by who left it, and forgotten in time', async () => {
  const b = box(), at = 1e6
  assert.deepEqual(await post({ id }, b, at), [200, '']); assert.equal((await post({ id, value: A, token: mine }, b, at))[0], 201); assert.deepEqual(await post({ id }, b, at), [200, A])
  assert.equal((await post({ id, value: B, token: other }, b, at))[0], 409); assert.equal((await post({ id, value: B }, b, at))[0], 409); assert.equal((await post({ id, value: '', token: other }, b, at))[0], 403)
  assert.equal((await post({ id, value: B, token: mine }, b, at))[0], 201); assert.deepEqual(await post({ id }, b, at), [200, B])
  assert.deepEqual(await post({ id }, b, at + KEEP * 1000 + 1), [200, '']); assert.equal((await post({ id, value: '', token: mine }, b, at))[0], 200); assert.deepEqual(await post({ id }, b, at), [200, ''])
  // (an answer has no owner: the first stands)
  assert.equal((await post({ id: other, value: A }, b, at))[0], 201); assert.equal((await post({ id: other, value: B }, b, at))[0], 409); assert.equal((await post({ id: other, value: '' }, b, at))[0], 403)
  for (const m of [null, 5, {}, { id: 'x' }, { id: '../x' }, { id, value: 7 }, { id, value: '<b>' }, { id, value: 'A'.repeat(17000) }, { id, value: A, token: 'x' }]) assert.equal((await post(m, b, at))[0], 400)
})
test('only the code opens the seal, and its mark does not tell the code', async () => {
  const a = await keyOf('K7QM2X'), b = await keyOf('K7QM2Y'), s = await a.seal({ s: 'v=0' })
  assert.match(a.id, /^[a-f0-9]{32}$/); assert.notEqual(a.id, b.id); assert.deepEqual(await a.open(s), { s: 'v=0' }); await assert.rejects(b.open(s))
  assert.equal((await post({ id: a.id, value: s }, box()))[0], 201)
})
test('a host\'s room is to be found while a place is free or someone is away, and can change its code before', () => {
  const r = new Rooms({ songs: () => [] }), sit = (hello: object) => { const got: Record<string, unknown>[] = [], w = { open: true, send: (m: string | Uint8Array) => { got.push(JSON.parse(String(m)) as Record<string, unknown>) }, close: () => { w.open = false } }, e = r.meet(w); e.hear(JSON.stringify(hello)); return { e, got } }
  const free = () => r.free; assert.equal(free(), null); const a = sit({ t: 'make', name: 'Ann', v: '1' }), first = free()!; assert.ok(first.fresh)
  r.recode(); const f = free()!; assert.notEqual(f.code, first.code); assert.equal((a.got.at(-1)!.lobby as { code: string }).code, f.code)
  const b = sit({ t: 'join', name: 'Ben', code: f.code, v: '1' }); assert.deepEqual(free(), { code: f.code, fresh: false })
  a.e.hear('{"t":"start"}'); assert.equal(free(), null); b.e.gone(); assert.equal(free()!.code, f.code)
  const c = sit({ t: 'again', code: f.code, key: (b.got[0] as { key: string }).key, v: '1' }); assert.equal(free(), null); assert.ok(c.got.some((m) => m.t === 'start'))
})
