// (Which: 0 the ripples small, 1 large, 2 across, 3 the lace of foam, 4 the far foam, 5 the shore's map)
float2 p = WP.xy / 100.0;
float2 f = float2(Flow.x, -Flow.y);
if (Which < 0.5) return p / 9.0 + T * float2(0.021, 0.013) - f * T / 9.0;
if (Which < 1.5) return p / 37.0 + T * float2(-0.006, 0.011) - f * T / 37.0;
if (Which < 2.5) return float2(p.y, -p.x) / 19.0 + T * float2(0.012, -0.009) - float2(f.y, -f.x) * T / 19.0;
if (Which < 3.5) return p / FoamSize + T * float2(0.004, 0.006) - f * T / FoamSize;
if (Which < 4.5) return float2(p.y, p.x) / (FoamSize * 2.3) + T * float2(-0.003, 0.002) - f.yx * T / (FoamSize * 2.3);
float2 uv = (float2(p.x, -p.y) - Origin.xy) / Origin.z;                // the plan's metres: x east, y north
return float2(uv.x, 1.0 - uv.y);
