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

// (gone: he left on purpose; his side is kept, and he may come back to it, until the battle ends)
// (a state on its way from one player to another who comes back; size, at, left, sum as he gave them)
interface Ask { from: WebSocket; at: number; left: number; sum: number; size: number; parts: Buffer[]; got: number; done: (whole: boolean) => void }
const asks = new Map<number, Ask>(); let asked = 0
// So many turns are run again within a second or two; who missed more is handed the battle as it stands (at most so many bytes, within so long)
const MISSED = +(process.env.MISSED ?? 1200), STATE_MAX = 48 * 1024 * 1024, STATE_MS = 8000
interface Seat { id: number; key: string; name: string; side: 0 | 1; ws: WebSocket | null; gone: boolean }
// (v: which build the host's page is, as it names itself: src/net/version.ts)
interface Room { v: string; code: string; seats: Seat[]; difficulty: number; mode: string; fog: boolean; map: string; seed: number; random: boolean; started: boolean; turn: number; log: [number, unknown][]; now: Map<number, unknown[]>; paused: boolean; sums: Map<number, number>; apart: boolean; idle: number; song: number; songAt: number }
const rooms = new Map<string, Room>()
// (the original's codes: six of these, none of them easily taken for another)
const LETTERS = 'ABCDEFGHJKMNPQRSTUVWXYZ23456789', CODE = 6
const code = (): string => { const c = Array.from({ length: CODE }, () => LETTERS[randomInt(LETTERS.length)]).join(''); return rooms.has(c) ? code() : c }
const say = (s: Seat, m: object) => { if (s.ws?.readyState === 1) s.ws.send(JSON.stringify(m)) }
const all = (r: Room, m: object) => { const t = JSON.stringify(m); for (const s of r.seats) if (s.ws?.readyState === 1) s.ws.send(t) }
const host = (r: Room) => r.seats[0] as Seat | undefined
const people = (r: Room) => r.seats.map((s) => ({ id: s.id, name: s.name, side: s.side, here: !!s.ws, host: s === host(r) }))
const lobby = (r: Room) => { for (const s of r.seats) say(s, { t: 'lobby', key: s.key, lobby: { code: r.code, players: people(r), difficulty: r.difficulty, mode: r.mode, fog: r.fog, random: r.random, map: r.map, started: r.started, you: s.id, near } }) }
/** this machine's address in the house's network (what a friend there types), not those of virtual machines or tunnels */
const homes = () => Object.entries(os.networkInterfaces()).filter(([n]) => !/vethernet|wsl|virtual|vmware|docker|tailscale|zerotier|hamachi|vpn/i.test(n)).flatMap(([, l]) => l ?? []).filter((a) => a.family === 'IPv4' && !a.internal && !a.address.startsWith('169.254.')).map((a) => a.address).sort((a, b) => +b.startsWith('192.168.') - +a.startsWith('192.168.'))
const near = homes().map((a) => `http://${a}:${PORT}`)[0]
const setup = (r: Room, s: Seat) => ({ map: r.map, seed: r.seed, difficulty: r.difficulty, mode: r.mode, fog: r.fog, heroes: [0, 1].map((t) => r.seats.some((x) => x.side === t)), players: people(r), you: s.id })
// A room's soundtrack is one for all in it: the room keeps "which song, since when" and every game plays from that place.
let songs: number[] | null = null
const lengths = () => (songs ??= (() => { try { return (JSON.parse(fs.readFileSync(path.join(DIST, 'audio/music/list.json'), 'utf8')) as { s: number }[]).map((x) => x.s) } catch { return [] } })())
const tune = (r: Room, to?: Seat) => { const m = { t: 'song', n: r.song, ago: Date.now() - r.songAt }; if (to) say(to, m); else all(r, m) }
const build = (v: unknown) => (typeof v === 'string' ? v.replace(/[^\w.-]/g, '').slice(0, 24) : '')
const clean = (n: unknown) => (typeof n === 'string' ? n.replace(/[^\p{L}\p{N} _'.-]/gu, '').trim().slice(0, 18) : '') || 'Player'

setInterval(() => {
  for (const r of rooms.values()) {
    if (!r.seats.some((s) => s.ws)) { if ((r.idle += TURN_MS) > 600_000) rooms.delete(r.code); continue }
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
  let room: Room | null = null, me: Seat | null = null, budget = 200, waits = false, giving: Ask | null = null
  const refill = setInterval(() => { budget = Math.min(200, budget + 60) }, 1000)
  const refuse = (why: string) => { ws.send(JSON.stringify({ t: 'no', why })) }
  /** a page of another build works the battle out otherwise: refused, with a line its player can read (AVLGameMode::PreLogin) */
  const other = (r: Room, v: unknown) => { const n = build(v); if (n === r.v) return false; refuse(`Different versions: the host runs ${r.v || 'another build'}, this game is ${n || 'another build'}. Both players need the same build: reload the page`); return true }
  const sit = (r: Room, s: Seat) => { if (s.ws && s.ws !== ws) s.ws.close(); s.ws = ws; s.gone = false; room = r; me = s }
  const go = (forGood: boolean) => {
    const r = room, s = me
    if (!r || !s || s.ws !== ws) return
    s.ws = null; room = me = null
    const boss = s === host(r)
    // (the host's leaving ends it for all; who only lost the connection keeps his place)
    if (forGood && boss) { all(r, { t: 'no', why: r.started ? 'The host ended the match' : 'The host left the match' }); rooms.delete(r.code); return }
    if (forGood) s.gone = true
    if (!r.started) { r.seats = r.seats.filter((x) => x !== s); if (r.seats.length) lobby(r); else rooms.delete(r.code) } else {
      all(r, { t: 'left', name: s.name, id: s.id, left: forGood })
      if (forGood) r.now.set(s.id, [...(r.now.get(s.id) ?? []), { c: 'away' }])
      if (r.paused && boss) { r.paused = false; all(r, { t: 'pause', on: false, by: '' }) }
    }
  }
  /** a player is back at his side: the battle so far, and the room's song; from nothing he holds nobody in his hand */
  const back = (r: Room, s: Seat, have: number, plain = false) => {
    const from = plain || r.turn - have <= MISSED ? undefined : r.seats.find((x) => x !== s && x.ws?.readyState === 1)?.ws
    if (!from) { seated(r, s, have, null); return }
    // (one who missed much gets the state itself from another player's game; should it not come, the orders)
    const q = ++asked; waits = true
    const a: Ask = { from, at: 0, left: 0, sum: 0, size: 0, parts: [], got: 0, done: (whole) => { clearTimeout(late); asks.delete(q); waits = false; if (ws.readyState !== 1 || room) return; if (rooms.get(r.code) !== r) { refuse('That match is over: ask the host to start a new one'); return } seated(r, s, have, whole ? a : null) } }
    const late = setTimeout(() => a.done(false), STATE_MS); asks.set(q, a)
    from.send(JSON.stringify({ t: 'fetch', q }))
  }
  const seated = (r: Room, s: Seat, have: number, a: Ask | null) => {
    sit(r, s); if (!have || a) r.now.set(s.id, [{ c: 'away' }])
    const at = a ? a.at : have
    say(s, { t: 'start', setup: setup(r, s), log: r.log.filter(([n]) => n >= at), turn: r.turn, key: s.key, code: r.code, ...(a ? { state: { at, left: a.left, sum: a.sum, size: a.size } } : {}) }); if (a) for (const p of a.parts) ws.send(p)
    say(s, { t: 'pause', on: r.paused, by: host(r)?.name ?? '' })
    all(r, { t: 'back', name: s.name, id: s.id }); if (r.song >= 0) tune(r, s)
    for (const x of r.seats) if (!x.ws) say(s, { t: 'left', name: x.name, id: x.id, left: x.gone })
  }
  ws.on('error', () => {})
  ws.on('close', () => { clearInterval(refill); for (const a of [...asks.values()]) if (a.from === ws) a.done(false); go(false) })
  ws.on('message', (raw, bytes) => {
    // (only what was asked of him, and no more than he said)
    if (bytes) { const a = giving; if (!a) return; const b = raw as Buffer; a.parts.push(b); a.got += b.length; if (a.got >= a.size) { giving = null; a.done(a.got === a.size) } return }
    if (budget-- <= 0) return
    let m: Record<string, unknown>
    try { m = JSON.parse(String(raw)) as Record<string, unknown> } catch { return }
    if (!m || typeof m !== 'object') return
    if (m.t === 'ping') { ws.send(JSON.stringify({ t: 'pong', at: m.at })); return }
    if (waits) return
    if (!room || !me) {
      if (m.t === 'make') {
        if (rooms.size >= 200) { refuse('The server is full'); return }
        const s: Seat = { id: 0, key: randomBytes(12).toString('hex'), name: clean(m.name), side: 0, ws: null, gone: false }
        const r: Room = { v: build(m.v), code: code(), seats: [s], difficulty: 1, mode: 'normal', fog: true, random: true, map: 'perazim', seed: randomInt(2 ** 31), started: false, turn: 0, log: [], now: new Map(), paused: false, sums: new Map(), apart: false, idle: 0, song: -1, songAt: 0 }
        rooms.set(r.code, r); sit(r, s); lobby(r)
      } else if (m.t === 'join') {
        const r = rooms.get(String(m.code ?? '').toUpperCase())
        if (!r) { refuse(`No match has the code ${build(m.code).toUpperCase().slice(0, 12)}: check it with the host (their match must be open)`); return }
        if (other(r, m.v)) return
        if (r.started) {
          // (with the code he comes back to his own side, from any page of his: known by his key, else by his name)
          const free = r.seats.filter((x) => !x.ws), own = free.find((x) => x.key === m.key) ?? free.find((x) => x.name === clean(m.name))
          if (own) back(r, own, 0, m.plain === true); else refuse(free.length ? 'That side belongs to the player who left the match: only they can rejoin it' : 'The match is full: everybody in it is there')
          return
        }
        if (r.seats.length >= SEATS) { refuse('The match is full'); return }
        const s: Seat = { id: Math.max(...r.seats.map((x) => x.id)) + 1, key: randomBytes(12).toString('hex'), name: clean(m.name), side: r.seats.filter((x) => x.side === 0).length > r.seats.filter((x) => x.side === 1).length ? 1 : 0, ws: null, gone: false }
        r.seats.push(s); sit(r, s); lobby(r)
      } else if (m.t === 'again') {
        const r = rooms.get(String(m.code ?? '')), s = r?.seats.find((x) => x.key === m.key)
        if (!r || !s) { refuse('That match is over: ask the host to start a new one'); return }
        if (other(r, m.v)) return
        if (r.started) back(r, s, Number.isInteger(m.have) && (m.have as number) > 0 ? m.have as number : 0, m.plain === true); else { sit(r, s); lobby(r) }
      }
      return
    }
    const r = room, s = me
    switch (m.t) {
      // (all: the host takes North or South for his own, and the two sides change places)
      case 'side': if (!r.started && (m.side === 0 || m.side === 1)) { if (m.all === true && s === host(r)) { if (s.side !== m.side) for (const x of r.seats) x.side = x.side ? 0 : 1 } else s.side = m.side; lobby(r) } break
      case 'random': if (!r.started && s === host(r) && typeof m.on === 'boolean') { r.random = m.on; lobby(r) } break
      case 'level': if (!r.started && s === host(r) && [0, 1, 2].includes(m.difficulty as number)) { r.difficulty = m.difficulty as number; lobby(r) } break
      case 'mode': if (!r.started && s === host(r)) { if (['normal', 'max', 'blank'].includes(m.mode as string)) r.mode = m.mode as string; if (typeof m.fog === 'boolean') r.fog = m.fog; lobby(r) } break
      case 'start': if (!r.started && s === host(r)) { r.started = true; if (r.random && randomInt(2)) for (const x of r.seats) x.side = x.side ? 0 : 1; for (const x of r.seats) say(x, { t: 'start', setup: setup(r, x), log: [], turn: 0 }); if (lengths().length) { r.song = randomInt(lengths().length); r.songAt = Date.now(); tune(r) } } break
      case 'do': if (r.started && !r.paused && Array.isArray(m.cmds)) { const q = r.now.get(s.id) ?? []; for (const c of m.cmds.slice(0, 40)) if (c && typeof c === 'object' && (c as { c?: unknown }).c !== 'away' && q.length < 80) q.push(c); if (q.length) r.now.set(s.id, q) } break
      case 'pause': if (r.started && s === host(r) && typeof m.on === 'boolean' && m.on !== r.paused) { r.paused = m.on; all(r, { t: 'pause', on: m.on, by: s.name }) } break
      case 'sum': {
        const k = m.tick as number, v = m.sum as number, was = r.sums.get(k)
        if (was === undefined) { r.sums.set(k, v); if (r.sums.size > 40) r.sums.delete(r.sums.keys().next().value!) } else if (was !== v && !r.apart) { r.apart = true; console.warn(`room ${r.code}: the battles differ at step ${k}`); all(r, { t: 'apart' }) }
        break
      }
      case 'state': {
        const a = asks.get(m.q as number); if (!a || a.from !== ws || a.size) break
        const n = (v: unknown, top: number) => Number.isInteger(v) && (v as number) >= 0 && (v as number) <= top
        if (!n(m.size, STATE_MAX) || !m.size || !n(m.at, r.turn) || !n(m.left, 10) || typeof m.sum !== 'number') { a.done(false); break }
        a.size = m.size as number; a.at = m.at as number; a.left = m.left as number; a.sum = m.sum; giving = a; break
      }
      case 'leave': go(true); break
    }
  })
})
web.listen(PORT, () => {
  const all = homes().map((a) => `http://${a}:${PORT}`)
  console.log(`Sovereign Realms  http://localhost:${PORT}\n${all.length ? 'on this network:  ' + all.join('  ') : ''}`)
})
