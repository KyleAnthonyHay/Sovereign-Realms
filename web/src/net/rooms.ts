// The rooms: who sits where, and the turns. It gathers what the players of a room ordered ten times a second and hands the
// same turn to all; it runs no battle. One piece of code for both ways to host: the game's server (server/server.ts) and a
// player's own page (src/net/direct.ts). It knows nothing of sockets, files or the page: each player is a `Wire`.

export const TURN_MS = 100
const SEATS = 6
/** a player's connection, as the rooms see it */
export interface Wire { send(m: string | Uint8Array): void; readonly open: boolean; close(): void }
export interface Setting {
  /** how long each song of the soundtrack is, seconds (none: the room has no song of its own) */
  songs: () => number[]
  /** this machine's address in the house's network, if it is known */
  near?: string
  /** so many turns are run again within a second or two; who missed more is handed the battle as it stands */
  missed?: number
  warn?: (t: string) => void
}
export interface Ears { hear(text: string): void; bytes(b: Uint8Array): void; gone(): void }

// (gone: he left on purpose; his side is kept, and he may come back to it, until the battle ends)
// (a state on its way from one player to another who comes back; size, at, left, sum as he gave them)
interface Ask { from: Wire; at: number; left: number; sum: number; size: number; parts: Uint8Array[]; got: number; done: (whole: boolean) => void }
// (a state is at most so many bytes, within so long)
const STATE_MAX = 48 * 1024 * 1024, STATE_MS = 8000
interface Seat { id: number; key: string; name: string; side: 0 | 1; ws: Wire | null; gone: boolean }
// (v: which build the host's page is, as it names itself: src/net/version.ts)
interface Room { v: string; code: string; seats: Seat[]; difficulty: number; mode: string; fog: boolean; map: string; seed: number; random: boolean; started: boolean; turn: number; log: [number, unknown][]; now: Map<number, unknown[]>; paused: boolean; sums: Map<number, number>; apart: boolean; idle: number; song: number; songAt: number }
// (the original's codes: six of these, none of them easily taken for another)
const LETTERS = 'ABCDEFGHJKMNPQRSTUVWXYZ23456789', CODE = 6
/** a whole number under n, by the machine's own chance */
const dice = (n: number) => { const a = new Uint32Array(1), top = 2 ** 32 - (2 ** 32 % n); do crypto.getRandomValues(a); while (a[0] >= top); return a[0] % n }
const secret = () => [...crypto.getRandomValues(new Uint8Array(12))].map((b) => b.toString(16).padStart(2, '0')).join('')
const say = (s: Seat, m: object) => { if (s.ws?.open) s.ws.send(JSON.stringify(m)) }
const all = (r: Room, m: object) => { const t = JSON.stringify(m); for (const s of r.seats) if (s.ws?.open) s.ws.send(t) }
const host = (r: Room) => r.seats[0] as Seat | undefined
const people = (r: Room) => r.seats.map((s) => ({ id: s.id, name: s.name, side: s.side, here: !!s.ws, host: s === host(r) }))
const setup = (r: Room, s: Seat) => ({ map: r.map, seed: r.seed, difficulty: r.difficulty, mode: r.mode, fog: r.fog, heroes: [0, 1].map((t) => r.seats.some((x) => x.side === t)), players: people(r), you: s.id })
const build = (v: unknown) => (typeof v === 'string' ? v.replace(/[^\w.-]/g, '').slice(0, 24) : '')
const clean = (n: unknown) => (typeof n === 'string' ? n.replace(/[^\p{L}\p{N} _'.-]/gu, '').trim().slice(0, 18) : '') || 'Player'
// A room's soundtrack is one for all in it: the room keeps "which song, since when" and every game plays from that place.
const tune = (r: Room, to?: Seat) => { const m = { t: 'song', n: r.song, ago: Date.now() - r.songAt }; if (to) say(to, m); else all(r, m) }

export class Rooms {
  private readonly rooms = new Map<string, Room>()
  private readonly asks = new Map<number, Ask>(); private asked = 0
  private readonly set: Setting; private readonly missed: number
  /** who is connected: each may say so much a second */
  private readonly purses = new Set<{ left: number }>(); private beats = 0
  constructor(set: Setting) { this.set = set; this.missed = set.missed ?? 1200 }

  private code(): string { const c = Array.from({ length: CODE }, () => LETTERS[dice(LETTERS.length)]).join(''); return this.rooms.has(c) ? this.code() : c }
  private lobby(r: Room) { for (const s of r.seats) say(s, { t: 'lobby', key: s.key, lobby: { code: r.code, players: people(r), difficulty: r.difficulty, mode: r.mode, fog: r.fog, random: r.random, map: r.map, started: r.started, you: s.id, near: this.set.near } }) }

  /** a host's page has one room: its code while somebody may still sit down, or come back to his place */
  get free(): { code: string; fresh: boolean } | null {
    for (const r of this.rooms.values()) return (r.started ? r.seats.some((s) => !s.ws) : r.seats.length < SEATS) ? { code: r.code, fresh: !r.started && r.seats.length === 1 } : null
    return null
  }
  /** its code is another match's as well: a new one */
  recode() { for (const r of [...this.rooms.values()]) { this.rooms.delete(r.code); r.code = this.code(); this.rooms.set(r.code, r); this.lobby(r) } }

  /** the next turn of every room; to be called every TURN_MS */
  beat() {
    if (++this.beats % 10 === 0) for (const p of this.purses) p.left = Math.min(200, p.left + 60)
    const songs = this.set.songs()
    for (const r of this.rooms.values()) {
      if (!r.seats.some((s) => s.ws)) { if ((r.idle += TURN_MS) > 600_000) this.rooms.delete(r.code); continue }
      r.idle = 0
      if (r.started && r.song >= 0 && Date.now() - r.songAt >= songs[r.song] * 1000) { r.song = (r.song + 1) % songs.length; r.songAt = Date.now(); tune(r) }
      if (!r.started || r.paused) continue
      const g = [...r.now].map(([player, cmds]) => ({ player, cmds })); r.now.clear()
      if (g.length) r.log.push([r.turn, g])
      all(r, g.length ? { t: 'turn', n: r.turn, g } : { t: 'turn', n: r.turn }); r.turn++
    }
  }

  /** a player has connected: what he says is to be told to the ears that come back. `makes`: he may open a room */
  meet(ws: Wire, makes = true): Ears {
    const { rooms, asks } = this, lobby = (r: Room) => this.lobby(r), purse = { left: 200 }; this.purses.add(purse)
    let room: Room | null = null, me: Seat | null = null, waits = false, giving: Ask | null = null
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
      const from = plain || r.turn - have <= this.missed ? undefined : r.seats.find((x) => x !== s && x.ws?.open)?.ws
      if (!from) { seated(r, s, have, null); return }
      // (one who missed much gets the state itself from another player's game; should it not come, the orders)
      const q = ++this.asked; waits = true
      const a: Ask = { from, at: 0, left: 0, sum: 0, size: 0, parts: [], got: 0, done: (whole) => { clearTimeout(late); asks.delete(q); waits = false; if (!ws.open || room) return; if (rooms.get(r.code) !== r) { refuse('That match is over: ask the host to start a new one'); return } seated(r, s, have, whole ? a : null) } }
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
    const hear = (text: string) => {
      if (purse.left-- <= 0) return
      let m: Record<string, unknown>
      try { m = JSON.parse(text) as Record<string, unknown> } catch { return }
      if (!m || typeof m !== 'object') return
      if (m.t === 'ping') { ws.send(JSON.stringify({ t: 'pong', at: m.at })); return }
      if (waits) return
      if (!room || !me) {
        if (m.t === 'make') {
          if (!makes || rooms.size >= 200) { refuse('The server is full'); return }
          const s: Seat = { id: 0, key: secret(), name: clean(m.name), side: 0, ws: null, gone: false }
          const r: Room = { v: build(m.v), code: this.code(), seats: [s], difficulty: 1, mode: 'normal', fog: true, random: true, map: 'perazim', seed: dice(2 ** 31), started: false, turn: 0, log: [], now: new Map(), paused: false, sums: new Map(), apart: false, idle: 0, song: -1, songAt: 0 }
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
          const s: Seat = { id: Math.max(...r.seats.map((x) => x.id)) + 1, key: secret(), name: clean(m.name), side: r.seats.filter((x) => x.side === 0).length > r.seats.filter((x) => x.side === 1).length ? 1 : 0, ws: null, gone: false }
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
        case 'start': if (!r.started && s === host(r)) { const songs = this.set.songs(); r.started = true; if (r.random && dice(2)) for (const x of r.seats) x.side = x.side ? 0 : 1; for (const x of r.seats) say(x, { t: 'start', setup: setup(r, x), log: [], turn: 0 }); if (songs.length) { r.song = dice(songs.length); r.songAt = Date.now(); tune(r) } } break
        case 'do': if (r.started && !r.paused && Array.isArray(m.cmds)) { const q = r.now.get(s.id) ?? []; for (const c of m.cmds.slice(0, 40)) if (c && typeof c === 'object' && (c as { c?: unknown }).c !== 'away' && q.length < 80) q.push(c); if (q.length) r.now.set(s.id, q) } break
        case 'pause': if (r.started && s === host(r) && typeof m.on === 'boolean' && m.on !== r.paused) { r.paused = m.on; all(r, { t: 'pause', on: m.on, by: s.name }) } break
        case 'sum': {
          const k = m.tick as number, v = m.sum as number, was = r.sums.get(k)
          if (was === undefined) { r.sums.set(k, v); if (r.sums.size > 40) r.sums.delete(r.sums.keys().next().value!) } else if (was !== v && !r.apart) { r.apart = true; this.set.warn?.(`room ${r.code}: the battles differ at step ${k}`); all(r, { t: 'apart' }) }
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
    }
    return {
      hear,
      // (only what was asked of him, and no more than he said)
      bytes: (b) => { const a = giving; if (!a) return; a.parts.push(b); a.got += b.length; if (a.got >= a.size) { giving = null; a.done(a.got === a.size) } },
      gone: () => { this.purses.delete(purse); for (const a of [...asks.values()]) if (a.from === ws) a.done(false); go(false) },
    }
  }
}
