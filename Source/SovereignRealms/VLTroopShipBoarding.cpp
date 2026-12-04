// THE DECK AS GROUND (2026-12-01, the owner: "Make the enemy ships a walkable surface area for both sides"; 2026-12-02:
// "Any troops can storm a boat if its capacity is enough ... they can take control of the boat if they kill all of the
// troops on it, and the color of the boat would change with a notification like 'the boat was captured'").
//
// A ship of ANY kind (the troop ship, the galleon, the Hulk, the scout boat) that lies landed (its gangplank out, lying
// still, afloat: CanStorm) has a deck troops of EITHER side can get onto and fight on:
//   - a foe's troops sent at it (the player's right click on it: any troops, UVLCommand::OrderChain; the swordsmen's and
//     King David's own fights and attack orders: a foe's unit aboard it is no longer out of a blade's reach,
//     UVLBattle::FindFoeIn, UVLSwordsmanCombat::OrderAttack) march to its gangplank, go up it at a run, and stand on its
//     deck as DECK HANDS (OrderStorm);
//   - ROOM: its side's soldiers aboard or coming and every deck hand together never exceed its GetCapacity()
//     (StormRoom): a full ship cannot be stormed, a scout boat with 2 aboard takes 3 boarders;
//   - the deck is walked in the ship's own space, at its own height, by ITS kind's deck (DeckWalk: the main deck, a stern
//     castle and a forecastle up their stairs where it has them). The hands ride with the hull (garrisoned in it and
//     attached to it, as everyone aboard), so they stand on the deck, never under it or in the water;
//   - on the deck every swordsman fights the nearest foe aboard: the ship's own swordsmen (King David among them) step
//     off their places to meet the boarders and go back to them once the deck is clear; archers (either side's) shoot
//     from where they stand, other troops just stand; its side's swordsmen ashore come up the gangplank to throw the
//     boarders off (and go down again 3 s after the last is gone). The blows are the swordsmen's own (AVLKing::Attack,
//     landing through HitDummies);
//   - CAPTURE: a boarder on the deck and nobody of the ship's side left aboard (on its places, its gangplank or its deck):
//     the ship is the boarders' side's (CaptureBy: its team, cloth and name; the boarders are its crew, seated as if they
//     had boarded; its old side's selection and fleet lose it; "The boat was captured" / "Our boat was captured");
//   - THE RULE WHEN IT LEAVES: the ship casts off (sails, or is no longer landed) or sinks: every boarder leaps ashore
//     at once by the gangplank's foot (they never ride along, and nobody is knocked into the sea). Those still on their
//     way to it are let go.
// vl.Deck.Log 1 (default): a line as each hand gets onto the deck and as each first fights there, and a record every
// 2 s while a fight goes on; 2: every swing.
#include "VLTroopShip.h"

#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLCommand.h"
#include "VLGalleon.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "VLSwordsmanCombat.h"
#include "VLTroopShipDeck.inl"
#include "VLGalleonDeck.inl"
#include "VLTransportDeck.inl"
#include "VLScoutBoatDeck.inl"

#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

namespace
{
	namespace Deck = VLTroopShipDeck;

	constexpr float HandNear = 380.f;       // a hand this near the gangplank's foot goes up it
	constexpr float HandEvery = 0.15f;      // seconds between two hands setting foot on it (at a run)
	constexpr float HandWalk = 480.f;       // cm a second up and down the gangplank
	constexpr float DeckRun = 330.f;        // cm a second across the deck
	constexpr float StrikeAt = 170.f;       // cm (on the deck) within which a blade there strikes (AVLKing::HitDummies: 240, 150 of height)
	constexpr float CloseTo = 125.f;        // ... and how near it steps in
	constexpr float Elbow = 75.f;           // two on the deck keep this far apart
	constexpr float SwingEvery = 1.25f;     // the swordsmen's beat (UVLSwordsmanCombat::SwingInterval)
	constexpr float IdleDown = 3.f;         // seconds the ship's own hands stay on a deck clear of foes

	TAutoConsoleVariable<int32> CVarDeckLog(TEXT("vl.Deck.Log"), 1,
		TEXT("Fights on a ship's deck (VLTroopShipBoarding.cpp): 1 a line as each hand gets aboard and first fights, a record every 2 s of a fight; 2 every swing; 0 none"));

	// ---- each kind's deck (cm, the ship's own space; the scripts' voxels are 12.5 cm and their y is turned round)

	/** The troop ship (troopship.py: CASTLE_X -46, FORE_X 58; the stern castle's stairs on the -Y side, the forecastle's on +Y). */
	FVLDeckWalk TroopShipWalk()
	{
		FVLDeckWalk W;
		W.MainZ = Deck::GateZ;
		W.MainHalfY = 245.f;
		W.bStern = true;
		W.SternFront = -575.f; W.SternZ = Deck::Stern[0].Z; W.SternMinX = -990.f; W.SternHalfY = 250.f;
		W.SternStairY = -165.f; W.SternStairLo = -455.f; W.SternFoot = FVector2D(-430.f, -215.f); W.SternTop = FVector2D(-610.f, -215.f);
		W.bFore = true;
		W.ForeAft = 725.f; W.ForeZ = Deck::Fore[0].Z; W.ForeMaxX = 960.f; W.ForeHalfY = 195.f; W.ForeNarrowX = 850.f; W.ForeNarrowHalfY = 140.f;
		W.ForeStairY = 130.f; W.ForeStairLo = 645.f; W.ForeFoot = FVector2D(625.f, 180.f); W.ForeTop = FVector2D(755.f, 180.f);
		W.MastX = 87.f; W.MastHalf = 55.f;
		return W;
	}

	/** The galleon (galleon.py: CASTLE_X -44, CASTLE_Z 34, its stairs y 14..22 from x -34 up to -44; no forecastle, the
	 *  main deck runs to the bow; the main mast x 8..14, the mizzen on the castle x -72..-68). */
	FVLDeckWalk GalleonWalk()
	{
		FVLDeckWalk W;
		W.MainZ = VLGalleonDeck::Main[0].Z;
		W.MainHalfY = 270.f;
		W.MainX1 = 860.f; W.BowX = 700.f; W.BowHalfY = 150.f;
		W.bStern = true;
		W.SternFront = -550.f; W.SternZ = VLGalleonDeck::Stern[0].Z; W.SternMinX = -1015.f; W.SternHalfY = 260.f;
		W.SternStairY = -170.f; W.SternStairLo = -405.f; W.SternFoot = FVector2D(-380.f, -225.f); W.SternTop = FVector2D(-585.f, -225.f);
		W.MizzenX = -875.f; W.MizzenHalf = 50.f;
		W.MastX = 137.5f; W.MastHalf = 60.f;
		return W;
	}

	/** The Hulk (transport.py: CASTLE_X -52, CASTLE_Z 30, its stairs y 16..25 from x -44 up to -52; one long main deck to
	 *  the bow; the mast x 4..10). */
	FVLDeckWalk HulkWalk()
	{
		FVLDeckWalk W;
		W.MainZ = VLTransportDeck::GateZ;
		W.MainHalfY = 295.f;
		W.MainX1 = 820.f; W.BowX = 680.f; W.BowHalfY = 200.f;
		W.bStern = true;
		W.SternFront = -650.f; W.SternZ = VLTransportDeck::Stern[0].Z; W.SternMinX = -1015.f; W.SternHalfY = 280.f;
		W.SternStairY = -195.f; W.SternStairLo = -530.f; W.SternFoot = FVector2D(-505.f, -255.f); W.SternTop = FVector2D(-685.f, -255.f);
		W.MastX = 87.5f; W.MastHalf = 60.f;
		return W;
	}

	/** The scout boat (scoutboat.py: one open deck aft of the mast, x 6..10; the cabin before it, no castles). */
	FVLDeckWalk ScoutBoatWalk()
	{
		FVLDeckWalk W;
		W.MainZ = VLScoutBoatDeck::GateZ;
		W.MainHalfY = 100.f;
		W.MainX0 = -400.f; W.MainX1 = 45.f;
		return W;
	}
}

// ------------------------------------------------------------------------------------------------ the deck's plan

const FVLDeckWalk& AVLTroopShip::DeckWalk() const
{
	static const FVLDeckWalk KindWalks[4] = { TroopShipWalk(), GalleonWalk(), HulkWalk(), ScoutBoatWalk() };
	const uint8 Kind = ShipKind();
	return KindWalks[Kind < 4 ? Kind : 0];
}

float AVLTroopShip::DeckZ(const FVector2D& L) const
{
	const FVLDeckWalk& W = DeckWalk();
	if (W.bStern && L.X < W.SternFront)
	{
		return W.SternZ;
	}
	if (W.bFore && L.X >= W.ForeAft)
	{
		return W.ForeZ;
	}
	if (W.bStern && L.Y < W.SternStairY && L.X < W.SternStairLo)
	{
		return FMath::Lerp(W.MainZ, W.SternZ, FMath::Clamp((W.SternStairLo - L.X) / (W.SternStairLo - W.SternFront), 0.f, 1.f));
	}
	if (W.bFore && L.Y > W.ForeStairY && L.X > W.ForeStairLo)
	{
		return FMath::Lerp(W.MainZ, W.ForeZ, FMath::Clamp((L.X - W.ForeStairLo) / (W.ForeAft - W.ForeStairLo), 0.f, 1.f));
	}
	return W.MainZ;
}

int32 AVLTroopShip::DeckLevel(const FVector2D& L) const
{
	const FVLDeckWalk& W = DeckWalk();
	return W.bStern && L.X < W.SternFront ? 2 : (W.bFore && L.X >= W.ForeAft ? 1 : 0);
}

FVector2D AVLTroopShip::DeckWay(const FVector2D& From, const FVector2D& To) const
{
	const FVLDeckWalk& W = DeckWalk();
	const int32 A = DeckLevel(From), B = DeckLevel(To);
	if (A == B)
	{
		return To;
	}
	if (A == 2)
	{
		return (From.Y < W.SternStairY && From.X > W.SternTop.X - 20.f) ? W.SternFoot : W.SternTop;
	}
	if (A == 1)
	{
		return (From.Y > W.ForeStairY && From.X < W.ForeTop.X + 20.f) ? W.ForeFoot : W.ForeTop;
	}
	if (B == 2)
	{
		return (From.Y < W.SternStairY && From.X < W.SternFoot.X + 20.f) ? W.SternTop : W.SternFoot;
	}
	return (From.Y > W.ForeStairY && From.X > W.ForeFoot.X - 20.f) ? W.ForeTop : W.ForeFoot;
}

FVector2D AVLTroopShip::DeckClamp(const FVector2D& Was, FVector2D P) const
{
	const FVLDeckWalk& W = DeckWalk();
	const int32 From = DeckLevel(Was);
	int32 To = DeckLevel(P);
	if (From != To)
	{
		// onto or off a castle only by its stairs
		const bool bStern = From == 2 || To == 2, bFore = From == 1 || To == 1;
		const bool bStairs = bStern && !bFore ? (P.Y < W.SternStairY && Was.Y < W.SternStairY) : (bFore && !bStern ? (P.Y > W.ForeStairY && Was.Y > W.ForeStairY) : false);
		if (!bStairs)
		{
			P.X = Was.X;
			To = From;
		}
	}
	auto RoundMast = [&P](float X, float Half)
	{
		if (Half > 0.f && FMath::Abs(P.X - X) < Half && FMath::Abs(P.Y) < Half)
		{
			P.Y = (P.Y >= 0.f ? 1.f : -1.f) * Half;     // (round the mast)
		}
	};
	if (To == 2)
	{
		P.X = FMath::Max(P.X, W.SternMinX);
		P.Y = FMath::Clamp(P.Y, -W.SternHalfY, W.SternHalfY);
		RoundMast(W.MizzenX, W.MizzenHalf);
	}
	else if (To == 1)
	{
		P.X = FMath::Min(P.X, W.ForeMaxX);
		const float H = P.X < W.ForeNarrowX ? W.ForeHalfY : W.ForeNarrowHalfY;
		P.Y = FMath::Clamp(P.Y, -H, H);
	}
	else
	{
		P.X = FMath::Clamp(P.X, W.MainX0, W.MainX1);
		const float H = P.X > W.BowX ? W.BowHalfY : W.MainHalfY;
		P.Y = FMath::Clamp(P.Y, -H, H);
		RoundMast(W.MastX, W.MastHalf);
	}
	return P;
}

FVector AVLTroopShip::DeckWorld(const FVector2D& L) const
{
	return Hull->GetComponentTransform().TransformPosition(FVector(L.X, L.Y, DeckZ(L)));
}

FVector2D AVLTroopShip::DeckLocal(const FVector& World) const
{
	return FVector2D(Hull->GetComponentTransform().InverseTransformPosition(World));
}

FVector2D AVLTroopShip::EntryLocal() const
{
	return FVector2D(PlankGateX(0), LandSide * (Plan().GateY - 95.f));
}

// ------------------------------------------------------------------------------------------------ who can storm it

bool AVLTroopShip::CanStorm() const
{
	return HasAuthority() && bLanded && !IsSailing() && IsAfloat();       // (every kind since 2026-12-02: each by its own deck)
}

bool AVLTroopShip::OnOpenDeck(const AVLKing* Unit)
{
	const AVLTroopShip* Ship = Of(Unit);
	return Ship && Unit->IsAlive() && Ship->CanStorm();
}

AVLTroopShip* AVLTroopShip::StormTarget(const AActor* Target, int32 ByTeam)
{
	if (const AVLTroopShip* Ship = Cast<AVLTroopShip>(Target))
	{
		return Ship->Team != ByTeam && ByTeam >= 0 && Ship->CanStorm() ? const_cast<AVLTroopShip*>(Ship) : nullptr;
	}
	const AVLKing* Foe = Cast<AVLKing>(Target);
	if (Foe && Foe->Team != ByTeam && Foe->Team >= 0 && OnOpenDeck(Foe))
	{
		return Of(Foe);
	}
	return nullptr;
}

int32 AVLTroopShip::HandOf(const AVLKing* Unit) const
{
	return Hands.IndexOfByPredicate([Unit](const FHand& H) { return H.Unit.Get() == Unit; });
}

int32 AVLTroopShip::NumHands(int32 OfTeam, bool bOnDeckOnly) const
{
	int32 N = 0;
	for (const FHand& H : Hands)
	{
		const AVLKing* U = H.Unit.Get();
		N += (U && (OfTeam < 0 || U->Team == OfTeam) && (!bOnDeckOnly || H.Stage == 2)) ? 1 : 0;
	}
	return N;
}

int32 AVLTroopShip::StormRoom() const
{
	// its side's soldiers aboard or on their way aboard (a hero on a stern castle takes no soldier's place), and every
	// deck hand of either side
	int32 N = 0;
	for (const FPlace& P : Places)
	{
		const AVLKing* U = P.Unit.Get();
		N += (U && U->IsAlive() && P.Kind != 2) ? 1 : 0;
	}
	for (const FHand& H : Hands)
	{
		const AVLKing* U = H.Unit.Get();
		N += (U && U->IsAlive()) ? 1 : 0;
	}
	return FMath::Max(GetCapacity() - N, 0);
}

int32 AVLTroopShip::OrderStorm(TArray<AVLKing*>& Units, bool bRun)
{
	UVLCommand* Command = UVLCommand::Get(this);
	if (!Command || !CanStorm())
	{
		return 0;
	}
	const UVLGrid* Grid = UVLGrid::Get(this);
	const bool bBoarders = Hands.ContainsByPredicate([this](const FHand& H) { return H.Unit.IsValid() && H.Unit->Team != Team; });
	TArray<AVLKing*> Taken, Fresh;
	int32 NoRoom = 0;
	for (AVLKing* U : Units)
	{
		// (2026-12-02: any troops; a catapult takes no deck)
		if (!U || !U->IsAlive() || U->IsSiege() || U->IsGarrisoned() || U->bTowerGuard || U->bAmbient || U->IsPlayerControlled() || Taken.Contains(U))
		{
			continue;
		}
		if (HandOf(U) != INDEX_NONE)
		{
			Taken.Add(U);           // (on its way already)
			continue;
		}
		if ((U->Team == Team && !bBoarders) || (Grid && Grid->IsBuilt() && !Grid->SameLand(U->GetFeet(), LandPoint)))
		{
			continue;               // (its own ship with no boarders on it; no way to it by land)
		}
		if (StormRoom() <= 0)
		{
			++NoRoom;               // (no more room aboard: boarders and those of its side together, its capacity)
			continue;
		}
		if (UVLSwordsmanCombat* Sword = UVLSwordsmanCombat::For(U, false))
		{
			Sword->Stop();
		}
		FHand H;
		H.Unit = U;
		Hands.Add(H);
		Taken.Add(U);
		Fresh.Add(U);
	}
	if (Fresh.Num() > 0)
	{
		Command->OrderMove(Fresh, LandPoint, bRun, EVLFormation::Column);
		for (AVLKing* U : Fresh)
		{
			U->PendingGarrison = this;      // (OrderMove ends whatever it was walking to: this is its errand now)
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: %d %s storm %s (%s, team %d) by its gangplank at %s (%d hands of theirs on it or coming; room left %d of %d, %d turned away)"), Fresh.Num(),
			Fresh[0]->Team == Team ? TEXT("of its own side go up to throw the boarders off") : TEXT("foe(s)"), *GetName(), KindName(), Team, *LandPoint.ToCompactString(), NumHands(Fresh[0]->Team),
			StormRoom(), GetCapacity(), NoRoom);
	}
	else if (NoRoom > 0)
	{
		const int32 By = Units[0] ? Units[0]->Team : -1;
		UVLBattle* Battle = UVLBattle::Get(this);
		if (Battle && By >= 0 && By != Team && !Command->bOwnFight && (By == UVLBattle::Mine() || Battle->IsHuman(By)))      // (an order, not their own fights)
		{
			const FVector At = GetActorLocation();
			Battle->PushAlertTo(By, TEXT("The boat is full: no room aboard to storm it"), EVLAlert::Info, &At);
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: no room to storm %s (%s, team %d): %d turned away (capacity %d)"), *GetName(), KindName(), Team, NoRoom, GetCapacity());
	}
	Units.RemoveAll([&Taken](const AVLKing* U) { return Taken.Contains(U); });
	return Taken.Num();
}

// ------------------------------------------------------------------------------------------------ on and off the deck

FVector AVLTroopShip::ShoreSpot(const AVLKing* Unit) const
{
	const FVector Foot = HandLand.IsZero() ? LandPoint : HandLand;
	FVector Inland = (Foot - GateWorld(LandSide)).GetSafeNormal2D();
	if (Inland.IsNearlyZero())
	{
		Inland = FVector(1.f, 0.f, 0.f);
	}
	UVLGrid* Grid = UVLGrid::Get(this);
	if (!Grid || !Grid->EnsureBuilt())
	{
		return Foot;
	}
	int32 Down = 0;
	if (const UVLBattle* Battle = UVLBattle::Get(this))
	{
		for (const AVLKing* Other : Battle->AllUnits())
		{
			Down += (Other != Unit && Other->IsAlive() && !Other->GarrisonIn.IsValid() && FVector::Dist2D(Other->GetFeet(), Foot) < 420.f) ? 1 : 0;
		}
	}
	const FVector Side(-Inland.Y, Inland.X, 0.f);
	TArray<FVector2D> Spots;
	TArray<FVector> Fitted;
	for (int32 i = 0; i <= Down; ++i)
	{
		Spots.Add(FVector2D(Foot + Inland * (80.f + (i / 3) * 110.f) + Side * (((i % 3) - 1) * 110.f)));
	}
	Grid->FitSlots(Foot, Spots, Fitted);
	return Fitted.Num() > 0 ? Fitted.Last() : Foot;
}

void AVLTroopShip::HandAshore(int32 Index, bool bWalk)
{
	if (!Hands.IsValidIndex(Index))
	{
		return;
	}
	FHand& H = Hands[Index];
	AVLKing* U = H.Unit.Get();
	if (!U || U->IsDead())
	{
		if (U && U->GetAttachParentActor() == this)
		{
			Fallen.AddUnique(U);        // (the body lies on the deck, riding with it, until it is gone: VLTroopShipDeckFrame.cpp)
		}
		if (U && U->GarrisonIn.Get() == this)
		{
			U->GarrisonIn = nullptr;
		}
		Hands.RemoveAt(Index);
		return;
	}
	if (H.Stage == 0)
	{
		if (U->PendingGarrison.Get() == this)
		{
			U->PendingGarrison = nullptr;
			U->StopOrder();
		}
		Hands.RemoveAt(Index);
		return;
	}
	if (bWalk && CanStorm())
	{
		if (H.Stage == 2)
		{
			H.Stage = 3;
			H.T = 0.f;
			H.Shore = ShoreSpot(U);
		}
		return;                     // (down the gangplank: TickHandWalks lets it go at its foot)
	}
	const FVector Spot = ShoreSpot(U);
	const FVector Away = Spot - GetActorLocation();
	Release(U, Spot, Away.Rotation().Yaw);
	Hands.RemoveAt(Index);
}

void AVLTroopShip::HandsAshore()
{
	const int32 N = Hands.Num();
	for (int32 i = Hands.Num() - 1; i >= 0; --i)
	{
		HandAshore(i, false);
	}
	if (N > 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s casts off or goes down: its %d deck hand(s) leap ashore at %s"), *GetName(), N, *HandLand.ToCompactString());
	}
}

void AVLTroopShip::HandWalkPoints(const FHand& H, FVector Out[4]) const
{
	// (the deck frame: in the hull's own space; the shore and the gangplank's foot where they lie, as the hull lies now)
	const FVLShipPlan& P = Plan();
	const FTransform& Xf = Hull->GetComponentTransform();
	const FVector Gate(PlankGateX(0), LandSide * (P.GateY - 40.f), P.GateZ);
	const FVector On(H.Local, DeckZ(H.Local));
	const FVector Foot = Xf.InverseTransformPosition(LandPoint);
	const FVector Shore = Xf.InverseTransformPosition(H.Shore);
	if (H.Stage == 3)
	{
		Out[0] = On;
		Out[1] = Gate;
		Out[2] = Foot;
		Out[3] = Shore;
	}
	else
	{
		Out[0] = Shore;
		Out[1] = Foot;
		Out[2] = Gate;
		Out[3] = On;
	}
}

void AVLTroopShip::TickHandWalks(float Dt)
{
	HandClock += Dt;
	UVLCommand* Command = UVLCommand::Get(this);
	for (int32 i = 0; i < Hands.Num(); ++i)
	{
		FHand& H = Hands[i];
		AVLKing* U = H.Unit.Get();
		if (H.Stage == 0)
		{
			if (FVector::Dist2D(U->GetFeet(), LandPoint) < HandNear)
			{
				if (HandClock < HandEvery)
				{
					continue;
				}
				// onto the gangplank: the ship carries it from here (garrisoned, riding the hull, its movement off)
				HandClock = 0.f;
				U->StopOrder();
				U->ClearQueue();
				U->PendingGarrison = nullptr;
				U->GarrisonIn = this;
				DeckEnter(U);           // (the ship's frame: VLTroopShipDeckFrame.cpp)
				H.Stage = 1;
				H.T = 0.f;
				H.Shore = U->GetFeet();
				const FVector2D Entry = EntryLocal();
				H.Local = DeckClamp(Entry, Entry + FVector2D(FMath::FRandRange(-80.f, 80.f), -float(LandSide) * FMath::FRandRange(0.f, 80.f)));
			}
			else if (!U->HasOrder() && Command)
			{
				// it formed up short of the gangplank, or was pushed off its way: on to its foot
				Command->OrderMove({ U }, LandPoint, true, EVLFormation::Loose);
				U->PendingGarrison = this;
			}
			continue;
		}
		if (H.Stage == 2)
		{
			if (U->HasOrder())
			{
				U->StopOrder();     // (an order that reached it on the deck: it stays where the fight is)
				U->ClearQueue();
			}
			continue;
		}
		// up or down the gangplank, at a run
		FVector P[4];
		HandWalkPoints(H, P);
		const float L[3] = { float(FVector::Dist(P[0], P[1])), float(FVector::Dist(P[1], P[2])), float(FVector::Dist(P[2], P[3])) };
		H.T += HandWalk * Dt;
		float S = H.T;
		int32 Leg = 0;
		while (Leg < 2 && S > L[Leg])
		{
			S -= L[Leg++];
		}
		if (Leg == 2 && S >= L[2])
		{
			if (H.Stage == 3)
			{
				const FVector Shore = H.Shore;
				Release(U, Shore, Hull->GetComponentTransform().TransformVectorNoScale(P[3] - P[2]).Rotation().Yaw);
				Hands.RemoveAt(i--);
				continue;
			}
			H.Stage = 2;
			DeckPut(U, P[3], DeckYawOf(U));
			if (CVarDeckLog.GetValueOnGameThread() > 0)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s (team %d) is on the deck of %s (%s, team %d): feet at z %.0f, the deck %.0f over the waterline %.0f"), *U->GetDisplayName(), U->Team, *GetName(), KindName(), Team,
					U->GetFeet().Z, DeckZ(H.Local), GetActorLocation().Z);
			}
			continue;
		}
		const FVector At = FMath::Lerp(P[Leg], P[Leg + 1], L[Leg] > 1.f ? S / L[Leg] : 1.f);
		const FVector Way = P[Leg + 1] - P[Leg];
		const float Yaw = Way.SizeSquared2D() > 1.f ? Way.Rotation().Yaw : DeckYawOf(U);
		DeckPut(U, At, Yaw, Way.GetSafeNormal() * HandWalk);     // (its running pose)
	}
}

// ------------------------------------------------------------------------------------------------ the fight on the deck

void AVLTroopShip::DeckFight(float Dt)
{
	UVLBattle* Battle = UVLBattle::Get(this);
	if (!Battle || Dt <= 0.f)
	{
		return;
	}
	struct FMan
	{
		AVLKing* U;
		FVector2D* L;
		double* Ready;
		bool* Fresh;
		bool* Engaged;
		int32 Place;
		int32 Hand;
		bool bFighter;
		FVector2D Was;
		bool bRider;        // (2026-12-02) walked by its player (the deck frame, VLTroopShipDeckFrame.cpp): a foe to strike, never moved here
		float Yaw;          // facing, the hull's own space
		float WasYaw;
	};
	TArray<FMan, TInlineAllocator<64>> Men;
	for (int32 i = 0; i < Places.Num(); ++i)
	{
		const FPlace& P = Places[i];
		FFoot& F = DeckFeet[i];
		AVLKing* U = P.Unit.Get();
		const bool bOn = U && P.bAboard && U->IsAlive() && U->GarrisonIn.Get() == this && !Walks.ContainsByPredicate([U](const FWalk& W) { return W.Unit.Get() == U; });
		if (!bOn)
		{
			F = FFoot();
			continue;
		}
		if (!F.bOff)
		{
			F.Local = FVector2D(P.Local);
		}
		const bool bRider = IsRider(U);
		const float Yaw = DeckYawOf(U);
		Men.Add({ U, &F.Local, &F.ReadyAt, &F.bFresh, &F.bEngaged, i, INDEX_NONE, !bRider && UVLSwordsmanCombat::CanFight(U), F.Local, bRider, Yaw, Yaw });
	}
	bool bBoarders = false;
	for (int32 i = 0; i < Hands.Num(); ++i)
	{
		FHand& H = Hands[i];
		AVLKing* U = H.Unit.Get();
		if (H.Stage == 2 && U && U->IsAlive())
		{
			// (a boarder that is no swordsman stands where it came aboard: an archer shoots from there)
			const bool bRider = IsRider(U);
			const float Yaw = DeckYawOf(U);
			Men.Add({ U, &H.Local, &H.ReadyAt, &H.bFresh, &H.bEngaged, INDEX_NONE, i, !bRider && UVLSwordsmanCombat::CanFight(U), H.Local, bRider, Yaw, Yaw });
			bBoarders |= U->Team != Team;
		}
	}
	if (!bBoarders && !DeckFeet.ContainsByPredicate([](const FFoot& F) { return F.bOff; }) && Hands.Num() == 0)
	{
		return;             // (a quiet deck: everyone at its place)
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const int32 Log = CVarDeckLog.GetValueOnGameThread();
	TArray<int32, TInlineAllocator<8>> Down;        // the ship's own hands, going down again
	for (int32 m = 0; m < Men.Num(); ++m)
	{
		FMan& M = Men[m];
		if (M.bRider || (!M.bFighter && (M.Place == INDEX_NONE || !DeckFeet[M.Place].bOff)))
		{
			continue;               // (an archer shoots from where it stands; a Builder stays put; one off its place walks home)
		}
		// the nearest foe on the deck (on another level: as if further, by its stairs)
		int32 Foe = INDEX_NONE;
		float Best = 1e9f;
		for (int32 o = 0; o < Men.Num() && M.bFighter; ++o)
		{
			if (o != m && Battle->IsHostile(Men[o].U, M.U->Team))
			{
				const float C = float(FVector2D::Distance(*M.L, *Men[o].L)) + (DeckLevel(*M.L) != DeckLevel(*Men[o].L) ? 400.f : 0.f);
				if (C < Best)
				{
					Best = C;
					Foe = o;
				}
			}
		}
		FVector2D Goal = *M.L, Face = FVector2D::ZeroVector;
		float Stop = 0.f;
		bool bStrike = false;
		if (Foe != INDEX_NONE)
		{
			const FVector2D T = *Men[Foe].L;
			const float D = float(FVector2D::Distance(*M.L, T));
			if (DeckLevel(*M.L) == DeckLevel(T) && FMath::Abs(DeckZ(*M.L) - DeckZ(T)) < 100.f && D <= StrikeAt)
			{
				bStrike = true;
				Face = T - *M.L;
			}
			else
			{
				Goal = DeckWay(*M.L, T);
				Stop = Goal.Equals(T, 1.f) ? CloseTo : 0.f;
				Face = Goal - *M.L;
			}
			if (!*M.Engaged && Log > 0)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("deck: %s (team %d) fights %s on the deck of %s (%.0f cm off; feet z %.0f and %.0f)"), *M.U->GetDisplayName(), M.U->Team, *Men[Foe].U->GetDisplayName(), *GetName(), D,
					M.U->GetFeet().Z, Men[Foe].U->GetFeet().Z);
			}
			*M.Engaged = true;
			if (M.Hand != INDEX_NONE)
			{
				Hands[M.Hand].Idle = 0.f;
			}
		}
		else if (M.Place != INDEX_NONE)
		{
			// the deck clear: back to its place
			*M.Engaged = false;
			FFoot& F = DeckFeet[M.Place];
			const FVector2D Home(Places[M.Place].Local);
			if (F.bOff)
			{
				if (FVector2D::Distance(*M.L, Home) < 12.f)
				{
					F.bOff = false;
					*M.L = Home;
					M.Yaw = 0.f;        // (facing the bow, as seated)
					M.WasYaw = 1e9f;    // (put there below)
				}
				else
				{
					Goal = DeckWay(*M.L, Home);
					Face = Goal - *M.L;
				}
			}
		}
		else if (M.U->Team != Team)
		{
			// a boarder with nobody of the ship's side left on the deck: the ship is about to be theirs (TryCapture)
			*M.Engaged = false;
		}
		else
		{
			// one of its own side come up to throw the boarders off: the deck is clear, down again after a while
			FHand& H = Hands[M.Hand];
			H.Idle += Dt;
			if (H.Idle > IdleDown)
			{
				Down.Add(M.Hand);
			}
		}
		// a step across the deck
		const FVector2D Dir = Goal - *M.L;
		const float Len = float(Dir.Size());
		const float Step = FMath::Min(DeckRun * Dt, FMath::Max(Len - Stop, 0.f));
		if (Len > 1.f && Step > 0.5f)
		{
			*M.L = DeckClamp(*M.L, *M.L + Dir / Len * Step);
			if (M.Place != INDEX_NONE)
			{
				DeckFeet[M.Place].bOff = true;
			}
		}
		// face it, and swing on the troop's beat
		if (!Face.IsNearlyZero())
		{
			// (in the hull's own space: the ship's turn turns him with it)
			const float Want = FVector(Face.X, Face.Y, 0.f).Rotation().Yaw;
			const float Yaw = FMath::FixedTurn(M.Yaw, Want, 720.f * Dt);
			M.Yaw = Yaw;
			if (bStrike)
			{
				if (*M.Fresh)
				{
					*M.Fresh = false;
					*M.Ready = FMath::Max(*M.Ready, Now + FMath::FRandRange(0.05f, 0.45f));
				}
				if (Now >= *M.Ready && FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw, Want)) <= 30.f)
				{
					*M.Ready = Now + SwingEvery * (1.f + FMath::FRandRange(-0.15f, 0.15f));
					M.U->Attack();
					++DeckSwings;
					if (Log > 1)
					{
						UE_LOG(LogSovereignRealms, Log, TEXT("deck: %s swings at %s"), *M.U->GetDisplayName(), Foe != INDEX_NONE ? *Men[Foe].U->GetDisplayName() : TEXT("the hull"));
					}
				}
			}
		}
	}
	// elbow room (on one level; those at their places stand fast)
	for (int32 a = 0; a < Men.Num(); ++a)
	{
		for (int32 b = a + 1; b < Men.Num(); ++b)
		{
			FMan& A = Men[a];
			FMan& B = Men[b];
			const bool bMoveA = !A.bRider && (A.Hand != INDEX_NONE || (A.Place != INDEX_NONE && DeckFeet[A.Place].bOff));
			const bool bMoveB = !B.bRider && (B.Hand != INDEX_NONE || (B.Place != INDEX_NONE && DeckFeet[B.Place].bOff));
			if ((!bMoveA && !bMoveB) || DeckLevel(*A.L) != DeckLevel(*B.L))
			{
				continue;
			}
			FVector2D D = *B.L - *A.L;
			const float Gap = float(D.Size());
			if (Gap >= Elbow)
			{
				continue;
			}
			D = Gap > 1.f ? D / Gap : FVector2D(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f)).GetSafeNormal();
			const float Push = Elbow - Gap;
			const float ShareA = bMoveA && bMoveB ? 0.5f : (bMoveA ? 1.f : 0.f);
			if (bMoveA)
			{
				*A.L = DeckClamp(*A.L, *A.L - D * Push * ShareA);
			}
			if (bMoveB)
			{
				*B.L = DeckClamp(*B.L, *B.L + D * Push * (1.f - ShareA));
			}
		}
	}
	// where they stand now: in the deck frame (DeckPut: the hull's own space, on the deck's own height; the walk drawn
	// from the step), never in the world
	for (const FMan& M : Men)
	{
		if (M.bRider)
		{
			continue;           // (walked by its player: TickRider)
		}
		if (M.L->Equals(M.Was, 0.1f) && FMath::IsNearlyEqual(M.Yaw, M.WasYaw, 0.01f))
		{
			M.U->GetCharacterMovement()->Velocity = FVector::ZeroVector;
			continue;
		}
		const FVector From(M.Was.X, M.Was.Y, DeckZ(M.Was));
		const FVector To(M.L->X, M.L->Y, DeckZ(*M.L));
		DeckPut(M.U, To, M.Yaw, ((To - From) / Dt).GetClampedToMaxSize(DeckRun * 1.2f));
	}
	Down.Sort([](int32 A, int32 B) { return A > B; });
	for (const int32 i : Down)
	{
		HandAshore(i, true);
	}
}

// ------------------------------------------------------------------------------------------------ the capture

void AVLTroopShip::TryCapture()
{
	if (!CanStorm())
	{
		return;
	}
	int32 Foe = -1;
	for (const FHand& H : Hands)
	{
		const AVLKing* U = H.Unit.Get();
		if (!U || !U->IsAlive())
		{
			continue;
		}
		if (U->Team == Team)
		{
			if (H.Stage > 0)
			{
				return;         // (one of its side on its gangplank or its deck)
			}
			continue;
		}
		if (H.Stage == 2 && U->Team >= 0)
		{
			Foe = U->Team;
		}
	}
	if (Foe < 0)
	{
		return;                 // (no boarder on the deck yet)
	}
	for (const FPlace& P : Places)
	{
		const AVLKing* U = P.Unit.Get();
		if (U && P.bAboard && U->IsAlive() && U->GarrisonIn.Get() == this)
		{
			return;             // (one of its side aboard: at its place, or on the gangplank)
		}
	}
	CaptureBy(Foe);
}

void AVLTroopShip::CaptureBy(int32 NewTeam)
{
	if (!HasAuthority() || NewTeam == Team || NewTeam < 0 || !IsAfloat())
	{
		return;
	}
	const int32 OldTeam = Team;
	// its old side's places: those on their way aboard go about their business, its fallen let go of the hull, anyone
	// still aboard (only vl.Ship capture takes a ship with defenders) leaps ashore
	for (FPlace& P : Places)
	{
		if (AVLKing* U = P.Unit.Get())
		{
			if (U->PendingGarrison.Get() == this)
			{
				U->PendingGarrison = nullptr;
				if (U->IsAlive())
				{
					U->StopOrder();
				}
			}
			if (U->GarrisonIn.Get() == this || U->GetAttachParentActor() == this)
			{
				if (U->IsAlive())
				{
					const FVector Spot = ShoreSpot(U);
					Release(U, Spot, (Spot - GetActorLocation()).Rotation().Yaw);
				}
				else
				{
					Fallen.AddUnique(U);        // (the body lies on the deck until it is gone)
					U->GarrisonIn = nullptr;
				}
			}
		}
		P.Unit = nullptr;
		P.bAboard = false;
	}
	Walks.Reset();
	Landing.Reset();
	DeckFeet.Init(FFoot(), Places.Num());
	// the deck hands: the new side's on the deck (or its gangplank) are its crew; those still on their way stop; the old
	// side's on their way to throw the boarders off now storm it (they are its foes)
	TArray<AVLKing*> Crew;
	for (int32 i = Hands.Num() - 1; i >= 0; --i)
	{
		AVLKing* U = Hands[i].Unit.Get();
		if (!U || U->IsDead() || (U->Team != NewTeam && Hands[i].Stage > 0))
		{
			HandAshore(i, false);
			continue;
		}
		if (U->Team != NewTeam)
		{
			continue;
		}
		if (Hands[i].Stage == 0)
		{
			if (U->PendingGarrison.Get() == this)
			{
				U->PendingGarrison = nullptr;
				U->StopOrder();
			}
		}
		else
		{
			Crew.Add(U);
		}
		Hands.RemoveAt(i);
	}
	// it changes side: its course, a galleon's mark, its cloth, its name, the old side's selection (SetTeam)
	ClearCourse();
	bCanDock = false;
	if (AVLGalleon* Galleon = Cast<AVLGalleon>(this))
	{
		Galleon->ClearMark();
	}
	SetTeam(NewTeam);
	// the boarders are its crew now, each at a place of its own as if it had come aboard by the gangplank
	int32 Seated = 0;
	for (AVLKing* U : Crew)
	{
		const int32 Place = FreePlace(U);
		if (Place == INDEX_NONE)
		{
			const FVector Spot = ShoreSpot(U);
			Release(U, Spot, (Spot - GetActorLocation()).Rotation().Yaw);
			continue;
		}
		if (IsRider(U))
		{
			// (walked by its player: its place is kept for it, and it walks on where it stands: the deck frame)
			Places[Place].Unit = U;
			Places[Place].bAboard = true;
			DeckFeet[Place].bOff = true;
			DeckFeet[Place].Local = FVector2D(DeckFeetOf(U));
		}
		else
		{
			Seat(U, Place);
		}
		++Seated;
	}
	if (UVLBattle* Battle = UVLBattle::Get(this))
	{
		const FVector At = GetActorLocation();
		Battle->PushAlertTo(NewTeam, TEXT("The boat was captured"), EVLAlert::Good, &At);
		Battle->PushAlertTo(OldTeam, TEXT("Our boat was captured"), EVLAlert::Lost, &At);
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s (%s) CAPTURED: team %d -> %d; %d boarder(s) aboard as its crew (%d of %d places), hull %.0f"), *GetName(), KindName(), OldTeam, NewTeam,
		Seated, NumAboard(), GetCapacity(), GetHealth());
}

void AVLTroopShip::TickDeck(float Dt)
{
	if (DeckFeet.Num() != Places.Num())
	{
		DeckFeet.SetNum(Places.Num());
	}
	if (CanStorm())
	{
		HandLand = LandPoint;
	}
	// the fallen, and those taken off it by something else (or that took another errand on the way)
	for (int32 i = Hands.Num() - 1; i >= 0; --i)
	{
		const FHand& H = Hands[i];
		const AVLKing* U = H.Unit.Get();
		if (!U || U->IsDead() || (H.Stage > 0 && U->GarrisonIn.Get() != this) || (H.Stage == 0 && U->PendingGarrison.Get() != this))
		{
			if (U && !U->IsDead() && H.Stage > 0 && U->GarrisonIn.Get() != this && U->GetAttachParentActor() == this)
			{
				const_cast<AVLKing*>(U)->RemoveTickPrerequisiteActor(this);
				const_cast<AVLKing*>(U)->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
			}
			if (U && U->IsDead())
			{
				HandAshore(i, false);
			}
			else
			{
				Hands.RemoveAt(i);
			}
		}
	}
	if (Hands.Num() > 0 && !CanStorm())
	{
		HandsAshore();      // THE RULE: it casts off (or is no longer landed): the boarders leap ashore, nobody rides along
	}
	TickHandWalks(Dt);
	TryCapture();           // (nobody of its side left aboard and a boarder on the deck: it is theirs)
	DeckFight(Dt);
	// nobody on the deck is the player's selection (as those aboard: DropFromSelection)
	if (UVLCommand* Command = UVLCommand::Get(this); Command && Command->NumSelected() > 0)
	{
		for (const FHand& H : Hands)
		{
			if (AVLKing* U = H.Unit.Get(); U && H.Stage > 0 && Command->IsSelected(U))
			{
				Command->Toggle(U);
			}
		}
	}
	// the record of a fight on the deck
	static double LastRecord = 0.0;
	const double Now = GetWorld()->GetTimeSeconds();
	if (CVarDeckLog.GetValueOnGameThread() > 0 && Hands.Num() > 0 && FMath::Abs(Now - LastRecord) > 2.0)
	{
		LastRecord = Now;
		TArray<AVLKing*> In;
		GetAboard(In);
		UE_LOG(LogSovereignRealms, Log, TEXT("deck: %s (%s, team %d, hull %.0f): %d of its side aboard, deck hands %d on the deck (%d of the foe), %d coming; room %d of %d; %d swings on the deck so far"), *GetName(), KindName(), Team, GetHealth(),
			In.Num(), NumHands(-1, true), NumHands(1 - Team, true), Hands.Num() - NumHands(-1, true), StormRoom(), GetCapacity(), DeckSwings);
	}
}
