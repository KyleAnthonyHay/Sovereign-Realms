// The townsfolk's blocks out of the original's VLVillagerBlocks.inl -> src/render/villagers.data.ts
import { readFileSync, writeFileSync } from 'node:fs'
const src = readFileSync(process.argv[2] ?? 'C:/Dev/SRW-ue59/Source/SovereignRealms/VLVillagerBlocks.inl', 'utf8')
const [a, b] = src.split('constexpr int32 Offsets')
const rows = [...a.matchAll(/\{0x([0-9A-F]+),([^}]+)\}/g)].map((m) => [parseInt(m[1], 16), ...m[2].split(',').map((v) => +(+v).toFixed(2) + 0)])
const at = b.match(/\{([^}]+)\}/)[1].split(',').map(Number)
if (at.at(-1) !== rows.length) throw Error(`${rows.length} blocks, ${at.at(-1)} wanted`)
writeFileSync('src/render/villagers.data.ts', `// made by tools/bake-villagers.mjs from the original's blocks: colour, x, y, z, depth, width, height, pitch, yaw, roll (cm, degrees)\nexport const OFFSETS = ${JSON.stringify(at)}\nexport const BLOCKS: number[] = ${JSON.stringify(rows.flat())}\n`)
console.log(rows.length, 'blocks')
