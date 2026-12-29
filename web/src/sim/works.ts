// The Builders' side of a battle, after VLConstruction.cpp, VLTrees.cpp and VLRocks.cpp: who goes to work where, trees and
// rocks cleared, a finished building turned where it stands, and the ranks its recruits wait in.
import { atan2, cos, hyp, sin } from '../core/det.ts'
import { BUILDINGS, RULES, TROOPS, type BuildingKind, type UnitKind } from '../core/rules.ts'
import { DT, wrap, type Building, type Unit, type World } from './world.ts'

export const QUARTER = Math.PI / 2
/** the nearest quarter turn: one of four numbers, so that every browser has the same */
export const quarter = (yaw: number) => [0, QUARTER, Math.PI, -QUARTER][((Math.round(yaw / QUARTER) % 4) + 4) % 4]
/** a stone of the land that Builders can clear away; `prop`: its number among the map's props */
export interface Rock { x: number; y: number; r: number; cells: number[]; up: boolean; prop: number }
/** what a Builder can clear: a tree i, or a rock as -1 - i */
export interface Thing { x: number; y: number; reach: number; time: number; rock: boolean }
/** the open part of a yard and its gate, and where the ranks stand: left, right, back, front in the building's own axes */
const YARDS: Partial<Record<BuildingKind, { open: number[][]; ranks: number[] }>> = {
  barracks: { open: [[-8.4, 8.6, 0.1, 7.5], [-1, 1, 7.4, 10.1]], ranks: [-8, 1.5, 0.8, 7.4] },
  range: { open: [[-7.4, 8.5, -0.2, 5.6], [-1.5, 1.5, 5.5, 7.6]], ranks: [-8, 8, -0.6, 5.2] },
}
/** a point of a building's own axes (left +, front +) on the map */
export const spotIn = (b: { x: number; y: number; yaw: number }, lx: number, lz: number) => { const c = cos(b.yaw), s = sin(b.yaw); return { x: b.x + lx * c + lz * s, y: b.y + lx * s - lz * c } }
export const localOf = (b: { x: number; y: number; yaw: number }, x: number, y: number) => { const c = cos(b.yaw), s = sin(b.yaw), dx = x - b.x, dy = y - b.y; return { x: dx * c + dy * s, z: dx * s - dy * c } }

export class Works {
  private w: World
  readonly rocks: Rock[] = []
  /** rocks cleared, for the view to take away */
  readonly gone: number[] = []
  /** Builders' work done on a tree or a rock so far, seconds; how many were at it in which step */
  readonly chop = new Map<number, { t: number; n: number; tick: number }>()
  constructor(w: World) { this.w = w }

  // ---------------------------------------------------------------- trees and rocks
  thing(i: number): Thing | null {
    const w = this.w
    if (i < 0) { const r = this.rocks[-1 - i]; return r?.up ? { x: r.x, y: r.y, reach: r.r + 1.3, time: RULES.rock, rock: true } : null }
    return w.treeUp[i] ? { x: w.trees[i * 3], y: w.trees[i * 3 + 1], reach: 1.5, time: w.fells[i] || RULES.fell, rock: false } : null
  }
  /** one Builder's strokes at it in this step: each beyond the first does as much again, up to four */
  work(u: Unit, i: number) {
    const w = this.w, k = this.thing(i)
    if (!k) return
    let c = this.chop.get(i); if (!c) this.chop.set(i, (c = { t: 0, n: 0, tick: -1 }))
    if (c.tick !== w.tick) { c.tick = w.tick; c.n = 0 }
    if (c.n++ >= RULES.perSite) return
    c.t += DT
    if (c.t < k.time) return
    this.chop.delete(i)
    if (i < 0) {
      const r = this.rocks[-1 - i]
      r.up = false; this.gone.push(r.prop)
      for (const q of r.cells) w.nav.solid[q]--
      w.solids.remove(r.cells)
      w.navVersion++
      w.emit({ e: 'rockfall', x: r.x, y: r.y, z: u.z, id: r.prop })
    } else { w.treeUp[i] = 0; const q = w.nav.cell(k.x, k.y); w.nav.slow[q] = Math.max(0, w.nav.slow[q] - 40); w.emit({ e: 'timber', x: k.x, y: k.y, z: u.z, id: i, yaw: atan2(k.y - u.y, k.x - u.x) }) }
    w.emit({ e: 'removedTree' })
  }
  /** the trees that go when this plot is built on */
  trunks(p: { x: number; y: number; hw: number; hd: number }, yaw: number): number[] {
    const w = this.w, T = w.trees, out: number[] = [], c = cos(yaw), s = sin(yaw), a = p.hw + RULES.margin, b = p.hd + RULES.margin, r = a + b
    for (let i = 0; i < w.treeUp.length; i++) {
      if (!w.treeUp[i]) continue
      const dx = T[i * 3] - p.x, dy = T[i * 3 + 1] - p.y
      if (dx > r || dx < -r || dy > r || dy < -r) continue
      if (Math.abs(dx * c + dy * s) <= a && Math.abs(-dx * s + dy * c) <= b) out.push(i)
    }
    return out
  }

  // ---------------------------------------------------------------- who works where
  needsWork(b: Building) { return !b.done || b.hp < this.w.maxHp(b) - 0.5 || b.corners.some((c) => c.paid) }
  /** Builders on their way to it or at it */
  crew(b: Building) { let n = 0; for (const u of this.w.units) if (!u.dead && u.team === b.team && u.order.t === 'build' && u.order.id === b.id) n++; return n }
  private sameLand(u: Unit, b: Building) { const n = this.w.nav, p = n.region[n.near(u.x, u.y)], q = n.region[n.near(b.hx, b.hy)]; return !p || !q || this.w.joined(p, q) }
  private free(u: Unit) { return u.kind === 'builder' && !u.dead && !u.ctrl && !u.rider && u.order.t === 'idle' && !u.queue.length && !this.w.command.following(u) }
  /** an idle Builder sees to what lies near him: sites first, then what is properly hurt and no longer struck at */
  jobs() {
    const w = this.w
    for (const u of w.units) {
      if ((w.tick + u.id * 7) % 26 || !this.free(u)) continue
      let best: Building | null = null, bs = 1e9
      for (const b of w.buildings) {
        if (b.team !== u.team || !this.needsWork(b)) continue
        const d = w.gapTo(b, u.x, u.y)
        // (the commander's look as far as his land goes, and mend every scratch)
        const led = w.led[u.team]
        if (led ? !this.sameLand(u, b) : d > RULES.look) continue
        if (b.done && ((!led && b.hp > w.maxHp(b) * 0.9 && !b.corners.some((c) => c.paid)) || w.time - b.hurtAt < 10)) continue
        const n = this.crew(b)
        if (n >= RULES.perSite) continue
        const s = b.done ? d * 1.5 + 6 : d * (n ? 0.6 : 0.3)
        if (s < bs) { bs = s; best = b }
      }
      if (best) w.give(u, { t: 'build', id: best.id })
    }
  }
  /** X: the nearest hurt building of theirs; a site only when nothing is hurt */
  repair(us: Unit[]) {
    const w = this.w, men = us.filter((u) => u.kind === 'builder')
    if (!men.length) return
    const x = men.reduce((s, u) => s + u.x, 0) / men.length, y = men.reduce((s, u) => s + u.y, 0) / men.length
    let best: Building | null = null, bd = 1e9
    for (const b of w.buildings) if (b.team === men[0].team && this.needsWork(b)) { const d = w.gapTo(b, x, y) + (b.done ? 0 : 1000); if (d < bd) { bd = d; best = b } }
    if (best) w.build(men, best.id); else w.emit({ e: 'note', team: men[0].team, text: 'Nothing of yours needs repair' })
  }
  /** who raises a new site: those given (behind what they are at, if `queue`); else one is found. Near the Temple it rises by itself */
  send(b: Building, given: Unit[], queue: boolean) {
    const w = this.w, zone = b.kind !== 'mine' && w.inZone(b.team, b.x, b.y)
    let who = given.filter((u) => u.kind === 'builder' && u.team === b.team && !u.dead), add = queue && who.length > 0
    if (!who.length && !zone) {
      let best: Unit | null = null, bs = 1e18
      for (const u of w.units) {
        if (u.dead || u.team !== b.team || u.kind !== 'builder' || u.ctrl || u.rider) continue
        const job = u.order.t === 'build' ? w.building(u.order.id) : null, d = hyp(u.x - b.x, u.y - b.y)
        if (!queue && ((job && !job.done) || u.queue.length)) continue
        const s = queue ? ((u.order.t === 'idle' ? 0 : 1) + u.queue.length) * 1000 + d : d + (job ? 50 : 0) + (u.order.t !== 'idle' ? 15 : 0)
        if (s < bs) { bs = s; best = u }
      }
      if (best) { who = [best]; add = queue }
    }
    if (add) for (const u of who) w.give(u, { t: 'build', id: b.id }, true); else w.build(who, b.id)
    if (!who.length && !zone) w.emit({ e: 'note', team: b.team, text: `The ${b.name} waits for a Builder`, x: b.cx, y: b.cy })
  }

  // ---------------------------------------------------------------- the yard
  /** the cells of its plot one can walk on: a yard and its gate */
  yardCells(b: Building): Set<number> {
    const out = new Set<number>(), Y = YARDS[b.kind]
    if (Y) for (const [x0, x1, z0, z1] of Y.open) { const p = spotIn(b, (x0 + x1) / 2, (z0 + z1) / 2); this.w.nav.rect(p.x, p.y, (x1 - x0) / 2, (z1 - z0) / 2, b.yaw, (k) => out.add(k)) }
    return out
  }
  /** the places of its ranks, the first against the hall, each man facing the gate */
  ranks(b: Building): { x: number; y: number }[] {
    const Y = YARDS[b.kind]
    if (!Y) return []
    const [x0, x1, z0, z1] = Y.ranks, cols = Math.floor((x1 - x0) / 1.25) + 1, rows = Math.floor((z1 - z0) / 1.3) + 1, a = (x0 + x1) / 2 - ((cols - 1) * 1.25) / 2, n = this.w.nav, out: { x: number; y: number }[] = []
    for (let r = 0; r < rows; r++) for (let c = 0; c < cols; c++) { const p = spotIn(b, a + c * 1.25, z0 + r * 1.3); if (n.free(n.cell(p.x, p.y))) out.push(p) }
    return out
  }
  private holds(id: number, p: { x: number; y: number }) { const u = this.w.unit(id); if (!u) return false; const o = u.order; return o.t === 'move' || o.t === 'amove' ? hyp(o.x - p.x, o.y - p.y) < 1.5 : o.t === 'idle' && hyp(u.x - p.x, u.y - p.y) < 2 }
  /** a recruit's way from the door: his platoon, the rally point, a place in the yard, or before the door in rows of five */
  muster(b: Building, u: Unit) {
    const w = this.w, f = { x: sin(b.yaw), y: -cos(b.yaw) }, face = atan2(f.y, f.x), n = b.out++
    // the platoon his building feeds, else the one with the recruits' flag
    const P = w.platoons, fits = u.kind !== 'spy' && u.kind !== 'builder', to6 = fits && b.feed && b.feed <= 6 ? b.feed : fits && !u.r.siege ? P.flagFor(u.team) : 0
    if (to6) {
      const was = P.members(u.team, to6)
      P.join([u], to6)
      const l = P.leader(u.team, to6)
      if (l && l !== u) { w.command.follow([u], l.id, P.of[u.team][to6].shape); return }
      if (was.length) { const x = was.reduce((s, m) => s + m.x, 0) / was.length, y = was.reduce((s, m) => s + m.y, 0) / was.length; w.give(u, { t: 'move', x, y, f: w.wayTo(u, x, y), walk: true }); return }
    }
    if (!b.rally) {
      const S = this.ranks(b)
      for (let i = 0; i < S.length; i++) if (!this.holds(b.yard[i] ?? 0, S[i])) { b.yard[i] = u.id; w.give(u, { t: 'move', x: S[i].x, y: S[i].y, f: w.fieldTo(S[i].x, S[i].y), face, walk: true }); return }
    }
    const site = b.rally && u.kind === 'builder' ? w.siteAt(b.rally.x, b.rally.y, b.team) : null
    if (site) { w.give(u, { t: 'build', id: site.id }); return }
    const to = b.rally ?? this.clearing(b, b.hx + f.x * 5, b.hy + f.y * 5), room = u.r.siege ? 2.6 : 1, back = (Math.floor(n / 5) % 3) * 1.3 * room, side = ((n % 5) - 2) * 1.25 * room
    const x = to.x + f.x * back - f.y * side, y = to.y + f.y * back + f.x * side, at = b.rally ? { x, y } : this.clearing(b, x, y)
    w.move([u], at.x, at.y, false, false, face, 0, true, true)
  }

  /** the open ground nearest to a point before a building: on no other's plot, and on its own level (not at the foot of the cliff it stands on) */
  private clearing(b: Building, x: number, y: number) {
    const w = this.w, n = w.nav, reg = n.region[n.near(b.hx, b.hy, w.region)]
    for (const rise of [2.5, 1e9]) for (let r = 0; r <= 25; r += 1.5) for (let k = 0, m = r ? Math.max(8, Math.round((2 * Math.PI * r) / 1.5)) : 1; k < m; k++) {
      const a = (2 * Math.PI * k) / m, px = x + cos(a) * r, py = y + sin(a) * r, c = n.cell(px, py)
      if (c >= 0 && n.free(c) && n.region[c] === reg && Math.abs(w.map.stand(px, py) - b.z) < rise && !w.buildings.some((q) => !q.dead && w.gapTo(q, px, py) < 1)) return { x: px, y: py }
    }
    return { x, y }
  }

  // ---------------------------------------------------------------- turned where it stands
  whyNoTurn(b: Building): string | null {
    const w = this.w
    if (b.kind === 'castle') return 'The Temple cannot be turned'
    if (!b.done) return 'It is still being built: it can be turned once it stands'
    if (!b.raised && b.kind !== 'mine') return 'The map\'s own buildings stay as they were laid: only ones you raised can be turned'
    if (b.kind === 'mine') return null
    const t = this.turned(b), why = w.canPlace(b.kind, t.x, t.y, t.yaw, b.team, { self: b })
    if (why) return why
    const n = this.trunks(w.plot(b.kind, t.x, t.y, t.yaw), t.yaw).length
    return n ? `${n} ${n === 1 ? 'tree stands' : 'trees stand'} in the way` : null
  }
  /** a quarter turn clockwise about the middle of its plot, that middle on the half metre */
  private turned(b: Building) {
    const yaw = quarter(b.yaw - QUARTER), at = this.w.plot(b.kind, 0, 0, yaw), cx = Math.round(b.cx * 2) / 2, cy = Math.round(b.cy * 2) / 2
    return { x: cx - at.x, y: cy - at.y, yaw }
  }
  turn(b: Building): string | null {
    const w = this.w, why = this.whyNoTurn(b)
    if (why) return why
    const old = { x: b.x, y: b.y, yaw: b.yaw }, H = w.half(b), was = { cx: b.cx, cy: b.cy }
    const within = (x: number, y: number, m: number) => { const c = cos(old.yaw), s = sin(old.yaw), dx = x - was.cx, dy = y - was.cy; return Math.abs(dx * c + dy * s) <= H.hw + m && Math.abs(-dx * s + dy * c) <= H.hd + m }
    if (b.kind === 'mine') { b.yaw = quarter(b.yaw - QUARTER); w.emit({ e: 'turned', team: b.team, b }); return null }          // (its mouth stays in the rock: only the frame before it turns)
    const t = this.turned(b), men = w.units.filter((u) => !u.dead && !u.rider && u.team === b.team && within(u.x, u.y, 0.6))
    w.unlay(b)
    b.x = t.x; b.y = t.y; b.yaw = t.yaw
    w.lay(b)
    // whoever stood in it, and where he was going if that lay in it, turns with it
    const move = (x: number, y: number) => { const l = localOf(old, x, y); return spotIn(b, l.x, l.z) }
    const d = wrap(b.yaw - old.yaw)
    for (const u of men) {
      const p = move(u.x, u.y); u.x = u.px = p.x; u.y = u.py = p.y; u.yaw = u.pyaw = wrap(u.yaw + d)
      const h = within(u.homeX, u.homeY, 0) ? move(u.homeX, u.homeY) : null; if (h) { u.homeX = h.x; u.homeY = h.y }
      const o = u.order
      if ((o.t === 'move' || o.t === 'amove') && within(o.x, o.y, 0)) { const q = move(o.x, o.y); o.x = q.x; o.y = q.y; o.f = w.fieldTo(q.x, q.y); o.way = undefined }
      if (w.nav.solid[w.nav.cell(u.x, u.y)]) { const k = w.nav.near(u.x, u.y, w.region); if (k >= 0) { u.x = u.px = w.nav.cx(k); u.y = u.py = w.nav.cy(k) } }
      u.wayAt = -99
    }
    if (b.rally && w.gapTo(b, b.rally.x, b.rally.y) <= 0) b.rally = null
    w.emit({ e: 'turned', team: b.team, b })
    return null
  }

  // ---------------------------------------------------------------- what is given back
  refund(b: Building): { gold: number; food: number } {
    const all = BUILDINGS[b.kind].levels
    if (!b.done) return { gold: Math.round(all[0].gold * RULES.cancelRefund), food: Math.round(all[0].food * RULES.cancelRefund) }
    let gold = 0, food = 0
    for (let i = 0; i < b.level + (b.up > 0 ? 1 : 0); i++) { gold += all[i].gold; food += all[i].food }
    gold = Math.round(gold * RULES.demolishRefund); food = Math.round(food * RULES.demolishRefund)
    for (const k of b.queue) { gold += TROOPS[k].gold; food += TROOPS[k].food }
    return { gold, food }
  }
  /** one production line that never stops: with the queue empty it orders one more, and waits without a word when it cannot */
  auto(b: Building) { if (b.auto && !b.queue.length && !b.mending && this.w.tick % 10 === 0) this.w.train(b, b.auto) }
  setAuto(b: Building, k: UnitKind | null) { const t = k && TROOPS[k]; if (k && (!BUILDINGS[b.kind].trains?.includes(k) || k === 'jonathan' || (t && t.needs && (t.needs.b === 'castle' ? this.w.realms[b.team].castleLevel : b.level) < t.needs.level))) return; b.auto = k === b.auto ? null : k }
}
export const autoText = ['Trains one at a time when the queue is empty.', 'Waits for resources, housing and unit limits. Resumes automatically.', 'Turning off leaves paid recruits in the queue.']
