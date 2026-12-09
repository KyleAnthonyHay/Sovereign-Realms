// surf: churned white at the rocks, sheets of lace close to them, then only its veins trailing off in streaks that
// follow the shore (further on the weather side), with surges running in. Nothing on the open water.
// Shore.r: metres to the nearest rock over 64 m; .g the land; .b the weather side (the sea) or white water (the canyon's rapids)
float d = Shore.r * 64.0;
float wash = saturate(1.0 - d / Wash);
float surge = 0.5 + 0.5 * sin(d * 0.45 + T * 1.1 + FoamB.g * 5.0);
float near = pow(saturate(1.0 - d / Near), 1.2);
float reach = lerp(Near, Far, saturate(Shore.b * 1.6));
float band = pow(saturate(1.0 - d / reach), 1.3);
// lines of foam along the shore's contours, their spacing and place broken by the far map
float streak = pow(0.5 + 0.5 * sin(d * 0.9 - T * 0.5 + FoamB.g * 7.0 + FoamB.r * 3.0), 2.0);
float sheet = saturate(FoamA.g * 1.6 + FoamA.r - 0.55);
float f = wash * (0.75 + 1.3 * FoamA.g + 0.5 * FoamA.r) + (FoamA.r * 1.2 + sheet * 0.9) * near * (0.75 + 0.8 * surge);
f += FoamA.r * 1.5 * band * (0.25 + 1.0 * streak) * (0.65 + 0.5 * surge);
f += FoamB.r * saturate(FoamA.g * 3.0 - 1.9) * Flecks;
f += Shore.b * Rapids * (0.30 + FoamA.g * 0.55 + FoamA.r * 0.6 + FoamB.r * 0.45) * (0.8 + 0.4 * surge);
f *= 1.0 - saturate(Shore.g * 4.0 - 3.0);
return smoothstep(Soft.x, Soft.y, f) * (0.78 + 0.22 * FoamA.b);
