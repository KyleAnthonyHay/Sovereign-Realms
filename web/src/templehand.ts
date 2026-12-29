// The Temple as one in a player's hands meets it, after VLCastleGate.cpp TryOpen, VLTemplePrayer.cpp and DrawSanctuaryWarning:
// the right button on the door's leaves, or on the altar of incense; and the warning before the Holy of Holies.
import * as THREE from 'three'
import type { Game } from './game.ts'
import { TEMPLE } from './sim/temple.ts'
import type { Building, Unit } from './sim/world.ts'

export class TempleHand {
  private g: Game
  /** the prayer's card is open */
  asking = false
  /** when he was last turned back from the veil */
  warnedAt = -1e9
  private o = new THREE.Vector3(); private d = new THREE.Vector3(); private r = new THREE.Ray(); private b = new THREE.Box3(new THREE.Vector3(-0.92, 1.49, -3.96), new THREE.Vector3(0.92, 3.02, -2.22)); private h = new THREE.Vector3()
  constructor(g: Game) { this.g = g }

  /** the line of the crosshair in the castle's own axes: x left, y up from its ground, z front */
  private line(b: Building) {
    const cam = this.g.eye.cam, c = Math.cos(b.yaw), s = Math.sin(b.yaw), p = cam.position, x = p.x - b.x, y = -p.z - b.y
    cam.getWorldDirection(this.d); const dx = this.d.x, dy = -this.d.z
    this.o.set(x * c + y * s, p.y - b.z, x * s - y * c); this.d.set(dx * c + dy * s, this.d.y, dx * s - dy * c)
  }
  /** is the crosshair on a door he can reach */
  door(k: Unit): boolean {
    const b = this.g.world.temples.reach(k)
    if (!b) return false
    this.line(b)
    const { o, d } = this, z = o.z - TEMPLE.door
    if (Math.abs(d.z) < 0.001 || z * d.z > 0) return false
    const t = -z / d.z, x = o.x + d.x * t, h = o.y + d.y * t
    return Math.abs(x) <= TEMPLE.half && h >= 1.42 && h <= 6.3
  }
  /** may he pray here and now, the Lion not yet with them */
  get ready(): boolean { const g = this.g, k = g.lead; return !!k && g.hero && !g.cmd && !k.praying && g.world.temples.byAltar(k) && !g.lion && g.world.mounts.altar[g.team].wait <= 0 }
  /** the right button; true when it was meant for the door or the altar */
  hand(k: Unit): boolean {
    const g = this.g
    if (this.door(k)) { g.do({ c: 'door', id: k.id }); return true }
    if (!g.world.temples.byAltar(k)) return false
    this.line(g.realm.castle!)
    this.r.origin.copy(this.o); this.r.direction.copy(this.d)
    if (!this.r.intersectBox(this.b, this.h)) return false
    this.asking = true; if (document.pointerLockElement) document.exitPointerLock(); return true
  }
  /** the card is closed: he has the mouse again */
  close() { if (!this.asking) return; this.asking = false; this.g.keys.clear(); if (this.g.hero) this.g.led.lock() }
  pray() { this.asking = false; this.g.pray(); this.g.led.hush(); if (this.g.hero) { if (this.g.lead) this.g.led.lock(); else this.g.heroMode(false) } }
  barred() { this.warnedAt = performance.now(); this.g.sound.play('holyWind', 0.3) }
}
