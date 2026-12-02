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
		const bool bShow = Frac < 1.f || Ship == Sel || (WorldNow - Ship->GetLastHitTime()) < HealthBarLinger;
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

void AVLHUD::DrawShipUnloadPick()
{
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
	AVLTroopShip* Sel = Cast<AVLTroopShip>(King->GetSelected());
	// over each of the player's ships with anyone aboard or coming (and the selected one): how many it carries
	for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
	{
		const AVLTroopShip* Ship = S.Get();
		if (!Ship || Ship->GetTeam() != UVLBattle::Mine())
		{
			continue;
		}
		TArray<AVLKing*> In;
		Ship->GetAboard(In);
		// (a ship where the heroes take a soldier's place, the scout boat: counted with the soldiers)
		const int32 Heroes = Ship->bHeroesAsTroops ? 0 : In.FilterByPredicate([](const AVLKing* U) { return !U->IsTroop() || U->IsJonathan(); }).Num();
		if (In.Num() == 0 && Ship->NumComing() == 0 && Ship != Sel)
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
	if (Sel && Sel->GetTeam() == UVLBattle::Mine() && Command->NumSelected() == 0)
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
		Sel->GetCourse(Course, bLoop);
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
		if (!Ship || Ship->GetTeam() != UVLBattle::Mine() || !Ship->CanDock())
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
	const float DesignW = 760.f;
	const FFit Fit(*this, Room / FMath::Max(U(DesignW), 1.f));
	const FBox2D Box(FVector2D(X, Bottom - U(152.f)), FVector2D(X + FMath::Min(U(DesignW), FMath::Max(Room, 1.f)), Bottom));
	HudPanel(Box);
	const bool bMine = Sel->GetTeam() == UVLBattle::Mine();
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
	Icon(EVLIcon::Shield, TX, TY, U(42.f), FLinearColor::White, !bMine);
	const FString Title = FString(bMine ? TEXT("") : TEXT("Enemy ")) + Sel->KindName();        // ("Troop Ship", "Galleon")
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
	Text(Galleon ? Galleon->DescribeGuns() + TEXT("  Right click a foe: fire on it; the water: sail.") : Sel->IsLanded() ? TEXT("Right click the water to sail (Shift: more points).  P: patrol.  Troops: right click the ship.") : TEXT("Right click the water to sail (Shift: more points); a shore or a quay to dock.  P: patrol."),
		TX, HY + U(46.f), U(13.f), DimInk);

	// Unload: everyone down the gangplank
	const float RW = U(190.f);
	const FBox2D R(FVector2D(Box.Max.X - U(16.f) - RW, Box.Min.Y + U(16.f)), FVector2D(Box.Max.X - U(16.f), Box.Max.Y - U(16.f)));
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
		const bool bEnemy = All[h].Team != UVLBattle::Mine();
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
		const bool bOwn = Harbours->GetHarbours()[UnderIdx].Team == UVLBattle::Mine();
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
	const bool bMine = Hb.Team == UVLBattle::Mine();
	Footprint(Sel, bMine ? SelectionRing : EnemyRing, FMath::Max(1.f, U(2.5f)));
	if (!bPanel)
	{
		return false;
	}
	const UVLBattle* Battle = UVLBattle::Get(this);
	// (2026-12-02) its ships on order: the one being built first (VLDock.h, FVLShipOrder): a row each, the panel taller
	TArray<FVLShipOrder> Orders;
	Harbours->GetOrders(SelIdx, Orders);
	const int32 OrderRows = bMine ? FMath::Min(Orders.Num(), int32(UVLHarbours::MaxQueue)) : 0;
	const float DesignW = 760.f;
	const FFit Fit(*this, Room / FMath::Max(U(DesignW), 1.f));
	const FBox2D Box(FVector2D(X, Bottom - U(152.f) - (OrderRows > 0 ? U(30.f) + OrderRows * U(26.f) : 0.f)), FVector2D(X + FMath::Min(U(DesignW), FMath::Max(Room, 1.f)), Bottom));
	HudPanel(Box);
	const float TX = Box.Min.X + U(18.f), TY = Box.Min.Y + U(12.f);
	const int32 Ships = Harbours->CountShips(Hb.Team);
	const int32 Queued = Harbours->CountQueued(Hb.Team);
	Icon(EVLIcon::Shield, TX, TY, U(42.f), FLinearColor::White, !bMine);
	Text(bMine ? TEXT("Harbour") : TEXT("Enemy Harbour"), TX + U(52.f), TY - U(2.f), U(22.f), bMine ? GoldBright : FLinearColor(1.f, 0.55f, 0.45f, 1.f), AlignLeft, Bold);
	Text(bMine ? FString::Printf(TEXT("Ships: %d%s / %d  -  build new ones, repair hulls lying within %.0f m"), Ships, Queued > 0 ? *FString::Printf(TEXT(" + %d on order"), Queued) : TEXT(""),
			UVLHarbours::MaxShips, UVLHarbours::Reach() / 100.f)
		: FString(TEXT("The enemy builds and mends its ships here")), TX + U(52.f), TY + U(25.f), U(14.f), DimInk);
	if (!bMine)
	{
		return true;
	}

	// Buy: a button for each kind of ship it sells (UVLHarbours::Offers), stacked on the right where the ship panel has
	// Unload; the troop ship's says Replace when the side has no ship left
	const TArray<FVLShipOffer>& Offers = UVLHarbours::Offers();
	const float RW = U(190.f), Gap = U(8.f);
	const FBox2D Col(FVector2D(Box.Max.X - U(16.f) - RW, Box.Min.Y + U(16.f)), FVector2D(Box.Max.X - U(16.f), Box.Max.Y - U(16.f)));
	const float SlotH = (Col.Max.Y - Col.Min.Y - Gap * (Offers.Num() - 1)) / FMath::Max(Offers.Num(), 1);
	const bool bTall = SlotH >= U(100.f);
	for (int32 o = 0; o < Offers.Num() && o < 4; ++o)
	{
		const FVLShipOffer& Of = Offers[o];
		const FBox2D R(FVector2D(Col.Min.X, Col.Min.Y + o * (SlotH + Gap)), FVector2D(Col.Max.X, Col.Min.Y + o * (SlotH + Gap) + SlotH));
		const EVLHarbourNo BuyNo = Harbours->CanBuy(SelIdx, Hb.Team, o);
		const bool bBuy = BuyNo == EVLHarbourNo::None;
		FBtn B = Button(R, o == 0 ? VLId::Ship + 3 : VLId::Ship + 6 + o, bBuy);
		if (!bBuy) { B.Hot *= 0.3f; }
		ButtonFrame(R, B, bBuy);
		const float Lift = B.bHeld ? U(1.f) : 0.f;
		const FVLCost Cost = Of.Cost;
		const bool bGold = !Battle || Battle->GetStock(Hb.Team, EVLRes::Gold) >= Cost.Gold;
		const bool bFood = !Battle || Battle->GetStock(Hb.Team, EVLRes::Food) >= Cost.Food;
		const bool bReplace = o == 0 && Ships == 0;
		const float IconS = bTall ? U(34.f) : FMath::Min(U(30.f), SlotH - U(14.f));
		Icon(EVLIcon::Shield, R.Min.X + U(14.f), R.Min.Y + (bTall ? U(16.f) : (SlotH - IconS) * 0.5f) + Lift, IconS, bBuy ? FLinearColor::White : FLinearColor(0.45f, 0.45f, 0.5f, 0.85f));
		const float LX = R.Min.X + (bTall ? U(62.f) : U(52.f));
		const float NameY = R.Min.Y + (bTall ? U(22.f) : U(4.f)), CostY = R.Min.Y + (bTall ? U(44.f) : U(21.f)), WhyY = bTall ? R.Max.Y - U(26.f) : R.Min.Y + U(37.f);
		Text(bReplace ? FString(TEXT("Replace ship")) : (Offers.Num() == 1 ? FString(TEXT("Buy ship")) : TEXT("Buy ") + Of.Name), LX, NameY + Lift, U(14.f), bBuy ? Parchment : DimInk, AlignLeft, Bold);
		float CX = LX;
		Icon(EVLIcon::Coin, CX, CostY + U(1.f) + Lift, U(16.f));
		CX += U(19.f) + Text(FString::Printf(TEXT("%d"), Cost.Gold), CX + U(19.f), CostY + Lift, U(14.f), bGold ? Gold : Refuse, AlignLeft, Bold) + U(8.f);
		if (Cost.Food > 0)
		{
			Icon(EVLIcon::Food, CX, CostY + U(1.f) + Lift, U(16.f));
			Text(FString::Printf(TEXT("%d"), Cost.Food), CX + U(19.f), CostY + Lift, U(14.f), bFood ? FoodColor : Refuse, AlignLeft, Bold);
		}
		Text(bBuy ? FString::Printf(TEXT("Click: built in %.0f s"), UVLHarbours::BuildTime(o)) : UVLHarbours::Why(BuyNo), bTall ? R.Min.X + U(10.f) : LX, WhyY + Lift, U(bTall ? 13.f : 12.f),
			bBuy ? DimInk : Refuse);
		if (B.bHover)
		{
			SetTooltip(R, bReplace ? FString(TEXT("Replace your troop ship")) : TEXT("Buy a ") + Of.Name.ToLower(), {
				Of.Blurb,
				FString::Printf(TEXT("%d gold + %d food, paid now. It is built here in %.0f s, one ship at a time (more wait their turn), then launched into a free slip (all taken: off the harbour, on open water)."),
					Cost.Gold, Cost.Food, UVLHarbours::BuildTime(o)),
				FString::Printf(TEXT("A side has %d ships at most, every kind together (the one it starts with and those on order included); %d of this kind."), UVLHarbours::MaxShips, Of.Cap),
				FString::Printf(TEXT("Cancel one on order: all of its price back while it waits, %.0f%% once it is being built."), UVLHarbours::CancelShare() * 100.f) });
		}
		if (B.bClicked && bBuy)
		{
			Click();
			Harbours->AskBuy(SelIdx, o);
		}
	}

	// Building: a row for each ship on order, the one being built first: its name, a bar, the seconds left (a waiting
	// one: until it is done), and Cancel (its tooltip: what it gives back)
	float RY = TY + U(52.f);
	if (OrderRows > 0)
	{
		Text(TEXT("Building"), TX, RY, U(14.f), GoldBright, AlignLeft, Bold);
		RY += U(26.f);
	}
	for (int32 k = 0; k < OrderRows; ++k, RY += U(26.f))
	{
		const FVLShipOrder& O = Orders[k];
		const FString Name = UVLHarbours::Offers().IsValidIndex(O.Offer) ? UVLHarbours::Offers()[O.Offer].Name : FString(TEXT("Ship"));
		Text(FString::Printf(TEXT("%d. %s"), k + 1, *Name), TX, RY, U(14.f), k == 0 ? Parchment : DimInk, AlignLeft, Bold);
		Meter(TX + U(124.f), RY + U(6.f), U(110.f), U(8.f), O.Frac, k == 0 ? GoldBright : FLinearColor(0.5f, 0.5f, 0.5f, 1.f));
		const float Left = Harbours->SecondsLeft(O);
		const FString State = O.Frac >= 1.f ? FString(TEXT("built: waits for a berth"))
			: (k == 0 ? FString::Printf(TEXT("%.0f s left"), FMath::CeilToFloat(Left)) : FString::Printf(TEXT("queued, ready in %.0f s"), FMath::CeilToFloat(Left)));
		Text(State, TX + U(242.f), RY, U(13.f), DimInk);
		const FVLCost Back = UVLHarbours::RefundOf(O);
		const FBox2D CB(FVector2D(TX + U(400.f), RY - U(3.f)), FVector2D(TX + U(500.f), RY + U(19.f)));
		const FBtn B = Button(CB, VLId::ShipCancel + k, true);
		ButtonFrame(CB, B, true);
		TextIn(CB, TEXT("Cancel"), U(13.f), Refuse, AlignCentre, Bold);
		if (B.bHover)
		{
			SetTooltip(CB, TEXT("Cancel this ship"), { FString::Printf(TEXT("%d gold + %d food back (%s)."), Back.Gold, Back.Food,
				O.Frac > 0.f ? *FString::Printf(TEXT("%.0f%%: its building has begun"), UVLHarbours::CancelShare() * 100.f) : TEXT("all of it: it has not begun")) });
		}
		if (B.bClicked)
		{
			Click();
			Harbours->AskCancel(SelIdx, O.Id);
		}
	}

	// Repair: a row for each of its ships lying within reach (three at most), its hull and the price to mend it
	TArray<AVLTroopShip*> Near;
	Harbours->ShipsInReach(SelIdx, Near);
	if (Near.Num() == 0)
	{
		Text(FString::Printf(TEXT("No ship of yours within %.0f m: sail one here to repair it."), UVLHarbours::Reach() / 100.f), TX, RY + U(4.f), U(14.f), DimInk);
	}
	const UVLFleet* Fleet = UVLFleet::Get(this);
	for (int32 i = 0; i < Near.Num() && i < 3; ++i, RY += U(26.f))
	{
		AVLTroopShip* Ship = Near[i];
		// its number among the side's ships afloat (the fleet's order)
		int32 Num = 0;
		if (Fleet)
		{
			for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
			{
				if (S.IsValid() && S->GetTeam() == Hb.Team && S->IsAfloat())
				{
					++Num;
					if (S.Get() == Ship)
					{
						break;
					}
				}
			}
		}
		const float Frac = Ship->GetHealthFrac();
		Text(FString::Printf(TEXT("%d. %s"), Num, Ship->KindName()), TX, RY, U(14.f), Parchment, AlignLeft, Bold);
		Meter(TX + U(104.f), RY + U(6.f), U(96.f), U(8.f), Frac, Health(Frac));
		Text(FString::Printf(TEXT("%d / %d"), FMath::CeilToInt(Ship->GetHealth()), FMath::RoundToInt(Ship->GetMaxHealth())), TX + U(206.f), RY, U(13.f), DimInk);
		const EVLHarbourNo No = Harbours->CanRepair(SelIdx, Hb.Team, Ship);
		if (No == EVLHarbourNo::NotDamaged)
		{
			Text(TEXT("Hull whole"), TX + U(290.f), RY, U(13.f), DimInk);
			continue;
		}
		const int32 Cost = UVLHarbours::RepairCost(Ship).Gold;
		const bool bOk = No == EVLHarbourNo::None;
		const FBox2D RB(FVector2D(TX + U(290.f), RY - U(3.f)), FVector2D(TX + U(400.f), RY + U(19.f)));
		const FBtn B = Button(RB, VLId::Ship + 4 + i, bOk);
		ButtonFrame(RB, B, bOk);
		Icon(EVLIcon::Coin, RB.Min.X + U(5.f), RB.Min.Y + U(3.f), U(15.f));
		TextIn(FBox2D(RB.Min + FVector2D(U(23.f), 0.f), RB.Max), FString::Printf(TEXT("Repair  %d"), Cost), U(13.f), bOk ? Gold : Refuse, AlignLeft, Bold);
		if (!bOk)
		{
			Text(UVLHarbours::Why(No), RB.Max.X + U(8.f), RY + U(1.f), U(12.f), Refuse);
		}
		if (B.bHover)
		{
			SetTooltip(RB, TEXT("Repair the hull"), { FString::Printf(TEXT("Pay %d gold: its hull is whole again at once (%.2f gold a point it lacks, at least %d)."), Cost,
				UVLHarbours::RepairGoldPerHp, UVLHarbours::RepairMinGold), FString::Printf(TEXT("Only for a ship lying within %.0f m of the harbour."), UVLHarbours::Reach() / 100.f) });
		}
		if (B.bClicked && bOk)
		{
			Click();
			Harbours->AskRepair(SelIdx, Ship);
		}
	}
	return true;
}
