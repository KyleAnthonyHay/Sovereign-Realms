// How free each corner of a model's cloth is to wave: 0 along the pole or the yard it hangs from, 1 at its loose end. The
// source models carry this in their cloth's vertex alpha (the original's M_VoxSway); tools/bake-sway.mjs keeps it as a field of
// 25 cm cells (public/models/sway.json), and here every cloth vertex takes its share by where it lies, into the spare byte of
// the vertex. A share that goes by the place alone keeps the corners of neighbouring cubes together. Sheets the bake joined
// into large rectangles are cut up again, or they would swing as boards.
export interface SwayFile { cell: number; models: Record<string, { o: number[]; d: string }> }
interface Field { o: number[]; at: Map<number, number> }

const PIECE = 0.5

export class Cloth {
  private cell = 0.25
  private fields = new Map<string, Field>()
  load(j: SwayFile) {
    this.cell = j.cell
    for (const n in j.models) { const m = j.models[n], s = atob(m.d), at = new Map<number, number>(); for (let i = 0; i < s.length; i += 4) at.set(s.charCodeAt(i) | (s.charCodeAt(i + 1) << 8) | (s.charCodeAt(i + 2) << 16), s.charCodeAt(i + 3)); this.fields.set(n, { o: m.o, at }) }
  }
  has(name: string) { return this.fields.has(name) }
  /** 0..255 at a place in the model's own axes */
  private share(f: Field, x: number, y: number, z: number) {
    const c = this.cell, gx = x / c - f.o[0] - 0.5, gy = y / c - f.o[1] - 0.5, gz = z / c - f.o[2] - 0.5, ix = Math.floor(gx), iy = Math.floor(gy), iz = Math.floor(gz)
    let sum = 0, w = 0
    for (let k = 0; k < 8; k++) {
      const X = ix + (k & 1), Y = iy + ((k >> 1) & 1), Z = iz + (k >> 2); if (X < 0 || Y < 0 || Z < 0 || X > 255 || Y > 255 || Z > 255) continue
      const v = f.at.get(X | (Y << 8) | (Z << 16)); if (v === undefined) continue
      const q = (1 - Math.abs(gx - X)) * (1 - Math.abs(gy - Y)) * (1 - Math.abs(gz - Z)) + 1e-4; sum += v * q; w += q
    }
    if (w) return sum / w
    // (a corner of a coarser cube, off the sheet: the nearest cell within two)
    let best = 0, bd = 9
    for (let Z = iz - 1; Z <= iz + 2; Z++) for (let Y = iy - 1; Y <= iy + 2; Y++) for (let X = ix - 1; X <= ix + 2; X++) {
      if (X < 0 || Y < 0 || Z < 0 || X > 255 || Y > 255 || Z > 255) continue
      const v = f.at.get(X | (Y << 8) | (Z << 16)); if (v === undefined) continue
      const d = (gx - X) ** 2 + (gy - Y) ** 2 + (gz - Z) ** 2; if (d < bd) { bd = d; best = v }
    }
    return best
  }
  /** the vertices and indices of one level with the cloth's shares written in, its large sheets cut into pieces */
  weigh(name: string, step: number, slot: number, v: Uint32Array, idx: Uint16Array | Uint32Array): { v: Uint32Array; idx: Uint16Array | Uint32Array } {
    const f = this.fields.get(name); if (!f) return { v, idx }
    const X = (i: number) => (v[i * 4] << 16) >> 16, Y = (i: number) => (v[i * 4] | 0) >> 16, Z = (i: number) => (v[i * 4 + 1] << 16) >> 16, isCloth = (i: number) => v[i * 4 + 1] >>> 24 === slot
    // cut: a quad of cloth (two triangles a, b, c / a, c, d as the bake writes them) longer than a piece along either side
    const n0 = v.length / 4, per = Math.max(1, Math.round(PIECE / step)), addV: number[] = [], addI: number[] = [], keep: number[] = []
    let cut = false
    for (let t = 0; t + 5 < idx.length || t < idx.length; t += 3) {
      const a = idx[t], b = idx[t + 1], c = idx[t + 2]
      if (t + 5 < idx.length && isCloth(a) && idx[t + 3] === a && idx[t + 4] === c) {
        const d = idx[t + 5], ux = X(b) - X(a), uy = Y(b) - Y(a), uz = Z(b) - Z(a), wx = X(d) - X(a), wy = Y(d) - Y(a), wz = Z(d) - Z(a)
        const nu = Math.ceil(Math.max(Math.abs(ux), Math.abs(uy), Math.abs(uz)) / per), nw = Math.ceil(Math.max(Math.abs(wx), Math.abs(wy), Math.abs(wz)) / per)
        // (a true rectangle only: c = a + u + w)
        if ((nu > 1 || nw > 1) && nu * nw <= 400 && X(c) === X(a) + ux + wx && Y(c) === Y(a) + uy + wy && Z(c) === Z(a) + uz + wz) {
          cut = true
          const base = n0 + addV.length / 4, w1 = v[a * 4 + 1] & 0xffff0000, w2 = v[a * 4 + 2], w3 = v[a * 4 + 3]
          for (let j = 0; j <= nw; j++) for (let i = 0; i <= nu; i++) { const x = X(a) + Math.round((ux * i) / nu + (wx * j) / nw), y = Y(a) + Math.round((uy * i) / nu + (wy * j) / nw), z = Z(a) + Math.round((uz * i) / nu + (wz * j) / nw); addV.push(((x & 0xffff) | ((y & 0xffff) << 16)) >>> 0, (w1 | (z & 0xffff)) >>> 0, w2, w3) }
          for (let j = 0; j < nw; j++) for (let i = 0; i < nu; i++) { const p = base + j * (nu + 1) + i; addI.push(p, p + 1, p + nu + 2, p, p + nu + 2, p + nu + 1) }
          t += 3; continue
        }
      }
      keep.push(a, b, c)
    }
    if (cut) {
      const nv = new Uint32Array(v.length + addV.length); nv.set(v); nv.set(addV, v.length)
      const total = keep.length + addI.length, ni = nv.length / 4 > 65535 ? new Uint32Array(total) : idx instanceof Uint32Array ? new Uint32Array(total) : new Uint16Array(total)
      ni.set(keep); ni.set(addI, keep.length); v = nv; idx = ni
    }
    for (let i = 0, n = v.length / 4; i < n; i++) if (isCloth(i)) v[i * 4 + 3] = ((v[i * 4 + 3] & 0xffffff) | (Math.round(this.share(f, X(i) * step, Y(i) * step, Z(i) * step)) << 24)) >>> 0
    return { v, idx }
  }
}
