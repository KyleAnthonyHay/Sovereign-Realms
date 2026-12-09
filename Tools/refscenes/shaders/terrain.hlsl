// block terrain: the tops take the plan's tint (turf, scrub, earth, bare rock); the sides are bedded rock whose beds are
// the mesh's own (VC.rgb: the bed's colour and how shut in the face is), drawn in courses and blocks, dark under a
// ledge (UV2.x), with turf hanging over a top edge (UV1.x) and growth where the plan says (VC.a); a wet dark foot.
// Nothing here runs the height of a wall: no stain by the column.
float3 a = abs(N);
float3 m = WP / 100.0;
float grain = G.r * 0.5 + G.g * 0.3 + G.b * 0.2;
float3 col;
float rough = 0.93;
if (N.z > 0.7)
{
    col = VC.rgb * (0.84 + 0.32 * grain);
    float2 t = floor(frac(m.xy / 0.5) * 8.0);
    col *= (t.x < 1.0 || t.y < 1.0) ? JointTop : 1.0;                  // the block's joint: a texel on the half-metre grid
    col *= 1.0 - 0.10 * (1.0 - VC.a) * step(0.6, G.b);
}
else if (N.z < -0.7)
{
    col = VC.rgb * (0.7 + 0.3 * grain) * (1.0 - 0.5 * Under);          // under a hanging slab
}
else
{
    float along = a.x > a.y ? m.y : m.x;
    float z = m.z;
    float course = floor(z / 0.5);
    float h1 = frac(sin(course * 12.9898 + UV2.y * 37.0) * 43758.5453);
    float3 rock = VC.rgb * (0.90 + 0.20 * h1);
    float tex = frac(z / 0.5) * 8.0;
    float seam = (tex < 1.0) ? lerp(Seam, 1.0, step(0.55, h1) * 0.6) : 1.0;         // the course's bedding line
    float run = along + course * 0.37 + UV2.y * 5.0;
    float len = BlockL * (1.0 + step(0.5, h1));                        // some courses are of long blocks
    float2 blk = floor(float2(run / len, course));
    float hb = frac(sin(dot(blk, float2(12.9898, 78.233))) * 43758.5453);
    float jv = (frac(run / len) * len * 16.0 < 1.0) ? 0.80 : 1.0;
    col = rock * (0.86 + 0.28 * hb) * seam * jv * (0.84 + 0.32 * grain);
    // under a ledge: nearly black just below it, fading down the bed; and every bed's top course a little shaded
    float under = UV2.x * saturate(1.0 - UV1.y / UnderH);
    col *= 1.0 - Under * under;
    col *= 1.0 - 0.18 * saturate(1.0 - UV1.y / 0.5) * (1.0 - step(0.01, UV1.x));
    float dt = floor(UV1.y * 16.0 + 0.01);                             // texels under the top edge
    float hc = frac(sin(floor(along / 0.5) * 91.7 + course * 3.3) * 43758.5453);
    float lip = 2.0 + floor(hc * 5.0);
    float th = G.a * 0.9 + 0.05;
    float grow = (VC.a + Moss * (0.35 + 0.65 * hb)) * saturate(1.0 - UV1.y / Hang);   // growth hangs from the top edge: none Hang metres down
    if (UV1.x > 0.3 && dt < lip * saturate(UV1.x * 2.0))
        col = TurfTint.rgb * (0.78 + 0.44 * grain) * (dt < 1.0 ? 0.92 : RiserTurf);
    else if (grow * (0.5 + G.b) > th * 0.75 + 0.12)
        col = lerp(ScrubTint.rgb, EarthTint.rgb, step(0.6, hb) * (1.0 - saturate(Moss * 2.0))) * (0.7 + 0.6 * grain) * (1.0 - 0.6 * Under * under);
}
float wet = saturate(1.0 - (m.z - 0.6 * (G.b - 0.5)) / WetH);          // the foot: wet and dark, fading up
wet = wet * wet * (3.0 - 2.0 * wet);
col = lerp(col, col * WetTint.rgb, wet);
rough = lerp(rough, 0.30, wet);
return float4(col * Tint.rgb, rough);
