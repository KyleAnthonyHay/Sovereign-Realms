// The little map and the big one (H), after DrawMinimap (VLHUDGame.cpp) and DrawBigMap (VLHUDMapView.cpp): the same drawing at
// two sizes. Own houses blue, the foe's red (between players the host's are green on both screens, the other's red).
import type { Game } from '../game.ts'
import type { Ship } from '../sim/fleet.ts'
import { BUILDINGS } from '../core/rules.ts'
import { houses } from '../render/seen.ts'
import { COLOUR, LIFE, kindOf } from './alerts.ts'
import { h } from './dom.ts'

const BLUE = '#8fb8ff', RED = '#fa8374', GREEN = '#91f3a9', OWN = '#c4e7ff', FOE = '#ff957d', VIOLET = '#b88cff'
interface Pt { x: number; y: number }

export class MiniMap {
  private g: Game
  readonly root: HTMLElement
  readonly big: HTMLElement
  private cv = h('canvas', { width: 428, height: 428 }) as HTMLCanvasElement; private cb = h('canvas.bm') as HTMLCanvasElement; private box: HTMLElement
  private thumb = new Image(); private fog = document.createElement('canvas'); private north = h('div.n', { title: 'North up (R)' }, 'N')
  private img: ImageData | null = null; private u32: Uint32Array | null = null; private fogVer = -1; private fogTeam = -1; private key = ''; private at = 0
  open = false
  constructor(g: Game, thumb: string) {
    this.g = g; this.thumb.src = thumb
    this.root = h('div.map.panel', null, this.cv, this.north, h('button.grow', { title: 'Enlarge the map   [H]', onclick: () => this.toggle() }, h('i')))
    this.north.style.cursor = 'pointer'; this.north.onclick = () => g.eye.north()
    this.box = h('div.bmp.panel', null, h('div.bmh', null, h('b', null, g.world.map.meta.name.toUpperCase()), h('button', { title: 'Close (H, Esc)', onclick: () => this.toggle(false) }, '×')), this.cb,
      h('div.bmk', null, h('span', null, h('kbd', null, 'LMB'), 'Look there'), h('span', null, h('kbd', null, 'RMB'), 'Send the selection there'), h('span', null, h('kbd', null, 'H / Esc'), 'Close')))
    this.big = h('div.bigmap', { hidden: true, onpointerdown: (e: PointerEvent) => { if (e.target === this.big) this.toggle(false) }, oncontextmenu: (e: Event) => e.preventDefault() }, this.box)
    for (const c of [this.cv, this.cb]) {
      const spot = (e: PointerEvent): Pt => { const r = c.getBoundingClientRect(), H = g.world.map.half; return { x: ((e.clientX - r.left) / r.width) * 2 * H - H, y: H - ((e.clientY - r.top) / r.height) * 2 * H } }
      c.onpointerdown = (e) => {
        const p = spot(e)
        if (e.button === 2) { this.send(p, e); return }
        if (e.button !== 0) return
        if (g.mode && !g.ships.length && g.mode !== 'guard') { g.atSpot(p.x, p.y, e.shiftKey); return }
        if (g.hero) g.heroMode(false)
        g.eye.go(p.x, p.y); if (c === this.cb) this.toggle(false); else c.setPointerCapture(e.pointerId)
      }
      c.onpointermove = (e) => { if (e.buttons & 1 && c === this.cv && !(g.mode && !g.ships.length && g.mode !== 'guard') && c.hasPointerCapture(e.pointerId)) { const p = spot(e); g.eye.go(p.x, p.y) } }
      c.oncontextmenu = (e) => e.preventDefault()
    }
  }
  /** the right button: troops walk there, ships sail, a yard's recruits gather there */
  private send(p: Pt, e: PointerEvent) {
    const g = this.g, b = g.bld
    if (g.sel.length) g.order(p.x, p.y, e.ctrlKey, e.shiftKey)
    else if (g.ships[0]?.team === g.team) g.sail(p.x, p.y, e.shiftKey)
    else if (b && b.team === g.team && b.done && BUILDINGS[b.kind].trains) g.rally(b, p.x, p.y)
  }
  toggle(on = !this.open) {
    if (on === this.open) return false
    const g = this.g; this.open = on; this.big.hidden = !on; this.key = ''; g.sound.play('click', 0.4); g.keys.clear()
    if (on) { if (g.hero) { g.led.freed = true; if (document.pointerLockElement) document.exitPointerLock() } this.size() } else if (g.hero && !g.paused) { g.led.freed = false; g.led.lock() }
    return true
  }
  private size() { const u = this.g.set.scale || 1, s = Math.round(Math.min(0.8 * innerHeight - 96 * u, 0.86 * innerWidth)), r = Math.min(2, devicePixelRatio || 1); this.cb.style.width = this.cb.style.height = `${s / u}px`; const n = Math.round(s * r); if (this.cb.width !== n) { this.cb.width = this.cb.height = n; this.key = '' } }

  update(now: number) {
    if (now - this.at < (this.open ? 60 : 120)) return
    this.at = now
    const g = this.g, w = g.world, e = g.eye, ok = this.thumb.complete && this.thumb.naturalWidth > 0, rings = g.notes.some((n) => n.x !== undefined && now - n.at < LIFE)
    const key = `${w.tick}|${w.sightVersion}|${e.x.toFixed(1)},${e.y.toFixed(1)},${e.dist.toFixed(1)},${e.yaw.toFixed(2)},${e.hero}|${ok}|${g.sel.length ? g.sel[0].id : 0}${g.sel.length}${g.ships.length}${g.bld?.id}|${g.draft.length}|${rings ? now : 0}`
    this.north.style.transform = `translateX(-50%) rotate(${e.yaw}rad)`
    if (key === this.key) return
    this.key = key; this.mist()
    if (!g.hero) this.paint(this.cv, 1, ok, now)
    if (this.open) { this.size(); this.paint(this.cb, 0.8 * Math.min(2, devicePixelRatio || 1) * (g.set.scale || 1), ok, now) }
  }
  private mist() {
    const g = this.g, w = g.world, n = w.seeN, F = this.fog
    if (F.width !== n) { F.width = F.height = n; this.img = null; this.fogVer = -1 }
    if (this.fogVer === w.sightVersion && this.fogTeam === g.team) return
    this.fogVer = w.sightVersion; this.fogTeam = g.team
    const c = F.getContext('2d')!
    if (!this.img) { this.img = c.createImageData(n, n); this.u32 = new Uint32Array(this.img.data.buffer) }
    // (little-endian RGBA (10, 12, 14, alpha): in sight, seen before, never seen)
    const u = this.u32!, se = w.sight[g.team], ex = w.explored[g.team]
    for (let j = 0; j < n; j++) { const a = j * n, b = (n - 1 - j) * n; for (let i = 0; i < n; i++) u[b + i] = se[a + i] ? 0x000e0c0a : ex[a + i] ? 0x460e0c0a : 0x960e0c0a }
    c.putImageData(this.img, 0, 0)
  }
  /** `k`: how much larger the marks are than on the little map (whose picture has two dots to a pixel) */
  private paint(cv: HTMLCanvasElement, k: number, thumb: boolean, now: number) {
    const g = this.g, w = g.world, c = cv.getContext('2d')!, S = cv.width, H = w.map.half, X = (x: number) => ((x + H) / (2 * H)) * S, Y = (y: number) => ((H - y) / (2 * H)) * S
    if (thumb) c.drawImage(this.thumb, 0, 0, S, S); else { c.fillStyle = '#28483a'; c.fillRect(0, 0, S, S) }
    c.imageSmoothingEnabled = true; c.drawImage(this.fog, 0, 0, S, S)
    const net = g.link.online, host = net ? (g.setup.players.find((p) => p.host)?.side ?? 0) : g.team, side = (t: number) => (t === host ? (net ? GREEN : BLUE) : RED)
    // (the houses as they were last seen)
    const known = houses(w), box = (x: number, y: number, s: number, col: string) => { c.fillStyle = 'rgba(0,0,0,.8)'; c.fillRect(x - s / 2 - 1.5 * k, y - s / 2 - 1.5 * k, s + 3 * k, s + 3 * k); c.fillStyle = col; c.fillRect(x - s / 2, y - s / 2, s, s) }, dot = (x: number, y: number, r: number, col: string) => { c.fillStyle = col; c.beginPath(); c.arc(x, y, r, 0, 7); c.fill() }
    w.map.meta.mines.forEach((m, i) => { if (known.some((b) => b.mine === i)) return; const x = X(m.p[0]), y = Y(m.p[1]); dot(x, y, 6.5 * k, 'rgba(0,0,0,.8)'); dot(x, y, 5 * k, '#f0b440') })
    for (const b of known) { const x = X(b.cx), y = Y(b.cy), on = b === g.bld; if (b.kind === 'castle') { box(x, y, 26 * k, on ? '#fff' : side(b.team)); c.fillStyle = '#ffd35c'; c.fillRect(x - 5 * k, y - 5 * k, 10 * k, 10 * k) } else box(x, y, 16 * k, on ? '#fff' : side(b.team)) }
    for (const q of w.fleet.harbours) { if (q.team !== g.team && !w.explored[g.team][w.seeCell(q.x, q.y)]) continue; const x = X(q.x), y = Y(q.y); c.strokeStyle = side(q.team); c.lineWidth = 2.5 * k; c.beginPath(); c.arc(x, y - 5 * k, 2.5 * k, 0, 7); c.moveTo(x, y - 2.5 * k); c.lineTo(x, y + 7 * k); c.moveTo(x - 6 * k, y + 2 * k); c.quadraticCurveTo(x, y + 12 * k, x + 6 * k, y + 2 * k); c.stroke() }
    // the patrols of the chosen, and the one being laid
    const line = (pts: readonly Pt[], loop: boolean, col: string) => { if (!pts.length) return; c.strokeStyle = c.fillStyle = col; c.lineWidth = 2 * k; c.beginPath(); pts.forEach((p, i) => (i ? c.lineTo(X(p.x), Y(p.y)) : c.moveTo(X(p.x), Y(p.y)))); if (loop) c.closePath(); c.stroke(); for (const p of pts) c.fillRect(X(p.x) - 2.5 * k, Y(p.y) - 2.5 * k, 5 * k, 5 * k) }
    const routes = new Set<object>(); for (const u of g.sel) { const r = w.command.patrolOf(u); if (r && !routes.has(r)) { routes.add(r); line(r.pts.map(([x, y]) => ({ x, y })), r.loop, VIOLET) } }
    for (const s of g.ships) if (s.patrol && s.team === g.team) line(s.patrol, s.patrol.length > 2, VIOLET)
    if (g.draft.length) line(g.draft.map(([x, y]) => ({ x, y })), false, VIOLET)
    // troops: squares, a colour at a time; the King over them
    const on = new Set(g.sel), r = 3.4 * k, kings: { x: number; y: number; own: boolean; on: boolean }[] = []
    for (const [col, is] of [[FOE, 0], [OWN, 1], ['#fff', 2]] as const) {
      c.fillStyle = col
      for (const u of w.units) {
        const own = u.team === g.team, what = own ? (on.has(u) ? 2 : 1) : 0
        if (u.dead || what !== is || u.rider || (!own && !w.sees(g.team, u))) continue
        if (u.kind === 'king') { kings.push({ x: X(u.x), y: Y(u.y), own, on: what === 2 }); continue }
        c.fillRect(X(u.x) - r, Y(u.y) - r, 2 * r, 2 * r)
      }
    }
    for (const s of w.ships) if (!s.dead && (s.team === g.team || w.spots1(g.team, s.x, s.y))) this.ship(c, s, X(s.x), Y(s.y), k)
    for (const q of kings) { dot(q.x, q.y, 6.5 * k, '#f0b440'); dot(q.x, q.y, 4 * k, q.on ? '#fff' : q.own ? OWN : FOE) }
    // news with a place: a square swells round it while the news stands
    for (const n of g.notes) if (n.x !== undefined && now - n.at < LIFE) { const x = X(n.x), y = Y(n.y!), t = (((now - n.at) / 1000) * 1.1) % 1, s = (5 + 20 * t) * k * 1.4; c.strokeStyle = c.fillStyle = COLOUR[kindOf(n)]; c.globalAlpha = 1 - t; c.lineWidth = 3 * k; c.strokeRect(x - s, y - s, 2 * s, 2 * s); c.globalAlpha = 1; c.fillRect(x - 3 * k, y - 3 * k, 6 * k, 6 * k) }
    // what the eye takes in
    if (!g.hero) {
      const q: [number, number][] = []
      for (const [a, b] of [[-1, -1], [1, -1], [1, 0.9], [-1, 0.9]]) { let p = g.eye.pick(a, b); for (let y = b - 0.1; !p && y > -0.6; y -= 0.1) p = g.eye.pick(a, y); if (p) q.push([X(p.x), Y(p.y)]) }
      if (q.length > 2) for (const [col, wd, o] of [['rgba(0,0,0,.6)', 4.5, 1.5], ['#fff6da', 2.4, 0]] as const) { c.strokeStyle = col; c.lineWidth = wd * k; c.beginPath(); q.forEach(([x, y], i) => (i ? c.lineTo(x + o * k, y + o * k) : c.moveTo(x + o * k, y + o * k))); c.closePath(); c.stroke() }
    }
  }
  private ship(c: CanvasRenderingContext2D, s: Ship, x: number, y: number, k: number) {
    const g = this.g, a = Math.cos(s.yaw), b = -Math.sin(s.yaw), l = (s.kind === 'scout' ? 7 : 10) * k, w = 4.5 * k
    c.beginPath(); c.moveTo(x + a * l, y + b * l); c.lineTo(x - a * l * 0.7 - b * w, y - b * l * 0.7 + a * w); c.lineTo(x - a * l * 0.7 + b * w, y - b * l * 0.7 - a * w); c.closePath()
    c.fillStyle = s.team === g.team ? (g.ships.includes(s) ? '#fff' : OWN) : FOE; c.strokeStyle = 'rgba(0,0,0,.8)'; c.lineWidth = 2 * k; c.fill(); c.stroke()
  }
}
