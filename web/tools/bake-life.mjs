// What dresses and breaks the buildings, and the life of the map, out of the original's tables -> src/render/life.data.ts
//   the props a finished building gets (VLBuildingProps.inl), the pieces it falls into (SourceArt/FX/vfx/Break/*.grid.json),
//   the groves where petals fall (SourceArt/Redesign/<map>.json). All in the model's own axes: x right, y up, z front, metres.
import fs from 'node:fs'
import { SRC, readJson } from './lib.mjs'

const r3 = (x) => +x.toFixed(3)
const KINDS = ['SM_Wheat', 'SM_Sheep', 'SM_Chicken', 'SM_Pig', 'SM_TrainingDummy']
const props = {}
for (const m of fs.readFileSync(`${SRC}/Source/SovereignRealms/VLBuildingProps.inl`, 'utf8').matchAll(/\{\s*TEXT\("(\w+)"\),\s*TEXT\("(\w+)"\),\s*([-\d.]+)f,\s*([-\d.]+)f,\s*([-\d.]+)f,\s*([-\d.]+)f,\s*([-\d.]+)f\s*\}/g)) {
  const k = KINDS.indexOf(m[2]); if (k < 0) throw new Error('a new prop: ' + m[2])
  ;(props[m[1]] ??= []).push(k, r3(+m[3] / 100), r3(+m[5] / 100), r3(+m[4] / 100), +m[6], +m[7])
}
// (the pieces: the source's boxes are x right, y back, z up)
const B = `${SRC}/SourceArt/FX/vfx/Break`, pieces = {}
for (const f of fs.readdirSync(B).filter((f) => f.endsWith('.grid.json'))) {
  const j = readJson(`${B}/${f}`)
  pieces[j.name] = j.fragments.filter((q) => q.falls).flatMap((q) => { const [[x0, y0, z0], [x1, y1, z1]] = q.bounds; return [x0, z0, -y1, x1, z1, -y0].map(r3) })
}
const groves = (readJson(`${SRC}/SourceArt/Redesign/perazim.json`).petals?.fx || []).flatMap(([x, y, z, rate, [w, d, h]]) => [x, y, z, rate, w / 100, d / 100, h / 100].map(r3))
fs.writeFileSync('src/render/life.data.ts', `// made by tools/bake-life.mjs from the original's tables; the model's own axes (x right, y up, z front), metres
/** what a prop is, by its number */
export const PROP_MODELS = ${JSON.stringify(KINDS)}
/** the props of a finished building, by its model: kind, x, y, z, yaw (degrees, clockwise from above), scale */
export const PROPS: Record<string, number[]> = ${JSON.stringify(props)}
/** the pieces a building falls into, by its model: a box each (x0, y0, z0, x1, y1, z1) */
export const PIECES: Record<string, number[]> = ${JSON.stringify(pieces)}
/** Baal-Perazim's blossom groves: x, y, z of the middle (the map's axes), petals a second, width, depth, height */
export const GROVES: number[] = ${JSON.stringify(groves)}
`)
console.log(Object.entries(props).map(([k, v]) => `${k} ${v.length / 6}`).join(', '), '|', Object.entries(pieces).map(([k, v]) => `${k} ${v.length / 6}`).join(', '), '|', groves.length / 7, 'groves')
