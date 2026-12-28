// Two shadow maps: the land, trees and buildings in a wide one drawn only when the view has moved on, the troops in a small one each frame.
import * as THREE from 'three'
import { G } from './shade.ts'

const BIAS = new THREE.Matrix4().set(0.5, 0, 0, 0.5, 0, 0.5, 0, 0.5, 0, 0, 0.5, 0.5, 0, 0, 0, 1)
class Map2 {
  readonly rt: THREE.WebGLRenderTarget
  readonly cam = new THREE.OrthographicCamera(-1, 1, 1, -1, 1, 900)
  size: number
  constructor(size: number) {
    this.size = size
    this.rt = new THREE.WebGLRenderTarget(size, size, { minFilter: THREE.NearestFilter, magFilter: THREE.NearestFilter })
    const d = new THREE.DepthTexture(size, size, THREE.UnsignedIntType)
    d.compareFunction = THREE.LessEqualCompare; d.minFilter = d.magFilter = THREE.LinearFilter
    this.rt.depthTexture = d
  }
  aim(focus: THREE.Vector3, r: number, sun: THREE.Vector3) {
    const c = this.cam
    c.left = c.bottom = -r; c.right = c.top = r; c.near = 1; c.far = 900
    c.position.copy(focus).addScaledVector(sun, 480); c.up.set(0, 1, 0); c.lookAt(focus); c.updateMatrixWorld()
    // (held to whole texels, or the edges crawl)
    const t = (2 * r) / this.size, v = focus.clone().applyMatrix4(c.matrixWorldInverse.copy(c.matrixWorld).invert())
    const q = new THREE.Vector3(0, 0, 0).applyMatrix4(c.matrixWorldInverse)
    const ox = q.x - Math.round(q.x / t) * t, oy = q.y - Math.round(q.y / t) * t
    c.left += ox; c.right += ox; c.top += oy; c.bottom += oy; void v
    c.updateProjectionMatrix()
  }
  matrix(m: THREE.Matrix4) { m.copy(BIAS).multiply(this.cam.projectionMatrix).multiply(this.cam.matrixWorldInverse) }
}

export class Shadows {
  readonly still = new THREE.Scene()
  readonly moving = new THREE.Scene()
  a: Map2; b: Map2
  dirty = true
  private at = new THREE.Vector3(1e9, 0, 0)
  private r = 0
  drawnStill = 0
  constructor(sizeA = 2048, sizeB = 1024) { this.a = new Map2(sizeA); this.b = new Map2(sizeB); this.link(); this.still.matrixWorldAutoUpdate = this.moving.matrixWorldAutoUpdate = false }
  private link() { G.uShadowA.value = this.a.rt.depthTexture; G.uShadowB.value = this.b.rt.depthTexture }
  resize(sizeA: number, sizeB: number) { this.a.rt.dispose(); this.b.rt.dispose(); this.a = new Map2(sizeA); this.b = new Map2(sizeB); this.link(); this.dirty = true }
  /** the sphere of the still map, for whoever fills it */
  get reach() { return { at: this.at, r: this.r } }

  render(gl: THREE.WebGLRenderer, focus: THREE.Vector3, r: number, fill: (at: THREE.Vector3, r: number) => void) {
    const sun = G.uSun.value, big = Math.min(400, r * 1.35), moved = this.at.distanceTo(focus)
    if (this.dirty || moved > (this.r - r) * 0.95 || big > this.r * 1.3 || big < this.r * 0.6) {
      this.at.copy(focus); this.r = big; this.dirty = false
      this.a.aim(focus, big, sun)
      fill(this.at, big)
      gl.setRenderTarget(this.a.rt); gl.clear(true, true, false); gl.render(this.still, this.a.cam)
      this.a.matrix(G.uMatA.value); G.uTexelA.value.set(1 / this.a.size, Math.max(0.05, ((2 * big) / this.a.size) * 1.1))
      this.drawnStill++
    }
    const rb = Math.min(r, 110)
    this.b.aim(focus, rb, sun)
    gl.setRenderTarget(this.b.rt); gl.clear(true, true, false); gl.render(this.moving, this.b.cam)
    this.b.matrix(G.uMatB.value); G.uTexelB.value.set(1 / this.b.size, Math.max(0.03, ((2 * rb) / this.b.size) * 0.9))
    gl.setRenderTarget(null)
  }
}
