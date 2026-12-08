// The Test World's dev tools panel (the owner, 2026-12-03; UVLDevTools, VLDevTools.h): a small DEV button under the
// pause and help buttons (top right) and, open, a compact panel under it. F10 toggles it. Only in a Test World, never in
// a multiplayer match. Every button is also a vl.Dev.* console command.
#include "VLHUD.h"
#include "VLHUDStyle.h"
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLDevTools.h"
#include "Engine/Canvas.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

using namespace VLStyle;

void AVLHUD::DrawDevPanel()
{
	UVLDevTools* Dev = UVLDevTools::Get(this);
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (!Dev || !Battle || !Dev->IsAvailable() || Battle->GetState() == EVLMatch::Idle)
	{
		return;
	}
	if (DevPanelSynced.Get() != Dev)
	{
		DevPanelSynced = Dev;
		Dev->bPanelOpen = bDevPanelOpen;        // (open or closed as it was left, in the settings; closed at first)
	}
	if (PCtrl && Base == EVLScreen::None && PCtrl->WasInputKeyJustPressed(EKeys::F10))
	{
		Dev->bPanelOpen = !Dev->bPanelOpen;
		UE_LOG(LogSovereignRealms, Log, TEXT("dev: panel %s (F10)"), Dev->bPanelOpen ? TEXT("open") : TEXT("closed"));
	}
	// (2026-12-07: the DEV chip is in the top right row, right of the pause button: DrawTopBar leaves its place,
	// DevChipRect; the panel opens under it and is closed until asked for)
	if (!DevChipRect.bIsValid)
	{
		return;
	}
	const float PW = U(304.f), Pad = U(10.f), Gap = U(4.f), BH = U(26.f);
	const float Right = DevChipRect.Max.X;
	const FLinearColor DevTint = Amber;
	auto Label = [&](const FBox2D& Box, const FString& S, bool bOn, float Pixels)
	{
		TextIn(Box, S, Pixels, bOn ? GoldBright : Parchment, AlignCentre, Bold);
	};
	auto Btn = [&](const FBox2D& Box, uint32 Id, const FString& S, bool bOn = false, float Pixels = 13.f)
	{
		const FBtn B = Button(Box, VLId::Dev + Id);
		ButtonFrame(Box, B, true, bOn);
		Label(FBox2D(Box.Min + FVector2D(0.f, B.bHeld ? U(1.f) : 0.f), Box.Max + FVector2D(0.f, B.bHeld ? U(1.f) : 0.f)), S, bOn, U(Pixels));
		if (B.bClicked) { Click(); }
		return B.bClicked;
	};
	// ---- the DEV button: a tab at the right edge
	{
		const FBox2D Tab = DevChipRect;
		Block(Tab);
		const FBtn B = Button(Tab, VLId::Dev + 0);
		ButtonFrame(Tab, B, true, Dev->bPanelOpen);
		TextIn(FBox2D(Tab.Min + FVector2D(U(12.f), 0.f), Tab.Max), TEXT("DEV"), U(13.f), Dev->bPanelOpen ? GoldBright : DevTint, AlignLeft, Bold, U(1.5f));
		KeyCap(TEXT("F10"), Tab.Max.X - U(9.f), Tab.Min.Y + FMath::RoundToFloat((Tab.GetSize().Y - U(20.f)) * 0.5f), true);
		if (B.bClicked)
		{
			Click();
			Dev->bPanelOpen = !Dev->bPanelOpen;
		}
		if (B.bHover && !Dev->bPanelOpen)
		{
			SetTooltip(Tab, TEXT("Dev tools (F10)"), { TEXT("Time of day, resources, instant builds, fog, healing."), TEXT("Test Worlds only. Console: vl.Dev.*") });
		}
	}
	if (Dev->bPanelOpen != bDevPanelOpen)
	{
		bDevPanelOpen = Dev->bPanelOpen;
		SaveSettings();
	}
	if (!Dev->bPanelOpen)
	{
		return;
	}
	// ---- the panel
	const float RowStep = BH + Gap, HeadH = U(22.f);
	const float PH = Pad + U(24.f) + 4.f * (HeadH + RowStep) + RowStep * 3.f + U(20.f) + Pad;
	const FBox2D P(FVector2D(Right - PW, DevChipRect.Max.Y + U(8.f)), FVector2D(Right, DevChipRect.Max.Y + U(8.f) + PH));
	HudPanel(P);
	const float LX = P.Min.X + Pad, RX = P.Max.X - Pad, IW = RX - LX;
	float Y = P.Min.Y + Pad;
	Text(TEXT("DEV TOOLS"), LX, Y + U(2.f), U(14.f), DevTint, AlignLeft, Bold, U(2.f));
	Text(TEXT("TEST WORLD"), RX, Y + U(4.f), U(11.f), DimInk, AlignRight, Bold, U(1.5f));
	Y += U(24.f);
	auto Head = [&](const TCHAR* Name, const FString& RightText)
	{
		Text(Name, LX, Y + U(4.f), U(12.f), Gold, AlignLeft, Bold, U(2.f));
		const float HW = TextSize(Name, U(12.f), Bold, U(2.f)).X;
		float RW = 0.f;
		if (!RightText.IsEmpty())
		{
			RW = TextSize(RightText, U(12.f)).X + U(8.f);
			Text(RightText, RX, Y + U(4.f), U(12.f), Parchment, AlignRight);
		}
		Fill(LX + HW + U(8.f), Y + U(12.f), FMath::Max(0.f, IW - HW - U(8.f) - RW - U(4.f)), FMath::Max(1.f, U(1.f)), Divider);
		Y += HeadH;
	};
	// (a row of N equal buttons)
	auto Cell = [&](int32 k, int32 N)
	{
		const float CW = (IW - Gap * (N - 1)) / N;
		const float CX = LX + k * (CW + Gap);
		return FBox2D(FVector2D(FMath::RoundToFloat(CX), Y), FVector2D(FMath::RoundToFloat(CX + CW), Y + BH));
	};

	// ---- time of day
	Head(TEXT("TIME"), Dev->DescribeTime());
	{
		static const TCHAR* Names[5] = { TEXT("Dawn"), TEXT("Noon"), TEXT("Golden"), TEXT("Dusk"), TEXT("Night") };
		static const float Seconds[5] = { 12.f, 300.f, 548.f, 606.f, 780.f };
		for (int32 k = 0; k < 5; ++k)
		{
			if (Btn(Cell(k, 5), 1 + k, Names[k], false, 12.f)) { Dev->SetTimeOfDay(Seconds[k]); }
		}
		Y += RowStep;
		const bool bHeld = Dev->IsTimePaused();
		const float Speed = Dev->GetTimeSpeed();
		if (Btn(Cell(0, 4), 6, bHeld ? TEXT("Resume") : TEXT("Pause"), bHeld, 12.f)) { Dev->SetTimePaused(!bHeld); }
		static const float Speeds[3] = { 1.f, 10.f, 60.f };
		static const TCHAR* SpeedNames[3] = { TEXT("1x"), TEXT("10x"), TEXT("60x") };
		for (int32 k = 0; k < 3; ++k)
		{
			if (Btn(Cell(1 + k, 4), 7 + k, SpeedNames[k], !bHeld && FMath::IsNearlyEqual(Speed, Speeds[k]), 12.f)) { Dev->SetTimeSpeed(Speeds[k]); }
		}
		Y += RowStep;
	}
	// ---- resources
	{
		const int32 Me = UVLBattle::Mine();
		Head(TEXT("RESOURCES"), FString::Printf(TEXT("%d gold  %d food"), Battle->GetStock(Me, EVLRes::Gold), Battle->GetStock(Me, EVLRes::Food)));
		if (Btn(Cell(0, 2), 10, TEXT("+1,000 gold"))) { Dev->Give(EVLRes::Gold, 1000); }
		if (Btn(Cell(1, 2), 11, TEXT("+1,000 food"))) { Dev->Give(EVLRes::Food, 1000); }
		Y += RowStep;
		const bool bInf = Dev->IsInfinite();
		if (Btn(FBox2D(FVector2D(LX, Y), FVector2D(RX, Y + BH)), 12, bInf ? TEXT("Infinite resources: ON") : TEXT("Infinite resources: off"), bInf)) { Dev->SetInfinite(!bInf); }
		Y += RowStep;
	}
	// ---- builds
	{
		Head(TEXT("BUILDS"), FString());
		const bool bInstant = Dev->IsInstantBuild();
		if (Btn(FBox2D(FVector2D(LX, Y), FVector2D(RX, Y + BH)), 13, bInstant ? TEXT("Instant build: ON") : TEXT("Instant build: off"), bInstant)) { Dev->SetInstantBuild(!bInstant); }
		Y += RowStep;
		if (Btn(FBox2D(FVector2D(LX, Y), FVector2D(RX, Y + BH)), 14, TEXT("Finish all builds now"))) { Dev->FinishAllBuilds(); }
		Y += RowStep;
	}
	// ---- the map
	{
		Head(TEXT("MAP"), FString());
		const bool bFog = Dev->IsFogOn();
		if (Btn(Cell(0, 2), 15, bFog ? TEXT("Fog: ON") : TEXT("Fog: off"), bFog)) { Dev->SetFog(!bFog); }
		if (Btn(Cell(1, 2), 16, TEXT("Heal & repair"))) { Dev->HealAll(); }
		Y += RowStep;
	}
	Text(TEXT("console: vl.Dev.*"), LX + IW * 0.5f, Y + U(3.f), U(11.f), DimInk, AlignCentre);
}
