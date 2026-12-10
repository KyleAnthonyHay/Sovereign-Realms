// (2026-12-09) Stuck on its way. The owner: "We need the ability to unstick them in dev when they get stuck and also have
// some type of stuck detection. If we try to move a troop and it doesn't move, then we should teleport it back to some
// type of waypoint ... not the castle, but where it was before it got to that XY coordinate."
//
// Every unit the host runs keeps a short TRAIL of the walkable ground it stood on lately (a point every metre or so
// of its way: a node of the path grid's map ground, on its feet, not aboard a ship). A unit walking a way of its own
// (an order, a march, a Builder's errand) that has moved less than vl.Stuck.MinMove cm in vl.Stuck.Seconds is STUCK:
// it is put back on the latest point of its trail at least vl.Stuck.Back cm from where it stands (clear of buildings
// and walls), and its route is planned afresh from there. Stuck again at the same spot (within 3 m, within
// vl.Stuck.Memory s): twice as far back, then three times; after vl.Stuck.Tries it gives up its order there instead
// of going round and round. Each one is one line of the log. Not watched: a fight (its own or ordered), a Builder at
// its work, a unit on a tower or a ship (or walking to a ship's gangplank, where they wait their turn), one held (H),
// one a few metres from its goal (someone stands on its spot: AutoSteer ends that), a copy of the host's unit in the
// joining game (the host moves it; the copy follows the replicated place), the unit the joining player plays.
// The dev tools' Unstick (vl.Dev.Unstick, F8: VLDevTools.cpp) does the same at once for the selection.

#include "VLKing.h"
#include "SovereignRealms.h"
#include "VLArcherCombat.h"
#include "VLCatapult.h"
#include "VLConstruction.h"
#include "VLGrid.h"
#include "VLSwordsmanCombat.h"
#include "VLTroopShip.h"
#include "Components/CapsuleComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"

namespace
{
	TAutoConsoleVariable<int32> CVarStuck(TEXT("vl.Stuck"), 1,
		TEXT("1: a unit on its way that has not moved for vl.Stuck.Seconds is put back along its trail and plans its route again (VLKingStuck.cpp). 0: off (the trail is kept: the dev tools' Unstick works either way)"));
	TAutoConsoleVariable<float> CVarStuckSeconds(TEXT("vl.Stuck.Seconds"), 3.f,
		TEXT("seconds a unit on its way may make no real progress (vl.Stuck.MinMove) before it counts as stuck"));
	TAutoConsoleVariable<float> CVarStuckMinMove(TEXT("vl.Stuck.MinMove"), 50.f,
		TEXT("cm: less than this from where it was vl.Stuck.Seconds ago is no progress"));
	TAutoConsoleVariable<float> CVarStuckBack(TEXT("vl.Stuck.Back"), 300.f,
		TEXT("cm: how far back along its trail a stuck unit is put (straight from the spot); stuck there again: twice as far, then three times"));
	TAutoConsoleVariable<int32> CVarStuckTries(TEXT("vl.Stuck.Tries"), 3,
		TEXT("put back this many times at one spot (within 3 m, within vl.Stuck.Memory s); stuck there once more: it gives up its order"));
	TAutoConsoleVariable<float> CVarStuckMemory(TEXT("vl.Stuck.Memory"), 60.f,
		TEXT("seconds a spot it was stuck at is remembered (a further stuck there goes further back)"));

	constexpr float TrailStep = 0.4f;           // s between looks at where it stands
	constexpr float TrailSpacing = 100.f;       // cm: a new point of the trail once it is this far from the last
	constexpr int32 TrailMax = 40;              // points kept (40 m or more of its way)
	constexpr float StuckSampleStep = 0.25f;    // s between samples of the watch
	constexpr float SameSpot = 300.f;           // cm: stuck again "at the same spot"
	constexpr float NearGoal = 300.f;           // cm: this close to its goal it is not watched (AutoSteer ends such a walk)
}

bool AVLKing::IsStuckWatched() const
{
	if (!bAutoWalk || bDead || bAmbient || bTowerGuard || bHoldOrder || IsNetCopy() || IsRemotelyPlayed() || IsGarrisoned())
	{
		return false;
	}
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	// in a fight (struck a moment ago, its blade, its bow or its stones on a target: a chase is the fight's to run)
	if (Now - LastStruckTime < 2.0 || bAutoAttack
		|| (SwordCombat && SwordCombat->IsAttacking()) || (BowCombat && BowCombat->IsAttacking()) || UVLCatapultCombat::IsFighting(this))
	{
		return false;
	}
	// nearly there (someone may stand on its spot: AutoSteer ends such a walk itself)
	if (FVector::DistSquared2D(GetActorLocation(), OrderGoal) < FMath::Square(NearGoal))
	{
		return false;
	}
	// aboard, on a moving floor (a ship's deck: its own frame), or on the way to a ship (the gangplank's queue)
	if (AVLTroopShip::DeckOf(this) || Cast<AVLTroopShip>(PendingGarrison.Get()))
	{
		return false;
	}
	if (const UPrimitiveComponent* Base = GetCharacterMovement()->GetMovementBase(); Base && Base->Mobility == EComponentMobility::Movable)
	{
		return false;
	}
	// a Builder at its work
	return !UVLBuilderWork::IsAtWork(this);
}

void AVLKing::UpdateStuck(float DeltaSeconds)
{
	if (bAmbient || bTowerGuard || (bMoveAsleep && !bAutoWalk && Trail.Num() > 0))
	{
		if (StuckSampleAt.Num() > 0)
		{
			StuckSampleAt.Reset();
			StuckSampleTime.Reset();
		}
		return;
	}
	UWorld* World = GetWorld();
	UVLGrid* Grid = UVLGrid::Get(this);
	if (!World || !Grid || !Grid->IsBuilt())
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	// ---- the trail: walkable ground of the map under its feet, a point every metre or so
	TrailClock += DeltaSeconds;
	if (TrailClock >= TrailStep)
	{
		TrailClock = 0.f;
		const UCharacterMovementComponent* Move = GetCharacterMovement();
		const UPrimitiveComponent* Base = Move->GetMovementBase();
		const FVector Feet = GetFeet();
		if (Move->IsMovingOnGround() && !IsGarrisoned() && !(Base && Base->Mobility == EComponentMobility::Movable) && !AVLTroopShip::DeckOf(this)
			&& (Trail.Num() == 0 || FVector::DistSquared(Trail.Last(), GetActorLocation()) >= FMath::Square(TrailSpacing)))
		{
			const int32 Node = Grid->NodeAt(Feet, 60.f);
			if (Node != INDEX_NONE && Grid->IsMajor(Grid->RegionOf(Node)) && !Grid->Submerged(Feet))
			{
				if (Trail.Num() >= TrailMax)
				{
					Trail.RemoveAt(0);
				}
				Trail.Add(GetActorLocation());
			}
		}
	}
	// ---- the watch
	if (CVarStuck.GetValueOnGameThread() == 0 || !IsStuckWatched())
	{
		StuckSampleAt.Reset();
		StuckSampleTime.Reset();
		return;
	}
	const FVector2D Pos(GetActorLocation());
	if (StuckSampleTime.Num() == 0 || Now - StuckSampleTime.Last() >= StuckSampleStep)
	{
		StuckSampleAt.Add(Pos);
		StuckSampleTime.Add(Now);
	}
	const float Window = FMath::Max(0.5f, CVarStuckSeconds.GetValueOnGameThread());
	// the oldest sample kept is the newest one at least Window old
	while (StuckSampleTime.Num() > 1 && Now - StuckSampleTime[1] >= Window)
	{
		StuckSampleAt.RemoveAt(0);
		StuckSampleTime.RemoveAt(0);
	}
	if (Now - StuckSampleTime[0] < Window || FVector2D::Distance(StuckSampleAt[0], Pos) >= CVarStuckMinMove.GetValueOnGameThread())
	{
		return;
	}
	// stuck. At the spot it was stuck at a moment ago: further back, and in the end it gives up there
	StuckSampleAt.Reset();
	StuckSampleTime.Reset();
	StuckTries = (Now - StuckSpotTime < CVarStuckMemory.GetValueOnGameThread() && FVector2D::Distance(StuckSpot, Pos) < SameSpot) ? StuckTries + 1 : 1;
	StuckSpot = Pos;
	StuckSpotTime = Now;
	const int32 MaxTries = FMath::Max(0, CVarStuckTries.GetValueOnGameThread());
	if (StuckTries > MaxTries)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("STUCK %s at %.0f %.0f %.0f for %.1f s again (%d times there): gives up its order"),
			*DisplayName, GetActorLocation().X, GetActorLocation().Y, GetActorLocation().Z, Window, StuckTries);
		FinishOrder(false);
		return;
	}
	const FString Why = FString::Printf(TEXT("stuck %.1f s (try %d of %d)"), Window, StuckTries, MaxTries);
	UnstickNow(CVarStuckBack.GetValueOnGameThread() * StuckTries, *Why);
}

bool AVLKing::UnstickNow(float MinBack, const TCHAR* Why)
{
	UWorld* World = GetWorld();
	UVLGrid* Grid = UVLGrid::Get(this);
	if (!World || !Grid || !Grid->IsBuilt() || bDead || IsNetCopy())
	{
		return false;
	}
	const FVector From = GetActorLocation();
	const UCapsuleComponent* Cap = GetCapsuleComponent();
	const float Radius = Cap->GetScaledCapsuleRadius(), Half = Cap->GetScaledCapsuleHalfHeight();
	const float Step = FMath::Clamp(GetCharacterMovement()->MaxStepHeight, 0.f, FMath::Max(0.f, 2.f * (Half - Radius) - 2.f));
	const UVLConstruction* Construction = UVLConstruction::Get(this);
	// can it stand there now: map ground, no water, its body clear of everything but units (a building raised since,
	// a wall); Pass 0 also off buildings' footprints and off the walls' sides
	auto Good = [&](const FVector& At, int32 Pass)
	{
		const FVector Feet = At - FVector(0.f, 0.f, Half);
		const int32 Node = Grid->NodeAt(Feet, 60.f);
		if (Node == INDEX_NONE || !Grid->IsMajor(Grid->RegionOf(Node)) || Grid->Submerged(Feet))
		{
			return false;
		}
		if (Pass == 0 && (!Grid->IsOpenGround(Feet) || (Construction && Construction->OnFootprint(At))))
		{
			return false;
		}
		// (its body over a step's height: a riser of the stepped ground beside it is no wall)
		TArray<FOverlapResult> Hits;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(VLUnstick), false, this);
		World->OverlapMultiByChannel(Hits, At + FVector(0.f, 0.f, Step * 0.5f + 4.f), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(Radius * 0.95f, Half - Step * 0.5f), Params);
		for (const FOverlapResult& H : Hits)
		{
			if (H.bBlockingHit && !Cast<APawn>(H.GetActor()))
			{
				return false;
			}
		}
		return true;
	};
	// the latest point of its trail clearly back from here (the best ground first, then any it can stand on), else the
	// furthest it has that is a metre and a half away
	int32 Pick = INDEX_NONE;
	for (int32 Pass = 0; Pass < 2 && Pick == INDEX_NONE; ++Pass)
	{
		for (int32 i = Trail.Num() - 1; i >= 0; --i)
		{
			if (FVector::DistSquared2D(Trail[i], From) >= FMath::Square(MinBack) && Good(Trail[i], Pass))
			{
				Pick = i;
				break;
			}
		}
	}
	for (int32 i = 0; i < Trail.Num() && Pick == INDEX_NONE; ++i)
	{
		if (FVector::DistSquared2D(Trail[i], From) >= FMath::Square(150.f) && Good(Trail[i], 1))
		{
			Pick = i;
		}
	}
	FVector To;
	if (Pick != INDEX_NONE)
	{
		To = Trail[Pick];
		Trail.SetNum(Pick + 1);         // (the points past it lead to where it was stuck)
	}
	else if (Construction)
	{
		// nothing of its trail will do (it has stood there since it came, or all of it is near): the nearest open
		// ground of the map
		const FVector Open = Construction->OpenGroundNear(GetFeet(), 60.f, 1500.f);
		const int32 Node = Grid->NodeAt(Open, 60.f);
		if (Node == INDEX_NONE || FVector::DistSquared2D(Open, From) < FMath::Square(100.f))
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("STUCK %s at %.0f %.0f %.0f (%s): no ground of its trail to go back to; it stays"), *DisplayName, From.X, From.Y, From.Z, Why);
			return false;
		}
		To = Grid->NodePos(Node) + FVector(0.f, 0.f, Half + 2.f);
	}
	else
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("STUCK %s at %.0f %.0f %.0f (%s): no ground of its trail to go back to; it stays"), *DisplayName, From.X, From.Y, From.Z, Why);
		return false;
	}
	SetMovementAwake(true);
	SetActorLocation(To + FVector(0.f, 0.f, 4.f), false, nullptr, ETeleportType::TeleportPhysics);
	GetCharacterMovement()->StopMovementImmediately();
	StuckSampleAt.Reset();
	StuckSampleTime.Reset();
	LedgeHeld = 0.f;
	// on its way: the route planned afresh from here (to the same end), and the order's own stuck count from nothing
	if (bAutoWalk)
	{
		TArray<FVector> Fresh;
		if (Grid->EnsureBuilt() && Grid->FindPath(GetFeet(), OrderGoal, Fresh, CanHop()) && Fresh.Num() > 0)
		{
			Waypoints = MoveTemp(Fresh);
		}
		else
		{
			Waypoints = { OrderGoal };
		}
		ProgressAt = FVector2D(GetActorLocation());
		ProgressTime = 0.f;
		StuckCount = 0;
		Replans = 0;
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("STUCK %s at %.0f %.0f %.0f (%s): back %.1f m along its trail to %.0f %.0f %.0f%s"),
		*DisplayName, From.X, From.Y, From.Z, Why, FVector::Dist2D(From, To) / 100.f, To.X, To.Y, To.Z, bAutoWalk ? TEXT(", its route planned again") : TEXT(""));
	return true;
}
