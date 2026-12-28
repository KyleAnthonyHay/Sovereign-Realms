// Settings: the five sound rows, and the music player that stands beside them when a song is chosen by hand (the original's DrawMusicPlayer).
import './music.css'
import type { Sound } from '../core/audio.ts'
import { clock, h, set as text } from './dom.ts'

export interface SoundSet { master: number; sfx: number; ambience: number; music: number; musicSelect: boolean; song: number }
const pct = (v: number) => (v <= 0 ? 'Off' : `${Math.round(v * 100)} %`)
const svg = (d: string) => { const e = document.createElementNS('http://www.w3.org/2000/svg', 'svg'); e.setAttribute('viewBox', '0 0 20 18'); const p = document.createElementNS('http://www.w3.org/2000/svg', 'path'); p.setAttribute('d', d); e.append(p); return e }
const PLAY = 'M5 0 L18 9 L5 18 Z', PAUSE = 'M3 0 h5 v18 h-5 Z M12 0 h5 v18 h-5 Z', PREV = 'M2 0 h3 v18 h-3 Z M18 0 L6 9 L18 18 Z', NEXT = 'M2 0 L14 9 L2 18 Z M15 0 h3 v18 h-3 Z'

/** the music's volume one step on: 0, 25, 50, 75, 100 % (U in the pause menu) */
export const stepMusic = (v: number) => { const n = Math.round(v * 4) / 4 + 0.25; return n > 1.001 ? 0 : n }

/** the rows of the Settings sheet and the player; `kept` is called when a value is to be saved */
export function soundSettings(sound: Sound, set: SoundSet, kept: () => void, click: () => void) {
  const M = sound.music
  const row = (k: 'master' | 'ambience' | 'sfx' | 'music', name: string, what: string) => {
    const val = h('b', null, pct(set[k]))
    return [h('div.vrow', null, h('span', null, name, what ? h('small', null, `  ${what}`) : null), val), h('input', { type: 'range', min: '0', max: '1', step: '0.05', value: String(set[k]), 'aria-label': name, oninput: (e: Event) => { set[k] = +(e.target as HTMLInputElement).value; text(val, pct(set[k])); kept() } })]
  }
  const now = h('small'), mode = h('div.seg'), panel = player(sound, click)
  const draw = () => {
    text(now, M.playing || M.loading ? `  now ${M.title(M.shown)}` : set.music <= 0 ? '  off' : '')
    mode.replaceChildren(...([[false, 'Auto'], [true, 'Select song']] as const).map(([k, t]) => h('button' + (k === M.select ? '.on' : ''), { onclick: () => { click(); M.pick(k ? (M.playing ? Math.max(0, M.song) : M.choice) : -1) } }, t)))
    panel.root.hidden = !M.select
  }
  M.onKeep = () => { set.musicSelect = M.select; set.song = M.choice; kept() }
  M.onChange = () => { if (mode.isConnected) { draw(); panel.tick() } }
  draw()
  return { rows: [...row('master', 'Master volume', ''), ...row('ambience', 'Atmosphere', 'birds, water, wind, night'), ...row('sfx', 'Sound effects', 'troops, combat, building, clicks'), ...row('music', 'Music', ''), h('div.vrow', null, h('span', null, 'Music mode', now)), mode], panel: panel.root }
}

function player(sound: Sound, click: () => void) {
  const M = sound.music
  const state = h('b'), nth = h('span'), title = h('div.ti'), fill = h('u'), knob = h('s'), bar = h('div.seek', null, h('i', null, fill), knob), at = h('span'), len = h('span'), next = h('div.nx'), list = h('div.list')
  const btn = (cls: string, f: () => void) => h('button' + cls, { onclick: () => { click(); f() } }) as HTMLButtonElement
  const prev = btn('', () => M.step(-1)), pp = btn('.pp', () => M.pause(!M.paused)), nx = btn('', () => M.step(1))
  prev.append(svg(PREV)); nx.append(svg(NEXT))
  let seeking = -1, shownList = ''
  const frac = (e: PointerEvent) => { const r = bar.getBoundingClientRect(); return Math.min(1, Math.max(0, (e.clientX - r.left - 7) / Math.max(1, r.width - 14))) }
  bar.addEventListener('pointerdown', (e) => { if (!M.playing || !M.select) return; seeking = frac(e); bar.setPointerCapture(e.pointerId); tick() })
  bar.addEventListener('pointermove', (e) => { if (seeking >= 0) { seeking = frac(e); tick() } })
  // (the song goes there when the button is let go)
  bar.addEventListener('pointerup', () => { if (seeking >= 0) { const s = seeking; seeking = -1; M.seek(s * M.length(M.song)) } })
  const tick = () => {
    const off = M.setting <= 0, i = M.shown, L = M.length(i), pos = seeking >= 0 ? seeking * L : M.position, f = L > 0 ? Math.min(1, pos / L) : 0, can = M.playing && L > 1
    text(state, off ? 'MUSIC IS OFF' : !M.playing ? 'LOADING' : M.paused ? 'PAUSED' : 'NOW PLAYING'); state.className = off ? 'off' : ''
    text(nth, `${i + 1} of ${M.count}`); text(title, M.title(i)); title.className = 'ti' + (M.playing ? '' : ' wait')
    fill.style.width = `${f * 100}%`; knob.style.left = `calc(${f} * (100% - 14px))`; bar.className = 'seek' + (can ? '' : ' no')
    text(at, clock(pos)); text(len, clock(L)); text(next, `When it ends, next: ${M.title((i + 1) % Math.max(1, M.count))}`)
    prev.disabled = nx.disabled = off; pp.disabled = off || !M.playing
    const glyph = M.playing && !M.paused ? PAUSE : PLAY; if (pp.dataset.g !== glyph) { pp.dataset.g = glyph; pp.replaceChildren(svg(glyph)) }
    const key = `${i}|${M.playing && !M.paused}|${off}|${M.count}`
    if (key !== shownList) {
      shownList = key
      list.replaceChildren(...M.songs.map((s, k) => h('button' + (k === i ? '.on' : ''), { disabled: off, onclick: () => { click(); M.pick(k) } }, k === i && M.playing && !M.paused ? h('span.bars', null, h('i'), h('i'), h('i')) : h('small', null, String(k + 1)), h('span', null, s.title), h('small', null, clock(s.s)))))
      list.querySelector('.on')?.scrollIntoView({ block: 'nearest' })
    }
  }
  const root = h('div.mplay.panel', null, h('h2', null, 'MUSIC'), h('div.st', null, state, nth), title, bar, h('div.tm', null, at, len), h('div.ctl', null, prev, pp, nx), next, h('h5', null, 'SONGS'), list,
    h('div.keys2', null, h('span', null, h('kbd', null, 'Space'), 'Play / pause'), h('span', null, h('kbd', null, 'Left / Right'), 'Song')))
  // its keys, and its clock, for as long as it is on the page
  const key = (e: KeyboardEvent) => {
    if (!root.isConnected) return
    if (root.hidden || (e.target as HTMLElement)?.tagName === 'INPUT') return
    if (e.code === 'Space') M.pause(!M.paused); else if (e.code === 'ArrowLeft') M.step(-1); else if (e.code === 'ArrowRight') M.step(1); else return
    e.preventDefault(); e.stopPropagation()
  }
  addEventListener('keydown', key, true)
  let seen = false
  const timer = setInterval(() => { if (root.isConnected) { seen = true; if (!root.hidden) tick() } else if (seen) { clearInterval(timer); removeEventListener('keydown', key, true) } }, 200)
  tick()
  return { root, tick }
}
