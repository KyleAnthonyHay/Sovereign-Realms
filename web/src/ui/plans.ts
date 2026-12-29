// What the troops are about, drawn over the field: their ways and queues, whom they fight, how far they see and shoot;
// and over their heads the health, the platoons' tags, the shields of the guarded and the diamonds seen from afar.
// After VLHUD.cpp (DrawRouteLines .. DrawOrderChains, DrawHealthBars, DrawPlatoonTags, DrawGuardMarks, DrawFarPips).
import type * as THREE from 'three'
import { BUILDINGS } from '../core/rules.ts'
import { GROUPS, type Game } from '../game.ts'
import type { Mark } from '../sim/fleet.ts'
import { hopOf, type Field, type Unit } from '../sim/world.ts'
import { healthBar } from './bars.ts'
import { asset, I } from './dom.ts'
import { REACH, SIGHT } from './rings.ts'

type Pt = [number, number]
type Put = (x: number, y: number, z: number) => THREE.Vector3
const WALK = 'rgba(140,204,255,.85)', WAR = 'rgba(255,107,82,.85)', ROUND = '#b88cff', WORK = 'rgba(255,209,77,.95)', PLATE = 'rgba(5,8,15,.92)'
/** more walkers than this on one errand draw one line, their leader's */
const MANY = 7
const LINGER = 3, FADE = 0.8, LOW = 0.34
/** the original's lens: its distances are turned into the same size of picture here */
const LENS = 0.1507
type Queue = NonNullable<ReturnType<Game['world']['command']['chainOf']>>
interface Way { at: number; key: string; pts: Pt[] }
interface Ring { x: number; y: number; z: number; sight: Float32Array; reach: Pt[]; least: Pt[]; kind: number }

export class Plans {
  private g: Game
  private c!: CanvasRenderingContext2D
  private P!: Put
  private ways = new Map<number, Way>()
  private bars = new Map<number, { f: number; at: number }>()
  private rings = new Map<number, Ring>()
  private pips = new Map<string, number[]>()
  private atlas = new Image()
  /** those ordered from the hero's command mode: their plan stays in sight while they are at it */
  readonly planned = new Set<number>()
  private set = new Set<Unit>()
  constructor(g: Game) { this.g = g; this.atlas.src = asset('icons.webp') }

  icon(i: number, x: number, y: number, s: number) { if (!this.atlas.complete || !this.atlas.naturalWidth) return; const c = this.c, was = c.imageSmoothingEnabled; c.imageSmoothingEnabled = false; c.drawImage(this.atlas, (i % 8) * 18, Math.floor(i / 8) * 18, 18, 18, Math.round(x), Math.round(y), s, s); c.imageSmoothingEnabled = was }
  private z(x: number, y: number) { return Math.max(0, this.g.world.map.stand(x, y)) + 0.2 }
  /** a dashed line on the ground, dash and gap 0.6 m as long as that can be made out */
  private line(pts: readonly Pt[], col: string, w: number, end = false) {
    const c = this.c
    if (pts.length < 2) return
    c.strokeStyle = col; c.lineWidth = w; c.lineCap = 'butt'; c.beginPath()
    let on = false, lx = 0, ly = 0, len = 0, met = 0, seen = false
    for (let i = 0; i < pts.length; i++) {
      const [x1, y1] = pts[i], [x0, y0] = pts[Math.max(0, i - 1)], d = Math.hypot(x1 - x0, y1 - y0), n = i ? Math.max(1, Math.min(60, Math.ceil(d / 4))) : 1
      for (let j = 1; j <= n; j++) {
        const x = x0 + ((x1 - x0) * j) / n, y = y0 + ((y1 - y0) * j) / n, p = this.P(x, y, this.z(x, y))
        if (p.z > 1) { on = false; continue }
        if (on) { c.lineTo(p.x, p.y); len += Math.hypot(p.x - lx, p.y - ly); met += d / n } else c.moveTo(p.x, p.y)
        on = seen = true; lx = p.x; ly = p.y
      }
    }
    if (!seen) return
    const dash = met > 0 ? Math.max(3.5, Math.min(16, (len / met) * 0.6)) : 5
    c.setLineDash([dash, dash]); c.stroke(); c.setLineDash([])
    if (end && on) { c.fillStyle = col; c.fillRect(lx - 3.5, ly - 3.5, 7, 7) }
  }
  private diamond(x: number, y: number, r: number, col: string, n = 0) {
    const p = this.P(x, y, this.z(x, y)), c = this.c
    if (p.z > 1) return
    const X = p.x, Y = p.y
    c.strokeStyle = col; c.lineWidth = 2.5; c.beginPath(); c.moveTo(X - r, Y); c.lineTo(X, Y - r); c.lineTo(X + r, Y); c.lineTo(X, Y + r); c.closePath(); c.stroke()
    if (n) { c.font = '700 14px Roboto'; c.textAlign = 'center'; c.lineWidth = 3; c.strokeStyle = 'rgba(0,0,0,.75)'; c.strokeText(String(n), X, Y - r - 6); c.fillStyle = col; c.fillText(String(n), X, Y - r - 6) }
  }
  /** a numbered plate on a stalk over a point of a chain */
  private plate(x: number, y: number, n: number, col: string, z = this.z(x, y)) {
    const p = this.P(x, y, z), c = this.c
    if (p.z > 1) return
    // (the hero's own view keeps no lines across it: only the numbers, smaller)
    if (this.g.hero && !this.g.cmd) {
      const X = Math.round(p.x), w = n > 9 ? 22 : 16, top = Math.round(p.y) - 22
      c.fillStyle = col; c.fillRect(X - w / 2 - 2, top - 2, w + 4, 20); c.fillStyle = PLATE; c.fillRect(X - w / 2, top, w, 16)
      c.fillStyle = col; c.font = '700 12px Roboto'; c.textAlign = 'center'; c.fillText(String(n), X, top + 12.5)
      return
    }
    const X = Math.round(p.x), Y = Math.round(p.y), R = 10, w = n > 9 ? 26 : 20, top = Y - 2 * R - 16
    c.strokeStyle = col; c.lineWidth = 1.5; c.beginPath(); c.moveTo(X, top + 2 * R); c.lineTo(X, Y); c.stroke()
    c.fillStyle = col; c.fillRect(X - w / 2 - 2, top - 2, w + 4, 2 * R + 4); c.fillStyle = PLATE; c.fillRect(X - w / 2, top, w, 2 * R)
    c.fillStyle = col; c.font = '700 14px Roboto'; c.textAlign = 'center'; c.fillText(String(n), X, top + 15)
  }
  /** a reticle on the ground round a mark, a ring with four ticks pointing in, and a crosshair in a box over its middle (DrawTargetMark); the one under way pulses */
  private reticle(x: number, y: number, R: number, over: number, now: boolean, t: number) {
    const c = this.c, s = now ? 0.5 + 0.5 * Math.sin(t * 6) : 0, z = this.z(x, y), col = `rgba(255,${107 + 44 * s | 0},${82 + 52 * s | 0},.95)`
    R *= 1 + 0.06 * s; c.strokeStyle = col; c.lineWidth = 2.5; c.beginPath()
    let on = false
    for (let i = 0; i <= 40; i++) { const a = (i / 40) * 6.283185, p = this.P(x + Math.cos(a) * R, y + Math.sin(a) * R, z); if (p.z > 1) { on = false; continue } if (on) c.lineTo(p.x, p.y); else c.moveTo(p.x, p.y); on = true }
    c.stroke(); c.lineWidth = 3; c.beginPath()
    for (let k = 0; k < 4; k++) { const a = 0.785398 + k * 1.570796, C = Math.cos(a) * R, S = Math.sin(a) * R; let p = this.P(x + C, y + S, z); if (p.z > 1) continue; c.moveTo(p.x, p.y); p = this.P(x + C * 0.72, y + S * 0.72, z); if (p.z <= 1) c.lineTo(p.x, p.y) }
    c.stroke()
    const p = this.P(x, y, over); if (p.z > 1) return
    const X = p.x, Y = p.y; c.lineWidth = 2.5; c.beginPath()
    c.moveTo(X - 14, Y); c.lineTo(X - 5, Y); c.moveTo(X + 5, Y); c.lineTo(X + 14, Y); c.moveTo(X, Y - 14); c.lineTo(X, Y - 5); c.moveTo(X, Y + 5); c.lineTo(X, Y + 14)
    for (let sx = -1; sx < 2; sx += 2) for (let sy = -1; sy < 2; sy += 2) { c.moveTo(X + sx * 10, Y + sy * 16); c.lineTo(X + sx * 16, Y + sy * 16); c.lineTo(X + sx * 16, Y + sy * 10) }
    c.stroke()
  }
  private spots: Pt[] = []
  private aim(p: { x: number; y: number }) { if (!this.spots.some((q) => Math.hypot(q[0] - p.x, q[1] - p.y) < 2)) this.spots.push([p.x, p.y]) }
  /** over a man's head, over a house's middle, over a deck */
  private over(m: Mark) { return 'level' in m ? m.z + (BUILDINGS[m.kind].h ?? 8) * 0.8 : 'plan' in m ? 5 : m.z + 2.4 }
  private wide(m: Mark) { return 'level' in m ? Math.max(1.5, Math.min(14, Math.max(...BUILDINGS[m.kind].w, ...BUILDINGS[m.kind].d) * 0.8)) : 'plan' in m ? 9 : 0.9 }
  private fraction = 1
  private where(m: Mark): Pt { return 'level' in m ? [m.cx, m.cy] : [m.px + (m.x - m.px) * this.fraction, m.py + (m.y - m.py) * this.fraction] }

  /** the way a man still has before him: the points of his march, else down the slope of the field he follows */
  private way(u: Unit): Pt[] {
    const o = u.order
    if (!('x' in o)) return []
    const now = performance.now(), key = `${o.t}${o.x.toFixed(1)},${o.y.toFixed(1)}`
    let w = this.ways.get(u.id)
    if (!w || w.key !== key || now - w.at > 450) {
      const way = 'way' in o ? o.way : undefined, f = 'f' in o ? (o.f as Field | null) : null
      let pts: Pt[] = [this.where(u)]
      if (way?.length) pts.push(...way.map((p): Pt => [p[0], p[1]]), [o.x, o.y])
      else if (f?.dist) pts = this.slope(u, f.dist, o.x, o.y)
      else pts.push([o.x, o.y])
      this.ways.set(u.id, (w = { at: now, key, pts }))
    }
    // (he goes on between two reckonings)
    const l = w.pts
    while (l.length > 2 && Math.hypot(l[1][0] - u.x, l[1][1] - u.y) < 2.5) l.splice(1, 1)
    l[0] = this.where(u)
    return l
  }
  private slope(u: Unit, d: ArrayLike<number>, x: number, y: number): Pt[] {
    const n = this.g.world.nav, st = [1, n.n, -1, -n.n, n.n + 1, n.n - 1, -n.n - 1, -n.n + 1], pts: Pt[] = [this.where(u)]
    let c = n.cell(u.x, u.y)
    for (let i = 0; i < 2600 && d[c] > 0; i++) {
      let b = d[c], q = -1
      for (let r = 0; r < 8; r++) if ((n.conn[c] | n.hop[c]) & (1 << r) && d[c + st[r]] < b) { b = d[c + st[r]]; q = c + st[r] }
      if (q < 0) break
      c = q
      if (Math.hypot(n.cx(c) - x, n.cy(c) - y) < 2) break
      if (i % 4 === 3) pts.push([n.cx(c), n.cy(c)])
    }
    pts.push([x, y])
    // (rounded a little: each point half way to its neighbours, twice)
    for (let k = 0; k < 2; k++) for (let i = 1; i < pts.length - 1; i++) pts[i] = [(pts[i - 1][0] + pts[i][0] * 2 + pts[i + 1][0]) / 4, (pts[i - 1][1] + pts[i][1] * 2 + pts[i + 1][1]) / 4]
    return pts
  }

  /** the lines on the ground, under everything else */
  ground(c: CanvasRenderingContext2D, P: Put, fraction: number) {
    this.fraction = fraction
    const g = this.g, w = g.world, C = w.command
    this.c = c; this.P = P
    for (const id of this.planned) { const u = w.unit(id); if (!u || u.dead || (u.order.t === 'idle' && !C.chainOf(u) && !C.patrolOf(u) && !w.mark(u.target) && !u.aimAt)) this.planned.delete(id) }
    // in the hero's view there are no lines across the picture, but for the plan of his command mode
    // (there only the numbers of a queue: his men's, and of those who come back to him after it)
    if (!g.hero) this.planned.clear()
    const us = this.set, bare = g.hero && !g.cmd; us.clear(); this.spots.length = 0
    for (const u of g.sel) us.add(u)
    if (g.hero) for (const id of this.planned) { const u = w.unit(id); if (u) us.add(u) }
    const t = performance.now() / 1000
    if (bare) { const l = new Set<unknown>(), him = g.lead?.id; for (const u of w.units) if (u.team === g.team && !u.dead) { const q = C.chainOf(u); if (q && !l.has(q) && (us.has(u) || q.back === him)) { l.add(q); this.queue(q, t) } } return }
    if (!g.hero) this.circles(c)
    const groups = new Map<string, Unit[]>(), routes = new Set<unknown>(), chains = new Set<unknown>()
    for (const u of us) {
      if (u.ctrl || u.rider) continue
      const r = C.patrolOf(u), o = u.order
      if (r) {
        if (!routes.has(r)) {
          routes.add(r)
          // there and back: no line from the last to the first, unless they go round and round
          this.line(r.loop && r.pts.length > 2 ? [...r.pts, r.pts[0]] : r.pts, 'rgba(184,140,255,.85)', 2.5)
          r.pts.forEach((p, i) => this.diamond(p[0], p[1], i === r.next ? 9 : 7, ROUND))
        }
        continue
      }
      const ch = C.chainOf(u); if (ch) chains.add(ch)
      if (u.kind === 'builder') continue
      const foe = w.mark(u.target), ap = C.approachOf(u), on = o.t === 'attack' ? o.id : ap ? ap.id : 0
      // fighting back: red to the foe, faint to what he will take up again
      if (foe && foe.id !== on && (o.t === 'attack' || o.t === 'move')) {
        this.line([this.where(u), this.where(foe)], 'rgba(255,107,82,.95)', 2)
        const back = o.t === 'attack' ? w.mark(o.id) : null, to: Pt | null = back ? this.where(back) : 'x' in o ? [o.x, o.y] : null
        if (to) this.line([this.where(u), to], back ? 'rgba(255,107,82,.35)' : 'rgba(140,204,255,.35)', 1.5)
        continue
      }
      let k = ''
      if (on) k = `a${on}`
      else if (o.t === 'amove' || o.t === 'move') { const m = C.marchOf(u); k = (o.t === 'amove' ? 'w' : 'm') + (m ? `m${m.id}` : u.platoon ? `p${u.platoon}` : `${Math.round(o.x / 25)},${Math.round(o.y / 25)}`) } else if (o.t === 'board' || o.t === 'mount') k = `b${o.id}`
      if (k) { const l = groups.get(k); if (l) l.push(u); else groups.set(k, [u]) }
      if (u.aimAt) { this.line([this.where(u), [u.aimAt.x, u.aimAt.y]], 'rgba(255,107,82,.95)', 1.5); this.aim(u.aimAt) }
    }
    for (const [k, l] of groups) {
      let who = l
      if (l.length > MANY) {
        let x = 0, y = 0; for (const u of l) { x += u.x / l.length; y += u.y / l.length }
        who = [l.find((u) => w.platoons.leads(u)) ?? l.reduce((a, b) => (Math.hypot(b.x - x, b.y - y) < Math.hypot(a.x - x, a.y - y) ? b : a))]
      }
      const m = k[0] === 'a' || k[0] === 'b' ? w.mark(+k.slice(1)) : null
      for (const u of who) {
        if (m) this.line([this.where(u), this.where(m)], k[0] === 'a' ? WAR : WALK, who === l ? 2 : 3, true)
        else if (k[0] === 'w' || k[0] === 'm') this.line(this.way(u), k[0] === 'w' ? WAR : WALK, who === l ? 2 : 3, true)
      }
    }
    // one order after another: numbered plates, the one under way pulsing
    for (const q of chains as Set<Queue>) this.queue(q, t)
    this.builders(us, t)
    // the houses that were told where to shoot
    for (const b of w.buildings) if (b.aim && b.team === g.team) { this.line([[b.cx, b.cy], [b.aim.x, b.aim.y]], b === g.bld ? 'rgba(255,107,82,.95)' : 'rgba(255,107,82,.45)', b === g.bld ? 2 : 1); this.aim(b.aim) }
    for (const p of this.spots) this.reticle(p[0], p[1], 1.6, this.z(p[0], p[1]) + 0.2, true, t)
    this.draft(t)
  }
  private queue(q: Queue, t: number) {
    const w = this.g.world, bare = this.g.hero && !this.g.cmd, items: { p: Pt; war: boolean; m: Mark | null }[] = [], first = w.unit(q.us[0])
    if (!q.on && first && first.order.t !== 'idle') { const o = first.order, m = o.t === 'attack' ? w.mark(o.id) : null; if (m) items.push({ p: this.where(m), war: true, m }); else if ('x' in o) items.push({ p: [o.x, o.y], war: o.t === 'amove', m }) }
    for (const i of q.items) { const m = i.t === 'attack' ? w.mark(i.id) : null; if (i.t !== 'attack') items.push({ p: [i.x, i.y], war: i.t === 'amove', m }); else if (m) items.push({ p: this.where(m), war: true, m }) }
    if (!bare) items.forEach((i, k) => { if (k) this.line([items[k - 1].p, i.p], i.war ? WAR : WALK, 2) })
    // (in his command mode a mark on every foe of the plan)
    if (this.g.cmd) items.forEach((i, k) => { if (i.m) this.reticle(i.p[0], i.p[1], this.wide(i.m), this.over(i.m), !k, t) })
    const s = 0.5 + 0.5 * Math.sin(t * 6)
    items.forEach((i, k) => this.plate(i.p[0], i.p[1], k + 1, k ? (i.war ? 'rgb(255,107,82)' : 'rgb(140,204,255)') : i.war ? `rgb(255,${107 + 148 * s | 0},${82 + 173 * s | 0})` : `rgb(${140 + 115 * s | 0},${204 + 51 * s | 0},255)`, i.m ? this.over(i.m) + 0.2 : undefined))
  }
  /** a Builder's jobs, gold, and his walks between them */
  private builders(us: Set<Unit>, t: number) {
    const g = this.g, w = g.world, said = new Set<string>()
    let mine: Pt[] | null = null, from: Unit | null = null
    const at = (o: Unit['order']): Pt | null => { if (o.t === 'fell') return [w.trees[o.i * 3], w.trees[o.i * 3 + 1]]; const m = 'id' in o ? w.mark(o.id) : null; return m ? this.where(m) : 'x' in o ? [o.x, o.y] : null }
    for (const u of w.units) {
      if (u.kind !== 'builder' || u.team !== g.team || u.dead || u.rider || u.ctrl || !(us.has(u) || u.queue.length)) continue
      const items: { p: Pt; work: boolean }[] = []
      for (const o of [u.order, ...u.queue]) { const p = o.t === 'idle' || (o.t === 'build' && !w.building(o.id)) ? null : at(o); if (p) items.push({ p, work: o.t !== 'move' && o.t !== 'amove' }) }
      if (us.has(u) && !from) { from = u; mine = items.map((i) => i.p) }
      if (!items.length) continue
      this.line('x' in u.order ? this.way(u) : [this.where(u), items[0].p], items[0].work ? WORK : WALK, u.queue.length ? 3 : 2, true)
      // (a crew on the same jobs: one chain)
      const key = items.map((i) => `${Math.round(i.p[0] / 4)},${Math.round(i.p[1] / 4)}`).join()
      if (!u.queue.length || said.has(key)) continue
      said.add(key)
      items.forEach((i, k) => { if (k) this.line([items[k - 1].p, i.p], i.work ? WORK : WALK, 3, true) })
      items.forEach((i, k) => this.plate(i.p[0], i.p[1], k + 1, i.work ? 'rgb(255,209,77)' : 'rgb(140,204,255)'))
    }
    // Shift, while placing: where in the order the next one would come
    const q = g.placing
    if (q && from && g.keys.has('ShiftLeft')) { const a = 0.55 + 0.3 * (0.5 + 0.5 * Math.sin(t * 5)), col = q.why ? `rgba(255,90,76,${a})` : `rgba(255,237,178,${a})`; this.line([mine!.length ? mine![mine!.length - 1] : [from.x, from.y], [q.x, q.y]], col, 2, true); this.plate(q.x, q.y, mine!.length + 1, col) }
  }
  /** a patrol being laid */
  private draft(t: number) {
    const g = this.g, d = g.draft, us = g.patrollers()
    if (g.mode !== 'patrol' || !d.length || !us.length) return
    const pale = `rgba(184,140,255,${0.35 + 0.3 * (0.5 + 0.5 * Math.sin(t * 5))})`, n = us.length
    this.line([[us.reduce((s, u) => s + this.where(u)[0], 0) / n, us.reduce((s, u) => s + this.where(u)[1], 0) / n], d[0]], pale, 2)
    this.line(d, ROUND, 2.5)
    d.forEach((p, i) => this.diamond(p[0], p[1], 9, ROUND, i + 1))
    const p = g.hero ? g.eye.pick(0, 0) : g.mouse.in ? g.ground(g.mouse.x, g.mouse.y) : null
    if (p) this.line([d[d.length - 1], [p.x, p.y]], pale, 2)
  }

  /** how far the dozen in the middle of the choice see (dashed) and shoot (a full line), merged into one outline */
  private circles(c: CanvasRenderingContext2D) {
    const g = this.g, w = g.world
    if (!g.sel.length) { if (this.rings.size) this.rings.clear(); return }
    let us = g.sel, x = 0, y = 0
    for (const u of us) { x += u.x / us.length; y += u.y / us.length }
    if (us.length > 12) us = [...us].sort((a, b) => Math.hypot(a.x - x, a.y - y) - Math.hypot(b.x - x, b.y - y)).slice(0, 12)
    const all: { u: Unit; r: Ring }[] = []
    for (const u of us) {
      if (u.rider || u.fly) continue
      let r = this.rings.get(u.id)
      if (!r || Math.hypot(r.x - u.x, r.y - u.y) > 0.8 || Math.abs(r.z - u.z) > 0.5) {
        const N = 64, reach: Pt[] = [], least: Pt[] = []
        if (u.r.ranged) for (let i = 0; i < N; i++) {
          // (from a height the bow carries farther, up a slope no farther)
          const a = (i / N) * 6.2832, cs = Math.cos(a), sn = Math.sin(a); let R = u.r.reach
          for (let k = 0; k < 2; k++) R = w.reach(u.r.reach, u.z, w.map.stand(u.x + cs * R, u.y + sn * R))
          reach.push([u.x + cs * R, u.y + sn * R]); if (u.r.siege) least.push([u.x + cs * u.r.min!, u.y + sn * u.r.min!])
        }
        this.rings.set(u.id, (r = { x: u.x, y: u.y, z: u.z, sight: w.eyes.rays(u), reach, least, kind: u.r.reach }))
      }
      all.push({ u, r })
    }
    if (this.rings.size > 40) for (const id of this.rings.keys()) if (!us.some((u) => u.id === id)) this.rings.delete(id)
    const far = (r: Ring, a: number) => { const n = r.sight.length - 1, s = ((a / 6.283185) * n + n) % n, i = Math.floor(s); return r.sight[i] + (r.sight[i + 1] - r.sight[i]) * (s - i) }
    const run = (pts: Pt[], own: Ring, sight: boolean, col: string, dashed: boolean, free = false) => {
      c.strokeStyle = col; c.lineWidth = sight ? 2 : 2.5; c.beginPath()
      const n = pts.length
      let on = false
      for (let i = 0; i <= n; i++) {
        const p = pts[i % n]
        const hid = !free && all.some(({ r }) => { if (r === own) return false; const dx = p[0] - r.x, dy = p[1] - r.y, d = Math.hypot(dx, dy); return sight ? d < far(r, Math.atan2(dy, dx)) - 0.05 : r.reach.length > 0 && d < r.kind - 0.05 })
        const q = hid ? null : this.P(p[0], p[1], this.z(p[0], p[1]))
        if (!q || q.z > 1) { on = false; continue }
        if (on && !(dashed && i & 1)) c.lineTo(q.x, q.y); else c.moveTo(q.x, q.y)
        on = true
      }
      c.stroke()
    }
    for (const { r } of all) {
      const n = 96, s: Pt[] = []; for (let i = 0; i < n; i++) { const a = (i / n) * 6.283185, d = far(r, a); s.push([r.x + Math.cos(a) * d, r.y + Math.sin(a) * d]) }
      run(s, r, true, SIGHT, true)
      if (r.reach.length) run(r.reach, r, false, REACH, false)
      if (r.least.length) run(r.least, r, false, 'rgba(240,190,90,.4)', true, true)
    }
  }

  // ---------------------------------------------------------------- over their heads
  /** `k`: how far between two steps the picture is */
  heads(c: CanvasRenderingContext2D, P: Put, k: number) {
    const g = this.g, w = g.world, W = innerWidth, H = innerHeight
    this.c = c; this.P = P
    const me = g.hero ? g.lead : null, chosen = this.set; chosen.clear(); for (const u of g.sel) chosen.add(u)
    const cam = g.eye.cam, cp = cam.position, same = Math.tan((cam.fov * Math.PI) / 360) / LENS
    for (const l of this.pips.values()) l.length = 0
    for (const u of w.units) {
      if (u.dead || u === me || (u.team !== g.team && !w.sees(g.team, u))) continue
      const x = u.px + (u.x - u.px) * k, y = u.py + (u.y - u.py) * k, z = u.pz + (u.z - u.pz) * k + hopOf(u, k), own = u.team === g.team
      // from afar a diamond in the colour of the platoon; in the hero's view over foes only
      const far = me ? 0 : Math.hypot(x - cp.x, z - cp.y, -y - cp.z) * same
      const a = me ? (own ? 0 : Math.min(1, (Math.hypot(x - me.x, y - me.y) - 5) / 7)) : Math.min(1, (far - 75) / 35)
      if (a > 0.01 && !u.rider && !u.under) {
        const p = P(x, y, z + (u.r.siege ? 2.7 : u.on || u.r.mount ? 3.1 : 2.3))
        if (p.z < 1 && p.x > -10 && p.x < W + 10 && p.y > -10 && p.y < H + 10) {
          const col = `${own ? (chosen.has(u) ? '#fff2b3' : GROUPS[u.platoon] || '#9ea1a8') : '#ff5f45'}|${Math.ceil(a * 4)}`
          let l = this.pips.get(col); if (!l) this.pips.set(col, (l = [])); l.push(p.x, p.y)
        }
      }
      // health: three seconds after it changed, always when it is low, always for the chosen
      const f = u.hp / u.r.hp
      let b = this.bars.get(u.id)
      if (f < 0.9995 || b) { if (!b) this.bars.set(u.id, (b = { f, at: w.time - (w.time - u.hurtAt < 1 ? 0 : 99) })); else if (Math.abs(b.f - f) > 0.0005) { b.f = f; b.at = w.time } }
      const on = chosen.has(u) || u === g.hover || f < LOW || (g.set.bars && f < 0.9995), al = on ? 1 : b ? Math.min(1, 1 - (w.time - b.at - LINGER) / FADE) : 0
      if (al <= 0 || u.under) continue
      const p = P(x, y, z + (u.r.siege ? 3.4 : u.kind === 'lion' ? 2.9 : u.on ? 3.5 : 2.2)); if (p.z > 1 || p.x < -20 || p.x > W + 20 || p.y < -20 || p.y > H + 20) continue
      c.globalAlpha = al; healthBar(c, p.x, p.y, 44, 6, f, !own); c.globalAlpha = 1
    }
    if (this.bars.size > 300) for (const id of this.bars.keys()) if (!w.unit(id)) this.bars.delete(id)
    this.diamonds(c)
    this.shields(me, k)
    this.tags(me, k)
  }
  private diamonds(c: CanvasRenderingContext2D) {
    const put = (l: number[], r: number) => { c.beginPath(); for (let i = 0; i < l.length; i += 2) { const x = Math.round(l[i]), y = Math.round(l[i + 1]); c.moveTo(x - r, y); c.lineTo(x, y - r); c.lineTo(x + r, y); c.lineTo(x, y + r); c.closePath() } c.fill() }
    for (const [k, l] of this.pips) {
      if (!l.length) continue
      const [col, a] = k.split('|'); c.globalAlpha = +a / 4
      c.fillStyle = 'rgba(5,5,8,.85)'; put(l, 5.5); c.fillStyle = col; put(l, 4)
    }
    c.globalAlpha = 1
  }
  /** a little shield beside those who are guarded */
  private shields(me: Unit | null, k: number) {
    const w = this.g.world, c = this.c, a = 0.75 + 0.25 * Math.sin((performance.now() / 1000) * 4)
    for (const id of w.command.guarded()) {
      const u = w.unit(id)
      if (!u || u === me || u.team !== this.g.team) continue
      const p = this.P(u.px + (u.x - u.px) * k, u.py + (u.y - u.py) * k, u.pz + (u.z - u.pz) * k + hopOf(u, k) + 2.65); if (p.z > 1) continue
      const X = Math.round(p.x - 32), Y = Math.round(p.y - 20)
      c.fillStyle = `rgba(255,214,120,${a})`; c.fillRect(X - 3, Y - 3, 26, 26); c.fillStyle = PLATE; c.fillRect(X - 1, Y - 1, 22, 22); this.icon(I.shield, X, Y, 20)
    }
  }
  /** the platoons' numbers, over their leader (crowned) or the one nearest their middle; the recruits' flag beside it */
  private tags(me: Unit | null, at: number) {
    const g = this.g, w = g.world, Q = w.platoons, c = this.c, on = Q.common(g.sel)
    for (let n = 1; n <= 6; n++) {
      const l = Q.members(g.team, n)
      if (!l.length || (me && !l.some((u) => g.sel.includes(u)))) continue
      const lead = Q.leader(g.team, n), first = lead === me ? null : lead
      let u = first
      if (!u) { const x = l.reduce((s, q) => s + q.x, 0) / l.length, y = l.reduce((s, q) => s + q.y, 0) / l.length; for (const q of l) if (q !== me && (!u || Math.hypot(q.x - x, q.y - y) < Math.hypot(u.x - x, u.y - y))) u = q }
      if (!u || u.under) continue
      const p = this.P(u.px + (u.x - u.px) * at, u.py + (u.y - u.py) * at, u.pz + (u.z - u.pz) * at + hopOf(u, at) + (u.on ? 4.1 : 2.8)); if (p.z > 1) continue
      const S = on === n ? 24 : 20, wd = Math.round(S * 0.9), X = Math.round(p.x - wd / 2), Y = Math.round(p.y - S - 5), col = GROUPS[n]
      c.fillStyle = 'rgba(5,5,8,.92)'; c.fillRect(X - 1, Y - 1, wd + 2, S + 2)
      c.globalAlpha = 0.25; c.fillStyle = col; c.fillRect(X, Y, wd, S); c.globalAlpha = 1
      c.strokeStyle = col; c.lineWidth = on === n ? 2 : 1.5; c.strokeRect(X + 0.5, Y + 0.5, wd - 1, S - 1)
      c.fillStyle = col; c.beginPath(); c.moveTo(p.x - 5, Y + S + 1); c.lineTo(p.x + 5, Y + S + 1); c.lineTo(p.x, Y + S + 6); c.closePath(); c.fill()
      c.font = `700 ${Math.round(S * 0.74)}px Roboto`; c.textAlign = 'center'; c.fillText(String(n), X + wd / 2, Y + S * 0.77)
      if (first) { const k = on === n ? 22 : 18; this.icon(I.crown, p.x - k / 2, Y - k * 0.82, k) }
      if (Q.flag[g.team] === n) { const k = on === n ? 20 : 18; this.icon(I.flag, X + wd + 3, Y + S / 2 - k * 0.6, k) }
    }
  }
  /** what is under a tag needs no other sign */
  tagged(u: Unit) { return !this.g.hero && this.g.world.platoons.leads(u) }
}
