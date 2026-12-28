// The game's server: gives out the built game and keeps the rooms. It runs no battle itself. Every tenth of a second it
// gathers what the players of a room ordered and hands the same turn to all; each browser works the battle out alone.
//   npm run build && npm run serve          PORT=8787 by default
import { randomBytes, randomInt } from 'node:crypto'
import fs from 'node:fs'
import http from 'node:http'
import os from 'node:os'
import path from 'node:path'
import zlib from 'node:zlib'
import { WebSocketServer, type WebSocket } from 'ws'

const PORT = +(process.env.PORT ?? 8787), DIST = path.resolve(import.meta.dirname, '../dist'), TURN_MS = 100, SEATS = 6
const TYPES: Record<string, string> = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript', '.css': 'text/css', '.json': 'application/json', '.webp': 'image/webp', '.ttf': 'font/ttf', '.m4a': 'audio/mp4', '.bin': 'application/octet-stream' }
// Compress only uncompressed text/code/json (never re-compress already-gzipped .bin or compressed .webp/.m4a).
const COMPRESS = new Set(['.html', '.js', '.css', '.json'])
const compressedCache = new Map<string, { mtime: number; br: Buffer; gz: Buffer }>()

const web = http.createServer((q, r) => {
  let p: string
  try { p = decodeURIComponent(new URL(q.url ?? '/', 'http://x').pathname) } catch { r.writeHead(400).end(); return }
  if (q.method !== 'GET' && q.method !== 'HEAD') { r.writeHead(405).end(); return }
  const f = path.join(DIST, p === '/' ? 'index.html' : p)
  if (!f.startsWith(DIST + path.sep)) { r.writeHead(403).end(); return }
  fs.stat(f, (e, s) => {
    if (e || !s.isFile()) { r.writeHead(404, { 'content-type': 'text/plain' }).end(fs.existsSync(DIST) ? 'Not found' : 'Run "npm run build" first'); return }
    const ext = path.extname(f)
    const etag = `"${s.size.toString(16)}-${Math.floor(s.mtimeMs).toString(16)}"`
    const cache = /[\\/]assets[\\/]/.test(f)
      ? 'public, max-age=31536000, immutable'
      : ext === '.html' ? 'no-cache' : 'public, max-age=86400, stale-while-revalidate=604800'
    if (q.headers['if-none-match'] === etag) {
      r.writeHead(304, { etag, 'cache-control': cache }).end()
      return
    }
    const ae = String(q.headers['accept-encoding'] ?? '')
    if (COMPRESS.has(ext) && s.size > 512 && (ae.includes('br') || ae.includes('gzip'))) {
      let cached = compressedCache.get(f)
      if (!cached || cached.mtime !== s.mtimeMs) {
        const raw = fs.readFileSync(f)
        cached = {
          mtime: s.mtimeMs,
          br: zlib.brotliCompressSync(raw, { params: { [zlib.constants.BROTLI_PARAM_QUALITY]: 6 } }),
          gz: zlib.gzipSync(raw, { level: 6 }),
        }
        compressedCache.set(f, cached)
      }
      const enc = ae.includes('br') ? 'br' : 'gzip'
      const body = enc === 'br' ? cached.br : cached.gz
      r.writeHead(200, {
        'content-type': TYPES[ext] ?? 'application/octet-stream',
        'content-length': body.length,
        'content-encoding': enc,
        vary: 'Accept-Encoding',
        etag,
        'x-content-type-options': 'nosniff',
        'cache-control': cache,
      })
      if (q.method === 'HEAD') r.end(); else r.end(body)
      return
    }
    // a part of a file (a song is streamed, and sought in): bytes=a-b, bytes=a-, bytes=-n
    const part = /^bytes=(\d*)-(\d*)$/.exec(String(q.headers.range ?? ''))
    if (part && (part[1] || part[2]) && s.size > 0) {
      const a = part[1] ? +part[1] : Math.max(0, s.size - +part[2]), b = part[1] && part[2] ? Math.min(+part[2], s.size - 1) : s.size - 1
      if (a > b || a >= s.size) { r.writeHead(416, { 'content-range': `bytes */${s.size}` }).end(); return }
      r.writeHead(206, { 'content-type': TYPES[ext] ?? 'application/octet-stream', 'content-length': b - a + 1, 'content-range': `bytes ${a}-${b}/${s.size}`, 'accept-ranges': 'bytes', etag, 'x-content-type-options': 'nosniff', 'cache-control': cache })
      if (q.method === 'HEAD') r.end(); else fs.createReadStream(f, { start: a, end: b }).pipe(r)
      return
    }
    r.writeHead(200, { 'content-type': TYPES[ext] ?? 'application/octet-stream', 'content-length': s.size, 'accept-ranges': 'bytes', etag, 'x-content-type-options': 'nosniff', 'cache-control': cache })
    if (q.method === 'HEAD') r.end(); else fs.createReadStream(f).pipe(r)
  })
})

interface Seat { id: number; key: string; name: string; side: 0 | 1; ws: WebSocket | null; gone: boolean }
interface Room { code: string; seats: Seat[]; difficulty: number; mode: string; fog: boolean; map: string; seed: number; started: boolean; turn: number; log: [number, unknown][]; now: Map<number, unknown[]>; paused: boolean; sums: Map<number, number>; apart: boolean; idle: number; song: number; songAt: number }
const rooms = new Map<string, Room>()
const LETTERS = 'ABCDEFGHJKLMNPQRSTUVWXYZ'
const code = (): string => { const c = Array.from({ length: 4 }, () => LETTERS[randomInt(LETTERS.length)]).join(''); return rooms.has(c) ? code() : c }
const say = (s: Seat, m: object) => { if (s.ws?.readyState === 1) s.ws.send(JSON.stringify(m)) }
const all = (r: Room, m: object) => { const t = JSON.stringify(m); for (const s of r.seats) if (s.ws?.readyState === 1) s.ws.send(t) }
const host = (r: Room) => r.seats.find((s) => !s.gone)
const people = (r: Room) => r.seats.map((s) => ({ id: s.id, name: s.name, side: s.side, here: !!s.ws, host: s === host(r) }))
const lobby = (r: Room) => { for (const s of r.seats) say(s, { t: 'lobby', key: s.key, lobby: { code: r.code, players: people(r), difficulty: r.difficulty, mode: r.mode, fog: r.fog, map: r.map, started: r.started, you: s.id } }) }
const setup = (r: Room, s: Seat) => ({ map: r.map, seed: r.seed, difficulty: r.difficulty, mode: r.mode, fog: r.fog, heroes: [0, 1].map((t) => r.seats.some((x) => x.side === t)), players: people(r), you: s.id })
// A room's soundtrack is one for all in it: the room keeps "which song, since when" and every game plays from that place.
let songs: number[] | null = null
const lengths = () => (songs ??= (() => { try { return (JSON.parse(fs.readFileSync(path.join(DIST, 'audio/music/list.json'), 'utf8')) as { s: number }[]).map((x) => x.s) } catch { return [] } })())
const tune = (r: Room, to?: Seat) => { const m = { t: 'song', n: r.song, ago: Date.now() - r.songAt }; if (to) say(to, m); else all(r, m) }
const clean = (n: unknown) => (typeof n === 'string' ? n.replace(/[^\p{L}\p{N} _'.-]/gu, '').trim().slice(0, 18) : '') || 'Player'

setInterval(() => {
  for (const r of rooms.values()) {
    if (!r.seats.some((s) => s.ws)) { if ((r.idle += TURN_MS) > 120_000) rooms.delete(r.code); continue }
    r.idle = 0
    if (r.started && r.song >= 0 && Date.now() - r.songAt >= lengths()[r.song] * 1000) { r.song = (r.song + 1) % lengths().length; r.songAt = Date.now(); tune(r) }
    if (!r.started || r.paused) continue
    const g = [...r.now].map(([player, cmds]) => ({ player, cmds })); r.now.clear()
    if (g.length) r.log.push([r.turn, g])
    all(r, g.length ? { t: 'turn', n: r.turn, g } : { t: 'turn', n: r.turn }); r.turn++
  }
}, TURN_MS)

const wss = new WebSocketServer({ server: web, path: '/ws', maxPayload: 64 * 1024 })
wss.on('connection', (ws) => {
  let room: Room | null = null, me: Seat | null = null, budget = 200
  const refill = setInterval(() => { budget = Math.min(200, budget + 60) }, 1000)
  const refuse = (why: string) => { ws.send(JSON.stringify({ t: 'no', why })) }
  const sit = (r: Room, s: Seat) => { if (s.ws && s.ws !== ws) s.ws.close(); s.ws = ws; s.gone = false; room = r; me = s }
  const go = (forGood: boolean) => {
    const r = room, s = me
    if (!r || !s || s.ws !== ws) return
    s.ws = null; room = me = null
    if (forGood) s.gone = true
    if (!r.started) { r.seats = r.seats.filter((x) => x !== s); if (r.seats.length) lobby(r); else rooms.delete(r.code) } else {
      all(r, { t: 'left', name: s.name, id: s.id })
      if (forGood) r.now.set(s.id, [...(r.now.get(s.id) ?? []), { c: 'away' }])
      if (r.paused) { r.paused = false; all(r, { t: 'pause', on: false, by: '' }) }
    }
  }
  ws.on('error', () => {})
  ws.on('close', () => { clearInterval(refill); go(false) })
  ws.on('message', (raw) => {
    if (budget-- <= 0) return
    let m: Record<string, unknown>
    try { m = JSON.parse(String(raw)) as Record<string, unknown> } catch { return }
    if (!m || typeof m !== 'object') return
    if (m.t === 'ping') { ws.send(JSON.stringify({ t: 'pong', at: m.at })); return }
    if (!room || !me) {
      if (m.t === 'make') {
        if (rooms.size >= 200) { refuse('The server is full'); return }
        const s: Seat = { id: 0, key: randomBytes(12).toString('hex'), name: clean(m.name), side: 0, ws: null, gone: false }
        const r: Room = { code: code(), seats: [s], difficulty: 1, mode: 'normal', fog: true, map: 'perazim', seed: randomInt(2 ** 31), started: false, turn: 0, log: [], now: new Map(), paused: false, sums: new Map(), apart: false, idle: 0, song: -1, songAt: 0 }
        rooms.set(r.code, r); sit(r, s); lobby(r)
      } else if (m.t === 'join') {
        const r = rooms.get(String(m.code ?? '').toUpperCase())
        if (!r) { refuse('There is no room with that code'); return }
        if (r.started) { refuse('That battle has already begun'); return }
        if (r.seats.length >= SEATS) { refuse('That room is full'); return }
        const s: Seat = { id: Math.max(...r.seats.map((x) => x.id)) + 1, key: randomBytes(12).toString('hex'), name: clean(m.name), side: r.seats.filter((x) => x.side === 0).length > r.seats.filter((x) => x.side === 1).length ? 1 : 0, ws: null, gone: false }
        r.seats.push(s); sit(r, s); lobby(r)
      } else if (m.t === 'again') {
        const r = rooms.get(String(m.code ?? '')), s = r?.seats.find((x) => x.key === m.key)
        if (!r || !s || s.gone) { refuse('That battle is over'); return }
        sit(r, s)
        if (r.started) { const have = typeof m.have === 'number' ? m.have : 0; say(s, { t: 'start', setup: setup(r, s), log: r.log.filter(([n]) => n >= have), turn: r.turn }); all(r, { t: 'back', name: s.name, id: s.id }); if (r.song >= 0) tune(r, s) } else lobby(r)
      }
      return
    }
    const r = room, s = me
    switch (m.t) {
      case 'side': if (!r.started && (m.side === 0 || m.side === 1)) { s.side = m.side; lobby(r) } break
      case 'level': if (!r.started && s === host(r) && [0, 1, 2].includes(m.difficulty as number)) { r.difficulty = m.difficulty as number; lobby(r) } break
      case 'mode': if (!r.started && s === host(r)) { if (['normal', 'max', 'blank'].includes(m.mode as string)) r.mode = m.mode as string; if (typeof m.fog === 'boolean') r.fog = m.fog; lobby(r) } break
      case 'start': if (!r.started && s === host(r)) { r.started = true; for (const x of r.seats) say(x, { t: 'start', setup: setup(r, x), log: [], turn: 0 }); if (lengths().length) { r.song = randomInt(lengths().length); r.songAt = Date.now(); tune(r) } } break
      case 'do': if (r.started && !r.paused && Array.isArray(m.cmds)) { const q = r.now.get(s.id) ?? []; for (const c of m.cmds.slice(0, 40)) if (c && typeof c === 'object' && (c as { c?: unknown }).c !== 'away' && q.length < 80) q.push(c); if (q.length) r.now.set(s.id, q) } break
      case 'pause': if (r.started && typeof m.on === 'boolean' && m.on !== r.paused) { r.paused = m.on; all(r, { t: 'pause', on: m.on, by: s.name }) } break
      case 'sum': {
        const k = m.tick as number, v = m.sum as number, was = r.sums.get(k)
        if (was === undefined) { r.sums.set(k, v); if (r.sums.size > 40) r.sums.delete(r.sums.keys().next().value!) } else if (was !== v && !r.apart) { r.apart = true; console.warn(`room ${r.code}: the battles differ at step ${k}`); all(r, { t: 'apart' }) }
        break
      }
      case 'leave': go(true); break
    }
  })
})
web.listen(PORT, () => {
  const near = Object.values(os.networkInterfaces()).flat().filter((a) => a && a.family === 'IPv4' && !a.internal).map((a) => `http://${a!.address}:${PORT}`)
  console.log(`Sovereign Realms  http://localhost:${PORT}\n${near.length ? 'on this network:  ' + near.join('  ') : ''}`)
})
