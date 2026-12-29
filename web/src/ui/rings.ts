// How far a tower, the Temple or a Catapult Tower reaches over the land: from its walls (the Catapult Tower from its middle), farther
// downhill, as the battle itself counts. After AVLHUD::DrawRangeCircles, DrawPlacementReach and VLRangeOutline.h.
import { BUILDINGS, type BuildingKind } from '../core/rules.ts'
import type { World } from '../sim/world.ts'

export const REACH = 'rgba(255,140,46,.85)', FOES = 'rgba(255,77,64,.9)', NOT = 'rgba(255,77,64,.8)', SIGHT = 'rgba(140,217,255,.55)'
type Put = (x: number, y: number, z: number) => { x: number; y: number; z: number }
const N = 96
/** the ground or the water over it */
const top = (w: World, x: number, y: number) => { const m = w.map, s = m.stand(x, y); return Math.abs(x) < m.half && Math.abs(y) < m.half ? Math.max(s, m.water(x, y)) : Math.max(0, s) }
/** how far it carries from a place at height z that way */
export function edge(w: World, x: number, y: number, dx: number, dy: number, base: number, z: number): number {
  let R = base * 1.3
  for (let i = 0; i < 3; i++) { const far = w.reach(base, z, top(w, x + dx * R, y + dy * R)); if (R <= far + 0.01) return R; R = far }
  return base
}
export interface Stands { kind: BuildingKind; x: number; y: number; yaw: number }
let last: { key: string; at: Float32Array } = { key: '', at: new Float32Array(0) }
/** x, y, z of 96 points round it: for each way the box's corner farthest that way, pushed out along it */
function outline(w: World, b: Stands, base: number, z: number): Float32Array {
  const key = `${b.kind}|${b.x}|${b.y}|${b.yaw}|${base}|${z}`
  if (last.key === key) return last.at
  const at = new Float32Array(N * 3), B = BUILDINGS[b.kind], c = Math.cos(b.yaw), s = Math.sin(b.yaw), siege = b.kind === 'cattower'
  for (let i = 0; i < N; i++) {
    const a = (i / N) * Math.PI * 2, dx = Math.cos(a), dy = Math.sin(a), lx = siege ? (B.w[0] + B.w[1]) / 2 : dx * c + dy * s >= 0 ? B.w[1] : B.w[0], lz = siege ? (B.d[0] + B.d[1]) / 2 : dx * s - dy * c >= 0 ? B.d[1] : B.d[0]
    const x = b.x + lx * c + lz * s, y = b.y + lx * s - lz * c, R = edge(w, x, y, dx, dy, base, z), X = x + dx * R, Y = y + dy * R
    at[i * 3] = X; at[i * 3 + 1] = Y; at[i * 3 + 2] = top(w, X, Y) + 0.15
  }
  last = { key, at }
  return at
}
/** the full line of its reach; gives back its lowest point on the screen */
export function reachRing(g: CanvasRenderingContext2D, P: Put, w: World, b: Stands, base: number, z: number, col: string): { x: number; y: number } | null {
  const at = outline(w, b, base, z); let low: { x: number; y: number } | null = null, on = false
  g.strokeStyle = col; g.lineWidth = 2.5; g.setLineDash([]); g.beginPath()
  for (let i = 0; i <= N; i++) { const j = (i % N) * 3, p = P(at[j], at[j + 1], at[j + 2]); if (p.z > 1) { on = false; continue } if (!low || p.y > low.y) low = { x: p.x, y: p.y }; if (on) g.lineTo(p.x, p.y); else g.moveTo(p.x, p.y); on = true }
  g.stroke()
  return low
}
/** what a standing one sees, dashed: `r` its rays all round, the first again at the end */
export function sightRing(g: CanvasRenderingContext2D, P: Put, w: World, x: number, y: number, r: Float32Array) {
  const n = (r.length - 1) * 2
  g.strokeStyle = SIGHT; g.lineWidth = 2; g.beginPath()
  for (let i = 0; i < n; i += 2) for (let k = 0; k < 2; k++) { const f = ((i + k) % n) / 2, d = Math.floor(f), R = r[d] + (r[d + 1] - r[d]) * (f - d), a = (f / (r.length - 1)) * Math.PI * 2, X = x + Math.cos(a) * R, Y = y + Math.sin(a) * R, p = P(X, Y, top(w, X, Y) + 0.15); if (p.z > 1) break; if (k) g.lineTo(p.x, p.y); else g.moveTo(p.x, p.y) }
  g.stroke()
}
