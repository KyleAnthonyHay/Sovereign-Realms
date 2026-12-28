// Where the steps of a battle come from: this browser alone, or a room shared with others.
import type { Difficulty, Mode } from '../core/rules.ts'
import type { Cmd } from './orders.ts'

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
  constructor(kept?: { log: Log; steps: number }) { if (kept) { this.log = kept.log; this.until = kept.steps } }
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

export interface Lobby { code: string; players: Player[]; difficulty: Difficulty; map: string; started: boolean; you: number; mode?: Mode; fog?: boolean }
type FromRoom =
  | { t: 'lobby'; lobby: Lobby; key: string } | { t: 'start'; setup: Setup; log?: [number, Given][]; turn?: number } | { t: 'turn'; n: number; g?: Given }
  | { t: 'pause'; on: boolean; by: string } | { t: 'left' | 'back'; name: string; id: number } | { t: 'apart' } | { t: 'no'; why: string } | { t: 'pong'; at: number } | { t: 'song'; n: number; ago: number }

/** a room on the server: orders go up, turns come down */
export class Room implements Link {
  me = 0; readonly online = true
  lobby: Lobby | null = null
  ping = 0
  private ws: WebSocket
  private turns: Given[] = []
  private got = 0            // turns received so far
  private left = 0           // steps left of the turn in hand
  private out: Cmd[] = []
  private closed = false
  private tries = 0
  private url: string
  onLobby: (l: Lobby) => void = () => {}
  onStart: (s: Setup) => void = () => {}
  onNote: (text: string, bad: boolean) => void = () => {}
  onPause: (on: boolean, by: string) => void = () => {}
  onGone: (why: string) => void = () => {}
  /** the room's song (all in it hear the same soundtrack) and how long ago it began, ms */
  onSong: (song: number, ago: number) => void = () => {}
  private timer: ReturnType<typeof setInterval>

  constructor(url: string, hello: { t: 'make'; name: string } | { t: 'join'; name: string; code: string } | { t: 'again'; code: string; key: string }) {
    this.url = url; this.ws = this.open(hello)
    this.timer = setInterval(() => { this.tell({ t: 'ping', at: performance.now() }) }, 2000)
  }
  private open(hello: object) {
    const ws = new WebSocket(this.url)
    ws.onopen = () => { this.tries = 0; ws.send(JSON.stringify(hello)) }
    ws.onmessage = (e) => this.hear(JSON.parse(e.data as string) as FromRoom)
    ws.onclose = () => {
      if (this.closed) return
      const k = seat()
      if (this.lobby && k && this.tries++ < 20) { this.onNote('Connection lost, trying again', true); setTimeout(() => { if (!this.closed) this.ws = this.open({ t: 'again', ...k, have: this.got }) }, Math.min(4000, 500 * this.tries)) } else { this.closed = true; clearInterval(this.timer); this.onGone('The game server cannot be reached') }
    }
    return ws
  }
  private hear(m: FromRoom) {
    switch (m.t) {
      case 'lobby': this.lobby = m.lobby; this.me = m.lobby.you; sessionStorage.setItem('sr-seat', JSON.stringify({ code: m.lobby.code, key: m.key })); this.onLobby(m.lobby); break
      case 'start': {
        // (turns with no orders are left out of the log)
        this.me = m.setup.you
        const fresh = this.got === 0
        if (m.turn !== undefined) { const log = new Map(m.log); for (let n = this.got; n < m.turn; n++) this.turns.push(log.get(n) ?? []); this.got = m.turn }
        if (fresh) this.onStart(m.setup); break
      }
      case 'turn': if (m.n === this.got) { this.turns.push(m.g ?? []); this.got++ } break
      case 'pause': this.onPause(m.on, m.by); break
      case 'left': this.onNote(`${m.name} left the battle`, true); break
      case 'back': this.onNote(`${m.name} is back`, false); break
      case 'apart': this.onNote('The players\' battles no longer agree', true); break
      case 'no': this.closed = true; clearInterval(this.timer); this.ws.close(); this.onGone(m.why); break
      case 'pong': this.ping = performance.now() - m.at; break
      case 'song': if (Number.isInteger(m.n) && m.n >= 0 && m.ago >= 0) this.onSong(m.n, m.ago); break
    }
  }
  tell(m: object) { if (this.ws.readyState === 1) this.ws.send(JSON.stringify(m)) }
  send(c: Cmd) { if (!this.out.length) queueMicrotask(() => { this.tell({ t: 'do', cmds: this.out }); this.out = [] }); this.out.push(c) }
  get behind() { return Math.max(0, this.turns.length - 1) }
  next(): Given | null {
    if (this.left > 0) { this.left--; return [] }
    const g = this.turns.shift()
    if (!g) return null
    this.left = TURN - 1; return g
  }
  check(tick: number, sum: number) { this.tell({ t: 'sum', tick, sum }) }
  leave() { this.closed = true; clearInterval(this.timer); sessionStorage.removeItem('sr-seat'); this.tell({ t: 'leave' }); this.ws.close() }
}
export function seat(): { code: string; key: string } | null { try { return JSON.parse(sessionStorage.getItem('sr-seat') ?? 'null') as { code: string; key: string } | null } catch { return null } }
/** the page's own server, or the one the build was told of */
export function serverUrl(): string { const s = import.meta.env.VITE_SERVER as string | undefined; if (s) return s; return `${location.protocol === 'https:' ? 'wss' : 'ws'}://${location.host}${import.meta.env.BASE_URL.replace(/^\.\//, '/')}ws` }
