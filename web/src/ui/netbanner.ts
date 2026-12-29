// Between players: what the match waits for, under the top bar (the original's DrawNetBanner): the host stopped it, or the
// other side has left and may come back.
import type { Room } from '../net/link.ts'
import { h } from './dom.ts'

export class NetBanner {
  readonly root = h('div.nban.panel', { hidden: true })
  net: Room | null = null
  private key = ''
  /** true while it stands there: the alerts make room */
  update(paused: boolean, host: boolean, over: boolean): boolean {
    const r = this.net; if (!r) return false
    const gone = over ? [] : [...r.away.values()], key = `${paused}${gone.map((a) => a.name + a.left).join()}${over}`
    if (key === this.key) return !this.root.hidden
    this.key = key; const all = r.many ? 'For all players' : 'For both players', one = gone[0], out: HTMLElement[] = []
    if (paused && !over) out.push(...(host ? [h('b', null, 'THE MATCH IS PAUSED'), h('span', null, `${all}  ·  Esc: menu (Resume the match)`)] : [h('b', null, 'Host paused the game'), h('span', null, 'The match goes on when the host resumes it  ·  Esc: menu')]))
    if (one) out.push(h('b.red', null, `${r.many ? gone.map((a) => a.name).join(', ').toUpperCase() : 'THE OTHER PLAYER'} ${r.many && gone.length > 1 ? 'HAVE' : 'HAS'} ${one.left ? 'LEFT THE MATCH' : 'DISCONNECTED'}`), h('span', null, r.way === 'server' ? `They can rejoin with the code ${r.code} (Multiplayer > Join)` : host ? 'They can rejoin by a new invite: Esc, Invite back' : 'They can rejoin by a new invite of the host'), h('span.soft', null, `Their side stands as it is until they come back${paused ? '' : `  ·  The match goes on  ·  Esc: menu${host ? ' (pause it there)' : ''}`}`))
    this.root.replaceChildren(...out); this.root.hidden = !out.length; return !!out.length
  }
}
