// The catapult: the siege engine's shots (UVLCatapultCombat) and its stones in the air (UVLSiege). See VLCatapult.h.

#include "VLCatapult.h"
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLDestruction.h"
#include "VLCharacterData.h"
#include "VLCommand.h"
#include "VLFootDust.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "VLSwordsmanCombat.h"
#include "VLTroopShip.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"

namespace
{
	TAutoConsoleVariable<float> CVarFriendlyFire(TEXT("vl.Catapult.FriendlyFire"), VLRules::CatapultFriendlyShare,
		TEXT("the share of a catapult stone's damage its own side's troops take in the blast (0: none; 1: as much as the foe)"));
	TAutoConsoleVariable<int32> CVarSiegeLog(TEXT("vl.Catapult.Log"), 0, TEXT("1: log every catapult's shot and every blast"));

	bool SiegeLog()
	{
		return CVarSiegeLog.GetValueOnGameThread() != 0;
	}

	/** The player of THIS game plays it in the hero view. */
	bool InLocalHands(const AVLKing* Unit)
	{
		const APlayerController* PC = Unit ? Cast<APlayerController>(Unit->GetController()) : nullptr;
		return PC && PC->IsLocalController() && Unit->IsHeroMode();
	}

	/** A player (of either game) plays it in the hero view: it takes no orders and picks no marks. */
	bool InAnyHands(const AVLKing* Unit)
	{
		return Unit && Cast<APlayerController>(Unit->GetController()) && Unit->IsHeroMode();
	}

	float Smooth(float X)
	{
		X = FMath::Clamp(X, 0.f, 1.f);
		return X * X * (3.f - 2.f * X);
	}
}

// ------------------------------------------------------------------------------------------------ the engine itself

UVLCatapultCombat::UVLCatapultCombat()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;      // (its wheels and its arm are posed here, every frame)
}

bool UVLCatapultCombat::CanFight(const AVLKing* Unit)
{
	return Unit && Unit->IsTroop() && Unit->IsAlive() && Unit->IsSiege();
}

UVLCatapultCombat* UVLCatapultCombat::For(AVLKing* Unit, bool bCreate)
{
	if (!Unit)
	{
		return nullptr;
	}
	UVLCatapultCombat* Combat = Unit->SiegeCombat;
	if (!Combat && !(Unit->CompLooked & 8))
	{
		Combat = Unit->FindComponentByClass<UVLCatapultCombat>();
		Unit->SiegeCombat = Combat;
		Unit->CompLooked |= 8;
	}
	if (!Combat && bCreate && Unit->IsTroop() && Unit->IsSiege())
	{
		Combat = NewObject<UVLCatapultCombat>(Unit, TEXT("CatapultCombat"));
		Combat->RegisterComponent();
		Combat->AddTickPrerequisiteActor(Unit);     // (the unit has moved and been posed first)
		Unit->SiegeCombat = Combat;
	}
	return Combat;
}

bool UVLCatapultCombat::IsFighting(const AVLKing* Unit)
{
	const UVLCatapultCombat* C = Unit ? Unit->SiegeCombat.Get() : nullptr;
	return C && C->IsAttacking();
}

AActor* UVLCatapultCombat::TargetOf(const AVLKing* Unit)
{
	const UVLCatapultCombat* C = Unit ? Unit->SiegeCombat.Get() : nullptr;
	return C ? C->GetTarget() : nullptr;
}

int32 UVLCatapultCombat::OrderAttack(const TArray<AVLKing*>& Units, AActor* InTarget, bool bRun)
{
	int32 Ordered = 0;
	for (AVLKing* U : Units)
	{
		if (!CanFight(U) || InAnyHands(U) || U->IsGarrisoned())
		{
			continue;
		}
		if (UVLCatapultCombat* Combat = For(U))
		{
			// An attack takes the place of the walk it is on, as an archer's does (2026-12-09, the owner: "they behave
			// like swordsmen instead of archers"). Left on it, the tick took the walk for the commander's and never
			// rolled into reach of its own: a catapult in a group's march on the target (UVLCommand::StartApproach)
			// rolled on with the swordsmen to their staging point a few metres from the foe, inside its least
			// distance, and there held (a troop) or backed out again (a building); one sent from a walk walked it to
			// its end first. Now it stops where it is, and rolls only as far as its own reach (Approach). (Not one on
			// its way aboard a ship, nor its own answer to a blow, UVLBattle::Engage, which never moves it.)
			const UVLCommand* Command = UVLCommand::Get(U);
			if (U->HasOrder() && !U->PendingGarrison.IsValid() && !(Command && Command->bOwnFight))
			{
				U->StopOrder();
			}
			// (it rolls into reach, or backs away, from its tick: by then it is known whether this was an order or
			// its own answer to a blow)
			Combat->Begin(InTarget);
			++Ordered;
		}
	}
	if (Ordered > 0 && InTarget)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("attack: %d catapult(s) on %s"), Ordered, *InTarget->GetName());
	}
	return Ordered;
}

int32 UVLCatapultCombat::OrderAttackGround(const TArray<AVLKing*>& Units, const FVector& Ground)
{
	int32 Ordered = 0;
	for (AVLKing* U : Units)
	{
		if (!CanFight(U) || InAnyHands(U))
		{
			continue;
		}
		if (UVLCatapultCombat* Combat = For(U))
		{
			if (U->HasOrder() && !U->PendingGarrison.IsValid())
			{
				U->StopOrder();         // (as an attack on a target: the spot is thrown at from its reach, not walked to)
			}
			Combat->BeginGround(Ground);
			++Ordered;
		}
	}
	return Ordered;
}

void UVLCatapultCombat::Begin(AActor* InTarget)
{
	Target = InTarget;
	bGround = false;
	bApproach = false;
	RepathIn = 0.f;
	BackOffIn = 0.f;
}

void UVLCatapultCombat::BeginGround(const FVector& Ground)
{
	if (AVLKing* Unit = Cast<AVLKing>(GetOwner()))
	{
		Unit->bAutoAttack = false;      // (a spot it was told to throw at: an order)
	}
	Target = nullptr;
	bGround = true;
	GroundAim = Ground;
	bApproach = false;
	RepathIn = 0.f;
	BackOffIn = 0.f;
}

void UVLCatapultCombat::Stop()
{
	if (AVLKing* Unit = Cast<AVLKing>(GetOwner()))
	{
		Unit->bAutoAttack = false;
	}
	Target = nullptr;
	bGround = false;
	bApproach = false;
	if (Phase == EPhase::Winding)
	{
		Phase = EPhase::Ready;          // (the arm is let up again: nothing was thrown)
		PhaseTime = 0.f;
	}
}

float UVLCatapultCombat::GetReadiness() const
{
	return Phase == EPhase::Reloading ? FMath::Clamp(PhaseTime / FMath::Max(VLRules::CatapultReload, 0.1f), 0.f, 1.f) : (Phase == EPhase::Loosing ? 0.f : 1.f);
}

bool UVLCatapultCombat::InBand(const FVector& Point) const
{
	const AVLKing* Unit = Cast<AVLKing>(GetOwner());
	if (!Unit)
	{
		return false;
	}
	const float D = FVector::Dist2D(Point, Unit->GetFeet());
	return D >= VLRules::CatapultMinRange && D <= VLRules::CatapultRange;
}

FString UVLCatapultCombat::Describe() const
{
	const TCHAR* Names[] = { TEXT("ready"), TEXT("winding"), TEXT("loosing"), TEXT("reloading") };
	return FString::Printf(TEXT("%s (%.1f s), %d shot(s), mark %s%s"), Names[int32(Phase)], PhaseTime, Shots,
		Target.IsValid() ? *Target->GetName() : (bGround ? *GroundAim.ToCompactString() : TEXT("none")), bApproach ? TEXT(", rolling into reach") : TEXT(""));
}

float UVLCatapultCombat::MarkDistance(const AVLKing* Unit, const AActor* To) const
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (Battle && To && (Battle->FindBuilding(To) || Cast<AVLTroopShip>(To)))
	{
		return Battle->DistanceTo(To, Unit->GetFeet());      // (a ship: to its hull's side)
	}
	if (const AVLKing* Foe = Cast<AVLKing>(To))
	{
		return FVector::Dist2D(Foe->GetFeet(), Unit->GetFeet());
	}
	return To ? FVector::Dist2D(To->GetActorLocation(), Unit->GetFeet()) : 0.f;
}

FVector UVLCatapultCombat::MarkPoint(const AVLKing* Unit, const AActor* To) const
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (const AVLKing* Foe = Cast<AVLKing>(To))
	{
		return Foe->GetFeet();
	}
	if (Battle && To && Battle->FindBuilding(To))
	{
		// a building: from the nearest point of its walls, well in towards its middle (the blast then spares whoever
		// stands at the walls of a big one), a little above the ground (the stone ends in its side or its roof)
		FVector Wall;
		Battle->DistanceTo(To, Unit->GetFeet(), &Wall);
		FVector Origin, Extent;
		To->GetActorBounds(true, Origin, Extent);
		const FVector Mid(Origin.X, Origin.Y, Wall.Z);
		const FVector In = Mid - Wall;
		const float Deep = FMath::Min(float(In.Size2D()), 450.f);
		FVector P = Wall + In.GetSafeNormal2D() * Deep;
		P.Z = To->GetActorLocation().Z + FMath::Min(float(Extent.Z), 260.f);
		return P;
	}
	return To ? To->GetActorLocation() : Unit->GetFeet();
}

void UVLCatapultCombat::Approach(AVLKing* Unit, const FVector& Mark, bool bAway)
{
	const FVector Me = Unit->GetFeet();
	FVector Out = (Me - Mark).GetSafeNormal2D();
	if (Out.IsNearlyZero())
	{
		Out = -Unit->GetActorForwardVector().GetSafeNormal2D();
	}
	// into reach: a point well inside its reach (0.88) on the line from it to where the catapult stands (it halts sooner, once
	// the mark is in reach: the tick); away: to a little beyond its least distance
	const FVector Goal = Mark + Out * (bAway ? VLRules::CatapultMinRange + 300.f : VLRules::CatapultRange * 0.88f);
	TArray<FVector> Path;
	UVLGrid* Grid = UVLGrid::Get(this);
	if (!(Grid && Grid->EnsureBuilt() && Grid->FindPath(Me, FVector(Goal.X, Goal.Y, Me.Z), Path) && Path.Num() > 0))
	{
		if (bAway)
		{
			return;                 // nowhere to back away to: it stays, and cannot throw at something this near
		}
		Path = { FVector(Goal.X, Goal.Y, Me.Z) };
	}
	Unit->FollowPath(Path, false);
	bApproach = true;
	bBackingAway = bAway;
	RepathIn = 2.5f;
}

AActor* UVLCatapultCombat::FindMark(AVLKing* Unit) const
{
	UVLBattle* Battle = UVLBattle::Get(this);
	UWorld* World = GetWorld();
	if (!Battle || !World)
	{
		return nullptr;
	}
	const FVector Me = Unit->GetFeet();
	const float Min = VLRules::CatapultMinRange, Max = VLRules::CatapultRange;
	const double Now = World->GetTimeSeconds();
	// its own side's troops in the blast: by itself it holds its stone
	auto Clear = [&](const FVector& At)
	{
		if (CVarFriendlyFire.GetValueOnGameThread() <= 0.f)
		{
			return true;
		}
		FVLUnits Near;
		Battle->UnitsNear(At, VLRules::CatapultSplash, Near);
		for (const AVLKing* F : Near)
		{
			if (F->IsAlive() && F->Team == Unit->Team && F != Unit && !F->IsGarrisoned() && FVector::DistSquared2D(F->GetFeet(), At) < FMath::Square(VLRules::CatapultSplash))
			{
				return false;
			}
		}
		return true;
	};
	// whoever struck it, if that can be thrown at from here (a tower shooting it, an archer far enough off)
	if (AActor* Striker = Unit->LastStruckBy.Get(); Striker && Now - Unit->LastStruckTime < 4.0 && Battle->IsHostile(Striker, Unit->Team))
	{
		AActor* Mark = Striker;
		if (const AVLKing* K = Cast<AVLKing>(Striker); K && K->IsGarrisoned())
		{
			Mark = K->GarrisonIn.Get();     // (an archer on a lookout: the tower she shoots from)
		}
		if (Mark && Battle->IsHostile(Mark, Unit->Team))
		{
			const float D = MarkDistance(Unit, Mark);
			if (D >= Min && D <= Max && Clear(MarkPoint(Unit, Mark)))
			{
				return Mark;
			}
		}
	}
	// a foe's building in reach: the nearest (they do not step aside)
	AActor* Best = nullptr;
	float BestD = Max;
	for (const FVLBuildingState& B : Battle->GetBuildings())
	{
		AActor* A = B.Actor.Get();
		if (!A || !B.IsAlive() || B.Team < 0 || B.Team == Unit->Team)
		{
			continue;
		}
		const float D = Battle->DistanceTo(A, Me);
		if (D >= Min && D < BestD && Clear(MarkPoint(Unit, A)))
		{
			BestD = D;
			Best = A;
		}
	}
	if (Best)
	{
		return Best;
	}
	// then a foe's ship in reach, empty or not (the owner's call, 2026-11-29): the stone at its deck (UVLSiege::Land)
	if (const UVLFleet* Fleet = World->GetSubsystem<UVLFleet>())
	{
		for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
		{
			AVLTroopShip* Ship = S.Get();
			if (!Ship || !Ship->IsAfloat() || Ship->GetTeam() < 0 || Ship->GetTeam() == Unit->Team)
			{
				continue;
			}
			const float D = Ship->HullDistance(Me);
			if (D >= Min && D < BestD && Clear(Ship->GetActorLocation()))
			{
				BestD = D;
				Best = Ship;
			}
		}
	}
	if (Best)
	{
		return Best;
	}
	// else its troops: the nearest it can throw at (one standing still before one on the move)
	FVLUnits Near;
	Battle->UnitsNear(Me, Max, Near);
	float BestScore = TNumericLimits<float>::Max();
	for (AVLKing* F : Near)
	{
		if (!F->IsAlive() || F->Team == Unit->Team || F->Team < 0 || F->IsGarrisoned() || F->bAmbient)
		{
			continue;
		}
		const float D = FVector::Dist2D(F->GetFeet(), Me);
		if (D < Min || D > Max || !UVLBattle::IsNoticed(F, D, Max) || FMath::Abs(F->GetFeet().Z - Me.Z) > 1500.f)
		{
			continue;
		}
		const float Score = D + (F->GetVelocity().SizeSquared2D() > FMath::Square(60.f) ? 1500.f : 0.f);
		if (Score < BestScore && Clear(F->GetFeet()))
		{
			BestScore = Score;
			Best = F;
		}
	}
	return Best;
}

void UVLCatapultCombat::Loose(AVLKing* Unit)
{
	UVLSiege* Siege = UVLSiege::Get(this);
	if (!Siege)
	{
		return;
	}
	// the bucket, at the angle the stone leaves it
	const float Rad = FMath::DegreesToRadians(60.f);
	const FVector Bucket = Unit->GetFeet() + Unit->GetActorQuat().RotateVector(ArmPivot + FVector(-FMath::Cos(Rad), 0.f, FMath::Sin(Rad)) * ArmReach + FVector(0.f, 0.f, 30.f));
	const bool bReal = !Unit->IsNetCopy();
	Siege->Launch(Unit, Bucket, AimAt, bReal);
	if (UVLBattle* Battle = UVLBattle::Get(this))
	{
		Battle->PlayAt(TEXT("S_TargetThunk"), Unit->GetActorLocation(), 0.75f, 7000.f, 0.1f);       // the arm against the stop bar
		Battle->PlayAt(TEXT("S_ArrowFly"), Unit->GetActorLocation(), 0.5f, 6000.f, 0.1f);
	}
	if (bReal)
	{
		++Shots;
		if (SiegeLog())
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("%s looses at %s (%.0f cm off), shot %d"), *Unit->GetDisplayName(), *AimAt.ToCompactString(), FVector::Dist2D(AimAt, Unit->GetFeet()), Shots);
		}
	}
}

void UVLCatapultCombat::HeroInput(AVLKing* Unit)
{
	APlayerController* PC = Cast<APlayerController>(Unit->GetController());
	if (!PC || Unit->IsNetCopy() || Unit->IsCommandMode() || Unit->HeroClickTaken() || !PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
	{
		return;
	}
	FVector Point;
	if (!Unit->GetAimPoint(PC, Point, VLRules::CatapultRange))
	{
		return;
	}
	// into its reach along the line from it: no nearer than its least distance, no further than its reach
	const FVector Me = Unit->GetFeet();
	FVector To = Point - Me;
	To.Z = 0.f;
	const float D = To.Size();
	const FVector Dir = D > 1.f ? To / D : Unit->GetActorForwardVector().GetSafeNormal2D();
	const float Want = FMath::Clamp(D, VLRules::CatapultMinRange, VLRules::CatapultRange);
	FVector Spot = Me + Dir * Want;
	Spot.Z = FMath::Abs(Want - D) < 1.f ? Point.Z : Me.Z;
	BeginGround(Spot);
}

void UVLCatapultCombat::NetFill(AVLKing* Unit)
{
	Unit->NetBow = uint8(((Shots & 0x3F) << 2) | (Phase == EPhase::Winding ? 1 : 0) | (Phase == EPhase::Ready ? 2 : 0));
	Unit->NetBowAim = AimAt;
	Unit->NetBowTarget = nullptr;
}

void UVLCatapultCombat::NetMirror(AVLKing* Unit)
{
	const uint8 Net = Unit->NetBow;
	if (!bNetSeenSet)
	{
		// (as it stood when this copy arrived: no shot is played for the ones before)
		bNetSeenSet = true;
		NetSeen = Net;
		Phase = (Net & 2) ? EPhase::Ready : EPhase::Reloading;
		PhaseTime = 0.f;
		return;
	}
	if ((Net >> 2) != (NetSeen >> 2))
	{
		AimAt = Unit->NetBowAim;
		Phase = EPhase::Loosing;
		PhaseTime = 0.f;
		bStoneAway = false;
	}
	else if ((Net & 1) && Phase == EPhase::Ready)
	{
		Phase = EPhase::Winding;
		PhaseTime = 0.f;
	}
	else if (!(Net & 1) && Phase == EPhase::Winding)
	{
		Phase = EPhase::Ready;
		PhaseTime = 0.f;
	}
	NetSeen = Net;
}

void UVLCatapultCombat::FindRig(AVLKing* Unit)
{
	const UVLCharacterData* Data = Unit->GetCharacterData();
	if (!Data)
	{
		return;
	}
	bRigFound = true;
	ArmNode = Unit->RigFind(TEXT("Arm"));
	StoneNode = Unit->RigFind(TEXT("Stone"));
	RopeNode = Unit->RigFind(TEXT("Rope"));
	const TCHAR* Wheels[4] = { TEXT("WheelFL"), TEXT("WheelFR"), TEXT("WheelRL"), TEXT("WheelRR") };
	for (int32 i = 0; i < 4; ++i)
	{
		WheelNode[i] = Unit->RigFind(Wheels[i]);
	}
	for (const FVLPart& P : Data->Parts)
	{
		if (P.Name == TEXT("Arm"))
		{
			ArmPivot = P.Pivot;
		}
		else if (P.Name == TEXT("Rope"))
		{
			RopePivot = P.Pivot;
		}
	}
}

void UVLCatapultCombat::PoseRig(AVLKing* Unit, float Dt)
{
	if (!bRigFound)
	{
		FindRig(Unit);
		if (!bRigFound)
		{
			return;
		}
	}
	// the wheels turn with the ground it covers along its own length
	const FVector At = Unit->GetActorLocation();
	if (bHasLast)
	{
		const FVector Step = At - LastAt;
		if (Step.SizeSquared2D() < FMath::Square(400.f))        // (not a teleport)
		{
			WheelSpin = FMath::Fmod(WheelSpin + FMath::RadiansToDegrees(float(FVector::DotProduct(Step, Unit->GetActorForwardVector())) / WheelRadius), 360.f);
		}
	}
	LastAt = At;
	bHasLast = true;
	const FQuat Roll = FRotator(-WheelSpin, 0.f, 0.f).Quaternion();
	for (int32 i = 0; i < 4; ++i)
	{
		Unit->RigSetRelRot(WheelNode[i], Roll);
	}
	// the arm: at ease, winched down, thrown up against the stop bar, winched back while it reloads
	float Want = ArmEase;
	bool bLoad = true;
	switch (Phase)
	{
	case EPhase::Winding:
		Want = FMath::Lerp(ArmEase, ArmCocked, Smooth(PhaseTime / FMath::Max(VLRules::CatapultWindUp, 0.05f)));
		break;
	case EPhase::Loosing:
		Want = FMath::Lerp(ArmCocked, ArmLoosed, FMath::Pow(FMath::Clamp(PhaseTime / LooseSeconds, 0.f, 1.f), 1.6f));
		bLoad = !bStoneAway;
		break;
	case EPhase::Reloading:
	{
		// it quivers at the bar, stands a moment, comes down over most of the reload; the stone is laid in at the end
		const float T = PhaseTime / FMath::Max(VLRules::CatapultReload, 0.1f);
		const float Quiver = 5.f * FMath::Exp(-7.f * PhaseTime) * FMath::Cos(PhaseTime * 30.f);
		Want = FMath::Lerp(ArmLoosed, ArmEase, Smooth((T - 0.12f) / 0.7f)) - FMath::Abs(Quiver);
		bLoad = T > 0.9f;
		break;
	}
	default:
		break;
	}
	if (Unit->IsDead())
	{
		Want = ArmCocked - 14.f;        // broken: the arm drops
		bLoad = false;
	}
	ArmAngle = Dt > 0.f && Phase != EPhase::Loosing ? FMath::FInterpTo(ArmAngle, Want, Dt, 14.f) : Want;
	Unit->RigSetRelRot(ArmNode, FRotator(-ArmAngle, 0.f, 0.f).Quaternion());
	Unit->RigSetRelScale(StoneNode, bLoad ? FVector::OneVector : FVector(0.001f));
	// the rope: from the winch's drum to where it is tied to the arm
	const float Rad = FMath::DegreesToRadians(ArmAngle);
	const FVector Tie = ArmPivot + FVector(-FMath::Cos(Rad), 0.f, FMath::Sin(Rad)) * RopeOnArm;
	const FVector Run = Tie - RopePivot;
	const float Len = float(Run.Size());
	if (Len > 1.f)
	{
		Unit->RigSetRelRot(RopeNode, FQuat::FindBetweenNormals(FVector::UpVector, Run / Len));
		Unit->RigSetRelScale(RopeNode, FVector(1.f, 1.f, Len / RopeLength));
	}
}

void UVLCatapultCombat::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AVLKing* Unit = Cast<AVLKing>(GetOwner());
	UWorld* World = GetWorld();
	if (!Unit || !World || World->IsPaused())
	{
		return;
	}
	UVLBattle* Battle = UVLBattle::Get(this);
	const bool bCopy = Unit->IsNetCopy();
	if (Unit->IsDead())
	{
		Target = nullptr;
		bGround = false;
		Phase = EPhase::Ready;
		PoseRig(Unit, DeltaTime);
		return;
	}
	// ---- the shot under way: its clocks run whatever else happens (a stone half thrown is thrown)
	PhaseTime += DeltaTime;
	if (Phase == EPhase::Loosing)
	{
		if (!bStoneAway && PhaseTime >= LooseSeconds * 0.6f)
		{
			bStoneAway = true;
			Loose(Unit);
		}
		if (PhaseTime >= LooseSeconds)
		{
			Phase = EPhase::Reloading;
			PhaseTime = 0.f;
			Creak = 0.8f;
		}
	}
	else if (Phase == EPhase::Reloading)
	{
		// the winch creaks as the arm comes back down
		Creak -= DeltaTime;
		if (Creak <= 0.f && PhaseTime < VLRules::CatapultReload * 0.8f && Battle)
		{
			Creak = 1.7f;
			Battle->PlayAt(TEXT("S_Woodwork"), Unit->GetActorLocation(), 0.3f, 3500.f, 0.3f);
		}
		if (PhaseTime >= VLRules::CatapultReload)
		{
			Phase = EPhase::Ready;
			PhaseTime = 0.f;
		}
	}
	if (bCopy)
	{
		// the joining game's copy: the host's word says when it winds and looses (NetMirror); here only what is shown
		if (Phase == EPhase::Winding && PhaseTime > VLRules::CatapultWindUp + 1.f)
		{
			Phase = EPhase::Ready;      // (the host let the arm up again and the word of it was lost)
		}
		PoseRig(Unit, DeltaTime);
		return;
	}
	const bool bHands = InAnyHands(Unit);
	if (InLocalHands(Unit))
	{
		HeroInput(Unit);
	}
	else if (bHands && Target.IsValid())
	{
		Stop();                     // taken over by a player: no mark of the commander's
	}
	// ---- its mark
	AActor* Mark = Target.Get();
	if (Target.IsStale() || (Mark && Battle && !Battle->IsAlive(Mark) && !Mark->ActorHasTag(TEXT("Dummy"))))
	{
		Stop();                     // it has fallen
		Mark = nullptr;
	}
	if (!Mark && !bGround && !bHands && Battle && Battle->IsPlaying() && Unit->GetCharacterMovement() && !Unit->GetCharacterMovement()->IsFalling())
	{
		// by itself: what it can throw at from where it stands (not on a plain walk; on an attack-move it halts for it)
		LookIn -= DeltaTime;
		if (LookIn <= 0.f && (!Unit->HasOrder() || Unit->bAttackMove) && !Unit->IsGarrisoned())
		{
			LookIn = 0.5f;
			if (AActor* Found = FindMark(Unit))
			{
				if (Unit->HasOrder())
				{
					Unit->StopOrder();
				}
				Begin(Found);
				Unit->bAutoAttack = true;
				Unit->LastAutoFightTime = World->GetTimeSeconds();
				Mark = Found;
				if (SiegeLog())
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("%s takes %s for its mark (%.0f cm off)"), *Unit->GetDisplayName(), *Found->GetName(), MarkDistance(Unit, Found));
				}
			}
		}
	}
	if (!Mark && !bGround)
	{
		if (Phase == EPhase::Winding)
		{
			Phase = EPhase::Ready;
			PhaseTime = 0.f;
		}
		PoseRig(Unit, DeltaTime);
		return;
	}
	// (its own idea: a mark it took by itself, or to answer a blow, UVLBattle::Engage. It never moves for one)
	const bool bOwnIdea = Unit->bAutoAttack;
	const float Min = VLRules::CatapultMinRange, Max = VLRules::CatapultRange;
	const FVector Me = Unit->GetFeet();
	const FVector Spot = Mark ? MarkPoint(Unit, Mark) : GroundAim;
	const float Dist = Mark ? MarkDistance(Unit, Mark) : float(FVector::Dist2D(GroundAim, Me));
	// the nearest point of the mark, to walk towards or away from
	FVector Near = Spot;
	if (Mark && Battle && (Battle->FindBuilding(Mark) || Cast<AVLTroopShip>(Mark)))
	{
		Battle->DistanceTo(Mark, Me, &Near);
	}
	if (Unit->HasOrder())
	{
		if (bApproach)
		{
			// rolling into reach: it halts the moment the mark is inside it, with a margin (a troop, which may walk on,
			// a little more), and never rolls on towards it. One that comes at it meanwhile, nearer than its least
			// distance, stops it too: it holds there (below), it does not drive on past him. Backing away: until it is
			// beyond its least distance again.
			const bool bTroop = Cast<AVLKing>(Mark) != nullptr;
			const bool bThere = Dist <= Max * (bTroop ? 0.9f : 0.93f) && (Dist >= Min + 100.f || (bTroop && !bBackingAway));
			RepathIn -= DeltaTime;
			if (bThere)
			{
				Unit->StopOrder();
				bApproach = false;
			}
			else if (RepathIn <= 0.f && Cast<AVLKing>(Mark) && Dist > Max)
			{
				Approach(Unit, Near, false);        // it has moved on: after it, at a catapult's pace
			}
		}
		else if (Unit->bAttackMove && Dist >= Min && Dist <= Max)
		{
			Unit->StopOrder();
		}
		PoseRig(Unit, DeltaTime);
		if (Unit->HasOrder())
		{
			return;                 // rolling: nothing is thrown on the move
		}
	}
	bApproach = false;
	if (Dist > Max)
	{
		if (Phase != EPhase::Winding)
		{
			if (bOwnIdea || bHands)
			{
				Stop();             // its own mark has gone out of reach: let go (it does not follow)
			}
			else
			{
				Approach(Unit, Near, false);
			}
			PoseRig(Unit, DeltaTime);
			return;
		}
	}
	else if (Dist < Min && Phase != EPhase::Winding)
	{
		// too near to throw at. Its own mark: let go. An order on a building, a ship or the ground: back away to its
		// least distance (when it can). An order on a troop that has come this close: it HOLDS where it stands (the owner,
		// 2026-11-30: catapults hold rather than flee when enemies get too close), and throws again once he is in its
		// band; it does not roll away from foes
		if (bOwnIdea || bHands)
		{
			Stop();
		}
		else if (Cast<AVLKing>(Mark))
		{
			BackOffIn = 0.f;
		}
		else
		{
			BackOffIn -= DeltaTime;
			if (BackOffIn <= 0.f)
			{
				BackOffIn = 3.f;
				Approach(Unit, Near, true);
			}
		}
		PoseRig(Unit, DeltaTime);
		return;
	}
	// ---- in reach: turn to it, wind, loose
	FVector To = Spot - Me;
	To.Z = 0.f;
	const float WantYaw = To.SizeSquared() > 1.f ? To.Rotation().Yaw : Unit->GetActorRotation().Yaw;
	const float NowYaw = Unit->GetActorRotation().Yaw;
	if (Unit->GetVelocity().SizeSquared2D() < FMath::Square(40.f) || !bHands)
	{
		Unit->SetActorRotation(FRotator(0.f, FMath::FixedTurn(NowYaw, WantYaw, TurnRate * DeltaTime), 0.f));
	}
	const bool bFacing = FMath::Abs(FMath::FindDeltaAngleDegrees(Unit->GetActorRotation().Yaw, WantYaw)) <= FaceWithin;
	if (Phase == EPhase::Ready && bFacing && Unit->GetVelocity().SizeSquared2D() < FMath::Square(25.f))
	{
		Phase = EPhase::Winding;
		PhaseTime = 0.f;
		if (Battle)
		{
			Battle->PlayAt(TEXT("S_Woodwork"), Unit->GetActorLocation(), 0.45f, 4500.f, 0.15f);
		}
	}
	else if (Phase == EPhase::Winding && PhaseTime >= VLRules::CatapultWindUp)
	{
		// the arm lets go: the stone will come down where the mark stands NOW, a little off (more at a distance)
		const float Off = VLRules::CatapultScatter * (0.5f + 0.5f * FMath::Clamp(Dist / Max, 0.f, 1.f)) * FMath::Sqrt(FMath::FRand());
		const float Around = FMath::FRandRange(0.f, 2.f * PI);
		AimAt = Spot + FVector(FMath::Cos(Around), FMath::Sin(Around), 0.f) * Off;
		Phase = EPhase::Loosing;
		PhaseTime = 0.f;
		bStoneAway = false;
		if (bGround && InAnyHands(Unit))
		{
			bGround = false;        // the player's click: one stone
		}
	}
	PoseRig(Unit, DeltaTime);
}

// ------------------------------------------------------------------------------------------------ the stones

UVLSiege* UVLSiege::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLSiege>() : nullptr;
}

bool UVLSiege::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVLSiege::Deinitialize()
{
	Shots.Reset();
	Holder = nullptr;
	Dust = nullptr;
	Super::Deinitialize();
}

float UVLSiege::FlightSeconds(float Distance)
{
	return 1.4f + FMath::Max(Distance, 0.f) / 2800.f;        // 12 m: 1.8 s; 50 m: 3.2 s
}

float UVLSiege::ArcHeight(float Distance)
{
	return 220.f + FMath::Max(Distance, 0.f) * 0.26f;         // 12 m: 5.3 m; 50 m: 15 m
}

void UVLSiege::Launch(AVLKing* By, const FVector& From, const FVector& To, bool bReal)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	if (!Holder)
	{
		FActorSpawnParameters P;
		P.ObjectFlags |= RF_Transient;
		Holder = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, P);
		if (Holder)
		{
			USceneComponent* Root = NewObject<USceneComponent>(Holder, TEXT("Root"));
			Holder->SetRootComponent(Root);
			Root->RegisterComponent();
		}
	}
	if (!bMeshLooked)
	{
		bMeshLooked = true;
		StoneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Voxel/Meshes/SM_CatapultStone.SM_CatapultStone"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!StoneMesh)
		{
			UE_LOG(LogSovereignRealms, Warning, TEXT("no SM_CatapultStone (Tools/blender/assets/catapult.py, then Tools/ue/import_catapult.py): the stones fly unseen"));
		}
	}
	FShot S;
	S.From = From;
	S.To = To;
	const float Dist = float(FVector::Dist2D(From, To));
	S.Flight = FlightSeconds(Dist);
	S.Apex = ArcHeight(Dist);
	S.By = By;
	S.Team = By ? By->Team : UVLBattle::Neutral;
	const VLRules::FTroop& Rules = VLRules::Troop(EVLUnitKind::Catapult);
	S.Damage = Rules.Damage;
	S.BuildingScale = Rules.BuildingScale;
	S.bReal = bReal;
	S.SpinAxis = FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-0.3f, 0.3f)).GetSafeNormal(UE_SMALL_NUMBER, FVector::RightVector);
	S.SpinRate = FMath::FRandRange(160.f, 320.f);
	if (Holder && StoneMesh)
	{
		UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Holder);
		Mesh->SetStaticMesh(StoneMesh);
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCastShadow(true);
		Mesh->bAffectDistanceFieldLighting = false;
		Mesh->bAffectDynamicIndirectLighting = false;
		Mesh->SetupAttachment(Holder->GetRootComponent());
		Mesh->SetWorldLocation(From);
		Mesh->RegisterComponent();
		// (a stone out of the fog: the engine that threw it is hidden, the stone shows once it is half way)
		Mesh->SetVisibility(!(By && By->IsHidden()));
		S.Mesh = Mesh;
	}
	Shots.Add(S);
}

void UVLSiege::Puff(const FVector& At, int32 Count, float Scale)
{
	UWorld* World = GetWorld();
	if (!World || !Holder)
	{
		return;
	}
	if (!Dust)
	{
		Dust = NewObject<UVLFootDust>(Holder, TEXT("SiegeDust"));
		Dust->PoolSize = 200;
		Dust->Size = 26.f;
		Dust->Growth = 2.4f;
		Dust->Lifetime = 1.1f;
		Dust->Drift = 320.f;
		Dust->Rise = 200.f;
		Dust->Color = FLinearColor(0.70f, 0.64f, 0.54f);        // earth and stone
		Dust->Glow = 0.2f;
		Dust->DustMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Voxel/Materials/MI_Vox_smoke.MI_Vox_smoke"));
		Dust->SetupAttachment(Holder->GetRootComponent());
		Dust->RegisterComponent();
	}
	for (int32 i = 0; i < Count; ++i)
	{
		const float A = FMath::FRandRange(0.f, 2.f * PI);
		const FVector Out(FMath::Cos(A), FMath::Sin(A), 0.f);
		Dust->Emit(At + Out * FMath::FRandRange(10.f, 90.f) * Scale, Out, 1, Scale * FMath::FRandRange(0.8f, 1.5f));
	}
	DustUntil = World->GetTimeSeconds() + 2.f;
}

float UVLSiege::Land(const FVector& At, AVLKing* By, int32 Team, float Damage, float BuildingScale, bool bReal)
{
	UWorld* World = GetWorld();
	UVLBattle* Battle = UVLBattle::Get(this);
	if (!World || !Battle)
	{
		return 0.f;
	}
	FBlast B;
	B.At = At;
	B.Time = World->GetTimeSeconds();
	bool bOnBuilding = false;
	if (bReal && !Battle->IsNetClient())
	{
		const float Splash = VLRules::CatapultSplash, Core = VLRules::CatapultCore;
		const float Friendly = FMath::Clamp(CVarFriendlyFire.GetValueOnGameThread(), 0.f, 1.f);
		// ---- every unit in the blast, friend and foe (a copy: some die of it and leave the registry)
		FVLUnits Near;
		Battle->UnitsNear(At, Splash + 60.f, Near);
		for (AVLKing* U : Near)
		{
			if (!IsValid(U) || !U->IsAlive() || U->Team < 0 || U->bAmbient)
			{
				continue;
			}
			const FVector Feet = U->GetFeet();
			const float D = float(FVector::Dist2D(Feet, At));
			if (D > Splash || FMath::Abs(Feet.Z - At.Z) > 450.f)
			{
				continue;           // (an archer on a lookout is well above a stone at the tower's foot)
			}
			const float Share = D <= Core ? 1.f : FMath::Lerp(1.f, VLRules::CatapultEdgeShare, (D - Core) / FMath::Max(Splash - Core, 1.f));
			if (U->Team != Team)
			{
				B.Damage += Battle->Damage(U, Damage * Share, By, Team);
				++B.Units;
			}
			else if (Friendly > 0.f)
			{
				// its own side's: nobody's blow (no friend comes to help against it, no kill is booked)
				B.Damage += Battle->Damage(U, Damage * Share * Friendly, nullptr, UVLBattle::Neutral);
				++B.Friends;
			}
		}
		// ---- a foe's building it lands in or right beside (the stone in full, times the catapult's scale: the
		// battle scales a troop's blow by its kind, an ownerless one as a tower's arrow)
		TArray<AActor*> Struck;
		for (const FVLBuildingState& S : Battle->GetBuildings())
		{
			AActor* A = S.Actor.Get();
			if (A && S.IsAlive() && S.Team >= 0 && S.Team != Team && Battle->DistanceTo(A, At) <= VLRules::CatapultBuildingReach)
			{
				Struck.Add(A);
			}
		}
		for (AActor* A : Struck)
		{
			const bool bOwner = By && By->IsSiege();
			const float Amount = bOwner ? Damage : Damage * BuildingScale / FMath::Max(VLRules::Troop(EVLUnitKind::Archer).BuildingScale, 0.01f);
			B.Damage += Battle->DamageAt(A, Amount, bOwner ? By : nullptr, Team, At);
			++B.Buildings;
			bOnBuilding = true;
		}
		// ---- a foe's troop ship it lands on
		for (TActorIterator<AVLTroopShip> It(World); It; ++It)
		{
			if (FVector::DistSquared2D(It->GetActorLocation(), At) < FMath::Square(700.f) && FMath::Abs(It->GetActorLocation().Z - At.Z) < 700.f)
			{
				B.Damage += It->TakeHit(Damage * 2.f, Team);
			}
		}
		// the training dummies rock (as under a blade)
		if (UVLSwordFx* Fx = UVLSwordFx::Get(this))
		{
			for (const TWeakObjectPtr<AActor>& Dummy : Battle->Dummies())
			{
				if (AActor* A = Dummy.Get(); A && FVector::DistSquared2D(A->GetActorLocation(), At) < FMath::Square(Splash))
				{
					Fx->HitDummy(A, A->GetActorLocation() - At, By);
				}
			}
		}
	}
	else if (Battle->BuildingAt(At, Team, VLRules::CatapultBuildingReach))
	{
		bOnBuilding = true;         // (the joining game: only for the sound)
	}
	Blast = B;
	// the blast, seen and heard
	Puff(At, 26, 1.5f);
	UVLDestruction::StoneHit(this, bOnBuilding ? Battle->BuildingAt(At, Team, VLRules::CatapultBuildingReach) : nullptr, At);       // masonry and dust off the building, clods off the ground (VLDestruction.*)
	Battle->PlayAt(TEXT("S_BuildingHit"), At, bOnBuilding ? 0.95f : 0.7f, 9000.f, 0.05f);
	Battle->PlayAt(TEXT("S_TargetThunk"), At, 0.6f, 6000.f, 0.05f);
	if (SiegeLog())
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("stone lands at %s: %d foe(s), %d friend(s), %d building(s), %.0f damage in all"), *At.ToCompactString(), B.Units, B.Friends, B.Buildings, B.Damage);
	}
	return B.Damage;
}

void UVLSiege::Tick(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	if (!World || World->IsPaused())
	{
		return;
	}
	for (int32 i = Shots.Num() - 1; i >= 0; --i)
	{
		FShot& S = Shots[i];
		S.Time += DeltaSeconds;
		const float T = FMath::Clamp(S.Time / FMath::Max(S.Flight, 0.05f), 0.f, 1.f);
		if (UStaticMeshComponent* Mesh = S.Mesh.Get())
		{
			const FVector P = FMath::Lerp(S.From, S.To, T) + FVector(0.f, 0.f, S.Apex * 4.f * T * (1.f - T));
			Mesh->SetWorldLocationAndRotation(P, FQuat(S.SpinAxis, FMath::DegreesToRadians(S.SpinRate * S.Time)));
			if (T > 0.5f && !Mesh->IsVisible())
			{
				Mesh->SetVisibility(true);
			}
		}
		if (T >= 1.f)
		{
			const FShot Done = S;
			Shots.RemoveAtSwap(i);
			if (UStaticMeshComponent* Mesh = Done.Mesh.Get())
			{
				Mesh->DestroyComponent();
			}
			Land(Done.To, Done.By.Get(), Done.Team, Done.Damage, Done.BuildingScale, Done.bReal);
		}
	}
	if (Dust && World->GetTimeSeconds() < DustUntil)
	{
		Dust->Advance(DeltaSeconds);
	}
}

// ------------------------------------------------------------------------------------------------ console

namespace
{
	FAutoConsoleCommandWithWorldAndArgs CmdCatapult(TEXT("vl.Catapult"),
		TEXT("vl.Catapult: every catapult and what it is doing. vl.Catapult fire X Y [name]: the catapult named (else the first of the selection, else the first there is) throws at that spot of the ground. vl.Catapult stop"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLBattle* Battle = UVLBattle::Get(World);
			UVLCommand* Command = UVLCommand::Get(World);
			if (!Battle)
			{
				return;
			}
			TArray<AVLKing*> All;
			for (AVLKing* U : Battle->AllUnits())
			{
				if (UVLCatapultCombat::CanFight(U))
				{
					All.Add(U);
				}
			}
			const bool bFire = Args.Num() >= 3 && Args[0].Equals(TEXT("fire"), ESearchCase::IgnoreCase);
			const bool bStop = Args.Num() >= 1 && Args[0].Equals(TEXT("stop"), ESearchCase::IgnoreCase);
			if (bFire || bStop)
			{
				AVLKing* Pick = nullptr;
				if (bFire && Args.Num() >= 4)
				{
					const FString Name = Args[3].Replace(TEXT("_"), TEXT(" "));
					for (AVLKing* U : All)
					{
						Pick = U->GetDisplayName().Equals(Name, ESearchCase::IgnoreCase) ? U : Pick;
					}
				}
				TArray<AVLKing*> Sel;
				if (Command)
				{
					Command->GetSelection(Sel);
				}
				for (AVLKing* U : Sel)
				{
					Pick = (!Pick && UVLCatapultCombat::CanFight(U)) ? U : Pick;
				}
				Pick = Pick ? Pick : (All.Num() > 0 ? All[0] : nullptr);
				UVLCatapultCombat* Combat = UVLCatapultCombat::For(Pick);
				if (!Combat)
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("vl.Catapult: no catapult"));
					return;
				}
				if (bStop)
				{
					Combat->Stop();
					return;
				}
				const FVector Spot(FCString::Atof(*Args[1]), FCString::Atof(*Args[2]), Pick->GetFeet().Z);
				Combat->BeginGround(Spot);
				UE_LOG(LogSovereignRealms, Log, TEXT("vl.Catapult: %s throws at %s (%.0f cm off: %s)"), *Pick->GetDisplayName(), *Spot.ToCompactString(), FVector::Dist2D(Spot, Pick->GetFeet()),
					Combat->InBand(Spot) ? TEXT("in reach") : TEXT("OUT of its reach"));
				return;
			}
			for (AVLKing* U : All)
			{
				const UVLCatapultCombat* Combat = UVLCatapultCombat::For(U, false);
				UE_LOG(LogSovereignRealms, Log, TEXT("catapult %s (team %d) at %s yaw %.0f health %.0f: %s"), *U->GetDisplayName(), U->Team, *U->GetFeet().ToCompactString(), U->GetActorRotation().Yaw,
					U->GetHealth(), Combat ? *Combat->Describe() : TEXT("no component"));
			}
			const UVLSiege* Siege = UVLSiege::Get(World);
			const UVLSiege::FBlast Last = Siege ? Siege->LastBlast() : UVLSiege::FBlast();
			UE_LOG(LogSovereignRealms, Log, TEXT("%d catapult(s), %d stone(s) in the air; the last blast at %s, %.1f s ago: %d foe(s), %d friend(s), %d building(s), %.0f damage"), All.Num(), Siege ? Siege->NumInFlight() : 0,
				*Last.At.ToCompactString(), World->GetTimeSeconds() - Last.Time, Last.Units, Last.Friends, Last.Buildings, Last.Damage);
		}));
}
