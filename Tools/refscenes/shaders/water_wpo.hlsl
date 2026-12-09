// the swell: four trochoidal (Gerstner) waves move the sheet's points (cm). The vertex alpha fades them to nothing at
// the fine grid's edge
float2 p = WP.xy / 100.0;
float2 D0 = float2(Dir.x, -Dir.y);                                     // (the plan's north is Unreal's -y)
float3 d = 0;
float2 dirs[4] = { normalize(D0), normalize(D0 + float2(0.45, 0.2)), normalize(D0 + float2(-0.5, -0.1)), normalize(D0 + float2(0.2, -0.7)) };
float L[4] = { Len, Len * 0.57, Len * 0.31, Len * 0.17 };
float A[4] = { Amp, Amp * 0.45, Amp * 0.22, Amp * 0.1 };
for (int i = 0; i < 4; i++)
{
    float k = 6.28318 / L[i];
    float ph = k * dot(dirs[i], p) - sqrt(9.8 * k) * T * Speed;
    d.xy += dirs[i] * (Steep * A[i]) * cos(ph);
    d.z += A[i] * sin(ph);
}
return d * 100.0 * VC.a;
