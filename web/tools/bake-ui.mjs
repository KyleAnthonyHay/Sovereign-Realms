// The interface's art, fonts and the sounds out of the Unreal project's sources -> public/ui, public/audio.
import { execFileSync } from 'node:child_process'
import fs from 'node:fs'
import sharp from 'sharp'
import { OUT, SRC, write } from './lib.mjs'

const UI = `${SRC}/SourceArt/UI`, A = `${SRC}/SourceArt/Audio`
const webp = async (img, out, opt) => write(out, await img.webp(opt).toBuffer())
await webp(sharp(`${UI}/T_UI_Icons.png`), 'ui/icons.webp', { lossless: true })
await webp(sharp(`${UI}/T_UI_Title.png`), 'ui/title.webp', { lossless: true })
await webp(sharp(`${UI}/T_UI_Emblem.png`), 'ui/emblem.webp', { quality: 90 })
await webp(sharp(`${SRC}/References/Branding/sovereign_realms_logo_full.png`).resize(900), 'ui/logo.webp', { quality: 88 })
// (the stats screen's portraits: 6 across, 384 px a cell in the source)
await webp(sharp(`${UI}/T_UI_CodexPortraits.png`).resize(6 * 160), 'ui/portraits.webp', { quality: 86, alphaQuality: 90 })
await webp(sharp(`${UI}/T_UI_Portraits.png`), 'ui/heads.webp', { quality: 90, alphaQuality: 90 })
fs.mkdirSync(`${OUT}/ui`, { recursive: true })
for (const w of ['Regular', 'Bold']) write(`ui/Roboto-${w}.ttf`, fs.readFileSync(`${SRC}/Intermediate/Launcher/Roboto-${w}.ttf`))

// one name = its takes; [file stem, takes, kbit/s, channels]
const SOUNDS = {
  arrowHit: ['S_ArrowHitFlesh', 3], arrowWood: ['S_ArrowHitWood', 3], bow: ['S_BowRelease', 2], alert: ['S_AttackAlert', 1], built: ['S_BuildComplete', 1],
  hammer: ['S_BuildHammer', 4], place: ['S_BuildPlace', 2], collapse: ['S_BuildingCollapse', 2], hitBuilding: ['S_BuildingHit', 4], catapult: ['S_CannonFire', 2],
  coin: ['S_CoinPayout', 2], death: ['S_Death', 4], defeat: ['S_Defeat', 1], victory: ['S_Victory', 1], order: ['S_OrderMove', 1], ready: ['S_RecruitReady', 1],
  hit: ['S_SwordHit', 6], swing: ['S_SwordSwing', 4], click: ['S_UIClick', 1], error: ['S_UIError', 1], step: ['S_Step_Dirt', 6, '_n'], birds: ['S_Birds', 3],
  ambient: ['S_AmbientLoop', 1], wind: ['S_WindLoop', 1], march: ['S_MarchLoop', 1], river: ['Owner/S_RiverLoop', 1], coast: ['Owner/S_CoastLoop', 1], load: ['Owner/S_CatapultLoad', 1],
}
fs.mkdirSync(`${OUT}/audio`, { recursive: true })
const list = {}
let bytes = 0
for (const [name, [stem, n, style]] of Object.entries(SOUNDS)) {
  list[name] = n
  for (let k = 1; k <= n; k++) {
    const src = style === '_n' ? `${A}/${stem}_${k}.wav` : `${A}/${stem}${k > 1 ? '_' + k : ''}.wav`, out = `${OUT}/audio/${name}${k}.m4a`
    const loop = /ambient|wind|march|river|coast/.test(name)
    execFileSync('ffmpeg', ['-y', '-v', 'error', '-i', src, '-ac', '1', '-ar', loop ? '32000' : '44100', '-c:a', 'aac', '-b:a', loop ? '56k' : '72k', '-movflags', '+faststart', out])
    bytes += fs.statSync(out).size
  }
}
write('audio/list.json', Buffer.from(JSON.stringify(list)))
console.log(`sounds ${(bytes / 1024).toFixed(0)} KB`)
