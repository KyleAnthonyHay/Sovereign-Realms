// How much each piece of cloth waves: the source models carry it in the vertex colour's alpha of their cloth (0 along the
// pole or the yard, 1 at the free end: Tools/ue/build_special_materials.py, M_VoxSway). The baked vertices have no room
// for it by the quad, so it is kept as a field: public/models/sway.json, per model the 25 cm cells its cloth lies in and
// how free each is (1..255), four bytes a cell (x, y, z from the low corner `o`, the share), in base64. src/render/models.ts reads a vertex's share out of it by its place.  node tools/bake-sway.mjs
import fs from 'node:fs'
import { GEN, SRC, OUT, readGltf, readJson, write } from './lib.mjs'

const MESH = `${SRC}/SourceArt/Meshes`, LOD = `${MESH}/LOD`, RD = `${SRC}/SourceArt/Redesign/Meshes`, G = `${GEN}/SourceArt/Meshes`
const find = (n) => [`${RD}/${n}.glb`, `${G}/${n}.gltf`, `${MESH}/${n}.gltf`, `${LOD}/${n}.gltf`, `${SRC}/Saved/CleanBuild/SourceArt/Meshes/${n}.gltf`].find((f) => fs.existsSync(f))
const CELL = 0.25, names = new Set()
for (const f of ['models.json', 'build.json', 'wrecks.json']) if (fs.existsSync(`${OUT}/models/${f}`)) for (const n in readJson(`${OUT}/models/${f}`).models ?? readJson(`${OUT}/models/${f}`)) if (/^SM_/.test(n) && !/_Wreck|_Whole/.test(n)) names.add(n)
const out = {}
for (const n of [...names].sort()) {
  const f = find(n); if (!f) continue
  const cells = new Map()
  for (const p of readGltf(f)) {
    if (!/cloth/.test(p.slot)) continue
    // (a face's three corners and its middle: thin sheets are caught in every cell they cross)
    for (let t = 0; t < p.idx.length; t += 3) {
      const [a, b, c] = [p.idx[t], p.idx[t + 1], p.idx[t + 2]]
      for (const [u, v, w] of [[1, 0, 0], [0, 1, 0], [0, 0, 1], [1 / 3, 1 / 3, 1 / 3]]) {
        const P = [0, 1, 2].map((k) => p.pos[a * 3 + k] * u + p.pos[b * 3 + k] * v + p.pos[c * 3 + k] * w - p.nor[a * 3 + k] * 0.01), al = p.col[a * 4 + 3] * u + p.col[b * 4 + 3] * v + p.col[c * 4 + 3] * w
        const key = P.map((x) => Math.floor(x / CELL)).join(',')
        const q = cells.get(key) ?? cells.set(key, [0, 0]).get(key); q[0] += al; q[1]++
      }
    }
  }
  let any = false; for (const q of cells.values()) if (q[0] / q[1] > 0.02) any = true
  if (!any) continue
  const all = [...cells].map(([k, q]) => [...k.split(',').map(Number), Math.max(1, Math.round((q[0] / q[1]) * 255))]), o = [0, 1, 2].map((c) => Math.min(...all.map((a) => a[c])))
  out[n] = { o, d: Buffer.from(all.flatMap((a) => [a[0] - o[0], a[1] - o[1], a[2] - o[2], a[3]])).toString('base64') }
  console.log(n.padEnd(24), cells.size, 'cells')
}
write('models/sway.json', Buffer.from(JSON.stringify({ cell: CELL, models: out })))
