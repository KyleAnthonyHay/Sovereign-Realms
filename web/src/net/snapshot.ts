// The whole state of a battle as it is at one moment, to be kept and gone on with. It is written by walking everything that
// hangs on the world, the orders and the commanders, not field by field, so that what the rules get tomorrow is kept as well.
// It is read into a world freshly made from the same setup: what never changes in a battle (REBUILT, and the tables of the
// rules) is only named here and taken from there.
import { BUILDINGS, RULES, TROOPS } from '../core/rules.ts'
import { SHIPS } from '../core/ships.ts'
import type { Commander } from '../sim/ai.ts'
import { playable } from '../sim/hands.ts'
import type { World } from '../sim/world.ts'
import type { Orders } from './orders.ts'

/** goes up when this file writes something an older reader cannot read, or the other way round */
export const SNAP = 1
/** words: where in the bytes the rows of 16-bit numbers lie (start, count): packed as steps from one to the next, far smaller */
export interface Snap { v: number; text: string; bytes: Uint8Array; words: [number, number][] }
/** what is walked; `more`: what only this player's screen knows (render/seen.ts) */
export interface Roots { w: World; o: Orders; ais: Commander[]; more?: unknown }

/** made again from the map and the setup, or empty until it is asked for: named in a snapshot, never stored.
 *  The land and what stands on it from the start; the walking grid but for its walls and its slow ground; the sea and its slips;
 *  the sight's heights and its memory of single eyes (the same with it or without); the commander's chart and character;
 *  what the last step told the screen */
const REBUILT = ['w.map', 'w.solids', 'w.trees', 'w.crowns', 'w.fells', 'w.nav.open', 'w.nav.conn', 'w.nav.region', 'w.nav.hop', 'w.nav.foot', 'w.nav.size', 'w.fleet.sea', 'w.eyes.h', 'w.eyes.kept', 'w.eyes.tmp', 'w.events', 'w.shores', 'ais.0.chart', 'ais.0.p', 'ais.1.chart', 'ais.1.p']

type Any = Record<string, unknown>
const TYPED = [Uint8Array, Int8Array, Uint16Array, Int16Array, Uint32Array, Int32Array, Float32Array, Float64Array] as const
const WORDS = TYPED.indexOf(Uint16Array)
const typed = (o: object) => TYPED.findIndex((T) => o instanceof T)
const plain = (o: object) => { const p = Object.getPrototypeOf(o) as unknown; return p === Object.prototype || p === null }
/** everything that is only named: object -> name, and back */
function names(r: Roots) {
  const of = new Map<object, string>(), by = new Map<string, object>()
  const walk = (o0: unknown, n0: string) => {
    const todo: [unknown, string][] = [[o0, n0]]
    while (todo.length) {
      const [o, n] = todo.pop()!
      if (typeof o !== 'object' || o === null || of.has(o)) continue
      of.set(o, n); by.set(n, o)
      if (typed(o) >= 0 || o instanceof Map || o instanceof Set) continue
      // (from inside the sea and the chart back to the world: that is no part of them)
      for (const k of Object.keys(o)) { const v = (o as Any)[k]; if (v !== r.w && v !== r.w.nav) todo.push([v, n + '.' + k]) }
    }
  }
  walk(BUILDINGS, 'B'); walk(TROOPS, 'T'); walk(SHIPS, 'S'); walk(RULES, 'R')
  for (const p of REBUILT) { let o: unknown = r; for (const k of p.split('.')) o = (o as Any | undefined)?.[k]; if (o) walk(o, p) }
  return { of, by }
}

// A node: [kind, ...]: 0 a record [0, shape, ...values], 1 a list, 2 a Map (keys and values in turn), 3 a Set, 4 numbers in a
// row [4, type, start, length], 5 one of the battle's own classes (as 0). A value: a number, true, false or null as itself;
// '@n' node n, '#name' a named thing, '~' one of the odd ones, "'" and a text.
const ODD: Record<string, unknown> = { '~u': undefined, '~n': NaN, '~+': Infinity, '~-': -Infinity, '~0': -0 }

export function take(r: Roots): Snap {
  const { of } = names(r), ids = new Map<object, number>(), nodes: unknown[][] = [], todo: object[] = [], shapes = new Map<string, number>(), chunks: Uint8Array[] = [], words: [number, number][] = []
  let size = 0
  const put = (v: unknown): unknown => {
    if (typeof v === 'number') return v !== v ? '~n' : v === Infinity ? '~+' : v === -Infinity ? '~-' : v === 0 && 1 / v < 0 ? '~0' : v
    if (v === undefined) return '~u'
    if (v === null || typeof v === 'boolean') return v
    if (typeof v === 'string') return "'" + v
    if (typeof v !== 'object') throw new Error(`a ${typeof v} cannot be kept`)
    const n = of.get(v); if (n !== undefined) return '#' + n
    let i = ids.get(v); if (i === undefined) { i = nodes.length; ids.set(v, i); nodes.push([]); todo.push(v) }
    return '@' + i
  }
  put(r)
  for (let i = 0; i < todo.length; i++) {
    const o = todo[i], out = nodes[i], t = typed(o)
    if (t >= 0) {
      const a = o as Uint8Array, b = new Uint8Array(a.buffer, a.byteOffset, a.byteLength)
      if (t === WORDS) words.push([size, a.length])
      out.push(4, t, size, a.length); chunks.push(b); size += b.length + (-b.length & 7)
    } else if (Array.isArray(o)) { out.push(1); for (const v of o) out.push(put(v)) }
    else if (o instanceof Map) { out.push(2); for (const [k, v] of o) out.push(put(k), put(v)) }
    else if (o instanceof Set) { out.push(3); for (const v of o) out.push(put(v)) }
    else {
      const keys = Object.keys(o), k = keys.join('\n'); let s = shapes.get(k); if (s === undefined) shapes.set(k, (s = shapes.size))
      out.push(plain(o) ? 0 : 5, s); for (const q of keys) out.push(put((o as Any)[q]))
    }
  }
  const bytes = new Uint8Array(size); let at = 0; for (const c of chunks) { bytes.set(c, at); at += c.length + (-c.length & 7) }
  return { v: SNAP, words, text: JSON.stringify({ shapes: [...shapes.keys()].map((s) => (s ? s.split('\n') : [])), nodes }), bytes }
}

/** Puts a kept state into a world freshly made from the same setup. What stands at the same place in both stays the same object
 *  (so whoever holds the world, its grid or its sight goes on holding the right one). `older`: it was written under other rules:
 *  records then get what they lack from the first of their kind in the fresh world. Throws when it cannot be done; the world is then spoilt */
export function put(snap: Snap, r: Roots, older = false) {
  if (snap.v !== SNAP) throw new Error('kept in another form')
  const { shapes, nodes } = JSON.parse(snap.text) as { shapes: string[][]; nodes: (number | string | boolean | null)[][] }, { by } = names(r)
  const made: object[] = new Array<object>(nodes.length), fresh: (unknown)[] = new Array(nodes.length), like: unknown[] = new Array(nodes.length), used = new Set<object>(), known = new Uint8Array(nodes.length), todo = [0]
  // first each node's object, before anything is changed
  known[0] = 1; fresh[0] = r
  const child = (v: unknown, f: unknown, l: unknown) => { if (typeof v !== 'string' || v[0] !== '@') return; const n = +v.slice(1); if (known[n]) return; known[n] = 1; fresh[n] = f; like[n] = l; todo.push(n) }
  for (let q = 0; q < todo.length; q++) {
    const i = todo[q], n = nodes[i], f = fresh[i], free = typeof f === 'object' && f !== null && !used.has(f) ? f : null, kind = n[0]
    let o: object | null = null
    if (kind === 4) { const T = TYPED[n[1] as number]; o = free instanceof T && free.length === n[3] ? free : new T(n[3] as number) }
    else if (kind === 1) {
      o = Array.isArray(free) ? free : []
      const a = f as unknown[] | undefined, first = Array.isArray(a) ? a[0] : undefined
      for (let k = 1; k < n.length; k++) child(n[k], Array.isArray(a) ? a[k - 1] : undefined, first)
    } else if (kind === 2) {
      o = free instanceof Map ? free : new Map()
      const m = f instanceof Map ? (f as Map<unknown, unknown>) : null, first = m?.values().next().value
      for (let k = 1; k < n.length; k += 2) { child(n[k], undefined, undefined); const key = n[k]; child(n[k + 1], m?.get(typeof key === 'string' && key[0] === "'" ? key.slice(1) : key), first) }
    } else if (kind === 3) { o = free instanceof Set ? free : new Set(); for (let k = 1; k < n.length; k++) child(n[k], undefined, undefined) }
    else {
      const keys = shapes[n[1] as number]; if (keys.includes('__proto__')) throw new Error('not a kept battle')      // (it may come from another player's page)
      if (kind === 5) { if (!free || plain(free) || Array.isArray(free)) throw new Error('a part of the battle is missing'); o = free }
      else o = free && plain(free) && !Array.isArray(free) && Object.keys(free).join('\n') === keys.join('\n') ? free : {}
      for (let k = 0; k < keys.length; k++) child(n[k + 2], (f as Any | undefined)?.[keys[k]], (like[i] as Any | undefined)?.[keys[k]])
    }
    made[i] = o; used.add(o)
  }
  // what a record of older rules lacks, before the fresh ones are written over
  const lacks: [number, string, unknown][] = []
  if (older) for (const i of todo) if (nodes[i][0] === 0) {
    const l = like[i] ?? fresh[i]; if (typeof l !== 'object' || l === null || !plain(l)) continue
    const has = new Set(shapes[nodes[i][1] as number]), keys = Object.keys(l)
    if (keys.filter((k) => has.has(k)).length * 2 < has.size) continue
    for (const k of keys) if (!has.has(k)) { const v = (l as Any)[k]; if (typeof v !== 'object' || v === null) lacks.push([i, k, v]); else if (Array.isArray(v) || plain(v)) lacks.push([i, k, structuredClone(v)]) }
  }
  const get = (v: unknown): unknown => {
    if (typeof v !== 'string') return v
    const c = v[0], s = v.slice(1)
    if (c === "'") return s
    if (c === '@') return made[+s]
    if (c === '#') { const o = by.get(s); if (!o) throw new Error(`${s} is no more`); return o }
    return ODD[v]
  }
  for (const i of todo) {
    const n = nodes[i], o = made[i], kind = n[0]
    if (kind === 4) {
      const a = o as Uint8Array, b = new Uint8Array(a.buffer, a.byteOffset, a.byteLength), at = n[2] as number
      b.set(snap.bytes.subarray(at, at + b.length))
    } else if (kind === 1) { const a = o as unknown[]; a.length = 0; for (let k = 1; k < n.length; k++) a.push(get(n[k])) }
    else if (kind === 2) { const m = o as Map<unknown, unknown>; m.clear(); for (let k = 1; k < n.length; k += 2) m.set(get(n[k]), get(n[k + 1])) }
    else if (kind === 3) { const m = o as Set<unknown>; m.clear(); for (let k = 1; k < n.length; k++) m.add(get(n[k])) }
    else { const keys = shapes[n[1] as number]; for (let k = 0; k < keys.length; k++) (o as Any)[keys[k]] = get(n[k + 2]) }
  }
  // Older battles could put a siege engine in hand. Let it stand where it was.
  for (const u of r.w.units) if (u.ctrl && !playable(u)) {
    u.ctrl = null; u.hand = undefined; u.swing = -1; u.vx = u.vy = u.vz = u.jump = 0; r.o.hands.delete(u.id)
  }
  for (const rock of r.w.works.rocks) if (!rock.up) r.w.solids.remove(rock.cells)
  for (const [i, k, v] of lacks) (made[i] as Any)[k] = v
}

const PLAIN = 0x53524b31, STEPS = 0x53524b32
/** one row of bytes; and the same packed, where the browser can */
export function flat(s: Snap): Uint8Array {
  const t = new TextEncoder().encode(JSON.stringify(s.words) + '\n' + s.text), all = new Uint8Array(12 + t.length + s.bytes.length), head = new DataView(all.buffer)
  head.setUint32(0, PLAIN); head.setUint32(4, s.v); head.setUint32(8, t.length); all.set(t, 12); all.set(s.bytes, 12 + t.length)
  return all
}
export async function pack(s: Snap): Promise<Uint8Array> {
  const all = flat(s); if (typeof CompressionStream === 'undefined') return all
  new DataView(all.buffer).setUint32(0, STEPS)
  const from = all.length - s.bytes.length
  for (const [at, n] of s.words) { const a = all.slice(from + at, from + at + n * 2), d = new Uint16Array(a.buffer); for (let k = n - 1; k > 0; k--) d[k] -= d[k - 1]; all.set(a, from + at) }
  return new Uint8Array(await new Response(new Blob([all as Uint8Array<ArrayBuffer>]).stream().pipeThrough(new CompressionStream('deflate-raw'))).arrayBuffer())
}
export async function unpack(b: Uint8Array<ArrayBuffer>): Promise<Snap> {
  const mark = (x: Uint8Array) => (x.length > 12 ? new DataView(x.buffer, x.byteOffset).getUint32(0) : 0)
  const all = mark(b) === PLAIN ? b : new Uint8Array(await new Response(new Blob([b]).stream().pipeThrough(new DecompressionStream('deflate-raw'))).arrayBuffer())
  const how = mark(all); if (how !== PLAIN && how !== STEPS) throw new Error('not a kept battle')
  const d = new DataView(all.buffer, all.byteOffset), n = d.getUint32(8), t = new TextDecoder().decode(all.subarray(12, 12 + n)), cut = t.indexOf('\n'), bytes = all.slice(12 + n), words = JSON.parse(t.slice(0, cut)) as [number, number][]
  if (how === STEPS) for (const [at, c] of words) { const o = new Uint16Array(bytes.buffer, at, c); for (let k = 1; k < c; k++) o[k] += o[k - 1] }
  return { v: d.getUint32(4), words, text: t.slice(cut + 1), bytes }
}
