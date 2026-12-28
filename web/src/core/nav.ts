// Where a troop can walk: a one-metre grid whose cells know which neighbours they step to, and fields of distances to a goal.
import { cos, hyp, sin, sq } from './det.ts'
import type { GameMap } from './map.ts'

/** E, N, W, S, NE, NW, SW, SE */
export const DX = [1, 0, -1, 0, 1, -1, -1, 1], DY = [0, 1, 0, -1, 1, 1, -1, -1]
export const FAR = 65535
const STEP = 0.62, WADE = 1.1
/** ledges up to this high are jumped by men on foot; what a jump up and a step down cost, in tenths of a metre */
export const HOP = 1.02
const HOP_UP = 40, HOP_DOWN = 20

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
  /** bit d (E, N, W, S) = a ledge to that neighbour that men jump up or step off; bit d + 4 = the neighbour is the higher */
  readonly hop: Uint8Array
  /** by region: the wider ground it belongs to for those who jump; and how many cells it has */
  foot = new Uint16Array(1)
  size = new Uint32Array(1)

  constructor(n: number, half: number, data?: { open: Uint8Array; conn: Uint8Array; slow: Uint8Array; solid: Uint8Array; region: Uint16Array; hop?: Uint8Array }) {
    this.n = n; this.half = half
    this.open = data?.open ?? new Uint8Array(n * n); this.conn = data?.conn ?? new Uint8Array(n * n); this.slow = data?.slow ?? new Uint8Array(n * n)
    this.solid = data?.solid ?? new Uint8Array(n * n); this.region = data?.region ?? new Uint16Array(n * n)
    this.hop = data?.hop ?? new Uint8Array(n * n)
  }

  static build(map: GameMap) {
    const n = map.n >> 1, g = new NavGrid(n, map.half), m = map.n, h = map.h
    const deck = new Float32Array(n * n).fill(-100)
    for (const d of map.decks) {
      const r = Math.ceil(Math.max(d.hl, d.hw) + 2)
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
    // a ledge: too high for a step, low enough for a jump (never by a bridge's or a pier's deck)
    const ledge = (k: number, q: number, o1: number, o2: number, t: number, d: number) => {
      if (!g.open[k] || !g.open[q] || deck[k] > -99 || deck[q] > -99) return
      const a = h[o1 + t] - h[o1], b = h[o2 + t] - h[o2]
      if (Math.abs(a) > HOP || Math.abs(b) > HOP || a * b < 0) return
      g.hop[k] |= (1 << d) | (a + b > 0 ? 16 << d : 0); g.hop[q] |= (4 << d) | (a + b > 0 ? 0 : 64 << d)
    }
    for (let j = 0; j < n - 1; j++) for (let i = 0; i < n - 1; i++) {
      const k = j * n + i, o = (j * 2) * m + i * 2
      if (crosses(k, k + 1, o + 1, o + 1 + m, 0, 1)) { g.conn[k] |= 1; g.conn[k + 1] |= 4 } else ledge(k, k + 1, o + 1, o + 1 + m, 1, 0)
      if (crosses(k, k + n, o + m, o + m + 1, 0, m)) { g.conn[k] |= 2; g.conn[k + n] |= 8 } else ledge(k, k + n, o + m, o + m + 1, m, 1)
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
    // the regions that a jump joins
    const to = new Int32Array(id + 1).map((_, i) => i), root = (a: number) => { while (to[a] !== a) a = to[a] = to[to[a]]; return a }
    this.size = new Uint32Array(id + 1)
    for (let k = 0; k < n * n; k++) { this.size[region[k]]++; const p = this.hop[k]; for (let d = 0; d < 2; d++) if (p & (1 << d)) { const a = root(region[k]), b = root(region[k + (d ? n : 1)]); if (a !== b) to[Math.max(a, b)] = Math.min(a, b) } }
    this.foot = Uint16Array.from(to, (_, i) => root(i))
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
  /** the ledge between k and its neighbour q: 1 up, -1 down, 0 none */
  ledge(k: number, q: number) {
    const d = q - k, b = d === 1 ? 0 : d === this.n ? 1 : d === -1 ? 2 : d === -this.n ? 3 : -1
    return b < 0 || !(this.hop[k] & (1 << b)) || this.solid[q] ? 0 : this.hop[k] & (16 << b) ? 1 : -1
  }
  /** is q a neighbour of k that can be stepped to */
  steps(k: number, q: number) {
    if (this.solid[q] && !this.solid[k]) return false
    const n = this.n, d = q - k
    const b = d === 1 ? 0 : d === n ? 1 : d === -1 ? 2 : d === -n ? 3 : d === n + 1 ? 4 : d === n - 1 ? 5 : d === -n - 1 ? 6 : d === -n + 1 ? 7 : -1
    return b >= 0 && (this.conn[k] & (1 << b)) !== 0
  }
}

// Reusable typed-array Dial's buckets for zero-allocation distance fields (deterministic).
const RING = 512, RM = RING - 1
const grow = (B: Int32Array<ArrayBuffer>[], bi: number): Int32Array<ArrayBuffer> => { const next = new Int32Array(B[bi].length * 2); next.set(B[bi]); return (B[bi] = next) }
/** one such search under way: a whole map takes some ten milliseconds, so it is done a piece in each step (run) */
export class Dial {
  readonly buckets = Array.from({ length: RING }, () => new Int32Array(1024))
  readonly lens = new Int32Array(RING)
  dist = new Uint16Array(0)
  /** cells nearer than this are settled */
  D = 0; live = 0; hops = false; stop = 0
  /** cells looked at in the last run */
  ran = 0
  begin(g: NavGrid, goals: ArrayLike<number>, hops = false, most = FAR - RING, reuse?: Uint16Array<ArrayBuffer>) {
    this.dist = (reuse?.length === g.n * g.n ? reuse : new Uint16Array(g.n * g.n)).fill(FAR); this.lens.fill(0); this.D = this.live = 0; this.hops = hops; this.stop = Math.min(most, FAR - RING)
    const { buckets, lens, dist } = this
    for (let i = 0; i < goals.length; i++) { const k = goals[i]; if (!dist[k]) continue; dist[k] = 0; let b0 = buckets[0]; const l0 = lens[0]; if (l0 === b0.length) b0 = grow(buckets, 0); b0[l0] = k; lens[0] = l0 + 1; this.live++ }
  }

  /** goes on for about so many cells; true: it is done */
  run(g: NavGrid, cells = 1e9): boolean {
    const { n, conn, slow, solid, hop } = g, { buckets, lens, dist, hops, stop } = this, s1 = n, s3 = -n, s4 = n + 1, s5 = n - 1, s6 = -n - 1, s7 = -n + 1
    let live = this.live, D = this.D
    const all = cells
    for (; live > 0 && D < stop && cells > 0; D++) {
      const bi = D & RM
      if (!lens[bi]) continue
      let i = 0
      while (i < lens[bi]) {
        const k = buckets[bi][i++]
        live--
        if (dist[k] !== D) continue
        const c = conn[k]
        if (hops && hop[k]) {
          // (the way goes from q to k: up if q is the lower)
          const p = hop[k]
          for (let d = 0; d < 4; d++) if (p & (1 << d)) {
            const q = k + (d === 0 ? 1 : d === 1 ? s1 : d === 2 ? -1 : s3)
            if (solid[q]) continue
            const nd = D + 10 + slow[q] + (p & (16 << d) ? HOP_DOWN : HOP_UP)
            if (nd < dist[q]) { dist[q] = nd; const r = nd & RM; let br = buckets[r]; const lr = lens[r]; if (lr === br.length) br = grow(buckets, r); br[lr] = q; lens[r] = lr + 1; live++ }
          }
        }
        if (!c) continue
        const d10 = D + 10, d14 = D + 14
        const q0 = k + 1, q1 = k + s1, q2 = k - 1, q3 = k + s3
        if (c === 255) {
          const e0 = !solid[q0], e1 = !solid[q1], e2 = !solid[q2], e3 = !solid[q3]
          if (e0 && dist[q0] > d10) { const nd = d10 + slow[q0]; if (nd < dist[q0]) { dist[q0] = nd; const r = nd & RM; let br = buckets[r]; const lr = lens[r]; if (lr === br.length) br = grow(buckets, r); br[lr] = q0; lens[r] = lr + 1; live++ } }
          if (e1 && dist[q1] > d10) { const nd = d10 + slow[q1]; if (nd < dist[q1]) { dist[q1] = nd; const r = nd & RM; let br = buckets[r]; const lr = lens[r]; if (lr === br.length) br = grow(buckets, r); br[lr] = q1; lens[r] = lr + 1; live++ } }
          if (e2 && dist[q2] > d10) { const nd = d10 + slow[q2]; if (nd < dist[q2]) { dist[q2] = nd; const r = nd & RM; let br = buckets[r]; const lr = lens[r]; if (lr === br.length) br = grow(buckets, r); br[lr] = q2; lens[r] = lr + 1; live++ } }
          if (e3 && dist[q3] > d10) { const nd = d10 + slow[q3]; if (nd < dist[q3]) { dist[q3] = nd; const r = nd & RM; let br = buckets[r]; const lr = lens[r]; if (lr === br.length) br = grow(buckets, r); br[lr] = q3; lens[r] = lr + 1; live++ } }
          if (e0 && e1) { const q = k + s4; if (dist[q] > d14 && !solid[q]) { const nd = d14 + slow[q]; if (nd < dist[q]) { dist[q] = nd; const r = nd & RM; let br = buckets[r]; const lr = lens[r]; if (lr === br.length) br = grow(buckets, r); br[lr] = q; lens[r] = lr + 1; live++ } } }
          if (e1 && e2) { const q = k + s5; if (dist[q] > d14 && !solid[q]) { const nd = d14 + slow[q]; if (nd < dist[q]) { dist[q] = nd; const r = nd & RM; let br = buckets[r]; const lr = lens[r]; if (lr === br.length) br = grow(buckets, r); br[lr] = q; lens[r] = lr + 1; live++ } } }
          if (e2 && e3) { const q = k + s6; if (dist[q] > d14 && !solid[q]) { const nd = d14 + slow[q]; if (nd < dist[q]) { dist[q] = nd; const r = nd & RM; let br = buckets[r]; const lr = lens[r]; if (lr === br.length) br = grow(buckets, r); br[lr] = q; lens[r] = lr + 1; live++ } } }
          if (e3 && e0) { const q = k + s7; if (dist[q] > d14 && !solid[q]) { const nd = d14 + slow[q]; if (nd < dist[q]) { dist[q] = nd; const r = nd & RM; let br = buckets[r]; const lr = lens[r]; if (lr === br.length) br = grow(buckets, r); br[lr] = q; lens[r] = lr + 1; live++ } } }
        } else {
          const e0 = (c & 1) !== 0 && !solid[q0], e1 = (c & 2) !== 0 && !solid[q1], e2 = (c & 4) !== 0 && !solid[q2], e3 = (c & 8) !== 0 && !solid[q3]
          if (e0 && dist[q0] > d10) { const nd = d10 + slow[q0]; if (nd < dist[q0]) { dist[q0] = nd; const r = nd & RM; let br = buckets[r]; const lr = lens[r]; if (lr === br.length) br = grow(buckets, r); br[lr] = q0; lens[r] = lr + 1; live++ } }
          if (e1 && dist[q1] > d10) { const nd = d10 + slow[q1]; if (nd < dist[q1]) { dist[q1] = nd; const r = nd & RM; let br = buckets[r]; const lr = lens[r]; if (lr === br.length) br = grow(buckets, r); br[lr] = q1; lens[r] = lr + 1; live++ } }
          if (e2 && dist[q2] > d10) { const nd = d10 + slow[q2]; if (nd < dist[q2]) { dist[q2] = nd; const r = nd & RM; let br = buckets[r]; const lr = lens[r]; if (lr === br.length) br = grow(buckets, r); br[lr] = q2; lens[r] = lr + 1; live++ } }
          if (e3 && dist[q3] > d10) { const nd = d10 + slow[q3]; if (nd < dist[q3]) { dist[q3] = nd; const r = nd & RM; let br = buckets[r]; const lr = lens[r]; if (lr === br.length) br = grow(buckets, r); br[lr] = q3; lens[r] = lr + 1; live++ } }
          if (c > 15) {
            if ((c & 16) && e0 && e1) { const q = k + s4; if (dist[q] > d14 && !solid[q]) { const nd = d14 + slow[q]; if (nd < dist[q]) { dist[q] = nd; const r = nd & RM; let br = buckets[r]; const lr = lens[r]; if (lr === br.length) br = grow(buckets, r); br[lr] = q; lens[r] = lr + 1; live++ } } }
            if ((c & 32) && e1 && e2) { const q = k + s5; if (dist[q] > d14 && !solid[q]) { const nd = d14 + slow[q]; if (nd < dist[q]) { dist[q] = nd; const r = nd & RM; let br = buckets[r]; const lr = lens[r]; if (lr === br.length) br = grow(buckets, r); br[lr] = q; lens[r] = lr + 1; live++ } } }
            if ((c & 64) && e2 && e3) { const q = k + s6; if (dist[q] > d14 && !solid[q]) { const nd = d14 + slow[q]; if (nd < dist[q]) { dist[q] = nd; const r = nd & RM; let br = buckets[r]; const lr = lens[r]; if (lr === br.length) br = grow(buckets, r); br[lr] = q; lens[r] = lr + 1; live++ } } }
            if ((c & 128) && e3 && e0) { const q = k + s7; if (dist[q] > d14 && !solid[q]) { const nd = d14 + slow[q]; if (nd < dist[q]) { dist[q] = nd; const r = nd & RM; let br = buckets[r]; const lr = lens[r]; if (lr === br.length) br = grow(buckets, r); br[lr] = q; lens[r] = lr + 1; live++ } } }
          }
        }
      }
      cells -= lens[bi]; lens[bi] = 0
    }
    this.live = live; this.D = D; this.ran = all - cells
    return live <= 0 || D >= stop
  }
}
/** distances in tenths of a metre from every cell to the goals, over open ground (Dial's buckets); hops: for men on foot, who jump ledges; most: no farther than this */
export function distances(g: NavGrid, goals: ArrayLike<number>, hops = false, most = FAR - RING): Uint16Array { const d = new Dial(); d.begin(g, goals, hops, most); d.run(g); return d.dist }
