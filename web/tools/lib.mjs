import fs from 'node:fs'
import path from 'node:path'
import zlib from 'node:zlib'
import { unzipSync } from 'fflate'

/** The Unreal checkout the art is read from (never written to). */
export const SRC = process.env.SR_SOURCE || 'C:/Dev/SRW-ue59'
/** The side copy where Tools/blender's generators wrote the base models that the repo only keeps as .uasset. */
export const GEN = process.env.SR_GENERATED || 'C:/Dev/SRWebBake'
export const OUT = path.resolve(import.meta.dirname, '../public')

export const readJson = (f) => JSON.parse(fs.readFileSync(f, 'utf8'))
export const gz = (buf) => zlib.gzipSync(buf, { level: 9 })
export function write(rel, data) {
  const f = path.join(OUT, rel)
  fs.mkdirSync(path.dirname(f), { recursive: true })
  fs.writeFileSync(f, data)
  console.log(`${rel}  ${(data.length / 1024).toFixed(0)} KB`)
}

/** numpy .npz -> {name: {shape, data}} (little-endian float32 / uint8 / int types) */
export function readNpz(file) {
  const out = {}
  const z = unzipSync(new Uint8Array(fs.readFileSync(file)))
  const types = { f4: Float32Array, f8: Float64Array, u1: Uint8Array, i1: Int8Array, b1: Uint8Array, u2: Uint16Array, i2: Int16Array, i4: Int32Array }
  for (const [name, b] of Object.entries(z)) {
    const v1 = b[6] === 1
    const len = v1 ? b[8] | (b[9] << 8) : new DataView(b.buffer, b.byteOffset).getUint32(8, true)
    const start = (v1 ? 10 : 12) + len
    const head = Buffer.from(b.slice(v1 ? 10 : 12, start)).toString('latin1')
    const T = types[/'descr':\s*'[<|=]?(\w\d)'/.exec(head)[1]]
    if (/'fortran_order':\s*True/.test(head)) throw new Error('fortran order: ' + name)
    const shape = /'shape':\s*\(([^)]*)\)/.exec(head)[1].split(',').filter((s) => s.trim()).map(Number)
    out[name.replace(/\.npy$/, '')] = { shape, data: new T(b.slice(start).buffer) }
  }
  return out
}

const COMP = { 5120: Int8Array, 5121: Uint8Array, 5122: Int16Array, 5123: Uint16Array, 5125: Uint32Array, 5126: Float32Array }
const NUM = { SCALAR: 1, VEC2: 2, VEC3: 3, VEC4: 4 }

/** .gltf + .bin or .glb -> [{slot, pos, nor, uv, col (linear, 4 per vertex), idx}] in glTF axes (Y up, as three.js) */
export function readGltf(file) {
  let j, bin
  const raw = fs.readFileSync(file)
  if (file.endsWith('.glb')) {
    const n = raw.readUInt32LE(12)
    j = JSON.parse(raw.subarray(20, 20 + n).toString())
    bin = raw.subarray(20 + n + 8)
  } else {
    j = JSON.parse(raw.toString())
    bin = fs.readFileSync(path.join(path.dirname(file), decodeURIComponent(j.buffers[0].uri)))
  }
  const acc = (i) => {
    const a = j.accessors[i], v = j.bufferViews[a.bufferView], T = COMP[a.componentType], n = NUM[a.type]
    const stride = v.byteStride || T.BYTES_PER_ELEMENT * n
    const base = (v.byteOffset || 0) + (a.byteOffset || 0)
    const out = new Float32Array(a.count * n)
    const dv = new DataView(bin.buffer, bin.byteOffset)
    const get = { 5120: 'getInt8', 5121: 'getUint8', 5122: 'getInt16', 5123: 'getUint16', 5125: 'getUint32', 5126: 'getFloat32' }[a.componentType]
    const integer = a.componentType !== 5126
    const max = { 5121: 255, 5123: 65535, 5120: 127, 5122: 32767 }[a.componentType]
    const norm = a.normalized && integer
    const res = a.type === 'SCALAR' && !norm ? new Uint32Array(a.count) : out
    for (let k = 0; k < a.count; k++) for (let c = 0; c < n; c++) {
      const x = dv[get](base + k * stride + c * T.BYTES_PER_ELEMENT, true)
      res[k * n + c] = norm ? x / max : x
    }
    return { data: res, n, count: a.count }
  }
  const prims = []
  for (const node of j.nodes) {
    if (node.mesh == null) continue
    const t = node.translation || [0, 0, 0]
    if (node.rotation || node.scale || node.matrix) {
      const r = node.rotation || [0, 0, 0, 1], s = node.scale || [1, 1, 1]
      if (node.matrix || Math.abs(r[3]) < 0.9999 || s.some((x) => Math.abs(x - 1) > 1e-4)) throw new Error('transformed node in ' + file)
    }
    for (const p of j.meshes[node.mesh].primitives) {
      const P = acc(p.attributes.POSITION), N = acc(p.attributes.NORMAL)
      const uv = p.attributes.TEXCOORD_0 != null ? acc(p.attributes.TEXCOORD_0).data : null
      const uv1 = p.attributes.TEXCOORD_1 != null ? acc(p.attributes.TEXCOORD_1).data : null
      const C = p.attributes.COLOR_0 != null ? acc(p.attributes.COLOR_0) : null
      const col = new Float32Array(P.count * 4).fill(1)
      if (C) for (let k = 0; k < P.count; k++) for (let c = 0; c < C.n; c++) col[k * 4 + c] = C.data[k * C.n + c]
      const pos = P.data
      if (t.some((x) => x)) for (let k = 0; k < P.count; k++) for (let c = 0; c < 3; c++) pos[k * 3 + c] += t[c]
      const idx = p.indices != null ? acc(p.indices).data : Uint32Array.from({ length: P.count }, (_, i) => i)
      prims.push({ slot: (j.materials?.[p.material]?.name || 'paint').replace(/\.\d+$/, ''), pos, nor: N.data, uv, uv1, col, idx })
    }
  }
  return prims
}
