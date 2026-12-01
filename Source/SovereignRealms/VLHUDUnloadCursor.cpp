// The Unload pointer: drawn by AVLHUD in place of the system pointer while a ship's Unload waits for the spot its
// troops walk to once ashore (VLTroopShipHUD.cpp). A gangplank as a down arrow (its cleats across the shaft) that
// comes down onto a ring lying on the ground; the ring's centre, marked with a dot, is the hotspot. Where the troops
// cannot walk: the same in red, the arrow held back and a cross on the hotspot.
#include "VLHUD.h"

#include "VLHUDStyle.h"

#include "CanvasItem.h"
#include "Engine/Canvas.h"

namespace VLUnloadCursor
{
	// (the palette is sRGB; the canvas takes linear: as VLHUD.cpp's own primitives convert)
	static FLinearColor Linear(const FLinearColor& C) { return FLinearColor(FMath::Pow(C.R, 2.2f), FMath::Pow(C.G, 2.2f), FMath::Pow(C.B, 2.2f), C.A); }

	static void Tri(TArray<FCanvasUVTri>& Out, const FVector2D& A, const FVector2D& B, const FVector2D& C, const FLinearColor& Color)
	{
		FCanvasUVTri T;
		T.V0_Pos = A; T.V1_Pos = B; T.V2_Pos = C;
		T.V0_Color = T.V1_Color = T.V2_Color = Linear(Color);
		Out.Add(T);
	}

	static void Quad(TArray<FCanvasUVTri>& Out, float X0, float Y0, float X1, float Y1, const FLinearColor& Color)
	{
		Tri(Out, FVector2D(X0, Y0), FVector2D(X1, Y0), FVector2D(X1, Y1), Color);
		Tri(Out, FVector2D(X0, Y0), FVector2D(X1, Y1), FVector2D(X0, Y1), Color);
	}
}

void AVLHUD::DrawUnloadCursor(FVector2D At, bool bValid)
{
	using namespace VLStyle;
	using namespace VLUnloadCursor;
	if (!Canvas)
	{
		return;
	}
	const float S = FMath::Max(UI, 0.5f);            // design units -> canvas pixels (unrounded: the shapes stay in proportion)
	const float X = FMath::RoundToFloat(At.X), Y = FMath::RoundToFloat(At.Y);
	const float T = float(Now);
	const FLinearColor Main = bValid ? GoldBright : Refuse;
	const FLinearColor Deep = bValid ? Gold : FLinearColor(0.62f, 0.10f, 0.07f, 1.f);
	const FLinearColor Dark = A(Ink, 0.92f);

	// the ring on the ground (an ellipse: a circle seen from the camera's height), dark under bright
	auto Ellipse = [&](float Rx, float Ry, const FLinearColor& Color, float Thick)
	{
		const int32 N = 40;
		const FLinearColor C = Linear(Color);
		FVector2D Prev(X + Rx, Y);
		for (int32 i = 1; i <= N; ++i)
		{
			const float Ang = 2.f * PI * float(i) / N;
			const FVector2D P(X + Rx * FMath::Cos(Ang), Y + Ry * FMath::Sin(Ang));
			DrawLine(Prev.X, Prev.Y, P.X, P.Y, C, Thick);
			Prev = P;
		}
	};
	const float Rx = 25.f * S, Ry = 11.5f * S;
	if (bValid)
	{
		// a ripple that leaves the ring and fades: "here"
		const float K = FMath::Frac(T / 1.15f);
		Ellipse(Rx * (1.f + 0.55f * K), Ry * (1.f + 0.55f * K), A(GoldBright, 0.75f * (1.f - K) * (1.f - K)), FMath::Max(1.f, 1.5f * S));
	}
	Ellipse(Rx, Ry, Dark, FMath::Max(3.f, 5.f * S));
	Ellipse(Rx, Ry, Main, FMath::Max(1.5f, 2.5f * S));

	// the gangplank coming down onto it: an arrow whose point stops just over the hotspot (it bobs toward it; held
	// back and still where the ground is no good)
	const float Lift = bValid ? (2.5f + 2.5f * FMath::Sin(T * 5.f)) * S : 9.f * S;
	const float Tip = Y - 6.f * S - Lift, Neck = Tip - 17.f * S, Top = Neck - 22.f * S;
	const float HeadW = 14.f * S, ShaftW = 6.5f * S, Edge = FMath::Max(1.5f, 2.2f * S);
	const float Fade = bValid ? 1.f : 0.8f;
	TArray<FCanvasUVTri> Tris;
	Tris.Reserve(24);
	Quad(Tris, X - ShaftW - Edge, Top - Edge, X + ShaftW + Edge, Neck, A(Dark, Fade));
	Tri(Tris, FVector2D(X - HeadW - 2.2f * Edge, Neck - Edge), FVector2D(X + HeadW + 2.2f * Edge, Neck - Edge), FVector2D(X, Tip + 1.7f * Edge), A(Dark, Fade));
	Quad(Tris, X - ShaftW, Top, X + ShaftW, Neck + 1.f, A(Deep, Fade));
	Quad(Tris, X - ShaftW, Top, X - ShaftW * 0.35f, Neck + 1.f, A(Main, Fade));                 // the plank's lit side
	Tri(Tris, FVector2D(X - HeadW, Neck), FVector2D(X + HeadW, Neck), FVector2D(X, Tip), A(Main, Fade));
	Tri(Tris, FVector2D(X, Neck), FVector2D(X + HeadW, Neck), FVector2D(X, Tip), A(Deep, Fade));
	for (int32 i = 0; i < 3; ++i)                    // its cleats
	{
		const float CY = Top + (4.f + 6.5f * i) * S;
		Quad(Tris, X - ShaftW, CY, X + ShaftW, CY + FMath::Max(1.f, 1.8f * S), A(Dark, Fade));
	}

	// the hotspot: a dot at the ring's centre; a cross where the troops cannot go
	if (bValid)
	{
		const float D0 = FMath::Max(3.f, 3.6f * S), D1 = FMath::Max(1.5f, 2.f * S);
		Tri(Tris, FVector2D(X - D0, Y), FVector2D(X, Y - D0), FVector2D(X + D0, Y), Dark);
		Tri(Tris, FVector2D(X - D0, Y), FVector2D(X + D0, Y), FVector2D(X, Y + D0), Dark);
		Tri(Tris, FVector2D(X - D1, Y), FVector2D(X, Y - D1), FVector2D(X + D1, Y), Parchment);
		Tri(Tris, FVector2D(X - D1, Y), FVector2D(X + D1, Y), FVector2D(X, Y + D1), Parchment);
	}
	if (GWhiteTexture)
	{
		FCanvasTriangleItem Item(Tris, GWhiteTexture);
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Item);
	}
	if (!bValid)
	{
		const float Cx = 9.f * S, Cy = 7.f * S;
		const FLinearColor D = Linear(Dark);
		DrawLine(X - Cx, Y - Cy, X + Cx, Y + Cy, D, FMath::Max(4.f, 6.f * S));
		DrawLine(X - Cx, Y + Cy, X + Cx, Y - Cy, D, FMath::Max(4.f, 6.f * S));
		DrawLine(X - Cx, Y - Cy, X + Cx, Y + Cy, Linear(Main), FMath::Max(2.f, 3.f * S));
		DrawLine(X - Cx, Y + Cy, X + Cx, Y - Cy, Linear(Main), FMath::Max(2.f, 3.f * S));
	}
}
