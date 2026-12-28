// The ground made up under a building's low side, after VLBuildPad.cpp: every half-metre column of its plot that lies under its
// floor is raised to it, and three rings round it step down a quarter of a metre each until they meet the land.
import { cos, sin } from '../core/det.ts'
import type { Building, World } from './world.ts'

export const PAD = { cell: 0.5, rings: 3, drop: 0.25, fill: 0.5 }
/** its raised columns: i, j (the map's own half-metre grid) and the height they are raised to, three numbers each */
export function padOf(w: World, b: Building): Float32Array {
  const m = w.map, n = m.n, H = m.half, h = w.half(b), c = cos(b.yaw), s = sin(b.yaw), q = Math.abs(s) > 0.5, R = (PAD.rings + 1) * PAD.cell, hw = (q ? h.hd : h.hw) + R, hd = (q ? h.hw : h.hd) + R, out: number[] = []
  const i0 = Math.max(1, Math.floor((b.cx - hw + H) * 2)), i1 = Math.min(n - 2, Math.floor((b.cx + hw + H) * 2)), j0 = Math.max(1, Math.floor((b.cy - hd + H) * 2)), j1 = Math.min(n - 2, Math.floor((b.cy + hd + H) * 2)), own = new Set(b.cells)
  const mid = (i: number) => (i + 0.5) / 2 - H
  // (what stands on the ground beside it is not buried: a rock, a cart, another house)
  const kept = (i: number, j: number) => { const k = w.nav.cell(mid(i), mid(j)); return w.nav.solid[k] > 0 && !own.has(k) }
  for (let j = j0; j <= j1; j++) for (let i = i0; i <= i1; i++) {
    const dx = mid(i) - b.cx, dy = mid(j) - b.cy, away = Math.max(0, Math.abs(dx * c + dy * s) - h.hw, Math.abs(-dx * s + dy * c) - h.hd), foot = away <= 0.255, ring = foot ? 0 : Math.ceil((away - 0.255) / PAD.cell)
    if (ring > PAD.rings) continue
    const g = m.h[j * n + i], top = b.z - PAD.drop * ring
    if (top <= g + 0.01 || m.w[j * n + i] > g + 0.05) continue
    if (!foot && (top - g > PAD.fill || kept(i - 1, j - 1) || kept(i + 1, j - 1) || kept(i - 1, j + 1) || kept(i + 1, j + 1))) continue
    out.push(i, j, top)
  }
  return new Float32Array(out)
}
/** all of them, and how high the ground stands where one lies */
export class Pads {
  private w: World
  readonly of = new Map<number, Float32Array>()
  readonly at = new Map<number, number>()
  /** raised with every change, for the view */
  version = 0
  constructor(w: World) { this.w = w }
  raise(b: Building) {
    if (b.kind === 'mine' || b.kind === 'castle') return
    const p = padOf(this.w, b), n = this.w.map.n
    if (!p.length) return
    this.of.set(b.id, p); this.version++
    for (let i = 0; i < p.length; i += 3) { const k = p[i + 1] * n + p[i]; this.at.set(k, Math.max(p[i + 2], this.at.get(k) ?? -1e9)) }
  }
  lower(b: Building) {
    if (!this.of.delete(b.id)) return
    this.version++; this.at.clear()
    const n = this.w.map.n
    for (const p of this.of.values()) for (let i = 0; i < p.length; i += 3) { const k = p[i + 1] * n + p[i]; this.at.set(k, Math.max(p[i + 2], this.at.get(k) ?? -1e9)) }
  }
  /** the land there, with what was made up on it */
  stand(x: number, y: number) { const g = this.w.map.stand(x, y); if (!this.at.size) return g; const t = this.at.get(this.w.map.idx(x, y)); return t === undefined || t < g ? g : t }
}
