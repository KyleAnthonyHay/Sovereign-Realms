// blocky clouds in a real volume: heaps of cubes. Where they stand is a nearest-sampled map (a texel is about one
// block), their undersides and tops differ block by block, and they drift with the wind; the light and the softness
// are the volumetric cloud's own. And one low cloud that sits on a summit (Cap), of smaller blocks
float3 p = WP;
float2 pw = p.xy + T * Wind.xy;
float2 q = (floor(pw / Block) + 0.5) * Block;
float2 uv = q / Tile;
float zb = (floor(p.z / Block) + 0.5) * Block;
float lay = (zb - Bottom) / max(Top - Bottom, 1.0);                  // (under 0: below the deck)
float2 c = Texture2DSampleLevel(Map, MapSampler, uv, 0).rg;
float2 c2 = Texture2DSampleLevel(Map, MapSampler, uv * 4.3 + 0.31, 0).rg;
float2 c3 = Texture2DSampleLevel(Map, MapSampler, uv * 23.7 + 0.73, 0).rg;
float cover = c.r + (c2.r - 0.5) * Rough;
float open = saturate(distance(p.xy, Centre.xy) / Radius);            // heavy overhead, opening toward the horizon
float sunside = saturate(dot(normalize(p.xy - Centre.xy + 1.0), Sun.xy) * 0.5 + 0.5);      // (most toward the sun)
cover -= open * open * open * open * Open * (Sun.z + (1.0 - Sun.z) * sunside);
float over = cover - Thresh;
float base = max(0.30 * (1.0 - saturate(over * 5.0)) + (c3.g - 0.5) * 0.22 + (c2.g - 0.5) * 0.14, 0.0);
float top = base + saturate(over * 4.0) * Heap + 0.08 + (c3.r - 0.5) * 0.24;
float on = step(0.0, over) * step(base, lay) * step(lay, min(top, 1.0));
float cb = Block * 0.25;
float3 qc = (floor(p / cb) + 0.5) * cb;
float2 cn = Texture2DSampleLevel(Map, MapSampler, qc.xy / (Tile * 0.11) + qc.z / (Tile * 0.07) + 0.37, 0).rg;
float cd = distance(qc.xy, Cap.xy) / max(Cap.z, 1.0);
float capTop = CapBottom + CapH * saturate(1.0 - cd * cd);
float capOn = step(cd + (cn.r - 0.5) * 0.7, 1.0) * step(CapBottom + (cn.g - 0.35) * cb * 5.0, qc.z) * step(qc.z, capTop + (cn.r - 0.5) * cb * 6.0) * Cap.w;
return max(on * Density, capOn * CapDensity);
