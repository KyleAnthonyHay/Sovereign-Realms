// The map's ground, paint, plants and layout out of the Unreal project's own plan files -> public/maps/<key>/.
//   node tools/bake-map.mjs perazim
import fs from 'node:fs'
import sharp from 'sharp'
import { SRC, gz, readJson, readNpz, write } from './lib.mjs'

const key = process.argv[2] || 'perazim'
const Name = key[0].toUpperCase() + key.slice(1)
const plan = readJson(`${SRC}/SourceArt/${key}.json`)
const rd = readJson(`${SRC}/SourceArt/Redesign/${key}.json`)
const { h, water, path: track } = readNpz(`${SRC}/SourceArt/${key}_terrain.npz`)
const N = h.shape[0]
const { cell, half, zmin } = plan.terrain
console.log(`${plan.name}: ${N} x ${N} cells of ${cell} m`)

// heights and water levels in eighths of a metre, each row stored as differences (it packs to a fraction)
const delta = (src) => {
  const out = new Uint16Array(src.length)
  for (let j = 0; j < N; j++) for (let i = 0; i < N; i++) out[j * N + i] = src[j * N + i] - (i ? src[j * N + i - 1] : 0)
  const b = Buffer.from(out.buffer), split = Buffer.alloc(b.length)          // (low bytes, then high bytes)
  for (let k = 0; k < out.length; k++) { split[k] = b[k * 2]; split[out.length + k] = b[k * 2 + 1] }
  return split
}
const H = new Uint16Array(N * N), W = new Uint16Array(N * N)
let wet = 0, sea = 0
for (let k = 0; k < N * N; k++) {
  H[k] = Math.round((h.data[k] - zmin) * 8)
  const w = water.data[k]
  if (!Number.isNaN(w)) { W[k] = Math.round((w - zmin) * 8) + 1; wet++; if (Math.abs(w) < 0.13) sea++ }
}
console.log(`water cells ${wet} (${sea} at sea level), track cells ${track.data.reduce((a, b) => a + b, 0)}`)
write(`maps/${key}/height.bin`, gz(delta(H)))
write(`maps/${key}/water.bin`, gz(delta(W)))

// the painted layers (north up in the files): A = dirt, path, gravel, cobble; B = moss, lush, shade, cover
const raw = async (f) => sharp(f, { limitInputPixels: false }).raw().toBuffer({ resolveWithObject: true })
const A = await raw(`${SRC}/SourceArt/Redesign/${Name}/T_${Name}_MaskA.png`), B = await raw(`${SRC}/SourceArt/Redesign/${Name}/T_${Name}_MaskB.png`)
const M = A.info.width, f = M / N
// (every texel of a quarter metre is kept: the borders between turf, scree and path are what makes the ground)
const pack = (pick) => { const o = Buffer.alloc(M * M * 3); for (let j = 0; j < M; j++) for (let i = 0; i < M; i++) for (let c = 0; c < 3; c++) o[(j * M + i) * 3 + c] = pick[c]((M - 1 - j) * M + i); return o }
const a = (c) => (k) => A.data[k * 4 + c], b = (c) => (k) => B.data[k * 4 + c]
const P1 = pack([a(0), a(1), a(2)]), P2 = pack([a(3), b(1), b(2)]), P3 = pack([b(0), b(3), () => 0])
for (const [n, p] of [['paint1', P1], ['paint2', P2], ['paint3', P3]])
  write(`maps/${key}/${n}.webp`, await sharp(p, { raw: { width: M, height: M, channels: 3 } }).webp({ quality: 80, smartSubsample: true }).toBuffer())

// what grows: x, y as 1/64 m, yaw and scale as bytes (its height is the ground's)
const idx = readJson(`${SRC}/Saved/${Name}/scatter.json`)
const sc = fs.readFileSync(`${SRC}/Saved/${Name}/scatter.f32`)
const S = new Float32Array(sc.buffer, sc.byteOffset, sc.length / 4)
const kinds = [], parts = []
let off = 0
for (const e of idx) {
  const o = Buffer.alloc(e.count * 6)
  for (let k = 0; k < e.count; k++) {
    const [x, y, , yaw, s] = S.subarray(e.offset + k * 5, e.offset + k * 5 + 5)
    o.writeUInt16LE(Math.round((x + half) * 64), k * 6)
    o.writeUInt16LE(Math.round((y + half) * 64), k * 6 + 2)
    o[k * 6 + 4] = Math.round((((yaw % 360) + 360) % 360) / 360 * 255)
    o[k * 6 + 5] = Math.min(255, Math.round(s * 100))
  }
  kinds.push({ mesh: e.mesh.replace(/_Trunk$/, ''), count: e.count, offset: off })
  parts.push(o); off += o.length
}
write(`maps/${key}/scatter.bin`, gz(Buffer.concat(parts)))

// the layout, in the plan's own axes: x east, y north, z up, yaw anticlockwise in degrees, a front faces -y
const r3 = (x) => Math.round(x * 1000) / 1000
const team = (tags = []) => { const t = tags.find((s) => s.startsWith('Team:'))?.slice(5); return t === '0' ? 0 : t === '1' ? 1 : -1 }
const props = [
  ...rd.props.map((p) => ({ m: p.mesh, p: p.pos.map(r3), y: r3(p.yaw), s: p.scale, t: team(p.tags) })),
  ...plan.instances.filter((i) => i.group !== 'buildings' || i.mesh === 'SM_Dock')
    .map((i) => ({ m: i.mesh, p: i.pos.map(r3), y: r3(i.yaw), s: i.scale3 ? i.scale3[0] : i.scale, t: i.team ?? i.cloth ?? -1 })),
]
const petals = (rd.petals?.piles || []).map((q) => ({ m: q[0], p: [r3(q[1]), r3(q[2]), r3(q[3])], y: q[4], s: q[5], t: -1 }))
const teams = [0, 1].map((t) => ({
  castle: plan.teams[t].castle.pos, yaw: plan.teams[t].castle.yaw,
  start: plan.markers.find((m) => m.tag === `TeamStart:${t}`).pos, rally: plan.markers.find((m) => m.tag === `Rally:${t}`).pos,
  buildings: plan.instances.filter((i) => i.group === 'buildings' && i.team === t && !/Castle|Dock/.test(i.mesh)).map((i) => ({ m: i.mesh, p: i.pos, y: i.yaw })),
}))
const marks = plan.markers.filter((m) => !/TeamStart|Rally|Landmass/.test(m.tag)).map((m) => ({ tag: m.tag, p: m.pos }))
write(`maps/${key}/map.json`, Buffer.from(JSON.stringify({
  key, name: plan.name, cell, half, n: N, zmin, top: plan.terrain.top, sun: rd.sun.noon, teams, marks,
  mines: Object.entries(plan.places.mines).map(([k, m]) => ({ key: k, p: [...m.pos, m.floor], yaw: m.yaw, team: m.team === '0' ? 0 : m.team === '1' ? 1 : -1 })),
  bridges: plan.places.bridges, ports: plan.places.ports, rivers: plan.rivers, falls: plan.falls, buildable: plan.buildable,
  props, petals, scatter: kinds,
})))
write(`maps/${key}/thumb.webp`, await sharp(`${SRC}/SourceArt/UI/MapThumbs/T_MapThumb_${key}.png`).resize(640, 640).webp({ quality: 84 }).toBuffer())

// a look at the layers as they are
await sharp(P1, { raw: { width: M, height: M, channels: 3 } }).flip().resize(700, 700).png().toFile('.tmp/p1.png')
await sharp(P2, { raw: { width: M, height: M, channels: 3 } }).flip().resize(700, 700).png().toFile('.tmp/p2.png')
;(await import('./harbours.mjs')).dress(key)
