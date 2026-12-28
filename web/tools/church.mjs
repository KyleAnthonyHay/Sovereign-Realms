// The Church's blocks, one after the other as VLChurch.cpp lays them (a course is 20 cm; the front looks to -Y there).
const Stone = 0xADA59A, Pale = 0xE9CE99, Light = 0xFFE2AD, Foot = 0x857F76, Oak = 0x88421C, Clay = 0xCA7427, Gold = 0xFFBD30, Iron = 0x393137, Dark = 0x271E1B, Green = 0x28561F, BannerGreen = 0x2f6b25, Leaf = 0x7CA22F
const Ashlar = [0xAAA295, 0xB7AE9E, 0xC5BAA6, 0xAEA79D, 0xB9AD9F], Slate = [0x507724, 0x3D651C, 0x597F29, 0x355E1B, 0x486D21]
/** Unreal's own little random numbers, so that every stone has the shade it has there */
class Stream { constructor(s) { this.s = s | 0 } f() { this.s = (Math.imul(this.s, 196314165) + 907633515) | 0; const b = new DataView(new ArrayBuffer(4)); b.setUint32(0, 0x3f800000 | (this.s >>> 9)); return b.getFloat32(0) - 1 } RandRange(a, b) { return a + Math.trunc(this.f() * (b - a + 1)) } FRandRange(a, b) { return a + (b - a) * this.f() } }
/** what a colour of the list is made of: texture slot and tint */
const paint = (C) => {
  if ([Stone, Pale, Light, Foot, ...Ashlar].includes(C)) return ['stone', C === Foot ? 0xc7c2b8 : C === Pale ? 0xffe5b7 : C === Light ? 0xfff2d6 : C === Ashlar[0] ? 0xe2dcd2 : C === Ashlar[3] ? 0xf6ead8 : 0xffffff]
  if (Slate.includes(C)) return ['roof', C === Slate[1] ? 0xced7bf : 0xf1f4e3]
  if (C === Oak) return ['beam', 0xffffff]
  if (C === Clay || C === 0xA45722) return ['plank', 0xffffff]
  if (C === Gold) return ['gold', 0xffffff]
  if (C === Iron) return ['metal', 0xffffff]
  if (C === Leaf) return ['moss', 0xffffff]
  if (C === Green) return ['moss', 0x9fb58a]          // (the vines keep their green on either side: only the banners are the realm's)
  if (C === 0xFFCC53 || C === 0xFFE893 || C === 0x8CA732) return ['window', C === 0x8CA732 ? 0x4c9b56 : 0xffffff]
  return ['paint', C]
}
/** [slot, tint, centre, size] of every block, metres, y up, front +z */
export function church() {
  const out = [], R = new Stream(706)
  const Block = (C, X, Y, Z, W, D, H) => out.push([...paint(C), [-X * 0.2, Z * 0.2, -Y * 0.2], [W * 0.2, H * 0.2, D * 0.2]])
  const Pinnacle = (X, Y, Z) => {
      Block(Foot, X, Y, Z, 3, 3, .7, true);
      Block(Stone, X, Y, Z + 1.7, 1.65, 1.65, 3.4, true);
      Block(Pale, X, Y, Z + 2.6, 2.7, 2.7, .8, true);
      Block(Gold, X, Y, Z + 3.7, 1, 1, .65, true);
      Block(Gold, X, Y - 1.39, Z + 2.6, .5, .15, .5);
  };
  Block(Foot, 0, 2, 1, 44, 40, 2);
  Block(Stone, 0, 2, 11, 41.8, 37.8, 19);
  for (let I = 0; I < 19; ++I)
  {
      for (let J = 0; J < 15; ++J)
          Block(Ashlar[R.RandRange(0, 4)], (J - 7) * 2.8, -17, 2.5 + I, 2.78, .5, .985);
      for (const S of [-1, 1])
          for (let J = 0; J < 12; ++J)
              Block(Ashlar[R.RandRange(0, 4)], 21 * S, 2 + (J - 5.5) * 3.2, 2.5 + I, .5, 3.18, .985);
  }
  for (const S of [-1, 1])
  {
      Block(Pale, 21 * S, 2, 3, 1.5, 39, .65, true);
      Block(Oak, 21 * S, 2, 20.5, 2, 39, 1);
      for (let J = 0; J < 5; ++J)
      {
          let Y = 2 + (J - 2) * 9.5;
          Block(Foot, 21 * S, Y, 2.1, 3.6, 3.6, 4.2, true);
          Block(Stone, 21 * S, Y, 12, 2.5, 2.5, 17);
          for (const Z of [4, 10, 19.8])
              Block(Pale, 21 * S, Y, Z, 3.2, 3.2, .7, true);
          Block(Clay, 21 * S, Y, 20.6, 3.4, 3.4, .8, true);
          Pinnacle(21 * S, Y, 21.4);
          if (J == 4)
              break;
          Y += 4.75;
          // Stained-glass lancets and stone tracery.
          for (let K = -2; K <= 2; ++K)
          {
              let H = 12 - Math.abs(K);
              Block(Dark, 21.35 * S, Y + K * .87, 5 + H * .5, .45, .9, H);
              for (let L = 0; L < 5; ++L)
                  Block((L + K) % 3 == 0 ? 0x8CA732 : 0xFFCC53, 21.61 * S, Y + K * .87, 5 + (L + .5) * H / 5, .18,
                        .69, H / 5 - .2);
              Block(Pale, 21.7 * S, Y + K * .87, 5 + H, .9, .92, 1.25, true);
          }
          for (const T of [-1, 1])
              Block(Pale, 21.64 * S, Y + 2.38 * T, 9.8, .84, .58, 10.3, true);
          Block(Light, 21.8 * S, Y, 4.8, 1.2, 5.6, .65, true);
      }
  }
  for (let I = 0; I < 22; ++I)
  {
      const W = 44 - 2 * I;
      // Upper courses stop at the back of the belfry. Keep its open arcade
      // clear of the ridge, including the front gable's coping stones.
      const FirstTile = I >= 16 ? 4 : 0;
      Block(Slate[I % 5], 0, 2 + 2 * FirstTile, 21.5 + I * .58, W, 40 - 4 * FirstTile, 1.1);
      for (const S of [-1, 1])
      {
          for (let J = FirstTile; J < 10; ++J)
              Block(Slate[R.RandRange(0, 4)], S * (W * .5 - .5), 2 + (J - 4.5) * 4, 21.66 + I * .58, 1.3, 3.96, 1);
          if (S < 0 && FirstTile > 0) continue;
          Block(Pale, 0, 2 + S * 20, 21 + I * .58, W, 1, 1);
          for (const T of [-1, 1])
              Block(Clay, T * (W * .5 - .5), 2 + S * 20, 21.8 + I * .58, 1.55, 1.55, 1.2, true);
      }
  }
  Block(Clay, 0, 10, 34, 1.6, 26, 1, true);
  Block(Pale, 0, -10, 31.65, 14.8, 14.8, .52, true);
  // Carry the belfry masonry down over the nave gable to frame the porch.
  for (let I = 0; I < 12; ++I)
  {
      for (let J = -2; J <= 2; ++J)
          Block(Ashlar[(I * 3 + J + 5) % 5], J * 2.7, -18.84, 19.5 + I, 2.68, 1.1, .98);
      for (const S of [-1, 1])
          Block(Ashlar[(I + 1) % 5], S * 6.8, -19, 19.5 + I, 2.15, 2.4, .99, true);
  }
  Block(Clay, 0, -18.9, 31, 16.2, 3.2, 1, true);
  for (let J = -3; J <= 3; ++J)
      Block(Oak, J * 2.3, -19.65, 30.2, .8, 1.3, 1.2);
  for (let I = 0; I < 7; ++I)
      Block(Stone, 0, -17.95, 15.25 + I, 12.4 - I * .84, 1.86, 1.06);
  // Blind arcade below the belfry, set behind the projecting porch.
  Block(Pale, 0, -19.7, 24, 14, 1.2, .7, true);
  for (let Bay = -2; Bay <= 2; ++Bay)
  {
      const X = Bay * 2.37;
      Block(Foot, X, -19.48, 25.6, 1.84, .3, 2.7);
      for (const S of [-1, 1])
      {
          Block(Light, X + S * .97, -19.8, 25.6, .42, .71, 2.65, true);
          for (let K = 0; K < 4; ++K)
              Block(Pale, X + S * (.93 - .27 * K), -19.8, 27 + K * .33, .51, .73, .62);
      }
  }
  for (const S of [-1, 1])
  {
      // Paired stone chapel fronts sit forward of the nave. The ridges
      // disappear into the roof behind, leaving a stepped silhouette.
      const X = S * 16;
      Block(Foot, X, -18, 1.4, 11, 4, 2.8, true);
      Block(Stone, X, -18, 9, 10, 3, 14);
      for (let I = 0; I < 7; ++I)
      {
          const Half = 5.45 - .85 * I;
          Block(Ashlar[I % 5], X, -18, 16.4 + I, 2 * Half, 3, 1.08);
          for (const T of [-1, 1])
              Block(Clay, X + T * Half, -18.5, 16.65 + I, 1.1, 3.45, 1.32, true);
      }
      Block(Dark, X, -19.58, 17.6, 2.05, .23, .72);
      Block(Dark, X, -19.59, 17.6, .72, .25, 2.05);
      Block(Oak, X, -19.65, 6.75, 3.1, .45, 8.7);
      Block(Dark, X, -20, 8.6, 2.62, .42, 5.46);
      for (const T of [-1, 1])
      {
          for (let J = 0; J < 3; ++J)
              Block(0xFFCC53, X + T * .58, -20.25, 7 + J * 1.55, .93, .16, 1.32);
          for (let J = 0; J < 2; ++J)
          {
              const W = 1.64 + .68 * J;
              Block(Pale, X + T * W, -19.91, 6.6, .61, 1.03, 9, true);
              Block(Light, X + T * W, -20, 11, .85, 1.23, .65, true);
              for (let K = 0; K < 6; ++K)
                  Block(J ? Light : Pale, X + T * W * (5 - K) / 5, -19.97, 11.4 + K * (.5 + J * .16),
                        .75, 1.1, .93, true);
          }
          Block(Gold, X + T * .49, -20, 4.7, .35, .33, .41);
      }
      Block(Pale, X, -20.8, 1.1, 5.8, 2, 2.2, true);
      Block(Stone, X, -21.95, .52, 6.4, 1.5, 1.04, true);
      // The inner buttresses rise past the eaves and flank the central arcade.
      Block(Foot, 11 * S, -18.65, 2.2, 4.3, 4.4, 4.4, true);
      Block(Stone, 11 * S, -18.65, 16, 2.67, 3.3, 24);
      for (const Z of [4, 12, 21, 27.5])
          Block(Z > 25 ? Clay : Pale, S * 11, -18.65, Z, 3.35, 3.9, .88, true);
      Pinnacle(S * 11, -18.65, 28.3);
      for (let K = 0; K < 14; ++K)
          Block(K % 3 ? Leaf : Green, S * (9.4 + .55 * Math.sin(K)), -19.5, 13.5 + K,
                K % 2 ? .95 : .6, 1.4, 1.3);
  }
  // Recessed opening, stepped archivolts, ironwork and brass pulls.
  // Broad, shallow processional steps with coping stones and a level landing.
  Block(Stone, 0, -19.25, 1.8, 23.6, 4.4, 3.6);
  for (let I = 0; I < 6; ++I)
  {
      const Y = -28.05 + I * 1.2;
      const H = (I + 1) * .6;
      Block(Ashlar[I % 5], 0, Y, H * .5, 20, 1.21, H, true);
      for (const S of [-1, 1])
      {
          Block(Stone, S * 10.75, Y, (H + 1) * .5, 1.65, 1.21, H + 1);
          Block(Pale, S * 10.75, Y, H + 1.14, 1.85, 1.22, .38, true);
      }
  }
  for (let I = -4; I <= 4; ++I)
  {
      let H = 11 - .8 * Math.abs(I);
      Block(Dark, I * .72, -17.62, 3.6 + H * .5, .74, .87, H);
      Block(I % 2 ? Oak : 0xA45722, I * .72, -18.11, 3.6 + H * .5, .68, .19, H - .16);
  }
  Block(Iron, 0, -18.25, 8.9, .14, .15, 10.6);
  for (const S of [-1, 1])
  {
      for (const Z of [5, 10])
          Block(Iron, S * 1.78, -18.28, Z, 2.85, .23, .44, true);
      for (const T of [-1, 1])
      {
          Block(Gold, S * .85 + T * .38, -18.48, 7.6, .2, .3, .9, true);
          Block(Gold, S * .85, -18.48, 7.6 + T * .43, .95, .3, .2, true);
      }
      for (let J = 0; J < 3; ++J)
      {
          Block(J == 1 ? Light : Pale, S * (3.65 + J), -18.4 - J * .32, 7.45, .94, 2.28, 8, true);
          Block(Light, S * (3.65 + J), -18.6 - J * .32, 11.45, 1.12, 2.42, .78, true);
          for (let K = 0; K < 7; ++K)
              Block(J == 2 ? Light : Pale, S * (3.65 + J) * (6 - K) / 6, -18.4 - J * .32, 12 + K * (.6 + J * .19),
                    1.15, 2.3, 1.25, true);
      }

      for (let K = 0; K < 11; ++K)
          Block(Clay, S * (6.43 - K * .64), -19.3, 12.4 + K * .69, 1.04, 2.1, 1.07, true);
      Block(Stone, 8 * S, -17.65, 11.05, 3.64, .97, 15.5);
      Block(BannerGreen, 8 * S, -18.6, 6.4, 3, .4, 4.8);
      for (const T of [-1, 1])
      {
          Block(Gold, 8 * S + T * 1.5, -18.7, 6.4, .18, .48, 4.9);
          Block(Gold, 8 * S + T * .52, -18.92, 7, .27, .18, .69);
      }
      Block(Gold, 8 * S, -18.92, 6.4, .24, .2, 2);
      for (const Z of [5.5, 6.8, 7.45])
          Block(Gold, 8 * S, -18.94, Z, 1, .24, .21);
      Block(Iron, S * 8, -18, 9, 3.9, 2, .28);
      Block(Iron, S * 8, -18, 13, .38, 2, .42);
      Block(Iron, S * 8, -19, 12.4, .28, .34, 1.3);
      Block(0xFFE893, S * 8, -19, 11.35, 1.12, 1.12, 1.5, true);
      for (const Z of [10.55, 12.15])
          Block(Iron, S * 8, -19, Z, 1.46, 1.46, .36, true);
  }
  // Open belfry above the entrance. Each face has two arches sharing a central column.
  Block(Stone, 0, -10, 25.5, 14, 14, 11);
  Block(Clay, 0, -10, 31, 16, 16, 1.2, true);
  Block(Stone, 0, -10, 45, 14, 14, 3);
  for (const S of [-1, 1])
  {
      for (const T of [-1, 1])
      {
          Block(Stone, 7 * S, -10 + 7 * T, 37, 2.55, 2.55, 20, true);
          for (const Z of [31, 46.5])
              Block(Clay, 7 * S, -10 + 7 * T, Z, 3, 3, 1, true);
          Pinnacle(7 * S, -10 + 7 * T, 47.5);
      }
      for (const Side of [false, true])
      {
          const Face = (C, X, Z, W, D, H) => {
              Block(C, Side ? 7 * S : X, -10 + (Side ? X : 7 * S), Z, Side ? D : W, Side ? W : D, H, true);
          };
          Face(Pale, 0, 36, 1.5, 1.5, 9);
          for (const Z of [32, 40])
              Face(Light, 0, Z, 2.3, 2.3, 1);
          for (let I = -5; I <= 5; ++I)
          {
              let Rise = 2.8 - Math.abs(Math.abs(I) - 3);
              Face(Pale, I, 40.8 + Rise, 1.05, 1.8, 1.32);
              Face(Stone, I, 42.5 + Rise * .5, 1.03, 1.41, 3.1 - Rise);
          }
          for (let I = 0; I < 7; ++I)
          {
              Face(Pale, 0, 46.7 + I, 13 - 2 * I, 1.5, 1.1);
              if (I < 4)
                  Face(Dark, 0, 46.7 + I, 7 - 2 * I, 1.7, 1);
              for (const T of [-1, 1])
                  Face(Clay, T * (6 - I), 47 + I, 1.5, 2, 1.4);
          }
      }
  }
  for (let I = 0; I < 21; ++I)
  {
      let W = 13 - I * .58;
      Block(Slate[(I + 1) % 5], 0, -10, 47.5 + I, W, W, 1.1);
      for (const S of [-1, 1])
          for (let J = -1; J <= 1; ++J)
          {
              Block(Slate[R.RandRange(0, 4)], S * W * .5, -10 + W * J * .31, 47.7 + I, 1, W * .32, 1.24);
              Block(Slate[R.RandRange(0, 4)], W * J * .31, -10 + S * W * .5, 47.7 + I, W * .32, 1, 1.24);
          }
  }
  Block(Gold, 0, -10, 68.6, 1.18, 1.18, .88, true);
  for (const S of [-1, 1])
  {
      for (let I = 0; I < 20; ++I)
          Block(I % 3 ? Leaf : Green, S * (20.15 + .68 * Math.sin(I * .54)), -18.58, I + .5,
                R.FRandRange(.56, 1.5), .65, 1.28);
      for (let J = 0; J < 65; ++J)
      {
          let X = R.FRandRange(22, 23.5) * S, Y = R.FRandRange(-19, 21);
          Block(J % 2 ? Leaf : Green, X, Y, .6, 1.2, 1.3, R.FRandRange(1, 2.5));
          if (J % 6 == 0)
              Block(0xFFF2D8, X, Y, 1.72, .55, .55, .52);
      }
  }
  return out
}
