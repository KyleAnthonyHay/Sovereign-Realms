// Where a troop can walk: a one-metre grid whose cells know which neighbours they step to, and fields of distances to a goal.
import { cos, hyp, sin, sq } from './det.ts'
import type { GameMap } from './map.ts'

/** E, N, W, S, NE, NW, SW, SE */
export const DX = [1, 0, -1, 0, 1, -1, -1, 1], DY = [0, 1, 0, -1, 1, 1, -1, -1]
export const FAR = 65535
const STEP = 0.62, WADE = 1.1

export class NavGrid {
  readonly n: number
  readonly half: number
  /** can a cell be stood on at all (terrain only) */
  readonly open: Uint8Array
  /** bit d = the step to neighbour d can be taken (terrain only) */
  readonly conn: Uint8Array
  /** extra cost (trees, wading) in tenths of a metre */
  readonly slow: Uint8Array
  /** how many things stand on the cell (buildings, portals) */
  readonly solid: Uint8Array
  /** walkable region of the cell, 0 = none (terrain only) */
  readonly region: Uint16Array

  constructor(n: number, half: number, data?: { open: Uint8Array; conn: Uint8Array; slow: Uint8Array; solid: Uint8Array; region: Uint16Array }) {
    this.n = n; this.half = half
    this.open = data?.open ?? new Uint8Array(n * n); this.conn = data?.conn ?? new Uint8Array(n * n); this.slow = data?.slow ?? new Uint8Array(n * n)
    this.solid = data?.solid ?? new Uint8Array(n * n); this.region = data?.region ?? new Uint16Array(n * n)
  }

  static build(map: GameMap) {
    const n = map.n >> 1, g = new NavGrid(n, map.half), m = map.n, h = map.h
    const deck = new Float32Array(n * n).fill(-100)
    for (const d of map.decks) {
      const r = Math.ceil(d.hl + 2)
      for (let y = -r; y <= r; y++) for (let x = -r; x <= r; x++) {
        const i = Math.floor(d.x + x + map.half), j = Math.floor(d.y + y + map.half), cx = i + 0.5 - map.half - d.x, cy = j + 0.5 - map.half - d.y
        const u = cx * d.cos + cy * d.sin, v = -cx * d.sin + cy * d.cos
        if (Math.abs(u) <= d.hl + 0.3 && Math.abs(v) <= d.hw - 0.1) deck[j * n + i] = d.z
      }
    }
    const lo = new Float32Array(n * n), hi = new Float32Array(n * n)
    for (let j = 0; j < n; j++) for (let i = 0; i < n; i++) {
      const o = (j * 2) * m + i * 2, k = j * n + i, a = h[o], b = h[o + 1], c = h[o + m], d = h[o + m + 1]
      lo[k] = Math.min(a, b, c, d); hi[k] = Math.max(a, b, c, d)
      const wet = Math.max(map.w[o], map.w[o + 1], map.w[o + m], map.w[o + m + 1]), depth = wet - lo[k]
      const inner = Math.max(Math.abs(a - b), Math.abs(c - d), Math.abs(a - c), Math.abs(b - d)) <= STEP
      if (deck[k] > -99 && deck[k] > hi[k] - 0.7) { g.open[k] = 1; continue }
      deck[k] = -100
      if (inner && depth <= WADE && i > 1 && j > 1 && i < n - 2 && j < n - 2) { g.open[k] = 1; if (depth > 0.15) g.slow[k] = 6 }
    }
    // a step from a to its east (dx) or north neighbour, by the half-metre cells either side of the border
    const crosses = (k: number, q: number, o1: number, o2: number, s: number, t: number) => {
      if (!g.open[k] || !g.open[q]) return false
      const dk = deck[k], dq = deck[q]
      if (dk > -99 && dq > -99) return true
      if (dk > -99) return Math.abs(dk - (lo[q] + hi[q]) / 2) < 1.15
      if (dq > -99) return Math.abs(dq - (lo[k] + hi[k]) / 2) < 1.15
      return Math.abs(h[o1] - h[o1 + t]) <= STEP && Math.abs(h[o2] - h[o2 + t]) <= STEP && s >= 0
    }
    for (let j = 0; j < n - 1; j++) for (let i = 0; i < n - 1; i++) {
      const k = j * n + i, o = (j * 2) * m + i * 2
      if (crosses(k, k + 1, o + 1, o + 1 + m, 0, 1)) { g.conn[k] |= 1; g.conn[k + 1] |= 4 }
      if (crosses(k, k + n, o + m, o + m + 1, 0, m)) { g.conn[k] |= 2; g.conn[k + n] |= 8 }
    }
    // a diagonal needs both ways round
    for (let j = 1; j < n - 1; j++) for (let i = 1; i < n - 1; i++) {
      const k = j * n + i, c = g.conn[k]
      for (let d = 0; d < 4; d++) {
        const e = (d + 1) & 3
        if (!(c & (1 << d)) || !(c & (1 << e))) continue
        const a = k + DX[d] + DY[d] * n, b = k + DX[e] + DY[e] * n
        if (g.conn[a] & (1 << e) && g.conn[b] & (1 << d)) g.conn[k] |= 1 << (4 + d)
      }
    }
    g.regions()
    return g
  }

  private regions() {
    const { n, region, conn, open } = this, stack = new Int32Array(n * n)
    let id = 0
    region.fill(0)
    for (let s = 0; s < n * n; s++) {
      if (!open[s] || region[s]) continue
      let top = 0; stack[top++] = s; region[s] = ++id
      while (top) { const k = stack[--top]; for (let d = 0; d < 4; d++) if (conn[k] & (1 << d)) { const q = k + DX[d] + DY[d] * n; if (!region[q]) { region[q] = id; stack[top++] = q } } }
    }
  }

  cell(x: number, y: number) {
    const n = this.n
    return Math.min(n - 1, Math.max(0, Math.floor(y + this.half))) * n + Math.min(n - 1, Math.max(0, Math.floor(x + this.half)))
  }
  cx(k: number) { return (k % this.n) + 0.5 - this.half }
  cy(k: number) { return Math.floor(k / this.n) + 0.5 - this.half }
  free(k: number) { return this.open[k] === 1 && this.solid[k] === 0 }

  /** calls f with every cell a turned rectangle covers (centre, half sizes, yaw in radians) */
  rect(x: number, y: number, hw: number, hd: number, yaw: number, f: (k: number) => void) {
    const c = cos(yaw), s = sin(yaw), r = Math.ceil(hyp(hw, hd)) + 1, n = this.n
    const i0 = Math.floor(x + this.half), j0 = Math.floor(y + this.half)
    for (let j = j0 - r; j <= j0 + r; j++) for (let i = i0 - r; i <= i0 + r; i++) {
      if (i < 0 || j < 0 || i >= n || j >= n) continue
      const dx = i + 0.5 - this.half - x, dy = j + 0.5 - this.half - y
      if (Math.abs(dx * c + dy * s) <= hw && Math.abs(-dx * s + dy * c) <= hd) f(j * n + i)
    }
  }

  /** the nearest free cell to a point, of one region if given */
  near(x: number, y: number, region = 0, max = 40): number {
    const n = this.n, i0 = Math.floor(x + this.half), j0 = Math.floor(y + this.half)
    for (let r = 0; r <= max; r++) {
      let best = -1, bd = 1e9
      for (let j = j0 - r; j <= j0 + r; j++) for (let i = i0 - r; i <= i0 + r; i++) {
        if (Math.max(Math.abs(i - i0), Math.abs(j - j0)) !== r || i < 0 || j < 0 || i >= n || j >= n) continue
        const k = j * n + i
        if (!this.free(k) || (region && this.region[k] !== region)) continue
        const d = sq((i - i0)) + sq((j - j0))
        if (d < bd) { bd = d; best = k }
      }
      if (best >= 0) return best
    }
    return -1
  }

  /** can one walk straight from a to b */
  clear(x0: number, y0: number, x1: number, y1: number) {
    const L = hyp(x1 - x0, y1 - y0), steps = Math.ceil(L / 0.45)
    let k = this.cell(x0, y0)
    for (let s = 1; s <= steps; s++) {
      const q = this.cell(x0 + ((x1 - x0) * s) / steps, y0 + ((y1 - y0) * s) / steps)
      if (q !== k) { if (!this.steps(k, q)) return false; k = q }
    }
    return true
  }
  /** is q a neighbour of k that can be stepped to */
  steps(k: number, q: number) {
    if (this.solid[q] && !this.solid[k]) return false
    const n = this.n, d = q - k
    const b = d === 1 ? 0 : d === n ? 1 : d === -1 ? 2 : d === -n ? 3 : d === n + 1 ? 4 : d === n - 1 ? 5 : d === -n - 1 ? 6 : d === -n + 1 ? 7 : -1
    return b >= 0 && (this.conn[k] & (1 << b)) !== 0
  }
}

/** distances in tenths of a metre from every cell to the goals, over open ground (Dial's buckets) */
export function distances(g: NavGrid, goals: ArrayLike<number>, until?: ArrayLike<number>): Uint16Array {
  const { n, conn, slow, solid } = g, N = n * n, dist = new Uint16Array(N).fill(FAR), RING = 64
  const ring: number[][] = Array.from({ length: RING }, () => [])
  let live = 0, left = until ? until.length : 0
  const wait = until ? new Set<number>() : null
  if (until && wait) { for (let i = 0; i < until.length; i++) wait.add(until[i]); left = wait.size }
  for (let i = 0; i < goals.length; i++) { const k = goals[i]; if (dist[k]) { dist[k] = 0; ring[0].push(k); live++ } }
  const step = [1, n, -1, -n, n + 1, n - 1, -n - 1, -n + 1], cost = [10, 10, 10, 10, 14, 14, 14, 14]
  let stop = FAR
  for (let D = 0; live > 0 && D < Math.min(FAR - 64, stop); D++) {
    const b = ring[D % RING]
    if (!b.length) continue
    for (let i = 0; i < b.length; i++) {
      const k = b[i]
      live--
      if (dist[k] !== D) continue
      if (wait && wait.delete(k) && --left === 0) stop = D + 300
      const c = conn[k]
      for (let d = 0; d < 8; d++) {
        if (!(c & (1 << d))) continue
        const q = k + step[d]
        if (solid[q]) continue
        if (d > 3 && (solid[k + step[d - 4]] || solid[k + step[(d - 3) & 3]])) continue
        const nd = D + cost[d] + slow[q]
        if (nd < dist[q]) { dist[q] = nd; ring[nd % RING].push(q); live++ }
      }
    }
    b.length = 0
  }
  return dist
}
