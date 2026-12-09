// surf: churned white at the rocks, lace drifting out from them with surges running in, torn patches further out,
// flecks on the open water. Shore.r: metres to the nearest rock over 64 m; .g the land; .b white water (the canyon's rapids)
float d = Shore.r * 64.0;
float wash = saturate(1.0 - d / Wash);
float surge = 0.5 + 0.5 * sin(d * 0.45 + T * 1.1 + FoamB.g * 5.0);
float near = pow(saturate(1.0 - d / Near), 1.2);
float far = saturate(1.0 - d / Far);
// near the rocks the lace thickens into sheets (the clumps fill its cells); further out it thins to veins and tatters
float sheet = saturate(FoamA.g * 1.6 + FoamA.r - 0.55);
float f = wash * (0.75 + 1.3 * FoamA.g + 0.5 * FoamA.r) + (FoamA.r * 1.2 + sheet * 0.9) * near * (0.75 + 0.8 * surge) + FoamB.r * far * saturate(FoamB.g * 2.4 - 0.45) * 1.05;
f += FoamB.r * saturate(FoamA.g * 3.0 - 1.9) * Flecks;
f += Shore.b * Rapids * (0.30 + FoamA.g * 0.55 + FoamA.r * 0.6 + FoamB.r * 0.45) * (0.8 + 0.4 * surge);
f *= 1.0 - saturate(Shore.g * 4.0 - 3.0);
return smoothstep(Soft.x, Soft.y, f) * (0.78 + 0.22 * FoamA.b);
