// What stops the camera in the Temple: read out of the castle's mesh -> src/input/hall-cells.ts. Quarter-metre cells of
// the castle's plot as in tools/temple.mjs; a cell is solid when masonry stands in it between a man's shoulders and
// well over his head (1.3 .. 2.9 m over the floor): walls, pillars and the veil, not the altar or the tables.
import fs from 'node:fs'
import { SRC, readGltf } from './lib.mjs'
const C = 0.25, X0 = -11.5, Z0 = -15, W = 92, D = 106
const floor = (x, z) => (z > 11.4 ? 0 : z > 10.2 ? (11.4 - z) / 2 : z <= 5.85 ? 1.5 : Math.abs(x) < 3.45 && z < 8.7 ? Math.min(1.5, 0.6 + ((8.7 - z) * 6) / 11) : 0.6)
const full = new Uint8Array(W * D)
for (const name of ['SM_Castle']) for (const p of readGltf(`${SRC}/SourceArt/Meshes/${name}.gltf`)) for (let t = 0; t < p.idx.length; t += 3) {
  const v = [0, 1, 2].map((k) => p.idx[t + k] * 3), lo = [0, 1, 2].map((c) => Math.min(...v.map((o) => p.pos[o + c]))), hi = [0, 1, 2].map((c) => Math.max(...v.map((o) => p.pos[o + c])))
  for (let j = Math.floor((lo[2] - Z0) / C + 1e-3); j <= Math.floor((hi[2] - Z0) / C - 1e-3); j++) for (let i = Math.floor((lo[0] - X0) / C + 1e-3); i <= Math.floor((hi[0] - X0) / C - 1e-3); i++) {
    if (i < 0 || j < 0 || i >= W || j >= D) continue
    const f = floor(X0 + (i + 0.5) * C, Z0 + (j + 0.5) * C)
    if (hi[1] > f + 1.3 && lo[1] < f + 2.9) full[j * W + i] = 1
  }
}
const rows = []
for (let j = 0; j < D; j++) { let s = ''; for (let i = 0; i < W; i += 4) s += (full[j * W + i] | (full[j * W + i + 1] << 1) | (full[j * W + i + 2] << 2) | (full[j * W + i + 3] << 3)).toString(16); rows.push(s) }
fs.writeFileSync('src/input/hall-cells.ts', `// Made by tools/hallcam.mjs out of the castle's mesh: where masonry stands at the height of the camera, in cells of ${C} m.\nexport const CELL = ${C}, LEFT = ${X0}, BACK = ${Z0}, WIDE = ${W}, DEEP = ${D}\nexport const ROWS = '${rows.join(' ')}'\n`)
for (let j = D - 1; j >= 0; j -= 2) { let s = ''; for (let i = 0; i < W; i++) s += full[j * W + i] ? '#' : '.'; console.log((Z0 + j * C).toFixed(1).padStart(6), s) }
