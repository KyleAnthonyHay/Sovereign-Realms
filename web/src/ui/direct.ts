// The two sheets of a match without a server (src/net/direct.ts): the host's invite with a place for the reply, and the friend's reply.
import type { Line } from '../net/link.ts'
import { answer, type Hearth, type Out, type Reply } from '../net/direct.ts'
import { copied, h } from './dom.ts'

const HELP = 'sr-stun'
const kept = () => { try { return localStorage.getItem(HELP) ?? '' } catch { return '' } }
const keep = (v: string) => { try { if (v) localStorage.setItem(HELP, v); else localStorage.removeItem(HELP) } catch { /* private window */ } }
const big = (t: string, f: () => void, cls = '') => h('button.big' + cls, { onclick: f }, t) as HTMLButtonElement
const box = (ph: string, still: boolean) => h('textarea.field.inv', { placeholder: ph, readOnly: still, spellcheck: false, rows: 3, onfocus: (e: Event) => { if (still) (e.target as HTMLTextAreaElement).select() } }) as HTMLTextAreaElement
const said = (e: unknown) => (e instanceof Error ? e.message : 'It did not work')
/** a button that copies, and says so */
const copier = (t: string, what: () => string, cls = '') => { const b = big(t, () => { void copied(what()).then((ok) => { b.textContent = ok ? 'Copied' : 'Not copied: select it, Ctrl + C'; setTimeout(() => { b.textContent = t }, 2200) }) }, cls); b.disabled = true; return b }

/** the address helper's row; `on` is told of a new one */
function helper(on: () => void) {
  const f = h('input.field.stun', { value: kept(), placeholder: 'none', spellcheck: false, 'aria-label': 'Address helper', onkeydown: (e: Event) => { if ((e as KeyboardEvent).key === 'Enter') { e.stopPropagation(); (e.target as HTMLElement).blur() } }, onchange: () => { keep(f.value.trim()); on() } }) as HTMLInputElement
  const put = (v: string) => { f.value = v; keep(v); on() }
  return { put, rows: [h('div.lab', null, 'Over the internet: an address helper (STUN), like stun:host:3478'), f, h('div.hintline', null, 'Players of one network need none. Over the internet two browsers find each other only if both name one; it gets to know their addresses, so the game asks none by itself. Behind some routers only a relay of your own (turn:name:password@host) helps: host a match by its code then.')] }
}

/** the host: one invite for one friend. `done`: he is in */
export function inviteSheet(o: { hearth: Hearth; code: string; name: string; link: string; back: () => void; done: () => void; click: () => void }): HTMLElement {
  const text = box('Making the invite', true), reply = box('SRREPLY...', false), state = h('p.hintline'), bad = h('p.bad', { hidden: true })
  let out: Out | null = null, turn = 0, gone = false
  const wrong = (t: string) => { bad.textContent = t; bad.hidden = !t }
  const copy = copier('Copy the invite', () => text.value, '.go'), link = o.link ? copier('Copy it as a link', () => `${o.link}#${text.value}`) : null
  const show = () => {
    const s = out?.stand
    state.textContent = s === 'joining' ? 'Reaching your friend\'s game' : s === 'ready' ? 'It stays good while this game is open, for one friend.' : ''
    if (s === 'open' && !gone) { gone = true; o.done() }
    if (s === 'failed') { wrong('Your friend\'s game was not reached. Is it on the same network, and still waiting with its reply? Over the internet both need an address helper. Here is a new invite.'); void make() }
  }
  const make = async () => {
    const n = ++turn; out?.cancel(); out = null; text.value = reply.value = ''; for (const b of [copy, link]) if (b) b.disabled = true
    try { const i = await o.hearth.invite(o.code, o.name, kept()); if (n !== turn || gone) { i.cancel(); return } out = i; i.onStand = show; text.value = i.text; for (const b of [copy, link]) if (b) b.disabled = false; show() } catch (e) { if (n === turn) wrong(said(e)) }
  }
  const take = () => { const t = reply.value.trim(); if (!t || !out || out.stand !== 'ready') return; wrong(''); out.take(t).catch((e: unknown) => { wrong(said(e)); reply.select() }) }
  reply.addEventListener('input', take)
  const help = helper(() => { wrong(''); void make() })
  const e = h('div.sheet.panel.direct', null, h('h2', null, 'Invite a friend'), h('p.soft', null, 'Your game is the host, and theirs is joined straight to it. Each friend needs an invite of their own.'),
    h('div.lab', null, '1   Send them this invite, by any chat or mail'), text, h('div.row', { style: 'margin-top:8px' }, copy, link),
    h('div.lab', null, '2   They send a reply back: put it in here'), reply, state, bad, ...help.rows, h('div.foot', null, big('Back', () => { o.click(); gone = true; out?.cancel(); o.back() })))
  void make(); return e
}

/** the friend: an invite read, the reply to send back. `open`: the host has put it in */
export function replySheet(o: { invite: string; name: string; back: (why?: string) => void; open: (line: Line, code: string) => void; click: () => void }): HTMLElement {
  const head = h('h2', null, 'Join a friend'), who = h('p.soft', null, 'Reading the invite'), text = box('Making the reply', true), state = h('p.hintline'), use = h('div')
  const copy = copier('Copy the reply', () => text.value, '.go')
  let now: Reply | null = null, turn = 0, gone = false
  const make = async () => {
    const n = ++turn; now?.cancel(); now = null; text.value = ''; copy.disabled = true; state.textContent = ''
    try {
      const r = await answer(o.invite, o.name, kept()); if (n !== turn || gone) { r.cancel(); return }
      now = r; text.value = r.text; copy.disabled = false; const host = r.from.n || 'The host'
      who.textContent = `${host} has invited you. Send this reply back to them: the match opens as soon as they have put it in.`; state.textContent = `Waiting for ${host}. Keep this page open.`
      use.replaceChildren(...(r.from.h && !kept() ? [h('button.wide', { onclick: () => { o.click(); help.put(r.from.h!) } }, `${host} uses the address helper ${r.from.h}. Use it too`)] : []))
      r.line.then((l) => { if (n === turn && !gone) { gone = true; o.open(l, r.from.c) } else l.close() }, () => { if (n === turn && !gone) { gone = true; o.back('The host\'s game was not reached: ask for a new invite') } })
    } catch (e) { if (n !== turn || gone) return; if (/helper is written/.test(said(e))) state.textContent = said(e); else { gone = true; o.back(said(e)) } }
  }
  const help = helper(() => void make())
  const e = h('div.sheet.panel.direct', null, head, who, h('div.lab', null, 'Your reply'), text, h('div.row', { style: 'margin-top:8px' }, copy), state, use, ...help.rows, h('div.foot', null, big('Back', () => { o.click(); gone = true; now?.cancel(); o.back() })))
  void make(); return e
}
