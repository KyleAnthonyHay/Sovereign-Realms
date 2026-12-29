// A match without the game's server: the host's own page keeps the room (src/net/rooms.ts, the same code as the server's) and the
// others are joined to it straight, browser to browser (WebRTC data channels). They find each other by two texts passed by hand:
// the host's invite, the friend's reply (src/net/invite.ts). The original's listen server, as far as a page can be one.
// In one network nothing else is needed. Over the internet each browser must first learn its own address from outside: from a
// "STUN" server, which so gets to know both players' addresses. None is asked unless the player names one.
import { Rooms, TURN_MS, type Wire } from './rooms.ts'
import { seal, trim, unseal, type Invite } from './invite.ts'
import type { Line } from './link.ts'
import { VERSION } from './version.ts'

/** a message is at most so long, as on the server */
const LONGEST = 64 * 1024, FULL = 1 << 20
/** can this browser do it at all? */
export const canDirect = () => typeof RTCPeerConnection === 'function' && typeof CompressionStream === 'function'

/** the address helpers a player named: stun:host:port, or turn:name:word@host:port (a relay of his own); several with spaces between */
export function helpers(t: string): RTCIceServer[] {
  return t.split(/[\s,]+/).filter(Boolean).map((x) => {
    const m = /^(?:(stuns?|turns?):)?(?:([^:@/]+):([^@/]+)@)?([\w.-]+|\[[\da-f:]+\])(:\d{1,5})?(\?transport=(?:udp|tcp))?$/i.exec(x)
    if (!m || (/^turn/i.test(m[1] ?? '') && !m[2])) throw new Error('An address helper is written stun:host:port, a relay turn:name:password@host:port')
    return { urls: `${(m[1] ?? 'stun').toLowerCase()}:${m[4]}${m[5] ?? ''}${m[6] ?? ''}`, ...(m[2] ? { username: m[2], credential: m[3] } : {}) }
  })
}

/** one connection to another browser, dressed as the socket link.ts knows */
export class Peer implements Line {
  readyState = 0; binaryType = 'arraybuffer'
  onopen: (() => void) | null = null; onmessage: ((e: { data: unknown }) => void) | null = null; onclose: (() => void) | null = null
  readonly pc: RTCPeerConnection; private dc: RTCDataChannel; private queue: (string | Uint8Array<ArrayBuffer>)[] = []; private lost = 0
  private shut = () => this.pc.close()
  constructor(by: RTCIceServer[]) {
    const pc = this.pc = new RTCPeerConnection({ iceServers: by }), dc = this.dc = pc.createDataChannel('game', { negotiated: true, id: 0 })
    dc.binaryType = 'arraybuffer'; dc.bufferedAmountLowThreshold = FULL / 2
    dc.onopen = () => { this.readyState = 1; this.onopen?.() }
    dc.onmessage = (e) => this.onmessage?.(e)
    dc.onbufferedamountlow = () => this.flush()
    dc.onclose = () => this.end()
    // (a page that is shut says so: otherwise the others would learn it only when the line has been dead for a quarter of a minute)
    addEventListener('pagehide', this.shut)
    // (before it has ever stood "failed" says only that the other has not begun; after, it may mend itself for a moment)
    pc.onconnectionstatechange = () => { clearTimeout(this.lost); if (pc.connectionState === 'closed') this.end(); else if (pc.connectionState === 'failed' && this.readyState === 1) this.lost = window.setTimeout(() => this.end(), 3000) }
  }
  /** its own side of the connection, with every address it has found (at most so long) */
  async told(): Promise<string> {
    const pc = this.pc; await pc.setLocalDescription()
    await new Promise<void>((r) => { if (pc.iceGatheringState === 'complete') { r(); return } setTimeout(r, 5000); pc.onicegatheringstatechange = () => { if (pc.iceGatheringState === 'complete') r() } })
    return trim(pc.localDescription!.sdp)
  }
  send(m: string | Uint8Array) { if (this.readyState !== 1) return; this.queue.push(typeof m === 'string' ? m : new Uint8Array(m)); this.flush() }
  // (a browser breaks a channel that is handed too much at once: a battle's state goes in pieces, as they are taken)
  private flush() { try { while (this.queue.length && this.dc.readyState === 'open' && this.dc.bufferedAmount < FULL) { const m = this.queue.shift()!; if (typeof m === 'string') this.dc.send(m); else this.dc.send(m) } } catch { this.end() } }
  /** what was said last still goes out */
  close() { this.flush(); this.dc.close(); setTimeout(() => this.pc.close(), 1500); this.end() }
  private end() { if (this.readyState === 3) return; this.readyState = 3; clearTimeout(this.lost); this.queue = []; removeEventListener('pagehide', this.shut); setTimeout(() => this.pc.close(), 1500); this.onclose?.() }
}

export type Stand = 'ready' | 'joining' | 'open' | 'failed'
/** an invite that is out: good for one friend */
export interface Out { text: string; stand: Stand; onStand: () => void; take(reply: string): Promise<void>; cancel(): void }
/** so long until a connection that does not come is given up */
const PATIENCE = 30000

/** the host's side: the room, its clock, and the lines to the others */
export class Hearth {
  private rooms: Rooms; private clock: Worker | null = null; private plain = 0; private peers = new Set<Peer>(); private done = false
  /** what makes it known by its code (src/net/meet.ts) */
  beacon: { tick(): void; stop(): void } | null = null
  constructor(songs: () => number[]) {
    this.rooms = new Rooms({ songs, warn: (t) => console.warn(t) })
    const beat = () => { this.rooms.beat(); this.beacon?.tick() }
    try { this.clock = new Worker(new URL('./beat.worker.ts', import.meta.url), { type: 'module' }); this.clock.onmessage = beat; this.clock.onerror = () => { this.clock?.terminate(); this.clock = null; this.plain ||= window.setInterval(beat, TURN_MS) } } catch { this.plain = window.setInterval(beat, TURN_MS) }
  }
  /** the host's own seat: no net at all. When he goes, all is over */
  own(): Line {
    let open = true
    const line: Line = { readyState: 0, binaryType: '', onopen: null, onmessage: null, onclose: null, send: (m) => { if (open) queueMicrotask(() => { if (typeof m === 'string') ears.hear(m); else ears.bytes(m) }) }, close: () => { queueMicrotask(() => shut()) } }
    // (his page is closed: the others are told, or they would look for him for long)
    const bye = () => { if (open) { ears.hear('{"t":"leave"}'); shut() } }; globalThis.addEventListener?.('pagehide', bye)
    const shut = () => { if (!open) return; open = false; globalThis.removeEventListener?.('pagehide', bye); line.readyState = 3; ears.gone(); line.onclose?.(); this.stop() }
    const wire: Wire = { get open() { return open }, send: (m) => queueMicrotask(() => { if (open) line.onmessage?.({ data: m }) }), close: shut }, ears = this.rooms.meet(wire)
    queueMicrotask(() => { line.readyState = 1; line.onopen?.() })
    return line
  }
  async invite(code: string, name: string, help: string): Promise<Out> {
    const p = new Peer(helpers(help)); let late = 0
    try {
      const text = await seal('invite', { c: code, n: name, v: VERSION, s: await p.told(), ...(help.trim() ? { h: shown(help) } : {}) })
      const o: Out = {
        text, stand: 'ready', onStand: () => {},
        take: async (reply) => {
          const r = await unseal('reply', reply)
          if (r.c !== code) throw new Error('That reply belongs to another invite')
          try { await p.pc.setRemoteDescription({ type: 'answer', sdp: r.s }) } catch { throw new Error('That reply does not fit this invite: it answers an older one') }
          to('joining'); late = window.setTimeout(() => { if (o.stand === 'joining') { p.close(); to('failed') } }, PATIENCE)
        },
        cancel: () => { if (o.stand !== 'open') { clearTimeout(late); p.close() } },
      }
      const to = (s: Stand) => { o.stand = s; o.onStand() }
      p.onopen = () => { clearTimeout(late); this.seat(p); to('open') }
      return o
    } catch (e) { p.close(); throw e }
  }
  /** the code by which one more may come, and whether nobody but the host has it yet; null: every place is taken */
  get free() { return this.done ? null : this.rooms.free }
  recode() { this.rooms.recode() }
  seat(p: Peer) {
    if (this.done) { p.close(); return }
    this.peers.add(p)
    const ears = this.rooms.meet({ get open() { return p.readyState === 1 }, send: (m) => p.send(m), close: () => p.close() }, false)
    p.onmessage = ({ data }) => { if (typeof data === 'string') { if (data.length <= LONGEST) ears.hear(data) } else if (data instanceof ArrayBuffer && data.byteLength <= LONGEST) ears.bytes(new Uint8Array(data)) }
    p.onclose = () => { this.peers.delete(p); ears.gone() }
  }
  /** (their last word is on its way: that it is over) */
  private stop() { if (this.done) return; this.done = true; this.beacon?.stop(); this.clock?.terminate(); clearInterval(this.plain); setTimeout(() => { for (const p of [...this.peers]) p.close() }, 500) }
}
/** the helper as the other may see it: never the word to a relay */
const shown = (help: string) => help.split(/[\s,]+/).filter((x) => x && !x.includes('@')).join(' ')

/** the friend's side: the reply to an invite, and the line once the host has put it in */
export interface Reply { from: Invite; text: string; line: Promise<Line>; cancel(): void }
export async function answer(text: string, name: string, help: string): Promise<Reply> {
  const from = await unseal('invite', text)
  if (from.v !== VERSION) throw new Error(`Different versions: the host runs ${from.v}, this game is ${VERSION}. Both players need the same build: reload the page`)
  const p = new Peer(helpers(help))
  try {
    await p.pc.setRemoteDescription({ type: 'offer', sdp: from.s })
    const line = new Promise<Line>((yes, no) => { p.onopen = () => { p.onopen = p.onclose = null; yes(p) }; p.onclose = () => no(new Error('closed')) }); line.catch(() => { /* he went back */ })
    return { from, text: await seal('reply', { c: from.c, n: name, v: VERSION, s: await p.told() }), line, cancel: () => p.close() }
  } catch (e) { p.close(); throw e instanceof Error && /helper/.test(e.message) ? e : new Error('This browser cannot use that invite') }
}
