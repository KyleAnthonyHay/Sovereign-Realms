// The in-game HUD: resource bar, hints and alerts, minimap, selection panel (troops, or a building with its upgrade
// and recruit buttons), platoon panel, the castle's level card, and the hero view's bits. The main game's
// SRHUDGame.cpp, ported onto UVLBattle / UVLCommand / AVLKing.

#include "VLHUD.h"
#include "VLHUDStyle.h"
#include "SovereignRealms.h"
#include "VLKing.h"
#include "VLGameMode.h"
#include "VLCommand.h"
#include "VLTroopShip.h"
#include "VLGalleon.h"
#include "VLBattle.h"
#include "VLConstruction.h"
#include "VLTroop.h"
#include "VLEnemyAI.h"
#include "VLGrid.h"
#include "VLFog.h"
#include "VLArcherCombat.h"
#include "VLCatapult.h"
#include "VLSwordsmanCombat.h"
#include "VLDevTools.h"
#include "VLDayNight.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/Canvas.h"
#include "CanvasItem.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"

using namespace VLStyle;

namespace
{
	FString Clock(float Seconds)
	{
		const int32 S = FMath::Max(0, FMath::FloorToInt(Seconds));
		return FString::Printf(TEXT("%d:%02d"), S / 60, S % 60);
	}

	/** 7100 -> "7,100". */
	FString Thousands(int32 N)
	{
		FString S = FString::FromInt(FMath::Abs(N));
		for (int32 i = S.Len() - 3; i > 0; i -= 3) { S.InsertAt(i, TEXT(",")); }
		return N < 0 ? TEXT("-") + S : S;
	}

	EVLIcon FormationIcon(EVLFormation Shape)
	{
		switch (Shape)
		{
		case EVLFormation::Column: return EVLIcon::FormColumn;
		case EVLFormation::Wedge: return EVLIcon::FormWedge;
		case EVLFormation::Square: return EVLIcon::FormSquare;
		case EVLFormation::Loose: return EVLIcon::Pop;
		default: return EVLIcon::FormLine;
		}
	}

	EVLIcon StanceIcon(EVLStance Stance)
	{
		return Stance == EVLStance::Defensive ? EVLIcon::StanceDefensive : (Stance == EVLStance::Hold ? EVLIcon::StanceHold : EVLIcon::StanceAggressive);
	}

	EVLIcon BuildingIcon(EVLBuilding Kind)
	{
		switch (Kind)
		{
		case EVLBuilding::Farm: return EVLIcon::Farm;
		case EVLBuilding::Mine: return EVLIcon::Mine;
		case EVLBuilding::Tower: return EVLIcon::Tower;
		case EVLBuilding::Barracks: return EVLIcon::Barracks;
		case EVLBuilding::Range: return EVLIcon::Range;
		case EVLBuilding::Granary: return EVLIcon::Granary;
		case EVLBuilding::Treasury: return EVLIcon::Treasury;
		case EVLBuilding::Workshop: return EVLIcon::Workshop;
		case EVLBuilding::CatapultTower: return EVLIcon::PortraitCatapult;
		default: return EVLIcon::Castle;
		}
	}

	/** 0 swordsman, 1 archer, 2 the king, 3 the spy, 4 a builder, 5 a catapult. */
	constexpr int32 NumKinds = 6;
	int32 KindIndex(const AVLKing* U)
	{
		const FString& K = U->GetKind();
		return !U->IsTroop() ? 2 : (K == TEXT("Spy") ? 3 : (U->IsRanged() ? 1 : (K == TEXT("Builder") ? 4 : (U->IsSiege() ? 5 : 0))));     // (the Spy is ranged too: its own)
	}

	/** The portrait of a kind (KindIndex). */
	EVLPortrait KindPortrait(int32 Kind)
	{
		static const EVLPortrait P[NumKinds] = { EVLPortrait::Swordsman, EVLPortrait::Archer, EVLPortrait::King, EVLPortrait::Spy, EVLPortrait::Builder, EVLPortrait::Catapult };
		return P[FMath::Clamp(Kind, 0, NumKinds - 1)];
	}

	bool IsFighting(AVLKing* U)
	{
		const UVLSwordsmanCombat* S = UVLSwordsmanCombat::For(U, false);
		const UVLArcherCombat* B = UVLArcherCombat::For(U, false);
		return (S && S->IsAttacking()) || (B && B->IsAttacking()) || UVLCatapultCombat::IsFighting(U);
	}

	/** A platoon's (or a selection's) kind, as the main game named them. */
	const TCHAR* KindName(int32 Swords, int32 Archers, int32 Kings, int32 Others = 0)
	{
		return Kings > 0 ? TEXT("King's guard") : (Others > 0 || (Swords > 0 && Archers > 0) ? TEXT("Mixed host") : (Archers == 0 ? TEXT("Swordsmen") : TEXT("Archers")));
	}

	/** Liang-Barsky: clips the segment to the box. False if it lies wholly outside. */
	bool ClipSegment(const FBox2D& Box, FVector2D& P0, FVector2D& P1)
	{
		const FVector2D D = P1 - P0;
		float T0 = 0.f, T1 = 1.f;
		const float P[4] = { float(-D.X), float(D.X), float(-D.Y), float(D.Y) };
		const float Q[4] = { float(P0.X - Box.Min.X), float(Box.Max.X - P0.X), float(P0.Y - Box.Min.Y), float(Box.Max.Y - P0.Y) };
		for (int32 i = 0; i < 4; ++i)
		{
			if (FMath::IsNearlyZero(P[i])) { if (Q[i] < 0.f) { return false; } continue; }
			const float R = Q[i] / P[i];
			if (P[i] < 0.f) { if (R > T1) { return false; } T0 = FMath::Max(T0, R); }
			else { if (R < T0) { return false; } T1 = FMath::Min(T1, R); }
		}
		const FVector2D A0 = P0 + D * T0, A1 = P0 + D * T1;
		P0 = A0; P1 = A1;
		return true;
	}

	bool ShiftDown(const APlayerController* PC) { return PC && (PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift)); }
	bool CtrlDown(const APlayerController* PC)
	{
		// (not Alt / Option any more: it is held to read a button's card, and a click with it held must stay a plain click)
		return PC && (PC->IsInputKeyDown(EKeys::LeftControl) || PC->IsInputKeyDown(EKeys::RightControl) || PC->IsInputKeyDown(EKeys::LeftCommand)
			|| PC->IsInputKeyDown(EKeys::RightCommand));
	}
}

AActor* AVLHUD::SelectedBuilding() const
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (!King || King->IsHeroMode() || !Battle)
	{
		return nullptr;
	}
	AActor* Sel = King->GetSelected();
	if (const FVLBuildingState* St = Sel ? Battle->FindBuilding(Sel) : nullptr; St && St->bDestroyed && St->Kind != EVLBuilding::Mine)
	{
		return nullptr;     // fallen (its actor stays, sunk and hidden): no footprint, reach or panel of it (an abandoned mine stands)
	}
	return (Sel && !Cast<AVLKing>(Sel) && (Battle->FindBuilding(Sel) || UVLCommand::IsTower(Sel))) ? Sel : nullptr;
}

void AVLHUD::DrawGameHUD()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VL_Hud_DrawGameHUD);
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (!PCtrl || !King || !Battle)
	{
		return;
	}
	if (const UVLDevTools* Dev = UVLDevTools::Get(this))
	{
		Dev->SyncControlSide(King);         // (dev control, Both: the interface shows the side of what is selected)
	}
	PickInput();        // (an open state list takes its clicks before any button under it: VLHUD.h, EPick)
	// the played Spy's spyglass at his eye (VLSpyScope.cpp): the view is the glass's. The interface goes behind its
	// black surround as that closes in; then only his health and the keys that matter are drawn, over it
	const float Scope = ScopeShare();
	if (Scope >= 0.5f)
	{
		MapRect = PlatoonRect = FBox2D(ForceInit);
		bAssignOpen = false;
		ClosePicker();
		DrawScope(Scope);
		DrawHeroBottom();
		return;
	}
	DrawTopBar();
	const float Y = DrawHints(U(10.f + 52.f + 8.f));
	DrawAlerts(Y);
	MapRect = PlatoonRect = FBox2D(ForceInit);
	bAssignDrawn = false;
	{
		// bottom row, left to right: minimap, the Build button (its menu over the selection panel), selection panel
		// ... platoons on the right edge. The hero view keeps the minimap and the platoon panel (the owner's call,
		// 2026-11-22): the build menu and the selection panel are the overview's.
		const bool bHero = King->IsHeroMode();
		// (2026-12-07: a small map in the hero views, as the owner's mock-up; the overview's a little smaller than it was)
		const float M = U(Margin), MapSize = U(bHero ? 200.f : 240.f);
		const FBox2D MapBox(FVector2D(M, View.Y - M - MapSize), FVector2D(M + MapSize, View.Y - M));
		DrawMinimap(MapBox);
		if (!bHero)
		{
			DrawBuildMenu(MapBox.Max.X + U(8.f), View.Y - M);
			const float SX = MapBox.Max.X + U(8.f) + U(76.f) + U(10.f);
			// (its room: up to the platoon panel, which DrawPlatoonPanel puts 292 wide on the right edge. On a view
			// narrower than about 16:9 that is less than the panel's design width: it is drawn smaller there)
			DrawSelectionPanel(SX, View.Y - M, View.X - M - U(292.f) - U(8.f) - SX);
		}
		if (!King->IsFirstPersonView())
		{
			DrawPlatoonPanel();         // (first person: the lower right is the arm's; the platoons are the overview's)
		}
		if (!bHero)
		{
			DrawPlacement();
			DrawClearHint();
		}
	}
	if (!bAssignDrawn)
	{
		bAssignOpen = false;        // (the command card with its Assign button is not up: the picker is put away)
	}
	DrawHeroBits();
	DrawCastleCard();
	DrawChipList();
	DrawDevPanel();         // (a Test World's dev tools, top right: VLHUDDev.cpp)
	DrawPicker();           // (an open state list over the panels: VLHUD.h, EPick)
	if (Scope > 0.f)
	{
		DrawScope(Scope);
	}
}

// ---------------------------------------------------------------------------- the Builders' / Spy's list

namespace
{
	/** What a unit is doing, for its row of the list: a Builder's job (building, repairing, claiming a mine, walking
	 *  to it), a walk, a fight, a standing order, or idle. */
	FString UnitDoing(const UObject* Context, AVLKing* Un)
	{
		const UVLBattle* Battle = UVLBattle::Get(Context);
		const UVLCommand* Command = UVLCommand::Get(Context);
		if (Cast<APlayerController>(Un->GetController()) && Un->IsHeroMode())
		{
			return TEXT("Played by you");
		}
		if (UVLBuilderWork::IsBuilder(Un))
		{
			const UVLBuilderWork* W = UVLBuilderWork::For(Un, false);
			FString S = Un->IsOnOrderShown() ? TEXT("Walking") : TEXT("Idle");
			if (const AActor* Job = W ? W->GetJob() : nullptr)
			{
				const FVLBuildingState* St = Battle ? Battle->FindBuilding(Job) : nullptr;
				const bool bAt = UVLBuilderWork::IsAtWork(Un);
				const FString Name = St ? St->Name : FString(TEXT("building"));
				if (St && St->IsSite())
				{
					const bool bMine = St->Kind == EVLBuilding::Mine;
					S = bAt ? FString::Printf(TEXT("%s the %s (%d%%)"), bMine ? TEXT("Claiming") : TEXT("Building"), *Name, FMath::Clamp(FMath::FloorToInt(St->Build * 100.f), 0, 99))
						: FString::Printf(TEXT("Walking to %s the %s"), bMine ? TEXT("claim") : TEXT("build"), *Name);
				}
				else
				{
					S = bAt ? FString::Printf(TEXT("Repairing the %s"), *Name) : FString::Printf(TEXT("Walking to repair the %s"), *Name);
				}
			}
			if (W && W->HasTasks())
			{
				S += FString::Printf(TEXT("  ·  +%d queued"), W->GetTasks().Num());
			}
			return S;
		}
		if (FVector Spot; Command && Command->GroundAimOf(Un, Spot))
		{
			return TEXT("Attack ground");
		}
		if (IsFighting(Un))
		{
			return TEXT("Fighting");
		}
		if (const FString Doing = Command ? Command->DescribeOrders({ Un }) : FString(); !Doing.IsEmpty())
		{
			return Doing;
		}
		if (Un->IsGarrisoned())
		{
			return TEXT("On a watch tower");
		}
		return Un->IsOnOrderShown() ? TEXT("Walking") : TEXT("Idle");
	}
}

void AVLHUD::DrawChipList()
{
	HoverUnit = nullptr;
	if (ChipList == 0)
	{
		return;
	}
	UVLBattle* Battle = UVLBattle::Get(this);
	UVLConstruction* C = UVLConstruction::Get(this);
	UVLCommand* Command = UVLCommand::Get(this);
	if (!Battle || !C || !Command || !King || King->IsHeroMode() || !TopBarRect.bIsValid || Base != EVLScreen::None)
	{
		ChipList = 0;
		return;
	}
	if (ChipList == 3)
	{
		DrawHeroList();
		return;
	}
	const bool bBuilders = ChipList == 1;
	TArray<AVLKing*> Who;
	if (bBuilders)
	{
		C->GetBuilders(UVLBattle::Ctl(), Who);
	}
	else
	{
		for (AVLKing* Un : UnitsThisFrame().Live)
		{
			if (Un->IsAlive() && Un->Team == UVLBattle::Ctl() && Un->GetKind() == TEXT("Spy"))
			{
				Who.Add(Un);
			}
		}
	}
	Who.Sort([](const AVLKing& A0, const AVLKing& B0) { return A0.GetDisplayName() < B0.GetDisplayName(); });
	const bool bAll = Who.Num() > 1;
	const float W = U(400.f), Pad = U(8.f), HeadH = U(30.f), RowH = U(46.f), AllH = U(32.f), Gap = U(4.f);
	const float H = HeadH + (bAll ? AllH + Gap : 0.f) + FMath::Max(Who.Num(), 1) * (RowH + Gap) + Pad;
	const float X = FMath::Clamp(FMath::RoundToFloat(ChipListChip.Min.X), U(8.f), FMath::Max(U(8.f), View.X - W - U(8.f))), Y = TopBarRect.Max.Y + U(6.f);
	const FBox2D Box(FVector2D(X, Y), FVector2D(X + W, Y + H));
	HudPanel(Box);
	Text(bBuilders ? TEXT("BUILDERS") : TEXT("SPY"), X + U(14.f), Y + U(7.f), U(15.f), GoldBright, AlignLeft, Bold, U(2.f));
	Text(TEXT("click: go to and select   ·   twice: play it"), Box.Max.X - U(14.f), Y + U(9.f), U(12.f), DimInk, AlignRight);
	float RY = Y + HeadH;
	auto GoTo = [&](const TArray<AVLKing*>& Units)
	{
		FVector Mid = FVector::ZeroVector;
		for (const AVLKing* Un : Units) { Mid += Un->GetFeet() / Units.Num(); }
		King->SelectByName(Units[0]->GetDisplayName());
		Command->Select(Units);
		King->LookAt(Mid, -1.f, 1e31f);
		Click();
		ChipList = 0;
		UE_LOG(LogSovereignRealms, Log, TEXT("hud: %s list: went to %s%s"), bBuilders ? TEXT("Builders'") : TEXT("Spy's"), *Units[0]->GetDisplayName(), Units.Num() > 1 ? *FString::Printf(TEXT(" and %d more"), Units.Num() - 1) : TEXT(""));
	};
	if (bAll)
	{
		const FBox2D Row(FVector2D(X + Pad, RY), FVector2D(Box.Max.X - Pad, RY + AllH));
		const FBtn B = Button(Row, VLId::ChipRow);
		Fill(Row.Min.X, Row.Min.Y, Row.Max.X - Row.Min.X, AllH, FMath::Lerp(Inset, ButtonHot, B.Hot * 0.7f));
		TextIn(FBox2D(Row.Min + FVector2D(U(12.f), 0.f), Row.Max), FString::Printf(TEXT("All %d Builders"), Who.Num()), U(14.f), B.bHover ? GoldBright : Parchment, AlignLeft, Bold);
		RY += AllH + Gap;
		if (B.bClicked) { GoTo(Who); return; }
	}
	if (Who.Num() == 0)
	{
		const bool bLocked = !bBuilders && Battle->GetCastleLevel(UVLBattle::Ctl()) < VLRules::SpyCastleLevel;
		TextIn(FBox2D(FVector2D(X + Pad, RY), FVector2D(Box.Max.X - Pad, RY + RowH)), bBuilders ? FString(TEXT("No Builders: train one at the castle"))
			: (bLocked ? FString::Printf(TEXT("Locked: the castle at level %d trains the Spy"), VLRules::SpyCastleLevel) : FString(TEXT("No Spy in the field: train one at the castle"))), U(14.f), DimInk, AlignCentre);
	}
	for (int32 i = 0; i < Who.Num() && i < 24; ++i)
	{
		AVLKing* Un = Who[i];
		const FBox2D Row(FVector2D(X + Pad, RY), FVector2D(Box.Max.X - Pad, RY + RowH));
		RY += RowH + Gap;
		const FBtn B = Button(Row, VLId::ChipRow + 1 + i);
		const bool bSel = Command->IsSelected(Un);
		Fill(Row.Min.X, Row.Min.Y, Row.Max.X - Row.Min.X, RowH, bSel ? FLinearColor(0.20f, 0.155f, 0.05f, 0.95f) : FMath::Lerp(Inset, ButtonHot, B.Hot * 0.7f));
		if (bSel || B.bHover) { Outline(Row, bSel ? Gold : A(GoldBright, 0.8f), FMath::Max(1.f, U(1.f))); }
		const float PS = U(36.f);
		Portrait(VLPortraitOf(Un->GetKind()), Row.Min.X + U(6.f), Row.Min.Y + (RowH - PS) * 0.5f, PS);
		const float TX = Row.Min.X + U(6.f) + PS + U(10.f);
		const float Frac = Un->GetHealthFrac();
		Text(Un->GetDisplayName(), TX, Row.Min.Y + U(4.f), U(15.f), Parchment, AlignLeft, Bold);
		const FString Doing = UnitDoing(this, Un);
		const bool bIdle = Doing.StartsWith(TEXT("Idle"));
		Text(Doing, TX, Row.Min.Y + U(24.f), U(13.f), bIdle ? Amber : (Doing.StartsWith(TEXT("Fighting")) ? Refuse : DimInk));
		Text(FString::Printf(TEXT("%.0f / %.0f"), FMath::CeilToFloat(Un->GetHealth()), Un->MaxHealth), Row.Max.X - U(10.f), Row.Min.Y + U(5.f), U(13.f), Frac < HealthBarRed ? Refuse : Parchment, AlignRight, Bold);
		Meter(Row.Max.X - U(10.f) - U(70.f), Row.Min.Y + U(27.f), U(70.f), U(6.f), Frac, Health(Frac));
		if (B.bHover)
		{
			HoverUnit = Un;         // (marked in the world: DrawUnitHighlight)
		}
		if (B.bClicked)
		{
			// a click: selected and looked at (the list stays open, as the heroes'); a second on the same row within
			// 0.35 s: played, as a double click on it in the world (the owner 2026-11-30). (HeroListLast is shared
			// with the hero list, offset: only one list is open at a time.)
			const bool bDouble = HeroListLast == 100 + i && Now - HeroListLastTime < 0.35;
			HeroListLast = 100 + i;
			HeroListLastTime = Now;
			if (bDouble)
			{
				Click();
				PendingHeroView = Un;
				ChipList = 0;
				UE_LOG(LogSovereignRealms, Log, TEXT("hud: %s list: %s played"), bBuilders ? TEXT("Builders'") : TEXT("Spy's"), *Un->GetDisplayName());
				return;
			}
			const int32 Keep = ChipList;
			GoTo({ Un });
			ChipList = Keep;
			return;
		}
	}
	// a click anywhere else puts the list away (its own chip toggles it)
	if (PCtrl && PCtrl->WasInputKeyJustPressed(EKeys::LeftMouseButton) && bMouse && !Box.IsInside(Mouse) && !ChipListChip.IsInside(Mouse))
	{
		ChipList = 0;
	}
}

void AVLHUD::DrawJonathanOffer(const FBox2D& Row)
{
	// the hero list's row for Jonathan before he is bought: locked (greyed: "Unlocks at Castle level 3"), or unlocked
	// with his price and a Buy button (no training: he is at the castle's door at once; UVLBattle::BuyJonathan)
	UVLBattle* Battle = UVLBattle::Get(this);
	const bool bUnlocked = Battle->IsJonathanUnlocked(UVLBattle::Ctl());
	const FVLCost Cost = UVLBattle::JonathanCost();
	const float RowH = Row.Max.Y - Row.Min.Y;
	Fill(Row.Min.X, Row.Min.Y, Row.Max.X - Row.Min.X, RowH, bUnlocked ? FLinearColor(0.16f, 0.13f, 0.05f, 0.95f) : A(Inset, 0.7f));
	if (bUnlocked) { Outline(Row, A(Gold, 0.7f), FMath::Max(1.f, U(1.f))); }
	const float PS = U(36.f);
	Portrait(EVLPortrait::Jonathan, Row.Min.X + U(6.f), Row.Min.Y + (RowH - PS) * 0.5f, PS, bUnlocked ? FLinearColor::White : FLinearColor(0.45f, 0.45f, 0.5f, 0.7f));
	const float TX = Row.Min.X + U(6.f) + PS + U(10.f);
	Text(TEXT("Jonathan"), TX, Row.Min.Y + U(4.f), U(15.f), bUnlocked ? Parchment : DimInk, AlignLeft, Bold);
	if (!bUnlocked)
	{
		Text(FString::Printf(TEXT("Locked  ·  Unlocks at Castle level %d"), VLRules::JonathanCastleLevel), TX, Row.Min.Y + U(24.f), U(13.f), DimInk);
		Icon(EVLIcon::Castle, Row.Max.X - U(34.f), Row.Min.Y + (RowH - U(24.f)) * 0.5f, U(24.f), FLinearColor(0.45f, 0.45f, 0.5f, 0.8f));
		return;
	}
	Text(TEXT("Unlocked  ·  no training"), TX, Row.Min.Y + U(24.f), U(13.f), GoldBright);
	// Buy: the price on the button, red where the stores fall short
	const FString Why = Battle->JonathanBuyRefusal(UVLBattle::Ctl());
	const bool bEnabled = Why.IsEmpty();
	const float BW = U(150.f);
	const FBox2D R(FVector2D(Row.Max.X - U(6.f) - BW, Row.Min.Y + U(5.f)), FVector2D(Row.Max.X - U(6.f), Row.Max.Y - U(5.f)));
	FBtn B = Button(R, VLId::ChipRow + 3);
	if (!bEnabled) { B.Hot *= 0.3f; }
	ButtonFrame(R, B, bEnabled);
	const float Lift = B.bHeld ? U(1.f) : 0.f;
	const float MidY = R.Min.Y + (R.Max.Y - R.Min.Y) * 0.5f;
	Text(TEXT("Buy"), R.Min.X + U(10.f), MidY - U(9.f) + Lift, U(14.f), bEnabled ? Parchment : DimInk, AlignLeft, Bold);
	const bool bGold = Battle->GetStock(UVLBattle::Ctl(), EVLRes::Gold) >= Cost.Gold;
	const bool bFood = Battle->GetStock(UVLBattle::Ctl(), EVLRes::Food) >= Cost.Food;
	float CX = R.Min.X + U(46.f);
	Icon(EVLIcon::Coin, CX, MidY - U(8.f) + Lift, U(16.f));
	Text(FString::FromInt(Cost.Gold), CX + U(18.f), MidY - U(9.f) + Lift, U(14.f), bGold ? Gold : Refuse, AlignLeft, Bold);
	CX += U(54.f);
	Icon(EVLIcon::Food, CX, MidY - U(8.f) + Lift, U(16.f));
	Text(FString::FromInt(Cost.Food), CX + U(18.f), MidY - U(9.f) + Lift, U(14.f), bFood ? Parchment : Refuse, AlignLeft, Bold);
	if (B.bHover)
	{
		TArray<FString> Lines;
		Lines.Add(TEXT("The archer prince: a long, fast bow, quicker on his feet than the King. Takes no housing."));
		Lines.Add(FString::Printf(TEXT("Cost %d gold + %d food, once. No training: he is at the castle's door at once."), Cost.Gold, Cost.Food));
		Lines.Add(TEXT("If he falls he comes back to the castle by himself, free."));
		if (!bEnabled) { Lines.Add(Why + TEXT(".")); }
		SetTooltip(R, TEXT("Buy Jonathan"), Lines);
	}
	if (B.bClicked)
	{
		const bool bOk = Battle->BuyJonathan(UVLBattle::Ctl());      // (refused: it says why, with the error sound)
		if (bOk) { Click(); }
		UE_LOG(LogSovereignRealms, Log, TEXT("hud: hero list: buy Jonathan -> %s"), bOk ? TEXT("bought") : *Why);
	}
}

void AVLHUD::DrawHeroList()
{
	// (DrawChipList has checked the battle, the overview and the top bar)
	UVLBattle* Battle = UVLBattle::Get(this);
	UVLCommand* Command = UVLCommand::Get(this);
	AVLKing* David = nullptr;
	for (AVLKing* Un : Battle->AllUnits())
	{
		if (Un && !Un->IsTroop() && Un->Team == UVLBattle::Ctl())
		{
			David = Un;
			break;
		}
	}
	AVLTroop* Jonathan = Battle->GetJonathan(UVLBattle::Ctl());
	struct FHeroRow { AVLKing* Unit; FString Name; EVLPortrait Face; float Wait; };
	TArray<FHeroRow, TInlineAllocator<2>> Rows;
	const bool bCastle = Battle->GetCastle(UVLBattle::Ctl()) != nullptr;
	Rows.Add({ David, TEXT("King David"), EVLPortrait::King, David && !David->IsAlive() ? FMath::Max(0.f, VLRules::KingRespawnSeconds - David->DeadFor()) : 0.f });
	Rows.Add({ Jonathan, TEXT("Jonathan"), EVLPortrait::Jonathan, Jonathan && Jonathan->IsAlive() ? 0.f : Battle->GetJonathanWait(UVLBattle::Ctl()) });
	// Jonathan not bought yet: his row is greyed and locked until the castle's level 3, then shows his price and Buy
	const bool bJonathanOwned = Jonathan || Battle->HasJonathanCome(UVLBattle::Ctl()) || Battle->IsJonathanBought(UVLBattle::Ctl());
	const APawn* Played = PCtrl ? PCtrl->GetPawn() : nullptr;
	const float W = U(440.f), Pad = U(8.f), HeadH = U(30.f), RowH = U(46.f), Gap = U(4.f);
	const float H = HeadH + Rows.Num() * (RowH + Gap) + Pad;
	const float X = FMath::Clamp(FMath::RoundToFloat(ChipListChip.Min.X), U(8.f), FMath::Max(U(8.f), View.X - W - U(8.f))), Y = TopBarRect.Max.Y + U(6.f);
	const FBox2D Box(FVector2D(X, Y), FVector2D(X + W, Y + H));
	HudPanel(Box);
	Text(TEXT("HEROES"), X + U(14.f), Y + U(7.f), U(15.f), GoldBright, AlignLeft, Bold, U(2.f));
	Text(TEXT("click: go to and select   ·   twice: play him"), Box.Max.X - U(14.f), Y + U(9.f), U(12.f), DimInk, AlignRight);
	float RY = Y + HeadH;
	for (int32 i = 0; i < Rows.Num(); ++i)
	{
		const FHeroRow& R = Rows[i];
		AVLKing* Un = R.Unit && R.Unit->IsAlive() ? R.Unit : nullptr;
		const FBox2D Row(FVector2D(X + Pad, RY), FVector2D(Box.Max.X - Pad, RY + RowH));
		RY += RowH + Gap;
		if (i == 1 && !bJonathanOwned)
		{
			DrawJonathanOffer(Row);
			continue;
		}
		const FBtn B = Button(Row, VLId::ChipRow + 1 + i);
		const bool bSel = Un && Command->IsSelected(Un);
		Fill(Row.Min.X, Row.Min.Y, Row.Max.X - Row.Min.X, RowH, bSel ? FLinearColor(0.20f, 0.155f, 0.05f, 0.95f) : FMath::Lerp(Inset, ButtonHot, (Un ? B.Hot : 0.f) * 0.7f));
		if (Un && (bSel || B.bHover)) { Outline(Row, bSel ? Gold : A(GoldBright, 0.8f), FMath::Max(1.f, U(1.f))); }
		const float PS = U(36.f);
		Portrait(R.Face, Row.Min.X + U(6.f), Row.Min.Y + (RowH - PS) * 0.5f, PS, Un ? FLinearColor::White : FLinearColor(1.f, 0.55f, 0.5f, 0.85f));
		const float TX = Row.Min.X + U(6.f) + PS + U(10.f);
		Text(R.Name, TX, Row.Min.Y + U(4.f), U(15.f), Un ? Parchment : DimInk, AlignLeft, Bold);
		// played / in the field (what he is doing) / fallen: back at the castle in so long
		FString State;
		FLinearColor StateCol = DimInk;
		if (Un && Un == Played)
		{
			State = TEXT("Played");
			StateCol = GoldBright;
		}
		else if (Un)
		{
			State = TEXT("Alive  ·  ") + UnitDoing(this, Un);
		}
		else
		{
			State = bCastle ? FString::Printf(TEXT("Fallen  ·  back at the castle in %s"), *Countdown(R.Wait)) : FString(TEXT("Fallen"));
			StateCol = Refuse;
		}
		Text(State, TX, Row.Min.Y + U(24.f), U(13.f), StateCol);
		if (Un)
		{
			const float Frac = Un->GetHealthFrac();
			Text(FString::Printf(TEXT("%.0f / %.0f"), FMath::CeilToFloat(Un->GetHealth()), Un->MaxHealth), Row.Max.X - U(10.f), Row.Min.Y + U(5.f), U(13.f), Frac < HealthBarRed ? Refuse : Parchment, AlignRight, Bold);
			Meter(Row.Max.X - U(10.f) - U(70.f), Row.Min.Y + U(27.f), U(70.f), U(6.f), Frac, Health(Frac));
			if (B.bHover)
			{
				HoverUnit = Un;
			}
		}
		if (B.bClicked)
		{
			if (!Un)
			{
				Click(true);
				continue;
			}
			// a click: selected and looked at (the list stays open); a second on the same row within 0.35 s: played
			// (as Enter with him selected, or J)
			const bool bDouble = HeroListLast == i && Now - HeroListLastTime < 0.35;
			HeroListLast = i;
			HeroListLastTime = Now;
			Click();
			if (bDouble)
			{
				PendingHeroView = Un;
				ChipList = 0;
				UE_LOG(LogSovereignRealms, Log, TEXT("hud: hero list: %s played"), *R.Name);
				return;
			}
			King->SelectByName(i == 0 ? FString(TEXT("king")) : Un->GetDisplayName());
			Command->Select({ Un });
			King->LookAt(Un->GetFeet(), -1.f, 1e31f);
			UE_LOG(LogSovereignRealms, Log, TEXT("hud: hero list: went to %s"), *R.Name);
		}
	}
	if (PCtrl && PCtrl->WasInputKeyJustPressed(EKeys::LeftMouseButton) && bMouse && !Box.IsInside(Mouse) && !ChipListChip.IsInside(Mouse))
	{
		ChipList = 0;
	}
}

// ---------------------------------------------------------------------------- the castle's corners

void AVLHUD::DrawCornerRow(float X, float Y, float Right, AActor* Castle)
{
	UVLBattle* Battle = UVLBattle::Get(this);
	const FVLBuildingState* St = Battle ? Battle->FindBuilding(Castle) : nullptr;
	if (!St || St->Kind != EVLBuilding::Castle)
	{
		return;
	}
	const VLRules::FLevel& Lv = VLRules::Level(EVLBuilding::Castle, St->Level);
	const int32 Manned = VLRules::CastleCorners(St->Level);
	const float Max = Battle->CornerMaxHealth(*St);
	int32 Up = 0;
	for (int32 i = 0; i < Manned; ++i)
	{
		Up += Battle->IsCornerUp(*St, i) ? 1 : 0;
	}
	float CX = X + Text(FString::Printf(TEXT("Corners %d/%d"), Up, Manned), X, Y, U(14.f), Up < Manned ? Refuse : Parchment, AlignLeft, Bold) + U(10.f);
	// a bar a corner, in the order 0 front left, 1 front right, 2 back left, 3 back right
	const float BW = U(30.f), BH = U(7.f), BY = Y + U(6.f);
	TArray<FString> Lines;
	static const TCHAR* Names[4] = { TEXT("Front left"), TEXT("Front right"), TEXT("Back left"), TEXT("Back right") };
	for (int32 i = 0; i < VLRules::MaxCorners; ++i, CX += BW + U(6.f))
	{
		if (i >= Manned)
		{
			Fill(CX, BY, BW, BH, FLinearColor(0.10f, 0.10f, 0.11f, 0.6f));
			Lines.Add(FString::Printf(TEXT("%s: no archer yet (the castle's level %d)"), Names[i], i < 2 ? 2 : (i == 2 ? 4 : 6)));
			continue;
		}
		const float Frac = St->CornerHealth[i] / FMath::Max(Max, 1.f);
		if (St->bCornerDown[i] && !St->bCornerRepair[i])
		{
			Fill(CX, BY, BW, BH, A(Refuse, 0.55f));
		}
		else
		{
			Meter(CX, BY, BW, BH, Frac, St->bCornerDown[i] ? Amber : Health(Frac));
		}
		Lines.Add(FString::Printf(TEXT("%s: %.0f / %.0f%s"), Names[i], St->CornerHealth[i], Max,
			St->bCornerRepair[i] ? TEXT(" (being mended)") : (St->bCornerDown[i] ? TEXT(" (knocked out: no archer)") : TEXT(""))));
	}
	const FBox2D Bars(FVector2D(X, Y), FVector2D(CX, Y + U(18.f)));
	if (Bars.IsInside(Mouse) && bMouse)
	{
		Lines.Insert(FString::Printf(TEXT("Its archers stand on its corner turrets (4 at most). Each manned corner: %.0f health, an archer shooting %.0f every %.1f s to %.0f m."), Max, Lv.Damage, Lv.Interval, Lv.Range / 100.f), 0);
		Lines.Add(TEXT("Blows and arrows that land on a manned corner hurt the corner, not the castle. At 0 its archer is lost."));
		Lines.Add(FString::Printf(TEXT("Repairs cost %.0f gold a point of health a corner lacks (at least %d); Builders at the castle mend them."), VLRules::CornerRepairGoldPerHp, VLRules::CornerRepairMinGold));
		SetTooltip(Bars, TEXT("The castle's corners"), Lines);
	}
	if (!UVLBattle::Commands(St->Team))
	{
		return;
	}
	// Repair: pays for every damaged corner and sends the selected Builders (none selected: the nearest free one)
	const int32 Cost = Battle->CornerRepairCost(*St);
	const bool bMending = St->NeedsCornerWork();
	// (on the line under the bars)
	CX = X;
	Y += U(21.f);
	if (Cost <= 0)
	{
		if (bMending)
		{
			Text(St->BuildersAt > 0 ? FString::Printf(TEXT("Mending  ·  %d Builder%s"), St->BuildersAt, St->BuildersAt == 1 ? TEXT("") : TEXT("s")) : FString(TEXT("Paid: send a Builder")),
				CX, Y, U(13.f), St->BuildersAt > 0 ? GoldBright : Amber);
		}
		return;
	}
	const float RW = FMath::Max(U(60.f), FMath::Min(U(150.f), Right - CX));
	const FBox2D R(FVector2D(CX, Y - U(3.f)), FVector2D(CX + RW, Y + U(19.f)));
	const bool bGold = Battle->GetStock(UVLBattle::Ctl(), EVLRes::Gold) >= Cost;
	FBtn B = Button(R, VLId::CornerRepair);
	ButtonFrame(R, B, bGold);
	Icon(EVLIcon::Coin, R.Min.X + U(5.f), R.Min.Y + U(3.f), U(15.f));
	TextIn(FBox2D(R.Min + FVector2D(U(23.f), 0.f), R.Max), FString::Printf(TEXT("Repair  %d"), Cost), U(13.f), bGold ? Gold : Refuse, AlignLeft, Bold);
	if (B.bHover)
	{
		SetTooltip(R, TEXT("Repair the corners"), { FString::Printf(TEXT("Pay %d gold now; Builders at the castle mend the damaged corners (%.0f a second each)."), Cost, VLBuild::RepairPerSecond),
			TEXT("Sends the selected Builders, or the nearest free one. A knocked-out corner's archer is back once it is whole."),
			TEXT("Or: select Builders and right-click the castle (that pays too).") });
	}
	if (B.bClicked)
	{
		UVLConstruction* C = UVLConstruction::Get(this);
		UVLCommand* Command = UVLCommand::Get(this);
		TArray<AVLKing*> Sel, Builders;
		if (Command) { Command->GetSelection(Sel); }
		Builders = Sel.FilterByPredicate([](const AVLKing* U2) { return UVLBuilderWork::IsBuilder(U2) && U2->IsAlive() && UVLBattle::Commands(U2->Team); });
		if (Builders.Num() == 0 && C)
		{
			// the nearest Builder that is not at work
			TArray<AVLKing*> All;
			C->GetBuilders(UVLBattle::Ctl(), All);
			AVLKing* Best = nullptr;
			float BestD = TNumericLimits<float>::Max();
			for (AVLKing* U2 : All)
			{
				const float D = Battle->DistanceTo(Castle, U2->GetFeet()) + (UVLBuilderWork::IsAtWork(U2) ? 1e6f : 0.f);
				if (D < BestD) { BestD = D; Best = U2; }
			}
			if (Best) { Builders.Add(Best); }
		}
		const bool bPaid = Battle->PayCornerRepair(Castle);
		Click(!bPaid);
		if (bPaid && C && Builders.Num() > 0)
		{
			C->OrderWork(Builders, Castle, true);
		}
		else if (bPaid)
		{
			Battle->PushAlert(TEXT("Paid: train a Builder at the castle to mend the corners"));
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("hud: castle corners: repair %d gold %s, %d Builder(s) sent"), Cost, bPaid ? TEXT("paid") : TEXT("refused"), bPaid ? Builders.Num() : 0);
	}
}

// ---------------------------------------------------------------------------- the Assign picker

void AVLHUD::DrawAssignPicker(const TArray<AVLKing*>& Units, const FBox2D& Anchor, float Bottom)
{
	UVLCommand* Command = UVLCommand::Get(this);
	bAssignDrawn = true;
	if (!bAssignOpen || !Command)
	{
		return;
	}
	// six chips, one per platoon slot, over the Assign button: a formed platoon shows how many it has (the selection
	// joins it, its members stay), an empty slot reads "new" (the selection forms it)
	const int32 Num = UVLCommand::MaxPlatoons;
	const float CW = U(58.f), CH = U(62.f), Gap = U(6.f), Pad = U(10.f), HeadH = U(26.f);
	const float W = 2.f * Pad + Num * CW + (Num - 1) * Gap, H = HeadH + CH + Pad;
	const float X = FMath::Clamp(FMath::RoundToFloat(Anchor.GetCenter().X - W * 0.5f), U(8.f), FMath::Max(U(8.f), View.X - W - U(8.f))), Y = Bottom - H;
	const FBox2D Box(FVector2D(X, Y), FVector2D(X + W, Y + H));
	HudPanel(Box);
	Text(TEXT("ASSIGN TO PLATOON"), X + Pad, Y + U(6.f), U(13.f), GoldBright, AlignLeft, Bold, U(2.f));
	Text(TEXT("or Ctrl + 1-6"), Box.Max.X - Pad, Y + U(7.f), U(12.f), DimInk, AlignRight);
	for (int32 i = 0; i < Num; ++i)
	{
		TArray<AVLKing*> Members;
		Command->GetPlatoon(i, Members);
		// the platoon the selection is already in (all of it): lit, and a click takes the selection out of it
		const bool bIn = Command->AllInPlatoon(i, Units);
		const FBox2D Chip(FVector2D(X + Pad + i * (CW + Gap), Y + HeadH), FVector2D(X + Pad + i * (CW + Gap) + CW, Y + HeadH + CH));
		const FBtn B = Button(Chip, VLId::Assign + i);
		const FLinearColor PCol = PlatoonColor(i);
		ButtonFrame(Chip, B, true, bIn);
		TextIn(FBox2D(Chip.Min + FVector2D(0.f, U(4.f)), FVector2D(Chip.Max.X, Chip.Min.Y + U(36.f))), FString::FromInt(i + 1), U(24.f), Members.Num() > 0 ? PCol : A(PCol, 0.55f), AlignCentre, Black);
		TextIn(FBox2D(FVector2D(Chip.Min.X, Chip.Max.Y - U(24.f)), Chip.Max), Members.Num() > 0 ? FString::Printf(TEXT("%d in it"), Members.Num()) : FString(TEXT("new")), U(12.f),
			Members.Num() > 0 ? Parchment : DimInk, AlignCentre);
		if (B.bHover)
		{
			if (bIn)
			{
				SetTooltip(Chip, FString::Printf(TEXT("Leave platoon %d"), i + 1),
					{ Members.Num() > Units.Num() ? FString::Printf(TEXT("The selected troops are taken out of it: its other %d stay."), Members.Num() - Units.Num())
						: FString(TEXT("The selected troops are taken out of it: nobody is left, so it is disbanded.")) });
			}
			else
			{
				SetTooltip(Chip, Members.Num() > 0 ? FString::Printf(TEXT("Join platoon %d   [Ctrl+%d]"), i + 1, i + 1) : FString::Printf(TEXT("Form platoon %d   [Ctrl+%d]"), i + 1, i + 1),
					{ Members.Num() > 0 ? FString::Printf(TEXT("The selected troops join its %d: nobody is put out of it."), Members.Num()) : FString(TEXT("The selected troops become this platoon.")),
					  TEXT("A troop already in another platoon leaves that one.") });
			}
		}
		if (B.bClicked)
		{
			Click();
			if (bIn)
			{
				// the platoon it is already assigned to: clicked again, the selection leaves it (user request 2026-11-23)
				Command->RemoveFromPlatoon(i, Units);
				UE_LOG(LogSovereignRealms, Log, TEXT("hud: Assign: %d unit(s) out of platoon %d (it had %d)"), Units.Num(), i + 1, Members.Num());
			}
			else
			{
				Command->AddToPlatoon(i, Units);
				UE_LOG(LogSovereignRealms, Log, TEXT("hud: Assign: %d unit(s) to platoon %d (it had %d)"), Units.Num(), i + 1, Members.Num());
			}
			bAssignOpen = false;
			return;
		}
	}
	// a click anywhere else puts it away (the Assign button toggles it)
	if (PCtrl && PCtrl->WasInputKeyJustPressed(EKeys::LeftMouseButton) && bMouse && !Box.IsInside(Mouse) && !Anchor.IsInside(Mouse))
	{
		bAssignOpen = false;
	}
}

// ---------------------------------------------------------------------------- the state lists (VLHUD.h: EPick)

namespace
{
	/** A line of what each state does, for its row of the list (from the buttons' tooltips and VLCommand.h / VLKing.h). */
	const TCHAR* StanceHint(EVLStance Stance)
	{
		switch (Stance)
		{
		case EVLStance::Defensive: return TEXT("Fight foes near their post, then go back to it.");
		case EVLStance::Hold: return TEXT("Archers stay put; swordsmen guard their post.");
		default: return TEXT("Go for any foe in sight, and chase it.");
		}
	}

	const TCHAR* FormationHint(EVLFormation Shape)
	{
		switch (Shape)
		{
		case EVLFormation::Smart: return TEXT("Heroes lead, swordsmen front, archers behind.");
		case EVLFormation::Column: return TEXT("Two or three abreast.");
		case EVLFormation::Wedge: return TEXT("A point in front: 1, 3, 5 ... from it back.");
		case EVLFormation::Square: return TEXT("As many ranks as files.");
		case EVLFormation::Loose: return TEXT("No formation: each keeps its place, own pace.");
		default: return TEXT("Ranks wider than deep, archers behind.");
		}
	}
}

bool AVLHUD::PickAnchor(EPick Kind, int32 Platoon, const FBox2D& Anchor, float Bottom, float MinX, float MaxX, bool bClicked)
{
	const bool bThis = PickKind == Kind && PickPlatoon == Platoon;
	if (bClicked)
	{
		ClosePicker();          // (its own button again: put away; another's: that one's list instead)
		if (!bThis)
		{
			PickKind = Kind;
			PickPlatoon = Platoon;
			bAssignOpen = false;            // (one list at a time)
			if (UVLConstruction* Construction = UVLConstruction::Get(this))
			{
				Construction->SetMenu(false);       // (the build menu's panel would lie under it)
			}
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("hud: state list %d%s %s"), int32(Kind), Platoon != INDEX_NONE ? *FString::Printf(TEXT(" (platoon %d)"), Platoon + 1) : TEXT(""),
			bThis ? TEXT("closed") : TEXT("open"));
	}
	if (PickKind != Kind || PickPlatoon != Platoon)
	{
		return false;
	}
	bPickAnchored = true;
	PickAt = Anchor;
	PickBottom = Bottom;
	PickMinX = MinX;
	PickMaxX = MaxX;
	return true;
}

void AVLHUD::PickInput()
{
	bPickAnchored = false;
	PickHit = INDEX_NONE;
	if (PickKind == EPick::None)
	{
		return;
	}
	// a click anywhere but on the list and its button puts it away (the button toggles it; another opener opens its own)
	if (PCtrl && bMouse && PCtrl->WasInputKeyJustPressed(EKeys::LeftMouseButton) && !(PickBox.bIsValid && PickBox.IsInside(Mouse)) && !(PickAt.bIsValid && PickAt.IsInside(Mouse)))
	{
		ClosePicker();
		return;
	}
	// a press on the list is the list's, whatever lies under it (taken before any button of this frame sees it)
	if (bInputOpen && !bModalOverlay && Press.bPending && PickBox.bIsValid && PickBox.IsInside(Press.Pos))
	{
		Press.bPending = false;
		for (int32 i = 0; !Press.bRight && i < PickRows.Num(); ++i)
		{
			if (PickRows[i].IsInside(Press.Pos))
			{
				PickHit = i;
				break;
			}
		}
	}
}

void AVLHUD::DrawPicker()
{
	UVLCommand* Command = UVLCommand::Get(this);
	if (PickKind == EPick::None)
	{
		return;
	}
	if (!bPickAnchored || !Command)
	{
		ClosePicker();          // (its button is not up any more: another selection, the hero view, a folded panel)
		return;
	}
	const bool bStance = PickKind == EPick::Stance || PickKind == EPick::PlatoonStance;
	const bool bPlatoon = PickKind == EPick::PlatoonStance || PickKind == EPick::PlatoonFormation;
	// the states in the order the key cycles them; the one now (none: a mixed selection)
	TArray<int32, TInlineAllocator<8>> States;
	int32 Current = INDEX_NONE;
	if (bStance)
	{
		for (int32 s = 0; s < UVLCommand::NumStances; ++s) { States.Add(s); }
		Current = bPlatoon ? int32(Command->PlatoonStance(PickPlatoon)) : (bPickStanceMixed ? INDEX_NONE : int32(Command->SelectionStance()));
	}
	else
	{
		EVLFormation F = EVLFormation::Smart;
		for (int32 s = 0; s < UVLCommand::NumFormations; ++s, F = UVLCommand::NextFormation(F)) { States.Add(int32(F)); }
		Current = int32(bPlatoon ? Command->PlatoonFormation(PickPlatoon) : Command->SelectionFormation());
	}
	const int32 Num = States.Num();
	const float W = U(350.f), Pad = U(8.f), HeadH = U(28.f), RowH = U(46.f), RowGap = U(2.f);
	const float H = HeadH + Num * RowH + (Num - 1) * RowGap + Pad;
	// over its button, inside the bar it is on (the selection panel's ends; a platoon's: the view's) and the view
	const float MinX = FMath::Max(PickMinX, U(8.f)), MaxX = FMath::Min(PickMaxX, View.X - U(8.f));
	const float X = FMath::RoundToFloat(FMath::Max(U(8.f), FMath::Min(FMath::Clamp(PickAt.GetCenter().X - W * 0.5f, MinX, FMath::Max(MinX, MaxX - W)), View.X - U(8.f) - W)));
	float Y = PickBottom - H;
	if (Y < U(8.f))
	{
		Y = FMath::Max(U(8.f), FMath::Min(PickAt.Max.Y + U(4.f), View.Y - H - U(8.f)));      // (no room over it: under it)
	}
	const FBox2D Box(FVector2D(X, Y), FVector2D(X + W, Y + H));
	HudPanel(Box);
	const FString Head = bStance ? TEXT("STANCE") : TEXT("FORMATION");
	const float HW = Text(bPlatoon ? FString::Printf(TEXT("%s  ·  PLATOON %d"), *Head, PickPlatoon + 1) : Head, X + Pad + U(4.f), Y + U(7.f), U(13.f), GoldBright, AlignLeft, Bold, U(2.f));
	{
		FString Right = bPlatoon ? FString(TEXT("right click: the next")) : FString(bStance ? TEXT("G: the next") : TEXT("F: the next"));
		if (Current == INDEX_NONE) { Right = TEXT("Mixed   ·   ") + Right; }
		if (X + Pad + U(4.f) + HW + U(12.f) + TextSize(Right, U(12.f)).X < Box.Max.X - Pad - U(4.f))
		{
			Text(Right, Box.Max.X - Pad - U(4.f), Y + U(8.f), U(12.f), Current == INDEX_NONE ? Amber : DimInk, AlignRight);
		}
	}
	PickRows.Reset();
	int32 Picked = INDEX_NONE;
	for (int32 i = 0; i < Num; ++i)
	{
		const float RY = Y + HeadH + i * (RowH + RowGap);
		const FBox2D Row(FVector2D(X + Pad, RY), FVector2D(Box.Max.X - Pad, RY + RowH));
		PickRows.Add(Row);
		const bool bCur = States[i] == Current;
		const bool bHover = bInputOpen && !bModalOverlay && bMouse && Row.IsInside(Mouse);
		if (bCur || bHover)
		{
			RoundBox(Row, U(RadiusButton), bCur ? (bHover ? FMath::Lerp(ActiveFill, ButtonHot, 0.3f) : ActiveFill) : ButtonHot, bCur ? GoldBright : Hairline, FMath::Max(1.f, U(BorderW)));
		}
		const float IS = U(30.f), IX = Row.Min.X + U(8.f), IY = Row.Min.Y + (RowH - IS) * 0.5f;
		const FLinearColor Tint(1.f, 1.f, 1.f, bCur || bHover ? 1.f : 0.85f);
		if (bStance)
		{
			Icon(StanceIcon(EVLStance(States[i])), IX, IY, IS, Tint);
		}
		else
		{
			const EVLFormation Shape = EVLFormation(States[i]);
			Icon(FormationIcon(Shape), IX, IY, IS, Tint);
			if (Shape == EVLFormation::Smart)
			{
				Icon(EVLIcon::Crown, IX + IS * 0.5f - U(7.f), IY - U(5.f), U(14.f), Tint);     // (as on the Form button)
			}
		}
		const float TX = IX + IS + U(12.f), TW = Row.Max.X - U(8.f) - TX;
		Text(bStance ? UVLCommand::StanceName(EVLStance(States[i])) : UVLCommand::FormationName(EVLFormation(States[i])), TX, Row.Min.Y + U(5.f), U(15.f),
			bCur ? GoldBright : Parchment, AlignLeft, Bold);
		FString Hint = bStance ? StanceHint(EVLStance(States[i])) : FormationHint(EVLFormation(States[i]));
		if (TextSize(Hint, U(12.f)).X > TW)
		{
			while (Hint.Len() > 2 && TextSize(Hint + TEXT("…"), U(12.f)).X > TW) { Hint.LeftChopInline(1); }
			Hint = Hint.TrimEnd() + TEXT("…");
		}
		Text(Hint, TX, Row.Min.Y + U(25.f), U(12.f), bCur ? Parchment : DimInk);
		if (i == PickHit) { Picked = States[i]; }
	}
	PickBox = Box;
	if (Picked == INDEX_NONE)
	{
		return;
	}
	// the pick: the same calls the cycle makes (the stance is sent to the host from there: EVLNetOrder::Stance)
	Click();
	switch (PickKind)
	{
	case EPick::Stance: Command->SetStance(EVLStance(Picked)); break;
	case EPick::Formation: Command->SetFormation(EVLFormation(Picked)); break;
	case EPick::PlatoonStance: Command->SetPlatoonStance(PickPlatoon, EVLStance(Picked)); break;
	case EPick::PlatoonFormation: Command->SetPlatoonFormation(PickPlatoon, EVLFormation(Picked)); break;
	default: break;
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("hud: state list %d picked %s"), int32(PickKind), bStance ? UVLCommand::StanceName(EVLStance(Picked)) : UVLCommand::FormationName(EVLFormation(Picked)));
	ClosePicker();
}

// ---------------------------------------------------------------------------- the castle's level card

void AVLHUD::CastleUnlocks(int32 From, int32 To, TArray<FUnlock>& Out) const
{
	const VLRules::FLevel& A0 = VLRules::Level(EVLBuilding::Castle, From), &N = VLRules::Level(EVLBuilding::Castle, To);
	Out.Add({ EVLIcon::Pop, FString::Printf(TEXT("Troop ceiling %d > %d   ·   the castle houses %d > %d"), A0.Ceiling, N.Ceiling, A0.Housing, N.Housing), false });
	if (N.Archers != A0.Archers || N.Damage != A0.Damage)
	{
		Out.Add({ EVLIcon::Bow, FString::Printf(TEXT("Archers on its walls %d > %d   ·   arrows %.0f > %.0f"), A0.Archers, N.Archers, A0.Damage, N.Damage), false });
	}
	Out.Add({ EVLIcon::Coin, FString::Printf(TEXT("Stores hold %d > %d gold and food"), A0.Storage, N.Storage), false });
	if (N.Income.Gold != A0.Income.Gold || N.Income.Food != A0.Income.Food)
	{
		Out.Add({ EVLIcon::Food, FString::Printf(TEXT("Brings in %d > %d gold and %d > %d food every %.0f s"), A0.Income.Gold, N.Income.Gold, A0.Income.Food, N.Income.Food, VLRules::PayoutInterval), false });
	}
	Out.Add({ EVLIcon::Castle, FString::Printf(TEXT("Walls %.0f > %.0f"), A0.Health, N.Health), false });
	// things new at exactly this level: the storehouses' next levels
	for (int32 L = 2; L <= VLRules::NumLevels(EVLBuilding::Granary); ++L)
	{
		const int32 Need = VLRules::Level(EVLBuilding::Granary, L).CastleLevel;
		if (Need > From && Need <= To)
		{
			Out.Add({ EVLIcon::Granary, FString::Printf(TEXT("Granary and Treasury upgrade to level %d"), L), true });
		}
	}
}

void AVLHUD::DrawCastleCard()
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (!Battle || !Battle->GetCastle(UVLBattle::Ctl()))
	{
		return;
	}
	const int32 Level = Battle->GetCastleLevel(UVLBattle::Ctl());
	// a level gained one step at a time is a raise (a jump, or the first look, is a new match: no card)
	if (SeenCastleLevel > 0 && Level == SeenCastleLevel + 1)
	{
		CardLevel = Level;
		CardTime = Now;
	}
	SeenCastleLevel = Level;
	const float Age = float(Now - CardTime), Life = 14.f;
	if (CardLevel <= 1 || Age > Life)
	{
		return;
	}
	const float Alpha = FMath::Clamp(Age / 0.25f, 0.f, 1.f) * FMath::Clamp((Life - Age) / 0.8f, 0.f, 1.f);

	TArray<FUnlock> Lines;
	CastleUnlocks(CardLevel - 1, CardLevel, Lines);
	const float W = U(460.f), RowH = U(30.f), Pad = U(18.f), HeadH = U(74.f), FootH = U(52.f);
	const float H = HeadH + Lines.Num() * RowH + FootH;
	const float X = FMath::RoundToFloat((View.X - W) * 0.5f), Y = FMath::RoundToFloat(View.Y * 0.16f + (1.f - FMath::Clamp(Age / 0.25f, 0.f, 1.f)) * U(16.f));
	const FBox2D Box(FVector2D(X, Y), FVector2D(X + W, Y + H));
	// the card is interface: a click on it (its Onward button above all) must reach the HUD, not the battlefield under it
	Block(Box);
	Fill(X + U(4.f), Y + U(6.f), W, H, FLinearColor(0.f, 0.f, 0.f, 0.4f * Alpha));
	Fill(X, Y, W, H, A(GoldBright, 0.85f * Alpha));
	Fill(X + U(2.f), Y + U(2.f), W - U(4.f), H - U(4.f), A(PanelFill, 0.97f * Alpha));
	Icon(EVLIcon::Crown, X + Pad, Y + U(14.f), U(44.f), FLinearColor(1.f, 1.f, 1.f, Alpha));
	Text(FString::Printf(TEXT("Castle level %d"), CardLevel), X + Pad + U(56.f), Y + U(12.f), U(24.f), A(GoldBright, Alpha), AlignLeft, Bold);
	Text(TEXT("Your kingdom grows. Now available:"), X + Pad + U(56.f), Y + U(44.f), U(14.f), A(Parchment, Alpha));
	float RY = Y + HeadH;
	for (const FUnlock& L : Lines)
	{
		Icon(L.Icon, X + Pad, RY + U(3.f), U(24.f), FLinearColor(1.f, 1.f, 1.f, Alpha));
		float TX = X + Pad + U(34.f);
		if (L.bNew)
		{
			const float NW = TextSize(TEXT("NEW"), U(12.f), Bold).X + U(10.f);
			Fill(TX, RY + U(6.f), NW, U(18.f), A(GoldBright, 0.9f * Alpha));
			Text(TEXT("NEW"), TX + NW * 0.5f, RY + U(7.f), U(12.f), FLinearColor(0.08f, 0.06f, 0.03f, Alpha), AlignCentre, Bold, 0.f, false);
			TX += NW + U(8.f);
		}
		Text(L.Text, TX, RY + U(5.f), U(15.f), A(L.bNew ? GoldBright : Parchment, Alpha), AlignLeft, L.bNew ? Bold : Regular);
		RY += RowH;
	}
	// dismiss: the button, or it fades by itself
	const FBox2D Btn(FVector2D(X + W - Pad - U(120.f), Box.Max.Y - FootH + U(8.f)), FVector2D(X + W - Pad, Box.Max.Y - U(12.f)));
	const FBtn B = Button(Btn, VLId::CastleCard);
	ButtonFrame(Btn, B, true);
	TextIn(Btn, TEXT("Onward"), U(15.f), A(Parchment, Alpha), AlignCentre, Bold);
	Meter(X + Pad, Box.Max.Y - U(28.f), W - Pad * 3.f - U(120.f), U(5.f), 1.f - Age / Life, A(GoldBright, 0.7f * Alpha));
	if (B.bClicked) { Click(); CardTime = -100.0; }
}

// ---------------------------------------------------------------------------- resource bar

void AVLHUD::DrawSunMoon(float X, float Y, float Size, bool bNight)
{
	// a crescent moon or a sun with rays, in pixel rows
	const float R = FMath::Max(3.f, FMath::RoundToFloat(Size * (bNight ? 0.44f : 0.26f)));
	const float CX = FMath::RoundToFloat(X + Size * 0.5f), CY = FMath::RoundToFloat(Y + Size * 0.5f);
	const FLinearColor Col = bNight ? FLinearColor(0.93f, 0.93f, 0.88f, 1.f) : GoldBright;
	BeginRects();
	for (float DY = -R; DY < R; DY += 1.f)
	{
		const float Mid = DY + 0.5f;
		const float HW = FMath::RoundToFloat(FMath::Sqrt(FMath::Max(R * R - Mid * Mid, 0.f)));
		float Right = HW;
		if (bNight)
		{
			// (the bite: a circle up and to the right)
			const float BR = R * 0.86f, BX = R * 0.52f, BY = -R * 0.22f;
			const float D = Mid - BY;
			if (FMath::Abs(D) < BR) { Right = FMath::Min(Right, FMath::RoundToFloat(BX - FMath::Sqrt(BR * BR - D * D))); }
		}
		Rect(CX - HW, CY + DY, Right + HW, 1.f, Col);
	}
	if (!bNight)
	{
		const float T = FMath::Max(1.f, FMath::RoundToFloat(Size * 0.09f)), L = FMath::Max(2.f, FMath::RoundToFloat(Size * 0.13f)), G = R + FMath::Max(2.f, FMath::RoundToFloat(Size * 0.08f));
		Rect(CX - T * 0.5f, CY - G - L, T, L, Col); Rect(CX - T * 0.5f, CY + G, T, L, Col);
		Rect(CX - G - L, CY - T * 0.5f, L, T, Col); Rect(CX + G, CY - T * 0.5f, L, T, Col);
		const float Dg = FMath::RoundToFloat(G * 0.72f);
		for (int32 k = 0; k < 4; ++k)
		{
			Rect(CX + ((k & 1) ? Dg : -Dg - T), CY + ((k & 2) ? Dg : -Dg - T), T, T, Col);
		}
	}
	EndRects();
}

void AVLHUD::DrawTopBar()
{
	UVLBattle* Battle = UVLBattle::Get(this);
	TopBarRect = FBox2D(ForceInit);
	DevChipRect = FBox2D(ForceInit);
	if (!Battle || Battle->GetState() == EVLMatch::Idle)
	{
		return;
	}
	const FVLKingdom& K = Battle->GetKingdom(UVLBattle::Ctl());
	FLinearColor EnemyCol = DimInk;
	const FString Enemy = Battle->EnemyStatus(&EnemyCol);
	// (2026-12-07, the owner's mock-up) One slim pill in the middle of the top edge: gold, food, housing, the Builders,
	// the heroes and the Spy, the time; each group an icon and its number, a faint rule between them. What each number
	// means, the stores' limits spelled out and the rest are on the groups' cards (Alt / Option held), not on the bar.
	// Top right: small square buttons (controls, pause) and, in a Test World, the DEV chip (VLHUDDev.cpp).
	const float Y = U(10.f), H = U(52.f), BS = U(40.f), BY = Y + FMath::RoundToFloat((H - BS) * 0.5f);
	float Right = View.X - U(Margin);
	if (const UVLDevTools* Dev = UVLDevTools::Get(this); Dev && Dev->IsAvailable())
	{
		const float DW = U(96.f);
		DevChipRect = FBox2D(FVector2D(Right - DW, BY), FVector2D(Right, BY + BS));
		Right -= DW + U(8.f);
	}
	const FBox2D PauseBox(FVector2D(Right - BS, BY), FVector2D(Right, BY + BS));
	const FBox2D HelpBox(PauseBox.Min - FVector2D(BS + U(8.f), 0.f), PauseBox.Max - FVector2D(BS + U(8.f), 0.f));
	// The bar sits in the middle of the view. On a narrow one (4:3, 3:2) its ends would run under the hero chip or
	// the buttons: it moves as far as it has to, and where even the room between them is less than its width, it is
	// drawn smaller (FFit). On a view with room it is in the middle at its design size.
	const float ResW = 206.f, PopW = 150.f, ClockW = 112.f;
	auto BarWidth = [&]()
	{
		const float EnemyW = Enemy.IsEmpty() ? 0.f : U(12.f) + U(28.f) + TextSize(Enemy, U(16.f), Bold).X + U(14.f);
		return U(20.f) + 2.f * U(ResW) + U(PopW) + TopChipsWidth() + U(ClockW) + EnemyW;
	};
	const float BarLeft = HeroChipRect.bIsValid && HeroChipRect.Max.Y > Y + U(4.f) && HeroChipRect.Min.Y < Y + H ? HeroChipRect.Max.X + U(10.f) : U(Margin);
	const float BarRight = HelpBox.Min.X - U(10.f);
	const float FullW = BarWidth();
	const float RoomW = BarRight - BarLeft;
	TOptional<FFit> Fit;
	float W = FullW;
	if (FullW > RoomW)
	{
		Fit.Emplace(*this, RoomW / FMath::Max(FullW, 1.f));
		W = FMath::Min(BarWidth(), RoomW);
	}
	const float X = FMath::Max(FMath::Min(FMath::RoundToFloat((View.X - W) * 0.5f), BarRight - W), BarLeft);
	const FBox2D Bar(FVector2D(X, Y), FVector2D(X + W, Y + H));
	TopBarRect = Bar;
	RoundBox(Bar, U(RadiusPanel + 4.f), PanelFill, Hairline, FMath::Max(1.f, U(BorderW)));
	Block(Bar);
	auto Rule = [&](float AtX) { Fill(AtX, Y + U(13.f), FMath::Max(1.f, U(1.f)), H - U(26.f), Divider); };
	auto Row = [&](float AtX) { return FBox2D(FVector2D(AtX, Y), FVector2D(AtX + U(400.f), Y + H)); };

	float CX = X + U(20.f);
	for (int32 i = 0; i < 2; ++i)
	{
		const EVLRes Res = i == 0 ? EVLRes::Gold : EVLRes::Food;
		const float Flash = K.Flash[i];
		const float Pulse = K.Pulse[i];
		// Refused purchase: the counter that fell short shakes and burns red. Income landing: the icon swells.
		const float Shake = Flash > 0.f ? FMath::RoundToFloat(FMath::Sin(float(Now) * 62.f) * U(5.f) * Flash) : 0.f;
		const float IS = U(28.f) + (Pulse > 0.5f ? U(4.f) : 0.f);
		Icon(i == 0 ? EVLIcon::Coin : EVLIcon::Food, CX + Shake - (IS - U(28.f)) * 0.5f, Y + (H - IS) * 0.5f, IS);
		const FLinearColor BaseCol = i == 0 ? GoldBright : FoodColor;
		// the stores' limit (the castle's level): small beside the amount, amber when full (income is being lost);
		// under them, smaller still, what comes in a minute
		const int32 Have = Battle->GetStock(UVLBattle::Ctl(), Res), Store = Battle->GetStorage(UVLBattle::Ctl(), Res);
		const bool bFull = Have >= Store;
		const FLinearColor Color = FMath::Lerp(FMath::Lerp(bFull ? Amber : Parchment, BaseCol, bFull ? 0.f : 0.35f + 0.65f * Pulse), Refuse, FMath::Clamp(Flash * 1.4f, 0.f, 1.f));
		const float TX = CX + U(38.f);
		const float AW = Text(Thousands(Have), TX + Shake, Y + U(6.f), U(20.f), Color, AlignLeft, Bold);
		Text(FString::Printf(TEXT("/ %s"), *Thousands(Store)), TX + AW + U(5.f), Y + U(12.f), U(13.f), bFull ? Amber : DimInk);
		Text(FString::Printf(TEXT("+%s/min"), *Thousands(FMath::RoundToInt(Battle->GetIncomePerMinute(UVLBattle::Ctl(), Res)))), TX, Y + U(30.f), U(12.f), DimInk);
		if (bInputOpen && bMouse && FBox2D(FVector2D(CX - U(8.f), Y), FVector2D(CX + U(ResW) - U(20.f), Y + H)).IsInside(Mouse))
		{
			SetTooltip(FBox2D(FVector2D(CX, Y), FVector2D(CX, Y + H + U(4.f))), i == 0 ? TEXT("Gold") : TEXT("Food"),
				{ i == 0 ? TEXT("Pays for raising buildings a level. Dug by Gold Mines.") : TEXT("Pays for troops. Grown by Farms."),
				  FString::Printf(TEXT("Your stores hold %d; income beyond that is lost."), Store),
				  i == 0 ? TEXT("Raise the castle (or a Treasury) to hold more.") : TEXT("Raise the castle (or a Granary) to hold more.") });
		}
		CX += U(ResW);
		Rule(CX - U(13.f));
	}

	// population: housing taken (troops alive + the ones paid for and still training: their place is held for them)
	// against housing
	{
		const int32 Pop = Battle->GetPopulation(UVLBattle::Ctl()), Queued = Battle->GetQueuedPopulation(UVLBattle::Ctl()), Cap = Battle->GetPopulationCap(UVLBattle::Ctl());
		const int32 Taken = Pop + Queued;
		Icon(EVLIcon::Pop, CX, Y + (H - U(26.f)) * 0.5f, U(26.f));
		const FLinearColor Color = Taken >= Cap ? Amber : Parchment;
		TextIn(Row(CX + U(34.f)), FString::Printf(TEXT("%d / %d"), Taken, Cap), U(20.f), Color, AlignLeft, Bold);
		if (bInputOpen && bMouse && FBox2D(FVector2D(CX - U(8.f), Y), FVector2D(CX + U(PopW) - U(20.f), Y + H)).IsInside(Mouse))
		{
			SetTooltip(FBox2D(FVector2D(CX, Y), FVector2D(CX, Y + H + U(4.f))), TEXT("Population"), {
				FString::Printf(TEXT("%d in the field, %d in training, %d free."), Pop, Queued, FMath::Max(0, Cap - Taken)),
				TEXT("A troop takes its place when you pay for it."), TEXT("Farms and the castle house troops.") });
		}
		CX += U(PopW);
		Rule(CX - U(13.f));
	}

	// the Builders, the heroes and the Spy (VLHUDBuild.cpp)
	DrawTopChips(CX, Y, H);
	CX += TopChipsWidth();

	// the time of day with a moon or a sun (a map with no sun: the match's clock); the match's clock is on its card
	{
		const UVLDayNight* DN = UVLDayNight::Get(this);
		const bool bDay = DN && DN->IsRunning();
		FString Shown = Clock(Battle->GetClock());
		if (bDay)
		{
			// (the cycle's 1200 s as a 24-hour clock: 0 sunrise is 6:00, 600 sunset 18:00; UVLDevTools::DescribeTime)
			const int32 Minutes = FMath::FloorToInt(FMath::Fmod(DN->GetTime() / UVLDayNight::CycleSeconds * 24.f * 60.f + 6.f * 60.f, 24.f * 60.f));
			Shown = FString::Printf(TEXT("%d:%02d"), Minutes / 60, Minutes % 60);
			DrawSunMoon(CX, Y + (H - U(24.f)) * 0.5f, U(24.f), DN->Night() > 0.5f);
		}
		else
		{
			Icon(EVLIcon::Clock, CX, Y + (H - U(22.f)) * 0.5f, U(22.f));
		}
		TextIn(Row(CX + U(32.f)), Shown, U(20.f), Parchment, AlignLeft, Bold);
		if (bInputOpen && bMouse && FBox2D(FVector2D(CX - U(8.f), Y), FVector2D(CX + U(ClockW) - U(14.f), Y + H)).IsInside(Mouse))
		{
			SetTooltip(FBox2D(FVector2D(CX, Y), FVector2D(CX, Y + H + U(4.f))), bDay ? TEXT("Time of day") : TEXT("Match clock"), {
				FString::Printf(TEXT("The match has run %s."), *Clock(Battle->GetClock())),
				TEXT("A day is 20 minutes: 10 of daylight, 10 of night.") });
		}
		CX += U(ClockW);
	}

	// the enemy: ready in m:ss, watching, attacking (pulsing red)
	if (!Enemy.IsEmpty())
	{
		Rule(CX - U(12.f));
		const bool bAttack = Enemy.StartsWith(TEXT("Enemy attacking"));
		// dim, amber under a minute, pulsing red while an attack is out
		FLinearColor Col = EnemyCol.R > 0.99f ? Amber : DimInk;
		if (bAttack) { Col = FMath::Lerp(Refuse, GoldBright, 0.5f + 0.5f * FMath::Sin(float(Now) * 6.f)); }
		Icon(EVLIcon::RecruitFlag, CX, Y + (H - U(22.f)) * 0.5f, U(22.f), FLinearColor::White, true);
		TextIn(Row(CX + U(28.f)), Enemy, U(16.f), Col, AlignLeft, Bold);
		if (bInputOpen && bMouse && FBox2D(FVector2D(CX - U(8.f), Y), FVector2D(Bar.Max.X, Y + H)).IsInside(Mouse))
		{
			SetTooltip(FBox2D(FVector2D(CX, Y), FVector2D(CX, Y + H + U(4.f))), TEXT("The enemy"), {
				FString::Printf(TEXT("Difficulty: %s."), UVLBattle::DifficultyName(Battle->GetDifficulty())),
				TEXT("Ready in m:ss: its first attack may leave when the count runs out."),
				TEXT("Attacking: an attack or a raid is on its way.") });
		}
	}

	Fit.Reset();

	// top-right: controls, pause
	Block(PauseBox);
	Block(HelpBox);
	const FBtn Help = IconButton(HelpBox, VLId::Help, EVLIcon::Help, nullptr);
	const FBtn Pause = IconButton(PauseBox, VLId::Pause, EVLIcon::Pause, nullptr);
	if (Help.bHover) { SetTooltip(HelpBox, TEXT("Controls"), { TEXT("Every key and mouse command (F1).") }); }
	if (Pause.bHover) { SetTooltip(PauseBox, TEXT("Pause"), { TEXT("Pause menu: restart, maps, settings, quit (Esc).") }); }
	if (Help.bClicked) { Click(); ToggleLegend(); }
	if (Pause.bClicked) { Click(); SetScreen(EVLScreen::Pause); }
}

// ---------------------------------------------------------------------------- hints and alerts

float AVLHUD::DrawHints(float Y)
{
	const UVLCommand* Command = UVLCommand::Get(this);
	if (!Command || !King)
	{
		return Y;
	}
	if (King->IsHeroMode())
	{
		// (command mode's sign stands under the top bar in the hero view: DrawCommandSign; the alerts go under it)
		return King->IsCommandMode() && !King->IsDead() ? Y + U(30.f) + U(8.f) : Y;
	}
	// (2026-12-07) What a click does now, in an armed mode or placing a building: a small pill that names it and, under
	// it, its keys as keycaps (the long line of the old hint is gone; F1 lists every key)
	typedef TPair<FString, FString> FHint;
	FString Title;
	TArray<FHint> Keys;
	EVLIcon Which = EVLIcon::Swords;
	FLinearColor Accent = Refuse;
	switch (Command->GetArmed())
	{
	case EVLArm::AttackGround:
		Title = TEXT("Attack ground");
		Keys = Command->GetArmedBuilding() ? TArray<FHint>{ FHint(TEXT("LMB"), TEXT("Shoot there")), FHint(TEXT("Esc"), TEXT("Cancel")) }      // (a building's: ArmBuildingGround)
			: TArray<FHint>{ FHint(TEXT("LMB"), TEXT("Shoot there")), FHint(TEXT("A"), TEXT("Attack-move")), FHint(TEXT("Esc"), TEXT("Cancel")) };
		break;
	case EVLArm::AttackMove: Title = TEXT("Attack-move"); Keys = { FHint(TEXT("LMB"), TEXT("Go there")), FHint(TEXT("Shift LMB"), TEXT("More points")), FHint(TEXT("Esc"), TEXT("Cancel")) }; break;
	case EVLArm::Patrol: Title = TEXT("Patrol"); Keys = { FHint(TEXT("LMB"), TEXT("Between here and there")), FHint(TEXT("Shift LMB"), TEXT("One more point")), FHint(TEXT("Esc"), TEXT("Cancel")) }; Which = EVLIcon::Patrol; Accent = Amber; break;
	case EVLArm::Guard: Title = TEXT("Guard"); Keys = { FHint(TEXT("LMB"), TEXT("A building or unit of yours")), FHint(TEXT("Esc"), TEXT("Cancel")) }; Which = EVLIcon::Shield; Accent = Gold; break;
	case EVLArm::Unload: Title = TEXT("Unload"); Keys = { FHint(TEXT("LMB"), TEXT("Land there")), FHint(TEXT("Esc"), TEXT("Cancel")) }; Which = EVLIcon::ChevronDown; Accent = Gold; break;
	default: break;
	}
	if (Command->IsPatrolDrafting())
	{
		const int32 N = Command->GetPatrolDraft().Num();
		Title = FString::Printf(TEXT("Patrol  ·  %d point%s"), N, N == 1 ? TEXT("") : TEXT("s"));
		Keys = { FHint(TEXT("LMB"), FString::Printf(TEXT("Point %d"), N + 1)), FHint(TEXT("Enter"), TEXT("Start")), FHint(TEXT("Esc"), TEXT("Cancel")) };
		Which = EVLIcon::Patrol;
		Accent = Amber;
	}
	if (const UVLConstruction* Construction = UVLConstruction::Get(this); Construction && Construction->IsPlacing())
	{
		Title = FString::Printf(TEXT("Placing  ·  %s"), VLRules::Name(Construction->GetPlacing()));
		Keys = { FHint(TEXT("LMB"), TEXT("Place")), FHint(TEXT("Shift LMB"), TEXT("Place more")), FHint(TEXT("T"), TEXT("Rotate")), FHint(TEXT("Esc"), TEXT("Cancel")) };
		Which = EVLIcon::Hammer;
		Accent = Gold;
	}
	if (!Title.IsEmpty())
	{
		const FBox2D Box = Pill(Title, View.X * 0.5f, Y, U(15.f), Which, Accent);
		const FBox2D Row = HintRow(Keys, View.X * 0.5f, Box.Max.Y + U(6.f), AlignCentre, 0.95f);
		Y = Row.Max.Y + U(8.f);
	}
	return Y;
}

void AVLHUD::DrawAlerts(float Y)
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (!Battle)
	{
		return;
	}
	const TArray<FVLAlert>& Alerts = Battle->GetAlerts();
	for (int32 i = Alerts.Num() - 1; i >= 0; --i)                       // newest on top
	{
		const FVLAlert& Alert = Alerts[i];
		const float Age = float(Now - Alert.Time);
		// in over 150 ms, out over the last second of its six
		const float Alpha = FMath::Clamp(Age / 0.15f, 0.f, 1.f) * FMath::Clamp(6.f - Age, 0.f, 1.f);
		if (Alpha <= 0.f)
		{
			continue;
		}
		EVLIcon Which = EVLIcon::AlertInfo;
		FLinearColor Accent = Gold;
		switch (Alert.Kind)
		{
		case EVLAlert::Attack: Which = EVLIcon::AlertAttack; Accent = Refuse; break;
		case EVLAlert::Lost: Which = EVLIcon::AlertLost; Accent = Refuse; break;
		case EVLAlert::Good: Which = EVLIcon::AlertDone; Accent = Good; break;
		default:
			if (Alert.Text.StartsWith(TEXT("Housing full"))) { Which = EVLIcon::AlertPop; Accent = Amber; }
			break;
		}
		const float Slide = (1.f - FMath::Clamp(Age / 0.15f, 0.f, 1.f)) * U(8.f);
		const FBox2D Box = Pill(Alert.Text, View.X * 0.5f, Y - Slide, U(17.f), Which, Accent, Alpha);
		Y = Box.Max.Y + Slide + U(6.f);
	}
}

// ---------------------------------------------------------------------------- minimap

static TAutoConsoleVariable<int32> CVarMinimapFast(TEXT("vl.Opt.MinimapFast"), 1,
	TEXT("1: the minimap's picture is captured three times with lighting, shadows and Lumen off. 0: as it was (every frame for 1.5 s, everything on). Read when a match starts."));

void AVLHUD::CaptureMinimap(const FBox2D& World)
{
	// The main game's minimap had a picture of its map made by its generator; here every map gets one of its own:
	// the ground seen straight down, captured three times in the first 1.5 s (the last one is kept: by then whatever
	// was still loading or compiling at the first is there), units hidden.
	if (!MinimapCapture)
	{
		MinimapBase = NewObject<UTextureRenderTarget2D>(this);
		MinimapBase->RenderTargetFormat = RTF_RGBA8_SRGB;
		MinimapBase->ClearColor = FLinearColor(0.10f, 0.14f, 0.07f, 1.f);
		MinimapBase->InitAutoFormat(512, 512);
		MinimapBase->UpdateResourceImmediate(true);
		MinimapCapture = NewObject<USceneCaptureComponent2D>(this);
		MinimapCapture->ProjectionType = ECameraProjectionMode::Orthographic;
		// the ground's own colours, unlit: a clean map whatever the light and the exposure (lit, a one-off capture came out
		// blown out)
		MinimapCapture->CaptureSource = ESceneCaptureSource::SCS_BaseColor;
		MinimapCapture->bCaptureOnMovement = false;
		MinimapCapture->bCaptureEveryFrame = false;
		// No view state kept between the captures (nothing temporal is wanted of them), and nothing rendered that the
		// base colour does not need: the capture draws the whole map.
		const bool bFast = CVarMinimapFast.GetValueOnGameThread() != 0;
		MinimapCapture->bAlwaysPersistRenderingState = !bFast;
		if (bFast)
		{
			MinimapCapture->ShowFlags.SetLighting(false);
			MinimapCapture->ShowFlags.SetDynamicShadows(false);
			MinimapCapture->ShowFlags.SetGlobalIllumination(false);
			MinimapCapture->ShowFlags.SetLumenGlobalIllumination(false);
			MinimapCapture->ShowFlags.SetLumenReflections(false);
			MinimapCapture->ShowFlags.SetReflectionEnvironment(false);
			MinimapCapture->ShowFlags.SetScreenSpaceReflections(false);
			MinimapCapture->ShowFlags.SetAmbientOcclusion(false);
			MinimapCapture->ShowFlags.SetDistanceFieldAO(false);
			MinimapCapture->ShowFlags.SetSkyLighting(false);
			MinimapCapture->ShowFlags.SetAtmosphere(false);
			MinimapCapture->ShowFlags.SetAntiAliasing(false);
			MinimapCapture->ShowFlags.SetContactShadows(false);
		}
		MinimapCapture->ShowFlags.SetFog(false);
		MinimapCapture->ShowFlags.SetVolumetricFog(false);
		MinimapCapture->ShowFlags.SetBloom(false);
		MinimapCapture->ShowFlags.SetMotionBlur(false);
		MinimapCapture->ShowFlags.SetDepthOfField(false);
		MinimapCapture->ShowFlags.SetLensFlares(false);
		MinimapCapture->TextureTarget = MinimapBase;
		MinimapCapture->SetupAttachment(GetRootComponent());
		MinimapCapture->RegisterComponent();
	}
	const FVector2D C = World.GetCenter();
	MinimapCapture->OrthoWidth = World.GetSize().X;
	// looking straight down with the default camera's way (MapYaw, a quarter turn) up the picture, as the minimap draws it
	MinimapCapture->SetWorldLocationAndRotation(FVector(C.X, C.Y, 40000.f), FRotator(-90.f, MapYaw, 0.f));
	MinimapCapture->HiddenActors.Reset();
	for (TActorIterator<AVLKing> It(GetWorld()); It; ++It)
	{
		MinimapCapture->HiddenActors.Add(*It);
	}
	if (UVLFog::FogWanted(this))
	{
		// the fog of war: the other side's buildings are not in the picture (the minimap marks them once seen); a
		// building is known by its "Team:<n>" tag, as the battle registers it (also before the host's list has come)
		const FString MineTag = FString::Printf(TEXT("Team:%d"), UVLBattle::Mine());
		for (TActorIterator<AActor> It(GetWorld()); It; ++It)
		{
			for (const FName& Tag : It->Tags)
			{
				const FString T = Tag.ToString();
				if (T.StartsWith(TEXT("Team:")) && T != MineTag && T != TEXT("Team:Neutral") && !It->IsA<AVLKing>())
				{
					MinimapCapture->HiddenActors.Add(*It);
					break;
				}
			}
		}
	}
	MinimapCaptureAt = Now;
	MinimapShots = 0;
	bMinimapCaptured = true;
	UE_LOG(LogSovereignRealms, Log, TEXT("minimap: capturing %.0f m round %.0f %.0f, up is yaw %.0f (the default camera's yaw %.0f)"), World.GetSize().X / 100.f, C.X, C.Y, MapYaw, King ? King->GetHomeYaw() : 0.f);
}

void AVLHUD::DrawMinimap(const FBox2D& Box, bool bBig)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VL_Hud_DrawMinimap);
	UVLBattle* Battle = UVLBattle::Get(this);
	UVLCommand* Command = UVLCommand::Get(this);
	const UVLGrid* Grid = UVLGrid::Get(this);
	if (!Battle || !Command)
	{
		return;
	}
	// (2026-12-07: a thin gold frame round the picture, an N on the edge that is north)
	RoundBox(Box, U(RadiusButton), PanelFill, Hairline, FMath::Max(1.f, U(BorderW)));
	Block(Box);
	const float In = U(5.f);
	MapRect = FBox2D(Box.Min + FVector2D(In, In), Box.Max - FVector2D(In, In));
	const FVector2D Size = MapRect.GetSize();
	// the ground the grid covers, made square round its middle
	FBox2D WorldBox = (Grid && Grid->IsBuilt()) ? Grid->GetBounds() : FBox2D(FVector2D(-9000.f, -9000.f), FVector2D(9000.f, 9000.f));
	{
		const FVector2D C = WorldBox.GetCenter();
		const float Half = FMath::Max(WorldBox.GetExtent().X, WorldBox.GetExtent().Y);
		WorldBox = FBox2D(C - FVector2D(Half, Half), C + FVector2D(Half, Half));
	}
	MapWorld = WorldBox;
	// (the big map, DrawBigMap: the same map larger, its marks a little larger too)
	const float MarkK = bBig ? 1.6f : 1.f;
	if (!bMinimapCaptured && King)
	{
		// (the owner's call, 2026-11-22: the map lay a quarter turn off the view; it is now the way the default camera
		// looks, to the nearest quarter turn, and stays so when the view is turned)
		MapYaw = FRotator::NormalizeAxis(FMath::RoundToFloat(King->GetHomeYaw() / 90.f) * 90.f);
	}
	if (!bMinimapCaptured && Grid && Grid->IsBuilt())
	{
		CaptureMinimap(WorldBox);
	}
	if (MinimapCapture)
	{
		// three captures (at once, after 0.5 s and after 1.3 s), not one every frame: the picture is base colour, which
		// has no exposure to settle; then the capture component goes and only the render target is kept
		static const double ShotAt[3] = { 0.0, 0.5, 1.3 };
		const double Age = Now - MinimapCaptureAt;
		if (MinimapCapture->bAlwaysPersistRenderingState)          // (vl.Opt.MinimapFast 0: the old way)
		{
			if (Age < 1.5) { MinimapCapture->CaptureSceneDeferred(); }
		}
		else if (MinimapShots < 3 && Age >= ShotAt[MinimapShots])
		{
			++MinimapShots;
			MinimapCapture->CaptureSceneDeferred();
		}
		else if (MinimapShots >= 3 && Age > 1.5)
		{
			MinimapCapture->DestroyComponent();
			MinimapCapture = nullptr;
		}
	}
	const FVector2D WS = WorldBox.GetSize();
	// up the map is the way the default camera looks (MapYaw), right is to its right; everything drawn on the map and
	// every click on it goes through these two
	const FVector2D MapUp(FMath::Cos(FMath::DegreesToRadians(MapYaw)), FMath::Sin(FMath::DegreesToRadians(MapYaw))), MapRight(-MapUp.Y, MapUp.X);
	const FVector2D WC = WorldBox.GetCenter();
	auto ToMap = [&](const FVector2D& W)
	{
		const FVector2D D = W - WC;
		return FVector2D(MapRect.Min.X + (0.5f + FVector2D::DotProduct(D, MapRight) / WS.X) * Size.X, MapRect.Min.Y + (0.5f - FVector2D::DotProduct(D, MapUp) / WS.X) * Size.Y);
	};
	auto ToWorld = [&](const FVector2D& M)
	{
		return WC + MapRight * (((M.X - MapRect.Min.X) / Size.X - 0.5f) * WS.X) + MapUp * ((0.5f - (M.Y - MapRect.Min.Y) / Size.Y) * WS.X);
	};
	auto DotLinear = [&](const FVector2D& World, float S, const FLinearColor& LinColor, bool bRim)
	{
		const FVector2D P = ToMap(World);
		if (!MapRect.IsInside(P))
		{
			return;
		}
		const float X = FMath::RoundToFloat(P.X - S * 0.5f), Y = FMath::RoundToFloat(P.Y - S * 0.5f);
		if (bRim) { RectLinear(X - 1.f, Y - 1.f, S + 2.f, S + 2.f, FLinearColor(0.f, 0.f, 0.f, 0.85f * LinColor.A)); }
		RectLinear(X, Y, S, S, LinColor);
	};
	auto Dot = [&](const FVector2D& World, float S, const FLinearColor& Color, bool bRim)
	{
		DotLinear(World, S, Linear(Color), bRim);
	};

	if (MinimapBase && Now - MinimapCaptureAt > 1.5)
	{
		DrawTexture(MinimapBase, MapRect.Min.X, MapRect.Min.Y, Size.X, Size.Y, 0.f, 0.f, 1.f, 1.f, FLinearColor(0.9f, 0.9f, 0.9f, 1.f), BLEND_Opaque);
	}
	else
	{
		Fill(MapRect.Min.X, MapRect.Min.Y, Size.X, Size.Y, FLinearColor(0.10f, 0.14f, 0.07f, 1.f));
	}
	// the fog of war's veil (UVLFog: dark where unexplored, dimmed where explored, clear where seen now), its square
	// of the world laid on the map through ToMap
	UVLFog* Fog = UVLFog::Get(this);
	if (Fog && !Fog->IsActive()) { Fog = nullptr; }
	if (Fog && Fog->GetMaskTexture() && Canvas)
	{
		const FBox2D FB = Fog->GetBounds();
		const FVector2D C0 = ToMap(FB.Min), C1 = ToMap(FVector2D(FB.Max.X, FB.Min.Y)), C2 = ToMap(FB.Max), C3 = ToMap(FVector2D(FB.Min.X, FB.Max.Y));
		const FTexture* Tex = Fog->GetMaskTexture()->GetResource();
		if (Tex)
		{
			FCanvasTriangleItem Tri(C0, C1, C2, FVector2D(0.f, 0.f), FVector2D(1.f, 0.f), FVector2D(1.f, 1.f), Tex);
			Tri.SetColor(FLinearColor(0.02f, 0.025f, 0.04f, 1.f));
			Tri.BlendMode = SE_BLEND_Translucent;
			Canvas->DrawItem(Tri);
			FCanvasTriangleItem Tri2(C0, C2, C3, FVector2D(0.f, 0.f), FVector2D(1.f, 1.f), FVector2D(0.f, 1.f), Tex);
			Tri2.SetColor(FLinearColor(0.02f, 0.025f, 0.04f, 1.f));
			Tri2.BlendMode = SE_BLEND_Translucent;
			Canvas->DrawItem(Tri2);
		}
	}

	const FLinearColor LinGoldBright = Linear(GoldBright);
	const FLinearColor LinTeamBlue = Linear(TeamBlue);
	const FLinearColor LinTeamRed = Linear(TeamRed);
	const FLinearColor LinWhite = Linear(FLinearColor::White);
	const FLinearColor LinEnemy = Linear(FLinearColor(1.f, 0.42f, 0.30f, 1.f));
	const FLinearColor LinAlly = Linear(FLinearColor(0.55f, 0.80f, 1.f, 1.f));
	const FLinearColor LinPatrolViolet = Linear(PatrolViolet);

	auto BuildingDot = [&](const FVector2D& At, EVLBuilding Kind, int32 Team)
	{
		if (Team == UVLBattle::Neutral)
		{
			// a contested mine nobody holds: a gold mark, as the main game's free gold veins
			DotLinear(At, FMath::Max(3.f, U(5.f * MarkK)), LinGoldBright, true);
			return;
		}
		const FLinearColor& Color = Team == UVLBattle::Mine() ? LinTeamBlue : LinTeamRed;
		const bool bCastle = Kind == EVLBuilding::Castle;
		DotLinear(At, FMath::Max(4.f, U((bCastle ? 13.f : 8.f) * MarkK)), Color, true);
		if (bCastle) { DotLinear(At, FMath::Max(2.f, U(5.f * MarkK)), LinGoldBright, false); }
	};
	BeginRects();
	for (const FVLBuildingState& B : Battle->GetBuildings())
	{
		if (!B.IsAlive() || (Fog && !UVLBattle::Sees(B.Team)))
		{
			continue;           // (the fog of war on: the others as the player knows them, below)
		}
		BuildingDot(FVector2D(B.Actor->GetActorLocation()), B.Kind, B.Team);
	}
	if (Fog)
	{
		// the fog of war (UVLFog::GetKnownBuildings): those in sight as they are, the others as they were last seen
		// (one fallen since still marked until its ground is seen again), none never seen but the free mines
		TArray<UVLFog::FKnownBuilding> Known;
		Fog->GetKnownBuildings(Known);
		for (const UVLFog::FKnownBuilding& K : Known) { BuildingDot(K.At, K.Kind, K.Team); }
	}
	const float UnitSize = FMath::Max(2.f, U(3.5f * MarkK));
	const float KingRimSize = FMath::Max(3.f, U(6.5f * MarkK));
	const float KingCoreSize = FMath::Max(2.f, U(4.f * MarkK));
	// (B: the frame's one list of the living and the selection as a set; the dots' squares in one batch)
	FVLOptTiming::FScope Timing(FVLOptTiming::Minimap);
	const FUnitFrame& Frame = UnitsThisFrame();
	const int32 FoeTeam = UVLBattle::Foe();
	for (const AVLKing* Unit : Frame.Live)
	{
		if (Unit->IsDead())
		{
			continue;
		}
		const bool bEnemy = Unit->Team == FoeTeam;
		const bool bSel = Frame.Selected.Contains(Unit);      // (dev mode: an enemy unit may be selected too)
		const FLinearColor& Col = bSel ? LinWhite : (bEnemy ? LinEnemy : LinAlly);
		const FVector2D At(Unit->GetActorLocation());
		// King David: a larger mark with a gold rim
		if (!Unit->IsTroop())
		{
			DotLinear(At, KingRimSize, LinGoldBright, true);
			DotLinear(At, KingCoreSize, Col, false);
		}
		else
		{
			DotLinear(At, UnitSize, Col, false);
		}
	}
	EndRects();

	// the player's patrols: violet lines through their points (and the one being drafted), as in the world
	if (const UVLCommand* PatrolCmd = UVLCommand::Get(this))
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(VL_Hud_MinimapPatrols);
		auto MapLine = [&](const FVector& A0, const FVector& B0, const FLinearColor& C)
		{
			const FVector2D P0 = ToMap(FVector2D(A0)), P1 = ToMap(FVector2D(B0));
			if (MapRect.IsInside(P0) && MapRect.IsInside(P1)) { DrawLine(P0.X, P0.Y, P1.X, P1.Y, C, FMath::Max(1.f, U(1.5f))); }
		};
		TArray<UVLCommand::FPatrolDraw> Patrols;
		PatrolCmd->GetPatrolRoutes(Patrols);
		for (const UVLCommand::FPatrolDraw& R : Patrols)
		{
			for (int32 k = 0; k + 1 < R.Points.Num(); ++k) { MapLine(R.Points[k], R.Points[k + 1], PatrolViolet); }
			if (!R.bPingPong && R.Points.Num() > 2) { MapLine(R.Points.Last(), R.Points[0], PatrolViolet); }
			for (const FVector& P : R.Points) { DotLinear(FVector2D(P), FMath::Max(2.f, U(4.f)), LinPatrolViolet, true); }
		}
		const TArray<FVector>& Draft = PatrolCmd->GetPatrolDraft();
		for (int32 k = 0; k < Draft.Num(); ++k)
		{
			if (k > 0) { MapLine(Draft[k - 1], Draft[k], PatrolViolet); }
			DotLinear(FVector2D(Draft[k]), FMath::Max(2.f, U(4.f)), LinPatrolViolet, true);
		}
	}

	// alerts with a place ping there: a ring that swells and fades, again and again while the alert lasts
	for (const FVLAlert& Alert : Battle->GetAlerts())
	{
		if (!Alert.bHasAt)
		{
			continue;
		}
		const float Age = float(Now - Alert.Time);
		const bool bBad = Alert.Kind == EVLAlert::Attack || Alert.Kind == EVLAlert::Lost;
		const FLinearColor Color = bBad ? Refuse : (Alert.Kind == EVLAlert::Good ? Good : GoldBright);
		const float T = FMath::Fmod(float(Now) * 1.1f, 1.f);
		const FVector2D P = ToMap(FVector2D(Alert.At));
		const float R = U(5.f) + U(20.f) * T;
		FBox2D PingBox(P - FVector2D(R, R), P + FVector2D(R, R));
		PingBox.Min = FVector2D(FMath::Max(PingBox.Min.X, MapRect.Min.X), FMath::Max(PingBox.Min.Y, MapRect.Min.Y));
		PingBox.Max = FVector2D(FMath::Min(PingBox.Max.X, MapRect.Max.X), FMath::Min(PingBox.Max.Y, MapRect.Max.Y));
		if (PingBox.Max.X > PingBox.Min.X && PingBox.Max.Y > PingBox.Min.Y && Age < 6.f)
		{
			Outline(PingBox, A(Color, (1.f - T) * FMath::Clamp(6.f - Age, 0.f, 1.f)), FMath::Max(1.f, U(2.f)));
			Dot(FVector2D(Alert.At), FMath::Max(3.f, U(5.f)), Color, true);
		}
	}

	// the camera's view of the ground: the four screen corners cast down onto the ground under the view's middle
	int32 VX = 0, VY = 0;
	PCtrl->GetViewportSize(VX, VY);
	FVector Origin, Dir;
	if (VX > 0 && PCtrl->DeprojectScreenPositionToWorld(VX * 0.5f, VY * 0.5f, Origin, Dir))
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(VL_Hud_MinimapView);
		// (Windows pass, batch 1: the ground under the view's middle is looked for again only when the view has moved;
		// the same trace, the same answer while it stands)
		static FVector LastOrigin(FVector::ZeroVector), LastDir(FVector::ZeroVector);
		static TWeakObjectPtr<UWorld> LastWorld;
		static float LastPlaneZ = 0.f;
		static uint32 LastRevision = MAX_uint32;
		const UVLGrid* MapGrid = UVLGrid::Get(this);
		const uint32 GridRevision = MapGrid ? MapGrid->GetRevision() : 0;
		float PlaneZ = 0.f;
		if (LastWorld.Get() == GetWorld() && LastRevision == GridRevision && Origin.Equals(LastOrigin, 0.01) && Dir.Equals(LastDir, 1e-6))
		{
			PlaneZ = LastPlaneZ;
		}
		else
		{
			FHitResult Hit;
			FCollisionQueryParams Params(TEXT("MinimapView"), false);
			if (GetWorld()->LineTraceSingleByChannel(Hit, Origin, Origin + Dir * 1000000.f, ECC_Visibility, Params))     // (10 km: the whole-map zoom stands ~2 km off, at a slant)
			{
				PlaneZ = Hit.ImpactPoint.Z;
			}
			LastWorld = GetWorld();
			LastOrigin = Origin;
			LastDir = Dir;
			LastPlaneZ = PlaneZ;
			LastRevision = GridRevision;
		}
		const FVector2D Corners[4] = { FVector2D(0.f, 0.f), FVector2D(VX, 0.f), FVector2D(VX, VY), FVector2D(0.f, VY) };
		FVector2D Points[4];
		bool bOk = true;
		for (int32 i = 0; i < 4 && bOk; ++i)
		{
			bOk = PCtrl->DeprojectScreenPositionToWorld(Corners[i].X, Corners[i].Y, Origin, Dir);
			const float Along = Dir.Z < -0.02f ? FMath::Min(float((PlaneZ - Origin.Z) / Dir.Z), 1000000.f) : 1000000.f;
			Points[i] = ToMap(FVector2D(Origin + Dir * Along));
		}
		if (!bBig)          // (vl.HUD reports the small one's)
		{
			MapViewMid = bOk ? 0.25f * (Points[0] + Points[1] + Points[2] + Points[3]) : FVector2D::ZeroVector;
			if (const AActor* Castle = Battle->GetCastle(UVLBattle::Ctl()))
			{
				MapCastleAt = ToMap(FVector2D(Castle->GetActorLocation()));
			}
		}
		for (int32 i = 0; i < 4 && bOk; ++i)
		{
			FVector2D P0 = Points[i], P1 = Points[(i + 1) % 4];
			if (ClipSegment(MapRect, P0, P1))
			{
				DrawLine(P0.X + 1.f, P0.Y + 1.f, P1.X + 1.f, P1.Y + 1.f, FLinearColor(0.f, 0.f, 0.f, 0.6f), FMath::Max(1.f, U(1.5f)));
				DrawLine(P0.X, P0.Y, P1.X, P1.Y, FLinearColor(1.f, 0.97f, 0.85f, 0.95f), FMath::Max(1.f, U(1.5f)));
			}
		}
	}
	Outline(MapRect, HairlineDim, FMath::Max(1.f, U(1.f)));
	{
		// north is the plans' +Y, the world's -Y (yaw -90): on the edge of the map that looks that way
		const int32 Quarter = ((FMath::RoundToInt((-90.f - MapYaw) / 90.f) % 4) + 4) % 4;      // 0 up, 1 right, 2 down, 3 left
		const FVector2D C = Box.GetCenter();
		const FVector2D At = Quarter == 0 ? FVector2D(C.X, Box.Min.Y) : (Quarter == 1 ? FVector2D(Box.Max.X, C.Y) : (Quarter == 2 ? FVector2D(C.X, Box.Max.Y) : FVector2D(Box.Min.X, C.Y)));
		const float NR = U(9.f);
		RoundBox(FBox2D(At - FVector2D(NR, NR), At + FVector2D(NR, NR)), NR, FLinearColor(PanelFill.R, PanelFill.G, PanelFill.B, 0.96f), Hairline, FMath::Max(1.f, U(1.f)));
		TextIn(FBox2D(At - FVector2D(NR, NR), At + FVector2D(NR, NR)), TEXT("N"), U(11.f), KeyText, AlignCentre, Bold, 0.f, false);
	}

	// the enlarge chip at the top right corner (H does the same): a button of its own, taken before the map's, so the
	// map's own clicks (look, drag, send) are as they were everywhere else on it
	if (!bBig)
	{
		const FBtn E = Button(EnlargeChip(MapRect), VLId::BigMap + 1);
		EnlargeSign(MapRect, E.Hot, E.bHover ? 1.f : 0.8f);
		if (E.bHover)
		{
			KeyHint(TEXT("H"), TEXT("Enlarge the map"), Box.Min.X, Box.Min.Y - U(KeyH) - U(8.f));
		}
		if (E.bClicked)
		{
			ToggleBigMap();
		}
	}
	// LMB (and drag): look there. RMB: send the selection there (or move a barracks' / range's rally point). The big map:
	// LMB looks there and puts it away (the view is behind it), RMB sends and it stays
	const FBtn B = Button(MapRect, bBig ? uint32(VLId::BigMap) : uint32(VLId::Minimap));
	auto GroundAt = [&](const FVector2D& MapPoint)
	{
		const FVector2D W = ToWorld(FVector2D(FMath::Clamp(MapPoint.X, MapRect.Min.X, MapRect.Max.X), FMath::Clamp(MapPoint.Y, MapRect.Min.Y, MapRect.Max.Y)));
		FVector Ground(W.X, W.Y, 0.f);
		FHitResult Hit;
		FCollisionQueryParams Params(TEXT("MinimapGround"), false);
		if (GetWorld()->LineTraceSingleByChannel(Hit, Ground + FVector(0.f, 0.f, 20000.f), Ground - FVector(0.f, 0.f, 20000.f), ECC_Visibility, Params))
		{
			Ground = Hit.ImpactPoint;
		}
		return Ground;
	};
	if ((B.bHeld && bMouse && !bBig) || B.bClicked)
	{
		const FVector At = GroundAt(B.bHeld && bMouse && !bBig ? Mouse : Press.Pos);
		King->LookAt(At, -1.f, TNumericLimits<float>::Max());
		if (B.bClicked)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("minimap: look at %.0f %.0f%s"), At.X, At.Y, bBig ? TEXT(" (the big map, put away)") : TEXT(""));
			if (bBig)
			{
				Click();
				bBigMap = false;
			}
		}
	}
	if (B.bRightClicked)
	{
		const FVector At = GroundAt(Press.Pos);
		TArray<AVLKing*> Units;
		Command->GetSelection(Units);
		AActor* Sel = SelectedBuilding();
		const FVLBuildingState* St = Battle->FindBuilding(Sel);
		if (Units.Num() > 0)
		{
			// (off the map's ground, the sea round it: to the nearest ground of the map, as a right click in the world)
			FVector To = At;
			if (Grid)
			{
				const FVector From = Units[0]->GetFeet();
				To = Grid->SnapToLand(At, &From);
			}
			// (Shift: Builders put the walk on the end of their queues, as with a Shift + right click in the world)
			if (UVLConstruction* Construction = UVLConstruction::Get(this); ShiftDown(PCtrl) && Construction && Construction->QueueMove(Units, To, false))
			{
				Units.RemoveAll([](const AVLKing* U) { return UVLBuilderWork::IsBuilder(U); });
			}
			if (ShiftDown(PCtrl) && Units.ContainsByPredicate([Command](const AVLKing* U) { return Command->HasChain(U) || UVLCommand::IsInOrderedFight(U); }))
			{
				// (Shift with a queue of attacks under way: the walk on the end of it, as a Shift + right click in the world)
				Command->OrderChain(Units, nullptr, To, false, Command->SelectionFormation(), true);
			}
			else
			{
				Command->OrderMove(Units, To, false, Command->SelectionFormation(), ShiftDown(PCtrl));
			}
			AVLGameMode::PlayOrderSound(this);
			UE_LOG(LogSovereignRealms, Log, TEXT("minimap: %d unit(s) sent to %.0f %.0f"), Units.Num(), To.X, To.Y);
		}
		else if (AVLTroopShip::OrderFromMap(this, At, ShiftDown(PCtrl)))
		{
			// a troop ship is the selection: it sails there (Shift: one more point of its course)
		}
		else if (St && St->Trains() && UVLBattle::Commands(St->Team))
		{
			Battle->SetRally(Sel, At);
			AVLGameMode::PlayOrderSound(this);
			UE_LOG(LogSovereignRealms, Log, TEXT("minimap: rally point of %s at %.0f %.0f"), *St->Name, At.X, At.Y);
		}
	}
}

// ---------------------------------------------------------------------------- selection panel

void AVLHUD::DrawSelectionPanel(float X, float Bottom, float Room)
{
	if (DrawShipPanel(X, Bottom, Room))
	{
		return;                 // a troop ship is the selection (VLTroopShipHUD.cpp)
	}
	AActor* Building = SelectedBuilding();
	TArray<AVLKing*> Units;
	SelectedUnits(Units);
	if (!Building && Units.Num() == 0)
	{
		return;
	}
	// the player's castle has three buttons (Builder, Spy, upgrade): its panel is wider
	float DesignW = 760.f;
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (const FVLBuildingState* St = Building && Battle ? Battle->FindBuilding(Building) : nullptr; St && St->Kind == EVLBuilding::Castle && UVLBattle::Commands(St->Team))
	{
		DesignW += 200.f;
	}
	// Less room than that (a 3:2 or 4:3 view, where the platoon panel stands closer): the whole panel, its cards and
	// its text are drawn smaller, by as much as it takes to end short of the platoon panel. With room: as designed.
	// (2026-12-07) It folds: a tab on its top edge puts it away to one line (what is selected), the same tab brings it
	// back; remembered in the settings. The keys of its buttons work either way.
	if (bSelectionFolded)
	{
		const FVLBuildingState* St = Building && Battle ? Battle->FindBuilding(Building) : nullptr;
		const FString What = Building ? (St ? St->Name : FString(TEXT("Building"))) : (Units.Num() == 1 ? Units[0]->GetDisplayName() : FString::Printf(TEXT("%d selected"), Units.Num()));
		const float CW = U(16.f) + TextSize(What, U(15.f), Bold).X + U(14.f) + U(18.f) + U(12.f);
		const FBox2D C(FVector2D(X, Bottom - U(ChipH)), FVector2D(X + CW, Bottom));
		Block(C);
		const FBtn B = Button(C, VLId::Fold);
		Chip(C, B.Hot);
		TextIn(FBox2D(C.Min + FVector2D(U(16.f), 0.f), C.Max), What, U(15.f), Parchment, AlignLeft, Bold);
		Icon(EVLIcon::ChevronUp, C.Max.X - U(12.f) - U(18.f), C.Min.Y + (U(ChipH) - U(18.f)) * 0.5f, U(18.f), FLinearColor(1.f, 1.f, 1.f, 0.7f + 0.3f * B.Hot));
		if (B.bHover) { SetTooltip(C, TEXT("Selection"), { TEXT("Click: the selection's panel (its numbers and buttons).") }); }
		if (B.bClicked) { Click(); bSelectionFolded = false; SaveSettings(); }
		return;
	}
	const FFit Fit(*this, Room / FMath::Max(U(DesignW), 1.f));
	const FBox2D Panel(FVector2D(X, Bottom - U(152.f)), FVector2D(X + FMath::Min(U(DesignW), FMath::Max(Room, 1.f)), Bottom));
	{
		const FBox2D Tab(FVector2D(Panel.Min.X + U(14.f), Panel.Min.Y - U(20.f)), FVector2D(Panel.Min.X + U(14.f) + U(44.f), Panel.Min.Y + FMath::Max(1.f, U(BorderW))));
		Block(Tab);
		const FBtn B = Button(Tab, VLId::Fold);
		RoundBox(Tab, U(RadiusButton), FMath::Lerp(PanelFill, ButtonHot, B.Hot * 0.6f), FMath::Lerp(Hairline, GoldBright, B.Hot), FMath::Max(1.f, U(BorderW)));
		Icon(EVLIcon::ChevronDown, Tab.GetCenter().X - U(8.f), Tab.Min.Y + U(2.f), U(16.f), FLinearColor(1.f, 1.f, 1.f, 0.7f + 0.3f * B.Hot));
		if (B.bHover) { SetTooltip(Tab, TEXT("Fold"), { TEXT("Click: put the selection's panel away (one line stays).") }); }
		if (B.bClicked) { Click(); bSelectionFolded = true; SaveSettings(); }
	}
	HudPanel(Panel);
	if (Building) { DrawBuildingSelection(Panel, Building); }
	else { DrawTroopSelection(Panel, Units); }
}

void AVLHUD::DrawTroopSelection(const FBox2D& Box, const TArray<AVLKing*>& Units)
{
	UVLCommand* Command = UVLCommand::Get(this);
	if (!Command || Units.Num() == 0)
	{
		return;
	}
	int32 Count[NumKinds] = { 0, 0, 0, 0, 0 }, Total = 0, Engaged = 0;
	float HealthSum = 0.f;
	bool bEnemy = false;
	AVLKing* First = Units[0];
	for (AVLKing* Unit : Units)
	{
		bEnemy |= !UVLBattle::Commands(Unit->Team);
		++Count[KindIndex(Unit)];
		++Total;
		Engaged += IsFighting(Unit) ? 1 : 0;
		HealthSum += Unit->GetHealthFrac();
	}
	const int32 Platoon = bEnemy ? INDEX_NONE : Command->PlatoonOf(Units);
	const EVLStance Stance = Platoon != INDEX_NONE ? Command->PlatoonStance(Platoon) : First->Stance;
	// (no platoon, and its units do not all stand alike: Mixed, and the stance list lights none)
	bPickStanceMixed = Platoon == INDEX_NONE && Units.ContainsByPredicate([First](const AVLKing* U) { return U->Stance != First->Stance; });
	const TCHAR* StanceText = bPickStanceMixed ? TEXT("Mixed") : UVLCommand::StanceName(Stance);
	const EVLFormation Shape = Command->SelectionFormation();

	// command buttons, right-aligned (laid out first: the line under the title must stay clear of them). The main
	// game's card: Attack-move, Stop, Hold, Patrol, Guard, Roam, Stance, Formation, March together, Disband,
	// Dismiss; and this game's Attack ground and Control.
	// (2026-11-22, the owner's call: no Attack-move, Attack ground, Stop or Hold buttons: attacking is a right click,
	// hold is one of the stances; A and S still do attack-move and stop. In their place: Assign, to a platoon.)
	// (2026-12-10, the owner: attack ground is back, for the archers and catapults of a selection: a button, and Ctrl +
	// right click)
	enum ECmd { CmdAssign, CmdPatrol, CmdGuard, CmdRoam, CmdGround, CmdStance, CmdForm, CmdMarch, CmdDisband, CmdDismiss, CmdControl };
	struct FCommand { ECmd Kind; EVLIcon Which; const TCHAR* Key; FString Label; FString Title; FString Line; bool bActive; };
	TArray<FCommand, TInlineAllocator<14>> Commands;
	if (!bEnemy)
	{
		const EVLArm Armed = Command->GetArmed();
		Commands.Add({ CmdAssign, EVLIcon::RecruitFlag, nullptr, TEXT("Assign"), TEXT("Assign to a platoon   [Ctrl + 1-6]"),
			TEXT("Pick a platoon: the selected troops join it and its members stay (an empty slot: they form it). A troop in another platoon leaves that one."), bAssignOpen });
		Commands.Add({ CmdPatrol, EVLIcon::Patrol, TEXT("P"), TEXT("Patrol"), TEXT("Patrol   [P]"),
			TEXT("Then left click the points (one after another), Enter starts: they go to the first, then walk to the last and back again, fighting what they meet, until given another order. Esc / right click cancels."), Armed == EVLArm::Patrol || Command->IsPatrolDrafting() });
		if (Command->SelectionCanGuard())
		{
			// (V is Guard only with troops that can guard selected: a hero or the Spy alone, V is first person)
			const bool bVGuards = King && King->VKeyGuards();
			Commands.Add({ CmdGuard, EVLIcon::Shield, bVGuards ? TEXT("V") : nullptr, TEXT("Guard"), bVGuards ? TEXT("Guard   [V]") : TEXT("Guard"),
				TEXT("Then click one of your buildings or units: stay by it and fight what comes near (a troop in a platoon: the whole platoon). Or right-click a building, a Builder or King David."), Armed == EVLArm::Guard || Command->GuardWardOf(First) != nullptr });
		}
		if (Units.ContainsByPredicate([](const AVLKing* U) { return UVLCommand::CanAttackGround(U); }))
		{
			FVector Spot;
			Commands.Add({ CmdGround, EVLIcon::Bow, nullptr, TEXT("Ground"), TEXT("Attack ground   [Ctrl + right click]"),
				TEXT("Then click a spot or a foe's building: the archers and catapults shoot there until given another order, walking into reach first. No friendly fire: your own troops and buildings are never hurt. Swordsmen take no part."),
				Armed == EVLArm::AttackGround || Command->GroundAimOf(First, Spot) });
		}
		if (Count[3] > 0)
		{
			Commands.Add({ CmdRoam, EVLIcon::Patrol, TEXT("O"), TEXT("Roam"), TEXT("Roam   [O]"),
				TEXT("The Spy wanders on its own, to ground it has not been to lately, clear of foes' towers. If it is attacked it runs home to the castle."), Command->IsRoaming(First) });
		}
		// (2026-12-11, the owner: a click opens the list of every stance / shape to pick from, over the button; G / F
		// and a right click still step to the next)
		Commands.Add({ CmdStance, StanceIcon(Stance), TEXT("G"), TEXT("Stance"), FString::Printf(TEXT("Stance: %s   [G]"), StanceText), TEXT("Click: the list of stances, to pick one. G or right click: the next, Aggressive > Defensive > Hold ground. Hold ground: archers stay put and shoot what is in reach; swordsmen fight only within half their view of their post, then step back."), false });
		Commands.Add({ CmdForm, FormationIcon(Shape), TEXT("F"), Shape == EVLFormation::Loose ? TEXT("Loose") : TEXT("Form"), FString::Printf(TEXT("Formation: %s   [F]"), UVLCommand::FormationName(Shape)),
			TEXT("Click: the list of shapes, to pick one; they form up in it now. F or right click: the next. Smart (heroes lead, swordsmen in front, archers behind, the Spy on the flanks) > Line > Column > Wedge > Square > Loose (no formation)."), Shape != EVLFormation::Loose });
		if (Total > 1)
		{
			const bool bTogether = Command->SelectionMarchTogether();
			Commands.Add({ CmdMarch, EVLIcon::Pop, TEXT("M"), bTogether ? TEXT("Together") : TEXT("Free"), TEXT("March together   [M]"),
				Shape != EVLFormation::Loose ? TEXT("In formation they always keep the slowest one's pace (King David's, the Spy's are quicker), so the formation holds. Loose (F) lets each march at its own speed.")
				: (bTogether ? TEXT("On: on the march everyone keeps the slowest one's pace, so they arrive together. Click for each at its own speed.")
					: TEXT("Off: each marches at its own speed. Click to keep them together at the slowest one's pace.")), bTogether });
		}
		if (Platoon != INDEX_NONE)
		{
			Commands.Add({ CmdDisband, EVLIcon::Disband, TEXT("Del"), TEXT("Disband"), TEXT("Disband platoon   [Delete]"), TEXT("Break up the platoon. The troops stay selected."), false });
		}
		if (Units.ContainsByPredicate([](const AVLKing* U) { return U->IsTroop(); }))
		{
			const bool bAsked = Command->IsDismissAsked();
			Commands.Add({ CmdDismiss, EVLIcon::Cancel, TEXT("K"), bAsked ? TEXT("Sure?") : TEXT("Dismiss"), TEXT("Dismiss   [K]"),
				bAsked ? TEXT("Click (or K) again to dismiss the selected troops. They are gone for good: no refund.")
					: TEXT("Send the selected troops away (one that is stuck, say). Asks first. No refund (Jonathan too: buy him again). King David stays."), bAsked });
		}
		if (Total == 1 && First != King && First->CanBePlayed())     // (POV: the heroes and the Spy only)
		{
			Commands.Add({ CmdControl, EVLIcon::Crown, TEXT("Enter"), TEXT("Control"), TEXT("Take control   [Enter]"), TEXT("Play this one yourself (or double-click it). Tab: the overview again."), false });
		}
	}
	// a long row packs tighter (the main game's)
	const float BS = Commands.Num() > 11 ? U(42.f) : (Commands.Num() > 9 ? U(46.f) : U(52.f));
	const float Gap = Commands.Num() > 11 ? U(4.f) : (Commands.Num() > 9 ? U(5.f) : U(6.f));
	const float RowX = Box.Max.X - U(16.f) - Commands.Num() * (BS + Gap) + Gap;

	const float X = Box.Min.X + U(18.f), Y = Box.Min.Y + U(12.f);
	FString Title = Total == 1 ? First->GetDisplayName() : FString::Printf(TEXT("%d Troops"), Total);
	if (bEnemy && !Title.StartsWith(TEXT("Enemy"))) { Title = TEXT("Enemy ") + Title; }
	if (Platoon != INDEX_NONE) { Title = KindName(Count[0], Count[1], Count[2], Count[3] + Count[4] + Count[5]); }
	const float TitleW = Text(Title, X, Y, U(22.f), bEnemy ? FLinearColor(1.f, 0.55f, 0.45f, 1.f) : GoldBright, AlignLeft, Bold);
	// a platoon's leader: a crown after the title of one selected alone, and who leads on the platoon's line
	const int32 OwnPlatoon = bEnemy || Total != 1 ? INDEX_NONE : Command->PlatoonIndexOf(First);
	const bool bLeads = OwnPlatoon != INDEX_NONE && Command->GetPlatoonLeader(OwnPlatoon) == First;
	if (bLeads)
	{
		Icon(EVLIcon::Crown, X + TitleW + U(8.f), Y + U(1.f), U(22.f));
	}
	const AVLKing* PlatoonLeader = Platoon != INDEX_NONE ? Command->GetPlatoonLeader(Platoon) : nullptr;
	const FString LedBy = Platoon == INDEX_NONE ? FString() : (PlatoonLeader ? FString::Printf(TEXT("  ·  led by %s"), PlatoonLeader == King ? TEXT("you") : *PlatoonLeader->GetDisplayName())
		: FString(TEXT("  ·  no leader")));
	FString SubLine = bEnemy ? FString(TEXT("Enemy troops: right-click to attack"))
		: (Platoon != INDEX_NONE ? FString::Printf(TEXT("Platoon %d%s  ·  %s  ·  %s"), Platoon + 1, *LedBy, UVLCommand::FormationName(Shape), UVLCommand::StanceName(Stance))
			: (bLeads ? FString::Printf(TEXT("Leader of platoon %d  ·  Stance: %s"), OwnPlatoon + 1, StanceText)
				: FString::Printf(TEXT("Stance: %s   ·   Ctrl+1-6 joins a platoon"), StanceText)));
	if (Total == 1 && First->IsGarrisoned()) { SubLine = TEXT("On the watch tower's lookout   ·   ") + SubLine; }
	else if (const FString Doing = bEnemy ? FString() : Command->DescribeOrders(Units); !Doing.IsEmpty()) { SubLine = Doing + TEXT("   ·   ") + SubLine; }
	// the command row takes the right of the panel: a hint that would run under it is dropped (its first part stays)
	const float SubRoom = (Commands.Num() > 0 ? RowX : Box.Max.X) - X - U(12.f);
	while (TextSize(SubLine, U(14.f)).X > SubRoom)
	{
		const int32 Cut = SubLine.Find(TEXT("  ·  "), ESearchCase::CaseSensitive, ESearchDir::FromEnd);     // (either spacing)
		if (Cut <= 0) { break; }
		SubLine.LeftInline(Cut);
		SubLine.TrimEndInline();
	}
	Text(SubLine, X, Y + U(29.f), U(14.f), DimInk);

	// who is in the selection: a portrait and a count per troop type
	int32 Kinds = 0;
	for (int32 t = 0; t < NumKinds; ++t) { Kinds += Count[t] > 0 ? 1 : 0; }
	bool bCompact = Kinds >= 3;
	{
		// (a long command row: smaller, so the portraits stay clear of it)
		float Need = 0.f;
		for (int32 t = 0; t < NumKinds; ++t) { Need += Count[t] > 0 ? U(46.f + 4.f + 22.f) + TextSize(FString::Printf(TEXT("×%d"), Count[t]), U(23.f), Bold).X : 0.f; }
		bCompact |= Commands.Num() > 0 && X + Need > RowX - U(8.f);
	}
	const float PS = bCompact ? U(30.f) : U(46.f), PT = bCompact ? U(16.f) : U(23.f);
	float PX = X;
	for (int32 t = 0; t < NumKinds; ++t)
	{
		if (Count[t] == 0) { continue; }
		Portrait(KindPortrait(t), PX, Y + (bCompact ? U(60.f) : U(52.f)), PS, FLinearColor::White, bEnemy);
		if (PlatoonLeader && KindIndex(PlatoonLeader) == t)
		{
			Icon(EVLIcon::Crown, PX + PS - U(14.f), Y + (bCompact ? U(60.f) : U(52.f)) - U(6.f), U(18.f));     // (the leader is one of these)
		}
		PX += PS + U(4.f);
		PX += Text(FString::Printf(TEXT("×%d"), Count[t]), PX, Y + (bCompact ? U(65.f) : U(61.f)), PT, Parchment, AlignLeft, Bold) + (bCompact ? U(9.f) : U(22.f));
	}
	const float Avg = HealthSum / Total;
	const float HY = Box.Max.Y - U(27.f);
	Text(TEXT("Health"), X, HY - U(5.f), U(14.f), DimInk);
	Meter(X + U(54.f), HY, U(150.f), U(9.f), Avg, Health(Avg));
	const float HW = Text(Total == 1 ? FString::Printf(TEXT("%.0f / %.0f"), First->GetHealth(), First->MaxHealth) : FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Avg * 100.f)),
		X + U(212.f), HY - U(6.f), U(15.f), Parchment, AlignLeft, Bold);
	if (Engaged > 0)
	{
		Icon(EVLIcon::Swords, X + U(224.f) + HW, HY - U(5.f), U(18.f));
		Text(FString::Printf(TEXT("%d fighting"), Engaged), X + U(246.f) + HW, HY - U(5.f), U(14.f), Amber);
	}
	if (bEnemy)
	{
		return;
	}

	// key for the ground circles: dashed = line of sight, solid = bow range
	{
		const float KY = Box.Max.Y - U(20.f), KS = U(18.f);
		float KX = Box.Max.X - U(16.f);
		auto Key = [&](const TCHAR* Label, const FLinearColor& Color, bool bDashed)
		{
			const float TW = TextSize(Label, U(12.f)).X;
			KX -= TW;
			Text(Label, KX, KY - U(7.f), U(12.f), DimInk);
			KX -= U(6.f) + KS;
			for (float d = 0.f; d < KS; d += bDashed ? U(6.f) : KS) { Fill(KX + d, KY, bDashed ? U(4.f) : KS, FMath::Max(1.f, U(2.f)), A(Color, 1.f)); }
			KX -= U(14.f);
		};
		if (Count[1] > 0) { Key(TEXT("range"), RangeCircle, false); }
		Key(TEXT("sight"), SightCircle, true);
	}

	float BX = RowX;
	const float BY = Box.Min.Y + U(44.f);
	// (the Assign picker first: it lies over the panel's top edge, and its chips claim their clicks before the row)
	if (Commands.Num() > 0 && Commands[0].Kind == CmdAssign)
	{
		DrawAssignPicker(Units, FBox2D(FVector2D(RowX, BY), FVector2D(RowX + BS, BY + BS)), Box.Min.Y - U(6.f));
	}
	for (int32 i = 0; i < Commands.Num(); ++i, BX += BS + Gap)
	{
		const FCommand& C = Commands[i];
		const FBox2D CommandBox(FVector2D(BX, BY), FVector2D(BX + BS, BY + BS));
		const EPick Lists = C.Kind == CmdStance ? EPick::Stance : (C.Kind == CmdForm ? EPick::Formation : EPick::None);       // (a button with a state list)
		const FBtn B = IconButton(CommandBox, VLId::Command + i, C.Which, C.Kind == CmdControl ? nullptr : C.Key, true, C.bActive || (Lists != EPick::None && PickKind == Lists));
		if (C.Kind == CmdForm && Shape == EVLFormation::Smart)
		{
			Icon(EVLIcon::Crown, BX + BS * 0.5f - U(9.f), BY + U(2.f), U(18.f));     // (Smart: the line icon, the heroes' crown at its front)
		}
		Text(C.Label, BX + BS * 0.5f, BY + BS + U(4.f), BS < U(50.f) ? U(12.f) : U(13.f), B.bHover ? Parchment : DimInk, AlignCentre);
		if (B.bHover) { SetTooltip(CommandBox, C.Title, { C.Line }); }
		if (Lists != EPick::None)
		{
			// Stance, Formation: a click opens (or closes) the list of its states over the panel, clear of the row's
			// labels and within the panel's ends; a right click steps to the next, as G / F do
			if (B.bRightClicked) { Click(); ClosePicker(); if (C.Kind == CmdStance) { Command->CycleStance(); } else { Command->CycleFormation(); } }
			PickAnchor(Lists, INDEX_NONE, CommandBox, Box.Min.Y - U(6.f), Box.Min.X, Box.Max.X, B.bClicked);
			if (B.bClicked) { Click(); }
			continue;
		}
		if (!B.bClicked) { continue; }
		Click();
		switch (C.Kind)
		{
		case CmdAssign:
			bAssignOpen = !bAssignOpen;
			ClosePicker();          // (one list at a time)
			if (UVLConstruction* Construction = UVLConstruction::Get(this); bAssignOpen && Construction)
			{
				Construction->SetMenu(false);       // (the build menu's panel would lie under the picker)
			}
			break;
		case CmdPatrol: Command->BeginPatrolDraft(Units); break;      // (then left clicks drop the points, Enter starts it)
		case CmdGuard: Command->Arm(EVLArm::Guard); break;
		case CmdGround: Command->ArmAttackGround(true); if (UVLBattle* Bt = UVLBattle::Get(this)) { Bt->PushAlert(TEXT("Attack ground: click a spot or a building")); } break;
		case CmdRoam: Command->OrderRoam(Units); AVLGameMode::PlayOrderSound(this); break;
		case CmdMarch: Command->ToggleMarchTogether(); break;
		case CmdDismiss: Command->DismissCommand(); break;
		case CmdStance: case CmdForm: break;        // (their lists, above)
		case CmdDisband: Command->DisbandPlatoon(Platoon); break;
		case CmdControl: King->TakeControlOf(First); return;
		}
	}
}

void AVLHUD::DrawUpgradeButton(const FBox2D& R, AActor* Building)
{
	// One button for every building with levels (the castle, towers, farms, mines, the barracks and range,
	// storehouses): next level, its price, progress.
	UVLBattle* Battle = UVLBattle::Get(this);
	const FVLBuildingState* St = Battle ? Battle->FindBuilding(Building) : nullptr;
	if (!St)
	{
		return;
	}
	const int32 L = St->Level;
	const bool bTop = L >= VLRules::NumLevels(St->Kind);
	const bool bBusy = St->UpgradeLeft >= 0.f;
	const VLRules::FLevel& Cur = VLRules::Level(St->Kind, L), &Next = VLRules::Level(St->Kind, L + 1);
	const FVLCost Cost = Next.Cost;
	const bool bGold = Battle->GetStock(UVLBattle::Ctl(), EVLRes::Gold) >= Cost.Gold;
	const bool bFood = Battle->GetStock(UVLBattle::Ctl(), EVLRes::Food) >= Cost.Food;
	// a level that waits for the castle (a storehouse's): shown, locked
	const int32 NeedCastle = Next.CastleLevel;
	const bool bLocked = !bTop && !bBusy && NeedCastle > Battle->GetCastleLevel(UVLBattle::Ctl());
	const bool bEnabled = !bTop && !bBusy && !bLocked && bGold && bFood;
	FBtn B = Button(R, VLId::Upgrade);
	if (!bEnabled) { B.Hot *= 0.3f; }
	ButtonFrame(R, B, bEnabled || bBusy);
	Icon(St->Kind == EVLBuilding::Castle ? EVLIcon::Crown : BuildingIcon(St->Kind), R.Min.X + U(9.f), R.Min.Y + U(12.f), U(44.f),
		bEnabled || bBusy ? FLinearColor::White : FLinearColor(0.45f, 0.45f, 0.5f, 0.85f));
	const float TX = R.Min.X + U(62.f);
	const bool bNarrow = R.Max.X - R.Min.X < U(185.f);
	const FString Title = bTop ? FString::Printf(TEXT("Level %d (top)"), L) : (bNarrow ? FString::Printf(TEXT("To level %d"), L + 1) : FString::Printf(TEXT("Upgrade to level %d"), L + 1));
	Text(Title, TX, R.Min.Y + U(30.f), U(14.f), bEnabled || bBusy ? Parchment : DimInk, AlignLeft, Bold);
	KeyCap(TEXT("U"), R.Max.X - U(6.f), R.Min.Y + U(6.f), bEnabled);
	// what the next level brings, in a few words (and in full in the tooltip)
	FString Gain;
	TArray<FString> Lines;
	switch (St->Kind)
	{
	case EVLBuilding::Castle:
	{
		Gain = FString::Printf(TEXT("troops %d > %d"), Cur.Ceiling, Next.Ceiling);
		TArray<FUnlock> More;
		CastleUnlocks(L, L + 1, More);
		for (const FUnlock& M : More) { Lines.Add((M.bNew ? TEXT("NEW: ") : TEXT("")) + M.Text); }
		break;
	}
	case EVLBuilding::Tower:
		Gain = FString::Printf(TEXT("damage %.0f > %.0f"), Cur.Damage, Next.Damage);
		Lines.Add(FString::Printf(TEXT("Damage %.0f > %.0f   ·   a shot every %.2f > %.2f s"), Cur.Damage, Next.Damage, Cur.Interval, Next.Interval));
		Lines.Add(FString::Printf(TEXT("Reach %.0f > %.0f m   ·   health %.0f > %.0f"), Cur.Range / 100.f, Next.Range / 100.f, Cur.Health, Next.Health));
		Lines.Add(FString::Printf(TEXT("Its own archers %d > %d (one more on the lookout at once)"), VLRules::TowerGuards(L), VLRules::TowerGuards(L + 1)));
		break;
	case EVLBuilding::Barracks:
	case EVLBuilding::Range:
	case EVLBuilding::Workshop:
	{
		const FString Troop = UVLBattle::TroopFor(Building);
		const float BaseSeconds = VLRules::Troop(Troop).TrainSeconds;
		const float T0 = BaseSeconds / FMath::Max(Cur.TrainSpeed, 0.1f), T1 = BaseSeconds / FMath::Max(Next.TrainSpeed, 0.1f);
		Gain = FString::Printf(TEXT("trains in %.1f > %.1f s"), T0, T1);
		Lines.Add(FString::Printf(TEXT("A %s every %.1f > %.1f s (%d%% > %d%% speed)"), *Troop, T0, T1, FMath::RoundToInt(Cur.TrainSpeed * 100.f), FMath::RoundToInt(Next.TrainSpeed * 100.f)));
		Lines.Add(FString::Printf(TEXT("Health %.0f > %.0f   ·   it keeps training while it is upgraded"), Cur.Health, Next.Health));
		break;
	}
	case EVLBuilding::Mine:
		Gain = FString::Printf(TEXT("+%d > +%d gold"), Cur.Yield, Next.Yield);
		Lines.Add(FString::Printf(TEXT("Each delivery %d > %d gold (every %.0f s)   ·   health %.0f > %.0f"), Cur.Yield, Next.Yield, VLRules::PayoutInterval, Cur.Health, Next.Health));
		break;
	case EVLBuilding::Farm:
		Gain = FString::Printf(TEXT("+%d > +%d food"), Cur.Yield, Next.Yield);
		Lines.Add(FString::Printf(TEXT("Each harvest %d > %d food (every %.0f s)"), Cur.Yield, Next.Yield, VLRules::PayoutInterval));
		Lines.Add(FString::Printf(TEXT("Houses %d > %d troops   ·   health %.0f > %.0f"), Cur.Housing, Next.Housing, Cur.Health, Next.Health));
		break;
	case EVLBuilding::Granary:
	case EVLBuilding::Treasury:
	{
		const bool bGranary = St->Kind == EVLBuilding::Granary;
		const TCHAR* What = bGranary ? TEXT("food") : TEXT("gold");
		const int32 Kingdom = Battle->GetStorage(UVLBattle::Ctl(), bGranary ? EVLRes::Food : EVLRes::Gold);
		Gain = FString::Printf(TEXT("holds %d > %d %s"), Cur.Storage, Next.Storage, What);
		Lines.Add(FString::Printf(TEXT("Holds %d > %d %s   ·   health %.0f > %.0f"), Cur.Storage, Next.Storage, What, Cur.Health, Next.Health));
		Lines.Add(FString::Printf(TEXT("Your kingdom's %s stores: %d > %d"), What, Kingdom, Kingdom + Next.Storage - Cur.Storage));
		break;
	}
	default: break;
	}
	if (bBusy)
	{
		const float Frac = 1.f - St->UpgradeLeft / FMath::Max(St->UpgradeTotal, 0.1f);
		Meter(TX, R.Min.Y + U(58.f), R.Max.X - TX - U(12.f), U(8.f), Frac, GoldBright);
		Text(FString::Printf(TEXT("%d%%  ·  %s left"), FMath::RoundToInt(Frac * 100.f), *Countdown(St->UpgradeLeft)), R.Min.X + U(10.f), R.Max.Y - U(26.f), U(13.f), DimInk);
	}
	else if (bLocked)
	{
		Text(FString::Printf(TEXT("Castle level %d"), NeedCastle), TX, R.Min.Y + U(52.f), U(15.f), Refuse, AlignLeft, Bold);
		Text(Gain, R.Min.X + U(10.f), R.Max.Y - U(26.f), U(13.f), DimInk);
	}
	else if (!bTop)
	{
		Icon(EVLIcon::Coin, TX, R.Min.Y + U(53.f), U(17.f));
		Text(FString::FromInt(Cost.Gold), TX + U(21.f), R.Min.Y + U(52.f), U(16.f), bGold ? GoldBright : Refuse, AlignLeft, Bold);
		if (Cost.Food > 0)
		{
			const float FX = TX + U(25.f) + TextSize(FString::FromInt(Cost.Gold), U(16.f), Bold).X + U(8.f);
			Icon(EVLIcon::Food, FX, R.Min.Y + U(53.f), U(17.f));
			Text(FString::FromInt(Cost.Food), FX + U(21.f), R.Min.Y + U(52.f), U(16.f), bFood ? FoodColor : Refuse, AlignLeft, Bold);
		}
		Text(Gain, R.Min.X + U(10.f), R.Max.Y - U(26.f), U(13.f), DimInk);
	}
	if (B.bHover)
	{
		if (bTop) { Lines.Reset(); Lines.Add(TEXT("At its highest level.")); }
		else if (bBusy) { Lines.Add(FString::Printf(TEXT("Being raised: %s left."), *Countdown(St->UpgradeLeft))); }
		else if (bLocked) { Lines.Add(FString::Printf(TEXT("Needs the castle at level %d first."), NeedCastle)); }
		else
		{
			Lines.Add(Cost.Food > 0 ? FString::Printf(TEXT("Cost %d gold + %d food   ·   %.0f s."), Cost.Gold, Cost.Food, Next.Seconds)
				: FString::Printf(TEXT("Cost %d gold   ·   %.0f s."), Cost.Gold, Next.Seconds));
		}
		SetTooltip(R, FString::Printf(TEXT("Upgrade the %s   [U]"), VLRules::Name(St->Kind)), Lines);
	}
	if (B.bClicked)
	{
		const bool bDone = Battle->Upgrade(Building);
		if (bDone) { Click(); }
		UE_LOG(LogSovereignRealms, Log, TEXT("hud: upgrade %s -> %s"), *St->Name, bDone ? TEXT("started") : *Battle->UpgradeRefusal(Building));
	}
}

void AVLHUD::DrawLookoutButton(const FBox2D& R, AActor* Tower)
{
	// the watch tower's lookout (this game's own): who mans it, and "send them out"
	UVLCommand* Command = UVLCommand::Get(this);
	if (!Command)
	{
		return;
	}
	// (the tower's own archers count as manning it, but stay up: "send them out" is for the troops sent up)
	TArray<AVLKing*> Up;
	Command->GetGarrison(Tower, Up);
	const int32 Guards = Up.FilterByPredicate([](const AVLKing* U) { return U->bTowerGuard; }).Num();
	const int32 In = Up.Num(), Cap = Command->TowerCapacity(Tower);
	const bool bEnabled = In > Guards;
	FBtn B = Button(R, VLId::SendOut, bEnabled);
	if (!bEnabled) { B.Hot *= 0.3f; }
	ButtonFrame(R, B, bEnabled);
	const float Lift = B.bHeld ? U(1.f) : 0.f;
	Portrait(EVLPortrait::Archer, R.Min.X + U(9.f), R.Min.Y + U(12.f) + Lift, U(44.f), bEnabled ? FLinearColor::White : FLinearColor(0.45f, 0.45f, 0.5f, 0.85f));
	const float TX = R.Min.X + U(62.f);
	Text(TEXT("Lookout"), TX, R.Min.Y + U(30.f) + Lift, U(14.f), bEnabled ? Parchment : DimInk, AlignLeft, Bold);
	Icon(EVLIcon::Bow, TX, R.Min.Y + U(53.f) + Lift, U(17.f));
	Text(FString::Printf(TEXT("%d / %d"), In, Cap), TX + U(21.f), R.Min.Y + U(52.f) + Lift, U(16.f), bEnabled ? GoldBright : DimInk, AlignLeft, Bold);
	Text(bEnabled ? TEXT("Click: send them out") : TEXT("Upgrades add archers"), R.Min.X + U(10.f), R.Max.Y - U(26.f) + Lift, U(13.f), DimInk);
	if (B.bHover)
	{
		SetTooltip(R, FString::Printf(TEXT("Lookout   ·   %d of %d posts manned (%d of the tower's own)"), In, Cap, Guards), {
			TEXT("The tower's own archers (one per level, 3 at most) stay up there: free, and replaced when they fall."),
			TEXT("Upgrade the tower (U) for one more archer up there."),
			TEXT("Trained archers cannot be sent up.") });
	}
	if (B.bClicked)
	{
		Click();
		AVLGameMode::PlayOrderSound(this);
		Command->EmptyTower(Tower);
	}
}

void AVLHUD::DrawBuildingSelection(const FBox2D& Box, AActor* Building)
{
	UVLBattle* Battle = UVLBattle::Get(this);
	UVLCommand* Command = UVLCommand::Get(this);
	const FVLBuildingState* St = Battle ? Battle->FindBuilding(Building) : nullptr;
	const float X = Box.Min.X + U(18.f), Y = Box.Min.Y + U(12.f);
	const float RW = U(190.f), RGap = U(10.f);
	auto RightSlot = [&](int32 FromRight) { const float RX = Box.Max.X - U(16.f) - RW - FromRight * (RW + RGap); return FBox2D(FVector2D(RX, Box.Min.Y + U(16.f)), FVector2D(RX + RW, Box.Max.Y - U(16.f))); };
	// a free gold mine (neutral, or fallen and abandoned): what it gives, and Claim (VLHUDBuild.cpp)
	if (const UVLConstruction* Construction = UVLConstruction::Get(this); Construction && Construction->IsFreeMine(Building))
	{
		DrawClaimPanel(Box, Building);
		return;
	}
	if (!St)
	{
		// a lookout that is not one of the game's buildings
		Icon(EVLIcon::Tower, X, Y, U(42.f));
		Text(King->GetSelectedName(), X + U(52.f), Y - U(2.f), U(22.f), GoldBright, AlignLeft, Bold);
		if (UVLCommand::IsTower(Building)) { DrawLookoutButton(RightSlot(0), Building); }
		return;
	}
	// a site: how far it has risen, who works at it, Cancel (VLHUDBuild.cpp); a finished one of yours: Demolish
	if (DrawSitePanel(Box, Building))
	{
		return;
	}
	DrawRotateTab(Box, Building, DrawDemolishTab(Box, Building));
	const bool bPlayer = UVLBattle::Commands(St->Team);
	const bool bNeutral = St->Team == UVLBattle::Neutral;
	const bool bRecruits = bPlayer && St->Trains();
	const bool bUpgradable = bPlayer && VLRules::NumLevels(St->Kind) > 1;
	const int32 NumLevels = VLRules::NumLevels(St->Kind);
	const VLRules::FLevel& Lv = VLRules::Level(St->Kind, St->Level);
	const float MeterW = bRecruits ? U(150.f) : U(260.f);
	const float Frac = St->Health / FMath::Max(St->MaxHealth, 1.f);

	Icon(BuildingIcon(St->Kind), X, Y, U(42.f), FLinearColor::White, St->Team == UVLBattle::Foe());
	Text(St->Name, X + U(52.f), Y - U(2.f), U(22.f), bPlayer ? GoldBright : (bNeutral ? Parchment : FLinearColor(1.f, 0.55f, 0.45f, 1.f)), AlignLeft, Bold);
	{
		FString SubLine = bPlayer ? (St->Team == UVLBattle::Mine() ? TEXT("Your kingdom") : TEXT("Enemy kingdom  ·  yours to command (dev)")) : (bNeutral ? TEXT("Neutral: nobody's") : TEXT("Enemy kingdom"));
		if (St->Kind == EVLBuilding::Castle)
		{
			SubLine += FString::Printf(TEXT("  ·  level %d of %d  ·  houses %d  ·  +%d gold +%d food / %.0f s"), St->Level, NumLevels, Lv.Housing,
				FMath::RoundToInt(Lv.Income.Gold * Battle->IncomeScale(St->Team)), FMath::RoundToInt(Lv.Income.Food * Battle->IncomeScale(St->Team)), VLRules::PayoutInterval);
		}
		else if (NumLevels > 1) { SubLine += FString::Printf(TEXT("  ·  level %d of %d"), St->Level, NumLevels); }
		if (Frac < DamagedFraction) { SubLine += TEXT("  ·  badly damaged"); }
		// (attack ground, UVLBattle::OrderBuildingFire: the tab on the panel's top edge gives it and, lit, shows it: below)
		Text(SubLine, X + U(52.f), Y + U(25.f), U(14.f), bPlayer || bNeutral ? DimInk : Refuse);
	}
	// (2026-12-11, the owner: aiming a building in the regular game as in dev mode) the Attack ground tab on the panel's
	// top edge, beside its fold tab (the right end has Rotate and Demolish): Attack ground, then a left click where it
	// shoots (UVLCommand::ArmBuildingGround; a right click does it at once, the castle's with Ctrl / Cmd); on that order
	// it reads Stop (S) and lets it shoot by itself again
	if (bPlayer && Command && Battle->CanShootGround(*St))
	{
		const bool bArmed = Command->GetArmedBuilding() == Building;
		const FString Label = St->bForceAim ? TEXT("Stop") : (bArmed ? TEXT("Click a spot...") : TEXT("Attack ground"));
		const float KW = St->bForceAim ? U(24.f) : 0.f;
		const float W = TextSize(Label, U(13.f), Bold).X + U(46.f) + KW, H = U(28.f);
		const float TX = Box.Min.X + U(14.f) + U(44.f) + U(8.f);     // (right of the fold tab: DrawSelectionPanel)
		const FBox2D Tab(FVector2D(TX, Box.Min.Y - H + U(2.f)), FVector2D(TX + W, Box.Min.Y + U(2.f)));
		Block(Tab);
		const FBtn GB = Button(Tab, VLId::BuildingGround);
		const bool bLit = bArmed || St->bForceAim;
		Fill(Tab.Min.X, Tab.Min.Y, W, H, A(bLit ? Amber : Bronze, 0.95f));
		Fill(Tab.Min.X + U(1.f), Tab.Min.Y + U(1.f), W - U(2.f), H - U(1.f), A(GB.bHover ? ButtonHot : PanelFill, 0.97f));
		Icon(EVLIcon::Bow, Tab.Min.X + U(8.f), Tab.Min.Y + (H - U(18.f)) * 0.5f, U(18.f), bLit ? Amber : FLinearColor::White);
		TextIn(FBox2D(Tab.Min + FVector2D(U(32.f), 0.f), Tab.Max), Label, U(13.f), bLit ? GoldBright : Parchment, AlignLeft, Bold);
		if (St->bForceAim) { KeyCap(TEXT("S"), Tab.Max.X - U(5.f), Tab.Min.Y + U(5.f), true); }
		if (GB.bHover)
		{
			const TCHAR* Key = St->Kind == EVLBuilding::Castle ? TEXT("Ctrl + right click") : TEXT("right click");
			SetTooltip(Tab, St->bForceAim ? FString(TEXT("Stop: it shoots by itself again   [S]")) : FString::Printf(TEXT("Attack ground   [%s]"), Key), {
				TEXT("Then click a spot, a foe or a foe's building: it shoots there until given another order, within its reach."),
				TEXT("No friendly fire: it never shoots at your own, and its shots never hurt them."),
				TEXT("S, or a right click on the building itself: it shoots by itself again.") });
		}
		if (GB.bClicked)
		{
			Click();
			if (St->bForceAim)
			{
				Command->Arm(EVLArm::None);
				Battle->OrderBuildingFire(Building, FVector::ZeroVector, nullptr, true);
				Battle->PushAlert(FString::Printf(TEXT("The %s shoots by itself again"), *St->Name));
			}
			else if (bArmed)
			{
				Command->Arm(EVLArm::None);
			}
			else
			{
				Command->ArmBuildingGround(Building);
				Battle->PushAlert(FString::Printf(TEXT("Attack ground: click where the %s shoots"), *St->Name));
			}
		}
	}

	const float HY = Y + U(56.f);
	Meter(X, HY, MeterW, U(10.f), Frac, Health(Frac));
	Text(FString::Printf(TEXT("%d / %d"), FMath::CeilToInt(St->Health), FMath::RoundToInt(St->MaxHealth)), X + MeterW + U(10.f), HY - U(5.f), U(15.f), Parchment, AlignLeft, Bold);
	const float LY = HY + U(24.f);

	switch (St->Kind)
	{
	case EVLBuilding::Farm:
	case EVLBuilding::Mine:
	{
		const bool bFarm = St->Kind == EVLBuilding::Farm;
		const int32 Amount = FMath::RoundToInt(Lv.Yield * Battle->IncomeScale(St->Team));
		Icon(bFarm ? EVLIcon::Food : EVLIcon::Coin, X, LY, U(20.f));
		Text(bNeutral ? FString::Printf(TEXT("+%d %s every %.0f s to whoever holds it"), Amount, bFarm ? TEXT("food") : TEXT("gold"), VLRules::PayoutInterval)
			: FString::Printf(TEXT("+%d %s every %.0f s"), Amount, bFarm ? TEXT("food") : TEXT("gold"), VLRules::PayoutInterval), X + U(27.f), LY, U(15.f), Parchment);
		if (bUpgradable) { DrawUpgradeButton(RightSlot(0), Building); }
		if (!bNeutral) { Meter(X, LY + U(28.f), MeterW, U(8.f), St->Payout / VLRules::PayoutInterval, bFarm ? FoodColor : Gold); }
		if (Lv.Housing > 0) { Text(FString::Printf(TEXT("Houses %d troops"), Lv.Housing), X + MeterW + U(14.f), LY + U(22.f), U(14.f), DimInk); }
		return;
	}
	case EVLBuilding::Tower:
	{
		const int32 Manned = Command ? Command->TowerCount(Building) : 0;
		// its own archers on the lookout, and when a fallen one is replaced
		const int32 Own = St->Guards.FilterByPredicate([](const TWeakObjectPtr<AVLKing>& G) { return G.IsValid() && G->IsAlive(); }).Num();
		const int32 OwnWant = VLRules::TowerGuards(St->Level);
		const FString OwnLine = St->IsSite() ? FString() : (Own < OwnWant && St->IsWorking()
			? FString::Printf(TEXT("   ·   archers %d / %d (next in %.0f s)"), Own, OwnWant, FMath::Max(0.f, St->GuardRestock))
			: FString::Printf(TEXT("   ·   archers %d / %d"), Own, OwnWant));
		Text(FString::Printf(TEXT("Level %d: %.0f damage every %.2f s%s"), St->Level, Lv.Damage, Lv.Interval, *OwnLine), X, LY, U(15.f), Parchment);
		Text(FString::Printf(TEXT("Reach %.0f m (the orange circle)%s"), Lv.Range / 100.f, Manned > 0 && !bPlayer ? *FString::Printf(TEXT("   ·   %d archers on its lookout"), Manned) : TEXT("")),
			X, LY + U(22.f), U(14.f), DimInk);
		if (bPlayer)
		{
			if (UVLCommand::IsTower(Building)) { DrawLookoutButton(RightSlot(0), Building); }
			if (bUpgradable) { DrawUpgradeButton(RightSlot(UVLCommand::IsTower(Building) ? 1 : 0), Building); }
		}
		return;
	}
	case EVLBuilding::CatapultTower:
	{
		// its engine, as the host's word has it (FVLBuildingState::EngineNet: 1 winding, 2 ready, else reloading)
		const TCHAR* Doing = St->IsSite() ? TEXT("") : (!St->IsWorking() ? TEXT("   ·   out of action") : ((St->EngineNet & 1) ? TEXT("   ·   winding down")
			: ((St->EngineNet & 2) ? (St->EngineAim.IsZero() ? TEXT("   ·   ready, no foe in reach") : TEXT("   ·   taking aim")) : TEXT("   ·   reloading"))));
		Text(FString::Printf(TEXT("Burning boulders: %.0f in a %.0f m blast every %.0f s%s"), Lv.Damage, VLRules::CatTowerSplash / 100.f, Lv.Interval, Doing), X, LY, U(15.f), Parchment);
		Text(FString::Printf(TEXT("Reach %.0f to %.0f m (the orange circle); it throws by itself, never at its own side"), VLRules::CatTowerMinRange / 100.f, VLRules::CatTowerRange / 100.f),
			X, LY + U(22.f), U(14.f), DimInk);
		return;
	}
	case EVLBuilding::Granary:
	case EVLBuilding::Treasury:
	{
		// a granary / treasury: what it holds, and how full the kingdom's stores of that resource are
		const bool bGranary = St->Kind == EVLBuilding::Granary;
		const EVLRes Res = bGranary ? EVLRes::Food : EVLRes::Gold;
		Icon(bGranary ? EVLIcon::Food : EVLIcon::Coin, X, LY, U(20.f));
		Text(FString::Printf(TEXT("Holds %d %s"), Lv.Storage, bGranary ? TEXT("food") : TEXT("gold")), X + U(27.f), LY, U(15.f), Parchment);
		if (bPlayer)
		{
			const int32 Have = Battle->GetStock(UVLBattle::Ctl(), Res), Store = Battle->GetStorage(UVLBattle::Ctl(), Res);
			Meter(X, LY + U(28.f), MeterW, U(8.f), Store > 0 ? FMath::Clamp(float(Have) / Store, 0.f, 1.f) : 0.f, Have >= Store ? Amber : (bGranary ? FoodColor : Gold));
			Text(FString::Printf(TEXT("Kingdom: %d / %d"), Have, Store), X + MeterW + U(14.f), LY + U(22.f), U(14.f), Have >= Store ? Amber : DimInk);
			if (bUpgradable) { DrawUpgradeButton(RightSlot(0), Building); }
		}
		return;
	}
	case EVLBuilding::Castle:
		// (the player's: its corners first, their repair under them; the enemy's: what it is, then its corners)
		if (!bPlayer) { Text(TEXT("The enemy's seat. Bring it down to win."), X, LY, U(15.f), Parchment); }
		DrawCornerRow(X, bPlayer ? LY - U(2.f) : LY + U(20.f), bRecruits ? RightSlot(2).Min.X - U(10.f) : RightSlot(0).Min.X - U(10.f), Building);
		if (!bRecruits)
		{
			if (bUpgradable) { DrawUpgradeButton(RightSlot(0), Building); }
			return;
		}
		// ---- the player's castle trains Builders (VLHUDBuild.cpp) and the Spy (the main game's Scout button): locked
		// below a castle level, one at a time, and a wait between two (UVLBattle::SpyRefusal). The upgrade button left
		// of them.
		if (bUpgradable) { DrawUpgradeButton(RightSlot(2), Building); }
		DrawBuilderButton(RightSlot(0), Building);
		{
			const VLRules::FTroop& T = VLRules::Troop(TEXT("Spy"));
			const bool bLocked = Battle->GetCastleLevel(UVLBattle::Ctl()) < VLRules::SpyCastleLevel;
			int32 SQueued = 0;
			const int32 SAlive = Battle->GetSpyCount(UVLBattle::Ctl(), &SQueued);
			const bool bSpyOut = !bLocked && SAlive + SQueued >= VLRules::MaxSpies;
			const int32 WaitSec = !bLocked ? FMath::CeilToInt(Battle->GetSpyCooldown(UVLBattle::Ctl())) : 0;
			const FString WaitText = FString::Printf(TEXT("%d:%02d"), WaitSec / 60, WaitSec % 60);
			const FString Why = Battle->TrainRefusal(Building);
			const bool bGold = Battle->GetStock(UVLBattle::Ctl(), EVLRes::Gold) >= T.Cost.Gold;
			const bool bFood = Battle->GetStock(UVLBattle::Ctl(), EVLRes::Food) >= T.Cost.Food;
			const bool bHoused = !Why.StartsWith(TEXT("Housing"));
			const bool bEnabled = Why.IsEmpty();
			if (SQueued > 0)
			{
				Portrait(EVLPortrait::Spy, X, LY + U(40.f), U(22.f));
				Text(TEXT("Spy in training"), X + U(27.f), LY + U(43.f), U(13.f), DimInk);
				Meter(X + U(128.f), LY + U(48.f), U(110.f), U(7.f), Battle->TrainProgress(Building), GoldBright);
			}
			else if (const int32 BQ = St->Queue.FilterByPredicate([](const FString& K) { return K == TEXT("Builder"); }).Num(); BQ > 0)
			{
				Portrait(EVLPortrait::Builder, X, LY + U(40.f), U(22.f));
				Text(BQ > 1 ? FString::Printf(TEXT("Builders in training x%d"), BQ) : FString(TEXT("Builder in training")), X + U(27.f), LY + U(43.f), U(13.f), DimInk);
				Meter(X + U(190.f), LY + U(48.f), U(110.f), U(7.f), Battle->TrainProgress(Building), GoldBright);
			}
			const FBox2D R = RightSlot(1);
			FBtn B = Button(R, VLId::Recruit);
			if (!bEnabled) { B.Hot *= 0.3f; }
			ButtonFrame(R, B, bEnabled);
			const float Since = float(Now - RecruitFlashTime);
			if (Since < 0.22f)
			{
				Fill(R.Min.X, R.Min.Y, RW, R.Max.Y - R.Min.Y, A(bRecruitAccepted ? GoldBright : Refuse, 0.45f * (1.f - Since / 0.22f)));
			}
			const float Lift = B.bHeld ? U(1.f) : 0.f;
			const float PortraitSize = U(48.f);
			Portrait(EVLPortrait::Spy, R.Min.X + U(9.f), R.Min.Y + U(12.f) + Lift, PortraitSize, bEnabled ? FLinearColor::White : FLinearColor(0.45f, 0.45f, 0.5f, 0.85f));
			const float TX = R.Min.X + U(16.f) + PortraitSize;
			Text(TEXT("Spy"), TX, R.Min.Y + U(30.f) + Lift, U(14.f), bEnabled ? Parchment : DimInk, AlignLeft, Bold);
			const float CY = R.Min.Y + U(52.f) + Lift;
			Icon(EVLIcon::Coin, TX, CY + U(1.f), U(17.f));
			const float GW = Text(FString::FromInt(T.Cost.Gold), TX + U(21.f), CY, U(16.f), bGold ? Gold : Refuse, AlignLeft, Bold);
			Icon(EVLIcon::Food, TX + U(27.f) + GW, CY + U(1.f), U(17.f));
			Text(FString::FromInt(T.Cost.Food), TX + U(48.f) + GW, CY, U(16.f), bFood ? FoodColor : Refuse, AlignLeft, Bold);
			FString Status = FString::Printf(TEXT("Trains in %.0f s"), Battle->TrainSeconds(Building));
			if (bLocked) { Status = FString::Printf(TEXT("Castle level %d"), VLRules::SpyCastleLevel); }
			else if (bSpyOut) { Status = SQueued > 0 ? FString(TEXT("In training")) : (WaitSec > 0 ? FString::Printf(TEXT("In the field  ·  %s"), *WaitText) : FString(TEXT("In the field"))); }
			else if (WaitSec > 0) { Status = FString::Printf(TEXT("Ready in %s"), *WaitText); }
			else if (!bHoused) { Status = TEXT("Housing full"); }
			Text(Status, R.Min.X + U(10.f), R.Max.Y - U(26.f) + Lift, U(13.f), (!bHoused || bLocked || (WaitSec > 0 && !bSpyOut)) ? Refuse : (bSpyOut ? Amber : DimInk));
			if (B.bClicked)
			{
				const int32 Queued = Battle->Train(Building, 1);      // (a kingdom has one Spy: no batch)
				RecruitFlashTime = Now;
				bRecruitAccepted = Queued > 0;
				if (Queued > 0) { Click(); }
				UE_LOG(LogSovereignRealms, Log, TEXT("hud: train 1 Spy at %s -> %d queued%s"), *St->Name, Queued, Queued > 0 ? TEXT("") : *(TEXT(" (") + Why + TEXT(")")));
			}
			if (B.bHover)
			{
				TArray<FString> Lines;
				Lines.Add(TEXT("Very fast and far-sighted, hard for foes to notice. Weak in a fight."));
				Lines.Add(FString::Printf(TEXT("Cost %d gold + %d food   ·   trains in %.0f s   ·   %d housing"), T.Cost.Gold, T.Cost.Food, Battle->TrainSeconds(Building), T.Pop));
				Lines.Add(FString::Printf(TEXT("One Spy at a time   ·   needs the castle at level %d"), VLRules::SpyCastleLevel));
				Lines.Add(FString::Printf(TEXT("A new one can be trained every %d:%02d."), FMath::RoundToInt(VLRules::SpyCooldown) / 60, FMath::RoundToInt(VLRules::SpyCooldown) % 60));
				if (bLocked) { Lines.Add(FString::Printf(TEXT("Locked: raise the castle to level %d."), VLRules::SpyCastleLevel)); }
				else if (bSpyOut) { Lines.Add(SQueued > 0 ? TEXT("Your Spy is in training.") : TEXT("Your Spy is in the field.")); }
				else if (!Why.IsEmpty()) { Lines.Add(Why + TEXT(".")); }
				Lines.Add(TEXT("Play it (Enter): hold the right mouse button to look through its spyglass, the left to draw its bow."));
				SetTooltip(R, TEXT("Spy"), Lines);
			}
		}
		return;
	case EVLBuilding::Hall:
		Text(TEXT("No work of its own, but it can be burned."), X, LY, U(15.f), Parchment);
		return;
	default:
		break;
	}
	if (!bRecruits)
	{
		if (St->Trains())
		{
			Text(FString::Printf(TEXT("Trains %ss."), *UVLBattle::TroopFor(Building)), X, LY, U(15.f), Parchment);
			if (St->Queue.Num() > 0) { Text(FString::Printf(TEXT("%d in training"), St->Queue.Num()), X, LY + U(22.f), U(14.f), DimInk); }
		}
		return;
	}

	// ---- the player's barracks / range: the queue on the left, the recruit button on the right
	const FString Troop = UVLBattle::TroopFor(Building);
	const bool bArcher = Troop == TEXT("Archer");
	const bool bEngine = Troop == TEXT("Catapult");      // (the siege workshop: its catapults cost gold as well as food)
	const EVLPortrait Face = VLPortraitOf(Troop);
	const TArray<FString>& Queue = St->Queue;
	if (Queue.Num() == 0)
	{
		Text(bEngine ? TEXT("Build catapults for gold and food.") : TEXT("Recruit troops for food."), X, LY, U(15.f), Parchment);
		Text(TEXT("RMB on the ground: rally point"), X, LY + U(19.f), U(13.f), DimInk);
	}
	else
	{
		float QX = X + Text(TEXT("Training"), X, LY + U(3.f), U(14.f), DimInk) + U(8.f);
		// the one in training is drawn larger and bright; the ones waiting are grouped ("x9"), so a queue of any length fits
		Portrait(Face, QX, LY - U(2.f), U(26.f));
		QX += U(29.f);
		if (Queue.Num() > 1)
		{
			Portrait(Face, QX, LY + U(2.f), U(20.f), FLinearColor(1.f, 1.f, 1.f, 0.7f));
			QX += U(22.f);
			Text(FString::Printf(TEXT("x%d"), Queue.Num() - 1), QX, LY + U(2.f), U(15.f), Parchment, AlignLeft, Bold);
		}
		Meter(X, LY + U(28.f), U(240.f), U(8.f), Battle->TrainProgress(Building), GoldBright);
	}

	// which platoon its recruits join: none, or 1-6 (Ctrl+1-6 with it selected does the same)
	{
		const float CS = U(17.f), CG = U(3.f), CY2 = LY + U(41.f);
		float CX2 = X + Text(TEXT("Joins"), X, CY2 + U(1.f), U(13.f), DimInk) + U(7.f);
		const int32 Assigned = St->FeedPlatoon;
		for (int32 p = -1; p < UVLCommand::MaxPlatoons; ++p)
		{
			const FBox2D Chip(FVector2D(CX2, CY2), FVector2D(CX2 + (p < 0 ? CS * 2.f : CS), CY2 + CS));
			const FBtn CB = Button(Chip, VLId::JoinPlatoon + uint32(p + 1));
			const bool bOn = Assigned == p || (p < 0 && Assigned == INDEX_NONE);
			const FLinearColor PCol = p < 0 ? Parchment : PlatoonColor(p);
			Fill(Chip.Min.X, Chip.Min.Y, Chip.Max.X - Chip.Min.X, CS, bOn ? A(PCol, p < 0 ? 0.35f : 0.85f) : A(FLinearColor::Black, CB.bHover ? 0.55f : 0.35f));
			Outline(Chip, A(PCol, bOn || CB.bHover ? 1.f : 0.45f), FMath::Max(1.f, U(1.5f)));
			Text(p < 0 ? FString(TEXT("none")) : FString::FromInt(p + 1), (Chip.Min.X + Chip.Max.X) * 0.5f, CY2 + U(1.f), U(12.f), bOn && p >= 0 ? FLinearColor::Black : Parchment, AlignCentre, Bold, 0.f, !(bOn && p >= 0));
			if (CB.bHover)
			{
				SetTooltip(Chip, p < 0 ? TEXT("Recruits join no platoon") : FString::Printf(TEXT("Recruits join platoon %d"), p + 1),
					{ p < 0 ? FString(TEXT("They join the platoon flagged in the platoon panel, else go to the rally point, else wait in the yard.")) : FString(TEXT("Each new troop from here joins the platoon and marches to it.")),
					  TEXT("Ctrl+1-6 with this building selected sets it too.") });
			}
			if (CB.bClicked && !bOn) { Click(); Battle->SetFeedPlatoon(Building, p); }
			CX2 = Chip.Max.X + CG;
		}
	}

	// drill it to train faster: left of its recruit button
	if (bUpgradable) { DrawUpgradeButton(RightSlot(1), Building); }
	{
		const VLRules::FTroop& T = VLRules::Troop(Troop);
		const FString Why = Battle->TrainRefusal(Building);
		const bool bFood = Battle->GetStock(UVLBattle::Ctl(), EVLRes::Food) >= T.Cost.Food;
		const bool bGold = Battle->GetStock(UVLBattle::Ctl(), EVLRes::Gold) >= T.Cost.Gold;
		const bool bHoused = !Why.StartsWith(TEXT("Housing"));
		const bool bEnabled = Why.IsEmpty();
		const FBox2D R = RightSlot(0);
		// always clickable: a refused press shakes the counter that fell short (or says the housing is full)
		FBtn B = Button(R, VLId::Recruit);
		if (!bEnabled) { B.Hot *= 0.3f; }
		ButtonFrame(R, B, bEnabled);
		const float Since = float(Now - RecruitFlashTime);
		if (Since < 0.22f)
		{
			// the press answers at once: gold if it was taken, red if refused
			Fill(R.Min.X, R.Min.Y, RW, R.Max.Y - R.Min.Y, A(bRecruitAccepted ? GoldBright : Refuse, 0.45f * (1.f - Since / 0.22f)));
		}
		const float Lift = B.bHeld ? U(1.f) : 0.f;
		const float PortraitSize = U(48.f);
		Portrait(Face, R.Min.X + U(9.f), R.Min.Y + U(12.f) + Lift, PortraitSize, bEnabled ? FLinearColor::White : FLinearColor(0.45f, 0.45f, 0.5f, 0.85f));
		const float TX = R.Min.X + U(16.f) + PortraitSize;
		Text(Troop, TX, R.Min.Y + U(30.f) + Lift, U(14.f), bEnabled ? Parchment : DimInk, AlignLeft, Bold);
		const float CY = R.Min.Y + U(52.f) + Lift;
		float CostX = TX;
		if (T.Cost.Gold > 0)
		{
			// (a catapult: its gold first, smaller, so both prices fit the button)
			Icon(EVLIcon::Coin, CostX, CY + U(2.f), U(15.f));
			CostX += U(17.f) + Text(FString::FromInt(T.Cost.Gold), CostX + U(17.f), CY + U(1.f), U(14.f), bGold ? GoldBright : Refuse, AlignLeft, Bold) + U(5.f);
		}
		Icon(EVLIcon::Food, CostX, CY + U(1.f), T.Cost.Gold > 0 ? U(15.f) : U(17.f));
		Text(FString::FromInt(T.Cost.Food), CostX + (T.Cost.Gold > 0 ? U(17.f) : U(21.f)), CY + (T.Cost.Gold > 0 ? U(1.f) : 0.f), T.Cost.Gold > 0 ? U(14.f) : U(16.f), bFood ? FoodColor : Refuse, AlignLeft, Bold);
		const FString Status = !bHoused ? FString(TEXT("Housing full")) : FString::Printf(TEXT("%s in %.0f s"), bEngine ? TEXT("Built") : TEXT("Trains"), Battle->TrainSeconds(Building));
		Text(Status, R.Min.X + U(10.f), R.Max.Y - U(26.f) + Lift, U(13.f), !bHoused ? Refuse : DimInk);
		if (B.bClicked)
		{
			const int32 N = CtrlDown(PCtrl) ? VLRules::RecruitBatchLarge : (ShiftDown(PCtrl) ? VLRules::RecruitBatch : 1);
			const int32 Queued = Battle->Train(Building, N);
			RecruitFlashTime = Now;
			bRecruitAccepted = Queued > 0;
			if (Queued > 0) { Click(); }
			UE_LOG(LogSovereignRealms, Log, TEXT("hud: train %d %s at %s -> %d queued"), N, *Troop, *St->Name, Queued);
		}
		if (B.bHover)
		{
			TArray<FString> Lines;
			if (bEngine)
			{
				Lines.Add(TEXT("A siege engine: its stone breaks walls, and whole ranks standing still. Slow, fragile, helpless up close."));
				Lines.Add(FString::Printf(TEXT("%.0f damage within %.1f m of where the stone lands (x%.0f against buildings); your own troops there take %d%% of it."), T.Damage, VLRules::CatapultSplash / 100.f, T.BuildingScale,
					FMath::RoundToInt(VLRules::CatapultFriendlyShare * 100.f)));
				Lines.Add(FString::Printf(TEXT("Reach %.0f to %.0f m   ·   a stone every %.0f s   ·   it lands where the mark stood: no aim at what moves"), VLRules::CatapultMinRange / 100.f, VLRules::CatapultRange / 100.f,
					VLRules::CatapultReload + VLRules::CatapultWindUp));
				Lines.Add(FString::Printf(TEXT("Cost %d gold + %d food   ·   built in %.0f s   ·   %d housing   ·   %.0f health"), T.Cost.Gold, T.Cost.Food, Battle->TrainSeconds(Building), T.Pop, T.Health));
			}
			else
			{
			Lines.Add(bArcher ? TEXT("Light and quick, with a long reach. Weak up close.") : TEXT("Heavy infantry: holds the line and hits hard."));
			Lines.Add(FString::Printf(TEXT("Cost %d food   ·   trains in %.0f s   ·   %d housing"), T.Cost.Food, Battle->TrainSeconds(Building), T.Pop));
			}
			Lines.Add(FString::Printf(TEXT("Shift+click: %d at once   ·   Ctrl / ") VL_ALT_KEY TEXT("+click: %d"), VLRules::RecruitBatch, VLRules::RecruitBatchLarge));
			if (!bHoused) { Lines.Add(Why + TEXT(".")); }
			SetTooltip(R, Troop, Lines);
		}
	}
}

// ---------------------------------------------------------------------------- platoons

void AVLHUD::DrawPlatoonPanel()
{
	UVLCommand* Command = UVLCommand::Get(this);
	if (!Command)
	{
		return;
	}
	const int32 Num = UVLCommand::MaxPlatoons;
	// (2026-12-07) Folded (as it is until its chevron is clicked; remembered in the settings): a strip of the platoons'
	// numbers, each in its colour with its health as a tick under it; a click on a number selects that platoon. Open:
	// a row for each platoon there is (its troops, health, formation, stance, the recruits' flag, disband).
	const bool bPlatoonsCollapsed = !bPlatoonsOpen;
	const float W = U(292.f), HeaderH = U(34.f), RowH = U(56.f), EmptyH = U(26.f), Gap = U(4.f), Pad = U(8.f);

	struct FInfo { TArray<AVLKing*> Members; int32 Swords = 0, Archers = 0, Kings = 0, Others = 0, Engaged = 0; float Health = 0.f; };
	TArray<FInfo, TInlineAllocator<6>> Infos;
	int32 Formed = 0;
	float Height = HeaderH + (bPlatoonsCollapsed ? 0.f : Pad);
	for (int32 i = 0; i < Num; ++i)
	{
		FInfo& Info = Infos.AddDefaulted_GetRef();
		Command->GetPlatoon(i, Info.Members);
		for (AVLKing* M : Info.Members)
		{
			const int32 K = KindIndex(M);
			Info.Swords += K == 0;
			Info.Archers += K == 1;
			Info.Kings += K == 2;
			Info.Others += K >= 3;
			Info.Engaged += IsFighting(M) ? 1 : 0;
			Info.Health += M->GetHealthFrac();
		}
		Info.Health = Info.Members.Num() > 0 ? Info.Health / Info.Members.Num() : 0.f;
		Formed += Info.Members.Num() > 0 ? 1 : 0;
		if (!bPlatoonsCollapsed && Info.Members.Num() > 0) { Height += RowH + Gap; }
	}
	if (!bPlatoonsCollapsed && Formed < Num) { Height += EmptyH; }
	if (bPlatoonsCollapsed)
	{
		const float Cell = U(30.f), CG = U(4.f), CH = U(ChipH), ChevW = U(30.f);
		const float SW = U(8.f) + Formed * (Cell + CG) + ChevW + (Formed == 0 ? U(22.f) : 0.f);
		const FBox2D Strip(FVector2D(View.X - U(Margin) - SW, View.Y - U(Margin) - CH), FVector2D(View.X - U(Margin), View.Y - U(Margin)));
		PlatoonRect = Strip;
		Block(Strip);
		TArray<AVLKing*> Sel;
		Command->GetSelection(Sel);
		const int32 Selected = Command->PlatoonOf(Sel);
		float CX = Strip.Min.X + U(8.f);
		// (the numbers claim their clicks before the strip's own button does)
		TArray<FBtn, TInlineAllocator<6>> Cells;
		for (int32 i = 0; i < Num; ++i)
		{
			if (Infos[i].Members.Num() > 0) { Cells.Add(Button(FBox2D(FVector2D(CX + Cells.Num() * (Cell + CG), Strip.Min.Y), FVector2D(CX + Cells.Num() * (Cell + CG) + Cell, Strip.Max.Y)), VLId::Slot + i * 5)); }
		}
		const FBtn SB = Button(Strip, VLId::Fold + 2);
		Chip(Strip, SB.Hot);
		if (Formed == 0) { Icon(EVLIcon::Pop, CX, Strip.Min.Y + (CH - U(18.f)) * 0.5f, U(18.f), FLinearColor(1.f, 1.f, 1.f, 0.6f)); }
		int32 k = 0;
		for (int32 i = 0; i < Num; ++i)
		{
			const FInfo& Info = Infos[i];
			if (Info.Members.Num() == 0) { continue; }
			const FBtn& B = Cells[k++];
			const FBox2D C(FVector2D(CX, Strip.Min.Y + U(5.f)), FVector2D(CX + Cell, Strip.Max.Y - U(5.f)));
			const FLinearColor PCol = PlatoonColor(i);
			const bool bSel = Selected == i;
			RoundBox(C, U(5.f), bSel ? ActiveFill : FLinearColor(PCol.R * 0.22f, PCol.G * 0.22f, PCol.B * 0.22f, 0.85f + 0.1f * B.Hot),
				Info.Engaged > 0 ? A(Refuse, 0.65f + 0.35f * FMath::Sin(float(Now) * 8.f)) : (bSel ? GoldBright : A(PCol, 0.55f + 0.45f * B.Hot)), FMath::Max(1.f, U(1.f)));
			TextIn(FBox2D(C.Min, C.Max - FVector2D(0.f, U(4.f))), FString::FromInt(i + 1), U(15.f), PCol, AlignCentre, Bold, 0.f, false);
			Meter(C.Min.X + U(5.f), C.Max.Y - U(6.f), Cell - U(10.f), FMath::Max(2.f, U(3.f)), Info.Health, Health(Info.Health));
			if (B.bHover)
			{
				SetTooltip(C, FString::Printf(TEXT("Platoon %d   ·   %s"), i + 1, KindName(Info.Swords, Info.Archers, Info.Kings, Info.Others)), {
					FString::Printf(TEXT("%d troops  ·  %d%% health%s"), Info.Members.Num(), FMath::RoundToInt(Info.Health * 100.f), Info.Engaged > 0 ? TEXT("  ·  fighting") : TEXT("")),
					FString::Printf(TEXT("Click or press %d to select it. The chevron opens the platoons' panel."), i + 1) });
			}
			if (B.bClicked) { Click(); King->SelectPlatoon(i, true); }
			CX += Cell + CG;
		}
		Icon(EVLIcon::ChevronUp, Strip.Max.X - U(8.f) - U(18.f), Strip.Min.Y + (CH - U(18.f)) * 0.5f, U(18.f), FLinearColor(1.f, 1.f, 1.f, 0.7f + 0.3f * SB.Hot));
		if (SB.bHover && !Cells.ContainsByPredicate([](const FBtn& B) { return B.bHover; }))
		{
			SetTooltip(Strip, FString::Printf(TEXT("Platoons   ·   %d of %d"), Formed, Num), { TEXT("Click: the platoons' panel (formation, stance, recruits, disband)."), TEXT("Ctrl + 1-6 forms a platoon of the selection.") });
		}
		if (SB.bClicked) { Click(); bPlatoonsOpen = true; SaveSettings(); }
		return;
	}
	const float X = View.X - U(Margin) - W, Y = View.Y - U(Margin) - Height;
	const FBox2D Box(FVector2D(X, Y), FVector2D(X + W, Y + Height));
	PlatoonRect = Box;
	HudPanel(Box);

	// header: click to fold the panel away
	const FBox2D Header(FVector2D(X, Y), FVector2D(X + W, Y + HeaderH));
	const FBtn HB = Button(Header, VLId::PlatoonHeader);
	TextIn(FBox2D(Header.Min + FVector2D(U(14.f), U(2.f)), Header.Max), TEXT("PLATOONS"), U(15.f), FMath::Lerp(Gold, GoldBright, HB.Hot), AlignLeft, Bold, U(2.f));
	TextIn(FBox2D(Header.Min + FVector2D(U(124.f), U(2.f)), Header.Max), FString::Printf(TEXT("%d / %d"), Formed, Num), U(14.f), DimInk, AlignLeft);
	Icon(EVLIcon::ChevronDown, Header.Max.X - U(30.f), Header.Min.Y + U(9.f), U(18.f), FLinearColor(1.f, 1.f, 1.f, 0.7f + 0.3f * HB.Hot));
	if (HB.bClicked)
	{
		Click();
		bPlatoonsOpen = false;
		SaveSettings();
	}

	TArray<AVLKing*> Sel;
	Command->GetSelection(Sel);
	const int32 Selected = Command->PlatoonOf(Sel);
	float RY = Y + HeaderH;
	for (int32 i = 0; i < Num; ++i)
	{
		const FInfo& Info = Infos[i];
		const bool bExists = Info.Members.Num() > 0;
		if (!bExists)
		{
			continue;       // (no row for a platoon that is not formed: one line under the rows says how to form one)
		}
		const float H = RowH;
		const FBox2D Row(FVector2D(X + Pad, RY), FVector2D(X + W - Pad, RY + H));
		RY += H + Gap;
		const FBox2D Badge(Row.Min, FVector2D(Row.Min.X + U(26.f), Row.Max.Y));

		// the small buttons (formation, stance, the recruits' flag, disband) claim their clicks before the row itself does
		const int32 NSmall = 4;
		const uint32 SmallIds[NSmall] = { 1, 2, 3, 4 };
		const float SB = U(30.f), SG = U(3.f);
		FBox2D Small[NSmall];
		FBtn SmallB[NSmall];
		for (int32 k = 0; k < NSmall; ++k)
		{
			const float SX = Row.Max.X - U(5.f) - (NSmall - k) * SB - (NSmall - 1 - k) * SG;
			Small[k] = FBox2D(FVector2D(SX, Row.Min.Y + (H - SB) * 0.5f), FVector2D(SX + SB, Row.Min.Y + (H - SB) * 0.5f + SB));
			SmallB[k] = Button(Small[k], VLId::Slot + i * 5 + SmallIds[k]);
		}
		const FBtn RB = Button(Row, VLId::Slot + i * 5);
		const bool bSelected = Selected == i;
		RoundBox(Row, U(RadiusButton), bSelected ? ActiveFill : FMath::Lerp(A(Inset, 0.7f), ButtonHot, RB.Hot * 0.7f), bSelected ? Gold : HairlineDim, FMath::Max(1.f, U(1.f)));
		// the platoon's own colour: the badge behind its number (and its tag over the troops); engaged, the edge burns
		const FLinearColor PCol = PlatoonColor(i);
		RoundBox(FBox2D(FVector2D(Row.Min.X + U(3.f), Row.Min.Y + U(8.f)), FVector2D(Row.Min.X + U(6.f), Row.Max.Y - U(8.f))), U(2.f), Info.Engaged > 0 ? A(Refuse, 0.65f + 0.35f * FMath::Sin(float(Now) * 8.f)) : PCol);
		TextIn(FBox2D(Badge.Min + FVector2D(U(5.5f), 0.f), Badge.Max + FVector2D(U(5.5f), 0.f)), FString::FromInt(i + 1), U(20.f), PCol, AlignCentre, Black);
		if (Info.Kings > 0 || (Info.Others == 0 && (Info.Swords == 0 || Info.Archers == 0)))
		{
			Portrait(Info.Kings > 0 ? EVLPortrait::King : (Info.Swords == 0 ? EVLPortrait::Archer : EVLPortrait::Swordsman), Row.Min.X + U(31.f), Row.Min.Y + (H - U(32.f)) * 0.5f, U(32.f));
		}
		else
		{
			Icon(EVLIcon::Pop, Row.Min.X + U(32.f), Row.Min.Y + (H - U(30.f)) * 0.5f, U(30.f));
		}
		// led: a small crown over the portrait (a platoon whose leader fell has none)
		const AVLKing* RowLeader = Command->GetPlatoonLeader(i);
		if (RowLeader)
		{
			Icon(EVLIcon::Crown, Row.Min.X + U(50.f), Row.Min.Y + U(2.f), U(16.f));
		}

		const float TX = Row.Min.X + U(68.f), TW = Small[0].Min.X - TX - U(6.f);
		FString Name = KindName(Info.Swords, Info.Archers, Info.Kings, Info.Others);
		if (TextSize(Name, U(14.f), Bold).X > TW)
		{
			while (Name.Len() > 2 && TextSize(Name + TEXT("…"), U(14.f), Bold).X > TW) { Name.LeftChopInline(1); }
			Name = Name.TrimEnd() + TEXT("…");
		}
		Text(Name, TX, Row.Min.Y + U(4.f), U(14.f), Parchment, AlignLeft, Bold);
		float CX = TX;
		const float CY = Row.Min.Y + U(24.f);
		const int32 Counts[3] = { Info.Swords, Info.Archers, Info.Kings };
		const EVLIcon Icons[3] = { EVLIcon::Shield, EVLIcon::Bow, EVLIcon::Crown };
		for (int32 k = 0; k < 3; ++k)
		{
			if (k >= 2 && Counts[k] == 0) { continue; }
			Icon(Icons[k], CX, CY, U(16.f));
			CX += U(18.f) + Text(FString::FromInt(Counts[k]), CX + U(18.f), CY - U(1.f), U(14.f), Parchment) + U(7.f);
		}
		if (Info.Engaged > 0) { Icon(EVLIcon::Swords, CX, CY, U(16.f), FLinearColor(1.f, 1.f, 1.f, 0.65f + 0.35f * FMath::Sin(float(Now) * 8.f))); }
		Meter(TX, Row.Max.Y - U(9.f), TW - U(4.f), U(4.f), Info.Health, Health(Info.Health));

		const EVLFormation Shape = Command->PlatoonFormation(i);
		const EVLStance Stance = Command->PlatoonStance(i);
		ButtonFrame(Small[0], SmallB[0], true, PickKind == EPick::PlatoonFormation && PickPlatoon == i);
		Icon(FormationIcon(Shape), Small[0].Min.X + U(5.f), Small[0].Min.Y + U(5.f), SB - U(10.f), FLinearColor(1.f, 1.f, 1.f, Shape != EVLFormation::Loose ? 1.f : 0.55f));
		if (Shape == EVLFormation::Smart)
		{
			Icon(EVLIcon::Crown, Small[0].Min.X + SB * 0.5f - U(6.f), Small[0].Min.Y + U(1.f), U(12.f));
		}
		ButtonFrame(Small[1], SmallB[1], true, PickKind == EPick::PlatoonStance && PickPlatoon == i);
		Icon(StanceIcon(Stance), Small[1].Min.X + U(5.f), Small[1].Min.Y + U(5.f), SB - U(10.f));
		// the recruits' flag: new troops from every barracks and range join this platoon (one platoon at a time)
		const bool bRecruits = Command->GetRallyPlatoon() == i;
		const bool bFull = bRecruits && Info.Members.Num() >= UVLCommand::RallyPlatoonCap;
		ButtonFrame(Small[2], SmallB[2], true, bRecruits);
		Icon(EVLIcon::RecruitFlag, Small[2].Min.X + U(5.f), Small[2].Min.Y + U(5.f), SB - U(10.f), FLinearColor(1.f, 1.f, 1.f, bRecruits ? 1.f : 0.4f));
		if (SmallB[2].bHover)
		{
			SetTooltip(Small[2], bRecruits ? (bFull ? TEXT("Recruits join here (full)") : TEXT("Recruits join here")) : TEXT("Recruits do not join"),
				{ TEXT("New troops from your barracks and ranges join this platoon and march to it."),
				  FString::Printf(TEXT("One platoon at a time; up to %d troops (then they wait in the yard)."), UVLCommand::RallyPlatoonCap),
				  TEXT("A building's own Joins choice comes first. Click again to clear.") });
		}
		if (SmallB[2].bClicked) { Click(); Command->SetRallyPlatoon(bRecruits ? INDEX_NONE : i); }
		ButtonFrame(Small[3], SmallB[3], true);
		Icon(EVLIcon::Disband, Small[3].Min.X + U(5.f), Small[3].Min.Y + U(5.f), SB - U(10.f));
		if (SmallB[3].bHover) { SetTooltip(Small[3], TEXT("Disband"), { TEXT("Break up the platoon (the troops stay)."), TEXT("A platoon whose troops all fall disbands itself.") }); }
		if (SmallB[3].bClicked) { Click(); Command->DisbandPlatoon(i); continue; }
		if (SmallB[0].bHover) { SetTooltip(Small[0], FString::Printf(TEXT("Formation: %s"), UVLCommand::FormationName(Shape)), { TEXT("Click: the list of shapes, to pick one; the platoon forms up in it now. Right click (or F with it selected): the next."), TEXT("Smart: King David / Jonathan lead at the front, swordsmen, then archers, the Spy on the flanks.") }); }
		if (SmallB[1].bHover) { SetTooltip(Small[1], FString::Printf(TEXT("Stance: %s"), UVLCommand::StanceName(Stance)), { TEXT("Click: the list of stances, to pick one. Right click (or G with it selected): the next.") }); }
		// (2026-12-11: a click opens the state list over the panel, a right click steps to the next: VLHUD.h, EPick)
		if (SmallB[0].bRightClicked) { Click(); ClosePicker(); Command->CyclePlatoonFormation(i); }
		if (SmallB[1].bRightClicked) { Click(); ClosePicker(); Command->CyclePlatoonStance(i); }
		PickAnchor(EPick::PlatoonFormation, i, Small[0], Box.Min.Y - U(6.f), U(8.f), View.X - U(8.f), SmallB[0].bClicked);
		PickAnchor(EPick::PlatoonStance, i, Small[1], Box.Min.Y - U(6.f), U(8.f), View.X - U(8.f), SmallB[1].bClicked);
		if (SmallB[0].bClicked || SmallB[1].bClicked) { Click(); }
		if (RB.bClicked && AltHeld() && Sel.Num() > 0 && Selected != i)
		{
			// Option + click on a platoon's row: the selection guards that platoon (keeps by it, fights what comes at it)
			TArray<AVLKing*> Guards = Sel;
			if (King->IsHeroMode()) { Guards.Remove(King); }
			const int32 N = Command->OrderGuardPlatoon(Guards, i);
			Click(N == 0);
			if (UVLBattle* Battle = UVLBattle::Get(this))
			{
				Battle->PushAlert(N > 0 ? FString::Printf(TEXT("%d guard platoon %d"), N, i + 1) : FString(TEXT("Nobody of the selection can guard that platoon")));
			}
			if (N > 0) { AVLGameMode::PlayOrderSound(this); }
		}
		else if (RB.bClicked)
		{
			// a click selects it and brings the camera
			const bool bDouble = LastSlotClicked == i && Now - LastSlotClickTime < 0.35;
			LastSlotClicked = i;
			LastSlotClickTime = Now;
			King->SelectPlatoon(i, true);   // the camera goes to it on every click (the owner, 2026-12-01; it was: bDouble)
		}
		if (RB.bHover && !SmallB[0].bHover && !SmallB[1].bHover && !SmallB[2].bHover && !SmallB[3].bHover)
		{
			SetTooltip(Row, KindName(Info.Swords, Info.Archers, Info.Kings, Info.Others), { FString::Printf(TEXT("%d troops  ·  %d%% health  ·  %s  ·  %s"), Info.Members.Num(), FMath::RoundToInt(Info.Health * 100.f),
				UVLCommand::FormationName(Shape), UVLCommand::StanceName(Stance)),
				RowLeader ? FString::Printf(TEXT("Led by %s: the formation forms up on it"), RowLeader == King ? TEXT("you") : *RowLeader->GetDisplayName())
					: FString(TEXT("No leader: take control of a member, or have the others follow one (right-click it)")),
				FString::Printf(TEXT("Click or press %d to select; twice to go there. ") VL_ALT_KEY TEXT(" + click: the selection guards it."), i + 1) });
		}
	}
	if (Formed < Num)
	{
		TextIn(FBox2D(FVector2D(X, RY), FVector2D(X + W, RY + EmptyH - U(4.f))), Formed == 0 ? TEXT("Ctrl + 1-6: a platoon of the selection") : TEXT("Ctrl + 1-6: one more of the selection"), U(13.f), A(DimInk, 0.85f), AlignCentre);
	}
}

// ---------------------------------------------------------------------------- this game's own: the hero view

void AVLHUD::DrawHeroBits()
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	const bool bHero = King->IsHeroMode();
	// the crosshair of the mouse-look hero view
	if (King->IsMouseLooking())
	{
		const float CX = View.X * 0.5f, CY = View.Y * King->CrosshairY();
		const FLinearColor Cross(1.f, 0.97f, 0.88f, 0.85f);
		const float L = U(7.f), G = U(4.f), T = FMath::Max(1.f, U(2.f));
		if (King->IsFirstPersonView())
		{
			// first person (V): a small thin cross with an open middle (the owner's mock-up, 2026-12-07), a dark rim
			// round each tick so it reads on the sky and on snow
			const float FL = FMath::Max(3.f, FMath::RoundToFloat(U(6.f))), FG = FMath::Max(2.f, FMath::RoundToFloat(U(5.f))), FT = FMath::Max(1.f, FMath::RoundToFloat(U(1.5f)));
			const float PX = FMath::RoundToFloat(CX), PY = FMath::RoundToFloat(CY), HT = FMath::FloorToFloat(FT * 0.5f);
			const FLinearColor Rim(0.f, 0.f, 0.f, 0.40f);
			const float Ticks[4][4] = { { PX - FG - FL, PY - HT, FL, FT }, { PX + FG, PY - HT, FL, FT }, { PX - HT, PY - FG - FL, FT, FL }, { PX - HT, PY + FG, FT, FL } };
			for (const float* K : Ticks) { Fill(K[0] - 1.f, K[1] - 1.f, K[2] + 2.f, K[3] + 2.f, Rim); }
			for (const float* K : Ticks) { Fill(K[0], K[1], K[2], K[3], Cross); }
		}
		else
		{
			Fill(CX - G - L, CY - T * 0.5f, L, T, Cross);
			Fill(CX + G, CY - T * 0.5f, L, T, Cross);
			Fill(CX - T * 0.5f, CY - G - L, T, L, Cross);
			Fill(CX - T * 0.5f, CY + G, T, L, Cross);
		}
		// The bow's draw, just under the crosshair, while the played archer draws (UVLArcherCombat::GetDrawState): a bar
		// that fills from the button going down to the bow fully drawn. Until then letting go only queues the shot (she
		// finishes the draw first): the bar is white as it fills. Once it is full it turns green, with a tick under it: let go, and the
		// arrow leaves at once. A locked draw (a left click while drawing) shows as the full bar with a paler frame.
		// The sword's swing (King David, a swordsman played; AVLKing::GetSwingCooldown) shows in the same bar: it fills
		// over the swing up to the moment the next click swings at once, then turns green with the tick (a click before
		// then is not lost: it queues the next cut of the combo).
		const UVLArcherCombat* Bow = bHero && !King->IsDead() ? UVLArcherCombat::For(King, false) : nullptr;
		{
			float Drawn = 0.f;
			bool bReady = false;
			if (Bow ? Bow->GetDrawState(Drawn, bReady) : (bHero && King->GetSwingCooldown(Drawn, bReady)))
			{
				const float BW = U(64.f), BH = FMath::Max(3.f, U(5.f)), BX = FMath::RoundToFloat(CX - BW * 0.5f), BY = CY + G + L + U(8.f);
				const float Pulse = bReady ? 0.5f + 0.5f * FMath::Sin(float(GetWorld()->GetRealTimeSeconds()) * 9.f) : 0.f;
				const FLinearColor Ready = FMath::Lerp(Good, FLinearColor(0.62f, 1.f, 0.55f, 1.f), Pulse);
				const FLinearColor Frame = bReady ? (Bow && Bow->IsDrawLocked() ? Parchment : Good) : FLinearColor(DimInk.R, DimInk.G, DimInk.B, 0.9f);
				Fill(BX - 1.f, BY - 1.f, BW + 2.f, BH + 2.f, FLinearColor(0.f, 0.f, 0.f, 0.55f));
				Fill(BX, BY, FMath::RoundToFloat(BW * Drawn), BH, bReady ? Ready : FLinearColor(1.f, 1.f, 1.f, 0.92f));
				Outline(FBox2D(FVector2D(BX - 1.f, BY - 1.f), FVector2D(BX + BW + 1.f, BY + BH + 1.f)), Frame, 1.f);
				// the mark at the full draw: a notch at the bar's end, dim until the fill reaches it; then a tick under the bar
				Fill(BX + BW - T, BY - U(3.f), T, BH + U(6.f), bReady ? Ready : FLinearColor(1.f, 1.f, 1.f, 0.6f));
				if (bReady)
				{
					const float S = FMath::Max(2.f, U(2.f)), TY = BY + BH + U(5.f);
					for (int32 i = 0; i < 3; ++i)       // the short stroke down ...
					{
						Fill(CX - S * (4.f - i), TY + S * i, S, S, Ready);
					}
					for (int32 i = 0; i < 5; ++i)       // ... and the long one up
					{
						Fill(CX - S * (1.f - i), TY + S * (3.f - i), S, S, Ready);
					}
				}
			}
		}
		// (no hint over a foe out of command mode: text at the crosshair only in command mode, the owner 2026-12-02)
	}
	// command mode (R): a banner at the top that says so and how the mouse commands, and under the crosshair what a
	// click there does
	if (bHero && King->IsCommandMode() && !King->IsDead())
	{
		const UVLCommand* CmdC = UVLCommand::Get(this);
		TArray<AVLKing*> Sel;
		if (CmdC) { CmdC->GetSelection(Sel); }
		Sel.Remove(King);
		TArray<AVLKing*> Army;
		int32 Whose = 0;        // (0 the King's guard; Jonathan's: 1 his platoon, 2 his followers)
		if (Sel.Num() == 0) { King->GetKingsGuard(Army, &Whose); }
		{
			const FString Title = TEXT("COMMAND MODE");
			FString SubLine = Sel.Num() > 0
				? FString::Printf(TEXT("%d selected  ·  Right click: attack / move  ·  Shift + right click: queue  ·  Left click on a troop: select (Shift adds)  ·  R: off"), Sel.Num())
				: (Army.Num() > 0 ? FString::Printf(TEXT("%s: %d  ·  Right click: attack / move  ·  Left click a troop to select it instead (Shift adds)  ·  R: off"),
					Whose == 1 ? TEXT("Your platoon") : (Whose == 2 ? TEXT("Following you") : (King->IsJonathan() ? TEXT("King's guard (David's)") : TEXT("King's guard"))), Army.Num())
					: FString(King->IsJonathan() ? TEXT("No troops of yours: select troops (left click a troop, Shift adds)  ·  R: off") : TEXT("No guard: select troops (left click a troop, Shift adds)  ·  R: off")));
			if (const AVLTroopShip* SelShip = Sel.Num() == 0 ? AVLTroopShip::Selected(King) : nullptr)
			{
				// (2026-12-03) a ship of his is the selection (a left click on it): its own orders
				SubLine = Cast<AVLGalleon>(SelShip)
					? FString::Printf(TEXT("%s selected  ·  Right click a foe's ship, building or troops: fire on it  ·  the water: sail  ·  Left click a troop: select it instead  ·  R: off"), SelShip->KindName())
					: FString::Printf(TEXT("%s selected  ·  Right click: sail there (Shift: queue)  ·  Left click a troop: select it instead  ·  R: off"), SelShip->KindName());
			}
			if (CmdC && CmdC->IsPatrolDrafting())
			{
				TArray<AVLKing*> Who;
				CmdC->GetPatrolDraftUnits(Who);
				SubLine = FString::Printf(TEXT("PATROL for %d  ·  Left click: drop point %d at the crosshair  ·  Enter: start  ·  Right click / Esc: cancel"), Who.Num(), CmdC->GetPatrolDraft().Num() + 1);
			}
			// (2026-12-07: the sign is a small pulsing chip; its long line of how the mouse commands is on the open hero
			// card, and the keys that matter are under the health bar: VLHUDHero.cpp)
			DrawCommandSign(SubLine);
		}
		// (at the crosshair: the mouse still looks round in command mode; the pointer with C's postcard)
		float MX = View.X * 0.5f, MY = View.Y * King->CrosshairY();
		AActor* Hit = nullptr;
		FVector Ground;
		FVector2D PickAtPt;      // (2026-12-03: the hint where the pick looks, also vl.HeroAim's point for the tests' shots)
		const bool bPickPt = PCtrl && King->GetHeroCrossPoint(PCtrl, PickAtPt);
		if (bPickPt)
		{
			MX = float(PickAtPt.X);
			MY = float(PickAtPt.Y);
		}
		if (PCtrl && (bPickPt || King->IsMouseLooking() || PCtrl->GetMousePosition(MX, MY)) && King->HeroPick(PCtrl, Hit, Ground) && Hit)
		{
			const bool bShiftDown = PCtrl->IsInputKeyDown(EKeys::LeftShift) || PCtrl->IsInputKeyDown(EKeys::RightShift);
			const AVLKing* HitUnit = Cast<AVLKing>(Hit);
			FString Hint;
			FLinearColor HintCol = GoldBright;
			FString Name = HitUnit ? HitUnit->GetDisplayName() : FString();
			if (!HitUnit && Battle)
			{
				if (const FVLBuildingState* St = Battle->FindBuilding(Hit))
				{
					Name = VLRules::Name(St->Kind);
				}
			}
			// (2026-12-03) ships: a galleon of his selected fires on a foe's thing; one of his own ships is selected with a click
			const AVLTroopShip* HitShip = Cast<AVLTroopShip>(Hit);
			if (HitShip)
			{
				Name = HitShip->KindName();
			}
			const AVLTroopShip* SelShip = Sel.Num() == 0 ? AVLTroopShip::Selected(King) : nullptr;
			const AVLGalleon* SelGalleon = Cast<AVLGalleon>(SelShip);
			if (HitShip && HitShip->GetTeam() == King->Team)
			{
				Hint = HitShip == SelShip ? Name + TEXT(" (selected)") : Sel.Num() > 0 ? TEXT("Right click: board the ") + Name : TEXT("Click: select the ") + Name;
			}
			else if (SelShip && Battle && Battle->IsHostile(Hit, King->Team) && !Name.IsEmpty())
			{
				Hint = SelGalleon && SelGalleon->CanMark(Hit) ? TEXT("Right click: the ") + FString(SelGalleon->KindName()) + TEXT(" fires on the ") + Name
					: FString::Printf(TEXT("The %s has no guns  ·  Right click: sail there"), SelShip->KindName());
				HintCol = SelGalleon ? Refuse : Parchment;
			}
			else if (HitUnit && HitUnit->Team == King->Team && HitUnit->IsAlive())
			{
				const bool bIn = CmdC && CmdC->IsSelected(HitUnit);
				Hint = bShiftDown ? (bIn ? TEXT("Shift + click: take ") + Name + TEXT(" out") : TEXT("Shift + click: add ") + Name)
					: (bIn ? Name + TEXT(" (selected)  ·  click twice: play it") : TEXT("Click: select ") + Name);
			}
			else if (Battle && Battle->IsHostile(Hit, King->Team) && !Name.IsEmpty())
			{
				const FString Who = Sel.Num() > 0 ? FString() : FString::Printf(TEXT(" (%s: %d)"), Whose == 1 ? TEXT("your platoon") : (Whose == 2 ? TEXT("following you") : (King->IsJonathan() ? TEXT("king's guard (David's)") : TEXT("king's guard"))), Army.Num());
				Hint = Sel.Num() == 0 && Army.Num() == 0 ? FString(TEXT("No guard: select troops")) : bShiftDown ? TEXT("Shift + right click: then attack ") + Name + Who : TEXT("Right click: attack ") + Name + Who + TEXT("  ·  Shift: queue it");
				HintCol = Refuse;
			}
			if (!Hint.IsEmpty())
			{
				const float HS = U(13.f);
				const FVector2D TSz = TextSize(Hint, HS);
				const float HX = King->IsMouseLooking() ? MX - TSz.X * 0.5f - U(8.f) : FMath::Min(MX + U(18.f), View.X - TSz.X - U(24.f)), HY = MY + U(King->IsMouseLooking() ? 34.f : 22.f);
				const FBox2D HB(FVector2D(HX, HY), FVector2D(HX + TSz.X + U(16.f), HY + TSz.Y + U(6.f)));
				Panel(HB, false, 0.75f);
				TextIn(HB, Hint, HS, HintCol, AlignCentre);
			}
		}
	}
	// the mode box, top left: which view, the unit in focus (its portrait, name and health) and who is played. The unit
	// in focus is the first of the selection (in the hero view: the first besides the unit played), else a unit
	// looked at (an enemy's), else the unit played: King David when nothing is selected or he is.
	{
		const UVLCommand* Command = UVLCommand::Get(this);
		TArray<AVLKing*> Sel;
		if (Command)
		{
			Command->GetSelection(Sel);
		}
		Sel.RemoveAll([this, bHero](const AVLKing* U2) { return !U2 || U2->IsDead() || (bHero && U2 == King); });
		AVLKing* Focus = Sel.Num() > 0 ? Sel[0] : nullptr;
		if (!Focus && !bHero)
		{
			if (AVLKing* One = Cast<AVLKing>(King->GetSelected()); One && One != King && One->IsAlive())
			{
				Focus = One;
			}
		}
		const bool bFocusSelected = Focus != nullptr;
		if (!Focus)
		{
			Focus = King;
		}
		const bool bFocusEnemy = Battle && Focus->Team != King->Team;
		ModeBoxUnit = Focus->GetDisplayName() + (bFocusSelected ? FString::Printf(TEXT(" (selected, %d in all)"), FMath::Max(1, Sel.Num())) : FString(TEXT(" (played)")));

		FString Info;
		FLinearColor InfoCol = Parchment;
		if (King->IsDead())
		{
			Info = (Battle && !Battle->GetCastle(King->Team) && Battle->IsBattle()) ? FString(TEXT("King David has fallen, and his castle with him"))
				: FString::Printf(TEXT("King David has fallen: he rises again in %.0f s"), FMath::Max(0.f, VLRules::KingRespawnSeconds - King->DeadFor()));
			InfoCol = Refuse;
		}
		else if (bHero)
		{
			// (only King David draws and sheathes a sword: a swordsman always holds his, a builder carries a hammer)
			Info = TEXT("Playing ") + King->GetDisplayName() + ((!King->IsTroop() && King->IsArmed()) ? TEXT("  ·  sword drawn") : TEXT(""));
		}
		else
		{
			Info = FString::Printf(TEXT("Tab: back to %s"), *King->GetDisplayName());
		}
		// the hero view: whom he commands from here (the crosshair picks), and how
		FString Commanding;
		if (bHero && !King->IsDead() && King->IsHero())     // (only the heroes command: 2026-12-07)
		{
			const int32 P = Command ? Command->PlatoonIndexOf(King) : INDEX_NONE;
			const bool bLeads = P != INDEX_NONE && Command->GetPlatoonLeader(P) == King;
			bool bFollowers = false;
			TArray<AVLKing*> Commanded;
			King->HeroCommanded(Commanded, &bFollowers);
			// (2026-11-26, the owner's call: command mode changes only the title, HERO  ·  COMMAND; the card keeps its size
			// and has no line of its own for it. The card is laid out for the line it has outside command mode.)
			Commanding = Sel.Num() > 0
				? FString::Printf(TEXT("Commanding %d  ·  right click: attack / move  ·  R: command mode  ·  C: follow me  ·  Esc: let go"), Sel.Num())
				: (bFollowers ? FString::Printf(TEXT("%d follow you  ·  R: command mode  ·  C: stop them"), Commanded.Num())
				: (Commanded.Num() > 0 ? FString::Printf(TEXT("Your platoon (%d)  ·  R: command mode  ·  C: follow me"), Commanded.Num())
				: FString(TEXT("R: command mode, to select troops with the mouse and order them (or 1-6)"))));
			if (Sel.Num() == 0 && Commanded.Num() == 0 && King->IsJonathan())
			{
				// (2026-12-07) Jonathan with no platoon or followers of his own: the King's guard is the King's, but with
				// the King fallen it is Jonathan's to command (R) and call (C)
				TArray<AVLKing*> Guard;
				King->GetKingsGuard(Guard);
				Commanding = Guard.Num() > 0 ? FString::Printf(TEXT("King's guard (David's) (%d)  ·  R: command mode  ·  C: follow me"), Guard.Num())
					: FString(TEXT("R: command mode, to select troops and order them  ·  Ctrl+1-6: a platoon of yours"));
			}
			else if (Sel.Num() == 0 && King->IsJonathan() && Command && Command->GetFallenKingPlatoon() != INDEX_NONE)
			{
				// (with King David fallen C calls his guard behind Jonathan as well as his own)
				TArray<AVLKing*> Would;
				King->GetFollowMeUnits(Would);
				if (Would.Num() > Commanded.Num())
				{
					Commanding += TEXT("  ·  C: the King's guard (David's) too");
				}
			}
			if (bLeads)
			{
				Commanding = FString::Printf(TEXT("Leader of platoon %d  ·  "), P + 1) + Commanding;
			}
		}
		// (2026-12-07: a chip that says which view and who; a click opens the card with whom he commands and how; the
		// other hero's chip under it: VLHUDHero.cpp. The played unit's health is the bottom bar's alone.)
		DrawHeroCard(Focus, bFocusSelected, bFocusEnemy, Sel.Num(), Info, InfoCol, Commanding);
	}
	// the hero view's bottom (2026-12-07, VLHUDHero.cpp): the played unit's health, two or three keys under it, Follow me,
	// Tab / Esc. (The line of every control that was drawn here is gone, in first person and out of it: the ? button
	// lists them.)
	if (bHero)
	{
		DrawHeroBottom();
	}
}
