// The game's server: gives out the built game and keeps the rooms. It runs no battle itself. Every tenth of a second it
// gathers what the players of a room ordered and hands the same turn to all; each browser works the battle out alone.
//   npm run build && npm run serve          PORT=8787 by default
import fs from 'node:fs'
import http from 'node:http'
import os from 'node:os'
import path from 'node:path'
import zlib from 'node:zlib'
import { WebSocketServer } from 'ws'
import { AT, MOST, post, type Note } from '../src/net/mailbox.ts'
import { Rooms, TURN_MS } from '../src/net/rooms.ts'

const PORT = +(process.env.PORT ?? 8787), DIST = path.resolve(import.meta.dirname, '../dist')
const TYPES: Record<string, string> = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript', '.css': 'text/css', '.json': 'application/json', '.webmanifest': 'application/manifest+json', '.png': 'image/png', '.webp': 'image/webp', '.ttf': 'font/ttf', '.m4a': 'audio/mp4', '.bin': 'application/octet-stream' }
// Compress only uncompressed text/code/json (never re-compress already-gzipped .bin or compressed .webp/.m4a).
const COMPRESS = new Set(['.html', '.js', '.css', '.json'])
const compressedCache = new Map<string, { mtime: number; br: Buffer; gz: Buffer }>()

// Matches by code: this server keeps the rooms itself. ROOMS=0 makes it as the website is, which has only the box where the games
// find each other (site/route.ts): each match then runs on its host's computer.
const ROOMS = process.env.ROOMS !== '0', notes = new Map<string, Note>()
const held = { get: async (id: string) => notes.get(id), set: async (id: string, n: Note) => { notes.set(id, n) }, delete: async (id: string) => { notes.delete(id) } }
setInterval(() => { const now = Date.now(); for (const [id, n] of notes) if (n.until < now) notes.delete(id) }, 30_000).unref()
function box(q: http.IncomingMessage, r: http.ServerResponse) {
  const say = (n: number, t = '') => { r.writeHead(n, { 'content-type': 'text/plain', 'cache-control': 'no-store' }).end(t) }
  if (q.method === 'GET') { say(200, ROOMS ? 'rooms' : 'codes'); return }
  if (q.method !== 'POST' || q.headers['content-type'] !== 'application/json' || notes.size > 5000) { say(403); return }
  let t = ''
  q.setEncoding('utf8'); q.on('data', (c: string) => { t += c; if (t.length > MOST) { say(413); q.destroy() } })
  q.on('end', () => { let m: unknown; try { m = JSON.parse(t) } catch { say(400); return } void post(m, held).then(([n, a]) => say(n, a)) })
}

const web = http.createServer((q, r) => {
  let p: string
  try { p = decodeURIComponent(new URL(q.url ?? '/', 'http://x').pathname) } catch { r.writeHead(400).end(); return }
  if (p === AT) { box(q, r); return }
  if (q.method !== 'GET' && q.method !== 'HEAD') { r.writeHead(405).end(); return }
  const f = path.join(DIST, p === '/' ? 'index.html' : p)
  if (!f.startsWith(DIST + path.sep)) { r.writeHead(403).end(); return }
  fs.stat(f, (e, s) => {
    if (e || !s.isFile()) { r.writeHead(404, { 'content-type': 'text/plain' }).end(fs.existsSync(DIST) ? 'Not found' : 'Run "npm run build" first'); return }
    const ext = path.extname(f)
    const etag = `"${s.size.toString(16)}-${Math.floor(s.mtimeMs).toString(16)}"`
    const cache = /[\\/]assets[\\/]/.test(f)
      ? 'public, max-age=31536000, immutable'
      : ext === '.html' || ext === '.webmanifest' ? 'no-cache' : 'public, max-age=86400, stale-while-revalidate=604800'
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

/** this machine's address in the house's network (what a friend there types), not those of virtual machines or tunnels */
const homes = () => Object.entries(os.networkInterfaces()).filter(([n]) => !/vethernet|wsl|virtual|vmware|docker|tailscale|zerotier|hamachi|vpn/i.test(n)).flatMap(([, l]) => l ?? []).filter((a) => a.family === 'IPv4' && !a.internal && !a.address.startsWith('169.254.')).map((a) => a.address).sort((a, b) => +b.startsWith('192.168.') - +a.startsWith('192.168.'))
let songs: number[] | null = null
const lengths = () => (songs ??= (() => { try { return (JSON.parse(fs.readFileSync(path.join(DIST, 'audio/music/list.json'), 'utf8')) as { s: number }[]).map((x) => x.s) } catch { return [] } })())

// (the rooms themselves are src/net/rooms.ts: a player's own page can keep one too)
const rooms = new Rooms({ songs: lengths, near: homes().map((a) => `http://${a}:${PORT}`)[0], missed: +(process.env.MISSED ?? 1200), warn: (t) => console.warn(t) })
setInterval(() => rooms.beat(), TURN_MS)
const wss = new WebSocketServer(ROOMS ? { server: web, path: '/ws', maxPayload: 64 * 1024 } : { noServer: true })
wss.on('connection', (ws) => {
  const ears = rooms.meet({ send: (m) => ws.send(m), get open() { return ws.readyState === 1 }, close: () => ws.close() })
  ws.on('error', () => {})
  ws.on('close', () => ears.gone())
  ws.on('message', (raw, bytes) => { if (bytes) ears.bytes(raw as Buffer); else ears.hear(String(raw)) })
})
web.listen(PORT, () => {
  const all = homes().map((a) => `http://${a}:${PORT}`)
  console.log(`Sovereign Realms  http://localhost:${PORT}\n${all.length ? 'on this network:  ' + all.join('  ') : ''}`)
})
