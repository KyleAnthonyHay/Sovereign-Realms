// the wind in the scrub: a bush leans and shivers a few centimetres, each to its own beat (cm). Its foot stands on
// the half-metre grid and barely moves; it fades out with distance
float3 m = WP / 100.0;
float k = frac(m.z / 0.25 + 0.01) > 0.04 ? 1.0 : 0.2;
float ph = dot(floor(m.xy / 1.5), float2(1.31, 2.23));
float s = sin(T * 1.7 + ph) * 0.6 + sin(T * 3.9 + ph * 2.3) * 0.4;
float fade = saturate(1.0 - distance(Cam, WP) / FadeDist);
return float3(s * Amount, s * Amount * 0.6, 0.0) * k * VC.a * fade;
