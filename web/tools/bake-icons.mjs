// The installed game's icons, from its own emblem (public/ui/emblem.webp): node tools/bake-icons.mjs
import sharp from 'sharp'
const P = new URL('../public/ui/', import.meta.url), at = (f) => decodeURIComponent(new URL(f, P).pathname.replace(/^\/(?=\w:)/, ''))
const NIGHT = { r: 11, g: 18, b: 32, alpha: 1 }
// (the emblem is pixels: enlarged without blur; `room`: what a round mask may cut off stays empty)
const make = async (px, room, ground, out) => { const n = Math.round(px * (1 - 2 * room)), e = await sharp(at('emblem.webp')).resize(n, n, { fit: 'contain', background: { r: 0, g: 0, b: 0, alpha: 0 }, kernel: n > 400 ? 'nearest' : 'lanczos3' }).png().toBuffer(); await sharp({ create: { width: px, height: px, channels: 4, background: ground ? NIGHT : { r: 0, g: 0, b: 0, alpha: 0 } } }).composite([{ input: e }]).png({ compressionLevel: 9, palette: true }).toFile(at(out)) }
await make(192, 0, false, 'icon-192.png'); await make(512, 0, false, 'icon-512.png'); await make(512, 0.14, true, 'icon-mask.png')
