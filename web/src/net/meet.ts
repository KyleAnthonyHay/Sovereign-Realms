// A match by its code, with a player's own computer as its server: the original's Host Online (VLOnline.*), as far as pages can.
// The host's page keeps the room (src/net/direct.ts). Under a mark made from the code it leaves a sealed note that says how it is
// reached; who types the code reads it, answers, and the two browsers are joined straight. All of the match goes between them.
// The box (src/net/mailbox.ts) sees neither the code nor what the notes say.
import { Peer, helpers, type Hearth } from './direct.ts'
import type { Line } from './link.ts'
import { AT } from './mailbox.ts'
import { VERSION } from './version.ts'

/** who tells a browser its own address on the internet */
const HELP = 'stun:stun.l.google.com:19302 stun:stun.cloudflare.com:3478'
const hex = (b: Uint8Array) => [...b].map((x) => x.toString(16).padStart(2, '0')).join(''), dice = () => hex(crypto.getRandomValues(new Uint8Array(16)))
const wait = (ms: number) => new Promise<void>((r) => setTimeout(r, ms))
/** can this page do it (a browser hides its seals from pages that came over plain http) */
export const canMeet = () => typeof RTCPeerConnection === 'function' && !!globalThis.crypto?.subtle

/** what a code opens: the mark its note lies under, and the seal */
export interface Key { id: string; seal(v: object): Promise<string>; open<T>(t: string): Promise<T> }
const keys = new Map<string, Promise<Key>>()
export function keyOf(code: string): Promise<Key> {
  let k = keys.get(code); if (!k) keys.set(code, (k = make(code))); return k
}
async function make(code: string): Promise<Key> {
  const T = new TextEncoder(), base = await crypto.subtle.importKey('raw', T.encode(code), 'PBKDF2', false, ['deriveBits'])
  const bits = new Uint8Array(await crypto.subtle.deriveBits({ name: 'PBKDF2', hash: 'SHA-256', salt: T.encode('sovereign-realms-match'), iterations: 200_000 }, base, 384))
  const key = await crypto.subtle.importKey('raw', bits.slice(16), 'AES-GCM', false, ['encrypt', 'decrypt'])
  return {
    id: hex(bits.slice(0, 16)),
    async seal(v) { const iv = crypto.getRandomValues(new Uint8Array(12)), b = new Uint8Array(await crypto.subtle.encrypt({ name: 'AES-GCM', iv }, key, T.encode(JSON.stringify(v)))); return btoa(String.fromCharCode(...iv, ...b)) },
    async open<T>(t: string) { const b = Uint8Array.from(atob(t), (c) => c.charCodeAt(0)); return JSON.parse(new TextDecoder().decode(await crypto.subtle.decrypt({ name: 'AES-GCM', iv: b.slice(0, 12) }, key, b.slice(12)))) as T },
  }
}
/** a letter to the box: its status and text */
async function letter(m: { id: string; value?: string; token?: string }, last = false): Promise<[number, string]> {
  const r = await fetch(AT, { method: 'POST', headers: { 'content-type': 'application/json' }, body: JSON.stringify(m), keepalive: last, signal: AbortSignal.timeout(9000) })
  return [r.status, await r.text()]
}
/** what the page's own site has for a match by code: rooms of its own, a box for notes, or nothing */
export const found: Promise<'rooms' | 'codes' | ''> = typeof document === 'undefined' ? Promise.resolve('') : fetch(AT, { signal: AbortSignal.timeout(6000) }).then(async (r) => { const t = r.ok ? await r.text() : ''; return t === 'rooms' || t === 'codes' ? t : '' }, () => '')

/** the host's note: how to reach him, his build, and where the answer goes. One note is good for one friend, then comes the next */
interface Call { s: string; v: string; a: string }
interface Answer { s: string }
/** how often the box is asked for an answer: at first, and once it has been long; a note is written anew after so long (a computer's
 *  addresses change, and the box forgets); so long until a connection that does not come is given up (all ms) */
const ASK = 1400, SLOW = 5000, LONG = 180_000, ANEW = 240_000, PATIENCE = 20_000
/** so long one who was in the match looks for his host, ms */
const BACK = 45_000

export type Shown = 'opening' | 'up' | 'down'
/** what the host's game shows of itself to those who have the code, as long as a place at the table is free */
export class Beacon {
  state: Shown = 'opening'
  private readonly o: { wants: () => { code: string; fresh: boolean } | null; recode: () => void; seat: (p: Peer) => void; told: () => void }
  private readonly token = dice(); private out: { peer: Peer; key: Key; answer: string; at: number } | null = null
  private busy = false; private next = 0; private since = 0; private misses = 0; private done = false; private shown = new Set<string>()
  private bye = () => this.stop()
  constructor(o: Beacon['o']) { this.o = o; addEventListener('pagehide', this.bye) }
  /** called again and again by the host's clock, which runs on while his page is behind another */
  tick() {
    const now = performance.now(); if (this.done || this.busy || now < this.next) return
    this.busy = true
    void this.turn(now).then(() => { this.misses = 0 }, (e) => { console.warn('the code\'s box:', e); this.next = performance.now() + 3000; if (++this.misses > 1) this.say('down') }).finally(() => { this.busy = false; if (this.done) this.clear() })
  }
  private say(s: Shown) { if (s !== this.state) { this.state = s; this.o.told() } }
  private async turn(now: number) {
    const w = this.o.wants()
    if (!w) { this.next = now + 500; this.since = 0; this.clear(); return }
    const o = this.out; this.since ||= now
    if (o && now - o.at < ANEW) {
      this.next = now + (now - this.since < LONG ? ASK : SLOW)
      const [n, t] = await letter({ id: o.answer }); if (n !== 200) throw new Error(`${n}`)
      if (!t || this.done) return
      this.out = null; this.next = 0
      let a: Answer; try { a = await o.key.open<Answer>(t); await o.peer.pc.setRemoteDescription({ type: 'answer', sdp: a.s }) } catch { o.peer.close(); return }
      const late = setTimeout(() => o.peer.close(), PATIENCE); o.peer.onclose = () => clearTimeout(late); o.peer.onopen = () => { clearTimeout(late); this.o.seat(o.peer) }
      return
    }
    const peer = new Peer(helpers(HELP)), answer = dice()
    try {
      const key = await keyOf(w.code), value = await key.seal({ s: await peer.told(), v: VERSION, a: answer } satisfies Call)
      if (this.done) { peer.close(); return }
      const [n] = await letter({ id: key.id, value, token: this.token })
      // (another match has this very code: ours gets a new one, if nobody has been told it yet)
      if (n === 409 && w.fresh && !this.shown.size) { peer.close(); this.o.recode(); return }
      if (n !== 201) throw new Error(`${n}`)
      this.shown.add(key.id); o?.peer.close(); this.out = { peer, key, answer, at: performance.now() }; this.next = performance.now() + ASK; this.say('up')
    } catch (e) { peer.close(); throw e }
  }
  /** the note is taken back: the code opens nothing any more */
  private clear() { this.out?.peer.close(); this.out = null; for (const id of this.shown) void letter({ id, value: '', token: this.token }, true).catch(() => { /* the box forgets by itself */ }); this.shown.clear() }
  stop() { if (this.done) return; this.done = true; removeEventListener('pagehide', this.bye); this.clear() }
}

/** a room on this page is to be found by its code; `told`: how that stands has changed */
export function announce(h: Hearth, told: () => void): Beacon { const b = new Beacon({ wants: () => h.free, recode: () => h.recode(), seat: (p) => h.seat(p), told }); h.beacon = b; return b }

/** the friend's line to the host with that code: it looks for him, then it is the connection itself */
export class Seeker implements Line {
  readyState = 0; binaryType = 'arraybuffer'; why = ''
  onopen: (() => void) | null = null; onmessage: ((e: { data: unknown }) => void) | null = null; onclose: (() => void) | null = null
  private peer: Peer | null = null
  /** `back`: he was in the match already: the host may need a moment to see that he is gone */
  constructor(code: string, back: boolean) { void this.seek(code, back).then((why) => { if (why) this.end(why) }, (e) => { console.warn(e); this.end('The internet does not answer: try again in a moment') }) }
  private async seek(code: string, back: boolean): Promise<string> {
    const key = await keyOf(code); let until = performance.now() + (back ? BACK : 4000), seen = '', tries = 0
    while (this.readyState === 0) {
      // (one who comes back may have lost the whole net for a moment: he asks on)
      const [n, t] = await letter({ id: key.id }).catch((e: unknown): [number, string] => { if (back && performance.now() < until) return [200, '']; throw e }); if (n !== 200) throw new Error(`${n}`)
      if (!t || t === seen) { if (performance.now() > until) return seen ? NOT : `No match has the code ${code}: check it with the host (their match must be open)`; await wait(900); continue }
      seen = t; let call: Call; try { call = await key.open<Call>(t) } catch { return `No match has the code ${code}: check it with the host (their match must be open)` }
      if (call.v !== VERSION) return `Different versions: the host runs ${call.v}, this game is ${VERSION}. Both players need the same build: reload the page`
      const p = this.peer = new Peer(helpers(HELP)), open = new Promise<boolean>((r) => { p.onopen = () => r(true); p.onclose = () => r(false); setTimeout(() => r(false), PATIENCE) })
      await p.pc.setRemoteDescription({ type: 'offer', sdp: call.s })
      const [m] = await letter({ id: call.a, value: await key.seal({ s: await p.told() } satisfies Answer) })
      // (409: another friend was quicker: the host's next note is on its way)
      if (m === 201 && await open) {
        if (this.readyState !== 0) { p.close(); return '' }
        p.onmessage = (e) => this.onmessage?.(e); p.onclose = () => this.end(''); this.readyState = 1; this.onopen?.(); return ''
      }
      p.close(); if (m !== 201 && m !== 409) throw new Error(`${m}`)
      if (m === 201 && ++tries >= 2) return NOT
      until = performance.now() + 10_000
    }
    return ''
  }
  send(m: string | Uint8Array) { this.peer?.send(m) }
  close() { this.peer?.close(); this.end('') }
  private end(why: string) { if (this.readyState === 3) return; this.readyState = 3; this.why = why; this.onclose?.() }
}
const NOT = 'The host\'s game was found but not reached: a router between you does not let the two through. Another network, or a phone\'s hotspot, often does'
