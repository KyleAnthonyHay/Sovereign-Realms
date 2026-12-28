// Making the original meshes light without changing how they look: faces nobody can see go, and far levels are
// simplified with the tilted bricks kept (cubes on a grid would lose them).
import * as THREE from 'three'
import { MeshBVH } from 'three-mesh-bvh'
import { MeshoptSimplifier as S } from 'meshoptimizer'
await S.ready
const RAYS = Array.from({ length: 56 }, (_, i) => { const y = 1 - (2 * (i + 0.5)) / 56, r = Math.sqrt(1 - y * y), a = i * 2.39996; return new THREE.Vector3(Math.cos(a) * r, y, Math.sin(a) * r) })

/** drops every triangle from which no ray leaves the mesh. `down`: rays into the ground do not count as leaving.
 *  `rooms`: the other way round, only what was dropped so and looks into a room at least that many metres deep */
export function hollow(l, { down = -1, rooms = 0 } = {}) {
  const pos = new Float32Array(l.v.length * 3)
  l.v.forEach((v, i) => pos.set(v.p, i * 3))
  const g = new THREE.BufferGeometry(); g.setAttribute('position', new THREE.BufferAttribute(pos, 3)); g.setIndex([...Array(l.idx.length).keys()].map((i) => l.idx[i]))
  const bvh = new MeshBVH(g, { indirect: true }), ray = new THREE.Ray(), a = new THREE.Vector3(), b = new THREE.Vector3(), c = new THREE.Vector3(), n = new THREE.Vector3(), idx = []
  const W = [[1 / 3, 1 / 3, 1 / 3], [0.9, 0.05, 0.05], [0.05, 0.9, 0.05], [0.05, 0.05, 0.9], [0.48, 0.48, 0.04], [0.48, 0.04, 0.48], [0.04, 0.48, 0.48]]
  for (let t = 0; t < l.idx.length; t += 3) {
    a.fromArray(pos, l.idx[t] * 3); b.fromArray(pos, l.idx[t + 1] * 3); c.fromArray(pos, l.idx[t + 2] * 3)
    n.subVectors(b, a).cross(ray.direction.subVectors(c, a)); if (n.lengthSq() < 1e-16) continue
    n.normalize()
    let seen = false, room = false
    out: for (const w of W) {
      for (const r of RAYS) {
        if (r.dot(n) < 0.05 || r.y < down) continue
        ray.origin.set(0, 0, 0).addScaledVector(a, w[0]).addScaledVector(b, w[1]).addScaledVector(c, w[2]).addScaledVector(n, 4e-4); ray.direction.copy(r)
        const hit = bvh.raycastFirst(ray, THREE.DoubleSide)
        if (!hit) { seen = true; break out }
        if (rooms && hit.distance > rooms) room = true
      }
    }
    if (rooms ? room && !seen : seen) idx.push(l.idx[t], l.idx[t + 1], l.idx[t + 2])
  }
  return pack({ v: l.v, idx })
}
function pack(l) { const m = new Map(), v = [], idx = l.idx.map((i) => { let o = m.get(i); if (o === undefined) { m.set(i, (o = v.length)); v.push(l.v[i]) } return o }); return { v, idx } }

/** fewer triangles within `err` metres of the original, flat faced */
export function simpler(l, err) {
  const out = { v: [], idx: [] }, slots = new Map()
  for (let t = 0; t < l.idx.length; t += 3) { const s = l.v[l.idx[t]].slot; (slots.get(s) || slots.set(s, []).get(s)).push(l.idx[t], l.idx[t + 1], l.idx[t + 2]) }
  for (const [slot, id] of slots) {
    const weld = new Map(), pos = [], col = [], ix = new Uint32Array(id.length)
    id.forEach((i, k) => { const v = l.v[i], q = v.tint.map((x) => Math.sqrt(Math.max(0, x))), key = v.p.map((x) => Math.round(x * 4000)).join() + '|' + q.map((x) => Math.round(x * 24)).join(); let o = weld.get(key); if (o === undefined) { weld.set(key, (o = pos.length / 3)); pos.push(...v.p); col.push(...q) } ix[k] = o })
    const P = new Float32Array(pos), C = new Float32Array(col)
    const [r] = S.simplifyWithAttributes(ix, P, 3, C, 3, [0.05, 0.05, 0.05], null, 0, err, ['ErrorAbsolute', 'Prune'])
    const own = new Map(), a = new THREE.Vector3(), b = new THREE.Vector3(), c = new THREE.Vector3(), n = new THREE.Vector3()
    for (let t = 0; t < r.length; t += 3) {
      a.fromArray(P, r[t] * 3); b.fromArray(P, r[t + 1] * 3); c.fromArray(P, r[t + 2] * 3)
      n.subVectors(b, a).cross(c.sub(a)); if (n.lengthSq() < 1e-14) continue
      n.normalize()
      for (let k = 0; k < 3; k++) { const i = r[t + k], key = i + '|' + Math.round(n.x * 20) + ',' + Math.round(n.y * 20) + ',' + Math.round(n.z * 20); let o = own.get(key); if (o === undefined) { own.set(key, (o = out.v.length)); out.v.push({ p: [P[i * 3], P[i * 3 + 1], P[i * 3 + 2]], n: [n.x, n.y, n.z], slot, tint: [C[i * 3] ** 2, C[i * 3 + 1] ** 2, C[i * 3 + 2] ** 2] }) } out.idx.push(o) }
    }
  }
  return out
}

/** every brick without its bevels: a turned box where the piece is one, else the piece simplified. `min`: smaller bricks go */
export function bricks(l, { min = 0, err = 0.004 } = {}) {
  const weld = new Map(), par = [], id = l.v.map((v) => { const k = v.p.map((x) => Math.round(x * 4000)).join() + '|' + v.slot; let o = weld.get(k); if (o === undefined) { weld.set(k, (o = par.length)); par.push(o) } return o })
  const find = (x) => { while (par[x] !== x) x = par[x] = par[par[x]]; return x }
  for (let t = 0; t < l.idx.length; t += 3) { const a = find(id[l.idx[t]]); par[find(id[l.idx[t + 1]])] = a; par[find(id[l.idx[t + 2]])] = a }
  const by = new Map(); for (let t = 0; t < l.idx.length; t += 3) { const r = find(id[l.idx[t]]); (by.get(r) || by.set(r, []).get(r)).push(t) }
  const out = { v: [], idx: [], box: 0, rest: 0 }, A = new THREE.Vector3(), B = new THREE.Vector3(), C = new THREE.Vector3(), rest = []
  for (const ts of by.values()) {
    const dirs = []; let sum = 0
    for (const t of ts) {
      A.fromArray(l.v[l.idx[t]].p); B.fromArray(l.v[l.idx[t + 1]].p).sub(A); C.fromArray(l.v[l.idx[t + 2]].p).sub(A); B.cross(C)
      const a = B.length() / 2; if (a < 1e-10) continue; B.normalize(); sum += a
      const d = dirs.find((e) => Math.abs(e.n.dot(B)) > 0.992), s = d ? Math.sign(d.n.dot(B)) : 1, e = d || (dirs.push({ n: B.clone(), a: 0, c: [[0, 0, 0, 0], [0, 0, 0, 0]] }), dirs[dirs.length - 1])
      e.a += a; const q = e.c[s > 0 ? 0 : 1], tn = [0, 1, 2].map((k) => (l.v[l.idx[t]].tint[k] + l.v[l.idx[t + 1]].tint[k] + l.v[l.idx[t + 2]].tint[k]) / 3); q[0] += a * tn[0]; q[1] += a * tn[1]; q[2] += a * tn[2]; q[3] += a
    }
    if (!dirs.length) continue
    dirs.sort((x, y) => y.a - x.a)
    const u = dirs[0], v = dirs.find((d) => Math.abs(d.n.dot(u.n)) < 0.1)
    let ok = false
    if (v) {
      const ax = [u.n.clone(), v.n.clone().addScaledVector(u.n, -v.n.dot(u.n)).normalize()]; ax.push(new THREE.Vector3().crossVectors(ax[0], ax[1]))
      const lo = [1e9, 1e9, 1e9], hi = [-1e9, -1e9, -1e9]
      for (const t of ts) for (let k = 0; k < 3; k++) { A.fromArray(l.v[l.idx[t + k]].p); ax.forEach((e, c) => { const s = A.dot(e); lo[c] = Math.min(lo[c], s); hi[c] = Math.max(hi[c], s) }) }
      const S = hi.map((x, c) => x - lo[c]), full = 2 * (S[0] * S[1] + S[1] * S[2] + S[0] * S[2])
      if (Math.max(...S) < min) continue
      const flat = ax.map((e) => dirs.find((d) => Math.abs(d.n.dot(e)) > 0.99)), shown = flat.reduce((s, d) => s + (d ? d.a : 0), 0)
      // (its three pairs of faces make up nearly all of it, and it fills its box)
      if (shown > sum * 0.62 && sum > full * 0.72) {
        ok = true; out.box++
        const avg = [0, 0, 0, 0]; for (const d of dirs) for (const c of d.c) for (let k = 0; k < 4; k++) avg[k] += c[k]
        for (let c = 0; c < 3; c++) for (const s of [0, 1]) {
          const d = flat[c], same = d && d.n.dot(ax[c]) > 0 ? s === 1 : s === 0, q = d ? d.c[same ? 0 : 1] : null, tint = q && q[3] > 1e-9 ? [q[0] / q[3], q[1] / q[3], q[2] / q[3]] : [avg[0] / avg[3], avg[1] / avg[3], avg[2] / avg[3]]
          const U = (c + 1) % 3, V = (c + 2) % 3, n = ax[c].clone().multiplyScalar(s ? 1 : -1).toArray(), b = out.v.length
          const pt = (x, y) => new THREE.Vector3().addScaledVector(ax[c], s ? hi[c] : lo[c]).addScaledVector(ax[U], x).addScaledVector(ax[V], y).toArray()
          let P = [pt(lo[U], lo[V]), pt(hi[U], lo[V]), pt(hi[U], hi[V]), pt(lo[U], hi[V])]; if (!s) P = P.reverse()
          for (const p of P) out.v.push({ p, n, slot: l.v[l.idx[ts[0]]].slot, tint }); out.idx.push(b, b + 1, b + 2, b, b + 2, b + 3)
        }
      }
    }
    if (!ok) { out.rest++; for (const t of ts) rest.push(l.idx[t], l.idx[t + 1], l.idx[t + 2]) }
  }
  if (rest.length) { const s = simpler({ v: l.v, idx: rest }, err), b = out.v.length; out.v.push(...s.v); for (const i of s.idx) out.idx.push(b + i) }
  return out
}
