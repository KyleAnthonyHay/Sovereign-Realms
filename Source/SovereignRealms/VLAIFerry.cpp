#include "VLEnemyAI.h"
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLCommand.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "VLTroopShip.h"
#include "VLArcherCombat.h"
#include "VLConstruction.h"
#include "VLDock.h"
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
// MINE EXPEDITIONS: once its economy stands (a farm, a barracks and a range laid, past FirstAttack x 0.6 of the clock,
// 150 to 300 s) and a land over the sea that is not the foe's home has a free vein (the Sundered Isles' middle island:
// its two neutral mines, or one that fell), the next crossing carries a Builder of its and a few guards there instead
// (BuilderGuards + 1, one to three) - only with a Builder to spare at home (two there, or on Easy room to train
// another), the mine's price in hand, and at least MinAttackSize troops staying home besides the guards. Ashore, its
// Builder claims the free veins of that land one after another (UVLConstruction::ClaimMine) and stays: it mends its
// mines there (UVLConstruction::FindJob, a commander's Builders keep to their own land), and a mine lost there is
// claimed again when it stands free. Its guards keep with it (OrderGuard). A Builder lost over the sea: the next
// expedition when one is due again. ("ferry: expedition" in the log.)
//
// What it does not do: take its heroes along on purpose, or defend its ship at sea.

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

AVLTroopShip* FVLCommander::FerryShip(UVLBattle* B, int32 PartySize) const
{
	const UVLFleet* Fleet = B ? UVLFleet::Get(B->GetWorld()) : nullptr;
	const AActor* Castle = B ? B->GetCastle(Team) : nullptr;
	if (!Fleet)
	{
		return nullptr;
	}
	AVLTroopShip* Best = nullptr;
	float BestScore = -1.f;
	for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
	{
		AVLTroopShip* Ship = S.Get();
		if (!Ship || Ship->GetTeam() != Team || !Ship->IsAfloat() || (Ship->ShipKind() != 0 && Ship->ShipKind() != 2))
		{
			continue;           // (the galleons and the scout boats are its fleet's: RunFleet)
		}
		const bool bHome = Castle && Ship->IsLanded() && !OverSea(B, Castle->GetActorLocation(), Ship->GetLandPoint());
		if (PartySize > 0 && !bHome)
		{
			continue;           // (a party boards at home)
		}
		float Score = bHome ? 10.f : 0.f;
		if (PartySize > AVLTroopShip::Capacity())
		{
			Score += Ship->GetCapacity() / 10.f;                // (the more it takes, the better)
		}
		else
		{
			Score += Ship->ShipKind() == 0 ? 2.f : 1.f;         // (the quicker)
		}
		Score += Ship == Ferry.Ship.Get() ? 0.5f : 0.f;
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = Ship;
		}
	}
	return Best;
}

bool FVLCommander::OverSea(UVLBattle* B, const FVector& From, const FVector& To) const
{
	const UVLGrid* Grid = B ? UVLGrid::Get(B->GetWorld()) : nullptr;
	return Grid && Grid->IsBuilt() && Grid->HasSeveralLands() && !Grid->SameLand(From, To);
}

AActor* FVLCommander::ExpeditionVein(UVLBattle* B, const TArray<AVLKing*>& Envoys, FVector* OutAt) const
{
	const AActor* Castle = B->GetCastle(Team);
	if (!Castle)
	{
		return nullptr;
	}
	const FVector Home = Castle->GetActorLocation();
	const AActor* FoeCastle = B->GetCastle(Foe());
	const FVector From = Ferry.bHasHome ? Ferry.Home : Home;
	TArray<AActor*> List;
	VLAI::MineActors(B, List);
	AActor* Best = nullptr;
	float BestScore = -1.f;
	for (AActor* M : List)
	{
		FVector At;
		if (!VLAI::IsFreeVein(B, M, &At) || !OverSea(B, Home, At) || (FoeCastle && !OverSea(B, FoeCastle->GetActorLocation(), At)))
		{
			continue;           // (its own land's veins are TryBuild's; the foe's home land is no place for a Builder)
		}
		if (Envoys.ContainsByPredicate([&](const AVLKing* E) { return !OverSea(B, E->GetFeet(), At); }))
		{
			continue;           // (a Builder of its is on that land already: it claims it, RunEnvoys)
		}
		if (Influence.FoeAt(At) >= Influence.OwnAt(At) + 1.f && Influence.FoeAt(At) >= 0.6f)
		{
			continue;           // (the foe is the stronger there: the Builder would die)
		}
		const float Score = (M->ActorHasTag(TEXT("Rich")) ? 1.4f : 1.f) / (1.f + float(FVector::Dist2D(From, At)) / 12000.f);
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = M;
			if (OutAt)
			{
				*OutAt = At;
			}
		}
	}
	return Best;
}

void FVLCommander::RunEnvoys(UVLBattle* B, const TArray<AVLKing*>& Envoys)
{
	FVLFerry& F = Ferry;
	UVLConstruction* Cn = UVLConstruction::Get(B);
	UVLCommand* Command = UVLCommand::Get(B);
	if (!Cn || !Command || Clock - F.LastEnvoyLook < 4.f)
	{
		return;
	}
	F.LastEnvoyLook = Clock;
	// ---- its Builders over the sea: the nearest free vein of their land claimed (one at a time: a site in hand is
	// worked through first; mending is FindJob's)
	const VLBuild::FSpec* MineSpec = VLBuild::Spec(EVLBuilding::Mine);
	F.bEnvoyWantsGold = false;
	for (AVLKing* E : Envoys)
	{
		const UVLBuilderWork* W = UVLBuilderWork::For(E, false);
		if ((W && (W->GetJob() || W->HasTasks())) || E->IsOnOrder())
		{
			continue;
		}
		TArray<AActor*> List;
		VLAI::MineActors(B, List);
		AActor* Best = nullptr;
		float BestD = TNumericLimits<float>::Max();
		for (AActor* M : List)
		{
			FVector At;
			if (!VLAI::IsFreeVein(B, M, &At) || OverSea(B, E->GetFeet(), At))
			{
				continue;
			}
			const float D = float(FVector::Dist2D(E->GetFeet(), At));
			if (D < BestD)
			{
				BestD = D;
				Best = M;
			}
		}
		if (!Best || !MineSpec || !B->CanAfford(Team, MineSpec->Cost))
		{
			F.bEnvoyWantsGold |= Best && MineSpec;
			continue;           // (nothing free there, or it waits for the gold)
		}
		FString Why;
		if (Cn->ClaimMine(Best, Team, { E }, &Why, true))
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] ferry: expedition: %s claims %s over the sea"), Team, *FerryClk(Clock), *E->GetDisplayName(), *Best->GetName());
		}
		else if (VLAIDebugLevel() >= 1)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] ferry: expedition: %s cannot claim %s (%s)"), Team, *FerryClk(Clock), *E->GetDisplayName(), *Best->GetName(), *Why);
		}
	}
	// ---- their guards: round the Builder of theirs nearest them on their land; with none there, round a building of
	// theirs on it; with neither, they are a landing party (they go for the foe's buildings there)
	TArray<AVLKing*> Guards;
	FVector C = FVector::ZeroVector;
	for (const TWeakObjectPtr<AVLKing>& U : F.Escort)
	{
		if (!U->IsGarrisoned())
		{
			Guards.Add(U.Get());
			C += U->GetFeet();
		}
	}
	if (Guards.Num() == 0)
	{
		return;
	}
	C /= float(Guards.Num());
	AActor* Ward = nullptr;
	float BestD = TNumericLimits<float>::Max();
	for (AVLKing* E : Envoys)
	{
		const float D = float(FVector::Dist2D(E->GetFeet(), C));
		if (!OverSea(B, E->GetFeet(), C) && D < BestD)
		{
			BestD = D;
			Ward = E;
		}
	}
	if (!Ward)
	{
		for (const FVLBuildingState& S : B->GetBuildings())
		{
			if (S.Team == Team && S.IsAlive() && S.Actor.IsValid() && !OverSea(B, S.Rest, C) && FVector::Dist2D(S.Rest, C) < BestD)
			{
				BestD = float(FVector::Dist2D(S.Rest, C));
				Ward = S.Actor.Get();
			}
		}
	}
	if (!Ward)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] ferry: expedition: its %d guards have nobody to guard over the sea: a landing party now"), Team, *FerryClk(Clock), F.Escort.Num());
		for (const TWeakObjectPtr<AVLKing>& U : F.Escort)
		{
			F.Ashore.AddUnique(U);
		}
		F.Escort.Reset();
		F.EscortWard = nullptr;
		F.LastOrder = -100.f;
		return;
	}
	bool bAgain = Ward != F.EscortWard.Get() || Guards.Num() != F.EscortPosted;
	for (AVLKing* U : Guards)
	{
		bAgain |= VLAI::Idle(U) && FVector::Dist2D(U->GetFeet(), Ward->GetActorLocation()) > 2500.f;     // (strayed after a fight)
	}
	if (bAgain)
	{
		const int32 Posted = Command->OrderGuard(Guards, Ward);
		F.EscortWard = Ward;
		F.EscortPosted = Guards.Num();
		if (VLAIDebugLevel() >= 1)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] ferry: expedition: %d guard(s) posted round %s"), Team, *FerryClk(Clock), Posted, *Ward->GetName());
		}
	}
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
	// (2026-12-02) a transport of its side afloat (the troop ship, the Hulk: FerryShip), never one of its fleet's
	// galleons or scout boats (VLAIFleet.cpp). A ship sunk, sinking or taken by the foe's boarders is no longer its
	// ferry: a crossing under way with it is given up (below), and the next look takes another
	AVLTroopShip* Ship = F.Ship.Get();
	if (!Ship || !Ship->IsAfloat() || Ship->GetTeam() != Team || (Ship->ShipKind() != 0 && Ship->ShipKind() != 2))     // (a ship captured is the other side's)
	{
		Ship = F.Stage == FVLFerry::EStage::Idle ? FerryShip(B, 0) : nullptr;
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
	// ---- its Builders over the sea (Envoys: ashore on another land than its castle's) and their guards
	UVLConstruction* Cn = UVLConstruction::Get(B);
	TArray<AVLKing*> AllBuilders, Envoys, HomeBuilders;
	if (Cn)
	{
		Cn->GetBuilders(Team, AllBuilders);
	}
	auto InParty = [&F](const AVLKing* U) { return F.Party.ContainsByPredicate([U](const TWeakObjectPtr<AVLKing>& P) { return P.Get() == U; }); };
	for (AVLKing* U : AllBuilders)
	{
		if (!U->IsAlive() || U->IsGarrisoned() || InParty(U))
		{
			continue;
		}
		(OverSea(B, HomeLand, U->GetFeet()) ? Envoys : HomeBuilders).Add(U);
	}
	Prune(F.Escort);
	F.Escort.RemoveAll([&](const TWeakObjectPtr<AVLKing>& U) { return !U->IsGarrisoned() && !OverSea(B, HomeLand, U->GetFeet()); });
	// (a troop of its ashore over the sea that is nobody's - a saved game loaded with them there -: a guard by a Builder of
	// its there, else one of the landing party)
	for (AVLKing* U : TArray<AVLKing*>(Pool))
	{
		if (U->IsGarrisoned() || !OverSea(B, HomeLand, U->GetFeet()) || F.Escort.Contains(U) || InParty(U))
		{
			continue;
		}
		const bool bByEnvoy = Envoys.ContainsByPredicate([&](const AVLKing* E) { return !OverSea(B, E->GetFeet(), U->GetFeet()); });
		(bByEnvoy ? F.Escort : F.Ashore).AddUnique(U);
		Pool.Remove(U);
		for (FVLSquad& S : Squads)
		{
			S.Units.Remove(U);
		}
	}
	for (const TWeakObjectPtr<AVLKing>& U : F.Escort)
	{
		Pool.Remove(U.Get());
	}
	RunEnvoys(B, Envoys);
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

	// (2026-12-01) its ship lost and nothing under way: a new one at its harbour once it can pay for it (UVLHarbours::AIRebuy,
	// VLDock.cpp: a while after the loss, then every few seconds)
	if (!Ship && F.Stage == FVLFerry::EStage::Idle)
	{
		if (UVLHarbours* Harbours = UVLHarbours::Get(World))
		{
			Harbours->AIRebuy(Team);         // (ordered: built, then launched; FerryShip finds it then)
		}
	}
	if (!Ship)
	{
		F.bExpeditionWantsGold = false;
		if (F.Stage != FVLFerry::EStage::Idle)
		{
			Release(TEXT("its ship is lost"));
			F.Stage = FVLFerry::EStage::Idle;
		}
		return;
	}
	auto SetStage = [&](FVLFerry::EStage S)
	{
		if (S == FVLFerry::EStage::Idle && F.bExpedition)
		{
			// (an expedition over, landed or given up: the next one not at once)
			F.bExpedition = false;
			F.NextExpedition = Clock + 45.f;
		}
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
	// (batch 4) into a free berth by home, when it lies within reach of it: another ship in the harbour leaves the rest
	// of the quay free. (CanDock is the player's dock button: never set for the commander's ship, so it docked only at
	// the end of a course before)
	auto DockHome = [&]()
	{
		return F.bHasHome && FVector::Dist2D(Ship->GetActorLocation(), F.Home) < AVLTroopShip::DockRange && Ship->DockNear(F.Home);
	};

	F.bExpeditionWantsGold = false;     // (looked at afresh below, each time the ship lies idle at home)
	switch (F.Stage)
	{
	case FVLFerry::EStage::Idle:
	{
		if (!bAtHome)
		{
			// (a saved game loaded with the ship abroad, or pushed off its berth: home first)
			if (!Ship->IsSailing() && !Ship->IsDocking() && Clock - F.LastTry > 12.f)
			{
				if (!DockHome())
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
		if (Posture == EVLPosture::Defend || bFoeAtHome || !F.bHasHome)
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
		Body.Sort([](const AVLKing& A, const AVLKing& C) { return A.GetHealthFrac() > C.GetHealthFrac(); });
		// a mine expedition first, when one is due (its economy standing, a Builder to spare, the price in hand, and
		// home kept defended: MinAttackSize troops stay besides the guards)
		const float ExpeditionFrom = FMath::Clamp(Prof.FirstAttack * 0.6f, 150.f, 300.f);
		FVector VeinAt = FVector::ZeroVector;
		AActor* Vein = Clock >= FMath::Max(ExpeditionFrom, F.NextExpedition) ? ExpeditionVein(B, Envoys, &VeinAt) : nullptr;
		if (Vein)
		{
			const bool bEconomy = B->CountBuildings(EVLBuilding::Farm, Team) > 0 && B->CountBuildings(EVLBuilding::Barracks, Team) > 0 && B->CountBuildings(EVLBuilding::Range, Team) > 0;
			const VLBuild::FSpec* MineSpec = VLBuild::Spec(EVLBuilding::Mine);
			const bool bGold = MineSpec && B->CanAfford(Team, MineSpec->Cost);
			const int32 MaxBuilders = VLBuild::MaxBuilders(B->GetCastleLevel(Team));
			const bool bSpare = HomeBuilders.Num() >= 2 || (Prof.Builders <= 1 && HomeBuilders.Num() == 1 && AllBuilders.Num() < MaxBuilders);
			// the Builder: one not raising a site (nor with orders queued), the nearest the harbour
			AVLKing* Go = nullptr;
			float BestD = TNumericLimits<float>::Max();
			for (AVLKing* U : HomeBuilders)
			{
				const UVLBuilderWork* W = UVLBuilderWork::For(U, false);
				const FVLBuildingState* Job = (W && W->GetJob()) ? B->FindBuilding(W->GetJob()) : nullptr;
				if ((Job && Job->IsSite()) || (W && W->HasTasks()) || U->PendingGarrison.IsValid())
				{
					continue;
				}
				const float D = float(FVector::Dist2D(U->GetFeet(), F.Home));
				if (D < BestD)
				{
					BestD = D;
					Go = U;
				}
			}
			const int32 Guards = FMath::Clamp(Prof.BuilderGuards + 1, 1, 3);
			const bool bTroops = Body.Num() >= Guards + MinAttackSize;
			// (all there but the price: its building saves up for it, ManageBuilding)
			F.bExpeditionWantsGold = bEconomy && !bGold && bSpare && Go != nullptr;
			if (bEconomy && bGold && bSpare && Go && bTroops)
			{
				TArray<AVLKing*> Crew = { Go };
				for (int32 i = 0; i < Guards; ++i)
				{
					Crew.Add(Body[i]);
				}
				if (Ship->OrderBoard(Crew, true) > 0 && Go->PendingGarrison.Get() == Ship)
				{
					F.Party.Reset();
					for (AVLKing* U : Crew)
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
					F.bExpedition = true;
					F.Vein = Vein;
					F.Target = nullptr;
					F.LandAt = VeinAt;
					F.LastOrder = Clock;
					SetStage(FVLFerry::EStage::Boarding);
					++F.Expeditions;
					UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] ferry: expedition %d: %s and %d guard(s) go aboard %s for the free vein %s at %s"), Team, *FerryClk(Clock), F.Expeditions,
						*Go->GetDisplayName(), F.Party.Num() - 1, *Ship->GetName(), *Vein->GetName(), *VeinAt.ToCompactString());
					break;
				}
				// (they could not board: the other errands go on, and it tries again in a while)
				for (AVLKing* U : Crew)
				{
					if (U->PendingGarrison.Get() == Ship)
					{
						U->PendingGarrison = nullptr;
						U->StopOrder();
					}
				}
				F.NextExpedition = Clock + 30.f;
			}
			else if (VLAIDebugLevel() >= 1 && Clock - F.LastTry > 30.f)
			{
				F.LastTry = Clock;
				UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] ferry: expedition to %s waits (economy %d, gold %d, a Builder to spare %d (%d at home), troops %d of %d)"), Team, *FerryClk(Clock), *Vein->GetName(),
					bEconomy ? 1 : 0, bGold ? 1 : 0, bSpare && Go ? 1 : 0, HomeBuilders.Num(), Body.Num(), Guards + MinAttackSize);
			}
		}
		if (Clock < FMath::Max(Prof.FirstAttack, F.NextTrip))
		{
			break;
		}
		// (2026-12-02) the transport for this crossing: a Hulk lying at home for a party the troop ship cannot take (its big
		// landing waves: 48 aboard, off by two gangplanks), else the quicker troop ship
		if (AVLTroopShip* Better = FerryShip(B, Body.Num()); Better && Better != Ship && Better->NumAboard() == 0)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] ferry: %s (%s, %d aboard at most) takes the next crossing instead of %s (%d of the field army at home)"), Team, *FerryClk(Clock),
				*Better->GetName(), Better->KindName(), Better->GetCapacity(), *Ship->GetName(), Body.Num());
			Ship = Better;
			F.Ship = Better;
		}
		const int32 Room = Ship->GetCapacity();
		const int32 Want = FMath::Clamp(AttackWant(B), MinAttackSize, Room);
		if (Body.Num() < Want)
		{
			break;
		}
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
		const bool bLate = Clock - F.Since > (F.bExpedition ? 150.f : 240.f);
		// (an expedition sails late with its Builder aboard, whoever of its guards made it)
		const bool bEnough = F.bExpedition ? F.Party.ContainsByPredicate([Ship](const TWeakObjectPtr<AVLKing>& U) { return UVLBuilderWork::IsBuilder(U.Get()) && AVLTroopShip::Of(U.Get()) == Ship; })
			: Aboard >= MinAttackSize;
		if (bAll || (bLate && bEnough))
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
		// it lies off the shore: into the free berth in reach nearest where it would land (another ship at the quay, the
		// foe's own: the rest of it), else the course to a free berth further along that shore, else the course again;
		// after three tries, home with them
		if (Clock - F.LastTry > 6.f)
		{
			F.LastTry = Clock;
			if (Ship->DockNear(F.LandAt))
			{
				break;
			}
			FVLBerth Free;
			const UVLFleet* Fleet = UVLFleet::Get(World);
			if (F.Tries < 3 && Fleet && Fleet->FindBerth(FVector2D(F.LandAt), 6000.f, FVector2D(F.LandAt), Ship, Free)
				&& FVector::Dist2D(Free.Land, Ship->GetActorLocation()) > AVLTroopShip::DockRange * 0.5f && Ship->SailTo(Free.Land))
			{
				++F.Tries;
				UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] ferry: %s finds no free berth in reach: on to one at %s"), Team, *FerryClk(Clock), *Ship->GetName(), *Free.Land.ToCompactString());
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
		if (F.bExpedition)
		{
			// the Builder is one of its Builders over the sea from now on (RunEnvoys: it claims the vein at the next
			// look); the troops are its guards
			int32 Builders = 0, Guards = 0;
			for (const TWeakObjectPtr<AVLKing>& U : F.Party)
			{
				if (AVLTroopShip::Of(U.Get()) == Ship)
				{
					continue;
				}
				if (UVLBuilderWork::IsBuilder(U.Get()))
				{
					++Builders;
				}
				else
				{
					F.Escort.AddUnique(U);
					++Guards;
				}
			}
			F.Party.RemoveAll([&](const TWeakObjectPtr<AVLKing>& U) { return AVLTroopShip::Of(U.Get()) != Ship; });
			F.LastEnvoyLook = -100.f;
			F.EscortWard = nullptr;
			UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] ferry: expedition %d ashore: %d Builder(s) and %d guard(s) at %s, for %s"), Team, *FerryClk(Clock), F.Expeditions, Builders, Guards,
				*Ship->GetLandPoint().ToCompactString(), F.Vein.IsValid() ? *F.Vein->GetName() : TEXT("a vein"));
			SetStage(FVLFerry::EStage::Returning);
			SailHome();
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
			const bool bWasExpedition = F.bExpedition;
			SetStage(FVLFerry::EStage::Idle);
			// (an expedition's crossing took nobody's fight: the next attack keeps its own time)
			F.NextTrip = bWasExpedition ? FMath::Max(F.NextTrip, Clock + 15.f) : Clock + Prof.Regroup;
			UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] ferry: %s is home (crossing %d done; %d of its troops over the sea)"), Team, *FerryClk(Clock), *Ship->GetName(), F.Trips, F.Ashore.Num());
			break;
		}
		if (Clock - F.LastTry > 8.f)
		{
			if (!DockHome())
			{
				SailHome();
			}
			F.LastTry = Clock;
		}
		break;
	}
	}
}
