// Every model of the web game out of the project's source art -> public/models/{models.bin, models.json, blocks.webp}.
// A vertex is 16 bytes: position (3 x int16, times the model's step), bone, texture slot, normal (3 x int8), flags,
// tint (3 x uint8, gamma 2), and one spare byte.
// The finest level of the buildings, troops and trees lies in a file of its own (models/hd/<name>.bin), fetched once the
// battle is on the screen. The work is shared out among several processes: node tools/bake-models.mjs [names]
import fs from 'node:fs'
import { spawn } from 'node:child_process'
import sharp from 'sharp'
import { GEN, SRC, gz, readGltf, readJson, write } from './lib.mjs'
import { church } from './church.mjs'
import { bricks, hollow } from './lighten.mjs'
import { packLod } from './pack-models.mjs'
import { fromQuads, plain, tidy, voxelize } from './voxel.mjs'

const MESH = `${SRC}/SourceArt/Meshes`, LOD = `${MESH}/LOD`, RD = `${SRC}/SourceArt/Redesign/Meshes`, CAT = `${SRC}/SourceArt/Units/Catapult`, G = `${GEN}/SourceArt/Meshes`
const find = (n) => [`${RD}/${n}.glb`, `${G}/${n}.gltf`, `${MESH}/${n}.gltf`, `${LOD}/${n}.gltf`, `${CAT}/${n}.glb`, `${CAT}/${n}.gltf`, `${SRC}/Saved/CleanBuild/SourceArt/Meshes/${n}.gltf`].find((f) => fs.existsSync(f))

// ---- the block textures, one layer a slot (128 x 128 texels = 4 m)
const slots = 'V_stone V_brick V_cobble V_plank V_beam V_beam_v V_plaster V_leaves V_wool V_paint V_glow V_metal V_gold V_moss V_cloth V_dirt V_roof V_hay V_window V_stone_mossy V_gravel V_grass V_grass_side V_wheat_top V_wheat V_log_end V_bark V_water R_glow R_metal R_plank R_stone R_stone_dark R_wood R_wood_end R_gold R_paint R_rope R_pinebark R_needles R_cherrybark R_blossom R_leaves R_plants V_sway R_cloth R_ember R_grass R_dirt R_path R_gravel R_cobble R_moss R_noise R_bank R_pathbank'.split(' ')
const slotId = (name) => {
  let n = name.replace(/^MI_/, '').replace(/^Vox_/, 'V_').replace(/^RD_/, 'R_')
  n = { R_ore: 'R_gold', R_gold: 'R_gold', R_wood_dark: 'R_wood', R_far_snow: 'R_paint', R_leaves: 'R_leaves', V_cloth: 'V_cloth' }[n] || n
  let i = slots.indexOf(n)
  if (i < 0) throw new Error('a new texture slot: add ' + n + ' to the list')
  return i
}
// (what Unreal's material instances multiply the texture by, linear)
const TINT = { R_stone: [0.62, 0.52, 0.4], R_stone_dark: [0.7, 0.62, 0.5], R_wood_dark: [0.6, 0.55, 0.5], R_far_snow: [1.1, 1.13, 1.18], R_gold: [1, 0.7, 0.12], R_ore: [1, 0.7, 0.12] }
const load = (name, opt = {}) => {
  const f = find(name)
  if (!f) throw new Error('no source for ' + name)
  const prims = readGltf(f)
  for (const p of prims) {
    const key = p.slot.replace(/^MI_/, '').replace(/^RD_/, 'R_').replace(/^Vox_/, 'V_')
    p.slotId = slotId(p.slot)
    const t = TINT[key]
    for (let i = 0; i < p.col.length; i += 4) {
      if (t) for (let c = 0; c < 3; c++) p.col[i + c] *= t[c]
      if (!key.startsWith('V_')) p.col[i + 3] = 0
    }
  }
  return opt.at ? prims.map((p) => ({ ...p, pos: p.pos.map((x, i) => x + opt.at[i % 3]) })) : prims
}

// (--extra: what came later lies in a file of its own, models/build.bin, so that the big one need not be made anew)
const extra = process.argv.includes('--extra'); if (extra) process.argv.splice(process.argv.indexOf('--extra'), 1)
const PART = extra ? '.tmp/bake-build' : '.tmp/bake', JOBS = 6, jobs = [], me = /^--part=(\d+)$/.exec(process.argv[2] || '')?.[1], arg = process.argv[me ? 3 : 2], onlyOwn = arg === '--own', only = arg && new RegExp(onlyOwn ? '_Wreck[AB]?$|_Whole$' : arg)
fs.mkdirSync(PART, { recursive: true })
const LATER = /^(SM_(Farmstead_C|Church|TempleHall|TempleDoor_[LR])|U_CatTower)$/
const job = (name, run) => { if (LATER.test(name) === extra && (!only || only.test(name))) jobs.push({ name, run }) }
/** lods: finest first; the first `hd` of them go into the model's own file. far: up to which distance each serves */
function put(name, lods, extra = {}) {
  let m = 0
  const lo = [1e9, 1e9, 1e9], hi = [-1e9, -1e9, -1e9]
  for (const l of lods) for (const v of l.v) for (let c = 0; c < 3; c++) { m = Math.max(m, Math.abs(v.p[c])); lo[c] = Math.min(lo[c], v.p[c]); hi[c] = Math.max(hi[c], v.p[c]) }
  const step = Math.max(m / 32000, 1 / 4096)
  const chunks = [[], []], offset = [0, 0], hd = extra.hd || 0
  const out = lods.map((l, level) => {
    const f = level < hd ? 1 : 0
    const big = l.v.length > 65535, vb = Buffer.alloc(l.v.length * 16), ib = Buffer.alloc((l.idx.length * (big ? 4 : 2) + 3) & ~3)
    l.v.forEach((v, i) => {
      const o = i * 16
      for (let c = 0; c < 3; c++) vb.writeInt16LE(Math.round(v.p[c] / step), o + c * 2)
      vb[o + 6] = v.bone || 0; vb[o + 7] = v.slot
      for (let c = 0; c < 3; c++) vb.writeInt8(Math.max(-127, Math.min(127, Math.round(v.n[c] * 127))), o + 8 + c)
      vb[o + 11] = v.flag || 0
      for (let c = 0; c < 3; c++) vb[o + 12 + c] = v.uv && v.flag >= 2 && c < 2 ? Math.round(Math.min(1, Math.max(0, v.uv[c])) * 255) : Math.min(255, Math.round(Math.sqrt(Math.max(0, v.tint[c])) * 255))
    })
    l.idx.forEach((x, i) => (big ? ib.writeUInt32LE(x, i * 4) : ib.writeUInt16LE(x, i * 2)))
    const { vt, it } = packLod(vb, ib, l.v.length, l.idx.length, big)
    const e = { v: l.v.length, i: l.idx.length, o: offset[f], wide: big, ...(f ? { hd: 1 } : {}) }
    chunks[f].push(vt, it); offset[f] += vt.length + it.length
    return e
  })
  fs.writeFileSync(`${PART}/${name}.json`, JSON.stringify({ step, lo: lo.map((x) => +x.toFixed(3)), hi: hi.map((x) => +x.toFixed(3)), lods: out, ...extra }))
  fs.writeFileSync(`${PART}/${name}.bin`, Buffer.concat(chunks[0]))
  if (hd) fs.writeFileSync(`${PART}/${name}.hd`, gz(Buffer.concat(chunks[1]))); else fs.rmSync(`${PART}/${name}.hd`, { force: true })
  console.log(name.padEnd(26), out.map((l) => l.i / 3).join(' / '))
}
const tris = (l) => l.idx.length / 3
const vox = (prims, cell, opt) => fromQuads(voxelize(prims, cell, opt))

// ---- buildings and ships: 12.5 cm voxels in the source; 25 cm cubes near, 50 cm far
const fine = (p, tol = 0.03, opt) => { const t = hollow(tidy(p, tol), opt); return t }
const lights = (n) => { const f = [`${G}/${n}.json`, `${MESH}/${n}.json`].find((x) => fs.existsSync(x)); return f ? (readJson(f).lights || []).filter((l) => l[3] > 0.03).slice(0, 8).map((l) => [l[0], l[2], -l[1]].map((x) => +x.toFixed(2))) : [] }
for (const n of ['SM_Castle', 'SM_BarracksYard', 'SM_ArcheryHall', 'SM_WatchTower', 'SM_Granary', 'SM_Treasury', 'SM_Farmstead_A', 'SM_Farmstead_B', 'SM_Farmstead_C', 'SM_SiegeWorkshop', 'SM_CatapultTower', 'SM_Dock', 'SM_Port_Warehouse', 'SM_Port_Crane', 'SM_TroopShip', 'SM_Galleon', 'SM_Transport', 'SM_ScoutBoat', 'SM_HorseStable']) job(n, () => {
  const p = load(n)
  put(n, [fine(p, 0.03, { down: -0.05 }), vox(p, 0.25, { cover: 0.28, tol: 0.1 }), vox(p, 0.5, { cover: 0.35, tol: 0.14 })], { hd: 1, far: [115, 240], lights: lights(n) })
})

// ---- what the original builds in code: blocks with a small chamfer (VLBlockMesh.h)
const lin = (v) => { v /= 255; return v <= 0.04045 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4 }
/** [slot, tint, centre, size] -> prims, y up */
function blocks(list, bevel) {
  const by = new Map()
  for (const [slot, rgb, at, size] of list) {
    let p = by.get(slot); if (!p) by.set(slot, (p = { slotId: slotId('V_' + slot), pos: [], nor: [], col: [], idx: [] }))
    const ext = size.map((x) => x / 2), ch = bevel ? Math.min(0.0075, Math.min(...ext) * 0.21) : 0, ink = [lin(rgb >> 16), lin((rgb >> 8) & 255), lin(rgb & 255), 0]
    const face = (q, n) => { const L = Math.hypot(...n), b = p.pos.length / 3, u = q[1].map((x, i) => x - q[0][i]), v = q[2].map((x, i) => x - q[0][i]), c = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]; if (c[0] * n[0] + c[1] * n[1] + c[2] * n[2] < 0) q = [q[0], q[3], q[2], q[1]]; for (const x of q) { p.pos.push(...x); p.nor.push(...n.map((y) => y / L)); p.col.push(...ink) } p.idx.push(b, b + 1, b + 2, b, b + 2, b + 3) }
    for (let a = 0; a < 3; a++) for (const s of [-1, 1]) {
      const b = (a + 1) % 3, c = (a + 2) % 3, pt = (i, inset, up) => { const q = [...at]; q[a] += s * (ext[a] + up); q[b] += (i === 0 || i === 3 ? -1 : 1) * (ext[b] - inset); q[c] += (i < 2 ? -1 : 1) * (ext[c] - inset); return q }, n = [0, 0, 0]; n[a] = s
      const rim = [0, 1, 2, 3].map((i) => pt(i, ch, ch * 0.55)); face(rim, n)
      if (ch) for (let i = 0; i < 4; i++) { const j = (i + 1) % 4, m = [...n]; if (i & 1) m[b] = i === 1 ? 0.55 : -0.55; else m[c] = i === 0 ? -0.55 : 0.55; face([rim[i], rim[j], pt(j, 0, 0), pt(i, 0, 0)], m) }
    }
  }
  return [...by.values()]
}
job('SM_Church', () => { const p = blocks(church(), false); put('SM_Church', [hollow(plain(p), { down: -0.05 }), vox(p, 0.25, { cover: 0.28, tol: 0.1 }), vox(p, 0.5, { cover: 0.35, tol: 0.14 })], { hd: 1, far: [115, 240], lights: [[-1.6, 2.27, 3.85], [1.6, 2.27, 3.85]] }) })
// the Temple's rooms: what cannot be seen of the castle from outside, drawn for those near its door
job('SM_TempleHall', () => { const p = load('SM_Castle'), l = tidy(p, 0.03), r = hollow(l, { down: -0.05, rooms: 0.9 }); put('SM_TempleHall', [r, vox(p, 1, { cover: 0.35, tol: 0.2 })], { hd: 1, far: [60] }) })
// the two leaves of its door, each about its own middle (VLCastleGate.cpp)
for (const [n, s] of [['L', -1], ['R', 1]]) job('SM_TempleDoor_' + n, () => {
  const out = [], B = (slot, c, x, y, z, w, d, h) => out.push([slot, c, [x / 100, z / 100, y / 100], [w / 100, h / 100, d / 100]]), gold = (...a) => B('gold', ...a), iron = (...a) => B('metal', ...a)
  B('plank', 0x93522c, 0, 0, 0, 180, 24, 480)
  for (const f of [-1, 1]) {
    for (const x of [-80, 80]) gold(0xffdd87, x, f * 14, 0, 17, 8, 480)
    for (const z of [-230, -149, 126, 186, 230]) gold(0xffda85, 0, f * 14, z, 174, 8, 16)
    for (const z of [-190, 156, 208]) for (const x of [-43, 43]) { gold(0xffcf66, x, f * 16, z, 35, 9, 25); iron(0x906333, x, f * 21, z, 11, 4, 11) }
    for (const e of [-1, 1]) {
      iron(0xa66a36, e * 67, f * 14, -12, 9, 6, 257); iron(0xa66a36, 0, f * 14, -12 + e * 123, 126, 6, 11)
      for (const z of [-102, 89]) { iron(0x79452a, e * 55, f * 15, z, 15, 7, 20); gold(0xffdb76, e * 55, f * 20, z, 8, 5, 8) }
    }
    iron(0x784024, -s * 47, f * 17, -32, 32, 9, 45); gold(0xffce64, -s * 47, f * 24, -24, 16, 10, 15)
    for (const e of [-1, 1]) { gold(0xffffff, -s * 47, f * 29, -44 + e * 16, 38, 12, 7); gold(0xffffff, -s * 47 + e * 16, f * 29, -44, 7, 12, 38) }
    gold(0xffce64, 0, f * 16, 48, 10, 10, 86); gold(0xffda85, 0, f * 16, 6, 34, 10, 9)
    for (const e of [-1, 1]) for (let k = 0; k < 3; k++) { const x = e * (11 + k * 12); gold(0xffda85, x, f * 16, 69 - k * 8, 12, 10, 13); gold(0xffedab, x, f * 16, 79 + k * 5, 12, 10, 11) }
  }
  const p = blocks(out, true); put('SM_TempleDoor_' + n, [plain(p), plain(blocks(out.slice(0, 1), false))], { hd: 1, far: [60] })
})

// ---- a sinking ship's three pieces, and the Hulk with her inside (hollow() takes that for unseen): files of their own,
// fetched when they are needed (src/render/wrecks.ts). Only these: node tools/bake-models.mjs --own
const OWN = /_Wreck[AB]?$|_Whole$/
for (const s of ['TroopShip', 'Galleon', 'Transport', 'ScoutBoat']) for (const w of ['', 'A', 'B']) { const n = `SM_${s}_Wreck${w}`; job(n, () => { const p = load(n); put(n, [fine(p), vox(p, 0.25, { cover: 0.28, tol: 0.1 })], { hd: 1, far: [70] }) }) }
job('SM_Transport_Whole', () => { const p = load('SM_Transport'); put('SM_Transport_Whole', [tidy(p, 0.03), vox(p, 0.5, { cover: 0.35, tol: 0.14 })], { hd: 1, far: [60] }) })

// (the harbours' dressing and what stands on a ship)
for (const n of ['SM_TroopShip_Gangplank', 'SM_Port_PierLong', 'SM_Port_Bollard', 'SM_Port_Boardwalk', 'SM_LanternPost']) job(n, () => { const p = load(n); put(n, [fine(p, 0.04), vox(p, 0.25, { cover: 0.25, tol: 0.14 })], { far: [70], lights: lights(n) }) })

// ---- props of the ground: light ones as they are, heavy ones rebuilt
const PROPS = ['MinePortal', 'LanternPost', 'Rails', 'GoldCart', 'GoldOre_A', 'GoldOre_B', 'Spoil_A', 'Spoil_B', 'Barrel', 'Crate_A', 'Crate_B', 'Pickaxe', 'Shovel', 'Planks', 'Pallet_C', 'PlankBridge', 'PzSnow_A', 'PzSnow_B', 'Boulder_A', 'Boulder_B', 'Boulder_C', 'SeaRock_A', 'SeaRock_B', 'SeaRock_C', 'Rowboat', 'CragLintel']
for (const s of PROPS) { const n = 'SM_RD_' + s; job(n, () => put(n, [plain(load(n))])) }
for (const [n, c] of [['SM_RD_LongBridge', 0.25], ['SM_RD_ZigPier', 0.25], ['SM_RD_Wharf', 0.25], ['SM_RD_PierWalk', 0.25]]) job(n, () => { const p = load(n); put(n, [plain(p), vox(p, c * 2, { cover: 0.2 })], { far: [130] }) })
for (const n of ['SM_RD_PzSnowCap_W', 'SM_RD_PzSnowCap_E']) job(n, () => put(n, [vox(load(n), 1, { cover: 0.35, tol: 0.2 })]))
for (const n of ['SM_RD_PetalPile_A', 'SM_RD_PetalPile_B', 'SM_RD_PetalPile_C', 'SM_RD_PetalScatter']) job(n, () => put(n, [vox(load(n), 0.12, { cover: 0.2 })]))
for (const [n, c] of [['SM_Well', 0.125], ['SM_HayCart', 0.125], ['SM_PlazaBanner', 0.125], ['SM_HayStack', 0.25], ['SM_HayBale', 0.125], ['SM_Fence_Straight', 0.125], ['SM_Fence_Post_Lantern', 0.125], ['SM_Wheat', 0.125], ['SM_Sheep', 0.125], ['SM_Chicken', 0.0625], ['SM_Pig', 0.125], ['SM_TrainingDummy', 0.125]]) job(n, () => { const p = load(n); put(n, [fine(p, 0.04), vox(p, c, { cover: 0.2, tol: 0.16 })], { far: [45] }) })

// ---- trees: crown and trunk in one, three sizes of cube
const flagLeaves = (l) => { for (const v of l.v) if (/leaves|needles|blossom/.test(slots[v.slot])) v.flag = 1; return l }
for (const [n, src] of [...['Pine_A', 'Pine_B', 'Pine_C', 'Blossom_A', 'Blossom_B', 'Blossom_C'].map((s) => ['SM_RD_' + s, 'SM_RD_' + s]), ...['B', 'C', 'D'].map((s) => ['SM_Tree2_' + s, 'SM_Tree2_' + s])]) job(n, () => {
  const p = [...load(src + '_Trunk'), ...load(src + '_Leaves')]
  put(n, [flagLeaves(fine(p, 0.05)), ...[[0.25, 0.3, 0.16], [0.5, 0.42, 0.22], [1, 0.55, 0.4]].map(([c, cover, tol]) => flagLeaves(vox(p, c, { cover, tol })))], { hd: 1, far: [34, 62, 160] })
})
for (const n of ['SM_RD_Bush_A', 'SM_RD_Bush_B']) job(n, () => put(n, [flagLeaves(plain(load(n))), flagLeaves(vox(load(n), 0.5, { cover: 0.3, tol: 0.3 }))], { far: [70] }))
for (const n of ['Bluebell_A', 'Bluebell_B', 'Poppy_A', 'Poppy_B', 'WhiteFlower_A', 'WhiteFlower_B']) job('SM_RD_' + n, () => { const l = vox(load('SM_RD_' + n), 0.09, { cover: 0.12, tol: 0.3 }); for (const v of l.v) v.flag = 1; put('SM_RD_' + n, [l]) })
// cards: the tint bytes hold the atlas coordinates
for (const n of ['Grass_A', 'Grass_B', 'Grass_C', 'TallGrass_A', 'TallGrass_B', 'Fern_A', 'Fern_B', 'Weed']) job('SM_RD_' + n, () => { const l = plain(load('SM_RD_' + n)); for (const v of l.v) v.flag = 2; put('SM_RD_' + n, [l]) })
// ---- what hangs on this map's cliffs and lies on its peaks, in the map's own place (flag 3: cards that do not sway)
const MAP = `${SRC}/SourceArt/Redesign/Perazim`, whole = (re) => fs.readdirSync(MAP).filter((f) => re.test(f)).flatMap((f) => readGltf(`${MAP}/${f}`)).map((p) => ({ ...p, slotId: slotId(p.slot) }))
job('PZ_Vines', () => { const l = plain(whole(/_Vines.*glb$/)); for (const v of l.v) v.flag = 3; put('PZ_Vines', [l]) })
job('PZ_Snow', () => put('PZ_Snow', [tidy(whole(/_Snow_.*glb$/), 0.06)]))

// ---- the troops: parts hung on bones; the pose comes from the game (src/render/rig.ts)
const yup = ([x, y, z]) => [x, z, -y]
function rig(name, meta, partFile, levels, opt = {}) {
  const bones = [], parts = Object.entries(meta.parts).filter(([k]) => !opt.skip?.test(k))
  const order = []
  const add = (k) => { if (order.includes(k)) return; const p = meta.parts[k].parent; if (p && meta.parts[p] && !opt.skip?.test(p)) add(p); order.push(k) }
  parts.forEach(([k]) => add(k))
  for (const k of order) bones.push({ name: k, parent: order.indexOf(meta.parts[k].parent), pivot: yup(meta.parts[k].pivot).map((x) => +x.toFixed(4)) })
  const lods = levels.map((lv) => {
    const out = { v: [], idx: [] }
    order.forEach((k, b) => {
      const mesh = meta.parts[k].mesh, blade = /^(Sword|Hammer|Arrow|Bow|String|Sickle|Pitchfork)/.test(k)      // (a blade in cubes is a club)
      const f = mesh && partFile(mesh)
      if (!f) return
      const prims = readGltf(f)
      for (const p of prims) p.slotId = slotId(p.slot)
      const p = plain(prims)
      const l = lv === 'full' ? hollow(p) : lv === 'bricks' ? hollow(bricks(p)) : lv === 'large' || blade ? hollow(bricks(p, { min: blade ? 0.03 : 0.1, err: blade ? 0.01 : 0.03 })) : vox(prims, lv, { cover: 0.3, tol: 0.2 })
      const base = out.v.length
      for (const v of l.v) out.v.push({ ...v, uv: null, bone: b })
      for (const i of l.idx) out.idx.push(base + i)
    })
    return out
  })
  put(name, lods, { hd: opt.hd ?? 2, far: opt.far ?? [16, 34, 82], bones, height: meta.height, elbow: [meta.elbow_l || 0, meta.elbow_r || 0], grip: meta.bow?.hand, blade: meta.sword?.blade_dir && yup(meta.sword.blade_dir) })
}
const part = (mesh) => [`${MESH}/${mesh}.gltf`, `${LOD}/${mesh}_L1.gltf`, `${LOD}/${mesh}_L2.gltf`].find((f) => fs.existsSync(f))
for (const [n, c] of [['KingB', 0.12], ['Jonathan', 0.12], ['Swordsman', 0.17], ['Spearman', 0.17], ['Archer', 0.17], ['Longbowman', 0.17], ['Builder', 0.17], ['Spy', 0.17]])
  job('U_' + n, () => rig('U_' + n, readJson(`${MESH}/SM_${n}.json`), part, ['full', 'bricks', 'large', c]))
// (the farmhands: scenery of every farm, src/render/farmhands.ts; the desert heads are another map's)
for (const n of ['FarmerWoman', 'FarmerMan']) job('U_' + n, () => rig('U_' + n, readJson(`${MESH}/SM_${n}.json`), part, ['large', 0.17], { skip: /SandHead/, hd: 1, far: [45] }))
// (the Catapult Tower's engine on its deck, src/render/towerengine.ts; its crewman is the game's own builder)
job('U_CatTower', () => rig('U_CatTower', readJson(`${SRC}/SourceArt/Units/CatapultTower/SM_CatTowerEngine.json`), (m) => `${SRC}/SourceArt/Units/CatapultTower/${m}.glb`, ['full', 'bricks', 'large', 0.25], { skip: /Embers/ }))
job('U_Catapult', () => rig('U_Catapult', readJson(`${CAT}/SM_Catapult.json`), (m) => `${CAT}/${m}.glb`, ['full', 'bricks', 'large', 0.25], { skip: /Embers|Shot/ }))
// ---- the mounts: sculpted joint by joint in the game's own source (VLLionMesh.inl, VLHorseMesh.inl), each part in its
// joint's frame, x forward, y right, z up, 1/32 cm; the pose comes from the game (src/render/beasts.ts)
function beast(name, file, cells, far) {
  const src = fs.readFileSync(`${SRC}/Source/SovereignRealms/${file}`, 'latin1')
  const list = (head) => { const a = src.indexOf(head), b = src.indexOf('};', a); return [...src.slice(src.indexOf('=', a), b).matchAll(/\{([^{}]+)\}/g)].map((m) => m[1].split(',').filter((s) => s.trim()).map(Number)) }
  const P = list('Points[]').map(([x, y, z]) => [-y / 3200, z / 3200, x / 3200]), F = list('Faces[]'), R = list('Ranges[]')
  const lin = (v) => { v /= 255; return v <= 0.04045 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4 }
  const parts = R.map(([a, b]) => {
    const pos = [], nor = [], col = [], idx = [], at = new Map()
    for (const [i, j, k, rgb] of F.slice(a, b)) {
      const A = P[i], B = P[k], C = P[j]                       // (mirrored axes: the other way round)
      const u = B.map((x, c) => x - A[c]), v = C.map((x, c) => x - A[c]), n = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]], L = Math.hypot(...n)
      if (L < 1e-12) continue
      for (const [q, V] of [[i, A], [k, B], [j, C]]) {
        const key = q + '|' + rgb + '|' + n.map((x) => Math.round((x / L) * 20))
        let o = at.get(key)
        if (o === undefined) { at.set(key, (o = pos.length / 3)); pos.push(...V); nor.push(...n.map((x) => x / L)); col.push(lin(rgb >> 16), lin((rgb >> 8) & 255), lin(rgb & 255), 0) }
        idx.push(o)
      }
    }
    return [{ slotId: slotId('MI_Vox_paint'), pos, nor, col, idx }]
  })
  const lods = [0, ...cells].map((cell) => {
    const out = { v: [], idx: [] }
    parts.forEach((p, b) => { const l = cell ? vox(p, cell, { cover: 0.22, tol: 0.12 }) : plain(p), base = out.v.length; for (const v of l.v) out.v.push({ ...v, uv: null, bone: b }); for (const i of l.idx) out.idx.push(base + i) })
    return out
  })
  put(name, lods, { hd: 2, far, bones: parts.map((_, i) => ({ name: 'P' + i, parent: -1, pivot: [0, 0, 0] })) })
}
job('U_Lion', () => beast('U_Lion', 'VLLionMesh.inl', [0.04, 0.08, 0.14], [22, 45, 100]))
job('U_Horse', () => beast('U_Horse', 'VLHorseMesh.inl', [0.04, 0.08, 0.14], [16, 34, 82]))
job('P_Ball', () => put('P_Ball', [vox([{ slotId: slotId('MI_Vox_paint'), ...(() => { const pos = [], nor = [], col = [], idx = [], N = 8; for (let i = 0; i <= N; i++) for (let j = 0; j <= N; j++) { const a = (i / N) * Math.PI, b = (j / N) * 2 * Math.PI, n = [Math.sin(a) * Math.cos(b), Math.cos(a), Math.sin(a) * Math.sin(b)]; pos.push(...n.map((x) => x * 0.22)); nor.push(...n); col.push(0.02, 0.02, 0.024, 0) } for (let i = 0; i < N; i++) for (let j = 0; j < N; j++) { const q = i * (N + 1) + j; idx.push(q, q + 1, q + N + 1, q + 1, q + N + 2, q + N + 1) } return { pos, nor, col, idx } })() }], 0.09, { cover: 0.2 })]))
job('P_Arrow', () => put('P_Arrow', [vox(load('SM_Archer_Arrow'), 0.05, { cover: 0.1 })]))
job('P_Stone', () => put('P_Stone', [vox(load('SM_Catapult_Fireball'), 0.12, { cover: 0.2 })]))

// ---- textures
const file = (s) => s.startsWith('V_') ? `${SRC}/SourceArt/Textures/T_Vox_${s.slice(2)}.png` : `${SRC}/SourceArt/Redesign/Textures/T_RD_${s.slice(2)}.png`
if (me) { for (const [i, j] of jobs.entries()) if (i % JOBS === +me) j.run() } else {
  const bad = (await Promise.all(Array.from({ length: Math.min(JOBS, jobs.length) }, (_, i) => new Promise((ok) => spawn(process.execPath, ['--max-old-space-size=6000', import.meta.filename, '--part=' + i, ...process.argv.slice(2), ...(extra ? ['--extra'] : [])], { stdio: 'inherit' }).on('exit', ok))))).some(Boolean)
  if (bad) process.exit(1)
  // (some models only: they join, or take their place in, what is there; every other model keeps its bytes)
  if (only) {
    const dir = 'public/models', F = extra ? 'build' : 'models', old = readJson(`${dir}/${F}.json`), raw = (await import('node:zlib')).gunzipSync(fs.readFileSync(`${dir}/${F}.bin`))
    const fresh = jobs.map((j) => j.name), all = [...new Set([...Object.keys(old.models), ...fresh])].sort(), bins = [], index = {}
    let at = 0
    for (const n of all) {
      let m, b
      if (fresh.includes(n)) {
        m = readJson(`${PART}/${n}.json`); b = fs.readFileSync(`${PART}/${n}.bin`)
        if (m.hd) { fs.mkdirSync(`${dir}/hd`, { recursive: true }); fs.writeFileSync(`${dir}/hd/${n}.bin`, fs.readFileSync(`${PART}/${n}.hd`)) }
        for (const l of m.lods) if (!l.hd) l.o += at
      } else {
        m = old.models[n]
        const own = m.lods.filter((l) => !l.hd), a = Math.min(...own.map((l) => l.o)), e = Math.max(...own.map((l) => l.o + l.v * 16 + ((l.i * (l.wide ? 4 : 2) + 3) & ~3)))
        b = raw.subarray(a, e)
        for (const l of own) l.o += at - a
      }
      index[n] = m; bins.push(b); at += b.length
    }
    write(`models/${F}.bin`, gz(Buffer.concat(bins)))
    write(`models/${F}.json`, Buffer.from(JSON.stringify(extra ? { models: index } : { slots: old.slots, packed: 1, models: index })))
    if (slots.length !== (old.slots ?? readJson(`${dir}/models.json`).slots).length) console.warn('NEW TEXTURE SLOTS: run the whole bake')
    process.exit(0)
  }
  // all the parts into one file for the start, and one a model for the fine levels
  const all = fs.readdirSync(PART).filter((f) => f.endsWith('.json')).map((f) => f.slice(0, -5)).sort(), names = all.filter((n) => !OWN.test(n)), bins = [], index = {}
  let at = 0, fineBytes = 0
  const own = () => {
    const ix = {}, bs = []; let o = 0
    for (const n of all.filter((q) => OWN.test(q))) { const m = readJson(`${PART}/${n}.json`), b = fs.readFileSync(`${PART}/${n}.bin`); for (const l of m.lods) if (!l.hd) l.o += o; ix[n] = m; bs.push(b); o += b.length; if (m.hd) fs.copyFileSync(`${PART}/${n}.hd`, `public/models/hd/${n}.bin`) }
    write('models/wrecks.bin', gz(Buffer.concat(bs))); write('models/wrecks.json', Buffer.from(JSON.stringify(ix)))
  }
  if (onlyOwn) { own(); process.exit(0) }
  if (!extra) for (const f of fs.existsSync('public/models/hd') ? fs.readdirSync('public/models/hd') : []) if (!LATER.test(f.slice(0, -4))) fs.rmSync('public/models/hd/' + f)
  for (const n of names) {
    const m = readJson(`${PART}/${n}.json`), b = fs.readFileSync(`${PART}/${n}.bin`)
    for (const l of m.lods) if (!l.hd) l.o += at
    index[n] = m; bins.push(b); at += b.length
    if (m.hd) { const z = fs.readFileSync(`${PART}/${n}.hd`); fs.mkdirSync('public/models/hd', { recursive: true }); fs.writeFileSync(`public/models/hd/${n}.bin`, z); fineBytes += z.length }
  }
  own()
  console.log(`fine levels: ${(fineBytes / 1e6).toFixed(1)} MB in ${names.filter((n) => index[n].hd).length} files`)
  if (extra) { write('models/build.bin', gz(Buffer.concat(bins))); write('models/build.json', Buffer.from(JSON.stringify({ models: index }))); process.exit(0) }
  const strip = []
  for (const s of slots) { if (!fs.existsSync(file(s))) console.warn('NO TEXTURE', s); strip.push(await sharp(fs.existsSync(file(s)) ? file(s) : file('V_paint')).removeAlpha().resize(128, 128, { kernel: 'nearest', fit: 'fill' }).png().toBuffer()) }
  write('models/blocks.webp', await sharp({ create: { width: 128, height: 128 * slots.length, channels: 3, background: '#fff' } }).composite(strip.map((input, i) => ({ input, left: 0, top: i * 128 }))).webp({ lossless: true }).toBuffer())
  write('models/plants.webp', await sharp(`${SRC}/SourceArt/Redesign/Textures/T_RD_plants.png`).webp({ lossless: true }).toBuffer())
  write('models/noise.bin', gz(await sharp(`${SRC}/SourceArt/Redesign/Textures/T_RD_noise.png`).ensureAlpha().raw().toBuffer()))
  write('models/models.bin', gz(Buffer.concat(bins)))
  write('models/models.json', Buffer.from(JSON.stringify({ slots, packed: 1, models: index })))
}
