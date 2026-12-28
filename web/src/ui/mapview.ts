// The map's picture made large, with what there is to know of it beside it (the original's map view, from New Game and the saves).
import { h } from './dom.ts'

export interface MapFacts { name: string; thumb: string; half: number }
/** lies over the sheet that opened it; a click outside, Esc or Close takes it away */
export function mapView(m: MapFacts, note: string, extra: string[], click: () => void): HTMLElement {
  const size = `${Math.round(m.half * 2)} x ${Math.round(m.half * 2)} m`, fact = (k: string, v: string) => h('div.mf', null, h('small', null, k), h('b', null, v))
  const shut = () => { removeEventListener('keydown', key, true); root.remove() }
  const key = (e: KeyboardEvent) => { if (!root.isConnected) { removeEventListener('keydown', key, true); return } e.stopImmediatePropagation(); if (e.code === 'Escape' || e.code === 'Enter') { e.preventDefault(); click(); shut() } }
  const root: HTMLElement = h('div.mapv', { onclick: (e: Event) => { if (e.target === root) { click(); shut() } } }, h('div.panel.mvb', null, h('img', { src: m.thumb, alt: m.name }), h('div.mvt', null, h('small.over1', null, 'BATTLE'), h('h2', null, m.name),
    fact('SIZE', `${size} of ground`), fact('PLAYERS', '2 kingdoms: you against the computer, or two sides of players (Multiplayer)'), fact('WATER', 'The new water: troops wade the shallows'), h('p', null, note), ...extra.map((t) => h('p.gold', null, t)), h('p.soft.end', null, 'Esc, or a click outside: close'), h('button.big', { onclick: () => { click(); shut() } }, 'Close'))))
  addEventListener('keydown', key, true); return root
}
