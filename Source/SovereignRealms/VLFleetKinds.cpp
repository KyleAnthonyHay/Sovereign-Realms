// The Hulk and the scout boat: two kinds of troop ship (see VLFleetKinds.h). Their plans, their numbers, a ship of any
// kind put out at a berth, and vl.Ship spawn.
#include "VLFleetKinds.h"
#include "VLNet.h"

#include "SovereignRealms.h"
#include "VLGalleon.h"
#include "VLScoutBoatDeck.inl"
#include "VLTransportDeck.inl"

#include "Engine/World.h"

namespace
{
	/** A plan from a deck file's namespace (the names every model's script writes). */
#define VL_PLAN_FROM(NS, Q) \
	Q.SternX = NS::SternX; Q.StemX = NS::StemX; Q.HalfBeam = NS::HalfBeam; Q.Draught = NS::Draught; Q.RailZ = NS::RailZ; Q.MastZ = NS::MastZ; \
	Q.GateX = NS::GateX; Q.GateY = NS::GateY; Q.GateZ = NS::GateZ; Q.TopZ = NS::TopZ; \
	Q.SailMin = FVector(NS::SailX0, -NS::SailHalf, NS::SailZ0); Q.SailMax = FVector(NS::SailX1, NS::SailHalf, NS::MastZ);

	void PlanBoxes(const FVLShipPlan& P, TArray<FBox, TInlineAllocator<4>>& Out)
	{
		Out.Add(FBox(FVector(P.SternX, -P.HalfBeam, -P.Draught), FVector(P.StemX, P.HalfBeam, P.TopZ)));
		Out.Add(FBox(P.SailMin, P.SailMax));
	}
}

// ================================================================================================ the Hulk

const FVLShipPlan& AVLTransport::KindPlan()
{
	static const FVLShipPlan P = []()
	{
		FVLShipPlan Q;
		VL_PLAN_FROM(VLTransportDeck, Q)
		Q.bTwoGates = true;
		Q.Gate2X = VLTransportDeck::Gate2X;
		return Q;
	}();
	return P;
}

AVLTransport::AVLTransport()
{
	Places.Reset();
	for (const FVector& P : VLTransportDeck::Main) { Places.Add({ P, 0 }); }
	for (const FVector& P : VLTransportDeck::Fore) { Places.Add({ P, 1 }); }
	for (const FVector& P : VLTransportDeck::Stern) { Places.Add({ P, 2 }); }
	Health = HullHealth;
	// slower than a regular boat, and slower to turn (the fields are the troop ship's own values here)
	Cruise *= CruiseShare;
	Accel *= CruiseShare;
	TurnRate = TurnDegrees;
	PivotRate = TurnDegrees * 2.f;
	bDeckStorm = false;
}

int32 AVLTransport::GetCapacity() const
{
	return UE_ARRAY_COUNT(VLTransportDeck::Main) + UE_ARRAY_COUNT(VLTransportDeck::Fore);
}

FVLCost AVLTransport::Cost()
{
	return FVLCost{ VLRules::Priced(GoldBase), VLRules::Priced(FoodBase) };
}

void AVLTransport::PickBoxes(TArray<FBox, TInlineAllocator<4>>& Out) const
{
	PlanBoxes(Plan(), Out);
}

// ================================================================================================ the scout boat

const FVLShipPlan& AVLScoutBoat::KindPlan()
{
	static const FVLShipPlan P = []()
	{
		FVLShipPlan Q;
		VL_PLAN_FROM(VLScoutBoatDeck, Q)
		return Q;
	}();
	return P;
}

AVLScoutBoat::AVLScoutBoat()
{
	Places.Reset();
	for (const FVector& P : VLScoutBoatDeck::Main) { Places.Add({ P, 0 }); }
	Health = HullHealth;
	Cruise *= CruiseShare;
	Accel *= 1.5f;
	TurnRate = TurnDegrees;
	PivotRate = 130.f;
	SightScale = Sight;
	bHeroesAsTroops = true;         // (no stern castle: a hero takes one of its five places)
	bDeckStorm = false;
}

int32 AVLScoutBoat::GetCapacity() const
{
	return UE_ARRAY_COUNT(VLScoutBoatDeck::Main);
}

FVLCost AVLScoutBoat::Cost()
{
	return FVLCost{ VLRules::Priced(GoldBase), VLRules::Priced(FoodBase) };
}

void AVLScoutBoat::PickBoxes(TArray<FBox, TInlineAllocator<4>>& Out) const
{
	PlanBoxes(Plan(), Out);
}

#undef VL_PLAN_FROM

// ================================================================================================ any kind

UClass* VLFleetKinds::ClassOf(uint8 Kind)
{
	switch (Kind)
	{
	case 1: return AVLGalleon::StaticClass();
	case 2: return AVLTransport::StaticClass();
	case 3: return AVLScoutBoat::StaticClass();
	default: return AVLTroopShip::StaticClass();
	}
}

const FVLShipPlan& VLFleetKinds::PlanOf(uint8 Kind)
{
	return GetDefault<AVLTroopShip>(ClassOf(Kind))->Plan();
}

AVLTroopShip* VLFleetKinds::SpawnAtBerth(const UObject* WorldContext, uint8 Kind, int32 Team, const FVector& Near, float Radius)
{
	UVLFleet* Fleet = UVLFleet::Get(WorldContext);
	if (!Fleet || VLNet::IsClient(WorldContext))
	{
		return nullptr;
	}
	// the sea's height: a ship's of the level, else the point's own
	float Sea = Near.Z;
	for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
	{
		if (S.IsValid())
		{
			Sea = S->GetActorLocation().Z;
			break;
		}
	}
	const FVLShipPlan& Plan = PlanOf(Kind);
	FVLBerth Berth;
	if (!Fleet->EnsureChart(Sea) || !Fleet->FindBerth(FVector2D(Near), Radius, FVector2D(Near), nullptr, Berth, &Plan))
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("ship: no free berth for a ship of kind %d within %.0f m of %s"), int32(Kind), Radius / 100.f, *Near.ToCompactString());
		return nullptr;
	}
	const FVector2D Lie = Fleet->Snug(Berth, &Plan);
	return Fleet->SpawnShip(FVector(Lie.X, Lie.Y, Sea), Berth.Yaw, Team, Kind);
}

void VLFleetKinds::SpawnCommand(UWorld* World, const TArray<FString>& Args)
{
	UVLFleet* Fleet = UVLFleet::Get(World);
	if (!Fleet || VLNet::IsClient(World))
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("vl.Ship spawn: the host's"));
		return;
	}
	const FString What = Args.Num() > 0 ? Args[0].ToLower() : FString();
	const int32 Kind = What == TEXT("transport") || What == TEXT("hulk") ? 2 : What.StartsWith(TEXT("scout")) ? 3 : What == TEXT("galleon") ? 1 : What.StartsWith(TEXT("troop")) ? 0 : -1;
	if (Kind < 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("vl.Ship spawn <transport|scout|galleon|troop> [team] [X Y [Yaw]]: a ship of that kind for that side (default the player's), free: at X Y of the sea, or at a free berth by its side's first ship. "
			"The Hulk: %d soldiers, hull %.0f, %d gold + %d food. The scout boat: %d, hull %.0f, %d gold + %d food"),
			GetDefault<AVLTransport>()->GetCapacity(), AVLTransport::HullHealth, AVLTransport::Cost().Gold, AVLTransport::Cost().Food,
			GetDefault<AVLScoutBoat>()->GetCapacity(), AVLScoutBoat::HullHealth, AVLScoutBoat::Cost().Gold, AVLScoutBoat::Cost().Food);
		return;
	}
	const int32 Team = Args.Num() > 1 ? FMath::Clamp(FCString::Atoi(*Args[1]), 0, 1) : UVLBattle::Mine();
	AVLTroopShip* Ship = nullptr;
	// by its side's first ship (else any ship: the sea's height is its)
	const AVLTroopShip* By = nullptr;
	for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
	{
		if (S.IsValid() && (!By || (By->GetTeam() != Team && S->GetTeam() == Team)))
		{
			By = S.Get();
		}
	}
	if (Args.Num() > 3)
	{
		const float Sea = By ? By->GetActorLocation().Z : Fleet->GetSeaZ();
		Ship = Fleet->SpawnShip(FVector(FCString::Atof(*Args[2]), FCString::Atof(*Args[3]), Sea), Args.Num() > 4 ? FCString::Atof(*Args[4]) : 0.f, Team, uint8(Kind));
	}
	else if (By)
	{
		Ship = SpawnAtBerth(World, uint8(Kind), Team, By->GetActorLocation(), 9000.f);
	}
	if (!Ship)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("vl.Ship spawn %s: none (no free berth by a ship of the level: give X Y)"), *What);
		return;
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("vl.Ship spawn: %s (%s) of team %d at %s, yaw %.0f: %d soldiers, hull %.0f, cruise %.0f cm/s, turns %.0f deg/s, sees x%.1f; %s, %d gangplank(s)"), *Ship->GetName(), Ship->KindName(), Team,
		*Ship->GetActorLocation().ToCompactString(), Ship->GetActorRotation().Yaw, Ship->GetCapacity(), Ship->GetMaxHealth(), Ship->Cruise, Ship->TurnRate, Ship->SightScale,
		Ship->IsLanded() ? TEXT("landed") : TEXT("off the shore"), Ship->NumPlanks());
}
