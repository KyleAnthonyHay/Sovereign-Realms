// The commander's squads (VLAISquads.cpp): who belongs to which, and what the patrol, the guard, the field army, its reserve
// and its picket do from one look to the next. Attacks and raids: attack.ts.
import { hyp } from '../../core/det.ts'
import type { Shape } from '../command.ts'
import type { Building, Unit } from '../world.ts'
import type { Pt } from './chart.ts'
import { middle, type Commander } from './commander.ts'
import { clamp, share, sum } from './profile.ts'
import { builders } from './economy.ts'
import { launch, raid, retreat, stepOut } from './attack.ts'
import { pushing } from './strategy.ts'

export type Role = 'patrol' | 'guard' | 'field' | 'reserve' | 'raid' | 'flank' | 'picket'
export type Task = 'idle' | 'patrol' | 'guard' | 'hold' | 'attack' | 'raid' | 'defend' | 'intercept' | 'retreat'
export interface Squad {
  id: number; role: Role; task: Task; units: number[]
  /** the building it goes for; where it is bound, and why */
  target: number; goal: Pt; why: string
  startSize: number; startPower: number; since: number; fought: number
  /** its last order: when, for whom, where to; when it is looked at again; when the main body sets out after its flank */
  ordered: number; ofWhom: number; to: Pt; again: number; departs: number
  via: Pt[]
  /** headway: the target's health and all harm done to walls at the last sign of it, and when that was */
  hp: number; dealt: number; gained: number
}
export const LINE: Shape = 1, COLUMN: Shape = 2
const FAR_OFF: Pt = { x: 1e7, y: 1e7 }
const away = (a: Pt, b: Pt) => hyp(a.x - b.x, a.y - b.y)

export function raise(c: Commander, role: Role): Squad {
  const s: Squad = { id: c.squadId++, role, task: 'idle', units: [], target: 0, goal: { x: 0, y: 0 }, why: '', startSize: 0, startPower: 0, since: c.clock, fought: c.clock, ordered: -100, ofWhom: 0, to: FAR_OFF, again: 0, departs: 0, via: [], hp: -1, dealt: -1, gained: c.clock }
  c.squads.push(s)
  return s
}
export const squadFor = (c: Commander, role: Role) => c.squad(role) ?? raise(c, role)
export const out = (s: Squad) => s.task === 'attack' || s.task === 'raid'
export function task(c: Commander, s: Squad, t: Task, why: string) {
  if (s.task === t && s.why === why) return
  s.task = t; s.why = why; s.since = c.clock; s.ofWhom = 0; s.to = FAR_OFF
}
/** who is in it, whatever their order */
export const roster = (s: Squad) => { let h = Math.imul(s.units.length, 977); for (const id of s.units) h = (h + Math.imul(id, 2654435761)) | 0; return h }
export const stance = (us: readonly Unit[], to: Unit['stance']) => { for (const u of us) u.stance = to }
export const anyFights = (c: Commander, us: readonly Unit[]) => us.some((u) => c.engaged(u))
const merge = (a: Squad, b: Squad) => { for (const id of a.units) if (!b.units.includes(id)) b.units.push(id); a.units = [] }
export const leave = (s: Squad, id: number) => { const i = s.units.indexOf(id); if (i >= 0) s.units.splice(i, 1) }

export function march(c: Commander, s: Squad, to: Pt, run: boolean, shape: Shape, fight = true) {
  const us = c.men(s.units), w = c.w
  if (!us.length) return
  if (fight && s.via.length) s.via.concat(to).forEach((p, i) => w.move(us, p.x, p.y, true, i > 0, undefined, shape, true, !run))
  else w.move(us, to.x, to.y, fight, false, undefined, shape, true, !run)
  s.ofWhom = roster(s); s.to = to; s.ordered = c.clock
}

// ---------------------------------------------------------------- who goes where
export function manage(c: Commander) {
  const p = c.p, pool = new Set(c.pool.map((u) => u.id)), taken = new Set<number>()
  for (const s of c.squads) { s.units = s.units.filter((id) => pool.has(id)); for (const id of s.units) taken.add(id) }
  const n = c.pool.length, patrol = n >= (c.level ? 4 : 3) ? clamp(Math.round(n * p.patrolShare), 2, p.patrolMax) : 0
  let guard = n >= 6 ? clamp(Math.round(n * p.guardShare), 1, p.guardMax) : 0
  if (p.escort && n >= 4) guard = Math.min(guard + p.escort * farOut(c).length, p.guardMax + p.escort * 2)
  let field = c.squad('field')
  if (field && !field.units.length && field.task !== 'idle' && !out(field)) { task(c, field, 'idle', 'none left'); field.target = 0; field.departs = 0 }
  const gone = !!field && (field.task === 'attack' || field.task === 'intercept' || field.task === 'retreat')
  // the new: the guard first, then the patrol, then the field army (its reserve while it is away)
  for (const u of c.pool) {
    if (taken.has(u.id)) continue
    const role: Role = (c.squad('guard')?.units.length ?? 0) < guard ? 'guard' : (c.squad('patrol')?.units.length ?? 0) < patrol ? 'patrol' : gone ? 'reserve' : 'field'
    squadFor(c, role).units.push(u.id)
  }
  field = c.squad('field')
  const reserve = c.squad('reserve')
  if (reserve && field && !gone) merge(reserve, field); else if (reserve && !field) reserve.role = 'field'
  field = c.squad('field')
  const picket = c.squad('picket')
  if (field && !gone && c.posture !== 'defend' && c.posture !== 'attack') {
    // a large army at home holds a second point with a third of its men
    const have = picket?.units.length ?? 0, all = field.units.length + have, want = all >= p.picket && post(c) ? clamp(Math.round(all * 0.3), 3, 8) : 0
    if (want > have) {
      const us = c.fit(c.men(field.units).filter((u) => !c.engaged(u) && share(u) >= 0.6)), go: Unit[] = []
      for (let pass = 0; pass < 2; pass++) for (const u of us) if (go.length < want - have && !go.includes(u) && (pass || u.r.ranged === (go.length % 2 === 1))) go.push(u)
      if (go.length >= Math.min(3, want - have)) { const q = squadFor(c, 'picket'); for (const u of go) { leave(field, u.id); q.units.push(u.id) } }
    } else if (!want && picket && have && !anyFights(c, c.men(picket.units))) merge(picket, field)
  } else if (field && !gone && c.posture === 'attack' && picket && !anyFights(c, c.men(picket.units))) merge(picket, field)
  // more on the patrol or the guard than it takes: the hale ones to the field army, while it is quiet
  if (c.posture !== 'defend') for (const [role, want] of [['patrol', patrol], ['guard', guard]] as const) {
    const s = c.squad(role)
    if (!s || s.units.length <= want + 1) continue
    const us = c.men(s.units)
    if (anyFights(c, us)) continue
    const to = squadFor(c, gone ? 'reserve' : 'field')
    for (const u of c.fit(us)) if (s.units.length > want && share(u) > Math.max(p.pull, 0.3) + 0.15) { leave(s, u.id); to.units.push(u.id) }
  }
}
/** his Builders at work far from the Temple */
const farOut = (c: Commander) => builders(c).filter((u) => { const b = u.order.t === 'build' ? c.w.building(u.order.id) : null; return !!b && c.w.gapTo(c.home!, b.cx, b.cy) > 35 })

// ---------------------------------------------------------------- what each does
export function run(c: Commander) {
  for (const s of [...c.squads]) {
    if (!s.units.length && !out(s)) continue
    switch (s.role) {
      case 'patrol': patrols(c, s); break
      case 'guard': guards(c, s); break
      case 'field': army(c, s); break
      case 'reserve': reserves(c, s); break
      case 'picket': pickets(c, s); break
      default: {
        if (s.role === 'raid' && out(s) && c.posture === 'defend') { retreat(c, s); break }
        if (out(s)) { stepOut(c, s); break }
        const us = c.men(s.units), t = c.clock - s.since
        if (!us.length || away(middle(us), s.goal) < 25 || (t > 6 && us.every((u) => c.idle(u))) || t > 60) { const f = c.squad('field'); merge(s, squadFor(c, f && out(f) ? 'reserve' : 'field')) }
      }
    }
  }
  c.squads = c.squads.filter((s) => s.units.length || s.role === 'patrol' || s.role === 'guard' || s.role === 'field')
  if (c.p.raids && c.posture !== 'defend' && c.posture !== 'regroup') raid(c)
}

/** he meets what comes near: how a squad goes at the foe at his walls */
function meet(c: Commander, s: Squad, us: Unit[], moved: number, pause: number, members = true) {
  task(c, s, 'defend', 'foes at home')
  stance(us, 'aggressive')
  s.goal = c.threatAt
  if ((members && s.ofWhom !== roster(s)) || away(s.to, c.threatAt) > moved || (!anyFights(c, us) && c.clock - s.ordered > pause)) { s.via = []; march(c, s, c.threatAt, true, LINE) }
}

function patrols(c: Commander, s: Squad) {
  const us = c.men(s.units), home = c.home!, p = c.p
  if (!us.length) return
  // (it is right there: half the time of the others to make sure)
  if (away(c.threatAt, home) < p.patrolR + 25 && c.threat > 0.2 && c.threatSince >= 0 && (c.clock - c.threatSince >= p.reaction * 0.5 || c.posture === 'defend')) { meet(c, s, us, 10, 5); return }
  const pts = c.beat()
  if (s.task !== 'patrol') task(c, s, 'patrol', 'round the base')
  s.goal = pts[0] ?? middle(us)
  const other = pts.length !== s.via.length || pts.some((q, i) => away(q, s.via[i]) > 5), r = c.w.command.patrolOf(us[0])
  if ((other || !r?.loop || s.ofWhom !== roster(s)) && !anyFights(c, us) && c.clock - s.ordered > 3 && pts.length) {
    stance(us, 'defensive')
    c.w.command.patrol(us, pts.map((q) => [q.x, q.y]), COLUMN, true)
    s.via = pts; s.ofWhom = roster(s); s.ordered = c.clock
  }
}

function guards(c: Commander, s: Squad) {
  const w = c.w, p = c.p, home = c.home!, us = c.fit(c.men(s.units))
  if (!us.length) return
  if (s.task !== 'guard') task(c, s, 'guard', 'the Temple')
  s.goal = { x: home.x, y: home.y }
  // whom it watches: Builders far out, on Hard the farthest mine of its own half, the Temple; the hale go far, the hurt stay
  const wards: [number, number][] = []
  let left = us.length
  if (p.escort && share(us[0]) > 0.5) for (const b of farOut(c)) if (left > 1) { const n = Math.min(p.escort, left - 1); wards.push([b.id, n]); left -= n }
  if (p.guardMax >= 4 && left >= 4 && share(us[1]) > 0.5) {
    let far: Building | null = null, fd = 0
    for (const b of w.buildings) if (b.team === c.team && b.kind === 'mine' && !c.over(home, { x: b.hx, y: b.hy }) && w.gapTo(home, b.cx, b.cy) < p.patrolR * 1.4 && c.along({ x: b.cx, y: b.cy }) < 0.42) { const d = hyp(b.cx - home.x, b.cy - home.y); if (d > fd) { fd = d; far = b } }
    if (far && w.gapTo(home, far.cx, far.cy) > 40) { wards.push([far.id, 2]); left -= 2 }
  }
  wards.push([home.id, left])
  const put = new Set<number>(), have = new Map<number, number>()
  for (const [id, n] of wards) { let k = 0; for (const u of us) if (k < n && !put.has(u.id) && w.command.guarding(u) === id) { put.add(u.id); k++ } have.set(id, k) }
  for (const [id, n] of wards) {
    const more: Unit[] = []
    for (const u of us) if (have.get(id)! + more.length < n && !put.has(u.id)) { more.push(u); put.add(u.id) }
    // (one in a fight finishes it first)
    const go = more.filter((u) => !c.engaged(u))
    if (go.length) { stance(go, 'defensive'); w.command.guard(go, id) }
  }
}

/** at a point, facing where they came to, until something calls them */
export function hold(c: Commander, s: Squad, where: Pt, why: string) {
  const p = c.clearOf(where), us = c.men(s.units)
  if (s.task !== 'hold' || s.why !== why || away(s.goal, p) > 10) { task(c, s, 'hold', why); s.via = [] }
  s.goal = p
  if (!us.length || anyFights(c, us)) return
  let far = 0, walks = false
  for (const u of us) { if (away(u, p) > 22 + 1.2 * us.length) far++; if (c.busy(u)) walks = true }
  if ((s.ofWhom !== roster(s) && c.clock - s.ordered > 10) || away(s.to, p) > 6 || (far && !walks && c.clock - s.ordered > 8)) { stance(us, 'defensive'); march(c, s, p, far > us.length / 2 && away(middle(us), p) > 60, LINE) }
}

function army(c: Commander, s: Squad) {
  const w = c.w, p = c.p, us = c.men(s.units), home = c.home!
  if (!us.length) { if (out(s)) stepOut(c, s); return }
  const at = middle(us), strength = sum(us)
  if (s.task === 'attack') {
    if (c.posture === 'defend') {
      // called home when it is near or the Temple itself is struck, unless what it strikes is about to fall
      const b = w.building(s.target), wins = !!b && b.hp / w.maxHp(b) < (b.kind === 'castle' ? 0.45 : 0.3) && c.against(at, 20) < strength * 0.5
      if ((away(at, home) < 70 || w.gapTo(home, c.threatAt.x, c.threatAt.y) < 32) && !wins) {
        c.nextWave = c.clock + c.jitter(p.regroup * 0.5); c.did.recalled++
        task(c, s, 'defend', 'recalled home'); s.via = []; march(c, s, c.threatAt, true, LINE)
        return
      }
    }
    if (c.posture === 'regroup') { retreat(c, s); return }
    stepOut(c, s)
    return
  }
  if (s.task === 'retreat') {
    const t = c.clock - s.since
    if (away(at, s.goal) < 20 || (t > 6 && us.every((u) => c.idle(u))) || t > 45) hold(c, s, c.shelter(), 'regroups')
    return
  }
  if (s.task === 'intercept') {
    const theirs = c.against(at, 25)
    let g = null as Commander['groups'][0] | null
    for (const q of c.groups) if (away(q, s.goal) < 35 && (!g || q.power > g.power)) g = q
    if (theirs > 0 && strength < theirs * p.hold) { task(c, s, 'retreat', 'too strong'); s.goal = c.shelter(); march(c, s, s.goal, true, COLUMN, false); return }
    if (!g || c.clock - s.since > 45 || c.reach(g, 0)) { if (!anyFights(c, us)) task(c, s, 'idle', 'over'); return }
    if (away(s.to, g) > 12 && !anyFights(c, us)) { s.goal = { x: g.x, y: g.y }; march(c, s, s.goal, true, LINE) }
    return
  }
  if (c.posture === 'defend') { if (c.threatSince >= 0 || c.clock - c.lastFoe < 3) meet(c, s, us, 12, 6); else hold(c, s, c.muster(), 'before the Temple'); return }
  if (c.posture === 'attack' && c.clock >= s.departs && launch(c, s)) return
  if (c.posture === 'regroup') { hold(c, s, c.shelter(), 'regroups'); return }
  // (the main body waits for its flank to get ahead)
  if (s.departs > 0 && c.squad('flank')) { if (c.clock >= s.departs) launch(c, s); return }
  s.departs = 0; s.target = 0
  if (p.intercept) {
    let g = null as Commander['groups'][0] | null
    for (const q of c.groups) if (q.open && !q.home && away(q, at) < p.interceptR && strength >= q.power * p.intercept && (!g || q.power > g.power) && !c.over(home, q)) g = q
    if (g) { c.did.intercepts++; task(c, s, 'intercept', 'in the open'); s.goal = { x: g.x, y: g.y }; stance(us, 'aggressive'); s.via = []; march(c, s, s.goal, true, LINE); return }
  }
  if (c.posture === 'contest' && c.contested >= 0) { const q = c.contest(strength); if (q.i >= 0) { hold(c, s, q.at, `holds ${q.i}`); return } }
  hold(c, s, c.outpost(), 'holds the crossing')
}

function reserves(c: Commander, s: Squad) {
  const us = c.men(s.units)
  if (!us.length) return
  if (c.threat > 0.2 && c.threatSince >= 0 && c.clock - c.threatSince >= c.p.reaction) { meet(c, s, us, 12, 6, false); return }
  const f = c.squad('field')
  // after an attack that goes well, as a body: a trickle would die to the first tower on the way
  if (f && f.task === 'attack' && c.p.reinforce && us.length >= (pushing(c) ? 10 : 5) && c.clock - c.reinforced > 20) {
    const fw = c.men(f.units), at = middle(fw)
    if (fw.length && sum(fw) > c.against(at, 22) * 0.9) {
      c.reinforced = c.clock; stance(us, 'aggressive')
      c.w.move(us, at.x, at.y, true, false, undefined, COLUMN)
      f.startSize += us.length; f.startPower += sum(us); merge(s, f)
      return
    }
  }
  hold(c, s, c.outpost(), 'the reserve')
}

/** a second point worth holding: his end of a side bridge, a vein on his half, a mine beyond the patrol's beat */
export function post(c: Commander): Pt | null {
  const home = c.home!, f = c.squad('field'), w = c.w
  if (!f) return null
  let best: Pt | null = null, bs = 0
  const weigh = (p: Pt, v: number) => {
    if (c.along(p) > 0.6 || away(p, f.goal) < 40 || away(p, home) < 35 || c.reach(p, 4) || c.over(home, p)) return
    const s = v / (1 + away(p, home) / 250)
    if (s > bs) { bs = s; best = p }
  }
  for (const q of c.chart.places) {
    if (q.kind === 'flank') weigh(c.snap(c.toward(q.end[c.team], home, 7), 20), 0.75)
    else if (q.kind === 'vein') { const b = w.buildings.find((m) => m.mine === q.mine); if (!b || b.team === c.team) weigh(c.snap(c.toward(q, home, 14), 20), b ? 0.65 : 0.45) }
  }
  for (const b of w.buildings) if (b.team === c.team && b.done && b.kind === 'mine' && w.gapTo(home, b.cx, b.cy) > c.p.patrolR) weigh(c.front(b), 0.55)
  return best
}
function pickets(c: Commander, s: Squad) {
  const us = c.men(s.units)
  if (!us.length) return
  if (c.posture === 'defend' && c.threat > 0.2 && c.clock - c.lastFoe < 3 && away(middle(us), c.threatAt) < 90) { meet(c, s, us, 12, 6, false); return }
  hold(c, s, post(c) ?? c.outpost(), 'the picket')
}
