// The Test World's dev tools panel (the owner, 2026-12-03; UVLDevTools, VLDevTools.h): a small DEV button under the
// pause and help buttons (top right) and, open, a compact panel under it. F10 toggles it. Only in a Test World, never in
// a multiplayer match. Every button is also a vl.Dev.* console command. Its CONTROL row (F7) plays the enemy's kingdom,
// or both (UVLDevTools::SetControl); while it does, a coloured frame round the view and a tag under the DEV chip say so.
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
	if (PCtrl && Base == EVLScreen::None && PCtrl->WasInputKeyJustPressed(EKeys::F7))
	{
		Dev->SetControl(EVLControl((int32(Dev->GetControl()) + 1) % 3));      // Player > Enemy > Both > Player
		Click();
	}
	if (PCtrl && Base == EVLScreen::None && PCtrl->WasInputKeyJustPressed(EKeys::F8))
	{
		Dev->UnstickSelected();     // (2026-12-09) the selection back along its trail
		Click();
	}
	// ---- whose side is played (dev control): a frame round the view in its colour, and a tag under the DEV chip (under
	// the panel while it is open)
	const EVLControl Control = Dev->GetControl();
	const bool bControlTag = Control != EVLControl::Player;
	const FLinearColor ControlCol = Control == EVLControl::Enemy ? Refuse : PatrolViolet;
	auto ControlTag = [&](float TagY)
	{
		if (!bControlTag || !DevChipRect.bIsValid)
		{
			return;
		}
		const float T = FMath::Max(2.f, U(3.f));
		const FLinearColor Edge(ControlCol.R, ControlCol.G, ControlCol.B, 0.8f);
		Fill(0.f, 0.f, View.X, T, Edge);
		Fill(0.f, View.Y - T, View.X, T, Edge);
		Fill(0.f, 0.f, T, View.Y, Edge);
		Fill(View.X - T, 0.f, T, View.Y, Edge);
		const FString Head = Control == EVLControl::Enemy ? FString(TEXT("CONTROLLING: ENEMY")) : FString(TEXT("CONTROLLING: BOTH SIDES"));
		const FString Sub = FString::Printf(TEXT("%s%s  ·  F7"), Control == EVLControl::Both ? (UVLBattle::Ctl() == UVLBattle::Mine() ? TEXT("showing yours  ·  ") : TEXT("showing the enemy's  ·  ")) : TEXT(""),
			Dev->IsEnemyAIPaused() ? TEXT("enemy AI held") : TEXT("enemy AI running"));
		const float TW = FMath::Max(TextSize(Head, U(14.f), Bold, U(1.5f)).X, TextSize(Sub, U(12.f)).X) + U(24.f);
		const FBox2D Tag(FVector2D(DevChipRect.Max.X - TW, TagY), FVector2D(DevChipRect.Max.X, TagY + U(44.f)));
		HudPanel(Tag);
		Fill(Tag.Min.X, Tag.Min.Y, FMath::Max(2.f, U(4.f)), Tag.GetSize().Y, ControlCol);
		Text(Head, Tag.Max.X - U(12.f), Tag.Min.Y + U(6.f), U(14.f), ControlCol, AlignRight, Bold, U(1.5f));
		Text(Sub, Tag.Max.X - U(12.f), Tag.Min.Y + U(25.f), U(12.f), Parchment, AlignRight);
		Block(Tag);
	};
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
			SetTooltip(Tab, TEXT("Dev tools (F10)"), { TEXT("Time of day, resources, instant builds, fog, healing, unsticking the selection (F8), and which side you control (F7)."), TEXT("Test Worlds only. Console: vl.Dev.*") });
		}
	}
	if (Dev->bPanelOpen != bDevPanelOpen)
	{
		bDevPanelOpen = Dev->bPanelOpen;
		SaveSettings();
	}
	if (!Dev->bPanelOpen)
	{
		ControlTag(DevChipRect.Max.Y + U(8.f));
		return;
	}
	// ---- the panel
	const float RowStep = BH + Gap, HeadH = U(22.f);
	const float PH = Pad + U(24.f) + 5.f * (HeadH + RowStep) + RowStep * 5.f + U(20.f) + Pad;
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
	// ---- control: whose units, buildings and resources the interface commands (UVLDevTools::SetControl)
	{
		Head(TEXT("CONTROL"), FString::Printf(TEXT("acting for %s  ·  F7"), UVLBattle::Ctl() == UVLBattle::Mine() ? TEXT("you") : TEXT("the enemy")));
		static const TCHAR* Names[3] = { TEXT("Player"), TEXT("Enemy"), TEXT("Both") };
		for (int32 k = 0; k < 3; ++k)
		{
			if (Btn(Cell(k, 3), 17 + k, Names[k], int32(Control) == k)) { Dev->SetControl(EVLControl(k)); }
		}
		Y += RowStep;
		const bool bHeld = Dev->IsEnemyAIPaused();
		const FString AI = Control == EVLControl::Player ? FString(TEXT("Enemy AI: runs (you play your side)")) : (bHeld ? FString(TEXT("Enemy AI: HELD while you control it")) : FString(TEXT("Enemy AI: running")));
		if (Btn(FBox2D(FVector2D(LX, Y), FVector2D(RX, Y + BH)), 20, AI, bHeld && Control != EVLControl::Player)) { Dev->SetEnemyAIPaused(!bHeld); }
		Y += RowStep;
	}
	// ---- resources (the controlled side's)
	{
		const int32 Me = UVLBattle::Ctl();
		Head(TEXT("RESOURCES"), FString::Printf(TEXT("%s%d gold  %d food"), Me == UVLBattle::Mine() ? TEXT("") : TEXT("enemy: "), Battle->GetStock(Me, EVLRes::Gold), Battle->GetStock(Me, EVLRes::Food)));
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
		// (2026-12-09) the selected units back along their trail (F8 too, the panel open or not: above)
		if (Btn(FBox2D(FVector2D(LX, Y), FVector2D(RX, Y + BH)), 21, TEXT("Unstick selected  (F8)"))) { Dev->UnstickSelected(); }
		Y += RowStep;
	}
	Text(TEXT("console: vl.Dev.*"), LX + IW * 0.5f, Y + U(3.f), U(11.f), DimInk, AlignCentre);
	ControlTag(P.Max.Y + U(8.f));
}
