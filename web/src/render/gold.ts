// One's own men where something covers them: a flat gold shape, a fine checker so that it reads as drawn over the picture (after
// M_Silhouette). Drawn after the land and what stands on it and before any unit, so that nobody shows through his own body or a comrade's.
import * as THREE from 'three'
import { material } from './shade.ts'

const FS = /* glsl */ `
varying vec3 wP, wN, oP, oN; varying vec4 vT; varying vec4 vC;
void main(){ vec2 q = floor(gl_FragCoord.xy * .5); gl_FragColor = vec4(film(vec3(1., .68, .17) * (.72 + .4 * mod(q.x + q.y, 2.)) / uExposure), .62); }`

/** the order in which things are drawn: the gold after the land, the units after the gold */
export const GOLD = 1, UNITS = 2
/** beyond this it is not seen (metres) */
export const GOLD_FAR = 400
/** the gold of one kind: `vs` its own vertex shader, which must know the define GOLD (a step of 30 cm towards the eye) */
export function goldOf(vs: string, uniforms: Record<string, THREE.IUniform>, defines: Record<string, unknown>) {
  const m = material(vs, FS, { uniforms, defines: { ...defines, GOLD: 1 }, side: THREE.DoubleSide, depthWrite: false }).main
  m.depthFunc = THREE.GreaterDepth; m.blending = THREE.CustomBlending; m.blendSrc = THREE.SrcAlphaFactor; m.blendDst = THREE.OneMinusSrcAlphaFactor
  // (each point of the picture once, however many faces lie behind one another there)
  m.stencilWrite = true; m.stencilRef = 1; m.stencilFunc = THREE.NotEqualStencilFunc; m.stencilZPass = THREE.ReplaceStencilOp; m.stencilFail = m.stencilZFail = THREE.KeepStencilOp
  return m
}
