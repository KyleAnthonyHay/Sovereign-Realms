// The Spy's spyglass view (the owner's reference of 2026-12-08): while the played Spy holds the glass at his eye (the
// right button: UVLSpy::TickGlass, which narrows the lens) the view is seen through one big round glass, a little
// under the view's height across, in a chunky brass ring; everything outside it is black. In two parts:
//
//   the glass   UVLSpy::TickScope: the post-process material /Game/Voxel/UI/M_SpyScope on the played Spy's camera (a
//               gentle bulge towards the rim, a hair of colour fringe at it, a little darker there, a soft curved
//               reflection along its upper left; Tools/ue/build_spy_scope.py), weighted by how far the glass is up:
//               no pass at all while it is down.
//   the ring    AVLHUD::DrawScope: the black surround, the ring (a quarter of it as a picture, T_UI_SpyScope of
//               Tools/ue/gen_spy_scope.py, drawn four times mirrored), and thin gold marks: one inside the ring at 12,
//               3, 6 and 9 o'clock and a small open cross in the middle.
//
// It closes in from beyond the view's corners as the glass comes up and opens again as it goes down
// (UVLSpy::ScopeRadius), round at every shape of window. Only for the Spy the player at this machine plays, in the
// hero view and in first person: never for a spy on its own or another player's. While it is up the match's interface
// is left out (AVLHUD::DrawGameHUD): only his health and the keys that matter stay, over it.

#include "VLSpy.h"
#include "VLHUD.h"
#include "VLHUDStyle.h"
#include "SovereignRealms.h"
#include "VLKing.h"
#include "Camera/CameraComponent.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

float UVLSpy::ScopeRadius(float Share, float Aspect)
{
	// open: the ring wholly outside the view's corners; closed: the glass's own radius
	const float Open = 0.5f * FMath::Sqrt(Aspect * Aspect + 1.f) * 1.02f;
	const float T = 1.f - FMath::Square(1.f - FMath::Clamp(Share, 0.f, 1.f));       // (quick at first, settling)
	return FMath::Lerp(FMath::Max(Open, ScopeGlass), ScopeGlass, T);
}

void UVLSpy::TickScope(AVLKing* Unit)
{
	const APlayerController* PC = Cast<APlayerController>(Unit->GetController());
	// (by the lens, not by the arm: a bow drawn with the glass up takes the hand off it, and the lens stays)
	const float Up = FMath::Clamp(Raise, 0.f, 1.f);
	const float Share = bHands && PC && PC->IsLocalController() ? Up * Up * (3.f - 2.f * Up) : 0.f;
	if (Share <= 0.f && ScopeShare <= 0.f)
	{
		return;
	}
	ScopeShare = Share;
	if (!Unit->Camera)
	{
		return;
	}
	if (!ScopeMID && !bScopeTried)
	{
		bScopeTried = true;
		if (UMaterialInterface* Lens = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Voxel/UI/M_SpyScope.M_SpyScope")))
		{
			ScopeMID = UMaterialInstanceDynamic::Create(Lens, this);
		}
		else
		{
			UE_LOG(LogSovereignRealms, Warning, TEXT("spy: no /Game/Voxel/UI/M_SpyScope: the spyglass's view has its ring but no glass (Tools/ue/build_spy_scope.py)"));
		}
	}
	if (ScopeMID)
	{
		if (Share > 0.f)
		{
			int32 X = 0, Y = 0;
			PC->GetViewportSize(X, Y);
			ScopeMID->SetScalarParameterValue(TEXT("Share"), Share);
			ScopeMID->SetScalarParameterValue(TEXT("Radius"), ScopeRadius(Share, Y > 0 ? float(X) / float(Y) : 16.f / 9.f));
		}
		Unit->Camera->PostProcessSettings.AddBlendable(ScopeMID, Share > 0.f ? 1.f : 0.f);      // (weight 0: no pass)
	}
}

float AVLHUD::ScopeShare() const
{
	if (!King || !King->IsHeroMode() || King->IsDead())
	{
		return 0.f;
	}
	const UVLSpy* Spy = UVLSpy::For(King, false);
	return Spy ? Spy->GetScopeShare() : 0.f;
}

void AVLHUD::DrawScope(float Share)
{
	if (!ScopeRing && !bScopeRingTried)
	{
		bScopeRingTried = true;
		ScopeRing = LoadObject<UTexture2D>(nullptr, TEXT("/Game/Voxel/UI/T_UI_SpyScope.T_UI_SpyScope"));
	}
	// the glass's radius, and half the side of the square the ring's picture fills (the picture is half the view's
	// height a side when the glass is fully up): whole pixels, so the four quarters meet without a seam
	const float R = UVLSpy::ScopeRadius(Share, float(View.X / FMath::Max(View.Y, 1.0))) * float(View.Y);
	const float Half = FMath::RoundToFloat(R * 0.5f / UVLSpy::ScopeGlass);
	const float CX = FMath::RoundToFloat(float(View.X) * 0.5f), CY = FMath::RoundToFloat(float(View.Y) * 0.5f);
	const float W = float(View.X), H = float(View.Y);
	const FLinearColor Black(0.f, 0.f, 0.f, 1.f);
	// the black surround: outside the picture's square (the square's own corners are the picture's)
	Fill(0.f, 0.f, CX - Half, H, Black);
	Fill(CX + Half, 0.f, W - (CX + Half), H, Black);
	Fill(CX - Half, 0.f, 2.f * Half, CY - Half, Black);
	Fill(CX - Half, CY + Half, 2.f * Half, H - (CY + Half), Black);
	if (ScopeRing)
	{
		// the lower right quarter as it is; the other three mirrored
		DrawTexture(ScopeRing, CX, CY, Half, Half, 0.f, 0.f, 1.f, 1.f, FLinearColor::White, BLEND_Translucent);
		DrawTexture(ScopeRing, CX - Half, CY, Half, Half, 1.f, 0.f, -1.f, 1.f, FLinearColor::White, BLEND_Translucent);
		DrawTexture(ScopeRing, CX, CY - Half, Half, Half, 0.f, 1.f, 1.f, -1.f, FLinearColor::White, BLEND_Translucent);
		DrawTexture(ScopeRing, CX - Half, CY - Half, Half, Half, 1.f, 1.f, -1.f, -1.f, FLinearColor::White, BLEND_Translucent);
	}
	// the marks, once the ring is nearly in its place: thin gold, a faint dark rim so they read on sky and snow
	const float A = FMath::Clamp((Share - 0.7f) / 0.3f, 0.f, 1.f);
	if (A > 0.f)
	{
		const float T = FMath::Max(1.f, FMath::RoundToFloat(H / 540.f)), HT = FMath::FloorToFloat(T * 0.5f);
		const FLinearColor Mark(0.96f, 0.78f, 0.30f, 0.92f * A), Rim(0.f, 0.f, 0.f, 0.28f * A);
		const float In = FMath::RoundToFloat(R * 0.895f), Out = FMath::RoundToFloat(R * 0.965f);         // the four inside the ring
		const float Gap = FMath::Max(2.f, FMath::RoundToFloat(H * 0.0055f)), Arm = FMath::Max(3.f, FMath::RoundToFloat(H * 0.0125f));    // the middle's cross
		const float Ticks[8][4] = {
			{ CX - HT, CY - Out, T, Out - In }, { CX - HT, CY + In, T, Out - In }, { CX - Out, CY - HT, Out - In, T }, { CX + In, CY - HT, Out - In, T },
			{ CX - HT, CY - Gap - Arm, T, Arm }, { CX - HT, CY + Gap, T, Arm }, { CX - Gap - Arm, CY - HT, Arm, T }, { CX + Gap, CY - HT, Arm, T } };
		for (const float* K : Ticks) { Fill(K[0] - 1.f, K[1] - 1.f, K[2] + 2.f, K[3] + 2.f, Rim); }
		for (const float* K : Ticks) { Fill(K[0], K[1], K[2], K[3], Mark); }
	}
}
