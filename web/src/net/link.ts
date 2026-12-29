// Where the steps of a battle come from: this browser alone, or a room shared with others.
import type { Difficulty, Mode } from '../core/rules.ts'
import type { Cmd } from './orders.ts'
import { pack, unpack, type Snap } from './snapshot.ts'
import { VERSION } from './version.ts'

export interface Player { id: number; name: string; side: 0 | 1; here: boolean; host: boolean }
export interface Setup { map: string; seed: number; difficulty: Difficulty; players: Player[]; you: number
  /** how it starts: as ever, both realms at their utmost, or as ever with the DEV tools (between players the host's) */
  mode?: Mode
  /** without it both sides see the whole land */
  fog?: boolean
  /** which side has its King David; one led by the commander has none */
  heroes?: [boolean, boolean]
}
export type Given = { player: number; cmds: Cmd[] }[]
/** steps of the world in one turn of the room, and how often the room gives a turn */
export const TURN = 2, TURN_MS = 100

export interface Link {
  readonly me: number
  readonly online: boolean
  send(c: Cmd): void
  /** the orders of the next step, or null while the next turn has not come */
  next(): Given | null
  /** turns waiting beyond the next */
  readonly behind: number
  check(tick: number, sum: number): void
}
export type Log = [step: number, cmds: Cmd[]][]
/** alone: orders go straight in, and are kept, so that the battle can be run again from its beginning */
export class Solo implements Link {
  readonly me = 0; readonly online = false
  readonly log: Log = []
  /** steps given so far, and how many of a kept battle are still to be run again */
  n = 0; private until = 0; private at = 0
  private q: Cmd[] = []
  /** `there`: its state was put back, nothing is to be run again */
  constructor(kept?: { log: Log; steps: number }, there = false) { if (kept) { this.log = kept.log; this.until = kept.steps; if (there) { this.n = kept.steps; this.at = kept.log.length } } }
  get behind() { return Math.max(0, this.until - this.n) }
  send(c: Cmd) { if (!this.behind) this.q.push(c) }
  next(): Given {
    const n = this.n++
    if (n < this.until) { const e = this.log[this.at]; if (!e || e[0] !== n) return []; this.at++; return [{ player: 0, cmds: e[1] }] }
    if (!this.q.length) return []
    const cmds = this.q; this.q = []; this.log.push([n, cmds]); return [{ player: 0, cmds }]
  }
  check() { /* nobody to differ from */ }
}

export interface Lobby { code: string; players: Player[]; difficulty: Difficulty; map: string; started: boolean; you: number; mode?: Mode; fog?: boolean
  /** which Temple is whose is drawn by lot when it begins */
  random?: boolean
  /** the server's own address in the house's network, for a host who reached it as localhost */
  near?: string }
/** a battle's state on its way to one who comes back: turns given to it (the last with `left` steps to go), its sum, and how many bytes follow */
export interface Meta { at: number; left: number; sum: number; size: number }
export interface Shared { snap: Snap; sum: number }
/** a message on the wire is at most 64 kB (server/server.ts) */
const PART = 48 * 1024
type FromRoom =
  | { t: 'lobby'; lobby: Lobby; key: string } | { t: 'start'; setup: Setup; log?: [number, Given][]; turn?: number; key?: string; code?: string; state?: Meta } | { t: 'fetch'; q: number } | { t: 'turn'; n: number; g?: Given }
  | { t: 'pause'; on: boolean; by: string } | { t: 'left' | 'back'; name: string; id: number; left?: boolean } | { t: 'apart' } | { t: 'no'; why: string } | { t: 'pong'; at: number } | { t: 'song'; n: number; ago: number }

/** what a Room speaks through: a socket to the server, or a line to a host's own page (src/net/direct.ts) */
export interface Line { readyState: number; binaryType: string; onopen: (() => void) | null; onmessage: ((e: { data: unknown }) => void) | null; onclose: (() => void) | null; /** why it ended, for the player */ why?: string; send(m: string | Uint8Array): void; close(): void }
/** a room on the server or on a host's page: orders go up, turns come down */
export class Room implements Link {
  /** by the server; or without: this page is the host itself, or joined straight to it */
  readonly way: 'server' | 'host' | 'guest'
  /** its code brings one in, and back; else only an invite does */
  readonly coded: boolean
  me = 0; readonly online = true
  lobby: Lobby | null = null
  ping = 0
  code = ''
  /** the host has stopped it */
  paused = false
  /** who is away from the battle: his name, and whether he left on purpose */
  readonly away = new Map<number, { name: string; left: boolean }>()
  private ws: Line
  private turns: Given[] = []
  private got = 0            // turns received so far
  private left = 0           // steps left of the turn in hand
  private out: Cmd[] = []
  private closed = false
  private tries = 0
  private url: string | ((back: boolean) => Line)
  /** the state that is coming in, and whether to do without: then the battle is run again from its beginning */
  private coming: { setup: Setup; meta: Meta; parts: Uint8Array[]; got: number } | null = null
  private plain = false
  /** a state has been put in the place of the battle he had: no turn is given until the new one stands (stands()) */
  private held = false
  stands() { this.held = false }
  onLobby: (l: Lobby) => void = () => {}
  onStart: (s: Setup, state?: Shared) => void = () => {}
  /** another player comes back and needs the battle as it is now; null: there is none here */
  onFetch: () => Shared | null = () => null
  onNote: (text: string, bad: boolean) => void = () => {}
  onPause: (on: boolean, by: string) => void = () => {}
  onGone: (why: string) => void = () => {}
  onAway: () => void = () => {}
  /** a player went: on purpose, or his connection (the banner says how he comes back) */
  onLeft: (who: string, left: boolean) => void = () => {}
  /** the room's song (all in it hear the same soundtrack) and how long ago it began, ms */
  onSong: (song: number, ago: number) => void = () => {}
  private timer: ReturnType<typeof setInterval>
  /** the code he asked for */
  private sought: string

  constructor(url: string | ((back: boolean) => Line), hello: { t: 'make'; name: string } | { t: 'join'; name: string; code: string; key?: string } | { t: 'again'; code: string; key: string }, coded = false) {
    this.coded = coded || typeof url === 'string'
    this.sought = 'code' in hello ? hello.code : ''; this.url = url; this.way = typeof url === 'string' ? 'server' : hello.t === 'make' ? 'host' : 'guest'; this.ws = this.open(hello)
    this.timer = setInterval(() => { this.tell({ t: 'ping', at: performance.now() }) }, 2000)
  }
  private open(hello: { t: string; [k: string]: unknown }) {
    const ws = typeof this.url === 'string' ? new WebSocket(this.url) as unknown as Line : this.url(hello.t === 'again'); ws.binaryType = 'arraybuffer'; this.coming = null
    ws.onopen = () => { this.tries = 0; ws.send(JSON.stringify({ ...hello, v: VERSION, ...(this.plain ? { plain: true } : {}) })) }
    ws.onmessage = (e) => { if (typeof e.data === 'string') this.hear(JSON.parse(e.data) as FromRoom); else this.part(new Uint8Array(e.data as ArrayBuffer)) }
    ws.onclose = () => {
      if (this.closed) return
      if (!this.coded || this.way === 'host') { this.closed = true; clearInterval(this.timer); this.onGone('The connection to the host is lost: ask for a new invite to come back'); return }
      // (a line that looks for the host by the code has looked for long already)
      const k = seat(), most = this.way !== 'guest' ? 20 : ws.why ? 0 : 4
      if (this.code && k && this.tries++ < most) { this.onNote('Connection lost, trying again', true); setTimeout(() => { if (!this.closed) this.ws = this.open({ t: 'again', ...k, have: this.got }) }, Math.min(4000, 500 * this.tries)) } else { this.closed = true; clearInterval(this.timer); this.onGone(this.got ? this.way === 'guest' ? 'The host\'s game does not answer: REJOIN takes you back to your side if it is still open' : 'The connection to the match was lost: REJOIN takes you back to your side' : ws.why || 'No game server answered') }
    }
    // (a line to a host's page stands before it is handed over)
    if (ws.readyState === 1) queueMicrotask(() => ws.onopen?.())
    return ws
  }
  /** the state of a battle under way, piece by piece; whole, it begins there */
  private part(b: Uint8Array) {
    const c = this.coming; if (!c) return
    c.parts.push(b); c.got += b.length; if (c.got < c.meta.size) return
    this.coming = null
    const all = new Uint8Array(c.got); let at = 0; for (const p of c.parts) { all.set(p, at); at += p.length }
    void unpack(all).then((snap) => { if (!this.closed) this.onStart(c.setup, { snap, sum: c.meta.sum }) }, (e) => { console.warn(e); this.anew() })
  }
  /** the state did not do: once more, this time by every order since the beginning */
  anew() {
    if (this.closed || this.plain) return
    this.plain = true; this.held = false; this.got = this.left = 0; this.turns = []
    // (a line to a host's page is not to be had again: he gets up and sits down on the same)
    if (this.way === 'guest') { this.tell({ t: 'leave' }); this.tell({ t: 'again', ...seat(), v: VERSION, plain: true }) } else this.ws.close()
  }
  /** hands the battle as it stands here to one who comes back */
  private async give(q: number) {
    const at = this.got - this.turns.length, left = this.left
    try { const s = this.held ? null : this.onFetch(); if (s) { const b = await pack(s.snap); this.tell({ t: 'state', q, at, left, sum: s.sum, size: b.length }); for (let i = 0; i < b.length; i += PART) if (this.ws.readyState === 1) this.ws.send(b.slice(i, i + PART)); return } } catch (e) { console.warn(e) }
    this.tell({ t: 'state', q })
  }
  private hear(m: FromRoom) {
    switch (m.t) {
      case 'lobby': this.lobby = m.lobby; this.me = m.lobby.you; this.code = m.lobby.code; this.keep(m.lobby.code, m.key); this.onLobby(m.lobby); break
      case 'start': {
        // (turns with no orders are left out of the log)
        this.me = m.setup.you; if (m.key && m.code) { this.code = m.code; this.keep(m.code, m.key) }
        if (this.way !== 'host') try { localStorage.setItem('sr-last', JSON.stringify(seat())) } catch { /* private window */ }
        if (m.state) { this.turns = []; this.got = m.state.at; this.left = m.state.left; this.held = true; this.coming = { setup: m.setup, meta: m.state, parts: [], got: 0 } }
        const fresh = this.got === 0
        if (m.turn !== undefined) { const log = new Map(m.log); for (let n = this.got; n < m.turn; n++) this.turns.push(log.get(n) ?? []); this.got = m.turn }
        this.many = m.setup.players.length > 2; if (fresh && !m.state) this.onStart(m.setup); break
      }
      case 'fetch': void this.give(m.q); break
      case 'turn': if (m.n === this.got) { this.turns.push(m.g ?? []); this.got++ } break
      case 'pause': this.paused = m.on; this.onPause(m.on, m.by); break
      case 'left': { const was = this.away.get(m.id); this.away.set(m.id, { name: m.name, left: !!m.left }); if (was?.left !== !!m.left) this.onLeft(this.who(m.name), !!m.left); this.onAway(); break }
      case 'back': this.away.delete(m.id); if (m.id !== this.me) this.onNote(`${this.who(m.name)} is back in the match`, false); this.onAway(); break
      case 'apart': this.onNote('The players\' battles no longer agree', true); break
      case 'no': this.closed = true; if (!/is full|belongs|versions/.test(m.why) && [undefined, this.code || this.sought].includes(lastSeat()?.code)) forget(); clearInterval(this.timer); this.ws.close(); this.onGone(m.why); break
      case 'pong': this.ping = performance.now() - m.at; break
      case 'song': if (Number.isInteger(m.n) && m.n >= 0 && m.ago >= 0) this.onSong(m.n, m.ago); break
    }
  }
  /** his place, to come back to (a host's own page takes the match with it: there is nothing to come back to) */
  private keep(code: string, key: string) { if (this.way !== 'host') keepSeat(code, key, !this.coded) }
  /** between two there is only one other */
  who(name: string) { return this.many ? name : 'The other player' }
  many = false
  tell(m: object) { if (this.ws.readyState === 1) this.ws.send(JSON.stringify(m)) }
  send(c: Cmd) { if (!this.out.length) queueMicrotask(() => { this.tell({ t: 'do', cmds: this.out }); this.out = [] }); this.out.push(c) }
  get behind() { return this.held ? 0 : Math.max(0, this.turns.length - 1) }
  next(): Given | null {
    if (this.held) return null
    if (this.left > 0) { this.left--; return [] }
    const g = this.turns.shift()
    if (!g) return null
    this.left = TURN - 1; return g
  }
  check(tick: number, sum: number) { this.tell({ t: 'sum', tick, sum }) }
  /** `keep`: a place in a battle under way is kept, to come back to with its code */
  leave(keep = false) { this.closed = true; clearInterval(this.timer); sessionStorage.removeItem('sr-seat'); if (!keep) forget(); this.tell({ t: 'leave' }); this.ws.close() }
}
/** `direct`: on a host's own page, reached by an invite */
export interface Place { code: string; key: string; direct?: boolean }
/** the last battle he was in: its code and his place, kept when the page is closed */
export function lastSeat(): Place | null { try { return JSON.parse(localStorage.getItem('sr-last') ?? 'null') as Place | null } catch { return null } }
const forget = () => { try { localStorage.removeItem('sr-last'); sessionStorage.removeItem('sr-seat') } catch { /* private window */ } }
const keepSeat = (code: string, key: string, direct: boolean) => { try { sessionStorage.setItem('sr-seat', JSON.stringify({ code, key, ...(direct ? { direct } : {}) })) } catch { /* private window */ } }
export function seat(): Place | null { try { return JSON.parse(sessionStorage.getItem('sr-seat') ?? 'null') as Place | null } catch { return null } }
/** the page's own server, or the one the build was told of */
export function serverUrl(): string { const s = import.meta.env.VITE_SERVER as string | undefined; if (s) return s; return `${location.protocol === 'https:' ? 'wss' : 'ws'}://${location.host}${import.meta.env.BASE_URL.replace(/^\.\//, '/')}ws` }
