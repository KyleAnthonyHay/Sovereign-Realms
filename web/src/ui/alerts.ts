// The news under the top bar, after AVLHUD::DrawAlerts: the newest on top, five at most, six seconds each; what kind of news
// it is gives its icon and colour, there, on the little map and on the big one.
import type { Game, Note } from '../game.ts'
import { I, h, icon } from './dom.ts'

export type Kind = 'attack' | 'lost' | 'good' | 'info' | 'full'
export const LIFE = 6000, MOST = 5
export const COLOUR: Record<Kind, string> = { attack: '#e5593f', lost: '#e5593f', good: '#7fc552', info: '#ffcf6b', full: '#f0a03c' }
const ICON: Record<Kind, number> = { attack: I.fire, lost: I.skull, good: I.done, info: I.info, full: I.pop }
/** the kind by what it says: the battle itself knows only good news and bad */
export function kindOf(n: { text: string; bad: boolean; icon: number }): Kind {
  const t = n.text
  if (/^Housing full/.test(t)) return 'full'
  if (/under attack|was attacked|aboard your ship/.test(t)) return 'attack'
  if (/^(Your|Our|A corner of your|King David has fallen|Jonathan has fallen|The Lion has fallen|Prayer interrupted|Platoon \d has fallen|The leader|A horse was stolen|The other player has|.* left the battle)/.test(t) && n.bad) return 'lost'
  if (!n.bad && (/completed$|raised to level|returned to the Temple|come to your Temple|unlocked|[Rr]ead(y|y\. .*)$|awaits you|mended|is launched|captured|sunk$|destroyed$|silenced$|has fallen$|is back|has joined|^Game |^Autosaved|paid:/.test(t))) return 'good'
  return 'info'
}
export class Alerts {
  readonly root = h('div.alerts')
  private g: Game; private up = new Map<Note, HTMLElement>()
  constructor(g: Game) { this.g = g }
  update(now: number) {
    const g = this.g
    if (g.notes.length) g.notes = g.notes.filter((n) => now - n.at < LIFE)
    for (const [n, e] of this.up) if (!g.notes.includes(n)) { e.remove(); this.up.delete(n) }
    for (const n of g.notes) if (!this.up.has(n)) {
      const k = kindOf(n), e = h('div.alert.panel.' + k, { onclick: () => { if (n.x !== undefined) { g.eye.go(n.x, n.y!); g.sound.play('click', 0.35) } } }, icon(ICON[k], 16), n.text)
      if (n.x === undefined) e.classList.add('still')
      this.up.set(n, e); this.root.prepend(e)
    }
  }
}
