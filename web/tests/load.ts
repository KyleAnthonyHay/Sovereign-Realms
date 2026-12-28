import fs from 'node:fs'
import zlib from 'node:zlib'
import { GameMap } from '../src/core/map.ts'
export const loadMap = (key = 'perazim') => {
  const d = new URL(`../public/maps/${key}/`, import.meta.url)
  const bin = (f: string) => new Uint8Array(zlib.gunzipSync(fs.readFileSync(new URL(f, d))))
  return new GameMap(JSON.parse(fs.readFileSync(new URL('map.json', d), 'utf8')), bin('height.bin'), bin('water.bin'))
}
