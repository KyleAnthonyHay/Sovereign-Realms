// The harbours' finger piers and slips, by the rules of the Unreal project's Tools/ue/dress_harbours.py: two fingers beside
// the T pier, three slips round them, the widest water that is clear. Written into public/maps/<key>/map.json.
//   node tools/harbours.mjs perazim      (tools/bake-map.mjs calls it, too)
import fs from 'node:fs'
import zlib from 'node:zlib'
import { GameMap } from '../src/core/map.ts'

const T_HALF = 4.25, FING_HALF = 1.625, FING_LEN = 22, STERN = 27.5, LANE = 55
/** the walked piers of the maps that have one: the legs' corners, half their width, the deck's height */
const PIERS = { perazim: [{ team: 1, pts: [[43, -279], [58, -287], [53, -302], [73, -311]], hw: 2.2, z: 1 }] }

export function dress(key) {
  const dir = `public/maps/${key}`, meta = JSON.parse(fs.readFileSync(`${dir}/map.json`, 'utf8')), un = (f) => new Uint8Array(zlib.gunzipSync(fs.readFileSync(`${dir}/${f}`)))
  meta.props = meta.props.filter((p) => !p.d)
  delete meta.harbours
  const map = new GameMap(meta, un('height.bin'), un('water.bin'))
  meta.harbours = meta.ports.map((port) => {
    const a = (port.yaw * Math.PI) / 180, c = Math.round(Math.cos(a)), s = Math.round(Math.sin(a)), [ox, oy] = port.dock
    const at = (x, y) => [ox + x * c + y * s, oy + x * s - y * c]                          // x along the quay, y out to sea
    const local = (X, Y) => [(X - ox) * c + (Y - oy) * s, (X - ox) * s - (Y - oy) * c]
    const kind = (x, y) => { const [X, Y] = at(x, y), h = map.raw(X, Y); return h < 0.4 ? 'water' : Math.abs(h - 1) < 0.3 ? 'quay' : 'thing' }
    const all = (k, pts) => pts.every(([x, y]) => kind(x, y) === k)
    const cranes = meta.props.filter((p) => p.m === 'SM_Port_Crane').map((p) => local(p.p[0], p.p[1])).filter((p) => Math.abs(p[0]) < 60 && Math.abs(p[1]) < 45)
    const hut = meta.props.filter((p) => p.m === 'SM_Port_Warehouse').map((p) => local(p.p[0], p.p[1])).sort((p, q) => Math.abs(p[0]) - Math.abs(q[0]))[0]
    const side = hut && hut[0] < 0 ? -1 : 1
    const span = (pts, xs, ys) => { for (const x of xs) for (const y of ys) pts.push([x, y]); return pts }
    const YS = [1, 3.5, 6, 8.5, 11, 13.5, 16, 18.5, 21]
    let best = null
    // three berths if any width has them, else two (the narrow bay of Baal-Perazim's west harbour)
    for (const [need, W] of [3, 2].flatMap((n) => [12, 11, 10, 9].map((w) => [n, w]))) {
      const f1 = T_HALF + W + FING_HALF, pitch = W + 2 * FING_HALF, s0 = T_HALF + W / 2, outer = f1 + FING_HALF + W / 2, lay = []
      for (const d of [side, -side]) lay.push([[d * f1, d * (f1 + pitch)], [[d * s0, d * f1], [d * (s0 + pitch), d * f1], [d * (f1 + pitch + FING_HALF + W / 2), d * (f1 + pitch)]]])
      for (const d of [side, -side]) lay.push([[d * f1, -d * f1], [[d * s0, d * f1], [-d * s0, -d * f1], [d * outer, d * f1], [-d * outer, -d * f1]]])
      for (const [fingers, slips] of lay) {
        if (!fingers.every((x) => !cranes.some(([cx, cy]) => Math.abs(x - cx) < FING_HALF + 1.8 && cy > -3.6) && all('quay', span([], [x - 1.2, x, x + 1.2], [-0.6, -1.2])) && all('water', span([], [x - 1.6, x, x + 1.6], [...YS, FING_LEN + 0.5])))) continue
        const hw = W / 2 - 0.3
        const good = slips.filter(([q]) => all('water', [...span([], [q - hw, q - hw / 2, q, q + hw / 2, q + hw], [...YS, 23.5, 26, STERN]), ...span([], [q - 6, q, q + 6], [31, 37, 43, 49, LANE])]) && Math.hypot(q, 15) <= 44)
        if (good.length >= need && (!best || good.length > best.good.length)) best = { W, fingers, good }
      }
      if (best) break
    }
    if (!best) throw new Error('no two safe berths at the harbour of player ' + port.team)
    const deg = port.yaw, dir = (x, y) => [x * c + y * s, x * s - y * c], r = (v) => v.map((q) => Math.round(q * 1000) / 1000)
    // the decks one can walk on: the T pier's stem and head, the fingers, the pier to the wharf
    const decks = [[...at(0, 4.25), deg, 1.25, 4.5, 1], [...at(0, 10.7), deg, 4.2, 2.1, 1]]
    for (const x of best.fingers) {
      decks.push([...at(x, FING_LEN / 2), deg, 1.55, FING_LEN / 2 + 0.3, 1])
      meta.props.push({ m: 'SM_Port_PierLong', p: r([...at(x, 0), 1]), y: deg, s: 1, t: -1, d: 1 })
    }
    for (const x of [0, ...best.fingers]) for (const dx of [-2.5, 2.5]) meta.props.push({ m: 'SM_Port_Bollard', p: r([...at(x + dx, -0.55), 1]), y: deg + (dx > 0 ? 90 : -90), s: 1, t: -1, d: 1 })
    for (const P of PIERS[key] ?? []) if (P.team === port.team) for (let i = 0; i + 1 < P.pts.length; i++) {
      const [x0, y0] = P.pts[i], [x1, y1] = P.pts[i + 1], L = Math.hypot(x1 - x0, y1 - y0)
      decks.push([(x0 + x1) / 2, (y0 + y1) / 2, (Math.atan2(y1 - y0, x1 - x0) * 180) / Math.PI, L / 2 + P.hw, P.hw, P.z])
    }
    console.log(`player ${port.team}: slips ${best.W} m wide at ${best.good.map((q) => q[0])}, fingers at ${best.fingers}`)
    return {
      team: port.team, dock: port.dock, out: dir(0, 1), decks: decks.map(r),
      // a slip: the middle of its head on the quay's edge, half its width, its fingers' length, and which way its finger lies
      slips: best.good.map(([x, f]) => ({ head: r(at(x, 0)), out: dir(0, 1), hw: best.W / 2, len: FING_LEN, land: dir(Math.sign(f - x), 0) })),
    }
  })
  fs.writeFileSync(`${dir}/map.json`, JSON.stringify(meta))
}
if (process.argv[1]?.endsWith('harbours.mjs')) dress(process.argv[2] || 'perazim')
