// the surface's normal (world space): the swell's own slope, plus wind ripples from the tiling map at three sizes
float2 p = WP.xy / 100.0;
float2 D0 = float2(Dir.x, -Dir.y);
float2 g = 0;
float2 dirs[4] = { normalize(D0), normalize(D0 + float2(0.45, 0.2)), normalize(D0 + float2(-0.5, -0.1)), normalize(D0 + float2(0.2, -0.7)) };
float L[4] = { Len, Len * 0.57, Len * 0.31, Len * 0.17 };
float A[4] = { Amp, Amp * 0.45, Amp * 0.22, Amp * 0.1 };
for (int i = 0; i < 4; i++)
{
    float k = 6.28318 / L[i];
    float ph = k * dot(dirs[i], p) - sqrt(9.8 * k) * T * Speed;
    g += dirs[i] * (A[i] * k * cos(ph));
}
// (the far sheet's points do not move, but it is shaded with the same swell: no seam where the fine grid ends)
float2 r = (N1.xy * 2.0 - 1.0) * Ripple + (N2.xy * 2.0 - 1.0) * Ripple * 0.7 + (N3.xy * 2.0 - 1.0) * Ripple * 0.5;
r *= lerp(1.0, 0.4, saturate(distance(Cam, WP) / RippleFar));
return normalize(float3(-g.x - r.x, -g.y + r.y, 1.0));
