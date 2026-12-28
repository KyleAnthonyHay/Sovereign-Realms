import * as THREE from 'three'
import { GameMap } from './map.ts'
import { Models } from '../render/models.ts'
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

export interface Assets { map: GameMap; models: Models; scatter: Uint8Array; blocks: THREE.DataArrayTexture; plants: THREE.DataTexture; paint: THREE.Texture[]; grain: THREE.DataTexture; rock: { index: RockIndex; bytes: Uint8Array }; thumb: string }

/** everything a battle needs; `on` hears how far it is (0..1) */
export async function loadMap(key: string, on: (f: number) => void): Promise<Assets> {
  const dir = `maps/${key}/`, TOTAL = 13_600_000
  let got = 0
  const step = (n: number) => on(Math.min(0.99, (got += n) / TOTAL))
  const [meta, mj, h, w, sc, p1, p2, p3, mb, bl, pl, ri, rk, gr] = await Promise.all([
    json<ConstructorParameters<typeof GameMap>[0]>(dir + 'map.json'), json<ConstructorParameters<typeof Models>[0]>('models/models.json'),
    bytes(dir + 'height.bin', step).then(unzip), bytes(dir + 'water.bin', step).then(unzip), bytes(dir + 'scatter.bin', step).then(unzip),
    bytes(dir + 'paint1.webp', step).then(bitmap), bytes(dir + 'paint2.webp', step).then(bitmap), bytes(dir + 'paint3.webp', step).then(bitmap), bytes('models/models.bin', step).then(unzip),
    bytes('models/blocks.webp', step).then(bitmap), bytes('models/plants.webp', step).then(bitmap),
    json<RockIndex>(dir + 'rock.json'), bytes(dir + 'rock.bin', step).then(unzip), bytes('models/noise.bin', step).then(unzip),
  ])
  const layers = bl.height / bl.width, blocks = new THREE.DataArrayTexture(new Uint8Array(pixels(bl).buffer), bl.width, bl.width, layers)
  blocks.format = THREE.RGBAFormat; blocks.colorSpace = THREE.SRGBColorSpace; blocks.wrapS = blocks.wrapT = THREE.RepeatWrapping
  blocks.magFilter = THREE.NearestFilter; blocks.minFilter = THREE.LinearMipmapLinearFilter; blocks.generateMipmaps = true; blocks.anisotropy = 4; blocks.needsUpdate = true
  // (the empty parts of the plant sheet take their neighbours' green, or the cards' edges go black)
  const px = pixels(pl), n = pl.width
  for (let pass = 0; pass < 6; pass++) { const was = px.slice(); for (let y = 0; y < n; y++) for (let x = 0; x < n; x++) { const o = (y * n + x) * 4; if (was[o] + was[o + 1] + was[o + 2] > 8) continue; for (const [a, b] of [[1, 0], [-1, 0], [0, 1], [0, -1]]) { const X = x + a, Y = y + b; if (X < 0 || Y < 0 || X >= n || Y >= n) continue; const q = (Y * n + X) * 4; if (was[q] + was[q + 1] + was[q + 2] > 8) { px[o] = was[q]; px[o + 1] = was[q + 1]; px[o + 2] = was[q + 2]; break } } } }
  const plants = new THREE.DataTexture(new Uint8Array(px.buffer), n, n, THREE.RGBAFormat)
  plants.colorSpace = THREE.SRGBColorSpace; plants.magFilter = THREE.NearestFilter; plants.minFilter = THREE.LinearMipmapLinearFilter; plants.generateMipmaps = true; plants.needsUpdate = true
  const grain = new THREE.DataTexture(new Uint8Array(gr), 128, 128, THREE.RGBAFormat)
  grain.wrapS = grain.wrapT = THREE.RepeatWrapping; grain.magFilter = THREE.NearestFilter; grain.minFilter = THREE.LinearMipmapLinearFilter; grain.generateMipmaps = true; grain.needsUpdate = true
  const paint = [p1, p2, p3].map((p) => { const t = new THREE.Texture(p); t.flipY = false; t.magFilter = THREE.LinearFilter; t.minFilter = THREE.LinearMipmapLinearFilter; t.generateMipmaps = true; t.needsUpdate = true; return t })
  on(1)
  return { map: new GameMap(meta, h, w), models: new Models(mj, mb.buffer as ArrayBuffer), scatter: sc, blocks, plants, paint, grain, rock: { index: ri, bytes: rk }, thumb: BASE + dir + 'thumb.webp' }
}
/** for the fine levels, once the battle is on the screen */
export const fetchFine = (url: string) => bytes(url, () => {}).then(unzip)
