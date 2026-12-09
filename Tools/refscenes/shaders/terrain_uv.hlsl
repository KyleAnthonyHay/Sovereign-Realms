// the grain's UV: from above on a top, along the face on a riser. 16 texels a metre (a texel is 6.25 cm, a block 8)
float3 a = abs(N);
float2 uv = a.z > 0.7 ? WP.xy : float2(a.x > a.y ? WP.y : WP.x, -WP.z);
return uv / 100.0 * (16.0 / 64.0);
