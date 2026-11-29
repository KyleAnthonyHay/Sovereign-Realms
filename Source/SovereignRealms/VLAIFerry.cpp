#include "VLEnemyAI.h"
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLCommand.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "VLTroopShip.h"
#include "VLArcherCombat.h"
#include "EngineUtils.h"
#include "Engine/World.h"

// The commander at sea (FVLCommander::RunFerry, FVLFerry in VLEnemyAI.h).
//
// On a map of several lands that only ships join (the Sundered Isles: UVLGrid::HasSeveralLands, the level's Landmass
// markers) nothing of the commander's land war reaches the foe: no route leads to his buildings, so PickTarget,
// PickContest and the veins it would claim keep to its own land (OverSea). Its attacks go by its troop ship instead:
//
//   IDLE       its ship lies at its own harbour. When an attack is due (the first attack's time, then its pause
//              between two) and it has the troops for one at home (its attack size, at most what the ship takes),
//              not fighting and none of the foe's at its door, the healthiest of its field army are sent aboard
//   BOARDING   they walk down to the harbour and up the gangplank. All aboard (or most, after long enough): it sails
//   CROSSING   to the foe's harbour (the level's Dock of his side), or to a building of his on another land than his
//              castle's (a mine on the island); it docks there by itself (AVLTroopShip::SailTo to a point of land)
//   LANDING    the gangplank is out: everyone ashore. They are the landing party from then on (not the squads'): they
//              go for the foe's nearest building on that land, one after another, the castle among them, until none
//              of them is left
//   RETURNING  the ship sails home for the next party
// A crossing that finds no berth brings its troops home again. A party that lands where nothing of the foe's stands
// (he lost his mine there meanwhile) holds that land.
//
// What it does not do: carry a Builder over (it builds on its own land only), take its heroes along on purpose, or
// defend its ship at sea.

namespace
{
	const TCHAR* StageName(FVLFerry::EStage S)
	{
		switch (S)
		{
		case FVLFerry::EStage::Boarding: return TEXT("boarding");
		case FVLFerry::EStage::Crossing: return TEXT("crossing");
		case FVLFerry::EStage::Landing: return TEXT("landing");
		case FVLFerry::EStage::Returning: return TEXT("returning");
		default: return TEXT("idle");
		}
	}

	FString FerryClk(float T)
	{
		return FString::Printf(TEXT("%d:%02d"), int32(T) / 60, int32(T) % 60);
	}

	/** The pier of a side's harbour (the level's Dock of that team), or null. */
	AActor* DockOf(UWorld* World, int32 Team)
	{
		const FName Dock(TEXT("Name:Dock"));
		const FName Side(*FString::Printf(TEXT("Team:%d"), Team));
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->ActorHasTag(Dock) && It->ActorHasTag(Side))
			{
				return *It;
			}
		}
		return nullptr;
	}
}

bool FVLCommander::OverSea(UVLBattle* B, const FVector& From, const FVector& To) const
{
	const UVLGrid* Grid = B ? UVLGrid::Get(B->GetWorld()) : nullptr;
	return Grid && Grid->IsBuilt() && Grid->HasSeveralLands() && !Grid->SameLand(From, To);
}

void FVLCommander::RunFerry(UVLBattle* B, TArray<AVLKing*>& Pool)
{
	UWorld* World = B->GetWorld();
	UVLGrid* Grid = UVLGrid::Get(World);
	UVLCommand* Command = UVLCommand::Get(B);
	const AActor* Castle = B->GetCastle(Team);
	if (!Grid || !Grid->IsBuilt() || !Grid->HasSeveralLands() || !Command || !Castle)
	{
		return;
	}
	FVLFerry& F = Ferry;
	const FVector HomeLand = Castle->GetActorLocation();

	// ---- its ship, its harbour
	AVLTroopShip* Ship = F.Ship.Get();
	if (!Ship || Ship->IsSunk())
	{
		Ship = nullptr;
		if (UVLFleet* Fleet = UVLFleet::Get(World))
		{
			for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
			{
				if (S.IsValid() && S->GetTeam() == Team && !S->IsSunk())
				{
					Ship = S.Get();
					break;
				}
			}
		}
		F.Ship = Ship;
	}
	if (!F.bHasHome)
	{
		// its harbour: where its ship lies at its own land when the match begins (the water of its berth: sent back there
		// it docks in the same berth again); a ship not there, the level's pier of its side
		if (Ship && Ship->IsLanded() && !OverSea(B, HomeLand, Ship->GetLandPoint()))
		{
			F.Home = Ship->GetActorLocation();
			F.bHasHome = true;
		}
		else if (const AActor* Dock = DockOf(World, Team); Dock && Clock > 20.f)
		{
			F.Home = Dock->GetActorLocation();
			F.bHasHome = true;
		}
	}

	// ---- those it took are not the squads': the party for the ship, and those it has landed over the sea
	auto Prune = [](TArray<TWeakObjectPtr<AVLKing>>& A) { A.RemoveAll([](const TWeakObjectPtr<AVLKing>& U) { return !U.IsValid() || U->IsDead(); }); };
	Prune(F.Party);
	Prune(F.Ashore);
	// (one of the landed that is on the home land again, however it got there, is the squads' once more)
	F.Ashore.RemoveAll([&](const TWeakObjectPtr<AVLKing>& U) { return !U->IsGarrisoned() && !OverSea(B, HomeLand, U->GetFeet()); });
	for (const TWeakObjectPtr<AVLKing>& U : F.Party)
	{
		Pool.Remove(U.Get());
	}
	for (const TWeakObjectPtr<AVLKing>& U : F.Ashore)
	{
		Pool.Remove(U.Get());
	}
	auto Release = [&](const TCHAR* Why)
	{
		// the party is given up: those still walking to the ship stop, everyone is the squads' again
		for (const TWeakObjectPtr<AVLKing>& U : F.Party)
		{
			if (Ship && U->PendingGarrison.Get() == Ship)
			{
				U->PendingGarrison = nullptr;
				U->StopOrder();
			}
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] ferry: %s (%d of the party let go)"), Team, *FerryClk(Clock), Why, F.Party.Num());
		F.Party.Reset();
	};

	// ---- the landed fight on: the foe's nearest building on their land, one after another
	if (F.Ashore.Num() > 0 && Clock - F.LastOrder >= 4.f)
	{
		F.LastOrder = Clock;
		TArray<AVLKing*> W;
		FVector C = FVector::ZeroVector;
		for (const TWeakObjectPtr<AVLKing>& U : F.Ashore)
		{
			if (!U->IsGarrisoned())
			{
				W.Add(U.Get());
				C += U->GetFeet();
			}
		}
		if (W.Num() > 0)
		{
			C /= float(W.Num());
			AActor* T = F.Target.Get();
			const FVLBuildingState* TS = T ? B->FindBuilding(T) : nullptr;
			if (!TS || !TS->IsAlive() || TS->Team != Foe() || OverSea(B, C, T->GetActorLocation()))
			{
				T = nullptr;
				float Best = TNumericLimits<float>::Max();
				for (const FVLBuildingState& S : B->GetBuildings())
				{
					if (S.Team != Foe() || !S.IsAlive() || !S.Actor.IsValid() || OverSea(B, C, S.Actor->GetActorLocation()))
					{
						continue;
					}
					// (the nearest first; the castle and the towers a little later than what stands as near)
					const float D = float(FVector::Dist2D(C, S.Actor->GetActorLocation())) * (S.Kind == EVLBuilding::Castle ? 1.5f : (S.Kind == EVLBuilding::Tower ? 1.25f : 1.f));
					if (D < Best)
					{
						Best = D;
						T = S.Actor.Get();
					}
				}
				if (T != F.Target.Get())
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] ferry: the landing party (%d) goes for %s"), Team, *FerryClk(Clock), W.Num(), T ? *T->GetName() : TEXT("nothing: it holds the land"));
				}
				F.Target = T;
			}
			if (T)
			{
				const FVector Goal = AttackSpot(B, T);
				const bool bCastle = T == B->GetCastle(Foe());
				TArray<AVLKing*> Near, Far;
				for (AVLKing* U : W)
				{
					if (VLAI::Idle(U))
					{
						const bool bAtGoal = FVector::Dist2D(U->GetFeet(), Goal) < 600.f + 60.f * W.Num();
						(bAtGoal || B->DistanceTo(T, U->GetFeet()) < (U->IsRanged() ? GetDefault<UVLArcherCombat>()->Range * 0.9f : 1500.f) ? Near : Far).Add(U);
					}
				}
				if (Near.Num() > 0)
				{
					Command->OrderAttack(Near, T, false, false);
					for (AVLKing* U : Near)
					{
						U->bAutoAttack = true;      // (a foe that comes at them is still answered first)
						U->bSiege = bCastle && !U->IsRanged();
					}
				}
				if (Far.Num() > 0)
				{
					Command->OrderAttackMove(Far, Goal, true, EVLFormation::Line);
				}
			}
		}
	}

	if (!Ship)
	{
		if (F.Stage != FVLFerry::EStage::Idle)
		{
			Release(TEXT("its ship is lost"));
			F.Stage = FVLFerry::EStage::Idle;
		}
		return;
	}
	auto SetStage = [&](FVLFerry::EStage S)
	{
		F.Stage = S;
		F.Since = Clock;
		F.Tries = 0;
		F.LastTry = Clock;
	};
	// (a stage that never ends, whatever went wrong: begun again from the harbour)
	if (F.Stage != FVLFerry::EStage::Idle && Clock - F.Since > 600.f)
	{
		Release(*FString::Printf(TEXT("%s for ten minutes: given up"), StageName(F.Stage)));
		SetStage(FVLFerry::EStage::Idle);
		F.NextTrip = Clock + Prof.Regroup;
	}
	const bool bAtHome = Ship->IsLanded() && !OverSea(B, HomeLand, Ship->GetLandPoint());
	auto SailHome = [&]()
	{
		F.LastTry = Clock;
		return F.bHasHome && Ship->SailTo(F.Home);
	};

	switch (F.Stage)
	{
	case FVLFerry::EStage::Idle:
	{
		if (!bAtHome)
		{
			// (a saved game loaded with the ship abroad, or pushed off its berth: home first)
			if (!Ship->IsSailing() && !Ship->IsDocking() && Clock - F.LastTry > 12.f)
			{
				if (!Ship->CanDock() || !Ship->Dock())
				{
					SailHome();
				}
				F.LastTry = Clock;
			}
			break;
		}
		if (Ship->NumAboard() > 0)
		{
			if (Clock - F.LastTry > 6.f)
			{
				F.LastTry = Clock;
				Ship->Unload();         // (troops it brought back)
			}
			break;
		}
		if (Clock < FMath::Max(Prof.FirstAttack, F.NextTrip) || Posture == EVLPosture::Defend || bFoeAtHome || !F.bHasHome)
		{
			break;
		}
		// the body: the field army's troops at home that are not fighting, the healthiest first
		TArray<AVLKing*> Body;
		for (const FVLSquad& S : Squads)
		{
			if (S.Role != EVLSquadRole::Field && S.Role != EVLSquadRole::Reserve && S.Role != EVLSquadRole::Picket)
			{
				continue;
			}
			for (const TWeakObjectPtr<AVLKing>& U : S.Units)
			{
				if (U.IsValid() && U->IsAlive() && Pool.Contains(U.Get()) && !VLAI::Engaged(U.Get()) && U->GetHealthFrac() > 0.5f && !OverSea(B, HomeLand, U->GetFeet()))
				{
					Body.AddUnique(U.Get());
				}
			}
		}
		const int32 Room = AVLTroopShip::Capacity();
		const int32 Want = FMath::Clamp(AttackWant(B), MinAttackSize, Room);
		if (Body.Num() < Want)
		{
			break;
		}
		Body.Sort([](const AVLKing& A, const AVLKing& C) { return A.GetHealthFrac() > C.GetHealthFrac(); });
		Body.SetNum(FMath::Min(Body.Num(), Room));
		// where: a building of the foe's on another land than his castle's (a mine on the island) first, the nearest
		// to its harbour; else his harbour, and from there his base
		const AActor* FoeCastle = B->GetCastle(Foe());
		const FVector FoeHome = FoeCastle ? FoeCastle->GetActorLocation() : FVector::ZeroVector;
		AActor* Target = nullptr;
		float Best = TNumericLimits<float>::Max();
		for (const FVLBuildingState& S : B->GetBuildings())
		{
			if (S.Team != Foe() || !S.IsAlive() || !S.Actor.IsValid())
			{
				continue;
			}
			const FVector At = S.Actor->GetActorLocation();
			if (!OverSea(B, HomeLand, At) || (FoeCastle && !OverSea(B, FoeHome, At)))
			{
				continue;
			}
			const float D = float(FVector::Dist2D(F.Home, At));
			if (D < Best)
			{
				Best = D;
				Target = S.Actor.Get();
			}
		}
		FVector LandAt = FoeHome;
		FString Where = TEXT("the foe's shore");
		if (Target)
		{
			LandAt = Target->GetActorLocation();
			Where = FString::Printf(TEXT("the shore by %s"), *Target->GetName());
		}
		else if (const AActor* Dock = DockOf(World, Foe()))
		{
			LandAt = Dock->GetActorLocation();
			Where = TEXT("the foe's harbour");
		}
		else if (!FoeCastle)
		{
			break;
		}
		if (Ship->OrderBoard(Body, true) <= 0)
		{
			F.NextTrip = Clock + 20.f;
			break;
		}
		F.Party.Reset();
		for (AVLKing* U : Body)
		{
			if (U->PendingGarrison.Get() == Ship)
			{
				F.Party.Add(U);
				Pool.Remove(U);
				for (FVLSquad& S : Squads)
				{
					S.Units.Remove(U);
				}
			}
		}
		F.Target = Target;
		F.LandAt = LandAt;
		F.LastOrder = Clock;
		SetStage(FVLFerry::EStage::Boarding);
		UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] ferry: crossing %d: %d troops (it wanted %d of %d at home) go aboard %s for %s"), Team, *FerryClk(Clock), F.Trips + 1, F.Party.Num(), Want, Body.Num(),
			*Ship->GetName(), *Where);
		break;
	}
	case FVLFerry::EStage::Boarding:
	{
		if (!bAtHome || (Posture == EVLPosture::Defend && bFoeAtHome))
		{
			// the foe is at its door (or its ship was moved): everyone stays
			if (Ship->IsLanded())
			{
				Ship->Unload();
			}
			Release(TEXT("the boarding is called off"));
			SetStage(FVLFerry::EStage::Idle);
			F.NextTrip = Clock + 60.f;
			break;
		}
		const int32 Aboard = Ship->NumAboard();
		// one that a fight took off its errand: sent to the gangplank again
		if (Clock - F.LastOrder > 12.f)
		{
			F.LastOrder = Clock;
			TArray<AVLKing*> Again;
			for (const TWeakObjectPtr<AVLKing>& U : F.Party)
			{
				if (AVLTroopShip::Of(U.Get()) != Ship && U->PendingGarrison.Get() != Ship && !U->IsGarrisoned() && !VLAI::Engaged(U.Get()))
				{
					Again.Add(U.Get());
				}
			}
			if (Again.Num() > 0)
			{
				Ship->OrderBoard(Again, true);
			}
		}
		const bool bAll = Aboard >= F.Party.Num() && Ship->NumComing() == 0;
		const bool bLate = Clock - F.Since > 240.f;
		if (bAll || (bLate && Aboard >= MinAttackSize))
		{
			// those not aboard stay behind (the squads' again)
			for (int32 i = F.Party.Num() - 1; i >= 0; --i)
			{
				AVLKing* U = F.Party[i].Get();
				if (AVLTroopShip::Of(U) != Ship)
				{
					if (U->PendingGarrison.Get() == Ship)
					{
						U->PendingGarrison = nullptr;
						U->StopOrder();
					}
					F.Party.RemoveAt(i);
				}
			}
			if (Ship->SailTo(F.LandAt))
			{
				SetStage(FVLFerry::EStage::Crossing);
				UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] ferry: %s casts off with %d aboard"), Team, *FerryClk(Clock), *Ship->GetName(), Ship->NumAboard());
			}
			else
			{
				Ship->Unload();
				Release(TEXT("no course to where it would land"));
				SetStage(FVLFerry::EStage::Idle);
				F.NextTrip = Clock + Prof.Regroup;
			}
		}
		else if (bLate)
		{
			Ship->Unload();
			Release(TEXT("too few came aboard"));
			SetStage(FVLFerry::EStage::Idle);
			F.NextTrip = Clock + 60.f;
		}
		break;
	}
	case FVLFerry::EStage::Crossing:
	{
		if (Ship->IsSailing() || Ship->IsDocking())
		{
			break;
		}
		if (Ship->IsLanded() && !bAtHome)
		{
			const int32 Landed = Ship->Unload();
			SetStage(FVLFerry::EStage::Landing);
			UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] ferry: %s lands %d at %s"), Team, *FerryClk(Clock), *Ship->GetName(), Landed, *Ship->GetLandPoint().ToCompactString());
			break;
		}
		// it lies off the shore: into the berth in reach, else the course again; after three tries, home with them
		if (Clock - F.LastTry > 6.f)
		{
			F.LastTry = Clock;
			if (Ship->CanDock() && Ship->Dock())
			{
				break;
			}
			if (++F.Tries > 3 || !Ship->SailTo(F.LandAt))
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] ferry: no berth at %s: %s brings its %d home"), Team, *FerryClk(Clock), *F.LandAt.ToCompactString(), *Ship->GetName(), Ship->NumAboard());
				SetStage(FVLFerry::EStage::Returning);
				SailHome();
			}
		}
		break;
	}
	case FVLFerry::EStage::Landing:
	{
		if (Ship->NumAboard() > 0 && Clock - F.Since < 45.f)
		{
			if (Ship->IsLanded() && Clock - F.LastTry > 8.f)
			{
				F.LastTry = Clock;
				Ship->Unload();         // (one that a walk on the gangplank held back)
			}
			break;
		}
		for (const TWeakObjectPtr<AVLKing>& U : F.Party)
		{
			if (AVLTroopShip::Of(U.Get()) != Ship)
			{
				F.Ashore.AddUnique(U);
			}
		}
		F.Party.RemoveAll([&](const TWeakObjectPtr<AVLKing>& U) { return F.Ashore.Contains(U); });
		F.LastOrder = -100.f;       // (their first order at the next look)
		++WavesSent;
		SetStage(FVLFerry::EStage::Returning);
		SailHome();
		break;
	}
	case FVLFerry::EStage::Returning:
	{
		if (Ship->IsSailing() || Ship->IsDocking())
		{
			break;
		}
		if (bAtHome)
		{
			if (Ship->NumAboard() > 0)
			{
				Ship->Unload();
			}
			F.Party.Reset();
			++F.Trips;
			SetStage(FVLFerry::EStage::Idle);
			F.NextTrip = Clock + Prof.Regroup;
			UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] ferry: %s is home (crossing %d done; %d of its troops over the sea)"), Team, *FerryClk(Clock), *Ship->GetName(), F.Trips, F.Ashore.Num());
			break;
		}
		if (Clock - F.LastTry > 8.f)
		{
			if (!Ship->CanDock() || !Ship->Dock())
			{
				SailHome();
			}
			F.LastTry = Clock;
		}
		break;
	}
	}
}
