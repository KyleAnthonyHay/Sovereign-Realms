// Rebuilds a mesh out of plain cubes on a coarser grid (after Tools/blender/assets/voxel_lods.py): the surface is
// sampled, cells it covers become solid, the outside is flooded, and only faces the outside can see are kept, joined
// into rectangles where slot and tint agree.
const DIRS = [[1, 0, 0], [-1, 0, 0], [0, 1, 0], [0, -1, 0], [0, 0, 1], [0, 0, -1]]

/** prims: [{slotId, pos, nor, col, idx}] -> quads [{d, p: [[x,y,z] x4], slot, tint:[r,g,b], sway}] */
export function voxelize(prims, cell, { cover = 0.3, tol = 0.09, origin = null } = {}) {
  let lo = [1e9, 1e9, 1e9], hi = [-1e9, -1e9, -1e9]
  for (const p of prims) for (let i = 0; i < p.pos.length; i++) { const c = i % 3; if (p.pos[i] < lo[c]) lo[c] = p.pos[i]; if (p.pos[i] > hi[c]) hi[c] = p.pos[i] }
  // (the grid lies on multiples of the cell, so walls of the model's own voxels stay on cube edges)
  const o = lo.map((x, c) => Math.floor((x - (origin?.[c] || 0)) / cell - 1.001) * cell + (origin?.[c] || 0))
  const D = hi.map((x, c) => Math.ceil((x - o[c]) / cell + 1.001) + 1)
  const n = D[0] * D[1] * D[2]
  if (n > 9e7) throw new Error('grid too big ' + D)
  const at = (x, y, z) => x + D[0] * (y + D[1] * z)
  const cells = new Map()
  const e1 = [0, 0, 0], e2 = [0, 0, 0], P = [0, 0, 0]
  for (const p of prims) {
    const { pos, col, idx, slotId } = p
    for (let t = 0; t < idx.length; t += 3) {
      const a = idx[t], b = idx[t + 1], c = idx[t + 2]
      for (let k = 0; k < 3; k++) { e1[k] = pos[b * 3 + k] - pos[a * 3 + k]; e2[k] = pos[c * 3 + k] - pos[a * 3 + k] }
      const nx = e1[1] * e2[2] - e1[2] * e2[1], ny = e1[2] * e2[0] - e1[0] * e2[2], nz = e1[0] * e2[1] - e1[1] * e2[0]
      const L = Math.hypot(nx, ny, nz)
      if (L < 1e-12) continue
      const un = [nx / L, ny / L, nz / L], area = L / 2
      const m = Math.min(400, Math.max(1, Math.ceil(Math.max(Math.hypot(...e1), Math.hypot(...e2)) / (cell * 0.3))))
      const w = area / ((m * (m + 1)) / 2) / (cell * cell)
      const ax = Math.abs(un[0]), ay = Math.abs(un[1]), az = Math.abs(un[2])
      const d = ax > ay && ax > az ? (un[0] > 0 ? 0 : 1) : ay > az ? (un[1] > 0 ? 2 : 3) : un[2] > 0 ? 4 : 5
      for (let i = 0; i < m; i++) for (let j = 0; j < m - i; j++) {
        const u = (i + 1 / 3) / m, v = (j + 1 / 3) / m
        for (let k = 0; k < 3; k++) P[k] = Math.floor((pos[a * 3 + k] + e1[k] * u + e2[k] * v - un[k] * cell * 0.12 - o[k]) / cell)
        const key = at(P[0], P[1], P[2])
        let q = cells.get(key)
        if (!q) cells.set(key, (q = { w: 0, f: Array.from({ length: 6 }, () => null) }))
        q.w += w
        let g = q.f[d] || (q.f[d] = { w: 0, r: 0, g: 0, b: 0, a: 0, s: new Map() })
        g.w += w
        const wa = 1 - u - v
        g.r += w * (col[a * 4] * wa + col[b * 4] * u + col[c * 4] * v)
        g.g += w * (col[a * 4 + 1] * wa + col[b * 4 + 1] * u + col[c * 4 + 1] * v)
        g.b += w * (col[a * 4 + 2] * wa + col[b * 4 + 2] * u + col[c * 4 + 2] * v)
        g.a += w * (col[a * 4 + 3] * wa + col[b * 4 + 3] * u + col[c * 4 + 3] * v)
        g.s.set(slotId, (g.s.get(slotId) || 0) + w)
      }
    }
  }
  const state = new Uint8Array(n)                               // 1 solid, 2 outside
  for (const [k, q] of cells) if (q.w >= cover) state[k] = 1
  const stack = [0]
  state[0] = 2
  while (stack.length) {
    const k = stack.pop(), x = k % D[0], y = ((k / D[0]) | 0) % D[1], z = (k / (D[0] * D[1])) | 0
    for (const [dx, dy, dz] of DIRS) {
      const X = x + dx, Y = y + dy, Z = z + dz
      if (X < 0 || Y < 0 || Z < 0 || X >= D[0] || Y >= D[1] || Z >= D[2]) continue
      const kk = at(X, Y, Z)
      if (!state[kk]) { state[kk] = 2; stack.push(kk) }
    }
  }
  const faces = Array.from({ length: 6 }, () => new Map())      // per direction: layer -> {u,v} -> face
  for (const [k, q] of cells) {
    if (state[k] !== 1) continue
    const c = [k % D[0], ((k / D[0]) | 0) % D[1], (k / (D[0] * D[1])) | 0]
    let all = null
    for (let d = 0; d < 6; d++) {
      const X = c[0] + DIRS[d][0], Y = c[1] + DIRS[d][1], Z = c[2] + DIRS[d][2]
      if (state[at(X, Y, Z)] !== 2) continue
      let g = q.f[d]
      if (!g || g.w < 0.08) {
        if (!all) {
          all = { w: 0, r: 0, g: 0, b: 0, a: 0, s: new Map() }
          for (const e of q.f) if (e) { all.w += e.w; all.r += e.r; all.g += e.g; all.b += e.b; all.a += e.a; for (const [s, w] of e.s) all.s.set(s, (all.s.get(s) || 0) + w) }
        }
        g = all
      }
      let slot = 0, best = -1
      for (const [s, w] of g.s) if (w > best) { best = w; slot = s }
      const ax = d >> 1, layer = c[ax], m = faces[d].get(layer) || faces[d].set(layer, new Map()).get(layer)
      const u = c[(ax + 1) % 3], v = c[(ax + 2) % 3]
      m.set(u + v * 4096, { u, v, slot, r: Math.sqrt(g.r / g.w), g: Math.sqrt(g.g / g.w), b: Math.sqrt(g.b / g.w), a: g.a / g.w })
    }
  }
  const quads = []
  const like = (A, B) => A.slot === B.slot && Math.abs(A.r - B.r) < tol && Math.abs(A.g - B.g) < tol && Math.abs(A.b - B.b) < tol
  for (let d = 0; d < 6; d++) for (const [layer, m] of faces[d]) {
    const list = [...m.values()].sort((A, B) => A.v - B.v || A.u - B.u), done = new Set()
    for (const f of list) {
      if (done.has(f)) continue
      let w = 1, h = 1
      const take = [f]
      for (; ;) { const g = m.get(f.u + w + f.v * 4096); if (!g || done.has(g) || !like(f, g)) break; take.push(g); w++ }
      grow: for (; ;) {
        const row = []
        for (let i = 0; i < w; i++) { const g = m.get(f.u + i + (f.v + h) * 4096); if (!g || done.has(g) || !like(f, g)) break grow; row.push(g) }
        take.push(...row); h++
      }
      const s = [0, 0, 0, 0]
      for (const g of take) { done.add(g); s[0] += g.r * g.r; s[1] += g.g * g.g; s[2] += g.b * g.b; s[3] += g.a }
      const ax = d >> 1, U = (ax + 1) % 3, V = (ax + 2) % 3, pos = d % 2 === 0
      const pt = (u, v) => { const p = [0, 0, 0]; p[ax] = o[ax] + (layer + (pos ? 1 : 0)) * cell; p[U] = o[U] + u * cell; p[V] = o[V] + v * cell; return p }
      const q = [pt(f.u, f.v), pt(f.u + w, f.v), pt(f.u + w, f.v + h), pt(f.u, f.v + h)]
      quads.push({ n: DIRS[d], p: pos ? q : q.reverse(), slot: f.slot, tint: s.slice(0, 3).map((x) => x / take.length), sway: s[3] / take.length })
    }
  }
  return quads
}

/** The mesh as it is, for models already light enough. */
export function plain(prims) {
  const v = [], idx = []
  for (const p of prims) {
    const base = v.length
    for (let i = 0; i < p.pos.length / 3; i++) v.push({ p: [p.pos[i * 3], p.pos[i * 3 + 1], p.pos[i * 3 + 2]], n: [p.nor[i * 3], p.nor[i * 3 + 1], p.nor[i * 3 + 2]], slot: p.slotId, tint: [p.col[i * 4], p.col[i * 4 + 1], p.col[i * 4 + 2]], uv: p.uv ? [p.uv[i * 2], p.uv[i * 2 + 1]] : null })
    for (const i of p.idx) idx.push(base + i)
  }
  return { v, idx }
}
export function fromQuads(quads) {
  const v = [], idx = []
  for (const q of quads) {
    const b = v.length
    for (const p of q.p) v.push({ p, n: q.n, slot: q.slot, tint: q.tint })
    idx.push(b, b + 1, b + 2, b, b + 2, b + 3)
  }
  return { v, idx }
}

/** The mesh exactly as it is, with flat neighbours of one slot and (nearly) one tint joined into larger rectangles. */
export function tidy(prims, tol = 0.02) {
  const rects = new Map(), v = [], idx = [], Q = 5000, stat = { tris: 0, odd: 0 }
  const like = (a, b) => Math.abs(a.t[0] - b.t[0]) < tol && Math.abs(a.t[1] - b.t[1]) < tol && Math.abs(a.t[2] - b.t[2]) < tol
  for (const p of prims) {
    const P = (i, c) => p.pos[i * 3 + c], C = (i, c) => Math.sqrt(Math.max(0, p.col[i * 4 + c])), own = new Map()
    const keep = (t) => {
      for (let k = 0; k < 3; k++) { const i = p.idx[t + k]; let o = own.get(i); if (o === undefined) { own.set(i, (o = v.length)); v.push({ p: [P(i, 0), P(i, 1), P(i, 2)], n: [p.nor[i * 3], p.nor[i * 3 + 1], p.nor[i * 3 + 2]], slot: p.slotId, tint: [p.col[i * 4], p.col[i * 4 + 1], p.col[i * 4 + 2]] }) } idx.push(o) }
      stat.odd++
    }
    stat.tris += p.idx.length / 3
    for (let t = 0; t < p.idx.length; t += 3) {
      const a = [p.idx[t], p.idx[t + 1], p.idx[t + 2]], b = t + 5 < p.idx.length ? [p.idx[t + 3], p.idx[t + 4], p.idx[t + 5]] : null
      const n = [0, 1, 2].map((c) => p.nor[a[0] * 3 + c]), ax = n.findIndex((x) => Math.abs(x) > 0.999)
      if (!b || ax < 0 || Math.abs(p.nor[b[0] * 3 + ax] - n[ax]) > 0.01) { keep(t); continue }
      const all = [...new Set([...a, ...b])], U = (ax + 1) % 3, V = (ax + 2) % 3
      const us = all.map((i) => Math.round(P(i, U) * Q)), vs = all.map((i) => Math.round(P(i, V) * Q)), w = Math.round(P(a[0], ax) * Q)
      const u0 = Math.min(...us), u1 = Math.max(...us), v0 = Math.min(...vs), v1 = Math.max(...vs)
      const key = new Set(all.map((_, i) => us[i] + ',' + vs[i])), S = (u1 - u0) * (v1 - v0)
      const area = (T) => (Math.abs((P(T[1], U) - P(T[0], U)) * (P(T[2], V) - P(T[0], V)) - (P(T[1], V) - P(T[0], V)) * (P(T[2], U) - P(T[0], U))) / 2) * Q * Q
      const flat = all.every((i) => Math.abs(P(i, ax) * Q - w) < 2) && key.size === 4 && us.every((x) => x === u0 || x === u1) && vs.every((x) => x === v0 || x === v1) && Math.abs(area(a) + area(b) - S) < 4 + 0.02 * S
      const tint = [0, 1, 2].map((c) => all.reduce((s, i) => s + C(i, c), 0) / all.length)
      if (!flat || !all.every((i) => [0, 1, 2].every((c) => Math.abs(C(i, c) - tint[c]) < 0.03))) { keep(t); continue }
      const g = `${ax}|${n[ax] > 0 ? 1 : 0}|${w}|${p.slotId}`
      let l = rects.get(g); if (!l) rects.set(g, (l = []))
      l.push({ u0, u1, v0, v1, t: tint, a: S }); t += 3
    }
  }
  const join = (l, a0, a1, b0, b1) => {                       // run along a, where b agrees
    l.sort((x, y) => x[b0] - y[b0] || x[b1] - y[b1] || x[a0] - y[a0])
    const out = []
    for (const r of l) {
      const q = out[out.length - 1]
      if (q && q[b0] === r[b0] && q[b1] === r[b1] && Math.abs(q[a1] - r[a0]) < 2 && like(q, r)) { const A = q.a + r.a; for (let c = 0; c < 3; c++) q.t[c] = (q.t[c] * q.a + r.t[c] * r.a) / A; q.a = A; q[a1] = r[a1] } else out.push(r)
    }
    return out
  }
  for (const [g, l0] of rects) {
    let l = l0, was
    do { was = l.length; l = join(l, 'u0', 'u1', 'v0', 'v1'); l = join(l, 'v0', 'v1', 'u0', 'u1') } while (l.length < was)
    const [ax, pos, w, slot] = g.split('|').map(Number), U = (ax + 1) % 3, V = (ax + 2) % 3, n = [0, 0, 0]; n[ax] = pos ? 1 : -1
    for (const r of l) {
      const b = v.length, pt = (x, y) => { const q = [0, 0, 0]; q[ax] = w / Q; q[U] = x / Q; q[V] = y / Q; return q }
      let q = [pt(r.u0, r.v0), pt(r.u1, r.v0), pt(r.u1, r.v1), pt(r.u0, r.v1)]; if (!pos) q = q.reverse()
      for (const x of q) v.push({ p: x, n, slot, tint: r.t.map((y) => y * y) })
      idx.push(b, b + 1, b + 2, b, b + 2, b + 3)
    }
  }
  stat.out = idx.length / 3
  return { v, idx, stat }
}
