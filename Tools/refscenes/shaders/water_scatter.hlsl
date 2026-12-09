// the water's own colour: deep and dark offshore, milky turquoise where the surf has churned air into it
float d = Shore.r * 64.0;
float aer = saturate(1.0 - d / Aerated) * (0.45 + 0.55 * FoamA.g) + F * 0.5 + Shore.b * Churn;
return lerp(Scatter.rgb, ScatterShore.rgb, saturate(aer)) * Scatter.a;
