import * as THREE from 'three'
import './ui/style.css'
import { fetchFine, loadMap } from './core/assets.ts'
import { Sound } from './core/audio.ts'
import { DIFFICULTY, type Difficulty, type Mode } from './core/rules.ts'
import { Game, type Settings } from './game.ts'
import { ANGLES, Eye, type Angle } from './input/camera.ts'
import { Room, Solo, seat, serverUrl, type Lobby, type Setup } from './net/link.ts'
import { ME } from './core/me.ts'
import { AUTO, MANY, drop, keep, kept as keptBattles, type Kept } from './core/saves.ts'
import { G } from './render/shade.ts'
import { View, type Quality } from './render/view.ts'
import { World } from './sim/world.ts'
import { asset, clock, h } from './ui/dom.ts'
import { Hud } from './ui/hud.ts'
import { Loading } from './ui/loading.ts'
import { soundSettings, stepMusic } from './ui/music.ts'

const $ = <T extends HTMLElement>(s: string) => document.querySelector<T>(s)!
const cv = $<HTMLCanvasElement>('#view'), over = $<HTMLCanvasElement>('#over'), ui = $('#ui'), loading = $('.load')
/** King David runs while something is made ready (ui/loading.ts) */
const run = new Loading()
// (the test scripts of web/.tmp play at once: they find no run, and no waiting for Enter)
const hasty = import.meta.env.DEV && navigator.webdriver && !new URLSearchParams(location.search).has('run')

const DEFAULTS: Settings = { quality: 'high', master: 1, sfx: 1, ambience: 1, music: 0.5, musicSelect: false, song: 0, edge: true, scale: 1, bars: false, night: true, lens: 'wide', angle: 2, look: 0.5, invert: 0 }
let kept: Partial<Settings> = {}
try { kept = JSON.parse(localStorage.getItem('sr-settings') ?? '{}') as Partial<Settings> } catch { /* a fresh start */ }
const set: Settings = { ...DEFAULTS, ...kept }

/** sensible first quality guess from hardware when the player has not saved a choice in Settings */
function guessQuality(gl: THREE.WebGLRenderer): Quality {
  const ctx = gl.getContext()
  const maxTex = gl.capabilities.maxTextureSize || 4096
  const cores = navigator.hardwareConcurrency || 4
  const mem = (navigator as Navigator & { deviceMemory?: number }).deviceMemory ?? 8
  let renderer = ''
  try { const ext = ctx.getExtension('WEBGL_debug_renderer_info'); if (ext) renderer = String(ctx.getParameter(ext.UNMASKED_RENDERER_WEBGL) || '') } catch { /* privacy browser */ }
  if (/SwiftShader|llvmpipe|Software|Microsoft Basic Render/i.test(renderer) || maxTex < 4096 || cores <= 2 || mem <= 2) return 'low'
  if (/Intel.*(HD|UHD|GMA|Iris|Graphics)|Mali|Adreno|PowerVR|Apple GPU/i.test(renderer) && !/Arc|M[1-9]/i.test(renderer)) return 'medium'
  if (cores <= 4 || mem <= 4) return 'medium'
  return 'high'
}
const INVERT = ['Off', 'Left / right', 'Up / down', 'Both'] as const
const sound = new Sound()
const save = () => { try { localStorage.setItem('sr-settings', JSON.stringify(set)) } catch { /* private window */ } apply() }
const apply = () => { document.documentElement.style.setProperty('--u', String(set.scale)); sound.set({ master: set.master, sfx: set.sfx, ambience: set.ambience, music: set.music }) }
sound.music.select = !!set.musicSelect; sound.music.choice = set.song | 0
apply()
addEventListener('pointerdown', () => void sound.wake(), { capture: true }); addEventListener('keydown', () => void sound.wake(), { capture: true })

async function begin() {
  if (!hasty) run.show()
  let gl: THREE.WebGLRenderer
  try { gl = new THREE.WebGLRenderer({ canvas: cv, antialias: true, stencil: true, powerPreference: 'high-performance' }) } catch { run.hide(); loading.replaceChildren(h('p', null, 'This game needs WebGL 2. Turn on hardware acceleration in your browser, or use a newer one.')); return }
  gl.outputColorSpace = THREE.LinearSRGBColorSpace; gl.info.autoReset = false
  if (!kept.quality) set.quality = guessQuality(gl)
  const a = await loadMap('perazim', (f) => run.done(f * 0.8))
  const view = new View(gl, a, set.quality)
  // Release one-shot raw buffers already unpacked into Scenery and Rocks to lower JS heap.
  a.scatter = new Uint8Array(0); a.rock.bytes = new Uint8Array(0)
  for (const f of view.terrain.prepare()) { run.done(0.8 + f * 0.15); await new Promise((r) => setTimeout(r)) }
  let game: Game | null = null, hud: Hud | null = null, sheet: HTMLElement | null = null, room: Room | null = null, tick = 0

  // ------------------------------------------------------------ the island behind the menus
  const still = new World(a.map, { trees: view.scenery.trees }), idle = new Eye(a.map)
  run.done(0.98); await new Promise((r) => setTimeout(r))
  view.warm(idle.cam)
  const rest = () => { ME.team = 0; G.uSightOn.value = 0; view.fresh(still); view.marks?.clear(); view.marks?.done(); idle.angle = 1; idle.go(20, 120, true, 485); over.getContext('2d')!.clearRect(0, 0, over.width, over.height) }

  // ------------------------------------------------------------ sheets
  /** the pause menu or its settings are up: draws them again */
  let redo: (() => void) | null = null
  const open = (e: HTMLElement | null) => { redo = null; sheet?.remove(); sheet = e; if (e) { ui.append(e); e.querySelector<HTMLElement>('[data-first]')?.focus() } }
  const big = (t: string, f: () => void, cls = '') => h('button.big' + cls, { onclick: () => { sound.play('click', 0.6); f() } }, t)
  const seg = <T,>(all: readonly (readonly [T, string])[], now: T, on: (v: T) => void, off = false) => { const e = h('div.seg'); const draw = (v: T) => e.replaceChildren(...all.map(([k, t]) => h('button' + (k === v ? '.on' : ''), { disabled: off, onclick: () => { draw(k); on(k); sound.play('click', 0.5) } }, t))); draw(now); return e }
  const veil = (kids: (Node | null)[], clear = false) => h('div.veil' + (clear ? '.clear' : ''), null, ...kids)
  const card = () => h('div.mapcard', null, h('img', { src: a.thumb, alt: '' }), h('div', null, h('h3', null, a.map.meta.name), h('p', null, 'A mountain island cut by one river. Two Temples stand on high terraces at its ends, and five free gold mines lie between them.')))

  const title = () => { if (!room) sound.music.net(null); if (location.hash) history.replaceState(null, '', location.pathname + location.search); open(veil([h('div.title', null, h('img.t', { src: asset('title.webp'), alt: 'Sovereign Realms' }), h('p', null, 'Raise a kingdom, lead an army, and take the island.'), h('div.menu', null, battles[0] ? big('Continue', () => resume(battles[0]), '.go') : null, big('Play', solo, battles[0] ? '' : '.go'), battles.length ? big('Saved battles', shelf) : null, big('Multiplayer', () => many()), big('Controls', () => keys(title)), big('Settings', () => options(title))))], true)) }
  // ------------------------------------------------------------ kept battles
  let battles: Kept[] = []
  const QUICK = 'quick'
  const look = async () => { battles = await keptBattles() }
  const put = async (id: string) => { const k = game?.kept(id); if (!k) return false; try { await keep(k); await look(); const old = battles.filter((b) => b.id !== AUTO && b.id !== QUICK).slice(MANY); for (const b of old) await drop(b.id); return true } catch { return false } }
  const ago = (t: number) => { const m = Math.round((Date.now() - t) / 60000); return m < 1 ? 'just now' : m < 60 ? `${m} min ago` : m < 1440 ? `${Math.round(m / 60)} h ago` : new Date(t).toLocaleDateString() }
  const shelf = () => open(veil([h('div.sheet.panel', null, h('h2', null, 'Saved battles'), ...battles.map((b) => h('div.kept', null, h('div', null, h('b', null, `${a.map.meta.name}, ${DIFFICULTY[b.setup.difficulty]}`), h('small', null, `${b.about}  ·  ${b.id === AUTO ? 'kept by itself, ' : b.id === QUICK ? 'kept with F5, ' : ''}${ago(b.at)}`)), big('Play', () => resume(b)), big('Delete', () => { void drop(b.id).then(look).then(() => (battles.length ? shelf() : title())) }))), battles.length ? null : h('p.soft', null, 'None yet.'), h('div.foot', null, big('Back', title)))]))
  const resume = async (b: Kept) => {
    if (!hasty) { run.show(); await breath() }
    start(b.setup, null, b)
    const g = game!, tick = setInterval(() => { run.done(g.backAt); if (g !== game || !g.back) clearInterval(tick) }, 60)
    g.onBack = (same) => { if (!same) { run.hide(); quit(); void drop(b.id).then(look).then(() => { title(); open(veil([h('div.sheet.panel', null, h('h2', null, 'This battle is lost'), h('p', null, 'It was kept by an older version of the game and does not run the same any more.'), h('div.foot', null, big('Back', title, '.go')))])) }) } else void hold(g).then(() => g.note('Your battle goes on', 27)) }
  }
  // (the original's DEV MODE switch and its fog of war, both remembered)
  const pick = { dev: false, fog: true }
  try { pick.dev = localStorage.getItem('sr-dev') === '1'; pick.fog = localStorage.getItem('sr-fog') !== '0' } catch { /* a fresh start */ }
  const note = (k: string, v: string) => { try { localStorage.setItem(k, v) } catch { /* private window */ } }
  const devSwitch = () => { const b = h('b'), t = h('div.hintline'), e = h('button.wide', { style: 'display:block;text-align:left', onclick: () => { pick.dev = !pick.dev; note('sr-dev', pick.dev ? '1' : '0'); sound.play('click', 0.5); draw() } }, b, t), draw = () => { e.classList.toggle('on', pick.dev); b.textContent = pick.dev ? 'DEV MODE: ON' : 'DEV MODE: OFF'; t.textContent = pick.dev ? 'Any battle map opens as a test world: both sides maxed out, dev tools on F10. Click to play normally.' : 'Click to open any battle map as a test world: both sides maxed out, dev tools on F10.' }; draw(); return e }
  const ON = [[true, 'On'], [false, 'Off']] as const
  const solo = () => {
    let d: Difficulty = 1
    open(veil([h('div.sheet.panel', null, h('h2', null, 'New battle'), card(), h('div.lab', null, 'Enemy commander'), seg(DIFFICULTY.map((n, i) => [i as Difficulty, n] as const), d, (v) => { d = v }), h('div.lab', null, 'Fog of war'), seg(ON, pick.fog, (v) => { pick.fog = v; note('sr-fog', v ? '1' : '0') }), devSwitch(), h('div.foot', null, big('Back', title), big('Begin', () => launch({ map: 'perazim', seed: (Math.random() * 2 ** 31) | 0, difficulty: d, mode: pick.dev ? 'max' : 'normal', fog: pick.fog, heroes: [true, false], you: 0, players: [{ id: 0, name: 'You', side: 0, here: true, host: true }] }, null), '.go')))]))
  }
  let name = ''; try { name = localStorage.getItem('sr-name') ?? '' } catch { /* none kept */ }
  const many = (why = '', code = '') => {
    const field = (v: string, ph: string, n: number) => h('input.field', { value: v, placeholder: ph, maxLength: n, spellcheck: false }) as HTMLInputElement
    const who = field(name, 'Your name', 18), at = field(code, 'Code', 4); at.classList.add('code')
    const keep = () => { name = who.value.trim() || 'Player'; try { localStorage.setItem('sr-name', name) } catch { /* fine */ } return name }
    const join = () => { if (at.value.trim().length === 4) enter(new Room(serverUrl(), { t: 'join', name: keep(), code: at.value.trim().toUpperCase() })); else at.focus() }
    at.addEventListener('keydown', (e) => { if (e.key === 'Enter') join() })
    open(veil([h('div.sheet.panel', null, h('h2', null, 'Multiplayer'), why ? h('p.bad', null, why) : null, h('div.lab', null, 'Name'), who, h('div.lab', null, 'Join a friend\'s room'), h('div.row', null, at, big('Join', join)), h('div.lab', null, 'Or open your own and share its code'), h('div.foot', { style: 'margin-top:0' }, big('Back', title), big('Open a room', () => enter(new Room(serverUrl(), { t: 'make', name: keep() })), '.go')))]))
  }
  const enter = (r: Room) => {
    room = r
    r.onLobby = lobby; r.onStart = (s) => void launch(s, r); r.onSong = (song, ago) => sound.music.net({ song, ago })
    r.onGone = (why) => { room = null; if (game) { game.note(why, 31, true); game.paused = true; setTimeout(() => { quit(); many(why) }, 2500) } else many(why) }
    r.onNote = (t, bad) => game?.note(t, 26, bad)
    r.onPause = (on, by) => { if (!game) return; game.paused = on; if (on) pause(by); else open(null) }
    open(veil([h('div.sheet.panel', null, h('p', null, 'Reaching the server'))]))
  }
  /** Standard, Dev Blank, Dev Max: a click goes on to the next */
  const modes = (m: Mode, boss: boolean) => {
    const all: Mode[] = ['normal', 'blank', 'max'], name = { normal: 'Standard', blank: 'Dev Blank', max: 'Dev Max' }, about = { normal: 'Regular match. Click Standard to cycle through Dev Blank and Dev Max.', blank: 'Regular starting kingdoms. Host F10 tools give both sides infinite resources and instant builds.', max: 'Max buildings, full armies, heroes and mounts. Host F10 tools affect both sides.' }
    return h('div', null, h('button.wide' + (m === 'normal' ? '' : '.on'), { style: 'margin-top:0', disabled: !boss, onclick: () => { sound.play('click', 0.5); room?.tell({ t: 'mode', mode: all[(all.indexOf(m) + 1) % 3] }) } }, name[m]), h('div.hintline', null, boss || m !== 'normal' ? about[m] : 'Regular match.'))
  }
  const lobby = (l: Lobby) => {
    if (game) return
    const me = l.players.find((p) => p.id === l.you)!, boss = me.host, link = `${location.origin}${location.pathname}#${l.code}`
    const side = (s: 0 | 1, t: string) => { const ps = l.players.filter((p) => p.side === s); return h('button.side' + (me.side === s ? '.on' : ''), { onclick: () => room?.tell({ t: 'side', side: s }) }, h('b', null, t), ...(ps.length ? ps.map((p) => h('div' + (p.here ? '' : '.soft'), null, p.name + (p.host ? ' (host)' : '') + (p === me && !p.host ? ' (you)' : ''))) : [h('div.soft', null, `${DIFFICULTY[l.difficulty]} commander`)])) }
    const copy = big('Copy link', () => { void navigator.clipboard?.writeText(link).then(() => { copy.textContent = 'Copied' }) })
    const alone = l.players.every((p) => p.side === me.side)
    open(veil([h('div.sheet.panel', null, h('h2', null, 'Room ', h('span.codeb', null, l.code)), h('div.row', { style: 'align-items:center;margin-bottom:14px' }, h('p.soft', { style: 'flex:1' }, 'Friends join with this code or the link. Players on one side share a realm; an empty side is led by the commander.'), copy), h('div.sides', null, side(0, 'North Temple'), side(1, 'South Temple')),
      h('div.lab', null, 'Match'), modes(l.mode ?? 'normal', boss), h('div.lab', null, 'Fog of war'), boss ? seg(ON, l.fog ?? true, (v) => room?.tell({ t: 'mode', fog: v })) : h('div.wide', { style: 'margin-top:0;opacity:.7' }, `${l.fog ?? true ? 'On' : 'Off'}  (the host decides)`),
      alone ? h('div.lab', null, 'Enemy commander') : null, alone ? seg(DIFFICULTY.map((n, i) => [i as Difficulty, n] as const), l.difficulty, (v) => room?.tell({ t: 'level', difficulty: v }), !boss) : null,
      h('div.foot', null, big('Leave', () => { room?.leave(); room = null; title() }), boss ? big('Begin', () => room?.tell({ t: 'start' }), '.go') : h('div.big', { style: 'opacity:.6' }, 'Waiting for the host')))]))
  }
  /** the fog of war: a battle alone changes at once; between players the host chose */
  const fogRow = () => {
    const g = game, w = g?.world, on = w ? w.fog && !w.cheat?.eyes[g!.sides.home] : pick.fog
    return [h('div.lab', null, 'Fog of war'), g?.link.online ? h('div.wide', { style: 'margin-top:0;opacity:.7' }, `${on ? 'On' : 'Off'}  (the host decides)`) : seg(ON, on, (v) => { pick.fog = v; note('sr-fog', v ? '1' : '0'); if (g && v !== (g.world.fog && !g.world.cheat?.eyes[g.sides.home])) g.send1({ c: 'dev', k: 'eyes', u: [], t: g.sides.home as 0 | 1 }) })]
  }
  /** between players the host may turn the DEV tools on and off while the battle runs */
  const devRow = () => {
    const g = game
    if (!g?.link.online) return []
    const on = g.orders.dev
    return [h('div.lab', null, 'Dev Mode (F10)'), g.orders.host === g.link.me ? seg(ON, on, (v) => g.send1({ c: 'dev', k: v ? 'on' : 'off', u: [] })) : h('div.wide', { style: 'margin-top:0;opacity:.7' }, `${on ? 'On' : 'Off'}  (host only)`)]
  }
  const options = (back: () => void) => {
    const snd = soundSettings(sound, set, save, () => sound.play('click', 0.4))
    const slide = (k: 'scale' | 'look', t: string, lo = 0, hi = 1) => { const n = h('span'), say = () => { n.textContent = `${Math.round(set[k] * 100)}%` }; say(); return [h('div.lab', { style: 'display:flex;justify-content:space-between' }, t, n), h('input', { type: 'range', min: String(lo), max: String(hi), step: '0.05', value: String(set[k]), 'aria-label': t, oninput: (e: Event) => { set[k] = +(e.target as HTMLInputElement).value; say(); if (k !== 'scale') save() }, onchange: save })] }
    const yes = (k: 'edge' | 'bars' | 'night', t: string) => [h('div.lab', null, t), seg([[true, 'On'], [false, 'Off']] as const, set[k], (v) => { set[k] = v; save() })]
    open(veil([h('div.duo', null, h('div.sheet.panel', null, h('h2', null, 'Settings'), h('div.lab', null, 'Picture'), seg([['low', 'Light'], ['medium', 'Medium'], ['high', 'Full detail']] as const, set.quality, (v: Quality) => { set.quality = v; view.set(v); save() }), ...snd.rows, ...slide('scale', 'Size of the panels', 0.7, 1.4), h('div.lab', null, 'Camera angle'), seg(ANGLES.map((t, i) => [i as Angle, t] as const), set.angle, (v) => { set.angle = v; save() }), ...slide('look', 'Look speed', 0.1, 2), h('div.lab', null, 'Invert look'), seg(INVERT.map((t, i) => [i, t] as const), set.invert, (v) => { set.invert = v; save() }), h('div.lab', null, 'First-person view'), seg([['wide', 'Wide'], ['medium', 'Medium']] as const, set.lens, (v) => { set.lens = v; save() }), ...yes('edge', 'Move the view at the screen\'s edge'), ...yes('bars', 'Health bars on every hurt troop'), ...yes('night', 'Day and night'), ...fogRow(), ...devRow(), h('div.foot', null, big('Done', back, '.go'))), snd.panel)]))
  }
  const keys = (back: () => void) => {
    const L = (t: string, ...rows: [string, string][]) => [h('h4', null, t), ...rows.map(([k, v]) => h('div', null, v, h('kbd', null, k)))]
    open(veil([h('div.sheet.panel', { style: 'width:min(860px,94vw);max-height:92vh;overflow:auto' }, h('h2', null, 'Controls'), h('div.keys', null,
      ...L('The view', ['WASD / arrows', 'Move'], ['Wheel', 'Nearer, farther; past the end: into a hero and out'], ['Q  E / right or middle drag', 'Turn'], ['R', 'North up'], ['V', 'First person (no troops chosen)'], ['N', 'Postcard'], ['Space', 'To the chosen'], ['.', 'Next free Builder'], [',', 'Last alert'], ['C', 'Temple'], ['F6', 'Hide the panels'], ['F10', 'DEV tools'], ['F7', 'DEV: play the enemy, or both'], ['F8', 'DEV: unstick the chosen']),
      ...L('Troops', ['Click / drag', 'Choose; a foe: attack him'], ['Alt + click', 'Take control of him'], ['Alt + click', 'All of a kind in view'], ['Shift + click', 'Add, take out'], ['Right-click', 'Go, attack, mend, claim, ride, follow'], ['Right-drag', 'Go and face that way'], ['Alt + right-click', 'At a walk'], ['Shift', 'After the last order'], ['Ctrl + right-click', 'Shoot at the ground'], ['A', 'Attack-move'], ['S', 'Stop'], ['P, points, Enter', 'Patrol, there and back'], ['V, click', 'Guard'], ['F', 'Next formation'], ['M', 'March together'], ['G', 'Next stance (its button: all, and Retreat)'], ['O', 'Spy: roam'], ['Z', 'Dismount, or find the Lion'], ['K', 'Dismiss'], ['Shift + 1 to 6', 'Join a platoon'], ['Alt + click its row', 'Guard a platoon'], ['Del', 'Disband it'], ['1 to 6', 'Choose it and go there'], ['Ctrl + A', 'Whole army']),
      ...L('The realm', ['B, then 1 to 4', 'Build'], ['T', 'Turn a building, placed or standing'], ['Ctrl + click', 'Placing: plan it for free'], ['Right-click', 'A plan: away with it'], ['Right-click', 'Builders: fell a tree, clear a rock'], ['X', 'Builders: mend what is hurt'], ['Delete, twice', 'Pull a building down'], ['U', 'Raise the chosen building'], ['Shift + 1 to 6', 'A yard: its recruits join'], ['Right-click', 'A yard: rally point. A catapult tower: aim']),
      ...L('Play one yourself', ['Tab / Enter / double-click', 'In and out'], ['J', 'The other hero'], ['V', 'First person'], ['WASD, Shift', 'Walk, run (or press the way twice)'], ['Space', 'Jump'], ['Click', 'Strike: three cuts, one after the other'], ['Hold right', 'Bow: draw, let go to shoot'], ['Click, drawing', 'Bow: hold it drawn, again: let down'], ['Hold left', 'Spy: spyglass'], ['Space twice', 'Spy: up a tree'], ['F', 'Draw or sheathe the sword'], ['Wheel / hold middle', 'Zoom'], ['Right-click', 'The Temple\'s doors, and its altar'], ['C', 'Follow me'], ['Alt', 'The pointer, for the panels'], ['Right-click', 'At the altar: pray']),
      ...L('Command mode', ['R', 'On and off: clicks at the crosshair command'], ['Click', 'Choose (Shift: more, twice: play)'], ['Right-click', 'Attack, go there, follow, guard (twice: at a run)'], ['Shift + right-click', 'One after the other'], ['P, points, Enter', 'Patrol'], ['Esc', 'Let the chosen go']),
      ...L('Lion and horses', ['Shift / Z', 'Mount, dismount'], ['Space', 'Jump; the Lion: hold to flap'], ['Shift in the air', 'Dive'], ['Click', 'The Lion pounces'], ['Right-click', 'The rider strikes']),
      ...L('The game', ['Esc / P', 'Pause (P: nobody chosen)'], ['F5 / F9', 'Save quickly, go back to it'], ['V  L  I  U  X', 'Paused: camera angle, look speed, invert look, music, leave'], ['F1', 'This list'])), h('div.foot', null, big('Done', back, '.go')))]))
  }
  let quits: () => void = () => {}
  /** the letters of the pause menu (and of its settings), and Enter for the button that goes on; F5 keeps the battle, F9 goes back to it */
  const menuKey = (e: KeyboardEvent) => {
    const typing = e.target instanceof HTMLInputElement && e.target.type !== 'range', c = e.code
    if (e.ctrlKey || e.metaKey || e.repeat || typing) return
    if ((c === 'Enter' || c === 'NumpadEnter') && sheet && !sheet.querySelector('.title') && !(room && !game)) { const at = document.activeElement, go = [...sheet.querySelectorAll<HTMLButtonElement>('button.big.go')].pop(); if (go && !(at instanceof HTMLButtonElement && sheet.contains(at) && at !== go)) { e.preventDefault(); e.stopImmediatePropagation(); go.click() } return }
    if ((c === 'F5' || c === 'F9') && game && !room) {
      e.preventDefault(); const g = game
      if (c === 'F5') void put(QUICK).then((ok) => { g.note(ok ? 'Battle saved (F9 goes back to it)' : 'The battle cannot be saved now', ok ? 27 : 31, !ok); sound.play(ok ? 'click' : 'error', 0.5) })
      else { const b = battles.find((k) => k.id === QUICK); if (b) { void resume(b) } else { g.note('No quick save yet (F5)', 31, true); sound.play('error', 0.5) } }
      return
    }
    if (!game?.paused || !sheet || !redo) return
    const again = redo
    if (c === 'KeyV') set.angle = ((set.angle + 1) % 3) as Angle
    else if (c === 'KeyL') { const n = Math.round(set.look * 4) / 4 + 0.25; set.look = n > 1.501 ? 0.25 : n }
    else if (c === 'KeyI') set.invert = ((set.invert + 1) % 4) as typeof set.invert
    else if (c === 'KeyU') set.music = stepMusic(set.music)
    else if (c === 'KeyX') { e.stopImmediatePropagation(); quits(); return } else return
    e.preventDefault(); e.stopImmediatePropagation(); sound.play('click', 0.5); save(); again()
  }
  addEventListener('keydown', menuKey, true)
  const musicLine = () => `Music ${set.music <= 0 ? 'off' : Math.round(set.music * 100) + ' %'}   ·   U changes it`
  const pause = (by = '') => {
    const g = game
    if (!g) return
    if (document.pointerLockElement) document.exitPointerLock()
    const ask = (on: boolean) => { if (room) room.tell({ t: 'pause', on }); else { g.paused = on; if (!on) open(null) } }
    if (!g.paused && !by) { if (room) { ask(true); return } g.paused = true }
    const again = () => pause(by)
    let sure = !room
    const keepIt = () => { const b = big('Save battle', () => { void put(`${Date.now()}`).then((ok) => { b.textContent = ok ? 'Saved' : 'Could not be saved' }) }); return b }
    void put(AUTO)
    const give = big(room ? 'Give up' : 'Leave (it is kept)', () => { if (!sure) { sure = true; give.textContent = 'Really? Click again'; return } if (room) { ask(false); g.do({ c: 'yield' }) } else void leave() })
    open(veil([h('div.sheet.panel', { style: 'width:340px' }, h('h2', null, 'Paused'), h('p.soft.mus', { style: 'margin:-8px 0 12px' }, musicLine()), by && room ? h('p.soft', { style: 'margin-bottom:12px' }, `by ${by}`) : null, h('div.menu', { style: 'width:100%' }, big('Resume', () => ask(false), '.go'), room || g.world.over >= 0 ? null : keepIt(), big('Controls', () => keys(again)), big('Settings', () => { const o = () => { options(again); redo = o }; o() }), give), h('p.soft', { style: 'margin-top:12px;font-size:12.5px;line-height:1.7' }, ...['V   Camera: ' + ANGLES[set.angle], `L   Look speed: ${Math.round(set.look * 100)}%`, 'I   Invert look: ' + INVERT[set.invert], 'X   ' + (room ? 'Give up' : 'Leave')].flatMap((t) => [t, h('br')])))]))
    redo = again; quits = () => give.click()
  }
  const ended = (won: boolean) => {
    if (!room) void drop(AUTO).then(look)
    const g = game!, me = g.sides.home, R = g.world.realms[me], E = g.world.realms[1 - me], row = (t: string, a: number, b: number) => h('tr', null, h('td', null, t), h('td', null, String(a)), h('td', null, String(b)))
    open(veil([h('div.sheet.panel', null, h('h2', { style: won ? '' : 'color:var(--red)' }, won ? 'Victory' : 'Defeat'), h('p', { style: 'margin-bottom:14px' }, `${g.world.buildings.some((b) => b.kind === 'castle' && b.team !== g.world.over && b.hp > 0) ? (won ? 'The enemy gave up' : 'You gave up') : won ? 'The enemy\'s Temple has fallen' : 'Your Temple has fallen'}.`),
      h('table.stats', { style: 'margin-bottom:12px' }, ...[['Time', clock(g.world.time)], ['Map', a.map.meta.name], g.link.online ? ['Match', 'Multiplayer'] : ['Difficulty', DIFFICULTY[g.setup.difficulty]]].map(([k, v]) => h('tr', null, h('td', null, k), h('td', null, v)))),
      h('table.stats', null, h('tr', null, h('th', null, ''), h('th', null, 'You'), h('th', null, 'Enemy')), row('Troops recruited', R.trained, E.trained), row('Troops lost', R.lost, E.lost), row('Enemies slain', R.killed, E.killed), row('Buildings lost', R.lostBuildings, E.lostBuildings), row('Enemy buildings razed', R.razed, E.razed), row('Gold mined', Math.round(R.mined), Math.round(E.mined))),
      h('div.foot', null, big('Main menu', () => { room?.leave(); room = null; void leave() }), big('Keep watching', () => open(null)), room ? null : big('Play again', () => { const d = g.setup; quit(); void launch({ ...d, seed: (Math.random() * 2 ** 31) | 0 }, null) }, '.go')))]))
  }

  // ------------------------------------------------------------ a battle
  const quit = () => { void put(AUTO).then((ok) => { if (ok && !game && sheet?.querySelector('.title')) title() });  game?.unlisten(); hud?.root.remove(); game = null; hud = null; document.body.style.cursor = ''; sound.hush(); rest() }
  /** the picture gets to the screen before the work begins */
  const breath = () => new Promise((r) => setTimeout(r, 60))
  /** all is ready: a battle alone stands still until Enter is pressed (nothing of this goes into its log) */
  const hold = async (g: Game) => { if (!run.up) return; g.paused = true; await breath(); await run.ready(true); if (game === g) g.paused = false }
  const launch = async (s: Setup, r: Room | null) => { if (hasty) { start(s, r); return } run.show(); await breath(); start(s, r); if (r) { await breath(); await run.ready(false) } else await hold(game!) }
  const leave = async () => { if (!hasty) { run.show(); await breath() } quit(); title(); await run.ready(false) }
  const start = (s: Setup, r: Room | null, b: Kept | null = null) => {
    if (game) quit()
    open(null); G.uSightOn.value = 1
    const g = new Game(a, view, sound, set, over, r ?? new Solo(b ? { log: b.log, steps: b.steps } : undefined), s, b)
    game = g; hud = new Hud(g, a.thumb, { help: () => { if (!r) g.paused = true; keys(() => { if (!r) g.paused = false; open(null) }) }, pause: () => pause() })
    ui.append(hud.root); g.listen(cv); g.onPause = () => pause(); g.onOver = ended
    if (!b) g.note(g.team ? 'You hold the south Temple' : 'You hold the north Temple', 27)
    Object.assign(window.SR!, { world: g.world, eye: g.eye })
  }
  let contextLost = false
  cv.addEventListener('webglcontextlost', (e) => {
    e.preventDefault(); contextLost = true
    if (game && !room) game.paused = true
    open(veil([h('div.sheet.panel', null, h('h2', null, 'Graphics paused'), h('p', null, 'The browser reset the graphics device. Waiting to restore, or reload to continue.'), h('div.foot', null, big('Reload', () => location.reload(), '.go')))]))
  })
  cv.addEventListener('webglcontextrestored', () => { location.reload() })

  addEventListener('keydown', (e) => { if (e.code === 'F1' && game && !sheet) { e.preventDefault(); const g = game; if (!room) g.paused = true; keys(() => { if (!room) g.paused = false; open(null) }) } if (e.code === 'F6' && game) { e.preventDefault(); ui.style.visibility = ui.style.visibility ? '' : 'hidden' } if (e.code === 'KeyU' && game?.paused && sheet?.querySelector('.mus')) { set.music = stepMusic(set.music); save(); sheet.querySelector('.mus')!.textContent = musicLine() } if (e.code === 'F3' && hud) { e.preventDefault(); hud.showFps = !hud.showFps } if (e.code === 'Escape' && game?.paused && sheet && !room) { game.paused = false; open(null) } })
  let resizeTimer = 0
  addEventListener('resize', () => { view.resize(); clearTimeout(resizeTimer); resizeTimer = window.setTimeout(() => view.resize(), 120) })
  // (a battle alone is kept by itself: every minute, and when the page is left)
  setInterval(() => { if (game && !room && !game.paused) void put(AUTO) }, 60000)
  addEventListener('pagehide', () => { void put(AUTO) })
  document.addEventListener('visibilitychange', () => { if (document.hidden) void put(AUTO); if (document.hidden && game && !room && !game.paused && game.world.over < 0) pause() })

  Object.assign(window, { SR: { G, view, gl, models: a.models, sound, set, start, world: still, eye: idle, get game() { return game } } })
  rest()
  let last = performance.now()
  gl.setAnimationLoop(() => {
    const now = performance.now(), rawMs = now - last, dt = Math.min(0.1, rawMs / 1000); last = now
    if (contextLost || document.hidden) return
    gl.info.reset()
    if (game) { game.frame(dt); hud?.update(now, dt) } else { idle.turn(dt * 0.025); idle.update(dt, innerWidth / innerHeight, null); view.draw(still, idle, 1, dt, null) }
    if (tick > 20 && (!game || !game.paused)) view.adapt(rawMs, now)
    if (++tick === 3) { void run.ready(false); loading.classList.add('gone'); setTimeout(() => loading.remove(), 900); a.models.stream(fetchFine) }
  })
  const back = seat(), code = location.hash          // (the title takes it off the address)
  await look(); title()
  if (back) enter(new Room(serverUrl(), { t: 'again', ...back }))
  else if (/^#[A-Z]{4}$/i.test(code)) many('', code.slice(1).toUpperCase())
}
declare global { interface Window { SR?: Record<string, unknown> } }
begin().catch((e: unknown) => { console.error(e); run.hide(); loading.replaceChildren(h('p', null, 'The game could not be loaded. Check your connection and reload the page.')) })
