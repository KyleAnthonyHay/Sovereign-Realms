// The map's hand-placed solids. A hidden _Col stops a pawn but lets a visibility ray through.
// The field armies keep using their walking grid. The smaller shapes are for a player steering a capsule.
import { cos, hyp, sin } from '../core/det.ts'
import type { Unit, World } from './world.ts'

const PAWN = 1, RAY = 2, BOTH = 3, G = 6
interface Solid {
  x: number; y: number; c: number; s: number; a: number; b: number; low: number; high: number
  mask: number; tree: number; prop: number; portal: boolean
  tilt?: { c: number; s: number; half: number; depth: number }
}
// Local mesh bounds (models.json) in plan axes. The beach stones use the inner 80% (pzassets_coast).
const stones: Record<string, number[]> = {
  SM_RD_Boulder_A: [-0.838, 0.838, -0.833, 0.836], SM_RD_Boulder_B: [-1.731, 0.903, -0.894, 1.513], SM_RD_Boulder_C: [-0.565, 1.522, -1.737, 0.951],
  SM_RD_SeaRock_A: [-1.201, 1.201, -1.108, 1.419], SM_RD_SeaRock_B: [-1.491, 1.429, -1.295, 2.479], SM_RD_SeaRock_C: [-1.85, 2.692, -2.989, 3.047],
}
// Base radius and column height before instance scaling (hcassets, pzassets_coast and trees_tall).
const trunks: Record<string, number[]> = {
  SM_RD_Pine_A: [0.36, 7.7], SM_RD_Pine_B: [0.36, 5.95], SM_RD_Pine_C: [0.36, 9.8],
  SM_RD_Blossom_A: [0.33, 2.59], SM_RD_Blossom_B: [0.27, 2.05], SM_RD_Blossom_C: [0.408, 3.13],
  SM_Tree2_A: [1.032, 13.5], SM_Tree2_B: [0.936, 15.39], SM_Tree2_C: [0.576, 8.91], SM_Tree2_D: [0.324, 5.67],
}
const inside = (p: Solid, x: number, y: number, r: number) => {
  const dx = x - p.x, dy = y - p.y
  if (p.tree >= 0) return dx * dx + dy * dy < (p.a + r) ** 2
  const a = Math.max(0, Math.abs(dx * p.c + dy * p.s) - p.a), b = Math.max(0, Math.abs(dy * p.c - dx * p.s) - p.b)
  return a * a + b * b <= r * r
}
export const stepHeight = (u: Unit) => u.fly ? 0.95 : u.on ? 0.7 : 0.58
export const bodyRadius = (u: Unit) => u.on || u.fly ? 0.73 : Math.min(0.48, u.r.r)
export class Solids {
  private readonly w: World
  private readonly bins = new Map<number, Solid[]>()
  /** cells marked solid only for field routing, where a player can clear the actual rock or cart */
  readonly cells = new Map<number, number>()
  constructor(w: World) {
    this.w = w
    for (const q of w.works.rocks) for (const k of q.cells) this.cells.set(k, (this.cells.get(k) ?? 0) + 1)
    w.map.meta.props.forEach(({ m, p: [x, y, z], y: yaw, s: scale }, i) => {
      const c = cos(yaw * Math.PI / 180), s = sin(yaw * Math.PI / 180), portal = m === 'SM_RD_MinePortal'
      const box = (a: number, b: number, low: number, width: number, depth: number, h: number, mask = PAWN) =>
        this.add({ x: x + scale * (c * a - s * b), y: y + scale * (s * a + c * b), c, s, a: width * scale / 2, b: depth * scale / 2, low: z + scale * low, high: z + scale * (low + h), mask, tree: -1, prop: i, portal })
      // Sloping timbers keep their rectangular section. The larger hidden rail stops pawns.
      const beam = (x0: number, y0: number, z0: number, x1: number, y1: number, z1: number, width: number, depth: number) => {
        const a = (x0 + x1) / 2, b = (y0 + y1) / 2, dx = x1 - x0, dy = y1 - y0, dz = z1 - z0, plan = hyp(dx, dy), length = hyp(plan, dz)
        const tilt = { c: plan / length, s: dz / length, half: length * scale / 2, depth: depth * scale / 2 }
        const mid = z + (z0 + z1) * scale / 2, h = Math.abs(tilt.s) * tilt.half + tilt.c * tilt.depth
        this.add({ x: x + scale * (c * a - s * b), y: y + scale * (s * a + c * b), c: (c * dx - s * dy) / plan, s: (s * dx + c * dy) / plan,
          a: tilt.c * tilt.half + Math.abs(tilt.s) * tilt.depth, b: width * scale / 2, low: mid - h, high: mid + h, mask: RAY, tree: -1, prop: i, portal, tilt })
      }
      const bounds = stones[m]
      if (bounds) {
        const [a, b, d, e] = bounds, k = m.includes('SeaRock') ? 0.8 : 1
        box((a + b) / 2, (d + e) / 2, 0, (b - a) * k, (e - d) * k, 1.6)
      } else if (m.startsWith('SM_RD_Crate_')) box(0, 0, 0, 0.78, 0.78, 0.62)
      else if (m === 'SM_RD_Barrel') box(0, 0, 0, 0.66, 0.66, 0.95)
      else if (m === 'SM_RD_Planks') box(0, 0, 0, 2.9, 1.15, 0.5)
      else if (m === 'SM_RD_GoldCart') {
        box(0, 0, 0, 1.9, 1.35, 1)
        w.nav.rect(x, y, 1.4 * scale, 0.7 * scale, yaw * Math.PI / 180, (k) => this.cells.set(k, (this.cells.get(k) ?? 0) + 1))
      } else if (portal) {
        for (let j = 0; j < 3; j++) {
          const a = 0.44 - 0.05 * j
          for (const side of [-1, 1]) box(side * (1.65 + a / 2), 2.2 * j, 0, a, a, 2.9, BOTH)
          box(0, 2.2 * j, 2.7, 3.8 + 2 * a, a + 0.06, 0.5, BOTH)
        }
        box(0, -0.02, 3.21, 4.28, 0.42, 0.34, BOTH)
        // Knee braces, the lagging between frames and the back of the tunnel (rdassets).
        for (const side of [-1, 1]) {
          beam(side * 1.65, -0.02, 1.95, side * 0.85, -0.02, 2.72, 0.24, 0.24)
          for (let i = 0; i < 8; i++) box(side * (1.6 - i * 0.1), -0.02, 1.87 + 0.09625 * i, 0.23, 0.24, 0.3)
          for (let j = 0; j < 3; j++) box(side * 1.72, 2.2, 0.3 + 0.85 * j, 0.06, 4.6, 0.3, BOTH)
        }
        for (let j = -4; j <= 4; j++) box(3.7 * j / 9, 2.2, 2.715, 3.7 / 9 - 0.02, 4.7, 0.06, BOTH)
        box(0, 5.95, -0.2, 3.9, 0.1, 3.1, BOTH)
      } else if (m === 'SM_RD_LongBridge' || m === 'SM_RD_PlankBridge') {
        const long = m === 'SM_RD_LongBridge', L = long ? 53 : 12.5, rail = long ? 1.1 : 0.95, y = long ? 2 : 1.6
        box(0, 0, -0.09, L, 2 * y - 0.1, 0.09, RAY)
        const spans = [-22, -12.5, 9.5, 18.8]
        if (long) {
          for (let a = 1.1 - L / 2; a < L / 2 - 0.5; a += 2.2) box(a, 0, -0.6, 0.2, 4.2, 0.16, RAY)
          for (let i = 0; i <= 12; i++) box(-22 + 3.4 * i, 0, -2.28, 0.14, 3.2, 0.16, RAY)
          for (const a of [-12.5, 9.5]) {
            box(a, 0, -14, 5.2, 7, 5.4, BOTH)
            box(a, 0, -8.64, 5.6, 7.4, 0.28, BOTH)
            for (const side of [-1, 1]) box(a + side * 1.3, 0, -0.79, 0.3, 3.8, 0.34, RAY)
          }
        } else for (const a of [-5.05, -1.9, 1.9, 5.05]) box(a, 0, -0.77, 0.3, 3, 0.34, RAY)
        for (const sign of [-1, 1]) {
          const b = sign * y
          box(0, b, 0, L, 0.3, rail)
          box(0, b, -0.01, L, 0.2, 0.16, RAY)
          box(0, b, rail - 0.12, L - 0.6, 0.1, 0.12, RAY)
          box(0, b, rail * (long ? 0.55 : 0.5) - 0.05, L - 0.6, 0.08, 0.1, RAY)
          for (let a = -L / 2 + 0.3, j = 0; a < L / 2 - 0.2; a += 2.2, j++) {
            box(a, b, 0, 0.16, 0.16, rail + 0.04, RAY)
            if (long && j % 3 === 1) {
              const end = Math.min(a + 2.2, L / 2 - 0.3)
              beam(a, b, 0.2, end, b, rail - 0.16, 0.06, 0.08)
              beam(a, b, rail - 0.16, end, b, 0.2, 0.06, 0.08)
            }
          }
          box(L / 2 - 0.3, b, 0, 0.16, 0.16, rail + 0.04, RAY)
          const v = b - sign * 0.55
          box(0, v, long ? -0.45 : -0.43, L, long ? 0.32 : 0.3, long ? 0.36 : 0.34, RAY)
          if (long) {
            box(26 * sign, 0, 3.4, 0.26, 5, 0.3, BOTH)
            for (const side of [-1, 1]) {
              box(26 * sign, 2.22 * side, -0.05, 0.3, 0.3, 3.9, BOTH)
              box(26 * sign, 2.22 * side, 3.83, 0.42, 0.42, 0.14, BOTH)
              beam(26 * sign, 2.22 * side, 2.5, 26 * sign, 1.32 * side, 3.4, 0.14, 0.12)
            }
            // Wall, lower chord, posts and diagonals of the three truss spans.
            const rim = sign < 0 ? -22.6 : 19.4
            box(rim + sign * 1.2, 0, -9.5, 3.6, 12.6, 9, BOTH)
            box(rim + sign * 1.1, 0, -0.63, 4, 13, 0.26, BOTH)
            box(-1.6, v, -2.33, 40.8, 0.24, 0.26, RAY)
            for (let j = 1; j < spans.length; j++) {
              const a = spans[j - 1], len = spans[j] - a, n = Math.round(len / 3.4)
              for (let k = 0; k <= n; k++) {
                const x0 = a + k * len / n, x1 = x0 + len / n, cross = v - sign * 0.05
                box(x0, v, -2.2, 0.18, 0.16, 1.75, RAY)
                if (k < n) beam(x0, cross, k < n / 2 ? -0.5 : -2.1, x1, cross, k < n / 2 ? -2.1 : -0.5, 0.16, 0.12)
              }
            }
            for (const a of [-12.5, 9.5]) for (const side of [-1, 1]) {
              box(a + side * 1.4, sign * 1.75, -8.6, 0.36, 0.36, 8.15)
              beam(a + side * 1.3, v, -0.45, a + side * 1.55, v + sign * 0.693, -8.6, 0.36, 0.36)
              for (const [reach, zf] of [[4.6, -5.6], [7.6, -6.8]]) {
                const end = a + side * (1.3 + reach)
                if (end > -21.6 && end < 18.4) beam(a + side * 1.4, v + sign * 0.085 * (-0.45 - zf), zf, end, v, -2.25, 0.24, 0.2)
              }
            }
          } else for (const a of [-5.05, -1.9, 1.9, 5.05]) {
            const drop = Math.abs(a) < 2 ? 3.2 : 2.2
            box(a, sign * 1.1, -0.43 - drop, 0.34, 0.34, drop)
            beam(a, v, -0.43, a, v + sign * 0.07 * drop, -0.43 - drop, 0.34, 0.34)
          }
        }
      }
    })
    // Scenery collects live trees in scatter order. Isolated test worlds can supply their own trunks.
    const kinds = w.treeUp.length ? w.map.meta.scatter.flatMap((k) => trunks[k.mesh] ? Array<number[]>(k.count).fill(trunks[k.mesh]) : []) : []
    for (let i = 0; i < w.treeUp.length; i++) {
      const x = w.trees[i * 3], y = w.trees[i * 3 + 1], radius = w.trees[i * 3 + 2], low = w.map.ground(x, y)
      const t = kinds.length === w.treeUp.length ? kinds[i] : null, a = t ? t[0] * radius / 0.6 : Math.min(0.5, radius)
      const high = low + (t ? t[1] * radius / 0.6 : (w.crowns[2 * i] ?? 8) * 0.7)
      this.add({ x, y, a, b: a, c: 1, s: 0, low, high, mask: BOTH, tree: i, prop: -1, portal: false })
    }
  }
  remove(cells: number[]) { for (const q of cells) { const n = (this.cells.get(q) ?? 1) - 1; if (n) this.cells.set(q, n); else this.cells.delete(q) } }
  private add(p: Solid) {
    const dx = Math.abs(p.c) * p.a + Math.abs(p.s) * p.b + 1, dy = Math.abs(p.s) * p.a + Math.abs(p.c) * p.b + 1
    for (let j = Math.floor((p.y - dy) / G); j <= Math.floor((p.y + dy) / G); j++) for (let i = Math.floor((p.x - dx) / G); i <= Math.floor((p.x + dx) / G); i++) {
      const k = j * 4096 + i, b = this.bins.get(k)
      if (b) b.push(p); else this.bins.set(k, [p])
    }
  }
  private at(x: number, y: number) { return this.bins.get(Math.floor(y / G) * 4096 + Math.floor(x / G)) }
  private up(p: Solid) { return p.tree >= 0 ? this.w.treeUp[p.tree] : !this.w.works.gone.includes(p.prop) }
  /** the highest supporting surface and the first underside above it */
  above(x: number, y: number, feet: number, r: number, spy = false) {
    let top = -1e6, lid = 1e6
    const bin = this.at(x, y)
    if (bin) for (const p of bin) if ((p.mask & PAWN) && !(spy && p.tree >= 0) && inside(p, x, y, r) && this.up(p)) {
      if (p.high <= feet + 0.001) top = Math.max(top, p.high)
      else if (p.low > feet) lid = Math.min(lid, p.low)
    }
    return { top, lid }
  }
  /** A short horizontal capsule sweep, allowing one already touching a side to move away from it. */
  blocked(x: number, y: number, X: number, Y: number, z: number, r: number, step = 0, height = 1.9) {
    const dx = X - x, dy = Y - y, n = Math.max(1, Math.ceil(hyp(dx, dy) / 0.22))
    for (let i = 1; i <= n; i++) {
      const a = x + dx * i / n, b = y + dy * i / n, bin = this.at(a, b)
      if (!bin) continue
      for (const p of bin) if ((p.mask & PAWN) && p.low < z + height && p.high > z + step + 0.001 && inside(p, a, b, r) && this.up(p)) {
        if ((dx || dy) && inside(p, x, y, r) && (x - p.x) * dx + (y - p.y) * dy >= 0) continue
        return true
      }
    }
    return false
  }
  /** Segment vs the thin timbers. A visibility sample every 30 cm would miss a rail or plank. */
  first(x: number, y: number, z: number, dx: number, dy: number, dz: number, skipInside = false) {
    const n = Math.max(1, Math.ceil(hyp(dx, dy) / 1.8))
    let last: Solid[] | undefined, hit: Solid | null = null, t = 2
    for (let i = 0; i < n; i++) {
      const f = (i + 0.5) / n, bin = this.at(x + dx * f, y + dy * f)
      if (!bin || bin === last) continue
      last = bin
      for (const p of bin) {
        if (!(p.mask & RAY) || z + Math.max(0, dz) < p.low || z + Math.min(0, dz) > p.high || !this.up(p)) continue
        const a = x - p.x, b = y - p.y
        let lo = 0, hi = 1
        if (dz) { const u = (p.low - z) / dz, v = (p.high - z) / dz; lo = Math.max(lo, Math.min(u, v)); hi = Math.min(hi, Math.max(u, v)) }
        if (p.tree >= 0) {
          const l = dx * dx + dy * dy, h = a * dx + b * dy, d = a * a + b * b - p.a * p.a, k = h * h - l * d
          if (k < 0 || (!l && d > 0)) continue
          if (l) { const r = Math.sqrt(k); lo = Math.max(lo, (-h - r) / l); hi = Math.min(hi, (-h + r) / l) }
        } else for (let j = 0; j < (p.tilt ? 3 : 2); j++) {
          let u = j === 1 ? b * p.c - a * p.s : a * p.c + b * p.s, v = j === 1 ? dy * p.c - dx * p.s : dx * p.c + dy * p.s, r = j ? p.b : p.a
          if (p.tilt && j !== 1) {
            const t = p.tilt, c = j ? -t.s : t.c, s = j ? t.c : t.s
            u = u * c + (z - (p.low + p.high) / 2) * s; v = v * c + dz * s; r = j ? t.depth : t.half
          }
          if (!v) { if (Math.abs(u) > r) hi = -1; continue }
          const d = (-r - u) / v, e = (r - u) / v
          lo = Math.max(lo, Math.min(d, e)); hi = Math.min(hi, Math.max(d, e))
        }
        if (lo <= hi && lo < t && !(skipInside && lo === 0)) { hit = p; t = lo }
      }
    }
    return hit && { t, hit }
  }
  ray(x: number, y: number, z: number, r = 0) {
    const bin = this.at(x, y)
    if (bin) for (const p of bin) if ((p.mask & RAY) && z >= p.low - r && z <= p.high + r && inside(p, x, y, r) && this.up(p)) {
      if (p.tilt) {
        const t = p.tilt, a = (x - p.x) * p.c + (y - p.y) * p.s, h = z - (p.low + p.high) / 2
        if (Math.abs(a * t.c + h * t.s) > t.half + r || Math.abs(h * t.c - a * t.s) > t.depth + r) continue
      }
      return p
    }
    return null
  }
}
