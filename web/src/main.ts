import * as THREE from 'three'
import './ui/style.css'
import { fetchFine, loadMap } from './core/assets.ts'
import { Sound } from './core/audio.ts'
import { DIFFICULTY, type Difficulty, type Mode } from './core/rules.ts'
import { Game, type Settings } from './game.ts'
import { ANGLES, Eye, type Angle } from './input/camera.ts'
import { Room, Solo, lastSeat, seat, serverUrl, type Lobby, type Setup, type Shared } from './net/link.ts'
import { Hearth, canDirect } from './net/direct.ts'
import { kindOf, unseal } from './net/invite.ts'
import { ME } from './core/me.ts'
import { VERSION } from './net/version.ts'
import { AUTO, QUICK, RULES_AGE, drop, keep, kept as keptBattles, problem, type Kept } from './core/saves.ts'
import { unpack, type Snap } from './net/snapshot.ts'
import { FRAMES, Pace, type Frames } from './render/pace.ts'
import { G } from './render/shade.ts'
import { RUNGS, Smart } from './render/smart.ts'
import { View, type Quality } from './render/view.ts'
import { World } from './sim/world.ts'
import { apart, app, canInstall, canQuit, canSize, desktop, install, quitGame, size, sizeTo, stepSize, windowSizes } from './ui/app.ts'
import { Seeker, announce, canMeet, found, type Beacon } from './net/meet.ts'
import { inviteSheet, replySheet } from './ui/direct.ts'
import { I, asset, clock, copied, h, icon } from './ui/dom.ts'
import { Hud } from './ui/hud.ts'
import { Loading } from './ui/loading.ts'
import { mapView } from './ui/mapview.ts'
import { soundSettings, stepMusic } from './ui/music.ts'
import { dateOf, playedOf, savesPanel, slotName } from './ui/saves.ts'
import { canFull, choose, full, isFull, keepsKeys, wantsFull } from './ui/screen.ts'
import { statsScreen } from './ui/stats.ts'
import { Tips } from './ui/tips.ts'

const $ = <T extends HTMLElement>(s: string) => document.querySelector<T>(s)!
const cv = $<HTMLCanvasElement>('#view'), over = $<HTMLCanvasElement>('#over'), ui = $('#ui'), loading = $('.load')
/** King David runs while something is made ready (ui/loading.ts) */
const run = new Loading()
// (the test scripts of web/.tmp play at once: they find no run, and no waiting for Enter)
const hasty = import.meta.env.DEV && navigator.webdriver && !new URLSearchParams(location.search).has('run')

const DEFAULTS: Settings = { quality: 'high', master: 1, sfx: 1, ambience: 1, music: 0.5, musicSelect: false, song: 0, edge: true, scale: 1, size: 1, gfx: 'smart', bars: false, night: true, lens: 'wide', angle: 2, look: 0.5, invert: 0, slide: 'zoom', share: 1, frames: 60 }
new Tips(ui)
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
const SHARES = [0.5, 0.6, 0.75, 0.85, 1], INVERT = ['Off', 'Left / right', 'Up / down', 'Both'] as const
const sound = new Sound()
const save = () => { try { localStorage.setItem('sr-settings', JSON.stringify(set)) } catch { /* private window */ } apply() }
/** the panels grow and shrink with the window, as the original's (never under 0.8), times the player's own scale */
const fit = () => Math.max(0.8, innerHeight > 1080 ? Math.min(innerHeight / 1080, innerWidth / 1600) : Math.min(1, innerHeight / 900, innerWidth / 1600)) * Math.min(1.4, Math.max(0.8, set.size))
const apply = () => { set.scale = +fit().toFixed(3); document.documentElement.style.setProperty('--u', String(set.scale)); sound.set({ master: set.master, sfx: set.sfx, ambience: set.ambience, music: set.music }) }
sound.music.select = !!set.musicSelect; sound.music.choice = set.song | 0
apply()
addEventListener('pointerdown', () => void sound.wake(), { capture: true }); addEventListener('keydown', () => void sound.wake(), { capture: true })

async function begin() {
  if (!hasty) run.show()
  let gl: THREE.WebGLRenderer
  try { gl = new THREE.WebGLRenderer({ canvas: cv, antialias: true, stencil: true, powerPreference: 'high-performance' }) } catch { run.hide(); loading.replaceChildren(h('p', null, 'This game needs WebGL 2. Turn on hardware acceleration in your browser, or use a newer one.')); return }
  gl.outputColorSpace = THREE.LinearSRGBColorSpace; gl.info.autoReset = false
  const guess = guessQuality(gl); set.quality = guess
  const a = await loadMap('perazim', (f) => run.done(f * 0.8))
  const view = new View(gl, a, set.quality); view.adaptive = false
  let rungs: [number, number] | null = null; try { const r = JSON.parse(localStorage.getItem('sr-smart') ?? 'null') as unknown; if (Array.isArray(r) && r.length === 2 && r.every((x) => Number.isInteger(x) && x >= 0 && x < RUNGS.length)) rungs = r as [number, number] } catch { /* a fresh start */ }
  const smart = new Smart(guess, rungs, (q, share) => { set.quality = q; view.at(q, share) })
  const graphics = () => { if (set.gfx === 'smart') { if (!hasty) smart.put() } else { set.quality = set.gfx; view.at(set.gfx, SHARES.includes(set.share) ? set.share : 1) } }
  graphics()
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
  /** what Esc does while this sheet is up */
  let esc: (() => void) | null = null
  const open = (e: HTMLElement | null, back: (() => void) | null = null) => { redo = null; esc = back; sheet?.remove(); sheet = e; if (game) { if (e && !game.shut) game.led.menu(); game.shut = !!e } if (e) { ui.append(e); e.querySelector<HTMLElement>('[data-first]')?.focus() } }
  const big = (t: string, f: () => void, cls = '') => h('button.big' + cls, { onclick: () => { sound.play('click', 0.6); f() } }, t)
  const seg = <T,>(all: readonly (readonly [T, string])[], now: T, on: (v: T) => void, off = false) => { const e = h('div.seg'); const draw = (v: T) => e.replaceChildren(...all.map(([k, t]) => h('button' + (k === v ? '.on' : ''), { disabled: off, onclick: () => { draw(k); on(k); sound.play('click', 0.5) } }, t))); draw(now); return e }
  const veil = (kids: (Node | null)[], clear = false) => h('div.veil' + (clear ? '.clear' : ''), null, ...kids)
  const click = () => sound.play('click', 0.6)
  const NOTE = 'Where the LORD broke through: twin peaks over the sea, a long bridge across the gorge, the falls, five mines, a pier in the south.'
  const enlarge = (extra: string[] = []) => ui.append(mapView({ name: a.map.meta.name, thumb: a.thumb, half: a.map.half }, NOTE, extra, click))
  const card = () => h('div.mapcard', null, h('button', { title: 'Enlarge the map', onclick: () => { click(); enlarge() } }, h('img', { src: a.thumb, alt: '' })), h('div', null, h('h3', null, a.map.meta.name), h('p', null, NOTE)))
  /** a question before something is lost: Enter says yes, Esc no */
  const sure = (t: string, lines: string[], yes: string, does: () => void, no: () => void, band = '') => open(veil([h('div.sheet.panel.ask', null, h('h2', null, t), band ? h('p.band', null, band) : null, ...lines.map((l) => h('p', null, l)), h('div.foot', null, big('Cancel', no), big(yes, does, '.go' + (band ? '.red' : ''))), h('p.hintline', null, 'Enter: yes  ·  Esc: cancel'))]), no)

  const title = () => {
    if (!room) sound.music.net(null)
    if (location.hash) history.replaceState(null, '', location.pathname + location.search)
    const last = battles.find((k) => !problem(k)), go = big('New game', solo, last ? '' : '.go'); go.dataset.enter = '1'
    open(veil([h('div.title', null, h('img.t', { src: asset('title.webp'), alt: 'Sovereign Realms' }), h('p.tag', null, 'RAISE A KINGDOM   ·   HOLD THE LINE'), h('div.menu.main', null,
      last ? h('div.cont', null, big('Continue', () => resume(last), '.go'), h('div', null, h('b', null, `${a.map.meta.name}, ${playedOf(last)} played`), h('small', null, dateOf(last.at)))) : null,
      go, big('Multiplayer', () => many()), big('Load game', () => saves(false, title)), big('How to play', () => keys(title)), big('Settings', () => options(title)),
      canInstall() ? big('Install the game', () => void install()) : null, canQuit() ? big('Quit', () => askQuit(title)) : null))], true))
  }
  app.onOffer = () => { if (!game && !room && sheet?.querySelector('.title')) title() }
  /** the original's Quit: only where a page may shut its own window (ui/app.ts); `last`: what is to be said or kept before */
  const askQuit = (back: () => void, lines = ['Until next time, sovereign.'], last: () => void = () => {}) => sure('Quit the game?', lines, 'Quit', () => byebye(last), back)
  const byebye = (last: () => void) => { last(); setTimeout(() => quitGame(() => { if (game) quit(); open(veil([h('div.sheet.panel', null, h('h2', null, 'Farewell'), h('p', null, 'The browser does not let the game shut this window: close it yourself (Alt + F4).'), h('div.foot', null, big('Back', title, '.go')))]), title) }), 250) }
  // ------------------------------------------------------------ kept battles
  let battles: Kept[] = []
  const look = async () => { battles = await keptBattles() }
  /** the last word of saving and loading, under the list of saves for six seconds */
  let said: { text: string; bad: boolean; at: number } | null = null
  const tell = (text: string, bad = false, quiet = false) => { said = { text, bad, at: performance.now() }; if (!quiet) game?.note(text, bad ? 31 : 27, bad) }
  const put = async (id: string, now = false) => { const g = game, k = g?.kept(id); if (!g || !k) return false; let state: Snap | null = null; try { state = g.state } catch (e) { console.warn('kept by its orders only:', e); if (k.cut) return false } try { await keep(k, state, now); await look(); return true } catch { return false } }
  const write = async (id: string) => { const over = (game?.world.over ?? -1) >= 0, ok = await put(id); tell(ok ? `Game saved: ${slotName(id)}` : over ? 'The match is over: there is nothing to save' : 'The game cannot be saved now', !ok); return ok }
  /** SAVE GAME or LOAD GAME, from the title or the pause menu */
  const saves = (save: boolean, back: () => void) => open(veil([savesPanel({ save, map: a.map.meta.name, thumb: a.thumb, match: !!game, all: () => battles, said: () => said, write, load: (k) => void resume(k), drop: (id) => drop(id).then(look), enlarge: (k, t) => enlarge([t, `${DIFFICULTY[k.setup.difficulty]}  ·  ${playedOf(k)} played` + (k.gold === undefined ? '' : `  ·  ${k.gold} gold  ·  ${k.food} food  ·  ${k.troops} troops`)]), back, click })]), back)
  const resume = async (b: Kept) => {
    const no = problem(b); if (no) { tell(no, true); sound.play('error', 0.5); redo?.(); return }
    if (!hasty) { run.show(); await breath() }
    // (its state as it was; should that not be readable, the battle is run again from its beginning)
    let state: Snap | null = null
    if (b.snap) try { state = await unpack(b.snap as Uint8Array<ArrayBuffer>) } catch (e) { console.warn(e) }
    const lost = () => { run.hide(); if (game) quit(); title(); open(veil([h('div.sheet.panel', null, h('h2', null, 'It cannot be loaded'), h('p', null, 'The file cannot be read. The save stays in the list until you delete it.'), h('div.foot', null, big('Back', title, '.go')))])) }
    if (state) try { start(b.setup, null, b, state) } catch (e) { console.warn('its state cannot be put back:', e); state = null }
    if (!state) { if (b.cut || b.age !== RULES_AGE || !Array.isArray(b.log)) { lost(); return } start(b.setup, null, b) }
    const g = game!, tick = setInterval(() => { run.done(g.backAt); if (g !== game || !g.back) clearInterval(tick) }, 60)
    g.onBack = (same) => { if (!same) lost(); else void hold(g).then(() => tell(`Game loaded: ${slotName(b.id)}`)) }
  }
  // (the original's DEV MODE switch and its fog of war, both remembered)
  const pick = { dev: false, fog: true }
  try { pick.dev = localStorage.getItem('sr-dev') === '1'; pick.fog = localStorage.getItem('sr-fog') !== '0' } catch { /* a fresh start */ }
  const note = (k: string, v: string) => { try { localStorage.setItem(k, v) } catch { /* private window */ } }
  const devSwitch = () => { const b = h('b'), t = h('div.hintline'), e = h('button.wide', { style: 'display:block;text-align:left', onclick: () => { pick.dev = !pick.dev; note('sr-dev', pick.dev ? '1' : '0'); sound.play('click', 0.5); draw() } }, b, t), draw = () => { e.classList.toggle('on', pick.dev); b.textContent = pick.dev ? 'DEV MODE: ON' : 'DEV MODE: OFF'; t.textContent = pick.dev ? 'Any battle map opens as a test world: both sides maxed out, dev tools on F10. Click to play normally.' : 'Click to open any battle map as a test world: both sides maxed out, dev tools on F10.' }; draw(); return e }
  const ON = [[true, 'On'], [false, 'Off']] as const
  const LEVELS = ['A gentle enemy: a small economy, late, small attacks.', 'A fair fight: it attacks when it thinks it can win.', 'The enemy strikes early, raids often, adapts fully.']
  let level: Difficulty = 1; try { const n = +(localStorage.getItem('sr-level') ?? 1); if (n === 0 || n === 2) level = n } catch { /* a fresh start */ }
  const solo = () => solo2(title)
  const solo2 = (back: () => void) => {
    const rows = h('div.levels'), draw = () => rows.replaceChildren(...DIFFICULTY.map((n, i) => h('button' + (i === level ? '.on' : ''), { onclick: () => { click(); level = i as Difficulty; note('sr-level', String(i)); draw() } }, h('b', null, n), h('span', null, LEVELS[i])))); draw()
    open(veil([h('div.sheet.panel', null, h('h2', null, 'New game'), card(), h('div.lab', null, 'Enemy commander'), rows, h('div.lab', null, 'Fog of war'), seg(ON, pick.fog, (v) => { pick.fog = v; note('sr-fog', v ? '1' : '0') }), devSwitch(), h('div.foot', null, big('Back', back), big('Begin', () => { if (game) quit(); void launch({ map: 'perazim', seed: (Math.random() * 2 ** 31) | 0, difficulty: level, mode: pick.dev ? 'max' : 'normal', fog: pick.fog, heroes: [true, false], you: 0, players: [{ id: 0, name: 'You', side: 0, here: true, host: true }] }, null) }, '.go')))]), back)
  }
  /** what was typed or pasted, without blanks and dashes */
  const tidy = (t: string) => t.replace(/[^a-z0-9]/gi, '').toUpperCase()
  let name = ''; try { name = localStorage.getItem('sr-name') ?? '' } catch { /* none kept */ }
  const many = (why = '', code = '') => {
    const field = (v: string, ph: string, n: number) => h('input.field', { value: v, placeholder: ph, maxLength: n, spellcheck: false }) as HTMLInputElement
    const last = lastSeat(), who = field(name, 'Your name', 18), at = field(code || (last?.direct ? '' : last?.code) || '', 'Code', 12000); at.classList.add('code')
    const keep = () => { name = who.value.trim() || 'Player'; try { localStorage.setItem('sr-name', name) } catch { /* fine */ } return name }
    const bad = h('p.bad', { hidden: !why }, why ?? '')
    const join = () => { const raw = at.value.trim().toUpperCase(), c = tidy(raw); if (kindOf(raw)) reply(raw, keep()); else if (c.length === 6) enter(new Room(to(c, last?.code === c), { t: 'join', name: keep(), code: c, ...(last?.code === c ? { key: last.key } : {}) }, true), c); else { bad.textContent = 'A match code is 6 letters and digits, like K7QM2X; an invite begins with SRINVITE'; bad.hidden = false; at.focus() } }
    const go = big('Join', join), say = () => { go.textContent = last && tidy(at.value) === last.code ? 'Rejoin' : 'Join' }; say(); at.addEventListener('input', () => { say(); if (kindOf(at.value) === 'invite') join() })
    at.addEventListener('keydown', (e) => { if (e.key === 'Enter') { e.stopPropagation(); join() } })
    const online = big('Host a match', () => host(keep()), '.go'); online.dataset.enter = '1'
    open(veil([h('div.sheet.panel', null, h('h2', null, 'Multiplayer'), bad, h('div.lab', null, 'Name'), who, h('div.lab', null, canDirect() ? 'Join a match: its code, or an invite you were sent' : 'Join a match: its code'), h('div.row', null, at, go), last ? h('p.kept1', null, last.direct ? 'You left a match under way: ask its host for a new invite, and it takes you back to your side' : 'You left a match under way: REJOIN takes you back to your side') : null, h('div.lab', null, 'Or host one and share its code: map, sides, mode and fog are chosen in the room'), h('div.hintline', { style: 'margin-bottom:10px' }, `This game: version ${VERSION}. All players need the same build.`), h('div.foot', { style: 'margin-top:0' }, online, canDirect() ? big('Host on this network', () => direct(keep()), '.go') : null),
      canDirect() ? h('div.hintline', null, 'On this network: your own game is the host, with no server in between, and friends are joined by an invite you send them.') : null, h('div.foot', { style: 'margin-top:14px' }, big('Back', title)))]), title)
  }
  let stopped = false
  // ---- without the server: this page keeps the room (src/net/direct.ts), found by its code (src/net/meet.ts) or by invites
  let hearth: Hearth | null = null, inviting = false, beacon: Beacon | null = null, site: Awaited<typeof found> = ''
  const known = found.then((s) => { site = import.meta.env.VITE_SERVER ? 'rooms' : s })
  /** the line to the match with that code: through the site's own rooms, or straight to its host */
  const to = (code: string, back: boolean) => site === 'codes' && canMeet() ? (again: boolean) => new Seeker(code, back || again) : serverUrl()
  const host = (n: string) => {
    if (site !== 'codes' || !canMeet()) { enter(new Room(serverUrl(), { t: 'make', name: n })); return }
    const own = hearth = new Hearth(() => sound.music.songs.map((x) => x.s)); inviting = false
    beacon = announce(own, () => { if (room?.lobby && room.way === 'host') lobby(room.lobby) }); enter(new Room(() => own.own(), { t: 'make', name: n }, true))
  }
  const direct = (n: string) => { const own = hearth = new Hearth(() => sound.music.songs.map((x) => x.s)); inviting = false; enter(new Room(() => own.own(), { t: 'make', name: n })) }
  const invite = (back: () => void) => {
    const r = room, own = hearth; if (!r || !own) return
    const here = location.origin + location.pathname, end = () => { inviting = false; back() }; inviting = true
    open(veil([inviteSheet({ hearth: own, code: r.code, name: name || 'Player', link: /^(localhost|127\.|\[::1\])/.test(location.host) ? '' : here, back: end, done: end, click })]), () => { sheet?.querySelector<HTMLButtonElement>('.foot .big')?.click() })
  }
  /** an invite has come: the reply to it, and in */
  const reply = (text: string, n: string) => {
    const last = lastSeat()
    open(veil([replySheet({ invite: text, name: n, back: (why) => many(why), open: (line, c) => enter(new Room(() => line, { t: 'join', name: n, code: c, ...(last?.code === c ? { key: last.key } : {}) })), click })]), () => { sheet?.querySelector<HTMLButtonElement>('.foot .big')?.click() })
  }
  /** opened by a link with an invite in it: his name first, if he never gave one */
  const invited = (text: string) => { if (name) { reply(text, name); return } void unseal('invite', text).then((i) => { const who = h('input.field', { placeholder: 'Your name', maxLength: 18, spellcheck: false }) as HTMLInputElement; open(veil([h('div.sheet.panel', null, h('h2', null, 'Join a friend'), h('p.soft', null, `${i.n || 'The host'} has invited you to a match.`), h('div.lab', null, 'Name'), who, h('div.foot', null, big('Back', title), big('Join', () => { name = who.value.trim() || 'Player'; note('sr-name', name); reply(text, name) }, '.go')))]), title); who.focus() }, (e: Error) => many(e.message)) }
  addEventListener('beforeunload', (e) => { if (room?.way === 'host' && game && game.world.over < 0) e.preventDefault() })
  const enter = (r: Room, to = '') => {
    room = r; stopped = false
    r.onLobby = lobby; r.onStart = (s, state) => void launch(s, r, state); r.onFetch = () => game?.link === r ? game.shared : null; r.onSong = (song, ago) => sound.music.net({ song, ago })
    // (after the end one may go on watching; else the match is over for him too)
    r.onGone = (why) => { room = null; if (game && game.world.over >= 0) game.note(why, 26); else if (game) { game.note(why, 31, true); game.paused = true; setTimeout(() => { quit(); many(why) }, 2500) } else many(why) }
    r.onNote = (t, bad) => game?.note(t, bad ? 31 : 27, bad)
    r.onAway = () => { if (r.way === 'host' && sheet?.querySelector('.pm') && redo) redo() }
    r.onPause = (on) => { if (!game) return; game.paused = on; halted(on) }
    // (who left is told of by the banner; once it is over, by a line)
    r.onLeft = (who, left) => { const g = game; if (!g) return; if (g.world.over >= 0) g.note(`${who} has ${left ? 'left the match' : 'disconnected'}`, 31, true); else sound.play('alert', 0.5) }
    const stop = () => { r.leave(true); if (room === r) room = null; many() }
    open(veil([h('div.sheet.panel', null, h('h2', null, 'Multiplayer'), h('p', null, to ? `Looking for the match ${to} ...` : r.way === 'guest' ? 'Reaching the host ...' : 'Opening the match ...'), h('div.foot', null, big('Cancel', stop)))]), stop)
  }
  /** the host stopped the match, or let it go on: his guests' menu comes up by itself, and goes again (VLHUDMenus.cpp DrawNetStatus) */
  const halted = (on: boolean) => {
    if (redo) { if (!on && stopped) { stopped = false; goOn() } else redo() } else if (on && !sheet && !boss() && game && game.world.over < 0) { pause(); stopped = true }
    if (!on) stopped = false
  }
  /** Standard, Dev Blank, Dev Max: a click goes on to the next */
  const modes = (m: Mode, boss: boolean) => {
    const all: Mode[] = ['normal', 'blank', 'max'], name = { normal: 'Standard', blank: 'Dev Blank', max: 'Dev Max' }, about = { normal: 'Regular match. Click Standard to cycle through Dev Blank and Dev Max.', blank: 'Regular starting kingdoms. Host F10 tools give both sides infinite resources and instant builds.', max: 'Max buildings, full armies, heroes and mounts. Host F10 tools affect both sides.' }
    return h('div', null, h('button.wide' + (m === 'normal' ? '' : '.on'), { style: 'margin-top:0', disabled: !boss, onclick: () => { sound.play('click', 0.5); room?.tell({ t: 'mode', mode: all[(all.indexOf(m) + 1) % 3] }) } }, name[m]), h('div.hintline', null, boss || m !== 'normal' ? about[m] : 'Regular match.'))
  }
  const lobby = (l: Lobby) => {
    if (game || inviting) return
    const by = room?.coded ?? true ? 'server' : room!.way, stands = room?.way === 'host' && by === 'server' ? beacon?.state : 'up', me = l.players.find((p) => p.id === l.you)!, boss = me.host, here = /^(localhost|127\.|\[::1\])/.test(location.host) && import.meta.env.PROD && l.near ? l.near + '/' : location.origin + location.pathname, link = `${here}#${l.code}`
    const side = (s: 0 | 1, t: string) => { const ps = l.players.filter((p) => p.side === s); return h('button.side' + (me.side === s ? '.on' : ''), { onclick: () => room?.tell({ t: 'side', side: s }) }, h('b', null, t), ...(ps.length ? ps.map((p) => h('div' + (p.here ? '' : '.soft'), null, p.name + (p.host ? ' (host)' : '') + (p === me && !p.host ? ' (you)' : ''))) : [h('div.soft', null, `${DIFFICULTY[l.difficulty]} commander`)])) }
    const copy = big('Copy link', () => { void copied(link).then((ok) => { copy.textContent = ok ? 'Copied' : 'Not copied'; if (!ok) prompt('The link to this match', link) }) })
    const alone = l.players.every((p) => p.side === me.side)
    const drawn = l.random ?? true
    const mySide = boss ? seg([['r', 'Random'], [0, 'North'], [1, 'South']] as const, drawn ? 'r' : me.side, (v) => { if (v === 'r') room?.tell({ t: 'random', on: true }); else { room?.tell({ t: 'random', on: false }); room?.tell({ t: 'side', side: v, all: true }) } }) : null
    const out = () => { room?.leave(); room = null; title() }
    open(veil([h('div.sheet.panel', null, by === 'server' ? h('h2', null, 'Match code ', h('span.codeb', null, l.code)) : h('h2', null, 'Direct match'), h('div.row', { style: 'align-items:center;margin-bottom:14px' }, h('p.soft', { style: 'flex:1' }, (by === 'server' ? (room?.way === 'host' ? 'Your game is the host. ' : '') + 'Friends join with this code or the link.' : boss ? 'Your game is the host: friends join by an invite from you.' : `You are joined straight to ${l.players.find((p) => p.host)?.name ?? 'the host'}'s game.`) + ' Players on one side share a realm; an empty side is led by the commander.'), by === 'server' ? copy : boss ? big('Invite a friend', () => invite(() => { if (room?.lobby) lobby(room.lobby) }), '.go') : null),
      stands === 'up' ? null : h(stands === 'down' ? 'p.bad' : 'p.kept1', null, stands === 'down' ? 'The code cannot be reached over the internet right now: trying again. On one network, "Host on this network" works without it.' : 'Making the code known ...'),
      by !== 'server' || here === location.origin + location.pathname ? null : h('p.kept1', null, `In the same network they open ${here}`),
      mySide ? h('div.lab', null, 'Your side') : null, mySide, h('div.sides', { style: 'margin-top:10px' }, side(0, drawn ? 'First side' : 'North Temple'), side(1, drawn ? 'Second side' : 'South Temple')), drawn ? h('div.hintline', null, 'Which side gets the north is drawn by lot when it begins.') : null,
      h('div.lab', null, 'Match'), modes(l.mode ?? 'normal', boss), h('div.lab', null, 'Fog of war'), boss ? seg(ON, l.fog ?? true, (v) => room?.tell({ t: 'mode', fog: v })) : h('div.wide', { style: 'margin-top:0;opacity:.7' }, `${l.fog ?? true ? 'On' : 'Off'}  (the host decides)`),
      alone ? h('div.lab', null, 'Enemy commander') : null, alone ? seg(DIFFICULTY.map((n, i) => [i as Difficulty, n] as const), l.difficulty, (v) => room?.tell({ t: 'level', difficulty: v }), !boss) : null,
      h('div.foot', null, big('Leave', out), boss ? big('Begin', () => room?.tell({ t: 'start' }), '.go') : h('div.big', { style: 'opacity:.6' }, 'Waiting for the host')))]), out)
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
  /** OPTIONS | STATS */
  const tabs = (now: 0 | 1, back: () => void) => h('div.otabs', null, h('button' + (now ? '' : '.on'), { onclick: () => { click(); options(back) } }, 'OPTIONS'), h('button' + (now ? '.on' : ''), { onclick: () => { click(); stats(back) } }, 'STATS'))
  const stats = (back: () => void) => open(veil([statsScreen(game, tabs(1, back), back, goOn, click)]), back)
  const options = (back: () => void) => {
    const snd = soundSettings(sound, set, save, () => sound.play('click', 0.4))
    const slide = (k: 'size' | 'look', t: string, lo = 0, hi = 1) => { const n = h('span'), say = () => { n.textContent = `${Math.round(set[k] * 100)}%` }; say(); return [h('div.lab', { style: 'display:flex;justify-content:space-between' }, t, n), h('input', { type: 'range', min: String(lo), max: String(hi), step: '0.05', value: String(set[k]), 'aria-label': t, oninput: (e: Event) => { set[k] = +(e.target as HTMLInputElement).value; say(); if (k !== 'size') save() }, onchange: save })] }
    const yes = (k: 'edge' | 'bars' | 'night', t: string) => [h('div.lab', null, t), seg([[true, 'On'], [false, 'Off']] as const, set[k], (v) => { set[k] = v; save() })]
    const now = h('span'), says = () => { now.textContent = set.gfx === 'smart' ? `now ${smart.summary}` : ''; drawRes() }, res = h('div')
    // (a page cannot set the monitor's own mode: the picture is drawn with fewer points, the panels stay sharp)
    const drawRes = () => { const s = set.gfx === 'smart', i = Math.max(0, SHARES.indexOf(set.share)), step = (d: number) => h('button', { disabled: s || !SHARES[i + d], style: 'flex:0 0 38px', 'aria-label': d < 0 ? 'Smaller' : 'Larger', onclick: () => { set.share = SHARES[i + d]; graphics(); save(); click(); drawRes() } }, d < 0 ? '<' : '>'); res.replaceChildren(h('div.seg', { title: 'How many points the picture is drawn with. The panels stay sharp.' }, step(-1), h('button', { disabled: true }, `${cv.width} x ${cv.height}${s ? '  (Smart)' : ''}`), step(1))) }
    // (the window's own size, where it has no tabs: the original's steps; elsewhere the player drags its edge)
    const drawSize = () => { const [w, ht] = size(), step = (d: number) => h('button', { style: 'flex:0 0 38px', 'aria-label': d < 0 ? 'Smaller' : 'Larger', onclick: () => { click(); sizeTo(stepSize(windowSizes(...desktop()), size(), d)) } }, d < 0 ? '<' : '>'); win.replaceChildren(...(canSize() ? [h('div.lab', null, 'Window size'), h('div.seg', null, step(-1), h('button', { disabled: true }, `${w} x ${ht}`), step(1))] : [])) }
    const win = h('div'), sized = () => { if (win.isConnected) { drawSize(); drawRes() } else removeEventListener('resize', sized) }; addEventListener('resize', sized)
    says(); drawSize(); smart.told = () => { if (now.isConnected) says() }
    const head = (t: string) => h('h4.sec', null, t), mode = h('div')
    const drawMode = () => mode.replaceChildren(seg([[false, 'Window'], [true, 'Full screen']] as const, isFull(), (v) => { void choose(v) }, !canFull())); drawMode(); const heard = () => { if (mode.isConnected) drawMode(); else document.removeEventListener('fullscreenchange', heard) }; document.addEventListener('fullscreenchange', heard)
    open(veil([h('div.duo', null, h('div.sheet.panel.opts', null, h('div.oh', null, h('h2', null, 'Settings'), tabs(0, back)), h('div.ocols', null,
      h('div', null, head('SOUND'), ...snd.rows, head('GRAPHICS'), h('div.lab', { style: 'display:flex;justify-content:space-between' }, 'Graphics', now), seg([['smart', 'Smart'], ['low', 'Low'], ['medium', 'Medium'], ['high', 'High']] as const, set.gfx, (v: Settings['gfx']) => { set.gfx = v; graphics(); save(); says() }), h('div.lab', null, 'Display mode'), mode, h('div.hintline', null, keepsKeys() ? `F11 changes it. In full screen${apart ? '' : ' Ctrl + W and'} Esc belong${apart ? 's' : ''} to the game (hold Esc to come back).` : 'F11 changes it. Should this browser keep Ctrl + 1 to 6 for itself, Shift or Alt + 1 to 6 do the same.'), win, h('div.lab', null, 'Resolution'), res, h('div.lab', null, 'Frames a second, at most'), seg(FRAMES.map((n) => [n, n ? String(n) : 'The screen\'s'] as const), (FRAMES as readonly number[]).includes(set.frames) ? set.frames as Frames : 60, (v) => { set.frames = v; save() }), ...slide('size', 'Interface scale', 0.8, 1.4)),
      h('div', null, head('GAMEPLAY'), ...devRow(), ...fogRow(), ...yes('night', 'Day and night'), ...yes('bars', 'Health bars on every hurt troop'), head('CAMERA'), h('div.lab', null, 'Camera angle   (V)'), seg(ANGLES.map((t, i) => [i as Angle, t] as const), set.angle, (v) => { set.angle = v; save() }), ...slide('look', 'Mouse sensitivity   (L)', 0.1, 2), h('div.lab', null, 'Invert look   (I)'), seg(INVERT.map((t, i) => [i, t] as const), set.invert, (v) => { set.invert = v; save() }), h('div.lab', null, 'First-person view'), seg([['wide', 'Wide'], ['medium', 'Medium']] as const, set.lens, (v) => { set.lens = v; save() }), h('div.lab', null, 'Two fingers on a trackpad'), seg([['zoom', 'Zoom'], ['move', 'Move the map']] as const, set.slide, (v) => { set.slide = v; save() }), ...yes('edge', 'Move the view at the screen\'s edge'))),
      h('div.foot', null, big('Done', back, '.go'))), snd.panel)]), back)
  }
  const keys = (back: () => void) => {
    const L = (t: string, ...rows: [string, string][]) => [h('h4', null, t), ...rows.map(([k, v]) => h('div', null, v, h('kbd', null, k)))]
    open(veil([h('div.sheet.panel', { style: 'width:min(1500px,96cqw);overflow:auto' }, h('h2', null, game ? 'Controls' : 'How to play'), h('div.keys', null,
      ...L('The view', ['WASD / arrows', 'Move'], ['Wheel', 'Nearer, farther; past the end: into a hero and out'], ['Q  E / right or middle drag', 'Turn'], ['Trackpad: Shift + two fingers', 'Turn (Safari: twist them)'], ['R', 'North up'], ['V', 'First person (no troops chosen)'], ['H', 'The map, large (H or Esc shuts it)'], ['Little map', 'Click or drag: look there; right-click: send the chosen'], ['N', 'Postcard'], ['Space', 'To the chosen'], ['.', 'Next free Builder'], [',', 'Last alert'], ['C', 'Temple'], ['F6', 'Hide the panels'], ['F10', 'DEV tools'], ['F7', 'DEV: play the enemy, or both'], ['F8', 'DEV: unstick the chosen']),
      ...L('Troops', ['Click / drag', 'Choose; a foe: attack him'], ['Enter / double-click', 'Take control of him'], ['Alt + click', 'All of a kind in view'], ['Heroes, Builders, Spy (top bar)', 'Their list: click to go to one, twice to play it'], ['Alt, held', 'A button\'s card at once'], ['Shift + click', 'Add, take out'], ['Right-click', 'Go, attack, mend, claim, ride, follow'], ['Right-drag', 'Go and face that way'], ['Alt + right-click', 'At a walk'], ['Shift', 'After the last order'], ['Ctrl + right-click', 'Shoot at the ground'], ['A', 'Attack-move'], ['S', 'Stop'], ['P, points, Enter', 'Patrol, there and back'], ['V, click', 'Guard'], ['F', 'Next formation'], ['M', 'March together'], ['G', 'Next stance (its button: all, and Retreat)'], ['O', 'Spy: roam'], ['Z', 'Dismount, or find the Lion'], ['K', 'Dismiss'], ['Shift / Alt + 1 to 6', 'Join a platoon (Ctrl too)'], ['Alt + click its row', 'Guard a platoon'], ['Del', 'Disband it'], ['1 to 6', 'Choose it and go there'], ['Ctrl + A', 'Whole army']),
      ...L('The realm', ['B, then 1 to 4', 'Build'], ['T', 'Turn a building, placed or standing'], ['Ctrl + click', 'Placing: plan it for free'], ['Right-click', 'A plan: away with it'], ['Right-click', 'Builders: fell a tree, clear a rock'], ['X', 'Builders: mend what is hurt'], ['Delete, twice', 'Pull a building down'], ['U', 'Raise the chosen building'], ['Shift / Alt + 1 to 6', 'A yard: its recruits join'], ['Right-click', 'A yard: rally point. A catapult tower: aim']),
      ...L('Play one yourself', ['Tab / Enter / double-click', 'In and out'], ['J', 'The other hero'], ['V', 'First person'], ['WASD, Shift', 'Walk, run (or press the way twice)'], ['Space', 'Jump'], ['Click', 'Strike: three cuts, one after the other'], ['Hold right', 'Bow: draw, let go to shoot'], ['Click, drawing', 'Bow: hold it drawn, again: let down'], ['Hold left', 'Spy: spyglass'], ['Space twice', 'Spy: up a tree'], ['F', 'Draw or sheathe the sword'], ['Wheel / hold middle', 'Zoom'], ['Right-click', 'The Temple\'s doors, and its altar'], ['C', 'Follow me'], ['Alt', 'The pointer, for the panels'], ['Right-click', 'At the altar: pray']),
      ...L('Command mode', ['R', 'On and off: clicks at the crosshair command'], ['Click', 'Choose (Shift: more, twice: play)'], ['Right-click', 'Attack, go there, follow, guard (twice: at a run)'], ['Shift + right-click', 'One after the other'], ['P, points, Enter', 'Patrol'], ['Esc', 'Let the chosen go']),
      ...L('Lion and horses', ['Shift / Z', 'Mount, dismount'], ['Space', 'Jump; the Lion: hold to flap'], ['Shift in the air', 'Dive'], ['Click', 'The Lion pounces'], ['Right-click', 'The rider strikes']),
      ...L('The game', ['Esc / P', 'Pause (P: nobody chosen)'], ['F5 / F9', 'Save quickly, go back to it'], ['V  L  I  U  X', 'In the menu: camera angle, mouse, invert look, music, quit'], ['F1', 'This list'])), h('div.foot', null, big('Done', back, '.go')))]), back)
  }
  let quits: () => void = () => {}
  /** the letters of the pause menu (and of its settings), Enter for the button that goes on, Esc one step back; F5 keeps the battle, F9 goes back to it */
  const menuKey = (e: KeyboardEvent) => {
    const typing = e.target instanceof HTMLTextAreaElement || e.target instanceof HTMLInputElement && e.target.type !== 'range', c = e.code
    // (the stats screen, the enlarged map and a save's question have keys of their own)
    if (run.up || document.querySelector('.cdx, .mapv, .asks')) return
    const eat = () => { e.preventDefault(); e.stopImmediatePropagation() }
    if (c === 'Escape' && !e.repeat) { if (sheet && esc) { eat(); click(); esc() } else if (!sheet && game?.paused) { eat(); pause() } return }
    if (e.ctrlKey || e.metaKey || e.repeat || typing) return
    if ((c === 'Enter' || c === 'NumpadEnter') && sheet && !(room && !game)) { const at = document.activeElement, go = sheet.querySelector<HTMLButtonElement>('[data-enter]') ?? [...sheet.querySelectorAll<HTMLButtonElement>('button.big.go')].pop(); if (go && !(at instanceof HTMLButtonElement && sheet.contains(at) && at !== go)) { eat(); go.click() } return }
    if ((c === 'F5' || c === 'F9') && game) {
      e.preventDefault()
      if (room) { game.note('A match between players is not saved: its side is kept until it ends', 26) } else if (c === 'F5') void write(QUICK).then((ok) => { sound.play(ok ? 'click' : 'error', 0.5); if (sheet?.querySelector('.saves')) redo?.() })
      else { const b = battles.find((k) => k.id === QUICK); if (b) void resume(b); else { tell('Quicksave is empty', true); sound.play('error', 0.5) } }
      return
    }
    if (!game || !sheet || !redo) return
    const again = redo
    if (c === 'KeyV') set.angle = ((set.angle + 1) % 3) as Angle
    else if (c === 'KeyL') { const n = Math.round(set.look * 4) / 4 + 0.25; set.look = n > 1.501 ? 0.25 : n }
    else if (c === 'KeyI') set.invert = ((set.invert + 1) % 4) as typeof set.invert
    else if (c === 'KeyU') set.music = stepMusic(set.music)
    else if (c === 'KeyX') { eat(); quits(); return } else return
    eat(); sound.play('click', 0.5); save(); again()
  }
  // (F11 as the original's: through the page, for the browser's own full screen does not hand over the keys)
  addEventListener('keydown', (e) => { if (!e.repeat && canFull() && (e.code === 'F11' || e.altKey && e.code === 'Enter')) { e.preventDefault(); e.stopImmediatePropagation(); void choose(!isFull()) } }, true)
  // (the installed game goes to full screen as the original starts in it, at the first click or key: a browser wants one for that)
  if (apart && canFull() && wantsFull()) { const on = (e: Event) => { if (e instanceof KeyboardEvent && (e.code === 'F11' || e.code === 'Escape' || e.altKey)) return; removeEventListener('pointerup', on, true); removeEventListener('keydown', on, true); if (!isFull()) void full(true) }; addEventListener('pointerup', on, true); addEventListener('keydown', on, true) }
  // (in a battle Ctrl and a letter is the game's: Ctrl + W while one walks must not shut its window, Ctrl + S not save a page. What a
  // browser keeps for itself in a tab does not come here at all)
  addEventListener('keydown', (e) => { if (game && !sheet && (e.ctrlKey || e.metaKey) && (e.shiftKey ? /^Key[WASDQE]$/ : /^Key[A-QSTUW]$/).test(e.code) && e.code !== 'KeyC') e.preventDefault() }, true)
  addEventListener('keydown', menuKey, true)
  const musicLine = () => `Music ${set.music <= 0 ? 'off' : Math.round(set.music * 100) + ' %'}   ·   U changes it`
  /** all menus shut: a battle alone runs on (between players it never stood still, unless the host stopped it) */
  const goOn = () => { if (game && !room) game.paused = false; open(null) }
  const boss = () => !!game?.setup.players.find((p) => p.id === game!.link.me)?.host
  const pause = () => {
    const g = game
    if (!g) return
    if (document.pointerLockElement) document.exitPointerLock()
    if (!room && !g.paused) { g.paused = true; void put(AUTO) }
    const back = () => pause(), over = g.world.over >= 0, map = a.map.meta.name, off = (t: string, f: () => void, no: boolean) => { const b = big(t, f) as HTMLButtonElement; b.disabled = no; return b }
    const letters = h('p.soft.letters', null, ...[musicLine(), 'V   Camera: ' + ANGLES[set.angle], `L   Mouse sensitivity: ${Math.round(set.look * 100)}%`, 'I   Invert look: ' + INVERT[set.invert], 'X   ' + (room ? 'Leave' : 'Quit')].flatMap((t) => [t, h('br')]))
    const settings = big('Settings', () => { const o = () => { options(back); redo = o }; o() }), ctl = big('Controls', () => keys(back))
    if (room) {
      const r = room, host = boss(), stopped = g.paused, all = g.setup.players.length > 2 ? 'all players' : 'both players'
      const leave1 = () => { if (host && !over) sure('Are you sure?', [], 'Leave', () => { r.leave(); room = null; void leave() }, back, `Leaving will end the match for ${all}.`); else if (!over) sure('Leave the match?', ['Your side is kept.', r.coded ? 'REJOIN with the same code takes you back to it.' : 'A new invite from the host takes you back to it.'], 'Leave', () => { r.leave(true); room = null; void leave().then(() => many()) }, back); else { r.leave(); room = null; void leave() } }
      const quit1 = () => { if (host && !over) sure('Are you sure?', [], 'Leave', () => byebye(() => r.leave()), back, `Leaving will end the match for ${all}.`); else askQuit(back, over ? ['The match is over.'] : r.coded ? ['Your side is kept.', 'REJOIN with the same code takes you back to it.'] : ['Your side is kept.', 'A new invite from the host takes you back to it.'], () => r.leave(!over)) }
      open(veil([h('div.sheet.panel.pm', null, h('h2', null, !stopped ? 'Menu' : host ? 'Paused' : 'Host paused the game'), h('p.strip', null, !stopped ? 'The match goes on while this menu is up' : host ? `The match is paused for ${all}` : 'The match goes on when the host resumes it'),
        h('div.menu', null, big(stopped ? 'Close menu' : 'Resume', goOn, '.go'), host && !over ? big(stopped ? 'Resume the match' : 'Pause the match', () => r.tell({ t: 'pause', on: !stopped })) : null, ctl, settings, r.way === 'host' && !r.coded && r.away.size && !over ? big('Invite back', () => invite(back)) : null, over ? null : big('Give up', () => sure('Give up?', ['The other side wins.'], 'Give up', () => { if (g.paused && host) r.tell({ t: 'pause', on: false }); goOn(); g.do({ c: 'yield' }) }, back)), big('Leave the match', leave1), canQuit() ? big('Quit game', quit1) : null),
        r.coded ? h('div.mcode', null, h('small', null, 'MATCH CODE'), h('b', null, r.code)) : null, letters, h('p.pfoot', null, `${map}  ·  multiplayer (${host ? 'host' : 'joined'})  ·  ${clock(g.world.played)}`))]), goOn)
      quits = canQuit() ? quit1 : leave1
    } else {
      const out = () => { if (over) void leave(); else sure('Quit to the main menu?', ['What is not saved will be lost.'], 'Quit', () => void leave(), back) }
      const quit1 = () => askQuit(back, [over ? 'The match is over.' : 'What is not saved will be lost.'], () => void put(AUTO, true))
      open(veil([h('div.sheet.panel.pm', null, h('h2', null, 'Paused'), h('div.menu', null, big('Resume', goOn, '.go'), off('Save game', () => saves(true, back), !g.keeps), big('Load game', () => saves(false, back)), big('Restart', () => sure('Restart the match?', ['The battle starts over.'], 'Restart', () => { const d = g.setup; quit(); void launch({ ...d, seed: (Math.random() * 2 ** 31) | 0 }, null) }, back)), big('New game', () => solo2(back)), ctl, settings, big('Quit to main menu', out), canQuit() ? big('Quit game', quit1) : null),
        letters, h('p.pfoot', null, `${map}  ·  ${DIFFICULTY[g.setup.difficulty]}  ·  ${clock(g.world.played)}`), h('p.pfoot.hint2', null, h('kbd', null, 'Enter'), 'Resume', h('kbd', null, 'F5'), 'Save', h('kbd', null, 'F9'), 'Load'))]), goOn)
      quits = canQuit() ? quit1 : out
    }
    redo = back
  }
  const ended = (won: boolean) => {
    game!.paused = false
    const g = game!, me = g.sides.home, R = g.world.realms[me], E = g.world.realms[1 - me], row = (t: string, a: number, b: number) => h('tr', null, h('td', null, t), h('td', null, String(a)), h('td', null, String(b)))
    open(veil([h('div.sheet.panel.fin', null, icon(won ? I.crown : I.skull, 48), h('h2', { style: won ? '' : 'color:var(--red)' }, won ? 'VICTORY' : 'DEFEAT'), h('p', { style: 'margin-bottom:14px' }, `${g.world.buildings.some((b) => b.kind === 'castle' && b.team !== g.world.over && b.hp > 0) ? (won ? (g.link.online ? 'The other player left the match' : 'The enemy gave up') : 'You gave up') : won ? 'The enemy\'s Temple has fallen' : 'Your Temple has fallen'}.`),
      h('table.stats', { style: 'margin-bottom:12px' }, ...[['Time', clock(g.world.played)], ['Map', a.map.meta.name], g.link.online ? ['Match', 'Multiplayer'] : ['Difficulty', DIFFICULTY[g.setup.difficulty]]].map(([k, v]) => h('tr', null, h('td', null, k), h('td', null, v)))),
      h('table.stats', null, h('tr', null, h('th', null, ''), h('th', null, 'You'), h('th', null, 'Enemy')), row('Troops recruited', R.trained, E.trained), row('Troops lost', R.lost, E.lost), row('Enemies slain', R.killed, E.killed), row('Buildings lost', R.lostBuildings, E.lostBuildings), row('Enemy buildings razed', R.razed, E.razed), row('Gold mined', Math.round(R.mined), Math.round(E.mined))),
      h('div.foot', null, room ? null : big('Play again', () => { const d = g.setup; quit(); void launch({ ...d, seed: (Math.random() * 2 ** 31) | 0 }, null) }, '.go'), big('Main menu', () => { room?.leave(); room = null; void leave() })),
      // (the third under the two, as wide as both: VLHUDMenus.cpp)
      h('div.foot', { style: 'margin-top:8px' }, big('Keep watching', () => open(null))))]), () => open(null))
  }

  // ------------------------------------------------------------ a battle
  const quit = () => { void put(AUTO).then((ok) => { if (ok && !game && sheet?.querySelector('.title')) title() });  game?.unlisten(); hud?.root.remove(); game = null; hud = null; document.body.style.cursor = ''; sound.hush(); rest() }
  /** the picture gets to the screen before the work begins */
  const breath = () => new Promise((r) => setTimeout(r, 60))
  /** all is ready: a battle alone stands still until Enter is pressed (nothing of this goes into its log) */
  const hold = async (g: Game) => { if (!run.up) return; g.paused = true; await breath(); await run.ready(true); if (game === g) { g.paused = false; if (g.hero) g.led.lock() } }
  const launch = async (s: Setup, r: Room | null, state?: Shared) => {
    if (r && state) { if (!hasty) { run.show(); await breath() } try { start(s, r, null, state.snap, state.sum); r.stands() } catch (e) { console.warn('the state cannot be put back:', e); r.anew(); return } void run.ready(false); return }
    if (hasty) { start(s, r); return } run.show(); await breath(); start(s, r); if (r) { await breath(); await run.ready(false) } else await hold(game!)
  }
  const leave = async () => { if (!hasty) { run.show(); await breath() } quit(); title(); await run.ready(false) }
  const start = (s: Setup, r: Room | null, b: Kept | null = null, state: Snap | null = null, sent = 0) => {
    if (game) quit()
    open(null); G.uSightOn.value = 1
    const g = new Game(a, view, sound, set, over, r ?? new Solo(b ? { log: b.log, steps: b.steps } : undefined, !!state), s, b, state, sent)
    if (r?.paused) g.paused = true      // (come back into a match the host has stopped)
    game = g; hud = new Hud(g, a.thumb, { help: () => { if (!r) g.paused = true; keys(goOn) }, pause: () => pause() })
    ui.append(hud.root); g.listen(cv); g.onPause = () => pause(); g.onOver = ended; hud.net = r
    // (come back to a match the host has stopped: it stands still here too, once it has caught up)
    if (r?.paused) { const t = setInterval(() => { if (game !== g || !r.paused) clearInterval(t); else if (r.behind < 1) { clearInterval(t); g.paused = true; redo?.() } }, 200) }
    // (a battle opens behind King David, as his player's: AVLKing::bHeroMode; Tab: from above. One who comes back is given whom he had)
    if (!b && !hasty) g.begin()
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

  addEventListener('keydown', (e) => { if (e.code === 'F1' && game && !sheet) { e.preventDefault(); if (!room) game.paused = true; keys(goOn) } else if (e.code === 'F1' && game && sheet?.querySelector('.keys')) { e.preventDefault(); esc?.() } if (e.code === 'F6' && game) { e.preventDefault(); ui.style.visibility = ui.style.visibility ? '' : 'hidden' } if (e.code === 'F3' && hud) { e.preventDefault(); hud.showFps = !hud.showFps } })
  let resizeTimer = 0
  addEventListener('resize', () => { apply(); view.resize(); clearTimeout(resizeTimer); resizeTimer = window.setTimeout(() => view.resize(), 120) })
  // (a battle alone is kept by itself: every three minutes of play, as the original, and when the page is left)
  let played = 0
  setInterval(() => { if (!game || room || game.paused || game.back) return; if ((played += 1) >= 180) { played = 0; void put(AUTO).then((ok) => { if (ok) tell('Autosaved') }) } }, 1000)
  addEventListener('pagehide', () => { void put(AUTO, true) })
  document.addEventListener('visibilitychange', () => { if (document.hidden) void put(AUTO); if (document.hidden && game && !room && !game.paused && game.world.over < 0) pause() })

  Object.assign(window, { SR: { G, view, gl, models: a.models, sound, set, start, world: still, eye: idle, get game() { return game } } })
  rest()
  let last = performance.now()
  const pace = new Pace()
  gl.setAnimationLoop((t: number) => {
    // (the loading screen's work and the test scripts are not held back)
    const cap = hasty || run.up || tick < 20 ? 0 : Pace.cap(set.frames, !!sheet || !game, document.hasFocus(), !!room); smart.most = set.frames
    if (!pace.take(t, cap)) return
    const now = performance.now(), rawMs = now - last, dt = Math.min(0.1, rawMs / 1000); last = now
    if (contextLost || document.hidden) return
    gl.info.reset()
    if (game) { game.frame(dt); hud?.update(now, dt) } else { idle.turn(dt * 0.025); idle.update(dt, innerWidth / innerHeight, null); view.draw(still, idle, 1, dt, null) }
    // (Smart watches the battle only, not menus, nor the test scripts)
    if (tick > 20 && game && !game.paused && !sheet && !hasty && set.gfx === 'smart' && smart.frame(rawMs, performance.now() - now, !!game.hero)) { try { localStorage.setItem('sr-smart', JSON.stringify(smart.rung)) } catch { /* private window */ } smart.told() }
    if (++tick === 3) { void run.ready(false); loading.classList.add('gone'); setTimeout(() => loading.remove(), 900); a.models.stream(fetchFine) }
  })
  const back = seat(), code = location.hash          // (the title takes it off the address)
  await look(); title()
  if (back?.direct) many('The line to the host is gone: ask for a new invite, and you are back at your side')
  else if (back) void known.then(() => { if (!room && !game) enter(new Room(to(back.code, true), { t: 'again', code: back.code, key: back.key }, true)) })
  else if (kindOf(code) === 'invite') invited(code)
  else if (/^#[A-Z0-9]{6}$/i.test(code)) many('', code.slice(1).toUpperCase())
  // (a link opened in this very tab, the game already here)
  addEventListener('hashchange', () => { const c = location.hash; if (game || room) return; if (kindOf(c) === 'invite') { history.replaceState(null, '', location.pathname + location.search); invited(c) } else if (/^#[A-Z0-9]{6}$/i.test(c)) many('', c.slice(1).toUpperCase()) })
}
declare global { interface Window { SR?: Record<string, unknown> } }
begin().catch((e: unknown) => { console.error(e); run.hide(); loading.replaceChildren(h('p', null, 'The game could not be loaded. Check your connection and reload the page.')) })
