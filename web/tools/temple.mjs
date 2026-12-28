// Where one can walk in the Temple: read out of the castle's own mesh -> src/sim/temple-cells.ts. Quarter-metre cells of the
// castle's plot (left to right, back to front), four a hex digit; a cell is free when a man's body of 30 cm finds room
// over the floor there and the place can be reached from the gate.
import fs from 'node:fs'
import { SRC, readGltf } from './lib.mjs'
const C = 0.25, X0 = -11.5, Z0 = -15, W = 92, D = 106, BODY = 0.3
const floor = (x, z) => (z > 11.4 ? 0 : z > 10.2 ? (11.4 - z) / 2 : z <= 5.85 ? 1.5 : Math.abs(x) < 3.45 && z < 8.7 ? Math.min(1.5, 0.6 + ((8.7 - z) * 6) / 11) : 0.6)
const full = new Uint8Array(W * D)
for (const p of readGltf(`${SRC}/SourceArt/Meshes/SM_Castle.gltf`)) for (let t = 0; t < p.idx.length; t += 3) {
  const v = [0, 1, 2].map((k) => p.idx[t + k] * 3), lo = [0, 1, 2].map((c) => Math.min(...v.map((o) => p.pos[o + c]))), hi = [0, 1, 2].map((c) => Math.max(...v.map((o) => p.pos[o + c])))
  for (let j = Math.floor((lo[2] - Z0) / C - 1e-3); j <= Math.floor((hi[2] - Z0) / C + 1e-3); j++) for (let i = Math.floor((lo[0] - X0) / C - 1e-3); i <= Math.floor((hi[0] - X0) / C + 1e-3); i++) {
    if (i < 0 || j < 0 || i >= W || j >= D) continue
    const f = floor(X0 + (i + 0.5) * C, Z0 + (j + 0.5) * C)
    if (hi[1] > f + 0.32 && lo[1] < f + 1.7) full[j * W + i] = 1
  }
}
const fat = new Uint8Array(W * D), R = Math.ceil(BODY / C)
for (let j = 0; j < D; j++) for (let i = 0; i < W; i++) for (let b = -R; b <= R && !fat[j * W + i]; b++) for (let a = -R; a <= R; a++) if (Math.hypot(a, b) * C <= BODY && full[(j + b) * W + i + a] && i + a >= 0 && i + a < W) { fat[j * W + i] = 1; break }
const ok = new Uint8Array(W * D), q = [(D - 2) * W + W / 2]; ok[q[0]] = 1
while (q.length) { const k = q.pop(); for (const d of [1, -1, W, -W]) { const n = k + d; if (n >= 0 && n < W * D && Math.abs((n % W) - (k % W)) <= 1 && !fat[n] && !ok[n] && (Math.floor(n / W) < D - 4 || Math.abs((n % W) - W / 2 + 0.5) < 6)) { ok[n] = 1; q.push(n) } } }
const rows = []
for (let j = 0; j < D; j++) { let s = ''; for (let i = 0; i < W; i += 4) s += (ok[j * W + i] | (ok[j * W + i + 1] << 1) | (ok[j * W + i + 2] << 2) | (ok[j * W + i + 3] << 3)).toString(16); rows.push(s) }
fs.writeFileSync('src/sim/temple-cells.ts', `// Made by tools/temple.mjs out of the castle's mesh: where one can walk in it, in cells of ${C} m.\nexport const CELL = ${C}, LEFT = ${X0}, BACK = ${Z0}, WIDE = ${W}, DEEP = ${D}\nexport const ROWS = '${rows.join(' ')}'\n`)
for (let j = 0; j < D; j += 2) { let s = ''; for (let i = 0; i < W; i++) s += ok[j * W + i] ? '.' : '#'; console.log((Z0 + j * C).toFixed(1).padStart(6), s) }
