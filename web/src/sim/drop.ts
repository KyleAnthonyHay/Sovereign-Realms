// Off a brink on foot, by a player's own hand (VLGrid.cpp BuildTrapWall, FindDeadZones; VLKing.cpp UpdateSafety): any drop
// may be walked or jumped off, down a bank too steep to stand on as well, unless it ends where there is no way back.
import { DX, DY } from '../core/nav.ts'
import { DT, type Unit, type World } from './world.ts'

const FALL = 15.68, STEP = 0.6
type Body = { x: number; y: number; z: number; jump: number; vz: number }

export class Drops {
  private readonly w: World
  /** by region: a ledge, one that a further drop leads off (worked out when first asked; the ground alone decides it) */
  private ledges: Uint8Array | null = null
  constructor(w: World) { this.w = w }

  /** one step of the fall, or of the slide down the bank: false if something stands in the way */
  private go(b: Body, vx: number, vy: number): boolean {
    const m = this.w.map, n = this.w.nav, X = b.x + vx * DT, Y = b.y + vy * DT, z = m.stand(X, Y), rise = z - b.z
    if (this.w.solids.blocked(b.x, b.y, X, Y, b.z + b.jump, 0.4) || n.solid[n.cell(X, Y)] || this.w.temples.at(X, Y) || (rise > b.jump && rise > STEP)) return false
    b.jump = Math.max(0, b.jump - rise); b.x = X; b.y = Y; b.z = z
    return true
  }
  /** the region a body comes to stand on that sets off so: 0 if none */
  private land(b: Body, vx: number, vy: number): number {
    const n = this.w.nav
    for (let i = 0; i < 160; i++) {
      if (!this.go(b, vx, vy)) return 0
      const k = n.cell(b.x, b.y)
      if (b.jump <= 0 && n.free(k)) return n.region[k]
      if (b.jump > 0 || b.vz > 0) { b.jump += (b.vz - 0.5 * FALL * DT) * DT; b.vz -= FALL * DT; if (b.jump <= 0) b.jump = b.vz = 0 }
    }
    return 0
  }
  private home(r: number) { const w = this.w; if (w.joined(r, w.region)) return true; for (const s of w.shores) if (w.joined(r, s)) return true; return false }
  /** may one stand there: the map's own ground, or a ledge with a way off */
  fine(r: number): boolean { return r > 0 && (this.home(r) || this.all()[r] === 1) }
  private all(): Uint8Array {
    if (this.ledges) return this.ledges
    const w = this.w, n = w.nav, N = n.n, out = new Uint8Array(n.size.length), from: number[] = [], to: number[] = [], b: Body = { x: 0, y: 0, z: 0, jump: 0, vz: 0 }
    for (let k = N; k < N * N - N; k++) {
      const r = n.region[k]
      if (!r || this.home(r)) continue
      for (let d = 0; d < 4; d++) {
        if (n.conn[k] & (1 << d) || n.region[k + DX[d] + DY[d] * N] === r) continue
        b.x = n.cx(k); b.y = n.cy(k); b.z = w.map.stand(b.x, b.y); b.jump = b.vz = 0
        const t = this.land(b, DX[d] * 4, DY[d] * 4)
        if (t && t !== r) { from.push(r); to.push(t) }
      }
    }
    for (let more = true; more;) { more = false; for (let i = 0; i < from.length; i++) if (!out[from[i]] && (this.home(to[i]) || out[to[i]])) { out[from[i]] = 1; more = true } }
    return (this.ledges = out)
  }

  private good(u: Unit, vx: number, vy: number) { const b = { x: u.x, y: u.y, z: u.z, jump: u.jump, vz: u.vz }; return this.fine(this.land(b, vx, vy)) && (u.over !== undefined || u.jump > 0 || b.z < u.z - 0.3) }
  /** he comes to a brink: over it, if the way down is good */
  off(u: Unit, X: number, Y: number): boolean {
    if (!u.ctrl || u.on || u.fly || u.r.siege || u.rider) return false
    let vx = (X - u.x) / DT, vy = (Y - u.y) / DT
    const v = Math.sqrt(vx * vx + vy * vy), k = v < 1.2 ? 1.2 / Math.max(v, 0.01) : 1
    if (v < 0.3) return false
    vx *= k; vy *= k
    if (!this.good(u, vx, vy)) {
      // A sprint may overshoot a narrow shelf. Try the walking pace before refusing the drop.
      if (v <= u.r.walk) return false
      vx *= u.r.walk / v; vy *= u.r.walk / v
      if (!this.good(u, vx, vy)) return false
    }
    u.over = [vx, vy]
    return this.step(u, 0, 0)
  }
  /** on his way down: he may steer, as long as the way he turns to is good too */
  step(u: Unit, dx: number, dy: number): boolean {
    const o = u.over!, w = this.w, z = u.z, vx = dx / DT, vy = dy / DT
    if (vx * vx + vy * vy > 1.4 && (vx !== o[0] || vy !== o[1]) && this.good(u, vx, vy)) { o[0] = vx; o[1] = vy }
    if (!this.go(u, o[0], o[1])) { u.over = undefined; u.vx = u.vy = 0; return false }
    u.pz += u.z - z; u.pj -= u.z - z; u.vx = o[0]; u.vy = o[1]
    if (u.jump <= 0 && w.nav.free(w.nav.cell(u.x, u.y))) u.over = undefined
    return true
  }
}
