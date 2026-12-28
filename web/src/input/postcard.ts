// The map's postcard (N): where the picture is taken from. The camera tagged Postcard in the original's level (L_Perazim: at
// -14, -204, 37.2 m, looking 45 degrees round and level, 37 degrees across), in the web's axes.
import * as THREE from 'three'
import type { Eye } from './camera.ts'

export const POSTCARD: NonNullable<Eye['card']> = { at: new THREE.Vector3(-14, 37.2, -204), to: new THREE.Vector3(198.1, 37.2, 8.1), fov: 21.3 }
