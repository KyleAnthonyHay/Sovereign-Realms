// How high every building stands, square metre by square metre, for the arrows' line of fire (src/sim/line.ts): read from
// the packed models. node tools/bake-tops.mjs  ->  src/sim/tops.data.ts
import fs from 'node:fs'
import zlib from 'node:zlib'
import { BUILDINGS } from '../src/core/rules.ts'

const dir = new URL('../public/models/', import.meta.url), S = 5
const read = (n) => { const b = fs.readFileSync(new URL(n, dir)); return b[0] === 0x1f ? zlib.gunzipSync(b) : b }
const from = ['models', 'build'].map((n) => ({ j: JSON.parse(read(n + '.json')), b: read(n + '.bin') }))
/** the triangles of a model, its first ordinary detail */
function mesh(name) {
  const f = from.find((q) => q.j.models[name]); if (!f) throw new Error(name)
  const m = f.j.models[name], l = m.lods.find((q) => !q.hd), n = l.v, raw = f.b, vb = Buffer.alloc(n * 16)
  for (let b = 0; b < 16; b++) for (let i = 0; i < n; i++) vb[i * 16 + b] = raw[l.o + b * n + i]
  const io = l.o + n * 16, k = l.wide ? 4 : 2, ix = new Uint32Array(l.i); let prev = 0
  for (let i = 0; i < l.i; i++) { let z = 0; for (let b = k - 1; b >= 0; b--) z = z * 256 + raw[io + b * l.i + i]; prev = prev + (z % 2 ? -(z + 1) / 2 : z / 2); prev = l.wide ? prev >>> 0 : prev & 0xffff; ix[i] = prev }
  return { ix, at: (i) => [vb.readInt16LE(i * 16) * m.step, vb.readInt16LE(i * 16 + 2) * m.step, vb.readInt16LE(i * 16 + 4) * m.step] }
}
const out = {}
for (const B of Object.values(BUILDINGS)) for (const name of B.models ?? [B.model]) {
  if (B.name === 'Gold Mine') continue
  const [x0, x1] = B.w, [z0, z1] = B.d, W = Math.ceil(x1 - x0), D = Math.ceil(z1 - z0), top = new Float32Array(W * S * D * S), M = mesh(name)
  for (let t = 0; t < M.ix.length; t += 3) {
    const a = M.at(M.ix[t]), b = M.at(M.ix[t + 1]), c = M.at(M.ix[t + 2]), g = (v, o) => (v - o) * S - 0.5
    const [ax, az, bx, bz, cx, cz] = [g(a[0], x0), g(a[2], z0), g(b[0], x0), g(b[2], z0), g(c[0], x0), g(c[2], z0)], q = (bx - ax) * (cz - az) - (cx - ax) * (bz - az)
    if (Math.abs(q) < 1e-6) continue
    for (let j = Math.max(0, Math.ceil(Math.min(az, bz, cz))); j <= Math.min(D * S - 1, Math.max(az, bz, cz)); j++) for (let i = Math.max(0, Math.ceil(Math.min(ax, bx, cx))); i <= Math.min(W * S - 1, Math.max(ax, bx, cx)); i++) {
      const u = ((i - ax) * (cz - az) - (cx - ax) * (j - az)) / q, v = ((bx - ax) * (j - az) - (i - ax) * (bz - az)) / q
      if (u < -1e-6 || v < -1e-6 || u + v > 1 + 1e-6) continue
      const y = a[1] + (b[1] - a[1]) * u + (c[1] - a[1]) * v, k = j * W * S + i; if (y > top[k]) top[k] = y
    }
  }
  // (the middle one of what stands in a square: a flagpole does not make a wall of it, a thin fence does)
  let s = ''
  for (let j = 0; j < D; j++) for (let i = 0; i < W; i++) { const l = []; for (let v = 0; v < S; v++) for (let u = 0; u < S; u++) { const y = top[(j * S + v) * W * S + i * S + u]; if (y > 0.4) l.push(y) } l.sort((p, q) => p - q); s += String.fromCharCode(48 + Math.min(78, l.length < 3 ? 0 : Math.round(l[l.length >> 1] * 4))) }
  out[name] = { n: W, s: s.replaceAll('\\', ']') }
  console.log(name, W, D); for (let j = 0; j < D; j++) console.log([...s.slice(j * W, j * W + W)].map((c) => String(Math.round((c.charCodeAt(0) - 48) / 4)).padStart(3)).join(''))
}
fs.writeFileSync(new URL('../src/sim/tops.data.ts', import.meta.url), `// Baked by tools/bake-tops.mjs: how high each building stands, by the square metre of its plot (n: squares across, from\n// its right rear corner; a sign: quarter metres above '0').\nexport const TOPS: Record<string, { n: number; s: string }> = {\n${Object.entries(out).map(([k, v]) => `  ${k}: { n: ${v.n}, s: ${JSON.stringify(v.s)} },`).join('\n')}\n}\n`)
