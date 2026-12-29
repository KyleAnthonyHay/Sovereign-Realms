// Attacks and raids: how they set out, what they do on the way, when they end (LaunchAttack, LaunchRaid, StepAttack and
// EndAttack of VLAISquads.cpp).
import { hyp } from '../../core/det.ts'
import type { Unit } from '../world.ts'
import type { Place, Pt } from './chart.ts'
import { middle, type Commander } from './commander.ts'
import { HELD, LEAST, SPENT, clamp, share, sum, wallPower } from './profile.ts'
import { COLUMN, LINE, anyFights, leave, march, out, raise, squadFor, stance, task, type Squad } from './squads.ts'
import { last, onTheWay, pick, plan, wanted } from './strategy.ts'

const ids = (us: readonly Unit[]) => new Set(us.map((u) => u.id))
/** sets out afresh against a target: headway and the last fight are counted from now */
function aim(c: Commander, s: Squad, target: number, us: readonly Unit[]) {
  s.target = target; s.hp = -1; s.dealt = -1; s.gained = s.fought = c.clock; s.startSize = us.length; s.startPower = sum(us)
}

/** the field army goes at the best target, if the odds are good; false: it stays. A target set before means its flank is out */
export function launch(c: Commander, field: Squad): boolean {
  const w = c.w, p = c.p, after = w.building(field.target), q = plan(c)
  if (!q || q.body.length < LEAST) return false
  let { b, body, power: ours, defence, from } = q
  if (after) { b = after; defence = c.defence({ x: b.cx, y: b.cy }, false) }
  const all = last(c) && b === c.theirs && !after, more: Unit[] = []
  // the last push on the Temple: the patrol, the picket, the reserve and all but the two most hurt of the guard go too
  if (all) {
    const have = ids(body)
    for (const s of c.squads) if (s.role === 'patrol' || s.role === 'picket' || s.role === 'reserve' || s.role === 'guard') c.men(s.units).sort((x, y) => share(x) - share(y) || x.id - y.id).slice(s.role === 'guard' ? 2 : 0).forEach((u) => { if (!c.engaged(u) && share(u) > 0.5 && !have.has(u.id)) more.push(u) })
    ours += sum(more)
  }
  // the picket's chosen ones and these join the field army, whether it goes now or not
  body = [...body, ...more]
  const go = ids(body)
  for (const s of c.squads) if (s !== field) s.units = s.units.filter((id) => !go.has(id))
  for (const u of body) if (!field.units.includes(u.id)) field.units.push(u.id)
  const n = body.length, full = c.realm.pop >= c.realm.popCap - 1
  if (!after) {
    // the odds are good; or the houses are full and waiting wins nothing; or he has waited long; or it is the last push
    if (!(ours >= defence * p.advantage || full || (p.impatient && c.clock > c.nextWave + 150 && ours >= defence * 0.85) || (all && n >= wanted(c)))) return false
    if (!full && n < wanted(c) && ours < defence * 2 * p.advantage) return false
  }
  const goal = c.door(b)
  // Hard: a second body round by a side bridge; the main body leaves later, so that both arrive together
  let round: { by: Place; wait: number } | null = null
  if (p.flank && !all && body.length >= 8 && !after && !c.squad('flank') && c.chart.places.some((s) => s.kind === 'flank')) {
    const r = flankWay(c, from, goal)
    if (r === 'later') { c.asked = true; return false }
    round = r
  }
  // ---- it is decided
  c.nextWave = c.clock + HELD
  if (round) {
    body.sort((x, y) => +x.r.ranged - +y.r.ranged || share(y) - share(x) || x.id - y.id)
    const us = body.slice(0, clamp(Math.round(body.length * 0.4), 3, body.length - LEAST)), f = squadFor(c, 'flank')
    for (const u of us) { leave(field, u.id); f.units.push(u.id) }
    stance(us, 'aggressive'); aim(c, f, b.id, us)
    task(c, f, 'attack', `round to ${b.id}`)
    f.via = [round.by.end[c.team], round.by.end[c.foe]]; f.goal = goal
    march(c, f, goal, true, COLUMN)
    field.target = b.id; field.departs = c.clock + round.wait
    c.waves++; c.did.attacks++
    w.emit({ e: 'wave', team: c.team })
    return true
  }
  const stay = c.men(field.units).filter((u) => !go.has(u.id) && !c.engaged(u))
  if (stay.length) { const r = squadFor(c, 'reserve'); for (const u of stay) { leave(field, u.id); r.units.push(u.id) } }
  const us = c.men(field.units), follows = field.departs > 0
  stance(us, 'aggressive'); aim(c, field, b.id, us)
  task(c, field, 'attack', `at ${b.id}`)
  field.via = []; field.goal = goal; field.departs = 0
  march(c, field, goal, true, LINE)
  if (!follows) { c.waves++; c.did.attacks++; w.emit({ e: 'wave', team: c.team }) }
  return true
}
/** the shortest way round by a side bridge that is not much longer than the straight one, and by how much the straight one waits */
function flankWay(c: Commander, from: Pt, goal: Pt): { by: Place; wait: number } | null | 'later' {
  const straight = c.ways.find(from, goal)
  if (!straight) return 'later'
  let best: Place | null = null, len = straight.len * 1.7
  for (const q of c.chart.places) {
    if (q.kind !== 'flank' || c.reach(q.end[c.foe], 3)) continue
    const a = c.ways.find(from, q.end[c.team]), b = a && c.ways.find(q.end[c.foe], goal)
    if (!a || !b) return 'later'
    if (!a.there || !b.there) continue
    const l = a.len + hyp(q.end[0].x - q.end[1].x, q.end[0].y - q.end[1].y) + b.len
    if (l < len) { len = l; best = q }
  }
  return best && { by: best, wait: clamp((len - straight.len) / 7.6, 0.05, 45) }
}

/** a few of the hale go at a farm or a mine with hardly a guard */
export function raid(c: Commander): boolean {
  const p = c.p
  if (c.clock < c.nextRaid || c.squads.filter((s) => s.role === 'raid' && out(s)).length >= p.raids) return false
  const rests = (s: Squad | undefined) => !!s && (s.task === 'hold' || s.task === 'idle')
  // from the field army while it holds, else from the reserve that gathers behind an attack (one about to leave keeps its strength)
  let from = c.squad('field')
  if (from && (!rests(from) || c.posture === 'attack')) from = c.squad('reserve')
  if (!from || !rests(from)) return false
  const all = c.men(from.units), free = all.filter((u) => !c.engaged(u) && share(u) > 0.6)
  if (free.length < p.raidSize + 2) return false
  free.sort((x, y) => +x.r.ranged - +y.r.ranged || share(y) - share(x) || x.id - y.id)
  const us = free.slice(0, p.raidSize + (c.raids >= 2 && free.length > p.raidSize + 3 ? 1 : 0)), ours = sum(us), at = middle(all), skip: number[] = []
  let t: ReturnType<typeof pick> = null
  for (let i = 0; i < 3; i++) {
    t = pick(c, c.muster(), ours, true, skip)
    if (!t || p.flank) break
    const met = onTheWay(c, at, c.door(t.b))
    if (met === null) return false
    if (met <= ours * 0.7) break
    skip.push(t.b.id); t = null
  }
  if (!t) { c.nextRaid = c.clock + 15; return false }
  const goal = c.door(t.b), via: Pt[] = []
  // Hard: round by a side bridge where far less of the foe is met
  if (p.flank && c.chart.places.some((q) => q.kind === 'flank')) {
    const d = c.ways.find(at, goal)
    if (!d) return false
    const D = c.field.risk(d.pts, 10)
    for (const q of c.chart.places) {
      if (q.kind !== 'flank') continue
      const a = c.ways.find(at, q.end[c.team]), b = a && c.ways.find(q.end[c.foe], goal)
      if (!a || !b) return false
      const A = c.field.risk(a.pts, 10), B = c.field.risk(b.pts, 10)
      if (a.there && b.there && a.len + b.len < d.len * 1.8 && Math.max(A.peak, B.peak) < D.peak * 0.6 && A.all + B.all < D.all * 0.7 && D.peak > 0.8) { via.push(q.end[c.team], q.end[c.foe]); break }
    }
  }
  const s = raise(c, 'raid')
  for (const u of us) { leave(from, u.id); s.units.push(u.id) }
  stance(us, 'aggressive'); aim(c, s, t.b.id, us)
  task(c, s, 'raid', `at ${t.b.id}`)
  s.via = via; s.goal = goal
  march(c, s, goal, true, COLUMN)
  c.raids++; c.did.raids++
  c.nextRaid = c.clock + p.raidEvery * (c.posture === 'harass' ? 0.5 : 1)
  return true
}

/** it is over: home without stopping to fight */
export function retreat(c: Commander, s: Squad, why = 'called back') {
  const us = c.men(s.units), p = c.p, home = c.shelter()
  c.did.ended++; c.ends[why] = (c.ends[why] ?? 0) + 1
  s.target = 0; s.via = []
  task(c, s, 'retreat', why)
  s.goal = home
  if (us.length) { stance(us, 'defensive'); march(c, s, home, true, COLUMN, false) }
  if (s.role === 'raid') c.nextRaid = Math.max(c.nextRaid, c.clock + p.raidEvery * 0.5)
  else if (s.role === 'field') {
    c.nextWave = c.clock + c.jitter(p.regroup)
    const f = c.squad('flank')
    if (f && out(f)) retreat(c, f, 'the main body fell back')
  } else if (s.role === 'flank') {
    // (the main body still waits for it, or is at something else: the attack is over, and its clock must run again)
    const f = c.squad('field')
    if (!f || !out(f)) { c.nextWave = c.clock + c.jitter(p.regroup); if (f) { f.departs = 0; f.target = 0 } }
  }
}

/** an attack or a raid that is out, one look further */
export function stepOut(c: Commander, s: Squad) {
  const w = c.w, raids = s.role === 'raid', us = c.men(s.units), castle = c.theirs
  if (!us.length) { retreat(c, s, 'wiped out'); return }
  const at = middle(us), ours = sum(us), theirs = c.against(at, 22), fights = anyFights(c, us)
  if (fights || theirs > 0) s.fought = c.clock
  // losing: home rather than feed the foe one man at a time. The last push goes on until two fifths of it are left
  const push = !raids && last(c) && !!castle && s.target === castle.id, least = raids ? 0.9 : c.p.hold * (push ? 0.6 : 1)
  if (theirs > 0 && ours < theirs * least && (raids || us.length <= Math.ceil(s.startSize * (push ? 0.4 : 0.7)))) { retreat(c, s, 'outmatched'); return }
  if (us.length <= Math.ceil(s.startSize * SPENT) && theirs > ours) { retreat(c, s, 'too few left'); return }
  if (c.clock - s.fought > (raids ? 90 : 150)) { retreat(c, s, 'no fight'); return }
  let b = w.building(s.target)
  if (b) {
    // headway: the target hurt, or others of the foe's walls knocked down on the way to it
    const dealt = c.realm.dealt, won = !raids && s.dealt >= 0 && dealt > s.dealt + 1 && fights
    s.dealt = dealt
    if (s.hp < 0 || b.hp < s.hp - 1 || won) { s.hp = b.hp; s.gained = c.clock } else if (c.clock - s.gained > (raids ? 100 : 160)) { retreat(c, s, 'no headway'); return }
    // one who has made no way for 25 s and does not fight is stuck: he leaves it
    for (const u of us) {
      const m = c.moved.get(u.id)
      if (!m || hyp(m.x - u.x, m.y - u.y) > 3 || c.engaged(u)) c.moved.set(u.id, { x: u.x, y: u.y, t: c.clock })
      else if (c.clock - m.t > 25 && w.gapTo(b, u.x, u.y) > 25) {
        leave(s, u.id); c.moved.delete(u.id); c.stuck.set(u.id, { x: u.x, y: u.y })
        const h = c.muster()
        if (c.chart.same(u, h)) w.move([u], h.x, h.y, false, false, undefined, LINE)
      }
    }
    // a flank there first waits out of reach until the main body closes in
    if (s.role === 'flank') {
      const f = c.squad('field'), main = f && f.target === s.target ? c.men(f.units) : [], d = w.gapTo(b, at.x, at.y), m = middle(main)
      if (main.length && d < 50 && w.gapTo(b, m.x, m.y) > d + 25) {
        const q = c.clearOf(at)
        if (!fights && hyp(q.x - s.to.x, q.y - s.to.y) > 8) { s.via = []; march(c, s, q, false, LINE) }
        s.fought = s.gained = c.clock
        return
      }
    }
    // a tower over them that is not the target: down with it if they are strong enough, else home
    const t = push ? null : c.reach(at, 0)
    if (t && t !== b && t !== castle && !(b === castle && push)) {
      const T = wallPower(w, t)
      if (!raids && ours >= T * 2.2 + theirs - T) { s.target = t.id; s.hp = -1; s.goal = c.door(t); s.again = 0; b = t }
      else if (raids || ours < T * 1.2) { retreat(c, s, 'a tower in the way'); return }
    }
  }
  s.again -= c.p.think
  if (!b) {
    // it fell: a raid goes home with the news, an army on to the next, chosen from where it stands
    if (raids) { retreat(c, s, 'burned'); return }
    const q = pick(c, at, ours, false)
    if (!q) { retreat(c, s, 'nothing left'); return }
    if (q.defence > ours * 1.25 && q.b !== castle) { retreat(c, s, 'the next too strong'); return }
    s.target = q.b.id; s.hp = -1; s.goal = c.door(q.b); s.again = 6; s.via = []; s.gained = c.clock
    march(c, s, s.goal, true, LINE)
    return
  }
  if (s.again > 0) return
  // the idle ones: at the target they knock it down, those still far march on
  const blades: Unit[] = [], bows: Unit[] = [], far: Unit[] = []
  let idle = 0
  for (const u of us) {
    if (!c.idle(u)) continue
    idle++
    if (hyp(u.x - s.goal.x, u.y - s.goal.y) < 6 + 0.6 * us.length || w.gapTo(b, u.x, u.y) < (u.r.ranged ? u.r.reach * 0.9 : 15)) (u.r.ranged ? bows : blades).push(u); else far.push(u)
  }
  // (at the Temple a swordsman leaves the walls only for a foe at his side)
  if (blades.length) w.attack(blades, b.id, false, 0, false, { auto: true, siege: b === castle })
  if (bows.length) w.attack(bows, b.id, false, 0, false, { auto: true })
  if (far.length) w.move(far, s.goal.x, s.goal.y, true, false, undefined, LINE)
  s.again = idle === us.length ? 4 : 3
}
