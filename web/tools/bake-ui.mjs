// The interface's art, fonts and the sounds out of the Unreal project's sources -> public/ui, public/audio.
import { execFileSync } from 'node:child_process'
import fs from 'node:fs'
import sharp from 'sharp'
import { OUT, SRC, write } from './lib.mjs'

const UI = `${SRC}/SourceArt/UI`, A = `${SRC}/SourceArt/Audio`
const webp = async (img, out, opt) => write(out, await img.webp(opt).toBuffer())
if (process.argv[2] !== 'new') await webp(sharp(`${UI}/T_UI_Icons.png`), 'ui/icons.webp', { lossless: true })
if (process.argv[2] !== 'new') await webp(sharp(`${UI}/T_UI_Title.png`), 'ui/title.webp', { lossless: true })
if (process.argv[2] !== 'new') await webp(sharp(`${UI}/T_UI_Emblem.png`), 'ui/emblem.webp', { quality: 90 })
if (process.argv[2] !== 'new') await webp(sharp(`${SRC}/References/Branding/sovereign_realms_logo_full.png`).resize(900), 'ui/logo.webp', { quality: 88 })
// (the stats screen's portraits: 6 across, 384 px a cell in the source)
if (process.argv[2] !== 'new') await webp(sharp(`${UI}/T_UI_CodexPortraits.png`).resize(6 * 160), 'ui/portraits.webp', { quality: 86, alphaQuality: 90 })
// (the same, larger, for the stats screen itself: fetched when it is opened)
await webp(sharp(`${UI}/T_UI_CodexPortraits.png`).resize(6 * 300), 'ui/codex.webp', { quality: 82, alphaQuality: 88 })
if (process.argv[2] !== 'new') await webp(sharp(`${UI}/T_UI_Portraits.png`), 'ui/heads.webp', { quality: 90, alphaQuality: 90 })
await webp(sharp(`${UI}/T_UI_Sanctuary.png`), 'ui/sanctuary.webp', { quality: 90, alphaQuality: 90 })
// (the runner of the loading screen, and a quarter of the spyglass's ring)
for (const [from, to] of [['KingRun', 'run'], ['KingCrouchRun', 'crouch'], ['RunnerProps', 'props'], ['SpyScope', 'scope']]) if (process.argv[2] !== 'new' || !fs.existsSync(`${OUT}/ui/${to}.webp`)) await webp(sharp(`${UI}/T_UI_${from}.png`), `ui/${to}.webp`, { lossless: true })
fs.mkdirSync(`${OUT}/ui`, { recursive: true })
if (process.argv[2] !== 'new') for (const w of ['Regular', 'Bold']) write(`ui/Roboto-${w}.ttf`, fs.readFileSync(`${SRC}/Intermediate/Launcher/Roboto-${w}.ttf`))

// one name = its takes; [file stem, takes, kbit/s, channels]
const SOUNDS = {
  arrowHit: ['S_ArrowHitFlesh', 5], arrowWood: ['S_ArrowHitWood', 5], bow: ['S_BowRelease', 2], alert: ['S_AttackAlert', 1], built: ['S_BuildComplete', 1],
  hammer: ['S_BuildHammer', 5], place: ['S_BuildPlace', 4], collapse: ['S_BuildingCollapse', 4], hitBuilding: ['S_BuildingHit', 4], catapult: ['S_TargetThunk', 5], arrowFly: ['S_ArrowFly', 1], arrowGround: ['S_ArrowHitGround', 5], wood: ['S_Woodwork', 5], grain: ['S_GrainPayout', 3],
  coin: ['S_CoinPayout', 4], death: ['S_Death', 4], defeat: ['S_Defeat', 1], victory: ['S_Victory', 1], order: ['S_OrderMove', 1], ready: ['S_RecruitReady', 1],
  hit: ['S_SwordHit', 6], swing: ['S_SwordSwing', 4], click: ['S_UIClick', 1], error: ['S_UIError', 2], step: ['S_Step_Dirt', 6, '_n'], birds: ['S_Birds', 3],
  cannon: ['S_CannonFire', 3], stepWood: ['S_Step_Wood', 6, '_n'], stepStone: ['S_Step_Cement', 8, '_n'], mount: ['S_Mount_Mount', 1], dismount: ['S_Mount_Dismount', 1], bowDraw: ['S_BowDraw', 1],
  summon: ['S_Juda_Summon', 1], growl: ['S_Juda_Growl', 1], growlB: ['S_Juda_GrowlB', 1], lionDeath: ['S_Juda_Death', 1], flap: ['S_Juda_Flap', 3, 'n'], sand: ['S_Juda_Sand', 1], thud: ['S_Juda_Thud', 1],
  boat: ['Owner/S_BoatLoop', 1], night: ['Owner/S_NightLoop', 1], roll: ['Owner/S_CatapultRollLoop', 1],
  ambient: ['S_AmbientLoop', 1], wind: ['S_WindLoop', 1], shuffle: ['S_Step_Carpet', 8, '_n'], river: ['Owner/S_RiverLoop', 1], coast: ['Owner/S_CoastLoop', 1], load: ['Owner/S_CatapultLoad', 1], holyWind: ['Temple/S_HolyWind', 1],
}
fs.mkdirSync(`${OUT}/audio`, { recursive: true })
const list = {}
let bytes = 0
for (const [name, [stem, n, style]] of Object.entries(SOUNDS)) {
  list[name] = n
  for (let k = 1; k <= n; k++) {
    const src = style ? `${A}/${stem}${style[0] === '_' ? '_' : ''}${k}.wav` : `${A}/${stem}${k > 1 ? '_' + k : ''}.wav`, out = `${OUT}/audio/${name}${k}.m4a`
    const loop = /ambient|wind|march|river|coast|boat|night|roll/.test(name)
    if (process.argv[2] === 'new' && fs.existsSync(out)) continue
    execFileSync('ffmpeg', ['-y', '-v', 'error', '-i', src, '-vn', '-ac', '1', '-ar', loop ? '32000' : '44100', '-c:a', 'aac', '-b:a', loop ? '56k' : '72k', '-movflags', '+faststart', out])
    bytes += fs.statSync(out).size
  }
}
write('audio/list.json', Buffer.from(JSON.stringify(list)))
console.log(`sounds ${(bytes / 1024).toFixed(0)} KB`)
