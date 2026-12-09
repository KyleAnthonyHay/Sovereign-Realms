// blocky clouds in a real volume: where they stand is a nearest-sampled map (a texel is one cloud block wide), their
// base and top are stepped by the same block and differ block by block (heaps of cubes, not a slab); the light and the
// softness are the volumetric cloud's own
float3 p = WP;
float2 q = (floor(p.xy / Block) + 0.5) * Block;                        // the block this point is in
float2 uv = (q + floor(T * Wind.xy / Block) * Block) / Tile;
float zb = (floor(p.z / Block) + 0.5) * Block;
float lay = saturate((zb - Bottom) / max(Top - Bottom, 1.0));
float2 c = Texture2DSampleLevel(Map, MapSampler, uv, 0).rg;
float2 c2 = Texture2DSampleLevel(Map, MapSampler, uv * 5.3 + 0.31, 0).rg;
float cover = c.r + (c2.r - 0.5) * 0.16;
float open = saturate(distance(q, Centre.xy) / Radius);               // heavy overhead, opening toward the horizon
float sunside = saturate(dot(normalize(q - Centre.xy + 1.0), Sun.xy) * 0.5 + 0.5);      // (it opens most toward the sun: the light comes in under the deck)
cover -= open * open * open * open * Open * (Sun.z + (1.0 - Sun.z) * sunside);
float over = cover - Thresh;
float base = 0.22 + 0.22 * (1.0 - saturate(over * 6.0)) + (c2.g - 0.5) * 0.12;
float top = base + saturate(over * 3.4) + 0.06 + (c2.r - 0.5) * 0.26;
float on = step(0.0, over) * step(base, lay) * step(lay, top);
// the cloud that sits on the summit: a low heap round Cap.xy, from CapBottom up into the layer
float cd = distance(q, Cap.xy) / max(Cap.z, 1.0);
float capOn = step(cd + (c2.r - 0.5) * 0.5, 1.0) * step(CapBottom + (c2.g) * Block * 2.0, zb) * step(zb, Bottom + (Top - Bottom) * 0.35) * step(0.001, Cap.w);
return max(on, capOn * Cap.w) * Density;
