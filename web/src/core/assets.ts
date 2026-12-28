import * as THREE from 'three'
import { GameMap } from './map.ts'
import { Models } from '../render/models.ts'
import type { SwayFile } from '../render/cloth.ts'
import type { RockIndex } from '../render/rocks.ts'

const BASE = import.meta.env.BASE_URL
async function bytes(url: string, on: (n: number) => void): Promise<Uint8Array> {
  const r = await fetch(BASE + url)
  if (!r.ok || !r.body) throw new Error(`${url}: ${r.status}`)
  const rd = r.body.getReader(), parts: Uint8Array[] = []
  let n = 0
  for (;;) { const { done, value } = await rd.read(); if (done) break; parts.push(value); n += value.length; on(value.length) }
  const out = new Uint8Array(n); let o = 0; for (const p of parts) { out.set(p, o); o += p.length }
  return out
}
async function unzip(b: Uint8Array): Promise<Uint8Array> {
  if (b[0] !== 0x1f || b[1] !== 0x8b) return b           // (a server that says it is gzip has the browser unpack it already)
  return new Uint8Array(await new Response(new Blob([b as BlobPart]).stream().pipeThrough(new DecompressionStream('gzip'))).arrayBuffer())
}
const json = async <T>(u: string) => (await (await fetch(BASE + u)).json()) as T
async function bitmap(b: Uint8Array) { return createImageBitmap(new Blob([b as BlobPart], { type: 'image/webp' }), { premultiplyAlpha: 'none', colorSpaceConversion: 'none' }) }
function pixels(img: ImageBitmap) { const c = new OffscreenCanvas(img.width, img.height), g = c.getContext('2d', { willReadFrequently: true })!; g.drawImage(img, 0, 0); return g.getImageData(0, 0, img.width, img.height).data }
function freeTexOnUpload(t: THREE.DataTexture | THREE.DataArrayTexture) {
  let done = false
  t.onUpdate = () => {
    if (done) return
    done = true
    ;(t.image as { data: Uint8Array | null }).data = null
    t.onUpdate = null
  }
}

export interface Assets { map: GameMap; models: Models; scatter: Uint8Array; blocks: THREE.DataArrayTexture; plants: THREE.DataTexture; paint: THREE.DataTexture[]; floor: { n: number; data: Uint8Array }; grain: THREE.DataTexture; rock: { index: RockIndex; bytes: Uint8Array }; thumb: string }

/** everything a battle needs; `on` hears how far it is (0..1) */
export async function loadMap(key: string, on: (f: number) => void): Promise<Assets> {
  const dir = `maps/${key}/`, TOTAL = 9_200_000
  let got = 0
  const step = (n: number) => on(Math.min(0.99, (got += n) / TOTAL))
  const [mj2, mb2, meta, mj, h, w, sc, p1, p2, p3, mb, bl, pl, ri, rk, gr] = await Promise.all([
    // (what was baked later lies in a file of its own: tools/bake-models.mjs --extra)
    json<Pick<ConstructorParameters<typeof Models>[0], 'models'>>('models/build.json'), bytes('models/build.bin', step).then(unzip),
    json<ConstructorParameters<typeof GameMap>[0]>(dir + 'map.json'), json<ConstructorParameters<typeof Models>[0]>('models/models.json'),
    bytes(dir + 'height.bin', step).then(unzip), bytes(dir + 'water.bin', step).then(unzip), bytes(dir + 'scatter.bin', step).then(unzip),
    bytes(dir + 'paint1.webp', step).then(bitmap), bytes(dir + 'paint2.webp', step).then(bitmap), bytes(dir + 'paint3.webp', step).then(bitmap), bytes('models/models.bin', step).then(unzip),
    bytes('models/blocks.webp', step).then(bitmap), bytes('models/plants.webp', step).then(bitmap),
    json<RockIndex>(dir + 'rock.json'), bytes(dir + 'rock.bin', step).then(unzip), bytes('models/noise.bin', step).then(unzip),
  ])
  const all = new Uint8Array(mb.length + mb2.length); all.set(mb); all.set(mb2, mb.length)
  for (const m of Object.values(mj2.models)) for (const l of m.lods) if (!l.hd) l.o += mb.length
  Object.assign(mj.models, mj2.models)
  const layers = bl.height / bl.width, blocks = new THREE.DataArrayTexture(new Uint8Array(pixels(bl).buffer), bl.width, bl.width, layers)
  bl.close()
  blocks.format = THREE.RGBAFormat; blocks.colorSpace = THREE.SRGBColorSpace; blocks.wrapS = blocks.wrapT = THREE.RepeatWrapping
  blocks.magFilter = THREE.NearestFilter; blocks.minFilter = THREE.LinearMipmapLinearFilter; blocks.generateMipmaps = true; blocks.anisotropy = 4; blocks.needsUpdate = true
  freeTexOnUpload(blocks)
  // (the empty parts of the plant sheet take their neighbours' green, or the cards' edges go black)
  const px = pixels(pl), n = pl.width
  pl.close()
  for (let pass = 0; pass < 6; pass++) { const was = px.slice(); for (let y = 0; y < n; y++) for (let x = 0; x < n; x++) { const o = (y * n + x) * 4; if (was[o] + was[o + 1] + was[o + 2] > 8) continue; for (const [a, b] of [[1, 0], [-1, 0], [0, 1], [0, -1]]) { const X = x + a, Y = y + b; if (X < 0 || Y < 0 || X >= n || Y >= n) continue; const q = (Y * n + X) * 4; if (was[q] + was[q + 1] + was[q + 2] > 8) { px[o] = was[q]; px[o + 1] = was[q + 1]; px[o + 2] = was[q + 2]; break } } } }
  const plants = new THREE.DataTexture(new Uint8Array(px.buffer), n, n, THREE.RGBAFormat)
  plants.colorSpace = THREE.SRGBColorSpace; plants.magFilter = THREE.NearestFilter; plants.minFilter = THREE.LinearMipmapLinearFilter; plants.generateMipmaps = true; plants.needsUpdate = true
  freeTexOnUpload(plants)
  const grain = new THREE.DataTexture(new Uint8Array(gr), 128, 128, THREE.RGBAFormat)
  grain.wrapS = grain.wrapT = THREE.RepeatWrapping; grain.magFilter = THREE.NearestFilter; grain.minFilter = THREE.LinearMipmapLinearFilter; grain.generateMipmaps = true; grain.needsUpdate = true
  freeTexOnUpload(grain)
  // Pack 3 RGB terrain paint masks (8 used channels) into 2 RGBA GPU textures -> saves 44 MB VRAM & 1 texture fetch/pixel.
  const pw = p1.width, ph = p1.height
  const cv = new OffscreenCanvas(pw, ph), g = cv.getContext('2d', { willReadFrequently: true })!
  g.drawImage(p1, 0, 0); const d1 = g.getImageData(0, 0, pw, ph).data; p1.close()
  g.drawImage(p2, 0, 0); const d2 = g.getImageData(0, 0, pw, ph).data; p2.close()
  g.drawImage(p3, 0, 0); const d3 = g.getImageData(0, 0, pw, ph).data; p3.close()
  cv.width = cv.height = 1
  for (let i = 0, end = pw * ph * 4; i < end; i += 4) { d1[i + 3] = d3[i]; d2[i + 3] = d3[i + 1] }
  // (gravel and cobble = 1, bare earth and paths = 2, a quarter as fine: what a step sounds like and what dust it gives; row 0 = south)
  const fn = pw >> 2, floor = { n: fn, data: new Uint8Array(fn * fn) }
  for (let j = 0; j < fn; j++) for (let i = 0; i < fn; i++) { const o = ((j * 4 + 2) * pw + i * 4 + 2) * 4; floor.data[j * fn + i] = d1[o + 2] + d2[o] > 127 ? 1 : d1[o] + d1[o + 1] > 127 ? 2 : 0 }
  const paint = [d1, d2].map((data) => {
    const t = new THREE.DataTexture(new Uint8Array(data.buffer), pw, ph, THREE.RGBAFormat)
    t.flipY = false; t.magFilter = THREE.LinearFilter; t.minFilter = THREE.LinearMipmapLinearFilter; t.generateMipmaps = true; t.needsUpdate = true
    freeTexOnUpload(t)
    return t
  })
  on(1)
  const models = new Models(mj, all.buffer)
  // (how free each piece of cloth is to wave: small, and nothing waits for it but the cloth)
  models.cloth.load(await json<SwayFile>('models/sway.json').catch(() => ({ cell: 0.25, models: {} })))
  return { map: new GameMap(meta, h, w), models, scatter: sc, blocks, plants, paint, floor, grain, rock: { index: ri, bytes: rk }, thumb: BASE + dir + 'thumb.webp' }
}
/** for the fine levels, once the battle is on the screen */
export const fetchFine = (url: string) => bytes(url, () => {}).then(unzip)
