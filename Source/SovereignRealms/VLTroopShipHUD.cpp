// The troop ship in the interface (AVLHUD::DrawShipPanel; its hull bar, AVLHUD::DrawShipHealthBars): a plate over each of the player's ships that says who is
// aboard, the dock button over a berth in its reach, a selected ship's course (the troops' dashed lines: blue for a
// course and its queued points, orange for a patrol's loop), and the selection panel of a selected ship with its
// Dock and Unload buttons. The ship itself: VLTroopShip.*.
#include "VLHUD.h"

#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLCommand.h"
#include "VLDock.h"
#include "VLFog.h"
#include "VLGameMode.h"
#include "VLHUDStyle.h"
#include "VLKing.h"
#include "VLGalleon.h"
#include "VLTroopShip.h"
#include "VLTroopShipDeck.inl"

#include "GameFramework/PlayerController.h"

void AVLHUD::DrawShipHealthBars()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VL_Hud_DrawShipHealthBars);
	using namespace VLStyle;
	DrawHarbourBuildBars();         // (the harbours building ships: a bar over each hut)
	const UVLFleet* Fleet = UVLFleet::Get(this);
	if (!Fleet || !King || Fleet->GetShips().Num() == 0)
	{
		return;
	}
	// the hull's health bar over each ship (as a building's: its frame red for the enemy's), while it is damaged,
	// selected or lately hit; an enemy's only out of the fog of war. In both views (it was drawn with the overview's
	// selection panel, so the hero view never showed it), on the joining game too (Health replicates; OnRep_Health
	// stamps the hit's time). Its plate of who is aboard (DrawShipPanel) sits under it.
	const AVLTroopShip* Sel = Cast<AVLTroopShip>(King->GetSelected());
	TArray<AVLTroopShip*> Group;
	AVLTroopShip::GetSelectedShips(this, Group);       // (several selected: each shows its bar)
	const double WorldNow = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	const float Bd = FMath::Max(1.f, U(1.f));
	for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
	{
		const AVLTroopShip* Ship = S.Get();
		if (!Ship || Ship->IsSunk() || Ship->IsHidden())
		{
			continue;
		}
		const bool bEnemy = Ship->GetTeam() != UVLBattle::Mine();
		const float Frac = Ship->GetHealthFrac();
		const bool bShow = Frac < 1.f || Ship == Sel || Group.Contains(Ship) || (WorldNow - Ship->GetLastHitTime()) < HealthBarLinger;
		if (!bShow || (bEnemy && UVLFog::HidesActor(Ship)))
		{
			continue;
		}
		const FVector P = Project(Ship->GetActorLocation() + FVector(0.f, 0.f, Ship->Plan().RailZ + 420.f));
		if (P.Z <= 0.f)
		{
			continue;
		}
		const float W = U(110.f), H = U(8.f);
		const float BX = FMath::RoundToFloat(P.X - W * 0.5f), BY = FMath::RoundToFloat(P.Y - U(26.f) - H);
		Rect(BX - Bd, BY - Bd, W + 2.f * Bd, H + 2.f * Bd, bEnemy ? FLinearColor(0.30f, 0.03f, 0.02f, 0.92f) : FLinearColor(0.02f, 0.03f, 0.07f, 0.92f));
		Rect(BX, BY, W, H, FLinearColor(0.10f, 0.10f, 0.11f, 0.9f));
		Rect(BX, BY, FMath::RoundToFloat(W * Frac), H, Health(Frac));
		Rect(BX, BY, FMath::RoundToFloat(W * Frac), FMath::Max(1.f, FMath::RoundToFloat(H * 0.3f)), FLinearColor(1.f, 1.f, 1.f, 0.25f));
	}
}

void AVLHUD::DrawShipGroup(float X, float Bottom, float Room, const TArray<AVLTroopShip*>& Ships)
{
	using namespace VLStyle;
	if (Ships.Num() == 0 || !King || !PCtrl)
	{
		return;
	}
	// the panel of one ship's size: the title (how many, what they carry), a card a ship (six at most), Dismiss for all
	const bool bOwnPanel = !Ships.ContainsByPredicate([](const AVLTroopShip* S) { return S->GetTeam() != UVLBattle::Mine(); });
	const float DismissW = 82.f;
	const float DesignW = 760.f + (bOwnPanel ? DismissW : 0.f);
	const FFit Fit(*this, Room / FMath::Max(U(DesignW), 1.f));
	const FBox2D Box(FVector2D(X, Bottom - U(152.f)), FVector2D(X + FMath::Min(U(DesignW), FMath::Max(Room, 1.f)), Bottom));
	HudPanel(Box);
	const float TX = Box.Min.X + U(18.f), TY = Box.Min.Y + U(12.f);
	int32 Aboard = 0, Cap = 0, Galleons = 0;
	for (const AVLTroopShip* S : Ships)
	{
		Aboard += S->NumLostIfDismissed();
		Cap += S->GetCapacity();
		Galleons += Cast<AVLGalleon>(S) ? 1 : 0;
	}
	Icon(EVLIcon::Shield, TX, TY, U(42.f));
	const FString Title = FString::Printf(TEXT("%d Ships"), Ships.Num());
	Text(Title, TX + U(52.f), TY - U(2.f), U(22.f), GoldBright, AlignLeft, Bold);
	Text(FString::Printf(TEXT("%d aboard of %d places"), Aboard, Cap), TX + U(52.f) + TextSize(Title, U(22.f), Bold).X + U(22.f), TY + U(3.f), U(14.f), Parchment, AlignLeft, Bold);
	Text(Galleons > 0 ? TEXT("Right click the water: they sail there, spread out.  A foe: the galleons fire on it.") : TEXT("Right click the water: they sail there, spread out (Shift: more points).  P: patrol."),
		TX + U(52.f), TY + U(25.f), U(13.f), DimInk);

	// Dismiss, on the right: all of them, one warning with everyone aboard (AVLTroopShip::DismissCommand)
	float RightX = Box.Max.X - U(16.f);
	if (bOwnPanel)
	{
		const float KW = U(DismissW - 10.f);
		const FBox2D KR(FVector2D(RightX - KW, Box.Min.Y + U(16.f)), FVector2D(RightX, Box.Max.Y - U(16.f)));
		RightX = KR.Min.X - U(10.f);
		const bool bKing = Ships.ContainsByPredicate([](const AVLTroopShip* S) { return S->HasKingAboard(); });
		const bool bAsked = AVLTroopShip::IsDismissAsked(Ships[0]);
		const FBtn KB = Button(KR, VLId::ShipDismiss, !bKing);
		ButtonFrame(KR, KB, !bKing, bAsked);
		const float KL = KB.bHeld ? U(1.f) : 0.f;
		const float KC = (KR.Min.X + KR.Max.X) * 0.5f;
		Icon(EVLIcon::Cancel, KC - U(17.f), KR.Min.Y + U(18.f) + KL, U(34.f), bKing ? FLinearColor(0.45f, 0.45f, 0.5f, 0.85f) : FLinearColor::White);
		Text(bAsked ? TEXT("Sure?") : TEXT("Dismiss"), KC, KR.Min.Y + U(64.f) + KL, U(14.f), bKing ? DimInk : (bAsked ? GoldBright : Parchment), AlignCentre, Bold);
		Text(TEXT("K"), KC, KR.Max.Y - U(26.f) + KL, U(12.f), DimInk, AlignCentre, Bold);
		if (KB.bHover)
		{
			TArray<FString> Lines;
			if (bKing)
			{
				Lines.Add(TEXT("King David is aboard one of them: put him ashore first. He cannot be dismissed."));
			}
			Lines.Add(FString::Printf(TEXT("Send all %d ships away for good: they sink where they lie. No refund."), Ships.Num()));
			Lines.Add(Aboard > 0 ? FString::Printf(TEXT("The %d aboard go down with them: a warning asks first. Unload them first to keep them."), Aboard)
				: FString(TEXT("Nobody is aboard: click (or K) again to confirm.")));
			SetTooltip(KR, TEXT("Dismiss the ships   [K]"), Lines);
		}
		if (KB.bClicked && !bKing)
		{
			Click();
			AVLTroopShip::DismissCommand(this);
		}
	}

	// a card a ship: its kind, its hull, who is aboard. A click: that one alone (its own panel); Shift + click: let go
	// (IDs VLId::ShipCancel + 4 .. + 9, free up to VLId::Fold)
	const int32 NC = FMath::Min(Ships.Num(), 6);
	const float Gap = U(8.f);
	const float CardY = Box.Min.Y + U(62.f), CardH = Box.Max.Y - U(14.f) - CardY;
	const float CardW = FMath::Min(U(150.f), (RightX - U(6.f) - TX - Gap * (NC - 1)) / FMath::Max(NC, 1));
	const bool bShift = PCtrl->IsInputKeyDown(EKeys::LeftShift) || PCtrl->IsInputKeyDown(EKeys::RightShift);
	for (int32 i = 0; i < NC; ++i)
	{
		AVLTroopShip* Ship = Ships[i];
		const float CX = TX + i * (CardW + Gap);
		const FBox2D C(FVector2D(CX, CardY), FVector2D(CX + CardW, CardY + CardH));
		const FBtn B = Button(C, VLId::ShipCancel + 4 + i, true);
		ButtonFrame(C, B, true, false);
		const float Frac = Ship->GetHealthFrac();
		TArray<AVLKing*> In;
		Ship->GetAboard(In);
		TextIn(FBox2D(C.Min + FVector2D(U(10.f), U(4.f)), FVector2D(C.Max.X - U(6.f), C.Min.Y + U(24.f))), Ship->KindName(), U(14.f), Parchment, AlignLeft, Bold);
		Meter(C.Min.X + U(10.f), C.Min.Y + U(30.f), CardW - U(20.f), U(7.f), Frac, Health(Frac));
		Icon(EVLIcon::Shield, C.Min.X + U(10.f), C.Max.Y - U(25.f), U(15.f));
		Text(FString::Printf(TEXT("%d / %d"), In.Num(), Ship->GetCapacity()), C.Min.X + U(30.f), C.Max.Y - U(26.f), U(14.f), In.Num() > 0 ? GoldBright : DimInk, AlignLeft, Bold);
		if (B.bHover)
		{
			SetTooltip(C, Ship->KindName(), { FString::Printf(TEXT("Hull %d / %d.  %d of %d aboard."), FMath::CeilToInt(Ship->GetHealth()), FMath::RoundToInt(Ship->GetMaxHealth()), In.Num(), Ship->GetCapacity()),
				Ship->DescribeState(), TEXT("Click: this ship alone (its Unload, Dock).  Shift + click: let it go.") });
		}
		if (B.bClicked)
		{
			Click();
			if (bShift)
			{
				AVLTroopShip::ClickShip(King, Ship, true);
			}
			else
			{
				AVLTroopShip::SelectShips(King, { Ship });
			}
		}
	}
	if (Ships.Num() > NC)
	{
		Text(FString::Printf(TEXT("+%d"), Ships.Num() - NC), TX + NC * (CardW + Gap), CardY + CardH * 0.5f - U(8.f), U(16.f), Parchment, AlignLeft, Bold);
	}
}

void AVLHUD::DrawShipUnloadPick()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VL_Hud_DrawShipUnloadPick);
	UVLCommand* Command = UVLCommand::Get(this);
	if (!Command || Command->GetArmed() != EVLArm::Unload || !PCtrl)
	{
		return;
	}
	// the pick ends with its ship: deselected, no longer landed (it sails, it sank), nobody left aboard, or the
	// player gone to the hero view
	const AVLTroopShip* Ship = AVLTroopShip::Selected(this);
	if (!Ship || !Ship->IsAfloat() || !Ship->IsLanded() || Ship->IsSailing() || Ship->NumAboard() == 0 || !King || King->IsHeroMode())
	{
		Command->Arm(EVLArm::None);
		PCtrl->CurrentMouseCursor = EMouseCursor::Default;
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: unload pick: let go (the ship is no longer selected, landed or afloat)"));
		return;
	}
	float MX = 0.f, MY = 0.f;
	if (King->IsMouseLooking() || !PCtrl->GetMousePosition(MX, MY))
	{
		return;
	}
	FVector Ground;
	const bool bValid = AVLTroopShip::UnloadPickAt(King, PCtrl, FVector2D(MX, MY), Ground);
	PCtrl->CurrentMouseCursor = EMouseCursor::None;        // (the system pointer gives way to the Unload pointer)
	DrawUnloadCursor(Mouse, bValid);
}

bool AVLHUD::DrawShipPanel(float X, float Bottom, float Room)
{
	using namespace VLStyle;        // (here, not file-wide: in a unity build it would reach the next file's engine headers)
	const UVLFleet* Fleet = UVLFleet::Get(this);
	UVLCommand* Command = UVLCommand::Get(this);
	if (!Fleet || !Command || !King || !PCtrl || Fleet->GetShips().Num() == 0)
	{
		return DrawHarbourPanel(X, Bottom, Room, true);       // (a harbour selected: its panel, VLDock.h)
	}
	TArray<AVLTroopShip*> Group;
	AVLTroopShip::GetSelectedShips(this, Group);       // (2026-12-10: several ships selected; first, Selected: VLTroopShipSelect.cpp)
	AVLTroopShip* Sel = Cast<AVLTroopShip>(King->GetSelected());
	// over each of the player's ships with anyone aboard or coming (and the selected ones): how many it carries
	for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
	{
		const AVLTroopShip* Ship = S.Get();
		if (!Ship || !UVLBattle::Commands(Ship->GetTeam()) || !Ship->IsAfloat())
		{
			continue;       // (going down: no plate; its places still name the lost until it is gone)
		}
		TArray<AVLKing*> In;
		Ship->GetAboard(In);
		// (a ship where the heroes take a soldier's place, the scout boat: counted with the soldiers)
		const int32 Heroes = Ship->bHeroesAsTroops ? 0 : In.FilterByPredicate([](const AVLKing* U) { return !U->IsTroop() || U->IsJonathan(); }).Num();
		if (In.Num() == 0 && Ship->NumComing() == 0 && Ship != Sel && !Group.Contains(Ship))
		{
			continue;
		}
		FVector2D At;
		if (PCtrl->ProjectWorldLocationToScreen(Ship->GetActorLocation() + FVector(0.f, 0.f, VLTroopShipDeck::RailZ + 420.f), At))
		{
			const FString Count = Heroes > 0 ? FString::Printf(TEXT("%d / %d  +  %d"), In.Num() - Heroes, Ship->GetCapacity(), Heroes)
				: FString::Printf(TEXT("%d / %d"), In.Num(), Ship->GetCapacity());
			Icon(EVLIcon::Shield, At.X - U(46.f), At.Y - U(2.f), U(18.f));
			Text(Count, At.X - U(24.f), At.Y - U(3.f), U(16.f), GoldBright, AlignLeft, Bold);
		}
	}
	// the selected ship's course: the troops' route lines (AVLHUD::DrawRouteLines), on the water. Blue: the corners
	// and the queued points of the course it sails; orange: a patrol's whole loop, a square on its first point
	for (AVLTroopShip* Course1 : Group)     // (each of the ships selected: its own course)
	{
		auto Dashed = [this](const FVector& A0, const FVector& B0, const FLinearColor& Color)
		{
			const FVector Lift(0.f, 0.f, 20.f);
			const int32 N = FMath::Clamp(int32(FVector::Dist(A0, B0) / 60.f) * 2, 2, 64);
			for (int32 i = 0; i < N; i += 2)
			{
				const FVector S0 = Project(FMath::Lerp(A0, B0, float(i) / N) + Lift);
				const FVector S1 = Project(FMath::Lerp(A0, B0, float(i + 1) / N) + Lift);
				if (S0.Z <= 0.f || S1.Z <= 0.f) { continue; }
				DrawLine(S0.X, S0.Y, S1.X, S1.Y, Color, FMath::Max(1.f, U(2.f)));
			}
			const FVector S = Project(B0 + Lift);
			if (S.Z > 0.f) { Fill(S.X - U(4.f), S.Y - U(4.f), U(8.f), U(8.f), Color); }
		};
		TArray<FVector> Course;
		bool bLoop = false;
		Course1->GetCourse(Course, bLoop);
		const FLinearColor Blue(0.55f, 0.8f, 1.f, 0.85f), Orange = VLStyle::PatrolViolet;     // (a patrol: violet, as the troops')
		if (bLoop)
		{
			for (int32 k = 0; k < Course.Num(); ++k)
			{
				if (Course.Num() == 2 && k == 1)
				{
					break;      // two points: one line, sailed both ways
				}
				Dashed(Course[k], Course[(k + 1) % Course.Num()], Orange);
			}
		}
		else
		{
			for (int32 k = 0; k + 1 < Course.Num(); ++k)
			{
				Dashed(Course[k], Course[k + 1], Blue);
			}
		}
	}
	// a berth in a ship's reach: the dock button over the place its gangplank would go (a click: it docks)
	for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
	{
		AVLTroopShip* Ship = S.Get();
		if (!Ship || !UVLBattle::Commands(Ship->GetTeam()) || !Ship->CanDock())
		{
			continue;
		}
		const FVector At = Project(Ship->GetDockPoint() + FVector(0.f, 0.f, 260.f));
		if (At.Z <= 0.f)
		{
			continue;
		}
		const float Bob = U(3.f) * FMath::Sin(float(Now) * 4.f);
		const FBox2D R(FVector2D(At.X - U(27.f), At.Y - U(54.f) + Bob), FVector2D(At.X + U(27.f), At.Y + Bob));
		Block(R);
		const FBtn B = IconButton(R, VLId::Ship + 1, EVLIcon::ChevronDown, nullptr, true, true);
		Text(TEXT("DOCK"), At.X, R.Max.Y - U(15.f), U(11.f), GoldBright, AlignCentre, Bold);
		Fill(At.X - U(1.f), R.Max.Y, U(2.f), U(14.f), GoldBright);
		if (B.bHover)
		{
			SetTooltip(R, TEXT("Dock here"), { TEXT("The ship swings its side to the land and slides into this berth; its gangplank drops."),
				TEXT("Shown while a berth is within 30 m of the ship.") });
		}
		if (B.bClicked)
		{
			Click();
			if (Ship->Dock())
			{
				AVLGameMode::PlayOrderSound(this);
			}
		}
	}
	// the harbour (VLDock.h): the hover over a hut; its panel when it is the selection (no ship selected)
	const bool bHarbour = DrawHarbourPanel(X, Bottom, Room, !Sel || Command->NumSelected() > 0);
	if (!Sel || Command->NumSelected() > 0)
	{
		return bHarbour;
	}
	if (Group.Num() > 1)
	{
		DrawShipGroup(X, Bottom, Room, Group);
		return true;
	}
	const bool bOwnPanel = UVLBattle::Commands(Sel->GetTeam()) && Sel->GetTeam() == UVLBattle::Mine();      // (Dismiss: the player's own)
	const float DismissW = 82.f;        // (the Dismiss column on the right: 72 and its gap)
	const float DesignW = 760.f + (bOwnPanel ? DismissW : 0.f);
	const FFit Fit(*this, Room / FMath::Max(U(DesignW), 1.f));
	const FBox2D Box(FVector2D(X, Bottom - U(152.f)), FVector2D(X + FMath::Min(U(DesignW), FMath::Max(Room, 1.f)), Bottom));
	HudPanel(Box);
	const bool bMine = UVLBattle::Commands(Sel->GetTeam());
	const float TX = Box.Min.X + U(18.f), TY = Box.Min.Y + U(12.f);
	TArray<AVLKing*> In;
	Sel->GetAboard(In);
	int32 Swords = 0, Bows = 0, Others = 0;
	FString Heroes;
	for (const AVLKing* Unit : In)
	{
		if (!Unit->IsTroop() || Unit->IsJonathan())
		{
			Heroes += (Heroes.IsEmpty() ? TEXT("") : TEXT(", ")) + Unit->GetDisplayName();
		}
		else if (Unit->IsRanged()) { ++Bows; }
		else if (Unit->GetKind() == TEXT("Swordsman")) { ++Swords; }
		else { ++Others; }
	}
	const int32 Troops = Sel->bHeroesAsTroops ? In.Num() : Swords + Bows + Others;      // (the scout boat: a hero takes a soldier's place)
	const bool bFoes = Sel->GetTeam() != UVLBattle::Mine();      // (dev mode's control switch: commanded, still the enemy's)
	Icon(EVLIcon::Shield, TX, TY, U(42.f), FLinearColor::White, bFoes);
	const FString Title = FString(bFoes ? TEXT("Enemy ") : TEXT("")) + Sel->KindName();        // ("Troop Ship", "Galleon")
	Text(Title, TX + U(52.f), TY - U(2.f), U(22.f), bMine ? GoldBright : FLinearColor(1.f, 0.55f, 0.45f, 1.f), AlignLeft, Bold);
	Text(Sel->DescribeState(), TX + U(52.f), TY + U(25.f), U(14.f), DimInk);
	// its hull: on the title's row, after the name, so it never covers the state line under it
	const float HullX = TX + U(52.f) + TextSize(Title, U(22.f), Bold).X + U(22.f);
	Meter(HullX, TY + U(8.f), U(120.f), U(8.f), Sel->GetHealthFrac(), Health(Sel->GetHealthFrac()));
	Text(FString::Printf(TEXT("Hull %d / %d"), FMath::CeilToInt(Sel->GetHealth()), FMath::RoundToInt(Sel->GetMaxHealth())), HullX + U(130.f), TY + U(3.f), U(14.f), Parchment, AlignLeft, Bold);
	if (!bMine)
	{
		return true;
	}
	const float HY = TY + U(56.f);
	Meter(TX, HY, U(260.f), U(10.f), float(Troops) / FMath::Max(Sel->GetCapacity(), 1), GoldBright);
	Text(FString::Printf(TEXT("%d / %d aboard"), Troops, Sel->GetCapacity()), TX + U(270.f), HY - U(5.f), U(15.f), Parchment, AlignLeft, Bold);
	FString Line = FString::Printf(TEXT("%d swordsmen  -  %d archers"), Swords, Bows);
	if (Others > 0) { Line += FString::Printf(TEXT("  -  %d others"), Others); }
	if (!Heroes.IsEmpty()) { Line += TEXT("  -  ") + Heroes; }
	if (Sel->NumComing() > 0) { Line += FString::Printf(TEXT("  -  %d coming"), Sel->NumComing()); }
	Text(Line, TX, HY + U(22.f), U(14.f), Parchment);
	// (the galleon: its guns' line in the hint's place)
	const AVLGalleon* Galleon = Cast<AVLGalleon>(Sel);
	Text(Galleon ? Galleon->DescribeGuns() + (Galleon->GetMark() ? TEXT("") : TEXT("  Right click a foe: fire on it; the water: sail.")) :Sel->IsLanded() ? TEXT("Right click the water to sail (Shift: more points).  P: patrol.  Troops: right click the ship.") : TEXT("Right click the water to sail (Shift: more points); a shore or a quay to dock.  P: patrol."),
		TX, HY + U(46.f), U(13.f), DimInk);

	// (2026-12-09) Dismiss, on the right: as the troops' (K), the ship sent away for good; with anyone aboard the warning asks first
	float RightX = Box.Max.X - U(16.f);
	if (bOwnPanel)
	{
		const float KW = U(DismissW - 10.f);
		const FBox2D KR(FVector2D(RightX - KW, Box.Min.Y + U(16.f)), FVector2D(RightX, Box.Max.Y - U(16.f)));
		RightX = KR.Min.X - U(10.f);
		const bool bKing = Sel->HasKingAboard();
		const bool bAsked = AVLTroopShip::IsDismissAsked(Sel);
		const FBtn KB = Button(KR, VLId::ShipDismiss, !bKing);
		ButtonFrame(KR, KB, !bKing, bAsked);
		const float KL = KB.bHeld ? U(1.f) : 0.f;
		const float KC = (KR.Min.X + KR.Max.X) * 0.5f;
		Icon(EVLIcon::Cancel, KC - U(17.f), KR.Min.Y + U(18.f) + KL, U(34.f), bKing ? FLinearColor(0.45f, 0.45f, 0.5f, 0.85f) : FLinearColor::White);
		Text(bAsked ? TEXT("Sure?") : TEXT("Dismiss"), KC, KR.Min.Y + U(64.f) + KL, U(14.f), bKing ? DimInk : (bAsked ? GoldBright : Parchment), AlignCentre, Bold);
		Text(TEXT("K"), KC, KR.Max.Y - U(26.f) + KL, U(12.f), DimInk, AlignCentre, Bold);
		if (KB.bHover)
		{
			TArray<FString> Lines;
			if (bKing)
			{
				Lines.Add(TEXT("King David is aboard: put him ashore first. He cannot be dismissed."));
			}
			Lines.Add(TEXT("Send the ship away for good: it sinks where it lies. No refund."));
			Lines.Add(In.Num() > 0 ? FString::Printf(TEXT("The %d aboard go down with it: a warning asks first. Unload them first to keep them."), In.Num())
				: FString(TEXT("Nobody is aboard: click (or K) again to confirm.")));
			SetTooltip(KR, TEXT("Dismiss the ship   [K]"), Lines);
		}
		if (KB.bClicked && !bKing)
		{
			Click();
			AVLTroopShip::DismissCommand(this);
		}
	}
	// Unload: everyone down the gangplank
	const float RW = U(190.f);
	const FBox2D R(FVector2D(RightX - RW, Box.Min.Y + U(16.f)), FVector2D(RightX, Box.Max.Y - U(16.f)));
	const bool bEnabled = Sel->IsLanded() && In.Num() > 0;
	FBtn B = Button(R, VLId::Ship, bEnabled);
	if (!bEnabled) { B.Hot *= 0.3f; }
	ButtonFrame(R, B, bEnabled);
	const float Lift = B.bHeld ? U(1.f) : 0.f;
	Icon(EVLIcon::ChevronDown, R.Min.X + U(14.f), R.Min.Y + U(16.f) + Lift, U(34.f), bEnabled ? FLinearColor::White : FLinearColor(0.45f, 0.45f, 0.5f, 0.85f));
	Text(TEXT("Unload"), R.Min.X + U(62.f), R.Min.Y + U(30.f) + Lift, U(14.f), bEnabled ? Parchment : DimInk, AlignLeft, Bold);
	Text(FString::Printf(TEXT("%d"), In.Num()), R.Min.X + U(62.f), R.Min.Y + U(52.f) + Lift, U(16.f), bEnabled ? GoldBright : DimInk, AlignLeft, Bold);
	const bool bPicking = Command->GetArmed() == EVLArm::Unload;
	Text(bEnabled ? (bPicking ? TEXT("Click the ground...") : TEXT("Click: pick a spot")) : (In.Num() > 0 ? TEXT("Land it first") : TEXT("Nobody aboard")), R.Min.X + U(10.f), R.Max.Y - U(26.f) + Lift, U(13.f), bPicking ? GoldBright : DimInk);
	if (B.bHover)
	{
		SetTooltip(R, FString::Printf(TEXT("%s: %d of %d soldiers aboard"), Sel->KindName(), Troops, Sel->GetCapacity()), {
			Sel->bHeroesAsTroops ? FString::Printf(TEXT("It carries %d; King David or Jonathan aboard takes one of those places."), Sel->GetCapacity())
				: FString::Printf(TEXT("It carries %d soldiers; King David and Jonathan stand on its stern castle and take no soldier's place."), Sel->GetCapacity()),
			TEXT("Board: select troops and right-click the ship while its gangplank is out."),
			TEXT("Sail: with the ship selected, right-click the water; a shore or a quay to land there."),
			TEXT("Click, then click the ground: everyone goes down the gangplank and on to that spot, in formation (Esc / right click: not now).") });
	}
	if (B.bClicked && bEnabled)
	{
		// (2026-12-01, the owner) not at once: the Unload pick, for the spot they walk to (AVLTroopShip::BeginUnloadPick)
		Click();
		if (bPicking)
		{
			Command->Arm(EVLArm::None);
		}
		else
		{
			AVLTroopShip::BeginUnloadPick(this);
		}
	}
	// Dock: beside it, while a berth is in reach
	if (Sel->CanDock())
	{
		const float DW = U(96.f);
		const FBox2D D(FVector2D(R.Min.X - U(10.f) - DW, R.Min.Y), FVector2D(R.Min.X - U(10.f), R.Max.Y));
		const FBtn DB = Button(D, VLId::Ship + 2, true);
		ButtonFrame(D, DB, true, true);
		const float DL = DB.bHeld ? U(1.f) : 0.f;
		Icon(EVLIcon::ChevronDown, D.Min.X + (DW - U(34.f)) * 0.5f, D.Min.Y + U(18.f) + DL, U(34.f));
		Text(TEXT("Dock"), (D.Min.X + D.Max.X) * 0.5f, D.Min.Y + U(64.f) + DL, U(14.f), GoldBright, AlignCentre, Bold);
		Text(TEXT("a berth in reach"), (D.Min.X + D.Max.X) * 0.5f, D.Max.Y - U(26.f) + DL, U(11.f), DimInk, AlignCentre);
		if (DB.bClicked)
		{
			Click();
			if (Sel->Dock())
			{
				AVLGameMode::PlayOrderSound(this);
			}
		}
	}
	return true;
}

// ------------------------------------------------------------------------------------------------ dismiss (VLTroopShip.h)

void AVLHUD::AskShipDismiss(const TArray<AVLTroopShip*>& Ships)
{
	ShipDismissAsk.Reset();
	for (AVLTroopShip* Ship : Ships)
	{
		if (Ship && Ship->IsAfloat())
		{
			ShipDismissAsk.Add(Ship);
		}
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("hud: ship dismiss warning up (%d ship(s))"), ShipDismissAsk.Num());
}

void AVLHUD::AnswerShipDismiss(bool bYes)
{
	TArray<AVLTroopShip*> Ships;
	for (const TWeakObjectPtr<AVLTroopShip>& S : ShipDismissAsk)
	{
		if (AVLTroopShip* Ship = S.Get())
		{
			Ships.Add(Ship);
		}
	}
	ShipDismissAsk.Reset();
	UE_LOG(LogSovereignRealms, Log, TEXT("hud: ship dismiss warning: %s"), bYes ? TEXT("Dismiss") : TEXT("Cancel"));
	if (bYes && AVLTroopShip::DismissShips(this, Ships) > 0)
	{
		if (UVLBattle* Battle = UVLBattle::Get(this))
		{
			Battle->Play2D(TEXT("S_UIClick"), 0.4f);
		}
	}
}

void AVLHUD::DrawShipDismissAsk()
{
	using namespace VLStyle;
	if (ShipDismissAsk.Num() == 0)
	{
		return;
	}
	// the ships still to go (one sunk meanwhile, or taken by boarders, is no longer asked about), and who would be lost
	int32 Ships = 0, Lost = 0;
	bool bDocked = false, bKing = false;
	const TCHAR* Kind = TEXT("Ship");
	for (const TWeakObjectPtr<AVLTroopShip>& S : ShipDismissAsk)
	{
		const AVLTroopShip* Ship = S.Get();
		if (!Ship || !Ship->IsAfloat() || Ship->GetTeam() != UVLBattle::Mine())
		{
			continue;
		}
		++Ships;
		Lost += Ship->NumLostIfDismissed();
		bDocked |= Ship->IsLanded();
		bKing |= Ship->HasKingAboard();
		Kind = Ship->KindName();
	}
	if (Ships == 0 || bKing || Base != EVLScreen::None)
	{
		ShipDismissAsk.Reset();         // (nothing left to dismiss, King David went aboard meanwhile, or the match's menus)
		return;
	}
	// modal: a scrim over the match that takes every click (the panels under it take no input: DrawHUD's bInputOpen)
	const bool bWasOpen = bInputOpen;
	bInputOpen = !bLegend;
	DimScreen(0.35f);
	Block(FBox2D(FVector2D::ZeroVector, View));
	// the frame every dialog has (the host's "Are you sure?", DrawConfirmPanel): the question, then the owner's warning
	// in a red band, two sentences one under the other, then what it costs; Cancel and Dismiss, the gold-edged pills
	const FFit Fit(*this, FitScale(560.f, 330.f));
	const float W = U(560.f), H = U(330.f);
	const float X = FMath::RoundToFloat((View.X - W) * 0.5f), Y = FMath::RoundToFloat((View.Y - H) * 0.5f);
	Panel(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)), true);
	const float E = FMath::Max(1.f, U(1.f));
	const FString Title = Ships == 1 ? FString::Printf(TEXT("Dismiss the %s?"), Kind) : FString::Printf(TEXT("Dismiss %d ships?"), Ships);
	Text(Title, X + W * 0.5f, Y + U(28.f), U(30.f), GoldBright, AlignCentre, Bold, U(1.5f));
	Rule(X + U(40.f), Y + U(80.f), W - U(80.f));
	const FLinearColor Red = Refuse, RedText(1.f, 0.80f, 0.74f, 1.f);
	const FBox2D Band(FVector2D(X + U(40.f), Y + U(98.f)), FVector2D(X + W - U(40.f), Y + U(98.f) + U(72.f)));
	Fill(Band.Min.X, Band.Min.Y, Band.GetSize().X, Band.GetSize().Y, A(Red, 0.70f));
	Fill(Band.Min.X + E, Band.Min.Y + E, Band.GetSize().X - 2.f * E, Band.GetSize().Y - 2.f * E, FLinearColor(0.150f, 0.030f, 0.026f, 0.97f));
	Fill(Band.Min.X + E, Band.Min.Y + E, U(4.f), Band.GetSize().Y - 2.f * E, Red);
	const float Mid = Band.Min.Y + Band.GetSize().Y * 0.5f;
	TextIn(FBox2D(FVector2D(Band.Min.X + U(12.f), Band.Min.Y + U(4.f)), FVector2D(Band.Max.X - U(8.f), Mid)),
		Ships == 1 ? TEXT("Warning: you have troops on this boat.") : TEXT("Warning: you have troops on these boats."), U(18.f), RedText, AlignCentre, Bold);
	TextIn(FBox2D(FVector2D(Band.Min.X + U(12.f), Mid), FVector2D(Band.Max.X - U(8.f), Band.Max.Y - U(4.f))),
		FString::Printf(TEXT("They will also be lost (%d %s)."), Lost, Lost == 1 ? TEXT("troop") : TEXT("troops")), U(18.f), RedText, AlignCentre, Bold);
	Text(bDocked ? FString(TEXT("Docked: Unload first to keep them. No refund."))
		: FString(Ships == 1 ? TEXT("It sinks where it lies. No refund.") : TEXT("They sink where they lie. No refund.")), X + W * 0.5f, Y + U(184.f), U(15.f), Parchment, AlignCentre);
	Text(TEXT("Enter: dismiss   ·   Esc: cancel"), X + W * 0.5f, Y + U(210.f), U(14.f), DimInk, AlignCentre);
	const float Gap = U(14.f), BW = (W - U(80.f) - Gap) / 2.f, BY = Y + H - U(84.f);
	auto Btn = [&](int32 i) { const float BX = X + U(40.f) + i * (BW + Gap); return FBox2D(FVector2D(BX, BY), FVector2D(BX + BW, BY + U(54.f))); };
	const bool bCancel = MenuButton(Btn(0), VLId::ShipDismiss + 1, TEXT("CANCEL"));
	const bool bYes = MenuButton(Btn(1), VLId::ShipDismiss + 2, TEXT("DISMISS"));
	bInputOpen = bWasOpen;
	if (bCancel)
	{
		AnswerShipDismiss(false);
	}
	else if (bYes || (!bLegend && PCtrl && PCtrl->WasInputKeyJustPressed(EKeys::Enter)))
	{
		AnswerShipDismiss(true);
	}
}

// ------------------------------------------------------------------------------------------------ the harbour (VLDock.h)

void AVLHUD::DrawHarbourBuildBars()
{
	using namespace VLStyle;
	UVLHarbours* Harbours = UVLHarbours::Get(this);
	if (!Harbours || !King)
	{
		return;
	}
	// over each hut (or pier) building a ship, the construction bars' look (DrawBuildFeedback): a hammer, the bar, how
	// far, and how many more wait; the enemy's red, only in sight
	const TArray<FVLHarbour>& All = Harbours->GetHarbours();
	TArray<FVLShipOrder> Q;
	for (int32 h = 0; h < All.Num(); ++h)
	{
		Harbours->GetOrders(h, Q);
		const AActor* On = All[h].Clickable();
		const bool bEnemy = !UVLBattle::Sees(All[h].Team);
		if (Q.Num() == 0 || !On || (bEnemy && !UVLFog::InSight(On)))
		{
			continue;
		}
		FVector Origin, Extent;
		On->GetActorBounds(true, Origin, Extent);
		const FVector S = Project(Origin + FVector(0.f, 0.f, Extent.Z + 150.f));
		if (S.Z <= 0.f)
		{
			continue;
		}
		const FVLShipOrder& O = Q[0];
		const float W = U(110.f), H = U(9.f), IS = U(24.f);
		const float X = FMath::RoundToFloat(S.X - W * 0.5f + IS * 0.5f), Y = FMath::RoundToFloat(S.Y);
		Icon(EVLIcon::Hammer, X - IS - U(5.f), Y + H * 0.5f - IS * 0.5f, IS, FLinearColor::White, bEnemy);
		Meter(X, Y, W, H, O.Frac, bEnemy ? FLinearColor(0.95f, 0.4f, 0.3f, 1.f) : GoldBright);
		const FString Name = UVLHarbours::Offers().IsValidIndex(O.Offer) ? UVLHarbours::Offers()[O.Offer].Name : FString(TEXT("Ship"));
		const FString Label = O.Frac >= 1.f ? FString::Printf(TEXT("%s: waits for a berth"), *Name)
			: FString::Printf(TEXT("%s %d%%%s"), *Name, FMath::FloorToInt(O.Frac * 100.f), Q.Num() > 1 ? *FString::Printf(TEXT("  +%d queued"), Q.Num() - 1) : TEXT(""));
		Text(Label, X + W + U(6.f), Y - U(5.f), U(14.f), Parchment, AlignLeft, Bold);
	}
}

bool AVLHUD::DrawHarbourPanel(float X, float Bottom, float Room, bool bPanel)
{
	using namespace VLStyle;
	UVLHarbours* Harbours = UVLHarbours::Get(this);
	if (!Harbours || !King || !PCtrl || King->IsHeroMode() || Harbours->GetHarbours().Num() == 0)
	{
		return false;
	}
	// a hut's (or a pier's) footprint on the ground, as a building's (AVLHUD::DrawUnitRings)
	auto Footprint = [this](const AActor* On, const FLinearColor& Col, float Th)
	{
		const UStaticMeshComponent* SMC = On ? On->FindComponentByClass<UStaticMeshComponent>() : nullptr;
		if (!SMC || !SMC->GetStaticMesh())
		{
			return;
		}
		const FTransform T = SMC->GetComponentTransform();
		const FBox Box = SMC->GetStaticMesh()->GetBoundingBox();
		const FVector C[4] = { FVector(Box.Min.X, Box.Min.Y, 0.f), FVector(Box.Max.X, Box.Min.Y, 0.f), FVector(Box.Max.X, Box.Max.Y, 0.f), FVector(Box.Min.X, Box.Max.Y, 0.f) };
		const FVector Mid = T.TransformPosition(Box.GetCenter());
		for (int32 i = 0; i < 4; ++i)
		{
			FVector P0 = T.TransformPosition(FVector(C[i].X, C[i].Y, Box.Min.Z)), P1 = T.TransformPosition(FVector(C[(i + 1) % 4].X, C[(i + 1) % 4].Y, Box.Min.Z));
			P0 += (P0 - Mid).GetSafeNormal2D() * 60.f;
			P1 += (P1 - Mid).GetSafeNormal2D() * 60.f;
			const int32 N = 16;
			FVector Prev = FVector::ZeroVector;
			for (int32 k = 0; k <= N; ++k)
			{
				const FVector W = FMath::Lerp(P0, P1, float(k) / N);
				const FVector S = Project(FVector(W.X, W.Y, GroundZ(FVector2D(W), W.Z) + 15.f));
				if (k > 0 && S.Z > 0.f && Prev.Z > 0.f)
				{
					DrawLine(Prev.X, Prev.Y, S.X, S.Y, Col, Th);
				}
				Prev = S;
			}
		}
	};
	AActor* Sel = King->GetSelected();
	const int32 SelIdx = Harbours->IndexOf(Sel);
	// the pointer over a hut: its outline pale (an enemy's faintly red), its name over its roof, and its card (Alt)
	AActor* Under = (bMouse && !IsOverUI(Mouse / ToCanvas)) ? HoverPick() : nullptr;
	const int32 UnderIdx = Under && Under != Sel ? Harbours->IndexOf(Under) : INDEX_NONE;
	if (UnderIdx != INDEX_NONE)
	{
		const bool bOwn = UVLBattle::Commands(Harbours->GetHarbours()[UnderIdx].Team);
		Footprint(Under, bOwn ? HoverRing : FLinearColor(EnemyRing.R, EnemyRing.G, EnemyRing.B, 0.6f), FMath::Max(1.f, U(1.5f)));
		FVector Origin, Extent;
		Under->GetActorBounds(true, Origin, Extent);
		const FVector P = Project(Origin + FVector(0.f, 0.f, Extent.Z + 80.f));
		if (P.Z > 0.f)
		{
			Text(bOwn ? TEXT("Harbour") : TEXT("Enemy Harbour"), P.X, P.Y - U(34.f), U(16.f), bOwn ? GoldBright : FLinearColor(1.f, 0.55f, 0.45f, 1.f), AlignCentre, Bold);
			if (bOwn)
			{
				Text(TEXT("Click: build or repair ships"), P.X, P.Y - U(15.f), U(12.f), Parchment, AlignCentre);
			}
		}
		TArray<FString> Lines;
		if (bOwn)
		{
			Lines.Add(TEXT("Click it: build a new ship (launched into a free slip here when it is done) or repair your ships lying by it."));
			Lines.Add(FString::Printf(TEXT("A troop ship costs %d gold + %d food and takes %.0f s to build; %d ships at most, those being built included."), UVLHarbours::ShipCost().Gold,
				UVLHarbours::ShipCost().Food, UVLHarbours::BuildTime(0), UVLHarbours::MaxShips));
		}
		else
		{
			Lines.Add(TEXT("The enemy buys and mends its troop ships here."));
		}
		SetTooltip(FBox2D(Mouse - FVector2D(U(8.f), U(8.f)), Mouse + FVector2D(U(8.f), U(8.f))), bOwn ? TEXT("Harbour") : TEXT("Enemy Harbour"), Lines);
	}
	if (SelIdx == INDEX_NONE)
	{
		return false;
	}
	const FVLHarbour& Hb = Harbours->GetHarbours()[SelIdx];
	const bool bMine = UVLBattle::Commands(Hb.Team);      // (dev mode: the sides its control switch gives)
	Footprint(Sel, Hb.Team == UVLBattle::Mine() ? SelectionRing : EnemyRing, FMath::Max(1.f, U(2.5f)));
	if (!bPanel)
	{
		return false;
	}
	const UVLBattle* Battle = UVLBattle::Get(this);
	// (2026-12-02, the owner: "the UI text overlaps. Just fix how that looks") THE LAYOUT: a title row (the fleet: a pip
	// a ship, afloat / on order / free) over three columns of one height, a caption and a hairline each:
	//   IN HARBOUR    the side's ships lying within reach: hull bar, Repair (its price) or "Hull whole"
	//   ON ORDER      the ships being built here, the first first: bar, the time left, Cancel
	//   BUILD A SHIP  a button a kind (two a row): name, build time, price. What stops every one of them (the fleet
	//                 full, the queue full) is said ONCE, in the column's caption, not on each button; a price that
	//                 cannot be paid is red on its own button. The cards (Alt) say the rest.
	// Nothing grows with the queue: three rows a column at most (MaxShips, MaxQueue), so the panel keeps its size.
	TArray<FVLShipOrder> Orders;
	Harbours->GetOrders(SelIdx, Orders);
	const int32 OrderRows = bMine ? FMath::Min(Orders.Num(), int32(UVLHarbours::MaxQueue)) : 0;
	const float DesignW = bMine ? 1040.f : 760.f, DesignH = bMine ? 194.f : 62.f;
	const FFit Fit(*this, Room / FMath::Max(U(DesignW), 1.f));
	const FBox2D Box(FVector2D(X, Bottom - U(DesignH)), FVector2D(X + FMath::Min(U(DesignW), FMath::Max(Room, 1.f)), Bottom));
	HudPanel(Box);
	const float Pad = U(18.f), Hair = FMath::Max(1.f, U(1.f));
	const float TX = Box.Min.X + Pad, TY = Box.Min.Y + U(12.f);
	const int32 Ships = Harbours->CountShips(Hb.Team);
	const int32 Queued = Harbours->CountQueued(Hb.Team);
	const FString Title = bMine ? TEXT("Harbour") : TEXT("Enemy Harbour");
	Icon(EVLIcon::Shield, TX, TY, U(38.f), FLinearColor::White, !bMine);
	const float TitleEnd = TX + U(48.f) + Text(Title, TX + U(48.f), TY + U(4.f), U(22.f), bMine ? GoldBright : FLinearColor(1.f, 0.55f, 0.45f, 1.f), AlignLeft, Bold);
	if (!bMine)
	{
		Text(TEXT("The enemy builds and mends its ships here"), TitleEnd + U(18.f), TY + U(12.f), U(14.f), DimInk);
		return true;
	}
	// the fleet, on the title's row: a pip a place (gold: afloat; a gold core: on order; dark: free), then the count
	const bool bFull = Ships + Queued >= UVLHarbours::MaxShips;
	{
		float PX = TitleEnd + U(24.f);
		const float PS = U(12.f), PY = TY + U(14.f);
		for (int32 i = 0; i < UVLHarbours::MaxShips; ++i, PX += PS + U(5.f))
		{
			const bool bAfloat = i < Ships, bOrder = !bAfloat && i < Ships + Queued;
			Fill(PX, PY, PS, PS, bAfloat || bOrder ? Gold : A(Bronze, 0.9f));
			Fill(PX + Hair, PY + Hair, PS - 2.f * Hair, PS - 2.f * Hair, bAfloat ? GoldBright : FLinearColor(0.012f, 0.016f, 0.028f, 1.f));
			if (bOrder)
			{
				Fill(PX + U(4.f), PY + U(4.f), PS - 2.f * U(4.f), PS - 2.f * U(4.f), Gold);
			}
		}
		PX += U(5.f);
		PX += Text(FString::Printf(TEXT("Fleet %d / %d"), Ships + Queued, UVLHarbours::MaxShips), PX, TY + U(11.f), U(15.f), bFull ? Amber : Parchment, AlignLeft, Bold) + U(14.f);
		Text(Queued > 0 ? FString::Printf(TEXT("%d afloat  ·  %d on order"), Ships, Queued) : FString::Printf(TEXT("%d afloat"), Ships), PX, TY + U(12.f), U(14.f), DimInk);
	}

	// the three columns
	const float CY0 = Box.Min.Y + U(62.f), RowY0 = CY0 + U(28.f), RowH = U(30.f), LineH = U(24.f), ColGap = U(24.f);
	const float AX = TX, AW = U(292.f), BX = AX + AW + ColGap, BW = U(316.f), CX = BX + BW + ColGap, CW = Box.Max.X - Pad - CX;
	auto Caption = [&](float X0, float W, const TCHAR* Name, const FString& Note, const FLinearColor& NoteColor)
	{
		const float NameW = Text(Name, X0, CY0, U(12.f), Gold, AlignLeft, Bold, U(1.5f));
		// (the note: beside the caption, on the column's right edge; one too long for the room is left out)
		if (!Note.IsEmpty() && TextSize(Note, U(12.f)).X <= W - NameW - U(12.f))
		{
			Text(Note, X0 + W, CY0, U(12.f), NoteColor, AlignRight);
		}
		Fill(X0, CY0 + U(19.f), W, Hair, A(Gold, 0.45f));
	};
	auto RowBox = [&](float X0, float X1, int32 Row) { return FBox2D(FVector2D(X0, RowY0 + Row * RowH), FVector2D(X1, RowY0 + Row * RowH + LineH)); };

	// IN HARBOUR: a row for each of its ships lying within reach (three at most): its hull, and Repair with its price
	Caption(AX, AW, TEXT("IN HARBOUR"), FString::Printf(TEXT("repairs within %.0f m"), UVLHarbours::Reach() / 100.f), DimInk);
	TArray<AVLTroopShip*> Near;
	Harbours->ShipsInReach(SelIdx, Near);
	if (Near.Num() == 0)
	{
		TextIn(RowBox(AX, AX + AW, 0), TEXT("No ship of yours lies here."), U(14.f), DimInk, AlignLeft);
		TextIn(RowBox(AX, AX + AW, 1), FString::Printf(TEXT("Sail one within %.0f m to repair it."), UVLHarbours::Reach() / 100.f), U(13.f), DimInk, AlignLeft);
	}
	for (int32 i = 0; i < Near.Num() && i < 3; ++i)
	{
		AVLTroopShip* Ship = Near[i];
		const FBox2D Row = RowBox(AX, AX + AW, i);
		const float Frac = Ship->GetHealthFrac();
		TextIn(Row, Ship->KindName(), U(14.f), Parchment, AlignLeft, Bold);
		Meter(AX + U(96.f), Row.Min.Y + U(8.f), U(78.f), U(8.f), Frac, Health(Frac));
		const EVLHarbourNo No = Harbours->CanRepair(SelIdx, Hb.Team, Ship);
		const FBox2D RB(FVector2D(AX + U(186.f), Row.Min.Y), Row.Max);
		if (No == EVLHarbourNo::NotDamaged)
		{
			Icon(EVLIcon::Check, RB.Min.X, Row.Min.Y + U(5.f), U(14.f), FLinearColor(1.f, 1.f, 1.f, 0.7f));
			TextIn(FBox2D(RB.Min + FVector2D(U(19.f), 0.f), RB.Max), TEXT("Hull whole"), U(13.f), DimInk, AlignLeft);
			continue;
		}
		if (No == EVLHarbourNo::Mending)
		{
			// (2026-12-10) paid for, mended over time (UVLHarbours::TickMending): held while it is under fire
			const UWorld* W = GetWorld();
			const bool bFire = W && W->GetTimeSeconds() - Ship->GetLastHitTime() < UVLHarbours::MendCalmSeconds;
			TextIn(RB, bFire ? TEXT("Under fire: waits") : TEXT("Repairing..."), U(13.f), bFire ? Amber : GoldBright, AlignLeft, Bold);
			if (RB.IsInside(Mouse))
			{
				SetTooltip(RB, TEXT("Being repaired"), { FString::Printf(TEXT("%s: hull %d of %d; %d paid for still to mend."), Ship->KindName(), FMath::CeilToInt(Ship->GetHealth()),
					FMath::RoundToInt(Ship->GetMaxHealth()), FMath::CeilToInt(Ship->GetMendLeft())),
					FString::Printf(TEXT("Mended %.0f a second while it lies here, not while it is under fire (struck in the last %.0f s)."), UVLHarbours::MendPerSecond, UVLHarbours::MendCalmSeconds) });
			}
			continue;
		}
		const int32 Cost = UVLHarbours::RepairCost(Ship).Gold;
		const bool bOk = No == EVLHarbourNo::None;
		FBtn B = Button(RB, VLId::Ship + 4 + i, bOk);
		if (!bOk) { B.Hot *= 0.3f; }
		ButtonFrame(RB, B, bOk);
		const float Lift = B.bHeld ? U(1.f) : 0.f;
		Icon(EVLIcon::Coin, RB.Min.X + U(8.f), RB.Min.Y + U(4.f) + Lift, U(15.f));
		TextIn(FBox2D(RB.Min + FVector2D(U(28.f), Lift), RB.Max + FVector2D(0.f, Lift)), FString::Printf(TEXT("Repair  %d"), Cost), U(13.f), bOk ? Gold : Refuse, AlignLeft, Bold);
		if (B.bHover)
		{
			TArray<FString> Lines;
			if (!bOk) { Lines.Add(TEXT("Not now: ") + UVLHarbours::Why(No).ToLower() + TEXT(".")); }
			Lines.Add(FString::Printf(TEXT("%s: hull %d of %d."), Ship->KindName(), FMath::CeilToInt(Ship->GetHealth()), FMath::RoundToInt(Ship->GetMaxHealth())));
			Lines.Add(FString::Printf(TEXT("Pay %d gold now (%.2f gold a point it lacks, at least %d): the hull is mended %.0f a second while it lies here, never while it is under fire."), Cost,
				UVLHarbours::RepairGoldPerHp, UVLHarbours::RepairMinGold, UVLHarbours::MendPerSecond));
			Lines.Add(FString::Printf(TEXT("Only for a ship lying within %.0f m of the harbour."), UVLHarbours::Reach() / 100.f));
			SetTooltip(RB, TEXT("Repair the hull"), Lines);
		}
		if (B.bClicked && bOk)
		{
			Click();
			Harbours->AskRepair(SelIdx, Ship);
		}
	}

	// ON ORDER: a row for each ship on order, the one being built first: its name, a bar, the time left (a waiting
	// one: until it is done), and Cancel (its card: what it gives back)
	Caption(BX, BW, TEXT("ON ORDER"), OrderRows > 1 ? FString(TEXT("built one at a time")) : FString(), DimInk);
	if (OrderRows == 0)
	{
		TextIn(RowBox(BX, BX + BW, 0), TEXT("Nothing on order."), U(14.f), DimInk, AlignLeft);
		TextIn(RowBox(BX, BX + BW, 1), TEXT("A ship bought is built here, then launched."), U(13.f), DimInk, AlignLeft);
	}
	for (int32 k = 0; k < OrderRows; ++k)
	{
		const FVLShipOrder& O = Orders[k];
		const FBox2D Row = RowBox(BX, BX + BW, k);
		const FString Name = UVLHarbours::Offers().IsValidIndex(O.Offer) ? UVLHarbours::Offers()[O.Offer].Name : FString(TEXT("Ship"));
		TextIn(Row, Name, U(14.f), k == 0 ? Parchment : DimInk, AlignLeft, Bold);
		Meter(BX + U(96.f), Row.Min.Y + U(8.f), U(78.f), U(8.f), O.Frac, k == 0 ? GoldBright : FLinearColor(0.5f, 0.5f, 0.5f, 1.f));
		const float Left = Harbours->SecondsLeft(O);
		const FBox2D State(FVector2D(BX + U(186.f), Row.Min.Y), FVector2D(BX + BW - U(74.f), Row.Max.Y));
		if (O.Frac >= 1.f)
		{
			TextIn(State, TEXT("no berth"), U(13.f), Amber, AlignLeft);        // (built: it waits for a free place to be launched)
		}
		else if (k == 0)
		{
			TextIn(State, Countdown(Left), U(14.f), Parchment, AlignLeft, Bold);
		}
		else
		{
			TextIn(State, TEXT("in ") + Countdown(Left), U(13.f), DimInk, AlignLeft);
		}
		const FVLCost Back = UVLHarbours::RefundOf(O);
		const FBox2D CB(FVector2D(BX + BW - U(68.f), Row.Min.Y), Row.Max);
		const FBtn B = Button(CB, VLId::ShipCancel + k, true);
		ButtonFrame(CB, B, true);
		const float Lift = B.bHeld ? U(1.f) : 0.f;
		TextIn(FBox2D(CB.Min + FVector2D(0.f, Lift), CB.Max + FVector2D(0.f, Lift)), TEXT("Cancel"), U(13.f), Refuse, AlignCentre, Bold);
		if (B.bHover)
		{
			SetTooltip(CB, TEXT("Cancel this ship"), {
				O.Frac >= 1.f ? FString(TEXT("It is built, and waits for a free berth to be launched into."))
					: (k == 0 ? FString::Printf(TEXT("Being built: done in %.0f s."), FMath::CeilToFloat(Left)) : FString::Printf(TEXT("Waits its turn: done in %.0f s."), FMath::CeilToFloat(Left))),
				FString::Printf(TEXT("%d gold + %d food back (%s)."), Back.Gold, Back.Food,
					O.Frac > 0.f ? *FString::Printf(TEXT("%.0f%%: its building has begun"), UVLHarbours::CancelShare() * 100.f) : TEXT("all of it: it has not begun")) });
		}
		if (B.bClicked)
		{
			Click();
			Harbours->AskCancel(SelIdx, O.Id);
		}
	}

	// BUILD A SHIP: a button for each kind of ship it sells (UVLHarbours::Offers), two a row
	const TArray<FVLShipOffer>& Offers = UVLHarbours::Offers();
	const int32 NumOffers = FMath::Min(Offers.Num(), 4);
	TArray<EVLHarbourNo, TInlineAllocator<4>> BuyNo;
	bool bSame = NumOffers > 0;
	for (int32 o = 0; o < NumOffers; ++o)
	{
		BuyNo.Add(Harbours->CanBuy(SelIdx, Hb.Team, o));
		bSame = bSame && BuyNo[o] == BuyNo[0];
	}
	// what stops them all, said once (a price it cannot pay is each button's own: its number red)
	const EVLHarbourNo AllNo = bSame && BuyNo[0] != EVLHarbourNo::Gold && BuyNo[0] != EVLHarbourNo::Food ? BuyNo[0] : EVLHarbourNo::None;
	FString Note = TEXT("paid now, built in turn");
	if (AllNo == EVLHarbourNo::Cap)
	{
		Note = FString::Printf(TEXT("Fleet full: %d of %d, afloat or on order"), Ships + Queued, UVLHarbours::MaxShips);
	}
	else if (AllNo == EVLHarbourNo::Busy)
	{
		Note = FString::Printf(TEXT("Harbour busy: %d on order here"), Orders.Num());
	}
	else if (AllNo != EVLHarbourNo::None)
	{
		Note = UVLHarbours::Why(AllNo);
	}
	Caption(CX, CW, TEXT("BUILD A SHIP"), Note, AllNo != EVLHarbourNo::None ? Refuse : DimInk);
	const int32 Cols = NumOffers > 1 ? 2 : 1;
	const float Gap = U(8.f), SlotW = (CW - Gap * (Cols - 1)) / Cols, SlotH = U(41.f);
	for (int32 o = 0; o < NumOffers; ++o)
	{
		const FVLShipOffer& Of = Offers[o];
		const float RX = FMath::RoundToFloat(CX + (o % Cols) * (SlotW + Gap)), RY = RowY0 + (o / Cols) * (SlotH + Gap);
		const FBox2D R(FVector2D(RX, RY), FVector2D(RX + FMath::RoundToFloat(SlotW), RY + SlotH));
		const bool bBuy = BuyNo[o] == EVLHarbourNo::None;
		FBtn B = Button(R, o == 0 ? VLId::Ship + 3 : VLId::Ship + 6 + o, bBuy);
		if (!bBuy) { B.Hot *= 0.3f; }
		ButtonFrame(R, B, bBuy);
		const float Lift = B.bHeld ? U(1.f) : 0.f;
		const FVLCost Cost = Of.Cost;
		const bool bGold = !Battle || Battle->GetStock(Hb.Team, EVLRes::Gold) >= Cost.Gold;
		const bool bFood = !Battle || Battle->GetStock(Hb.Team, EVLRes::Food) >= Cost.Food;
		const bool bReplace = o == 0 && Ships == 0;
		// (a button off for another reason than its price: the price dimmed with it)
		const float Dim = bBuy || !bGold || !bFood ? 1.f : 0.5f;
		Icon(EVLIcon::Shield, R.Min.X + U(9.f), R.Min.Y + U(7.f) + Lift, U(27.f), bBuy ? FLinearColor::White : FLinearColor(0.45f, 0.45f, 0.5f, 0.85f));
		const float LX = R.Min.X + U(44.f), NameY = R.Min.Y + U(4.f) + Lift, CostY = R.Min.Y + U(21.f) + Lift;
		Text(Of.Name, LX, NameY, U(14.f), bBuy ? Parchment : DimInk, AlignLeft, Bold);
		if (bBuy)
		{
			Text(FString::Printf(TEXT("%.0f s"), UVLHarbours::BuildTime(o)), R.Max.X - U(9.f), NameY + U(1.f), U(12.f), DimInk, AlignRight);
		}
		else if (BuyNo[o] != AllNo && BuyNo[o] != EVLHarbourNo::Gold && BuyNo[o] != EVLHarbourNo::Food)
		{
			// (its own reason, not the others': at most so many of a kind and the like)
			Text(BuyNo[o] == EVLHarbourNo::Cap ? FString(TEXT("the most")) : UVLHarbours::Why(BuyNo[o]), R.Max.X - U(9.f), NameY + U(1.f), U(12.f), Refuse, AlignRight);
		}
		float PX = LX;
		Icon(EVLIcon::Coin, PX, CostY + U(1.f), U(15.f), FLinearColor(1.f, 1.f, 1.f, Dim));
		PX += U(18.f) + Text(FString::Printf(TEXT("%d"), Cost.Gold), PX + U(18.f), CostY, U(13.f), bGold ? A(Gold, Dim) : Refuse, AlignLeft, Bold) + U(10.f);
		if (Cost.Food > 0)
		{
			Icon(EVLIcon::Food, PX, CostY + U(1.f), U(15.f), FLinearColor(1.f, 1.f, 1.f, Dim));
			Text(FString::Printf(TEXT("%d"), Cost.Food), PX + U(18.f), CostY, U(13.f), bFood ? A(FoodColor, Dim) : Refuse, AlignLeft, Bold);
		}
		if (B.bHover)
		{
			TArray<FString> Lines;
			if (!bBuy)
			{
				Lines.Add(BuyNo[o] == EVLHarbourNo::Cap ? FString::Printf(TEXT("Not now: %d ships afloat or on order, the most a side may have."), Ships + Queued)
					: TEXT("Not now: ") + UVLHarbours::Why(BuyNo[o]).ToLower() + TEXT("."));
			}
			Lines.Add(Of.Blurb);
			Lines.Add(FString::Printf(TEXT("%d gold + %d food, paid now. It is built here in %.0f s, one ship at a time (more wait their turn), then launched into a free slip (all taken: off the harbour, on open water)."),
				Cost.Gold, Cost.Food, UVLHarbours::BuildTime(o)));
			Lines.Add(FString::Printf(TEXT("A side has %d ships at most, every kind together (the one it starts with and those on order included); %d of this kind."), UVLHarbours::MaxShips, Of.Cap));
			Lines.Add(FString::Printf(TEXT("Cancel one on order: all of its price back while it waits, %.0f%% once it is being built."), UVLHarbours::CancelShare() * 100.f));
			SetTooltip(R, bReplace ? FString(TEXT("Replace your troop ship")) : TEXT("Buy a ") + Of.Name.ToLower(), Lines);
		}
		if (B.bClicked && bBuy)
		{
			Click();
			Harbours->AskBuy(SelIdx, o);
		}
	}
	return true;
}
