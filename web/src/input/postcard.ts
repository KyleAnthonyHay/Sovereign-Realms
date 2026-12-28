// The map's postcard (N): where the picture is taken from. In the original it is a camera placed in the level itself, which
// only the editor can read; this one was chosen on the web's own island.
import * as THREE from 'three'
import type { Eye } from './camera.ts'

export const POSTCARD: NonNullable<Eye['card']> = { at: new THREE.Vector3(-330, 118, 330), to: new THREE.Vector3(40, 22, -20), fov: 34 }
