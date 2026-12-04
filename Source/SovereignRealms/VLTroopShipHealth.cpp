// The troop ship's hull health: a foe's arrow that strikes its sides (UVLArrows: HullOnPath) hurts it;
// at 0 it goes down by the stern and is gone, and everyone aboard drowns. The host (or the single-player game) deals
// the damage; Health replicates (the joining game sinks its copy from OnRep_Health). The bar over it: AVLHUD::DrawShipHealthBars (both views).
// The ship itself: VLTroopShip.*.
#include "VLTroopShip.h"

#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLKing.h"
#include "VLTroopShipDeck.inl"

#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

namespace
{
	namespace Deck = VLTroopShipDeck;
	constexpr float SinkSeconds = 6.f;
	constexpr float SinkDepth = 900.f;      // cm it goes down before it is gone
}

void AVLTroopShip::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AVLTroopShip, Health);
	// (the ship itself in a multiplayer match: VLTroopShip.cpp, NetPush)
	DOREPLIFETIME(AVLTroopShip, NetPose);
	DOREPLIFETIME(AVLTroopShip, NetState);
	DOREPLIFETIME(AVLTroopShip, NetSeats);
	// Hidden is each game's own business (as a unit's, VLKingNet.cpp): the host's fog of war hides the joining player's
	// ship from the host's player (UVLFog::SetHiddenByFog), and replicated, that hid it in the joining game too, where
	// it is that player's own: gone from the view and not to be clicked. (A sunk one hides itself in both games.)
	DISABLE_REPLICATED_PRIVATE_PROPERTY(AActor, bHidden);
}

float AVLTroopShip::TakeHit(float Amount, int32 ByTeam)
{
	UVLBattle* Battle = UVLBattle::Get(this);
	if (Amount <= 0.f || ByTeam == Team || ByTeam < 0 || bSinking || IsSunk() || (Battle && Battle->IsNetClient()))
	{
		return 0.f;         // (the joining game deals no damage: health comes from the host)
	}
	const float Done = FMath::Min(Amount, Health);
	Health -= Done;
	LastHitTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (Battle)
	{
		Battle->PlayAt(TEXT("S_BuildingHit"), GetActorLocation() + FVector(0.f, 0.f, Plan().RailZ), 0.45f, 4500.f, 0.1f);
	}
	if (IsSunk())
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("ship %s (team %d) sinks"), *GetName(), Team);
		// those aboard (or on its gangplank) go down with it
		EndWalks();
		TArray<AVLKing*> In;
		GetAboard(In);
		for (AVLKing* Unit : In)
		{
			if (Unit && Unit->IsAlive() && Battle)
			{
				Battle->Damage(Unit, 1e6f, nullptr, ByTeam);
			}
		}
		HandsAshore();          // (its deck hands, a foe's boarders among them, leap ashore: VLTroopShipBoarding.cpp)
		StartSinking();
	}
	ForceNetUpdate();
	return Done;
}

void AVLTroopShip::OnRep_Health(float Before)
{
	if (Health < Before && GetWorld())
	{
		LastHitTime = GetWorld()->GetTimeSeconds();
	}
	if (IsSunk() && !bSinking)
	{
		StartSinking();
	}
}

void AVLTroopShip::StartSinking()
{
	if (bSinking)
	{
		return;
	}
	bSinking = true;
	ClearCourse();
	Speed = 0.f;
	bLanded = false;
	bCanDock = false;
	bDocking = false;
	SetActorTickEnabled(false);         // (its own tick would hold it at the waterline)
	DeckFrameSinking();                 // (its riders and the camera: VLTroopShipDeckFrame.cpp; the fallen go down with it)
	if (Plank)
	{
		Plank->SetVisibility(false);
	}
	if (Plank2)
	{
		Plank2->SetVisibility(false);        // (the second gangplank of a ship with two)
	}
	SinkT = 0.f;
	SinkFrom = GetActorLocation();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(SinkTimer, this, &AVLTroopShip::TickSinking, 1.f / 30.f, true);
	}
}

void AVLTroopShip::TickSinking()
{
	SinkT += 1.f / 30.f;
	const float A = FMath::Clamp(SinkT / SinkSeconds, 0.f, 1.f);
	const float E = A * A;      // slow at first, then it goes
	SetActorLocation(SinkFrom - FVector(0.f, 0.f, SinkDepth * E));
	const FRotator R = GetActorRotation();
	SetActorRotation(FRotator(-18.f * A, R.Yaw, 9.f * A));        // down by the stern, a list to one side
	if (A >= 1.f)
	{
		GetWorldTimerManager().ClearTimer(SinkTimer);
		SetActorHiddenInGame(true);
		const UVLBattle* Battle = UVLBattle::Get(this);
		if (!Battle || !Battle->IsNetClient())
		{
			Destroy();      // (the host's: the joining game's copy goes with it when the ship replicates; hidden either way)
		}
	}
}

float AVLTroopShip::HullDistance(const FVector& From, FVector* OutPoint) const
{
	const FVLShipPlan& D = Plan();          // (its own hull)
	const FTransform& Xf = GetActorTransform();
	FVector L = Xf.InverseTransformPosition(From);
	const bool bInside = L.X > D.SternX && L.X < D.StemX && FMath::Abs(L.Y) < D.HalfBeam;
	L.X = FMath::Clamp(L.X, double(D.SternX), double(D.StemX));
	L.Y = FMath::Clamp(L.Y, double(-D.HalfBeam), double(D.HalfBeam));
	L.Z = 0.f;
	const FVector W = Xf.TransformPosition(L);
	if (OutPoint)
	{
		*OutPoint = W;
	}
	return bInside ? 0.f : float(FVector::Dist2D(W, From));
}

FVector AVLTroopShip::HullAimPoint(const FVector& From) const
{
	const FVLShipPlan& D = Plan();
	const FTransform& Xf = GetActorTransform();
	const FVector L = Xf.InverseTransformPosition(From);
	// the side facing From (a beam, or the bow or the stern if it is further off along the keel than abeam), a little
	// way in so the arrow meets it, half way up
	const float Mid = 0.5f * (D.SternX + D.StemX);
	FVector P(FMath::Clamp(float(L.X), D.SternX + 150.f, D.StemX - 150.f), FMath::Sign(L.Y) * (D.HalfBeam - 40.f), 0.5f * (D.RailZ - 40.f - D.Draught));
	if (FMath::Abs(float(L.X) - Mid) - 0.5f * (D.StemX - D.SternX) > FMath::Abs(float(L.Y)) - D.HalfBeam)
	{
		P = FVector(L.X > Mid ? D.StemX - 150.f : D.SternX + 150.f, FMath::Clamp(float(L.Y), -D.HalfBeam * 0.5f, D.HalfBeam * 0.5f), P.Z);
	}
	return Xf.TransformPosition(P);
}

AVLTroopShip* AVLTroopShip::NearestFoeShip(const UWorld* World, const FVector& At, float Range, int32 ByTeam, float* OutDist)
{
	const UVLFleet* Fleet = World ? World->GetSubsystem<UVLFleet>() : nullptr;
	if (!Fleet || ByTeam < 0)
	{
		return nullptr;
	}
	AVLTroopShip* Best = nullptr;
	float BestD = Range;
	for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
	{
		AVLTroopShip* Ship = S.Get();
		if (!Ship || Ship->Team == ByTeam || Ship->Team < 0 || !Ship->IsAfloat())
		{
			continue;
		}
		const float D = Ship->HullDistance(At);
		if (D <= BestD)
		{
			BestD = D;
			Best = Ship;
		}
	}
	if (OutDist)
	{
		*OutDist = BestD;
	}
	return Best;
}

AVLTroopShip* AVLTroopShip::HullOnPath(const UWorld* World, const FVector& From, const FVector& To, int32 ByTeam, float& OutT)
{
	const UVLFleet* Fleet = World ? World->GetSubsystem<UVLFleet>() : nullptr;
	if (!Fleet || ByTeam < 0)
	{
		return nullptr;
	}
	AVLTroopShip* Best = nullptr;
	OutT = 2.f;
	// its sides up to a little under the bulwark's top: an arrow at a soldier on the deck still reaches him over it
	for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
	{
		AVLTroopShip* Ship = S.Get();
		if (!Ship || Ship->Team == ByTeam || Ship->bSinking || Ship->IsSunk())
		{
			continue;
		}
		const FVLShipPlan& Q = Ship->Plan();        // (each hull by its own plan)
		const FBox Box(FVector(Q.SternX, -Q.HalfBeam, -Q.Draught), FVector(Q.StemX, Q.HalfBeam, Q.RailZ - 40.f));
		// quick reject: the segment's nearest point to the ship's middle further than the hull's reach
		if (FMath::PointDistToSegmentSquared(Ship->GetActorLocation(), From, To) > FMath::Square(1600.f))
		{
			continue;
		}
		const FTransform& Xf = Ship->GetActorTransform();
		const FVector O = Xf.InverseTransformPosition(From);
		const FVector D = Xf.InverseTransformVectorNoScale(To - From);
		float T0 = 0.f, T1 = 1.f;
		bool bMiss = false;
		for (int32 Axis = 0; Axis < 3 && !bMiss; ++Axis)
		{
			if (FMath::Abs(D[Axis]) < 1e-6f)
			{
				bMiss = O[Axis] < Box.Min[Axis] || O[Axis] > Box.Max[Axis];
				continue;
			}
			float A0 = (Box.Min[Axis] - O[Axis]) / D[Axis], A1 = (Box.Max[Axis] - O[Axis]) / D[Axis];
			if (A0 > A1)
			{
				Swap(A0, A1);
			}
			T0 = FMath::Max(T0, A0);
			T1 = FMath::Min(T1, A1);
			bMiss = T0 > T1;
		}
		if (!bMiss && T0 < OutT)
		{
			OutT = T0;
			Best = Ship;
		}
	}
	return Best;
}
