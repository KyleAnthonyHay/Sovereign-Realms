// The map as data: heights, water, layout. The plan's own axes: x east, y north, z up, in metres. No DOM, no three.
import { cos, sin } from './det.ts'
export type P3 = [number, number, number]
export interface Prop { m: string; p: P3; y: number; s: number; t: number }
export interface Mine { key: string; p: P3; yaw: number; team: number }
export interface MapMeta {
  key: string; name: string; cell: number; half: number; n: number; zmin: number; top: number; sun: [number, number]
  teams: { castle: P3; yaw: number; start: P3; rally: P3; buildings: { m: string; p: P3; y: number }[] }[]
  marks: { tag: string; p: P3 }[]
  mines: Mine[]
  bridges: Record<string, { a: [number, number]; b: [number, number]; z: number }>
  ports: { team: number; quay: number[]; dock: [number, number]; yaw: number; ship: P3 }[]
  rivers: Record<string, [number, number, number, number][]>
  /** the harbours' slips and the decks of their piers (tools/harbours.mjs) */
  harbours?: { team: number; dock: [number, number]; out: [number, number]; decks: [number, number, number, number, number, number][]; slips: SlipMark[] }[]
  falls: { lip: P3; height: number }
  buildable: { name: string; team: number | null; z: number; centre: [number, number]; radii: [number, number] }[]
  props: Prop[]; petals: Prop[]; scatter: { mesh: string; count: number; offset: number }[]
}
export interface SlipMark { head: [number, number]; out: [number, number]; hw: number; len: number; land: [number, number] }
export interface Deck { x: number; y: number; cos: number; sin: number; hl: number; hw: number; z: number; sag: number; pier?: boolean }

const undelta = (b: Uint8Array, n: number) => {
  const out = new Uint16Array(n * n), k = n * n
  for (let j = 0; j < n; j++) { let v = 0; for (let i = 0; i < n; i++) { const o = j * n + i; v = (v + b[o] + (b[k + o] << 8)) & 0xffff; out[o] = v } }
  return out
}

export class GameMap {
  readonly meta: MapMeta
  readonly n: number
  readonly half: number
  readonly cell: number
  /** ground height of each half-metre cell, row 0 = south */
  readonly h: Float32Array
  /** water level of each cell, -100 where dry */
  readonly w: Float32Array
  readonly decks: Deck[] = []

  constructor(meta: MapMeta, height: Uint8Array, water: Uint8Array) {
    this.meta = meta
    const n = (this.n = meta.n)
    this.half = meta.half; this.cell = meta.cell
    const H = undelta(height, n), W = undelta(water, n)
    this.h = new Float32Array(n * n); this.w = new Float32Array(n * n)
    for (let k = 0; k < n * n; k++) { this.h[k] = H[k] / 8 + meta.zmin; this.w[k] = W[k] ? (W[k] - 1) / 8 + meta.zmin : -100 }
    for (const p of meta.props) {
      const long = p.m === 'SM_RD_LongBridge'
      if (!long && p.m !== 'SM_RD_PlankBridge') continue
      const a = (p.y * Math.PI) / 180
      this.decks.push({ x: p.p[0], y: p.p[1], cos: cos(a), sin: sin(a), hl: (long ? 26.5 : 6.25) * p.s, hw: (long ? 2.4 : 1.45) * p.s, z: p.p[2] + (long ? 0 : -0.05), sag: 0 })
    }
    for (const h of meta.harbours ?? []) for (const [x, y, yaw, hl, hw, z] of h.decks) { const a = (yaw * Math.PI) / 180; this.decks.push({ x, y, cos: cos(a), sin: sin(a), hl, hw, z, sag: 0, pier: true }) }
  }

  idx(x: number, y: number) {
    const n = this.n
    const i = Math.min(n - 1, Math.max(0, Math.floor((x + this.half) * 2))), j = Math.min(n - 1, Math.max(0, Math.floor((y + this.half) * 2)))
    return j * n + i
  }
  /** the cell's own height */
  raw(x: number, y: number) { return this.h[this.idx(x, y)] }
  water(x: number, y: number) { return this.w[this.idx(x, y)] }
  /** the ground as it is drawn: blended between cells except over a cliff's brink */
  ground(x: number, y: number) {
    const n = this.n, u = (x + this.half) * 2 - 0.5, v = (y + this.half) * 2 - 0.5
    const i = Math.min(n - 2, Math.max(0, Math.floor(u))), j = Math.min(n - 2, Math.max(0, Math.floor(v)))
    const a = Math.min(1, Math.max(0, u - i)), b = Math.min(1, Math.max(0, v - j)), o = j * n + i, h = this.h
    const own = h[(b > 0.5 ? n : 0) + (a > 0.5 ? 1 : 0) + o]
    const c = (z: number) => (Math.abs(z - own) > 0.8 ? own : z)
    return (c(h[o]) * (1 - a) + c(h[o + 1]) * a) * (1 - b) + (c(h[o + n]) * (1 - a) + c(h[o + n + 1]) * a) * b
  }
  /** the bridge deck over a point, or null */
  deck(x: number, y: number): number | null {
    for (const d of this.decks) {
      const dx = x - d.x, dy = y - d.y, u = dx * d.cos + dy * d.sin, v = -dx * d.sin + dy * d.cos
      const m = d.pier ? 0.35 : 0                              // (a cell of the walk's grid may reach a little over a pier's edge)
      if (Math.abs(u) <= d.hl + m && Math.abs(v) <= d.hw + m) return d.z
    }
    return null
  }
  /** where feet stand: a bridge's deck, or the ground */
  stand(x: number, y: number) {
    const g = this.ground(x, y), d = this.deck(x, y)
    return d === null ? g : Math.max(g, d)
  }
}
