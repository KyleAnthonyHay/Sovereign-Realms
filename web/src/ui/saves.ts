// SAVE GAME and LOAD GAME, after VLHUDSaves.cpp: five slots, the quicksave and the autosave; each asks in its own row
// before anything is lost. The saves themselves: core/saves.ts.
import type { Kept } from '../core/saves.ts'
import { AUTO, QUICK, SLOTS, problem } from '../core/saves.ts'
import { DIFFICULTY } from '../core/rules.ts'
import { num } from './chips.ts'
import { clock, h } from './dom.ts'

export const slotName = (id: string) => (id === QUICK ? 'Quicksave' : id === AUTO ? 'Autosave' : `Slot ${id.replace(/\D/g, '')}`)
export const playedOf = (k: Kept) => clock(k.steps * 0.05)
export const dateOf = (t: number) => { const d = new Date(t); return `${d.toLocaleDateString(undefined, { day: 'numeric', month: 'short', year: 'numeric' })}, ${String(d.getHours()).padStart(2, '0')}:${String(d.getMinutes()).padStart(2, '0')}` }
const holds = (k: Kept) => (k.gold === undefined ? k.about : `${num(k.gold)} gold  ·  ${num(k.food ?? 0)} food  ·  ${k.troops} troops`)

export interface SavesArgs {
  save: boolean; map: string; thumb: string; match: boolean
  all: () => Kept[]; said: () => { text: string; bad: boolean; at: number } | null
  write: (id: string) => Promise<unknown>; load: (k: Kept) => void; drop: (id: string) => Promise<unknown>
  enlarge: (k: Kept, title: string) => void; back: () => void; click: () => void
}
export function savesPanel(o: SavesArgs): HTMLElement {
  let ask: { id: string; what: 'drop' | 'write' | 'load' } | null = null, over = ''
  const root = h('div.sheet.panel.saves'), ids = o.save ? SLOTS : [...SLOTS, QUICK, AUTO]
  const small = (t: string, f: () => void, cls = '') => h('button.big' + cls, { onclick: (e: Event) => { e.stopPropagation(); o.click(); f() } }, t)
  const act = async (id: string, k: Kept | undefined) => {
    const w = ask?.what; ask = null
    if (w === 'drop') { await o.drop(id); draw() } else if (w === 'load') { if (k) o.load(k) } else { await o.write(id); draw() }
  }
  const press = (id: string, k: Kept | undefined) => {
    if (ask?.id === id) return
    o.click()
    if (o.save) { if (k) { ask = { id, what: 'write' }; draw() } else { ask = null; void o.write(id).then(draw) } } else if (k && !problem(k)) { if (o.match) { ask = { id, what: 'load' }; draw() } else o.load(k) }
  }
  const row = (id: string) => {
    const k = o.all().find((b) => b.id === id), name = k ? `${o.map}  ·  ${DIFFICULTY[k.setup.difficulty]}` : ''
    if (ask?.id === id) {
      const [q, yes] = ask.what === 'drop' ? [`Delete ${name}, ${playedOf(k!)} played?`, 'Delete'] : ask.what === 'write' ? ['Write over this save?', 'Overwrite'] : ['Load it? What is not saved will be lost.', 'Load']
      return h('div.slot.asks', null, h('b', null, q), small(yes, () => void act(id, k), ask.what === 'drop' ? '.red' : '.go'), small('Cancel', () => { ask = null; draw() }))
    }
    if (!k) return h('div.slot.empty' + (o.save ? '.free' : ''), { onclick: () => o.save && press(id, k) }, h('div.shot'), h('div.sl', null, h('small', null, slotName(id)), h('span.soft', null, 'Empty')))
    const no = problem(k), old = no && !o.save
    return h('div.slot' + (old ? '.old' : ''), { onclick: () => press(id, k), onpointerenter: () => { over = id }, onpointerleave: () => { if (over === id) over = '' } }, h('button.shot', { title: 'Enlarge the map', onclick: (e: Event) => { e.stopPropagation(); o.click(); o.enlarge(k, `${slotName(id)}, saved ${dateOf(k.at)}`) } }, h('img', { src: o.thumb, alt: '' })),
      h('div.sl', null, h('small', null, slotName(id)), h('b', null, name), no ? h('span.amber', null, no) : h('span', null, `${playedOf(k)} played  ·  ${holds(k)}`)), h('span.when', null, dateOf(k.at)), h('button.del', { title: 'Delete this save   [Del]', onclick: (e: Event) => { e.stopPropagation(); o.click(); ask = { id, what: 'drop' }; draw() } }, 'Delete'))
  }
  const draw = () => {
    const s = o.said(), fresh = s && performance.now() - s.at < 6000
    root.replaceChildren(h('h2', null, o.save ? 'Save game' : 'Load game'), ...ids.map(row), h('p.hintline' + (fresh ? (s.bad ? '.amber' : '.good') : ''), null, fresh ? s.text : o.save ? 'F5 quicksaves at any time; the game also saves itself every few minutes. DELETE (or the Delete key) removes a save.' : 'F9 loads the quicksave. DELETE (or the Delete key) removes a save.'), h('div.foot', null, small('Back', o.back)))
  }
  const key = (e: KeyboardEvent) => {
    if (!root.isConnected) { removeEventListener('keydown', key, true); return }
    if (document.querySelector('.mapv')) return
    const eat = () => { e.preventDefault(); e.stopImmediatePropagation() }
    if (e.code === 'Delete' && over && !ask) { eat(); o.click(); ask = { id: over, what: 'drop' }; draw() } else if (ask && (e.code === 'Enter' || e.code === 'NumpadEnter')) { eat(); const id = ask.id; void act(id, o.all().find((b) => b.id === id)) } else if (ask && e.code === 'Escape') { eat(); ask = null; draw() }
  }
  addEventListener('keydown', key, true); draw(); return root
}
