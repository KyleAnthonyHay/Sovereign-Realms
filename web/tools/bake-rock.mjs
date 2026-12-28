// The map's cliff stones, rubble and pebbles as they were made in Blender: every piece is a box, so each is kept as its
// place, size, turn and tint (20 bytes) and drawn as an instance. -> public/maps/<key>/rock.bin, rock.json
//   node tools/bake-rock.mjs perazim
import fs from 'node:fs'
import * as THREE from 'three'
import { SRC, gz, readGltf, write } from './lib.mjs'

const key = process.argv[2] || 'perazim', Name = key[0].toUpperCase() + key.slice(1), DIR = `${SRC}/SourceArt/Redesign/${Name}/`, HALF = 360, CH = 60, PER = (HALF * 2) / CH
const cells = Array.from({ length: PER * PER }, () => [])
let odd = 0, total = 0, tris = 0
const A = new THREE.Vector3(), B = new THREE.Vector3(), C = new THREE.Vector3(), m = new THREE.Matrix4(), q = new THREE.Quaternion()
function pieces(p, kind) {
  const n = p.pos.length / 3, weld = new Map(), par = [], id = new Int32Array(n)
  const find = (x) => { while (par[x] !== x) x = par[x] = par[par[x]]; return x }
  for (let i = 0; i < n; i++) { const k = `${Math.round(p.pos[i * 3] * 2000)},${Math.round(p.pos[i * 3 + 1] * 2000)},${Math.round(p.pos[i * 3 + 2] * 2000)}`; let o = weld.get(k); if (o === undefined) { weld.set(k, (o = par.length)); par.push(o) } id[i] = o }
  for (let t = 0; t < p.idx.length; t += 3) { const a = find(id[p.idx[t]]); par[find(id[p.idx[t + 1]])] = a; par[find(id[p.idx[t + 2]])] = a }
  const by = new Map()
  for (let t = 0; t < p.idx.length; t += 3) { const r = find(id[p.idx[t]]); (by.get(r) || by.set(r, []).get(r)).push(t) }
  tris += p.idx.length / 3
  for (const ts of by.values()) {
    const dirs = []
    let light = -1, tint = [1, 1, 1], sh = 0
    for (const t of ts) {
      const [i, j, k] = [p.idx[t], p.idx[t + 1], p.idx[t + 2]]
      A.fromArray(p.pos, i * 3); B.fromArray(p.pos, j * 3).sub(A); C.fromArray(p.pos, k * 3).sub(A)
      const area = B.cross(C).length() / 2, N = [p.nor[i * 3], p.nor[i * 3 + 1], p.nor[i * 3 + 2]]
      const d = dirs.find((e) => Math.abs(e.n[0] * N[0] + e.n[1] * N[1] + e.n[2] * N[2]) > 0.995)
      if (d) d.a += area; else dirs.push({ n: N, a: area })
      const l = p.col[i * 4] + p.col[i * 4 + 1] + p.col[i * 4 + 2]
      if (l > light) { light = l; tint = [p.col[i * 4], p.col[i * 4 + 1], p.col[i * 4 + 2]]; sh = p.col[i * 4 + 3] }
    }
    dirs.sort((x, y) => y.a - x.a)
    const u = new THREE.Vector3(...dirs[0].n), w = dirs.find((d) => Math.abs(u.dot(A.fromArray(d.n))) < 0.12)
    let ax = [u, w ? new THREE.Vector3(...w.n) : Math.abs(u.y) < 0.9 ? new THREE.Vector3(0, 1, 0) : new THREE.Vector3(1, 0, 0)]
    ax[1].addScaledVector(u, -ax[1].dot(u)).normalize(); ax.push(new THREE.Vector3().crossVectors(ax[0], ax[1]))
    // the axis nearest to up is the box's own up
    const up = [0, 1, 2].sort((a, b) => Math.abs(ax[b].y) - Math.abs(ax[a].y))[0], Y = ax[up].clone(); if (Y.y < 0) Y.negate()
    const X = ax[(up + 1) % 3].clone(), Z = new THREE.Vector3().crossVectors(X, Y)
    const lo = [1e9, 1e9, 1e9], hi = [-1e9, -1e9, -1e9]
    for (const t of ts) for (let k = 0; k < 3; k++) { A.fromArray(p.pos, p.idx[t + k] * 3); [X, Y, Z].forEach((e, c) => { const s = A.dot(e); lo[c] = Math.min(lo[c], s); hi[c] = Math.max(hi[c], s) }) }
    const size = hi.map((x, c) => Math.max(0.02, x - lo[c]))
    A.set(0, 0, 0); [X, Y, Z].forEach((e, c) => A.addScaledVector(e, (lo[c] + hi[c]) / 2))
    // (a face alone, lying against the wall: give it some body behind)
    q.setFromRotationMatrix(m.makeBasis(X, Y, Z))
    if (size[0] > 10.2 || size[1] > 20.4 || size[2] > 20.4) odd++
    total++
    const ci = Math.min(PER - 1, Math.max(0, Math.floor((A.x + HALF) / CH))), cj = Math.min(PER - 1, Math.max(0, Math.floor((-A.z + HALF) / CH)))
    cells[cj * PER + ci].push({ p: A.toArray(), size, q: q.toArray(), tint, sh, kind, big: size[0] * size[1] + size[1] * size[2] + size[0] * size[2] })
  }
}
for (const f of fs.readdirSync(DIR).filter((x) => /_(Facing|Scatter|Pebbles|TunnelRoofs)[\d_]*\.glb$/.test(x))) for (const p of readGltf(DIR + f)) pieces(p, /Pebbles/.test(f) ? 2 : /Scatter/.test(f) ? 1 : 0)
const out = Buffer.alloc(total * 20), index = []
let o = 0
cells.forEach((l, c) => {
  if (!l.length) return
  l.sort((a, b) => b.big - a.big)                             // (large ones first: far off only those are drawn)
  const lo = [1e9, 1e9, 1e9], hi = [-1e9, -1e9, -1e9]
  const n = [2.2, 0.7, 0.2].map((s) => { const k = l.findIndex((r) => r.big < s); return k < 0 ? l.length : k })
  index.push({ c, at: o / 20, n: l.length, far: n, lo, hi })
  for (const r of l) {
    const R = Math.hypot(...r.size) / 2; for (let k = 0; k < 3; k++) { lo[k] = Math.min(lo[k], +(r.p[k] - R).toFixed(1)); hi[k] = Math.max(hi[k], +(r.p[k] + R).toFixed(1)) }
    out.writeUInt16LE(Math.round((r.p[0] + HALF) * 91), o); out.writeUInt16LE(Math.round((r.p[2] + HALF) * 91), o + 2)
    out.writeUInt16LE(Math.round((r.p[1] + 10) * 256), o + 4); out[o + 6] = Math.round(Math.min(1, Math.max(0, r.sh)) * 255); out[o + 7] = r.kind
    const s = r.size.map((x) => Math.round(x * 100)); out.writeUInt32LE((Math.min(1023, s[0]) | (Math.min(2047, s[1]) << 10) | (Math.min(2047, s[2]) << 21)) >>> 0, o + 8)
    r.q.forEach((x, k) => out.writeInt8(Math.round(x * 127), o + 12 + k))
    r.tint.forEach((x, k) => (out[o + 16 + k] = Math.round(Math.sqrt(Math.min(1, Math.max(0, x))) * 255)))
    o += 20
  }
})
// words of one kind together pack better
const mix = Buffer.alloc(out.length); for (let k = 0; k < total; k++) for (let b = 0; b < 20; b++) mix[b * total + k] = out[k * 20 + b]
write(`maps/${key}/rock.bin`, gz(mix)); write(`maps/${key}/rock.json`, Buffer.from(JSON.stringify({ total, cell: CH, per: PER, chunks: index })))
console.log(`${tris} triangles -> ${total} boxes, ${odd} too long; far counts`, [0, 1, 2].map((k) => index.reduce((s, e) => s + e.far[k], 0)).join(' / '))
