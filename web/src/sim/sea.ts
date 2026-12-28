// Where a hull floats: the sea in cells of 2.5 m, the ways across it, and the harbours' slips (after VLFleet.cpp).
import { hyp } from '../core/det.ts'
import type { GameMap } from '../core/map.ts'
import type { NavGrid } from '../core/nav.ts'

const S = 2.5
export interface Slip { id: number; team: number; hx: number; hy: number; ox: number; oy: number; hw: number; len: number; lx: number; ly: number }
export interface Pt { x: number; y: number }
let warmed = false
const FINGER = 1.625, STEM_GAP = 1.5, SIDE_GAP = 0.45, LONGEST = 24.875
export const mouthStem = (s: Slip) => Math.max(s.len, STEM_GAP + LONGEST) + 1

export class Sea {
  readonly n: number
  readonly half: number
  readonly water: Uint8Array
  readonly open: Uint8Array
  readonly deep: Uint8Array
  /** cells to the nearest that is no water */
  readonly room: Float32Array
  /** the sea a cell belongs to, 0 none */
  readonly sea: Uint16Array
  readonly slips: Slip[] = []
  private map: GameMap
  private nav: NavGrid
  private shores: ReadonlySet<number>
  private cost: Float32Array; private from: Int32Array; private mark: Int32Array; private run = 0
  constructor(map: GameMap, nav: NavGrid, shores: ReadonlySet<number>) {
    this.map = map; this.nav = nav; this.shores = shores
    const n = (this.n = Math.floor((map.half * 2) / S)), N = n * n
    this.half = map.half
    this.water = new Uint8Array(N); this.open = new Uint8Array(N); this.deep = new Uint8Array(N); this.room = new Float32Array(N); this.sea = new Uint16Array(N)
    this.cost = new Float32Array(N); this.from = new Int32Array(N); this.mark = new Int32Array(N); this.block = new Int32Array(N)
    for (const h of map.meta.harbours ?? []) for (const s of h.slips) this.slips.push({ id: this.slips.length, team: h.team, hx: s.head[0], hy: s.head[1], ox: s.out[0], oy: s.out[1], hw: s.hw, len: s.len, lx: s.land[0], ly: s.land[1] })
    for (let j = 0; j < n; j++) for (let i = 0; i < n; i++) {
      const x = this.cx(i), y = this.cx(j)
      this.water[j * n + i] = [[0, 0], [0.7, 0.7], [-0.7, 0.7], [0.7, -0.7], [-0.7, -0.7]].every(([a, b]) => this.wet(x + a, y + b, 1.125)) ? 1 : 0
    }
    // (the slips are for those who dock in them, not a way through)
    for (const s of this.slips) for (let k = 0; k < N; k++) { const dx = this.cx(k % n) - s.hx, dy = this.cx((k / n) | 0) - s.hy, a = dx * s.ox + dy * s.oy, c = Math.abs(-dx * s.oy + dy * s.ox); if (a > -2 && a < s.len + 4 && c < s.hw + 2 * FINGER) this.water[k] = 0 }
    for (let j = 1; j < n - 1; j++) for (let i = 1; i < n - 1; i++) { let all = 1; for (let b = -1; b <= 1; b++) for (let a = -1; a <= 1; a++) all &= this.water[(j + b) * n + i + a]; this.open[j * n + i] = all }
    for (let j = 2; j < n - 2; j++) for (let i = 2; i < n - 2; i++) { let all = this.open[j * n + i]; for (let b = -2; b <= 2; b++) for (let a = -2; a <= 2; a++) if (Math.abs(a) + Math.abs(b) < 4) all &= this.water[(j + b) * n + i + a]; this.deep[j * n + i] = all }
    const R = this.room, Q = 1.4142
    for (let k = 0; k < N; k++) R[k] = this.water[k] ? 1e6 : 0
    for (let j = 0; j < n; j++) for (let i = 0; i < n; i++) { const k = j * n + i; if (!R[k]) continue; let v = Math.min(i ? R[k - 1] + 1 : 40, j ? R[k - n] + 1 : 40, i && j ? R[k - n - 1] + Q : 40, i < n - 1 && j ? R[k - n + 1] + Q : 40); if (v < R[k]) R[k] = v }
    for (let j = n - 1; j >= 0; j--) for (let i = n - 1; i >= 0; i--) { const k = j * n + i; if (!R[k]) continue; const v = Math.min(i < n - 1 ? R[k + 1] + 1 : 40, j < n - 1 ? R[k + n] + 1 : 40, i < n - 1 && j < n - 1 ? R[k + n + 1] + Q : 40, i && j < n - 1 ? R[k + n - 1] + Q : 40); if (v < R[k]) R[k] = v }
    let id = 0
    const stack: number[] = []
    for (let s = 0; s < N; s++) {
      if (!this.open[s] || this.sea[s]) continue
      this.sea[s] = ++id; stack.push(s)
      while (stack.length) { const k = stack.pop()!; for (const q of [k + 1, k - 1, k + n, k - n]) if (this.open[q] && !this.sea[q]) { this.sea[q] = id; stack.push(q) } }
    }
  }
  /** the first long ways, worked out while the game loads (seldom run code is slow in a browser) */
  warm() {
    if (warmed) return
    const N = this.n * this.n, none = new Set<number>(); warmed = true
    let last = -1, m = 0
    for (let k = 211; k < N && m < 24; k += 1733) if (this.open[k]) { if (last >= 0 && this.sea[last] === this.sea[k]) { this.route(this.px(last), this.py(last), this.px(k), this.py(k), none); m++ } last = k }
  }
  cx(i: number) { return (i + 0.5) * S - this.half }
  cell(x: number, y: number) { const n = this.n, i = Math.floor((x + this.half) / S), j = Math.floor((y + this.half) / S); return i < 0 || j < 0 || i >= n || j >= n ? -1 : j * n + i }
  px(k: number) { return this.cx(k % this.n) }
  py(k: number) { return this.cx((k / this.n) | 0) }
  /** water deep enough for a keel, and nothing built over it */
  wet(x: number, y: number, draught: number) {
    const m = this.map
    if (Math.abs(x) > this.half - 1 || Math.abs(y) > this.half - 1) return false
    const k = m.idx(x, y), w = m.w[k]
    return w > -1 && w < 1 && m.h[k] < w - draught - 0.4 && m.deck(x, y) === null
  }
  isWater(x: number, y: number) { const k = this.cell(x, y); return k >= 0 && this.water[k] === 1 }
  isOpen(x: number, y: number) { const k = this.cell(x, y); return k >= 0 && this.open[k] === 1 }
  seaAt(x: number, y: number) { const k = this.cell(x, y); return k < 0 ? 0 : this.sea[k] }
  roomAt(x: number, y: number) { const k = this.cell(x, y); return k < 0 ? 0 : Math.max(0, (this.room[k] - 0.5) * S) }

  /** the nearest cell that passes, in rings round a point */
  private ring(x: number, y: number, rings: number, ok: (k: number) => boolean): number {
    const n = this.n, i0 = Math.floor((x + this.half) / S), j0 = Math.floor((y + this.half) / S)
    let best = -1, bd = 1e12
    for (let r = 0; r <= rings; r++) {
      if (best >= 0 && (r - 1) * S > Math.sqrt(bd)) break
      for (let j = j0 - r; j <= j0 + r; j++) for (let i = i0 - r; i <= i0 + r; i += Math.abs(j - j0) === r ? 1 : Math.max(1, 2 * r)) {
        if (i < 0 || j < 0 || i >= n || j >= n) continue
        const k = j * n + i, dx = this.cx(i) - x, dy = this.cx(j) - y, d = dx * dx + dy * dy
        if (d < bd && ok(k)) { bd = d; best = k }
      }
    }
    return best
  }
  openNear(x: number, y: number, rings: number, sea = 0) { return this.ring(x, y, rings, (k) => this.open[k] === 1 && (!sea || this.sea[k] === sea)) }
  /** the open water nearest to a point that can be sailed to from another */
  nearestOpen(fx: number, fy: number, x: number, y: number, reach: number): Pt | null {
    const a = this.openNear(fx, fy, 8)
    if (a < 0) return null
    if (this.isOpen(x, y) && this.seaAt(x, y) === this.sea[a]) return { x, y }
    const k = this.openNear(x, y, Math.ceil(reach / S), this.sea[a])
    return k < 0 ? null : { x: this.px(k), y: this.py(k) }
  }
  nearestDeep(x: number, y: number, reach: number): Pt | null { const k = this.ring(x, y, Math.ceil(reach / S), (q) => this.deep[q] === 1); return k < 0 ? null : { x: this.px(k), y: this.py(k) } }
  nearestLand(x: number, y: number, reach: number): Pt | null { const k = this.ring(x, y, Math.ceil(reach / S), (q) => this.water[q] === 0); return k < 0 ? null : { x: this.px(k), y: this.py(k) } }
  /** open water all the way */
  line(ax: number, ay: number, bx: number, by: number, room = 0) {
    const L = hyp(bx - ax, by - ay), m = Math.max(1, Math.ceil(L / (S * 0.4)))
    for (let i = 0; i <= m; i++) { const k = this.cell(ax + ((bx - ax) * i) / m, ay + ((by - ay) * i) / m); if (k < 0 || !this.open[k] || this.room[k] < room) return false }
    return true
  }
  /** where one can step ashore near a point (of a land with a Temple or a vein), and how high it lies */
  landing(x: number, y: number, reach: number): { x: number; y: number; z: number; d: number } | null {
    const n = this.nav, R = Math.ceil(reach) + 1, i0 = Math.floor(x + n.half), j0 = Math.floor(y + n.half)
    let best = -1, bd = reach * reach
    for (let j = Math.max(0, j0 - R); j <= Math.min(n.n - 1, j0 + R); j++) for (let i = Math.max(0, i0 - R); i <= Math.min(n.n - 1, i0 + R); i++) {
      const k = j * n.n + i, dx = i + 0.5 - n.half - x, dy = j + 0.5 - n.half - y, d = dx * dx + dy * dy
      if (d < bd && this.shores.has(n.region[k]) && !n.solid[k]) { bd = d; best = k }
    }
    if (best < 0) return null
    const X = n.cx(best), Y = n.cy(best)
    return { x: X, y: Y, z: this.map.stand(X, Y), d: Math.sqrt(bd) }
  }

  /** a way over open water, away from the shores where there is room; `taken` = cells other hulls lie on */
  route(ax: number, ay: number, bx: number, by: number, taken: Set<number>): Pt[] | null {
    const a = this.openNear(ax, ay, 8)
    if (a < 0) return null
    const b = this.openNear(bx, by, 4, this.sea[a])
    if (b < 0) return null
    const n = this.n
    const free = new Set(taken)
    for (let j = -3; j <= 3; j++) for (let i = -3; i <= 3; i++) free.delete(a + j * n + i)
    free.delete(b)
    const path = this.search(a, b, free) ?? (taken.size ? this.search(a, b, new Set()) : null)
    if (!path) return null
    // pulled straight, as far from the shore as the way itself keeps
    const out: Pt[] = []
    let i = 0
    while (i < path.length - 1) {
      let j = path.length - 1, keep = 1e9
      const far = Math.min(path.length - 1, i + 160)
      let good = i + 1
      for (j = i + 1; j <= far; j++) {
        keep = Math.min(keep, this.room[path[j]], 6)
        if (this.line(this.px(path[i]), this.py(path[i]), this.px(path[j]), this.py(path[j]), Math.min(keep, this.room[path[i]]) - 0.01) && !this.crosses(path[i], path[j], free)) good = j
        else if (j - good > 24) break
      }
      i = good
      out.push({ x: this.px(path[i]), y: this.py(path[i]) })
    }
    if (!out.length) out.push({ x: bx, y: by })
    if (this.isOpen(bx, by)) out[out.length - 1] = { x: bx, y: by }
    return out
  }
  private crosses(a: number, b: number, taken: Set<number>) {
    if (!taken.size) return false
    const ax = this.px(a), ay = this.py(a), bx = this.px(b), by = this.py(b), m = Math.ceil(hyp(bx - ax, by - ay) / 1)
    for (let i = 0; i <= m; i++) if (taken.has(this.cell(ax + ((bx - ax) * i) / m, ay + ((by - ay) * i) / m))) return true
    return false
  }
  // (the heap of [estimate, cell], kept from one search to the next: tens of thousands of cells for a way across the sea)
  private hk = new Int32Array(4096); private hv = new Float64Array(4096); private readonly block: Int32Array
  private search(a: number, b: number, taken: Set<number>): number[] | null {
    const n = this.n, { cost, from, mark, room, open, block } = this, run = ++this.run
    const bx = b % n, by = (b / n) | 0, closed = -run, D4 = [1, n, -1, -n], DD = [1 + n, -1 + n, -1 - n, 1 - n]
    for (const k of taken) if (k >= 0 && k < block.length) block[k] = run
    let hk = this.hk, hv = this.hv, N = 0
    const push = (v: number, k: number) => {
      if (N === hk.length) { const K = new Int32Array(N * 2), V = new Float64Array(N * 2); K.set(hk); V.set(hv); hk = this.hk = K; hv = this.hv = V }
      let i = N++
      while (i) { const p = (i - 1) >> 1; if (hv[p] < v || (hv[p] === v && hk[p] <= k)) break; hk[i] = hk[p]; hv[i] = hv[p]; i = p }
      hk[i] = k; hv[i] = v
    }
    const pop = () => {
      const top = hk[0], k = hk[--N], v = hv[N]
      if (N) { let i = 0; for (;;) { let c = 2 * i + 1; if (c >= N) break; if (c + 1 < N && (hv[c + 1] < hv[c] || (hv[c + 1] === hv[c] && hk[c + 1] < hk[c]))) c++; if (hv[c] > v || (hv[c] === v && hk[c] >= k)) break; hk[i] = hk[c]; hv[i] = hv[c]; i = c } hk[i] = k; hv[i] = v }
      return top
    }
    const h = (k: number) => { const j = (k / n) | 0, i = k - j * n, dx = i > bx ? i - bx : bx - i, dy = j > by ? j - by : by - j; return dx > dy ? dx + 0.4142 * dy : dy + 0.4142 * dx }
    cost[a] = 0; from[a] = -1; mark[a] = run; push(h(a), a)
    while (N) {
      const k = pop()
      if (mark[k] === closed) continue
      if (k === b) { const out: number[] = []; for (let q = k; q >= 0; q = from[q]) out.push(q); return out.reverse() }
      mark[k] = closed
      const at = cost[k]
      for (let d = 0; d < 8; d++) {
        const q = d < 4 ? k + D4[d] : k + DD[d - 4]
        if (!open[q] || mark[q] === closed || block[q] === run) continue
        if (d > 3 && (!open[k + D4[d === 4 || d === 7 ? 0 : 2]] || !open[k + D4[d < 6 ? 1 : 3]])) continue
        const r = 6 - room[q], near = r > 0 ? r / 4 : 0, c = at + (d > 3 ? 1.4142 : 1) * (1 + 3 * near * near)
        if (mark[q] === run && cost[q] <= c) continue
        cost[q] = c; from[q] = k; mark[q] = run; push(c + h(q), q)
      }
    }
    return null
  }

  /** where a hull lies in a slip: bow to the quay, against its finger; and where it lines up before it */
  berth(s: Slip, stemX: number, hb: number, mouth = false) {
    const along = (mouth ? mouthStem(s) : STEM_GAP) + stemX, side = Math.max(s.hw - hb - SIDE_GAP, 0)
    return { x: s.hx + s.ox * along + s.lx * side, y: s.hy + s.oy * along + s.ly * side }
  }
  slipAt(x: number, y: number, bx: number, by: number, stemX: number, sternX: number): Slip | null {
    for (const s of this.slips) { const dx = x - s.hx, dy = y - s.hy, a = dx * s.ox + dy * s.oy, c = Math.abs(-dx * s.oy + dy * s.ox); if (a > 0 && a < mouthStem(s) + Math.max(stemX, -sternX) - 0.5 && c < s.hw + 1 && Math.abs(bx * s.ox + by * s.oy) > 0.82) return s }
    return null
  }
  inSlipZone(x: number, y: number) {
    for (const s of this.slips) { const dx = x - s.hx, dy = y - s.hy, a = dx * s.ox + dy * s.oy; if (a > -1 && a < mouthStem(s) + 6 && Math.abs(-dx * s.oy + dy * s.ox) < s.hw + 4.25) return true }
    return false
  }
}
