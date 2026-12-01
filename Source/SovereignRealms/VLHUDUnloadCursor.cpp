// The Unload pointer: drawn by AVLHUD in place of the system pointer while a ship's Unload waits for the spot its
// troops walk to once ashore (VLTroopShipHUD.cpp). Placeholder until the drawn one is in.
#include "VLHUD.h"

#include "Engine/Canvas.h"

void AVLHUD::DrawUnloadCursor(FVector2D At, bool bValid)
{
	if (!Canvas)
	{
		return;
	}
	const FLinearColor C = bValid ? FLinearColor(0.95f, 0.85f, 0.55f) : FLinearColor(0.8f, 0.2f, 0.2f);
	DrawLine(At.X - 12.f, At.Y, At.X + 12.f, At.Y, C, 2.f);
	DrawLine(At.X, At.Y - 12.f, At.X, At.Y + 12.f, C, 2.f);
}
