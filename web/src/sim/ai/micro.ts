// The hands of the commander in a fight: bows on the same foe, bows that step back behind the blades, the hurt out of it
// (Micro of VLAISquads.cpp).
import { hyp, sq } from '../../core/det.ts'
import type { Unit } from '../world.ts'
import { middle, type Commander } from './commander.ts'
import { notice, power, share } from './profile.ts'
import { anyFights, leave, squadFor, type Squad } from './squads.ts'
import { pushing } from './strategy.ts'

/** how much a foe is worth striking: the hurt, the bows, the Spy; the king only when he is about to fall */
const prize = (f: Unit) => (1 - share(f)) * 1.5 + (f.r.ranged ? 0.6 : 0) + (f.kind === 'spy' ? 0.5 : 0) + (f.kind === 'king' ? (share(f) < 0.3 ? 0.6 : -0.6) : 0)

export function micro(c: Commander) {
  for (const s of [...c.squads]) {
    const us = c.men(s.units)
    if (!us.length) continue
    const at = middle(us)
    if (!anyFights(c, us) && c.against(at, 26) <= 0) continue
    focus(c, us, at)
    if (s.role === 'guard') continue
    if (c.p.kite) kite(c, us)
    if (c.p.pull && us.length >= 2) pull(c, s, us)
  }
}

function focus(c: Commander, us: Unit[], at: { x: number; y: number }) {
  const w = c.w
  if (!c.p.focus) return
  // the one they all lean toward, so that it falls
  const near: Unit[] = []
  let common: Unit | null = null, cv = -1e9
  for (const f of w.around(at.x, at.y, 40, c.foe)) {
    const d = hyp(f.x - at.x, f.y - at.y)
    if (f.under || d >= 40 * notice(f.kind) || power(f) <= 0) continue
    near.push(f)
    if (d < 26 && prize(f) > cv) { cv = prize(f); common = f }
  }
  if (!near.length) return
  for (const u of us) {
    if ((!u.r.ranged && c.p.focus < 2) || c.clock - (c.turned.get(u.id) ?? -99) < 2) continue
    const reach = u.r.ranged ? u.r.reach * 0.95 : 6, v = (f: Unit, d: number) => prize(f) + (f === common ? 0.35 : 0) - (d / reach) * 0.4
    let best: Unit | null = null, bv = -1e9, bd = 0
    for (const f of near) {
      const d = hyp(f.x - u.x, f.y - u.y)
      if (d > reach || (f.id === u.skip && w.time < u.skipAt) || !w.canGet(u, f)) continue
      const q = v(f, d)
      if (q > bv) { bv = q; best = f; bd = d }
    }
    if (!best) continue
    const now = w.fight.markOf(u)
    if (now === best.id) continue
    const cur = w.unit(now)
    // (idle with a foe in reach, or at a wall with a man at hand)
    let turn = !cur
    if (cur) { const d = hyp(cur.x - u.x, cur.y - u.y), q = d > reach * 1.3 ? -1e9 : v(cur, d); turn = u.r.ranged ? bv > q + 0.35 : (bv > q + 0.5 && bd < 3.5) || d > 4.5 }
    // (on a plain march, home or a step back: let be)
    if (!turn || (!now && u.order.t !== 'idle' && u.order.t !== 'amove' && u.order.t !== 'attack')) continue
    w.fight.take(u, best)
    c.turned.set(u.id, c.clock); c.did.focus++
  }
}

function kite(c: Commander, us: Unit[]) {
  const w = c.w, blades = us.filter((u) => !u.r.ranged)
  for (const a of us) {
    if (!a.r.ranged || c.clock - (c.kited.get(a.id) ?? -99) < 3) continue
    let foe: Unit | null = null, fd = 4.5
    for (const f of w.around(a.x, a.y, 4.5, c.foe)) { const d = hyp(f.x - a.x, f.y - a.y); if (!f.under && !f.r.ranged && power(f) > 0.2 && d < fd && Math.abs(f.z - a.z) < 2) { fd = d; foe = f } }
    if (!foe) continue
    // behind his own blades, who meet the foe that follows; with none about only one badly hurt runs
    let cover: Unit | null = null, cd = 225
    for (const s of blades) { const d = sq(s.x - a.x) + sq(s.y - a.y); if (d < cd) { cd = d; cover = s } }
    if (!cover && share(a) > 0.5) continue
    const unit = (x: number, y: number): [number, number] => { const l = hyp(x, y); return l > 1e-4 ? [x / l, y / l] : [0, 0] }
    let [x, y] = unit(a.x - foe.x, a.y - foe.y)
    if (cover) { const [bx, by] = unit(cover.x - foe.x, cover.y - foe.y), [tx, ty] = unit(cover.x + bx * 4 - a.x, cover.y + by * 4 - a.y); [x, y] = unit(tx + x * 0.5, ty + y * 0.5) }
    if (!x && !y) continue
    const to = c.snap({ x: a.x + x * 7.5, y: a.y + y * 7.5 }, 6)
    // (his own doing: the route or the guard he keeps goes on)
    w.command.own(() => w.move([a], to.x, to.y, false))
    a.homeX = to.x; a.homeY = to.y
    c.kited.set(a.id, c.clock); c.did.kites++
  }
}

/** the badly hurt go home and guard the Temple; not on the last push, which their walk home would bleed away */
function pull(c: Commander, s: Squad, us: Unit[]) {
  const w = c.w, home = c.home!
  if (s.role === 'field' && s.task === 'attack' && pushing(c)) return
  for (const u of us) {
    if (share(u) >= c.p.pull || !(c.engaged(u) || w.time - u.struckAt < 3)) continue
    leave(s, u.id)
    squadFor(c, 'guard').units.push(u.id)
    u.stance = 'defensive'
    w.command.guard([u], home.id)
    c.did.pulled++
  }
}
