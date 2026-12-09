// block terrain: the tops take the plan's tint (turf, scrub, earth, bare rock); the risers are bedded rock drawn from
// the height (beds, seams, joints, stains), with turf hanging over their top edge and growth where the plan says (VC.a)
float3 a = abs(N);
float3 m = WP / 100.0;
float grain = G.r * 0.5 + G.g * 0.3 + G.b * 0.2;
float3 col;
float rough = 0.93;
if (a.z > 0.7)
{
    col = VC.rgb * (0.84 + 0.32 * grain);
    float2 t = floor(frac(m.xy / 0.5) * 8.0);
    col *= (t.x < 1.0 || t.y < 1.0) ? JointTop : 1.0;                  // the block's joint: a texel on the half-metre grid
    col *= 1.0 - 0.10 * (1.0 - VC.a) * step(0.6, G.b);
}
else
{
    float along = a.x > a.y ? m.y : m.x;
    float z = m.z;
    float course = floor(z / 0.5);
    float h1 = frac(sin(course * 12.9898) * 43758.5453);
    float bed = floor(z / BedH + 0.3 * sin(along * 0.05) + 0.2 * sin(along * 0.23));
    float h2 = frac(sin(bed * 78.233 + 3.1) * 43758.5453);
    float3 rock = VC.rgb * (0.84 + 0.24 * h2 + 0.10 * (h1 - 0.5));
    rock = lerp(rock, rock * WarmBed.rgb, step(0.78, h2) * WarmBed.a);  // some beds are warm (ochre sandstone)
    rock = lerp(rock, rock * 0.72, step(h2, 0.10));                    // a few are dark
    float seam = (frac(z / 0.5) * 8.0 < 1.0) ? lerp(0.58, 0.9, step(0.4, h1)) : 1.0;
    float run = along + course * 0.37;
    float2 blk = floor(float2(run / BlockL, course));
    float hb = frac(sin(dot(blk, float2(12.9898, 78.233))) * 43758.5453);
    float jv = (frac(run / BlockL) * BlockL * 16.0 < 1.0) ? 0.78 : 1.0;
    float colm = floor(along / 0.5);
    float hs = frac(sin(colm * 91.7) * 43758.5453);
    float stain = 1.0 - Stain * step(0.62, hs) * (0.4 + 0.6 * G.b);
    col = rock * (0.88 + 0.24 * hb) * seam * jv * stain * (0.86 + 0.28 * grain);
    float dt = floor(UV1.y * 16.0 + 0.01);                             // texels under the riser's top edge
    float lip = 2.0 + floor(hs * 5.0);
    float th = G.a * 0.9 + 0.05;
    float grow = (VC.a + Moss * (0.35 + 0.65 * hb)) * saturate(1.0 - UV1.y / Hang);   // growth hangs from the top edge: none Hang metres down
    if (VC.a > 0.12 && UV1.x > 0.01 && dt < lip * saturate(VC.a * 3.0))
        col = TurfTint.rgb * (0.78 + 0.44 * grain) * (dt < 1.0 ? 0.92 : RiserTurf);
    else if (grow * (0.5 + G.b) > th * 0.75 + 0.12)
        col = lerp(ScrubTint.rgb, EarthTint.rgb, step(0.6, hb) * (1.0 - saturate(Moss * 2.0))) * (0.7 + 0.6 * grain);
}
float wet = saturate(1.0 - m.z / WetH);
col = lerp(col, col * WetTint.rgb, wet);
rough = lerp(rough, 0.35, wet);
return float4(col * Tint.rgb, rough);
