// The preview viewer's interface (VLPreview.h): a small panel top left with the level's name, how the camera is set,
// and its keys (H or F1 folds them away); the pause menu's Back to menu.

#include "VLHUD.h"
#include "VLHUDStyle.h"
#include "VLLoadingScreen.h"
#include "VLMaps.h"
#include "VLPreview.h"
#include "SovereignRealms.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/PackageName.h"

using namespace VLStyle;

void AVLHUD::DrawPreviewOverlay()
{
	const UVLPreview* P = UVLPreview::Get(this);
	if (!P || P->IsOverlayHidden())
	{
		return;
	}
	const bool bFly = P->IsFlying();
	const FString State = FString::Printf(TEXT("%s  ·  FOV %.0f  ·  %s"),
		bFly ? *FString::Printf(TEXT("Free fly, %.0f m/s"), P->GetFlySpeed()) : TEXT("Orbit"), P->GetFOV(), P->GetTimeName());
	// the keys of the mode it is in, then those of both
	struct FKeyLine { const TCHAR* Key; const TCHAR* What; };
	TArray<FKeyLine> Keys;
	if (bFly)
	{
		Keys = { { TEXT("Mouse"), TEXT("Look") }, { TEXT("WASD"), TEXT("Fly") }, { TEXT("Space/Ctrl"), TEXT("Up / down (or E / Q)") }, { TEXT("Shift"), TEXT("Four times as fast") },
			{ TEXT("Wheel"), TEXT("Speed") }, { TEXT("Tab"), TEXT("Orbit") } };
	}
	else
	{
		Keys = { { TEXT("Drag LMB"), TEXT("Orbit") }, { TEXT("Drag RMB"), TEXT("Pan") }, { TEXT("Wheel"), TEXT("Zoom") }, { TEXT("WASD"), TEXT("Pan") },
			{ TEXT("Q/E"), TEXT("Turn;  Z/X: tilt") }, { TEXT("Space/Ctrl"), TEXT("The point up / down") }, { TEXT("Tab"), TEXT("Free fly") } };
	}
	Keys.Append({ { TEXT("[/]"), TEXT("Field of view") }, { TEXT("R"), TEXT("Showcase view") }, { TEXT("T"), TEXT("Time of day") }, { TEXT("H"), TEXT("Hide the keys") },
		{ TEXT("Esc"), TEXT("Menu") } });
	const bool bHelp = P->IsHelpShown();
	const float Step = U(30.f);
	const float W = U(330.f), H = U(86.f) + (bHelp ? Keys.Num() * Step + U(8.f) : U(30.f));
	const float X = U(16.f), Y = U(16.f);
	Panel(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)), false, 0.92f);
	Text(TEXT("PREVIEW"), X + U(18.f), Y + U(12.f), U(12.f), Amber, AlignLeft, Bold, U(2.f));
	Text(MapName(CurrentMap()), X + U(18.f), Y + U(28.f), U(20.f), GoldBright, AlignLeft, Bold, U(1.f));
	Text(State, X + U(18.f), Y + U(56.f), U(14.f), DimInk);
	float KY = Y + U(86.f);
	if (!bHelp)
	{
		KeyHint(TEXT("H"), TEXT("Show the keys"), X + U(18.f), KY, 0.85f);
		return;
	}
	for (const FKeyLine& K : Keys)
	{
		KeyHint(K.Key, K.What, X + U(18.f), KY);
		KY += Step;
	}
}

void AVLHUD::BackToMenu()
{
	// the title screen on the game's first map (as the game starts), New Game open on this preview (?Menu=<key>)
	FString First = TEXT("/Game/Maps/L_Realm");
	if (GConfig)
	{
		FString Configured;
		if (GConfig->GetString(TEXT("/Script/EngineSettings.GameMapsSettings"), TEXT("GameDefaultMap"), Configured, GEngineIni) && !Configured.IsEmpty())
		{
			First = FPackageName::ObjectPathToPackageName(Configured);
		}
	}
	const int32 Map = CurrentMap();
	UE_LOG(LogSovereignRealms, Log, TEXT("hud: back to the menu from the preview of %s"), MapName(Map));
	UGameplayStatics::SetGamePaused(this, false);
	VLLoadingScreen::Travel(this, First, FString::Printf(TEXT("Menu=%s"), VLMaps::Get(Map).Key));
}
