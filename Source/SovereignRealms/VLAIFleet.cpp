#include "VLEnemyAI.h"
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "VLTroopShip.h"
#include "VLGalleon.h"
#include "VLFleetKinds.h"
#include "VLDock.h"
#include "VLConstruction.h"
#include "Engine/World.h"
#include "Misc/ScopeExit.h"

// The commander's fleet (FVLCommander::RunFleet, FVLNavy in VLEnemyAI.h; the owner, 2026-12-02: the enemy AI should buy
// and use Galleons, Hulks and Scout Boats, "Definitely yes. There should be AI logic for that too").
//
// Only on a map where it has a harbour (UVLHarbours::HarbourOf): a map without one is as before. Every few seconds:
//
//   BUYING     from its own stores, at its harbour (UVLHarbours::Buy; at most MaxShips afloat and on order, every kind
//              together). A ship ordered is built first (2026-12-02: FVLShipOffer::BuildSeconds, one at a time a harbour)
//              and counts as one of its kind meanwhile: nothing is ordered twice, and while one is on order it orders
//              nothing else but a transport its ferry lacks:
//              1. a transport for its ferry (VLAIFerry.cpp), on a map of several lands: with none left (sunk, taken),
//                 a new one 20 s later, a Hulk when it can pay for one and has a big army (Prof.bHulk), else the troop
//                 ship. Before anything else, and without the reserve: its attacks go by it
//              2. a scout boat from Prof.ScoutFrom, cheap, to look at the foe's coast (another 2 min after one is lost)
//              3. a galleon (up to Prof.Galleons) from Prof.GalleonFrom, with spare gold (Prof.FleetReserve kept), when the
//                 foe has ships afloat or something by the shore its guns could reach
//              4. a Hulk besides the troop ship, on a map of several lands, with a big army at home and a free place
//              Not while it saves for a mine over the sea (FVLFerry::SavesForMine) nor with the foe at its door.
//   MENDING    each of its ships within reach of its harbour with a hull worn by an eighth or more (or 400): mended
//              there when it can pay (UVLHarbours::Repair), keeping 100 gold unless the ship came home to be mended.
//   GALLEONS   below Prof.ShipRetreat of its hull: home to be mended. Else a foe's ship it has seen lately within
//              HuntRange (the nearest); else, while its ferry crosses, what of the foe's stands by the shore where the
//              ferry lands, else it sails with the ferry; else the foe's nearest building (or troops it sees) by the
//              shore; else it lies at its station off its harbour. It closes in by itself to a point of open water
//              with room for its hull (never so near the land that it docks, where it could be stormed) within its
//              guns' reach, and then takes the target as its mark (AVLGalleon::OrderAttack: a broadside swung round).
//   SCOUTS     patrol off the foe's coast (the open sea in the middle, the water nearest his castle, off his harbour):
//              its ships see as the fog's ships do (Observe takes them as eyes: a scout boat 1.6 times as far). A foe's
//              galleon seen within its guns' reach and more: away toward home for a while. Hurt: home to be mended.
//   HULKS      its ferry's: a party bigger than the troop ship takes goes in the Hulk (FVLCommander::FerryShip).
//
// Robust to ships that change side (stormed: VLTroopShipBoarding.cpp) or are lost: its ships are asked of the fleet by
// side at every look, and what each was about is dropped with it. `vl.AIDebug 1` logs more ("fleet:" lines).

namespace
{
	constexpr float LookEvery = 2.f;
	/** cm of open water all round a point a warship stops at: more than the 14 m within which a course's end by land
	 *  docks (AVLTroopShip::StartLeg), so it never lies alongside the foe's shore with its gangplank out. */
	constexpr float StandRoom = 1500.f;
	constexpr float HuntRange = 30000.f;
	constexpr float FleeRange = AVLGalleon::GunRange + 2600.f;
	constexpr float BigArmy = 22.f;

	FString FleetClk(float T)
	{
		return FString::Printf(TEXT("%d:%02d"), int32(T) / 60, int32(T) % 60);
	}

	const TCHAR* NavyTaskName(FVLNavy::ETask T)
	{
		switch (T)
		{
		case FVLNavy::ETask::Station: return TEXT("station");
		case FVLNavy::ETask::Hunt: return TEXT("hunt");
		case FVLNavy::ETask::Bombard: return TEXT("bombard");
		case FVLNavy::ETask::Escort: return TEXT("escort");
		case FVLNavy::ETask::Patrol: return TEXT("patrol");
		case FVLNavy::ETask::Flee: return TEXT("flee");
		case FVLNavy::ETask::Mend: return TEXT("mend");
		default: return TEXT("none");
		}
	}

	int32 OfferOf(uint8 Kind)
	{
		return UVLHarbours::Offers().IndexOfByPredicate([Kind](const FVLShipOffer& O) { return O.Kind == Kind; });
	}

	/** cm from a point to a mark: a ship's hull, a troop's feet, a building's walls. */
	float MarkDistance(const UVLBattle* B, const AActor* Mark, const FVector& P)
	{
		if (const AVLTroopShip* Ship = Cast<AVLTroopShip>(Mark))
		{
			return Ship->HullDistance(P);
		}
		if (const AVLKing* U = Cast<AVLKing>(Mark))
		{
			return float(FVector::Dist2D(U->GetFeet(), P));
		}
		return B && Mark ? B->DistanceTo(Mark, P) : TNumericLimits<float>::Max();
	}
}

bool FVLCommander::StandOff(UVLBattle* B, const FVector2D& From, const FVector2D& Target, TFunctionRef<float(const FVector2D&)> DistTo, float MinR, float MaxR, float Within, FVector2D& Out) const
{
	const UVLFleet* Fleet = B ? UVLFleet::Get(B->GetWorld()) : nullptr;
	if (!Fleet)
	{
		return false;
	}
	// rings of points round the target, the open water with room all round, within reach; the nearest From that a ship
	// there can sail to
	struct FCand { FVector2D P; float D; };
	TArray<FCand> Cands;
	for (float R = MinR; R <= MaxR + 1.f; R += 300.f)
	{
		const int32 N = FMath::Clamp(FMath::CeilToInt(2.f * PI * FMath::Max(R, 300.f) / 600.f), 8, 48);
		for (int32 i = 0; i < N; ++i)
		{
			const float A = 2.f * PI * (i + 0.5f * (int32(R / 300.f) & 1)) / N;
			const FVector2D P = Target + FVector2D(FMath::Cos(A), FMath::Sin(A)) * R;
			if (!Fleet->IsOpen(P) || Fleet->RoomAt(P) < StandRoom || DistTo(P) > Within)
			{
				continue;
			}
			// (the chart's room is counted in cells along the grid: land on a diagonal can be nearer. A course's end with
			// land within 14 m docks there, AVLTroopShip::StartLeg: measured as it does)
			FVector2D Land;
			if (Fleet->NearestLand(P, StandRoom, Land))
			{
				continue;
			}
			Cands.Add({ P, float(FVector2D::Distance(P, From)) });
		}
	}
	Cands.Sort([](const FCand& A, const FCand& C) { return A.D < C.D; });
	for (int32 i = 0; i < FMath::Min(Cands.Num(), 8); ++i)
	{
		FVector2D Snap;
		if (Fleet->NearestOpen(From, Cands[i].P, 300.f, Snap) && FVector2D::Distance(Snap, Cands[i].P) < 360.f)
		{
			Out = Cands[i].P;
			return true;
		}
	}
	return false;
}

bool FVLCommander::SendToMend(UVLBattle* B, int32 Harbour, AVLTroopShip* Ship, FVLNavy::FShipTask& T)
{
	UVLHarbours* Harbours = UVLHarbours::Get(B->GetWorld());
	if (!Harbours || !Harbours->GetHarbours().IsValidIndex(Harbour))
	{
		return false;
	}
	if (Harbours->InReach(Harbour, Ship))
	{
		return true;
	}
	if ((Ship->IsSailing() || Ship->IsDocking()) && Clock - T.LastOrder < 20.f)
	{
		return false;
	}
	const FVector At = Harbours->GetHarbours()[Harbour].At;
	if (FVector::Dist2D(Ship->GetActorLocation(), At) < AVLTroopShip::DockRange && Ship->DockNear(At))
	{
		T.LastOrder = Clock;
		return false;
	}
	if (AVLGalleon* G = Cast<AVLGalleon>(Ship))
	{
		G->ClearMark();
	}
	Ship->SailTo(At);           // (a point of land: it docks there)
	T.Goal = At;
	T.LastOrder = Clock;
	return false;
}

AActor* FVLCommander::ShoreTarget(UVLBattle* B, AVLTroopShip* Ship, const FVector* Near, float NearRadius, FVector& OutStand)
{
	const FVector Me = Ship->GetActorLocation();
	const FVector2D From(Me);
	const float Reach = AVLGalleon::GunRange * 0.82f;
	AActor* Best = nullptr;
	float BestScore = TNumericLimits<float>::Max();
	// the foe's buildings (it knows where they stand): one with a point of the water to shell it from (looked for once
	// in a while each)
	for (const FVLBuildingState& S : B->GetBuildings())
	{
		AActor* A = S.Actor.Get();
		if (!A || S.Team != Foe() || !S.IsAlive())
		{
			continue;
		}
		const FVector At = A->GetActorLocation();
		if (Near ? FVector::Dist2D(At, *Near) > NearRadius : FVector::Dist2D(At, Me) > HuntRange)
		{
			continue;
		}
		FVector4f& Stand = Navy.Stands.FindOrAdd(A, FVector4f(0.f, 0.f, -1.f, -1000.f));
		if (Stand.Z < 0.f || Clock - Stand.W > 90.f)
		{
			FVector2D P;
			const float Z = At.Z;
			const bool bOk = StandOff(B, From, FVector2D(At), [B, A, Z](const FVector2D& Q) { return B->DistanceTo(A, FVector(Q.X, Q.Y, Z)); }, 1500.f, Reach + 1800.f, Reach, P);
			Stand = FVector4f(float(P.X), float(P.Y), bOk ? 1.f : 0.f, Clock);
		}
		if (Stand.Z < 0.5f)
		{
			continue;
		}
		const FVector2D P(Stand.X, Stand.Y);
		if (B->DistanceTo(A, FVector(P.X, P.Y, At.Z)) > Reach)
		{
			continue;
		}
		// (the nearest first; the castle and the towers, which take long and shoot back, after what stands as near)
		const float Score = float(FVector2D::Distance(P, From)) * (S.Kind == EVLBuilding::Castle ? 1.3f : (S.Kind == EVLBuilding::Tower ? 1.4f : 1.f));
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = A;
			OutStand = FVector(P.X, P.Y, Me.Z);
		}
	}
	if (Best)
	{
		return Best;
	}
	// troops of his it sees by the shore (the nearest few)
	TArray<const FVLSighting*> Fresh;
	for (const FVLSighting& S : Seen)
	{
		if (S.Unit.IsValid() && S.Unit->IsAlive() && !AVLTroopShip::Of(S.Unit.Get()) && Clock - S.Time < 4.f
			&& FVector2D::Distance(S.Pos, Near ? FVector2D(*Near) : From) < (Near ? NearRadius : AVLGalleon::GunRange + 3000.f))
		{
			Fresh.Add(&S);
		}
	}
	Fresh.Sort([From](const FVLSighting& A, const FVLSighting& C) { return FVector2D::DistSquared(A.Pos, From) < FVector2D::DistSquared(C.Pos, From); });
	for (int32 i = 0; i < FMath::Min(Fresh.Num(), 4); ++i)
	{
		const FVector2D T = Fresh[i]->Pos;
		FVector2D P;
		if (StandOff(B, From, T, [T](const FVector2D& Q) { return float(FVector2D::Distance(Q, T)); }, 1500.f, Reach, Reach, P))
		{
			OutStand = FVector(P.X, P.Y, Me.Z);
			return Fresh[i]->Unit.Get();
		}
	}
	return nullptr;
}

void FVLCommander::RunGalleon(UVLBattle* B, int32 Harbour, AVLTroopShip* Ship, FVLNavy::FShipTask& T)
{
	AVLGalleon* G = Cast<AVLGalleon>(Ship);
	if (!G)
	{
		return;
	}
	const FVector Me = Ship->GetActorLocation();
	auto SetTask = [&](FVLNavy::ETask Task, AActor* Target, const FString& Why)
	{
		if (T.Task != Task || T.Target.Get() != Target)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] fleet: %s %s%s%s (%s)"), Team, *FleetClk(Clock), *Ship->GetName(), NavyTaskName(Task), Target ? TEXT(" ") : TEXT(""),
				Target ? *Target->GetName() : TEXT(""), *Why);
			T.Task = Task;
			T.Target = Target;
			T.Since = Clock;
			T.LastOrder = -100.f;
		}
	};
	// ---- hurt: home to be mended (FleetMend mends it there); whole again, out once more
	const float Frac = Ship->GetHealthFrac();
	if (T.Task == FVLNavy::ETask::Mend && Frac < 0.95f)
	{
		SendToMend(B, Harbour, Ship, T);
		return;
	}
	if (Frac < Prof.ShipRetreat)
	{
		G->ClearMark();
		SetTask(FVLNavy::ETask::Mend, nullptr, FString::Printf(TEXT("hull %.0f%%: home to be mended"), Frac * 100.f));
		SendToMend(B, Harbour, Ship, T);
		return;
	}
	// ---- closes in on a mark: to a point of the water in its guns' reach; once in reach, its mark (a broadside round)
	auto Engage = [&](AActor* Target, FVLNavy::ETask Task, const FVector* Stand, const FString& Why)
	{
		SetTask(Task, Target, Why);
		const float Dist = MarkDistance(B, Target, Me);
		if (Dist <= AVLGalleon::GunRange * 0.85f)
		{
			if (Ship->IsSailing() && !Ship->IsDocking())
			{
				Ship->StopSailing();        // (near enough: it heaves to)
			}
			if (G->GetMark() != Target)
			{
				G->OrderAttack(Target);
			}
			return;
		}
		const bool bMoving = Cast<AVLTroopShip>(Target) || Cast<AVLKing>(Target);
		if (Ship->IsSailing() && Clock - T.LastOrder < (bMoving ? 6.f : 20.f))
		{
			return;
		}
		FVector2D P;
		bool bOk = false;
		if (Stand)
		{
			P = FVector2D(*Stand);
			bOk = true;
		}
		else
		{
			const FVector At = Target->GetActorLocation();
			bOk = StandOff(B, FVector2D(Me), FVector2D(At), [B, Target, At](const FVector2D& Q) { return MarkDistance(B, Target, FVector(Q.X, Q.Y, At.Z)); }, 1500.f, AVLGalleon::GunRange * 0.82f + 1200.f, AVLGalleon::GunRange * 0.82f, P);
		}
		if (!bOk)
		{
			if (VLAIDebugLevel() >= 1)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] fleet: %s finds no water to reach %s from"), Team, *FleetClk(Clock), *Ship->GetName(), *Target->GetName());
			}
			Navy.Stands.Add(Target, FVector4f(0.f, 0.f, 0.f, Clock));     // (not tried again for a while)
			T.Target = nullptr;
			T.Task = FVLNavy::ETask::None;
			return;
		}
		G->ClearMark();
		if (Ship->SailTo(FVector(P.X, P.Y, Me.Z)))
		{
			T.Goal = FVector(P.X, P.Y, Me.Z);
			if (VLAIDebugLevel() >= 1 || T.LastOrder < -50.f)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] fleet: %s sails to %.0f %.0f to bring its guns to bear on %s (%.0f m off)"), Team, *FleetClk(Clock), *Ship->GetName(), P.X, P.Y,
					*Target->GetName(), Dist / 100.f);
			}
		}
		T.LastOrder = Clock;
	};

	// ---- a foe's ship it has seen lately within reach: the nearest
	AVLTroopShip* Prey = nullptr;
	float PreyD = HuntRange;
	for (const TPair<TWeakObjectPtr<AVLTroopShip>, FVector4f>& K : Navy.FoeShips)
	{
		AVLTroopShip* S = K.Key.Get();
		const FVector4f* NoWater = S ? Navy.Stands.Find(S) : nullptr;
		if (S && S->IsAfloat() && S->GetTeam() == Foe() && Clock - K.Value.W < 30.f && !(NoWater && NoWater->Z < 0.5f && Clock - NoWater->W < 20.f))
		{
			const float D = float(FVector::Dist2D(S->GetActorLocation(), Me));
			if (D < PreyD)
			{
				PreyD = D;
				Prey = S;
			}
		}
	}
	if (Prey)
	{
		Engage(Prey, FVLNavy::ETask::Hunt, nullptr, FString::Printf(TEXT("a foe's %s %.0f m off"), Prey->KindName(), PreyD / 100.f));
		return;
	}
	// ---- its ferry crossing: what stands by the shore where it lands, else it sails with it
	FVector Stand;
	const AVLTroopShip* FerryNow = Ferry.Ship.Get();
	const bool bEscort = FerryNow && FerryNow->IsAfloat() && (Ferry.Stage == FVLFerry::EStage::Crossing || Ferry.Stage == FVLFerry::EStage::Landing);
	if (bEscort)
	{
		if (AActor* Near = ShoreTarget(B, Ship, &Ferry.LandAt, 9000.f, Stand))
		{
			Engage(Near, FVLNavy::ETask::Bombard, &Stand, TEXT("by the shore where its ferry lands"));
			return;
		}
		SetTask(FVLNavy::ETask::Escort, nullptr, FString::Printf(TEXT("with its ferry %s"), *FerryNow->GetName()));
		const FVector F = FerryNow->GetActorLocation();
		if (FVector::Dist2D(F, Me) > 4500.f && Clock - T.LastOrder > 8.f)
		{
			// (open water near it with room all round: never alongside the shore where the ferry docks)
			const FVector2D F2(F);
			FVector2D Off;
			if (StandOff(B, FVector2D(Me), F2, [F2](const FVector2D& Q) { return float(FVector2D::Distance(Q, F2)); }, 1500.f, 5000.f, 5000.f, Off)
				&& Ship->SailTo(FVector(Off.X, Off.Y, Me.Z)))
			{
				T.Goal = FVector(Off.X, Off.Y, Me.Z);
			}
			T.LastOrder = Clock;
		}
		return;
	}
	// ---- what of the foe's stands by the shore
	if (AActor* Shore = ShoreTarget(B, Ship, nullptr, 0.f, Stand))
	{
		Engage(Shore, FVLNavy::ETask::Bombard, &Stand, TEXT("by the shore"));
		return;
	}
	// ---- nothing to do: at its station off its harbour
	SetTask(FVLNavy::ETask::Station, nullptr, TEXT("nothing in reach"));
	if (Navy.bStation && FVector::Dist2D(Navy.Station, Me) > 2500.f && !Ship->IsSailing() && Clock - T.LastOrder > 10.f)
	{
		G->ClearMark();
		Ship->SailTo(FVector(Navy.Station.X, Navy.Station.Y, Me.Z));
		T.Goal = Navy.Station;
		T.LastOrder = Clock;
	}
}

void FVLCommander::RunScout(UVLBattle* B, int32 Harbour, AVLTroopShip* Ship, FVLNavy::FShipTask& T)
{
	const FVector Me = Ship->GetActorLocation();
	auto SetTask = [&](FVLNavy::ETask Task, const FString& Why)
	{
		if (T.Task != Task)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] fleet: %s %s (%s)"), Team, *FleetClk(Clock), *Ship->GetName(), NavyTaskName(Task), *Why);
			T.Task = Task;
			T.Target = nullptr;
			T.Since = Clock;
			T.LastOrder = -100.f;
		}
	};
	// ---- hurt: home to be mended
	const float Frac = Ship->GetHealthFrac();
	const float Retreat = FMath::Min(Prof.ShipRetreat + 0.1f, 0.6f);
	if (T.Task == FVLNavy::ETask::Mend && Frac < 0.95f)
	{
		SendToMend(B, Harbour, Ship, T);
		return;
	}
	if (Frac < Retreat)
	{
		SetTask(FVLNavy::ETask::Mend, FString::Printf(TEXT("hull %.0f%%: home to be mended"), Frac * 100.f));
		SendToMend(B, Harbour, Ship, T);
		return;
	}
	// ---- a foe's galleon near: away, toward home
	const AVLTroopShip* Gun = nullptr;
	float GunD = FleeRange;
	for (const TPair<TWeakObjectPtr<AVLTroopShip>, FVector4f>& K : Navy.FoeShips)
	{
		const AVLTroopShip* S = K.Key.Get();
		if (S && S->IsAfloat() && S->GetTeam() == Foe() && S->ShipKind() == 1 && Clock - K.Value.W < 8.f)
		{
			const float D = float(FVector::Dist2D(S->GetActorLocation(), Me));
			if (D < GunD)
			{
				GunD = D;
				Gun = S;
			}
		}
	}
	if (Gun)
	{
		SetTask(FVLNavy::ETask::Flee, FString::Printf(TEXT("a foe's galleon %s %.0f m off"), *Gun->GetName(), GunD / 100.f));
		if (Clock - T.LastOrder > 5.f)
		{
			const FVector Away = (Me - Gun->GetActorLocation()).GetSafeNormal2D();
			FVector To = Navy.bStation ? Navy.Station : Me + Away * 9000.f;
			if (FVector::DotProduct((To - Me).GetSafeNormal2D(), Away) < -0.2f)
			{
				To = Me + Away * 9000.f;        // (home lies past the galleon: straight away from it)
			}
			if (!Ship->SailTo(FVector(To.X, To.Y, Me.Z)))
			{
				Ship->SailTo(FVector(Navy.Station.X, Navy.Station.Y, Me.Z));
			}
			T.Goal = To;
			T.LastOrder = Clock;
		}
		return;
	}
	if (T.Task == FVLNavy::ETask::Flee && Clock - T.Since < 12.f)
	{
		return;             // (a while away before it goes back)
	}
	// ---- its patrol off the foe's coast
	if (Navy.ScoutRoute.Num() == 0)
	{
		SetTask(FVLNavy::ETask::Station, TEXT("no water off the foe's coast"));
		return;
	}
	if ((T.Task != FVLNavy::ETask::Patrol || !Ship->IsPatrolling()) && Clock - T.LastOrder > 5.f)
	{
		SetTask(FVLNavy::ETask::Patrol, FString::Printf(TEXT("%d points off the foe's coast"), Navy.ScoutRoute.Num()));
		T.LastOrder = Clock;
		if (Ship->OrderPatrol(Navy.ScoutRoute[0], false))
		{
			for (int32 i = 1; i < Navy.ScoutRoute.Num(); ++i)
			{
				Ship->OrderPatrol(Navy.ScoutRoute[i], true);
			}
		}
		else if (VLAIDebugLevel() >= 1)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] fleet: %s cannot patrol there"), Team, *FleetClk(Clock), *Ship->GetName());
		}
	}
}

void FVLCommander::FleetMend(UVLBattle* B, int32 Harbour, const TArray<AVLTroopShip*>& Own)
{
	UVLHarbours* Harbours = UVLHarbours::Get(B->GetWorld());
	if (!Harbours)
	{
		return;
	}
	for (AVLTroopShip* Ship : Own)
	{
		const float Lacks = Ship->GetMaxHealth() - Ship->GetHealth();
		if (Lacks < 1.f || (Ship->GetHealthFrac() > 0.875f && Lacks < 400.f) || !Harbours->InReach(Harbour, Ship))
		{
			continue;
		}
		const FVLNavy::FShipTask* T = Navy.Tasks.Find(Ship);
		const int32 Keep = (T && T->Task == FVLNavy::ETask::Mend) ? 0 : 100;
		const FVLCost Cost = UVLHarbours::RepairCost(Ship);
		if (B->GetStock(Team, EVLRes::Gold) < Cost.Gold + Keep || Harbours->CanRepair(Harbour, Team, Ship) != EVLHarbourNo::None)
		{
			continue;
		}
		const float Before = Ship->GetHealth();
		if (Harbours->Repair(Harbour, Team, Ship, true))
		{
			++Navy.Repairs;
			// (2026-12-10: mended over time from here, UVLHarbours::TickMending, and not while it is under fire)
			UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] fleet: %s (%s) under repair at its harbour, hull %.0f, %.0f to mend (%d gold)"), Team, *FleetClk(Clock), *Ship->GetName(), Ship->KindName(), Before,
				Ship->GetMendLeft(), Cost.Gold);
		}
	}
}

void FVLCommander::FleetBuy(UVLBattle* B, int32 Harbour, const TArray<AVLTroopShip*>& Own)
{
	UVLHarbours* Harbours = UVLHarbours::Get(B->GetWorld());
	const UVLGrid* Grid = UVLGrid::Get(B->GetWorld());
	if (!Harbours || Clock < Navy.NextBuy)
	{
		return;
	}
	const bool bSeveral = Grid && Grid->IsBuilt() && Grid->HasSeveralLands();
	int32 N[4] = { 0, 0, 0, 0 };
	for (const AVLTroopShip* S : Own)
	{
		++N[FMath::Clamp(int32(S->ShipKind()), 0, 3)];
	}
	// (2026-12-02) the ships it has on order, being built or waiting at its harbour, count as its own: none ordered twice
	int32 OnOrder = 0;
	for (uint8 Kind = 0; Kind < 4; ++Kind)
	{
		const int32 Q = Harbours->CountQueued(Team, INDEX_NONE, Kind);
		N[Kind] += Q;
		OnOrder += Q;
	}
	const int32 Gold = B->GetStock(Team, EVLRes::Gold);
	const int32 Food = B->GetStock(Team, EVLRes::Food);
	// what it wants in hand to buy a kind: its price and the reserve, but never more than its stores hold (a castle of
	// the first level holds 600 of each: a galleon then takes all of it - spare gold is a full store)
	auto Need = [&](uint8 Kind, int32 Reserve, int32& OutGold, int32& OutFood)
	{
		const FVLCost C = UVLHarbours::ShipCost(OfferOf(Kind));
		OutGold = FMath::Max(C.Gold, FMath::Min(C.Gold + Reserve, int32(B->GetStorage(Team, EVLRes::Gold) * 0.95f)));
		OutFood = C.Food;      // (food is what its troops cost: the reserve is gold's only - on the Sundered Isles it keeps next to none)
	};
	auto Spare = [&](uint8 Kind, int32 Reserve)
	{
		int32 G = 0, F = 0;
		Need(Kind, Reserve, G, F);
		return Gold >= G && Food >= F;
	};
	const int32 WasSaving = Navy.SaveGold;
	Navy.SaveGold = Navy.SaveFood = 0;      // (looked at afresh: the galleon's case below sets it)
	ON_SCOPE_EXIT
	{
		if (Navy.SaveGold > 0 && WasSaving == 0)
		{
			Navy.SaveSince = Clock;
			UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] fleet: saves for a galleon (%d gold + %d food in hand; %d + %d now)"), Team, *FleetClk(Clock), Navy.SaveGold, Navy.SaveFood, Gold, Food);
		}
		else if (Navy.SaveGold == 0 && WasSaving > 0)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] fleet: no longer saves for a galleon"), Team, *FleetClk(Clock));
		}
	};
	if (Own.Num() + OnOrder >= UVLHarbours::MaxShips)
	{
		return;
	}
	auto Try = [&](uint8 Kind, const FString& Why)
	{
		const int32 Offer = OfferOf(Kind);
		const EVLHarbourNo No = Offer == INDEX_NONE ? EVLHarbourNo::NoShip : Harbours->CanBuy(Harbour, Team, Offer);
		if (No != EVLHarbourNo::None)
		{
			if (VLAIDebugLevel() >= 1)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] fleet: would buy a %s (%s) but: %s"), Team, *FleetClk(Clock), Offer != INDEX_NONE ? *UVLHarbours::Offers()[Offer].Name : TEXT("ship"), *Why,
					*UVLHarbours::Why(No));
			}
			Navy.NextBuy = Clock + 6.f;
			return false;
		}
		const int32 Order = Harbours->Buy(Harbour, Team, Offer, true);
		if (Order == INDEX_NONE)
		{
			Navy.NextBuy = Clock + 6.f;
			return false;
		}
		++Navy.Bought[FMath::Clamp(int32(Kind), 0, 3)];
		Navy.NextBuy = Clock + 12.f;
		UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] fleet: orders a %s (%s) at its harbour (order %d, built in %.0f s); %d ship(s) afloat, %d on order, %d gold left"), Team, *FleetClk(Clock),
			*UVLHarbours::Offers()[Offer].Name, *Why, Order, UVLHarbours::BuildTime(Offer), Own.Num(), OnOrder + 1, B->GetStock(Team, EVLRes::Gold));
		return true;
	};
	// its army at home (the Hulk's case: a big landing wave to carry)
	int32 Army = 0;
	{
		TArray<AVLKing*> Mine;
		B->GetUnits(Team, Mine, true);
		const AActor* Castle = B->GetCastle(Team);
		for (const AVLKing* U : Mine)
		{
			const EVLUnitKind K = U->KindId();
			if (K != EVLUnitKind::Builder && K != EVLUnitKind::Spy && !U->IsSiege() && Castle && !OverSea(B, Castle->GetActorLocation(), U->GetFeet()))
			{
				++Army;
			}
		}
	}
	const bool bBig = Prof.bHulk && Army >= BigArmy;
	const bool bBusy = Ferry.SavesForMine() || (Posture == EVLPosture::Defend && bFoeAtHome);

	// 1. a transport for its ferry (a map of several lands): its attacks go by it
	if (bSeveral)
	{
		if (N[0] + N[2] == 0)
		{
			if (Navy.NoTransportSince < 0.f)
			{
				Navy.NoTransportSince = Clock;
			}
			if (Clock - Navy.NoTransportSince >= 20.f)
			{
				if (!(bBig && Spare(2, 0) && Try(2, FString::Printf(TEXT("its ferry's, for an army of %d"), Army))))
				{
					Try(0, TEXT("its ferry's"));
				}
			}
			return;         // (saves for it first)
		}
		Navy.NoTransportSince = -1.f;
	}
	if (bBusy || OnOrder > 0)
	{
		return;         // (also while a ship of its is being built: one order at a time besides its ferry's transport)
	}
	// 2. a scout boat, early and cheap
	const float ScoutAgain = Difficulty <= 0 ? 240.f : 120.f;
	if (N[3] == 0 && Clock >= Prof.ScoutFrom && Clock - Navy.ScoutLostAt >= ScoutAgain)
	{
		if (!Spare(3, Prof.FleetReserve / 2) || Try(3, TEXT("to look at the foe's coast")))
		{
			return;         // (bought; or the scout boat first: no saving for a galleon before it)
		}
	}
	// 3. a galleon, with spare gold, when the foe has ships or something by the shore
	if (N[1] < Prof.Galleons && Clock >= Prof.GalleonFrom && Clock - Navy.GalleonLostAt >= 60.f)
	{
		int32 FoeShips = 0;
		if (const UVLFleet* Fleet = UVLFleet::Get(B->GetWorld()))
		{
			for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
			{
				FoeShips += (S.IsValid() && S->GetTeam() == Foe() && S->IsAfloat()) ? 1 : 0;
			}
		}
		int32 Shore = 0;
		for (const TPair<TWeakObjectPtr<AActor>, FVector4f>& K : Navy.Stands)
		{
			Shore += (K.Key.IsValid() && K.Value.Z > 0.5f && B->IsAlive(K.Key.Get()) && B->TeamOf(K.Key.Get()) == Foe()) ? 1 : 0;
		}
		if (FoeShips == 0 && Shore == 0 && Navy.bStation)
		{
			// (nothing known yet by the shore: a look at the foe's buildings from its station)
			for (const FVLBuildingState& S : B->GetBuildings())
			{
				if (S.Team != Foe() || !S.IsAlive() || !S.Actor.IsValid() || Navy.Stands.Contains(S.Actor))
				{
					continue;
				}
				AActor* A = S.Actor.Get();
				const float Z = A->GetActorLocation().Z;
				FVector2D P;
				const bool bOk = StandOff(B, FVector2D(Navy.Station), FVector2D(A->GetActorLocation()), [B, A, Z](const FVector2D& Q) { return B->DistanceTo(A, FVector(Q.X, Q.Y, Z)); }, 1500.f,
					AVLGalleon::GunRange * 0.82f + 1800.f, AVLGalleon::GunRange * 0.82f, P);
				Navy.Stands.Add(A, FVector4f(float(P.X), float(P.Y), bOk ? 1.f : 0.f, Clock));
				Shore += bOk ? 1 : 0;
			}
		}
		if (FoeShips > 0 || Shore > 0)
		{
			if (Spare(1, Prof.FleetReserve))
			{
				if (Try(1, FString::Printf(TEXT("the foe has %d ship(s) and %d building(s) by the shore"), FoeShips, Shore)))
				{
					Navy.SaveSince = -1.f;
					return;
				}
			}
			else if (Clock >= Navy.NoSaveUntil)
			{
				// all else there: it saves for it (its building and recruiting leave the price in hand), for a while
				if (WasSaving > 0 && Navy.SaveSince >= 0.f && Clock - Navy.SaveSince > FVLNavy::SaveFor)
				{
					Navy.NoSaveUntil = Clock + 150.f;
					Navy.SaveSince = -1.f;
				}
				else
				{
					Need(1, Prof.FleetReserve, Navy.SaveGold, Navy.SaveFood);
					return;         // (and nothing else meanwhile)
				}
			}
		}
	}
	// 4. a Hulk besides the troop ship, for its big landing waves
	if (bSeveral && bBig && N[2] == 0 && Clock >= Prof.FirstAttack && Spare(2, Prof.FleetReserve))
	{
		Try(2, FString::Printf(TEXT("its landing waves, an army of %d"), Army));
	}
}

void FVLCommander::RunFleet(UVLBattle* B)
{
	if (Clock < Navy.NextLook)
	{
		return;
	}
	Navy.NextLook = Clock + LookEvery;
	UWorld* World = B->GetWorld();
	UVLHarbours* Harbours = UVLHarbours::Get(World);
	UVLFleet* Fleet = UVLFleet::Get(World);
	if (!Harbours || !Fleet || B->IsNetClient())
	{
		return;
	}
	const int32 Harbour = Harbours->HarbourOf(Team);
	if (!Navy.bLooked && Clock > 5.f)
	{
		Navy.bLooked = true;
		Navy.bHarbour = Harbour != INDEX_NONE;
		UE_LOG(LogSovereignRealms, Log, TEXT("AI %d fleet: %s"), Team, Navy.bHarbour ? TEXT("it has a harbour: it buys and sails ships") : TEXT("no harbour of its on this map: no fleet"));
	}
	if (Harbour == INDEX_NONE)
	{
		return;             // (a map without a harbour of its: as before)
	}

	// ---- its ships, asked afresh: of its side and afloat (one sunk or taken by the foe is no longer among them)
	TArray<AVLTroopShip*> Own;
	bool bChart = false;
	for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
	{
		if (AVLTroopShip* Ship = S.Get(); Ship && Ship->GetTeam() == Team && Ship->IsAfloat())
		{
			Own.Add(Ship);
			bChart = bChart || Fleet->EnsureChart(Ship->GetActorLocation().Z);
		}
	}
	for (auto It = Navy.Tasks.CreateIterator(); It; ++It)
	{
		if (!Own.Contains(It.Key().Get()))
		{
			It.RemoveCurrent();
		}
	}
	int32 Scouts = 0, Galleons = 0;
	for (const AVLTroopShip* S : Own)
	{
		Scouts += S->ShipKind() == 3 ? 1 : 0;
		Galleons += S->ShipKind() == 1 ? 1 : 0;
	}
	if (Scouts < Navy.ScoutsHad)
	{
		Navy.ScoutLostAt = Clock;
		UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] fleet: a scout boat lost"), Team, *FleetClk(Clock));
	}
	if (Galleons < Navy.GalleonsHad)
	{
		Navy.GalleonLostAt = Clock;
		UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] fleet: a galleon lost"), Team, *FleetClk(Clock));
	}
	Navy.ScoutsHad = Scouts;
	Navy.GalleonsHad = Galleons;

	// ---- the foe's ships it sees: by its ships (their view), its troops and its buildings
	TArray<AVLKing*> Ours;
	B->GetUnits(Team, Ours);
	for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
	{
		AVLTroopShip* Ship = S.Get();
		if (!Ship || Ship->GetTeam() != Foe() || !Ship->IsAfloat())
		{
			continue;
		}
		const FVector P = Ship->GetActorLocation();
		bool bSeen = false;
		for (const AVLTroopShip* Mine : Own)
		{
			bSeen |= FVector::Dist2D(Mine->GetActorLocation(), P) < ShipSight * Mine->SightScale;
		}
		for (int32 i = 0; i < Ours.Num() && !bSeen; ++i)
		{
			bSeen = Ship->HullDistance(Ours[i]->GetFeet()) < SightRadius;
		}
		for (const FVLBuildingState& Bld : B->GetBuildings())
		{
			if (bSeen)
			{
				break;
			}
			bSeen = Bld.Team == Team && Bld.IsAlive() && Bld.Actor.IsValid() && Ship->HullDistance(Bld.Actor->GetActorLocation()) < SightRadius + 1000.f;
		}
		if (bSeen)
		{
			if (!Navy.FoeShips.Contains(Ship) && VLAIDebugLevel() >= 1)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("AI %d [%s] fleet: sees the foe's %s %s"), Team, *FleetClk(Clock), Ship->KindName(), *Ship->GetName());
			}
			Navy.FoeShips.Add(Ship, FVector4f(float(P.X), float(P.Y), float(P.Z), Clock));
		}
	}
	for (auto It = Navy.FoeShips.CreateIterator(); It; ++It)
	{
		const AVLTroopShip* S = It.Key().Get();
		if (!S || !S->IsAfloat() || S->GetTeam() != Foe() || Clock - It.Value().W > 90.f)
		{
			It.RemoveCurrent();
		}
	}

	// ---- where its warships lie when idle, and its scout boats' patrol
	const FVLHarbour& Home = Harbours->GetHarbours()[Harbour];
	const AActor* FoeCastle = B->GetCastle(Foe());
	const AActor* Castle = B->GetCastle(Team);
	if (bChart && !Navy.bStation)
	{
		FVector2D Dir = FoeCastle ? FVector2D(FoeCastle->GetActorLocation() - Home.At).GetSafeNormal() : FVector2D(1.f, 0.f);
		const FVector2D Want = FVector2D(Home.At) + Dir * 4500.f;
		FVector2D P;
		// (from one of its ships: the pier stands on land, and its water is the sea they sail)
		const FVector2D Sea = Own.Num() > 0 ? FVector2D(Own[0]->GetActorLocation()) : FVector2D(Home.At);
		if (StandOff(B, Sea, Want, [Want](const FVector2D& Q) { return float(FVector2D::Distance(Q, Want)); }, 0.f, 4500.f, 4500.f, P)
			|| StandOff(B, Sea, FVector2D(Home.At), [&Home](const FVector2D& Q) { return float(FVector2D::Distance(Q, FVector2D(Home.At))); }, 3000.f, 9000.f, 9000.f, P))
		{
			Navy.Station = FVector(P.X, P.Y, Home.At.Z);
			Navy.bStation = true;
			UE_LOG(LogSovereignRealms, Log, TEXT("AI %d fleet: its warships' station off its harbour: %.0f %.0f"), Team, P.X, P.Y);
		}
	}
	if (bChart && Navy.bStation && FoeCastle && Clock - Navy.ScoutRouteAt > 120.f)
	{
		Navy.ScoutRouteAt = Clock;
		Navy.ScoutRoute.Reset();
		const FVector2D From(Navy.Station);
		auto Add = [&](const FVector2D& P)
		{
			if (!Navy.ScoutRoute.ContainsByPredicate([&P](const FVector& Q) { return FVector2D::Distance(FVector2D(Q), P) < 3000.f; }))
			{
				Navy.ScoutRoute.Add(FVector(P.X, P.Y, Navy.Station.Z));
			}
		};
		FVector2D P;
		// the open sea between the two castles
		const FVector2D Mid = Castle ? (FVector2D(Castle->GetActorLocation()) + FVector2D(FoeCastle->GetActorLocation())) * 0.5f : FVector2D(FoeCastle->GetActorLocation());
		if (Fleet->NearestOpen(From, Mid, 20000.f, P))
		{
			Add(P);
		}
		// the water nearest his castle (out of his archers' reach)
		const FVector2D FC(FoeCastle->GetActorLocation());
		if (StandOff(B, From, FC, [FC](const FVector2D& Q) { return float(FVector2D::Distance(Q, FC)); }, 4000.f, 16000.f, 16000.f, P))
		{
			Add(P);
		}
		// off his harbour
		const int32 FoeHarbour = Harbours->HarbourOf(Foe());
		if (FoeHarbour != INDEX_NONE)
		{
			const FVector2D FH(Harbours->GetHarbours()[FoeHarbour].At);
			if (StandOff(B, From, FH, [FH](const FVector2D& Q) { return float(FVector2D::Distance(Q, FH)); }, 4000.f, 7000.f, 7000.f, P))
			{
				Add(P);
			}
		}
		if (VLAIDebugLevel() >= 1)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("AI %d fleet: its scout boats' patrol: %d point(s)"), Team, Navy.ScoutRoute.Num());
		}
	}

	// ---- buying, mending
	FleetMend(B, Harbour, Own);
	FleetBuy(B, Harbour, Own);

	// ---- its galleons and scout boats (the troop ship and the Hulk are its ferry's: VLAIFerry.cpp)
	if (!bChart)
	{
		return;
	}
	for (AVLTroopShip* Ship : Own)
	{
		const uint8 Kind = Ship->ShipKind();
		if (Kind != 1 && Kind != 3)
		{
			continue;
		}
		FVLNavy::FShipTask& T = Navy.Tasks.FindOrAdd(Ship);
		if (Ship->NumAboard() > 0 && Ship->IsLanded() && Harbours->InReach(Harbour, Ship))
		{
			Ship->Unload();         // (nobody of its rides a warship or a scout boat: whoever boarded it goes ashore at home)
		}
		if (Kind == 1)
		{
			RunGalleon(B, Harbour, Ship, T);
		}
		else
		{
			RunScout(B, Harbour, Ship, T);
		}
	}
}
