// THE DECK AS GROUND (2026-12-01, the owner: "Make the enemy ships a walkable surface area for both sides").
//
// A troop ship that lies landed (its gangplank out, lying still, afloat: CanStorm) has a deck troops of EITHER side can
// get onto and fight on:
//   - a foe's swordsmen (and King David) sent at it (a right click on it, an attack order, their own fights: a foe's
//     unit aboard it is no longer out of a blade's reach, UVLBattle::FindFoeIn) march to its gangplank, go up it at a
//     run, two abreast, and stand on its deck as DECK HANDS (UVLSwordsmanCombat::OrderAttack hands them to OrderStorm);
//   - the deck is walked in the ship's own space, at its own height (DeckZ): the main deck between the castles, the
//     stern castle and the forecastle up their stairs. The hands ride with the hull (garrisoned in it and attached to
//     it, as everyone aboard), so they stand on the deck, never under it or in the water;
//   - on the deck every swordsman fights the nearest foe aboard: the ship's own swordsmen (King David among them) step
//     off their places to meet the boarders and go back to them once the deck is clear; its archers shoot from where
//     they stand; its side's swordsmen ashore come up the gangplank to throw the boarders off (and go down again 3 s
//     after the last is gone). The blows are the swordsmen's own (AVLKing::Attack, landing through HitDummies);
//   - with nobody of the ship's side left on its deck the boarders hack at the hull from the rail (it sinks);
//   - THE RULE WHEN IT LEAVES: the ship casts off (sails, or is no longer landed) or sinks: every boarder leaps ashore
//     at once by the gangplank's foot (they never ride along, and nobody is knocked into the sea). Those still on their
//     way to it are let go.
// vl.Deck.Log 1 (default): a line as each hand gets onto the deck and as each first fights there, and a record every
// 2 s while a fight goes on; 2: every swing.
#include "VLTroopShip.h"

#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLCommand.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "VLSwordsmanCombat.h"
#include "VLTroopShipDeck.inl"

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

	// the deck's plan (cm, the ship's own space: Tools/blender/assets/troopship.py, CASTLE_X -46 and FORE_X 58 voxels of
	// 12.5 cm; the stern castle's stairs on the -Y side, the forecastle's on +Y)
	constexpr float SternFront = -575.f, ForeAft = 725.f;
	constexpr float MainZ = Deck::GateZ, SternZ = 375.f, ForeZ = 312.5f;
	constexpr float SternStairY = -165.f, ForeStairY = 130.f;
	constexpr float SternStairLo = -455.f, ForeStairLo = 645.f;     // where each flight starts on the main deck
	const FVector2D SternFoot(-430.f, -215.f), SternTop(-610.f, -215.f), ForeFoot(625.f, 180.f), ForeTop(755.f, 180.f);
	constexpr float MastX = 87.f, MastHalf = 55.f;

	TAutoConsoleVariable<int32> CVarDeckLog(TEXT("vl.Deck.Log"), 1,
		TEXT("Fights on a ship's deck (VLTroopShipBoarding.cpp): 1 a line as each hand gets aboard and first fights, a record every 2 s of a fight; 2 every swing; 0 none"));
}

// ------------------------------------------------------------------------------------------------ the deck's plan

float AVLTroopShip::DeckZ(const FVector2D& L)
{
	if (L.X < SternFront)
	{
		return SternZ;
	}
	if (L.X >= ForeAft)
	{
		return ForeZ;
	}
	if (L.Y < SternStairY && L.X < SternStairLo)
	{
		return FMath::Lerp(MainZ, SternZ, FMath::Clamp((SternStairLo - L.X) / (SternStairLo - SternFront), 0.f, 1.f));
	}
	if (L.Y > ForeStairY && L.X > ForeStairLo)
	{
		return FMath::Lerp(MainZ, ForeZ, FMath::Clamp((L.X - ForeStairLo) / (ForeAft - ForeStairLo), 0.f, 1.f));
	}
	return MainZ;
}

int32 AVLTroopShip::DeckLevel(const FVector2D& L)
{
	return L.X < SternFront ? 2 : (L.X >= ForeAft ? 1 : 0);
}

FVector2D AVLTroopShip::DeckWay(const FVector2D& From, const FVector2D& To)
{
	const int32 A = DeckLevel(From), B = DeckLevel(To);
	if (A == B)
	{
		return To;
	}
	if (A == 2)
	{
		return (From.Y < SternStairY && From.X > SternTop.X - 20.f) ? SternFoot : SternTop;
	}
	if (A == 1)
	{
		return (From.Y > ForeStairY && From.X < ForeTop.X + 20.f) ? ForeFoot : ForeTop;
	}
	if (B == 2)
	{
		return (From.Y < SternStairY && From.X < SternFoot.X + 20.f) ? SternTop : SternFoot;
	}
	return (From.Y > ForeStairY && From.X > ForeFoot.X - 20.f) ? ForeTop : ForeFoot;
}

FVector2D AVLTroopShip::DeckClamp(const FVector2D& Was, FVector2D P)
{
	const int32 From = DeckLevel(Was);
	int32 To = DeckLevel(P);
	if (From != To)
	{
		// onto or off a castle only by its stairs
		const bool bStern = From == 2 || To == 2, bFore = From == 1 || To == 1;
		const bool bStairs = bStern && !bFore ? (P.Y < SternStairY && Was.Y < SternStairY) : (bFore && !bStern ? (P.Y > ForeStairY && Was.Y > ForeStairY) : false);
		if (!bStairs)
		{
			P.X = Was.X;
			To = From;
		}
	}
	if (To == 2)
	{
		P.X = FMath::Max(P.X, -990.f);
		P.Y = FMath::Clamp(P.Y, -250.f, 250.f);
	}
	else if (To == 1)
	{
		P.X = FMath::Min(P.X, 960.f);
		const float W = P.X < 850.f ? 195.f : 140.f;
		P.Y = FMath::Clamp(P.Y, -W, W);
	}
	else
	{
		P.Y = FMath::Clamp(P.Y, -245.f, 245.f);
		if (FMath::Abs(P.X - MastX) < MastHalf && FMath::Abs(P.Y) < MastHalf)
		{
			P.Y = (P.Y >= 0.f ? 1.f : -1.f) * MastHalf;     // (round the mast)
		}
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
	return FVector2D(Deck::GateX, LandSide * (Deck::GateY - 95.f));
}

// ------------------------------------------------------------------------------------------------ who can storm it

bool AVLTroopShip::CanStorm() const
{
	return HasAuthority() && bLanded && !IsSailing() && IsAfloat() && bDeckStorm;       // (bDeckStorm: a kind with a deck of its own is not stormed)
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
	for (AVLKing* U : Units)
	{
		if (!U || !U->IsAlive() || !UVLSwordsmanCombat::CanFight(U) || U->IsGarrisoned() || U->bTowerGuard || U->bAmbient || U->IsPlayerControlled() || Taken.Contains(U))
		{
			continue;
		}
		if (HandOf(U) != INDEX_NONE)
		{
			Taken.Add(U);           // (on its way already)
			continue;
		}
		if ((U->Team == Team && !bBoarders) || NumHands(U->Team) >= GetCapacity() || (Grid && Grid->IsBuilt() && !Grid->SameLand(U->GetFeet(), LandPoint)))
		{
			continue;               // (its own ship with no boarders on it; no more room on the deck; no way to it by land)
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
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: %d %s storm %s (team %d) by its gangplank at %s (%d hands of theirs on it or coming)"), Fresh.Num(),
			Fresh[0]->Team == Team ? TEXT("of its own side go up to throw the boarders off") : TEXT("foe(s)"), *GetName(), Team, *LandPoint.ToCompactString(), NumHands(Fresh[0]->Team));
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
			U->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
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
	const FVector Gate = Hull->GetComponentTransform().TransformPosition(FVector(Deck::GateX, LandSide * (Deck::GateY - 40.f), Deck::GateZ));
	const FVector On = DeckWorld(H.Local);
	const FVector Foot = LandPoint;
	if (H.Stage == 3)
	{
		Out[0] = On;
		Out[1] = Gate;
		Out[2] = Foot;
		Out[3] = H.Shore;
	}
	else
	{
		Out[0] = H.Shore;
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
				U->SetMovementAwake(true);
				UCharacterMovementComponent* Move = U->GetCharacterMovement();
				Move->StopMovementImmediately();
				Move->DisableMovement();
				U->AttachToComponent(Hull, FAttachmentTransformRules::KeepWorldTransform);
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
		const float Half = U->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		if (Leg == 2 && S >= L[2])
		{
			if (H.Stage == 3)
			{
				Release(U, P[3], (P[3] - P[2]).Rotation().Yaw);
				Hands.RemoveAt(i--);
				continue;
			}
			H.Stage = 2;
			U->SetActorLocationAndRotation(P[3] + FVector(0.f, 0.f, Half + 2.f), FRotator(0.f, U->GetActorRotation().Yaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
			U->GetCharacterMovement()->Velocity = FVector::ZeroVector;
			if (CVarDeckLog.GetValueOnGameThread() > 0)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("ship: %s (team %d) is on the deck of %s (team %d): feet at z %.0f, the deck %.0f over the waterline %.0f"), *U->GetDisplayName(), U->Team, *GetName(), Team,
					U->GetFeet().Z, DeckZ(H.Local), GetActorLocation().Z);
			}
			continue;
		}
		const FVector At = FMath::Lerp(P[Leg], P[Leg + 1], L[Leg] > 1.f ? S / L[Leg] : 1.f);
		const FVector Way = P[Leg + 1] - P[Leg];
		const float Yaw = Way.SizeSquared2D() > 1.f ? Way.Rotation().Yaw : U->GetActorRotation().Yaw;
		U->SetActorLocationAndRotation(At + FVector(0.f, 0.f, Half + 2.f), FRotator(0.f, Yaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
		U->GetCharacterMovement()->Velocity = Way.GetSafeNormal() * HandWalk;     // (its running pose)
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
		Men.Add({ U, &F.Local, &F.ReadyAt, &F.bFresh, &F.bEngaged, i, INDEX_NONE, UVLSwordsmanCombat::CanFight(U), F.Local });
	}
	bool bBoarders = false;
	for (int32 i = 0; i < Hands.Num(); ++i)
	{
		FHand& H = Hands[i];
		AVLKing* U = H.Unit.Get();
		if (H.Stage == 2 && U && U->IsAlive())
		{
			Men.Add({ U, &H.Local, &H.ReadyAt, &H.bFresh, &H.bEngaged, INDEX_NONE, i, true, H.Local });
			bBoarders |= U->Team != Team;
		}
	}
	if (!bBoarders && !DeckFeet.ContainsByPredicate([](const FFoot& F) { return F.bOff; }) && Hands.Num() == 0)
	{
		return;             // (a quiet deck: everyone at its place)
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const FTransform& Xf = Hull->GetComponentTransform();
	const int32 Log = CVarDeckLog.GetValueOnGameThread();
	TArray<int32, TInlineAllocator<8>> Down;        // the ship's own hands, going down again
	for (int32 m = 0; m < Men.Num(); ++m)
	{
		FMan& M = Men[m];
		if (!M.bFighter)
		{
			continue;               // (an archer shoots from where it stands; a Builder stays put)
		}
		// the nearest foe on the deck (on another level: as if further, by its stairs)
		int32 Foe = INDEX_NONE;
		float Best = 1e9f;
		for (int32 o = 0; o < Men.Num(); ++o)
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
					M.U->SetActorRotation(FRotator(0.f, GetActorRotation().Yaw, 0.f));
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
			// a boarder with nobody of the ship's side left aboard: it hacks at the hull from the rail
			FVector2D Rail = *M.L;
			if (DeckLevel(*M.L) == 0)
			{
				Rail = FVector2D(FMath::Clamp(M.L->X, -540.f, 690.f), (M.L->Y >= 0.f ? 1.f : -1.f) * 215.f);
			}
			if (FVector2D::Distance(*M.L, Rail) > 20.f)
			{
				Goal = Rail;
				Face = Rail - *M.L;
			}
			else
			{
				bStrike = true;
				Face = FVector2D(0.f, M.L->Y >= 0.f ? 1.f : -1.f);
			}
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
			const float Want = Xf.TransformVectorNoScale(FVector(Face.X, Face.Y, 0.f)).Rotation().Yaw;
			const float Yaw = FMath::FixedTurn(M.U->GetActorRotation().Yaw, Want, 720.f * Dt);
			M.U->SetActorRotation(FRotator(0.f, Yaw, 0.f));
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
			const bool bMoveA = A.Hand != INDEX_NONE || (A.Place != INDEX_NONE && DeckFeet[A.Place].bOff);
			const bool bMoveB = B.Hand != INDEX_NONE || (B.Place != INDEX_NONE && DeckFeet[B.Place].bOff);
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
	// where they stand now (on the deck's own height; the walk drawn from the step)
	for (const FMan& M : Men)
	{
		if (!M.bFighter && M.Hand == INDEX_NONE)
		{
			continue;
		}
		UCharacterMovementComponent* Move = M.U->GetCharacterMovement();
		if (M.L->Equals(M.Was, 0.1f))
		{
			Move->Velocity = FVector::ZeroVector;
			continue;
		}
		const FVector From = Xf.TransformPosition(FVector(M.Was.X, M.Was.Y, DeckZ(M.Was)));
		const FVector To = Xf.TransformPosition(FVector(M.L->X, M.L->Y, DeckZ(*M.L)));
		const float Half = M.U->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		M.U->SetActorLocation(To + FVector(0.f, 0.f, Half + 2.f), false, nullptr, ETeleportType::TeleportPhysics);
		Move->Velocity = ((To - From) / Dt).GetClampedToMaxSize(DeckRun * 1.2f);
	}
	Down.Sort([](int32 A, int32 B) { return A > B; });
	for (const int32 i : Down)
	{
		HandAshore(i, true);
	}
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
			if (U && H.Stage > 0 && U->GarrisonIn.Get() != this && U->GetAttachParentActor() == this)
			{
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
		UE_LOG(LogSovereignRealms, Log, TEXT("deck: %s (team %d, hull %.0f): %d of its side aboard, deck hands %d on the deck (%d of the foe), %d coming; %d swings on the deck so far"), *GetName(), Team, GetHealth(),
			In.Num(), NumHands(-1, true), NumHands(1 - Team, true), Hands.Num() - NumHands(-1, true), DeckSwings);
	}
}
