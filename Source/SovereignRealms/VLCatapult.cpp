// The catapult: the siege engine's shots (UVLCatapultCombat) and its stones in the air (UVLSiege). See VLCatapult.h.

#include "VLCatapult.h"
#include "VLNinja.h"
#include "VLCatapultTower.h"
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLDestruction.h"
#include "VLDayNight.h"
#include "VLFirelight.h"
#include "VLFX.h"
#include "VLCharacterData.h"
#include "VLCommand.h"
#include "VLFootDust.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "VLSoundscape.h"
#include "VLSwordsmanCombat.h"
#include "VLTroopShip.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

namespace
{
	TAutoConsoleVariable<float> CVarFriendlyFire(TEXT("vl.Catapult.FriendlyFire"), VLRules::CatapultFriendlyShare,
		TEXT("the share of a catapult stone's damage its own side's troops take in the blast (0: none; 1: as much as the foe)"));
	TAutoConsoleVariable<int32> CVarSiegeLog(TEXT("vl.Catapult.Log"), 0, TEXT("1: log every catapult's shot and every blast"));

	// the fire's budget (VLCatapult.h, "THE FIRE")
	TAutoConsoleVariable<int32> CVarFluids(TEXT("vl.Catapult.Fluids"), 5,
		TEXT("Niagara Fluids simulations of the catapults' fire alive at once, flames and blasts together; over it they are flipbook sprites (0: sprites only)"));
	TAutoConsoleVariable<float> CVarFluidDistance(TEXT("vl.Catapult.FluidDistance"), 14000.f, TEXT("no fluid simulation of a catapult's fire farther than this from the camera (cm): sprites instead"));
	TAutoConsoleVariable<float> CVarFireDistance(TEXT("vl.Catapult.FxDistance"), 45000.f, TEXT("no fire of a catapult's shot is shown farther than this from the camera (cm)"));
	// (the fluid systems are the engine's templates at their own size: the game scales the component, and with it the
	// grid, the burning ball and the fireball)
	TAutoConsoleVariable<float> CVarFireScale(TEXT("vl.Catapult.FireScale"), 0.5f, TEXT("the size of a shot's fluid flame: 1 is a 5 x 5 x 10 m grid round a ball of fire 0.8 m across"));
	TAutoConsoleVariable<float> CVarFireLift(TEXT("vl.Catapult.FireLift"), -100.f,
		TEXT("where a shot's fluid flame is put against the shot, cm at scale 1 (the template's ball of fire burns 1 m over its grid's origin: -100 brings it down onto the shot)"));
	TAutoConsoleVariable<float> CVarBlastScale(TEXT("vl.Catapult.BlastScale"), 1.3f, TEXT("the size of a blast's fluid fireball: 1 is a 3 x 3 x 6 m grid"));
	TAutoConsoleVariable<float> CVarBlastSeconds(TEXT("vl.Catapult.BlastSeconds"), 2.2f, TEXT("seconds a blast's fluid simulation lives (its smoke thins out over the second half)"));
	TAutoConsoleVariable<float> CVarSmoke(TEXT("vl.Catapult.Smoke"), 0.45f, TEXT("how thick the fluid fire's smoke is drawn (the simulation's own: 1; thin and soft: under a half)"));
	TAutoConsoleVariable<int32> CVarCrew(TEXT("vl.Catapult.Crew"), 1, TEXT("0: the catapults' crewmen are not posed (they stand as modelled): to measure what posing them costs"));
	TAutoConsoleVariable<float> CVarBurn(TEXT("vl.Catapult.Burn"), 3.f, TEXT("seconds a small fire burns where a catapult's shot came down (0: none); at most 6 at once"));
	TAutoConsoleVariable<int32> CVarShatter(TEXT("vl.Catapult.Shatter"), 1, TEXT("0: a burning shot does not break apart where it lands (no pieces, no fire dust, no flash): the look of before"));
	TAutoConsoleVariable<int32> CVarShards(TEXT("vl.Catapult.Shards"), 48, TEXT("burning pieces of shots that broke apart, alive at once at most (a shot over it throws fewer)"));
	TAutoConsoleVariable<float> CVarShardSeconds(TEXT("vl.Catapult.ShardSeconds"), 2.6f, TEXT("seconds a piece of a shot that broke apart lasts, about (it burns away over its last 0.7 s)"));
	TAutoConsoleVariable<float> CVarFlash(TEXT("vl.Catapult.Flash"), 1.f, TEXT("scales the flash of light where a burning shot lands (0: none)"));

	bool SiegeLog()
	{
		return CVarSiegeLog.GetValueOnGameThread() != 0;
	}

	float Ramp(float X, float From, float To)
	{
		return FMath::Clamp((X - From) / FMath::Max(To - From, 1.e-4f), 0.f, 1.f);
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

int32 UVLCatapultCombat::OrderAttackGround(const TArray<AVLKing*>& Units, const FVector& Ground, AActor* On)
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
			Combat->BeginGround(Ground, On);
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

void UVLCatapultCombat::BeginGround(const FVector& Ground, AActor* On)
{
	if (AVLKing* Unit = Cast<AVLKing>(GetOwner()))
	{
		Unit->bAutoAttack = false;      // (a spot it was told to throw at: an order)
	}
	Target = nullptr;
	bGround = true;
	GroundAim = Ground;
	GroundOn = On;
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
	GroundOn = nullptr;
	bApproach = false;
	if (Phase == EPhase::Winding)
	{
		Phase = EPhase::Ready;          // (the arm is let up again: nothing was thrown)
		PhaseTime = 0.f;
	}
}

float UVLCatapultCombat::ReloadSeconds() const
{
	return VLRules::CatapultReload;
}

float UVLCatapultCombat::GetReadiness() const
{
	return Phase == EPhase::Reloading ? FMath::Clamp(PhaseTime / FMath::Max(ReloadSeconds(), 0.1f), 0.f, 1.f) : (Phase == EPhase::Loosing ? 0.f : 1.f);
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
	if (!bLit)
	{
		Fire = Siege->LightFire(Bucket);        // (a shot is never thrown cold)
	}
	Siege->Launch(Unit, Bucket, AimAt, bReal, Fire, bGround && !InAnyHands(Unit));     // (the shot takes the bucket's flame with it; attack ground: forced)
	Fire = 0;
	bLit = false;
	RockRate = -34.f;                       // the frame kicks as the arm lets go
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

uint8 UVLCatapultCombat::NetWord() const
{
	return uint8(((Shots & 0x3F) << 2) | (Phase == EPhase::Winding ? 1 : 0) | (Phase == EPhase::Ready ? 2 : 0));
}

void UVLCatapultCombat::NetFill(AVLKing* Unit)
{
	Unit->NetBow = NetWord();
	Unit->NetBowAim = AimAt;
	Unit->NetBowTarget = nullptr;
}

void UVLCatapultCombat::NetMirror(AVLKing* Unit)
{
	NetFollow(Unit->NetBow, Unit->NetBowAim);
}

void UVLCatapultCombat::NetFollow(uint8 Net, const FVector& Aim)
{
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
		AimAt = Aim;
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
	// the redesign's machine (Tools/units/catapult_art.py)
	ChassisNode = Unit->RigFind(TEXT("Chassis"));
	EmbersNode = Unit->RigFind(TEXT("Embers"));
	CrankNode = Unit->RigFind(TEXT("Crank"));
	LeverNode = Unit->RigFind(TEXT("Lever"));
	PennantNode = Unit->RigFind(TEXT("Pennant"));
	ShotNode = Unit->RigFind(TEXT("Shot"));
	BucketNode = Unit->RigFind(TEXT("Bucket"));
	RopeTieNode = Unit->RigFind(TEXT("RopeTie"));
	CrankGripNode = Unit->RigFind(TEXT("CrankGrip"));
	LeverGripNode = Unit->RigFind(TEXT("LeverGrip"));
	PushNode[0] = Unit->RigFind(TEXT("PushL"));
	PushNode[1] = Unit->RigFind(TEXT("PushR"));
	CrateNode = Unit->RigFind(TEXT("Crate"));
	// its crewman (Tools/units/crewman.py: the troops' rig under "CrewRoot"). Everything is read as it was built:
	// the joints' places at rest are the model's own measures
	FCrew& C = Crew;
	C.Root = Unit->RigFind(TEXT("CrewRoot"));
	C.Body = Unit->RigFind(TEXT("CrewBody"));
	C.Chest = Unit->RigFind(TEXT("CrewChest"));
	C.Head = Unit->RigFind(TEXT("CrewHead"));
	C.Arm[0] = Unit->RigFind(TEXT("CrewArmL"));
	C.Arm[1] = Unit->RigFind(TEXT("CrewArmR"));
	C.Fore[0] = Unit->RigFind(TEXT("CrewForeL"));
	C.Fore[1] = Unit->RigFind(TEXT("CrewForeR"));
	C.HandR = Unit->RigFind(TEXT("CrewHandR"));
	C.Leg[0] = Unit->RigFind(TEXT("CrewLegL"));
	C.Leg[1] = Unit->RigFind(TEXT("CrewLegR"));
	C.Shin[0] = Unit->RigFind(TEXT("CrewShinL"));
	C.Shin[1] = Unit->RigFind(TEXT("CrewShinR"));
	const int32 StandNode[2] = { Unit->RigFind(TEXT("StandCrank")), Unit->RigFind(TEXT("StandRear")) };
	if (C.Root < 0 || C.Body < 0 || C.Chest < 0 || C.Arm[0] < 0 || C.Arm[1] < 0 || C.Fore[0] < 0 || C.Fore[1] < 0 || C.Leg[0] < 0 || C.Leg[1] < 0 || StandNode[0] < 0 || StandNode[1] < 0)
	{
		C.Root = INDEX_NONE;        // (an older figure: no crewman)
		return;
	}
	C.BodyRest = Unit->RigRelLoc(C.Body);
	const int32 Grip[2] = { Unit->RigFind(TEXT("CrewGripL")), Unit->RigFind(TEXT("CrewGripR")) };
	for (int32 i = 0; i < 2; ++i)
	{
		C.Stand[i] = Unit->RigRelLoc(StandNode[i]);
		C.Upper[i] = Unit->RigRelLoc(C.Fore[i]);
		C.Lower[i] = (i == 1 && C.HandR >= 0 ? Unit->RigRelLoc(C.HandR) : FVector::ZeroVector) + (Grip[i] >= 0 ? Unit->RigRelLoc(Grip[i]) : FVector(0.f, 0.f, -36.f));
		C.HandRest[i] = C.BodyRest + Unit->RigRelLoc(C.Chest) + Unit->RigRelLoc(C.Arm[i]) + C.Upper[i] + C.Lower[i];
		C.LegRest[i] = Unit->RigRelLoc(C.Leg[i]);
	}
	C.Thigh = C.Shin[0] >= 0 ? float(Unit->RigRelLoc(C.Shin[0]).Size()) : 33.f;
	C.Shank = FMath::Max(float(C.LegRest[0].Z) - C.Thigh, 10.f);
	C.At = C.Stand[0];
}

FVector UVLCatapultCombat::BucketPoint(AVLKing* Unit) const
{
	if (BucketNode >= 0)
	{
		return Unit->RigWorldLoc(BucketNode);
	}
	const float Rad = FMath::DegreesToRadians(ArmAngle);
	return Unit->GetFeet() + Unit->GetActorQuat().RotateVector(ArmPivot + FVector(-FMath::Cos(Rad), 0.f, FMath::Sin(Rad)) * ArmReach + FVector(0.f, 0.f, 20.f));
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
	const bool bDead = Unit->IsDead();
	if (bDead && !bBroken)
	{
		BreakUp(Unit);
	}
	if (bDead)
	{
		// (the blow that broke it flashes it white, as every unit's; a wreck does not stay white while it lists and sinks)
		const float Before = DeadFor;
		DeadFor += Dt;
		if (Before < 0.18f && DeadFor >= 0.18f)
		{
			TInlineComponentArray<UStaticMeshComponent*> Parts(Unit);
			for (UStaticMeshComponent* Part : Parts)
			{
				Part->SetOverlayMaterial(nullptr);
			}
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
	// the arm: on its catch with the shot in the bucket; thrown up; quivering at the top; wound down by the windlass
	// while it reloads (the same curve turns the crank: PoseCrew)
	const float T = PhaseTime / FMath::Max(ReloadSeconds(), 0.1f);
	float Want = ArmCocked;
	bool bLoad = true;
	bool bSnap = false;
	switch (Phase)
	{
	case EPhase::Winding:
		Want = ArmCocked - 1.5f * Smooth(PhaseTime / FMath::Max(VLRules::CatapultWindUp, 0.05f));      // (it strains at the catch as the lever comes back)
		break;
	case EPhase::Loosing:
		Want = FMath::Lerp(ArmCocked, ArmLoosed, FMath::Pow(FMath::Clamp(PhaseTime / LooseSeconds, 0.f, 1.f), 1.6f));
		bLoad = !bStoneAway;
		bSnap = true;
		break;
	case EPhase::Reloading:
	{
		// it overshoots, springs back and settles; then the windlass brings it down; the shot is laid in near the end
		const float Quiver = 9.f * FMath::Exp(-5.f * PhaseTime) * FMath::Cos(PhaseTime * 26.f);
		Want = FMath::Lerp(ArmLoosed, ArmCocked, Smooth(Ramp(T, WindFrom, WindTo))) + Quiver;
		bLoad = T >= LoadAt;
		bSnap = true;
		break;
	}
	default:
		break;
	}
	if (bDead)
	{
		Want = ArmCocked - 14.f;        // broken: the arm drops
		bLoad = false;
		bSnap = false;
	}
	ArmAngle = Dt > 0.f && !bSnap ? FMath::FInterpTo(ArmAngle, Want, Dt, 14.f) : Want;
	Unit->RigSetRelRot(ArmNode, FRotator(-ArmAngle, 0.f, 0.f).Quaternion());
	if (!bBroken)
	{
		Unit->RigSetRelScale(StoneNode, bLoad ? FVector::OneVector : FVector(0.001f));
		Unit->RigSetRelScale(EmbersNode, bLoad && bLit ? FVector::OneVector : FVector(0.001f));
	}
	// the frame rocks on its wheels as the arm lets go, and settles
	if (Dt > 0.f)
	{
		const float Step = FMath::Min(Dt, 0.05f);
		RockRate += (-Rock * 120.f - RockRate * 7.f) * Step;
		Rock = FMath::Clamp(Rock + RockRate * Step, -1.4f, 1.4f);
	}
	Unit->RigSetRelRot(ChassisNode, FRotator(bDead ? 0.f : Rock, 0.f, 0.f).Quaternion());
	// the rope: from the windlass to where it is tied on the arm, while the windlass holds the arm (let go for the
	// throw, made fast again as he starts to wind)
	if (RopeNode >= 0 && RopeTieNode >= 0)
	{
		const bool bRope = !bBroken && Phase != EPhase::Loosing && !(Phase == EPhase::Reloading && T < WindFrom);
		const FTransform Above = Unit->RigWorld(ChassisNode);
		const FVector Run = Above.InverseTransformVectorNoScale(Unit->RigWorldLoc(RopeTieNode) - Unit->RigWorldLoc(RopeNode));
		const float Len = float(Run.Size());
		if (bRope && Len > 1.f)
		{
			Unit->RigSetRelRot(RopeNode, FQuat::FindBetweenNormals(FVector::UpVector, Run / Len));
			Unit->RigSetRelScale(RopeNode, FVector(1.f, 1.f, Len / RopeLength));
		}
		else
		{
			Unit->RigSetRelScale(RopeNode, FVector(0.001f));
		}
	}
	// the pennant swings a little about its pole
	if (PennantNode >= 0 && !bBroken)
	{
		const float Time = GetWorld() ? float(GetWorld()->GetTimeSeconds()) : 0.f;
		const float Seed = float(GetUniqueID() % 97);
		PennantYaw = 9.f * FMath::Sin(Time * 1.7f + Seed) + 4.f * FMath::Sin(Time * 3.9f + Seed * 2.f);
		Unit->RigSetRelRot(PennantNode, FRotator(0.f, PennantYaw, 0.f).Quaternion());
	}
	TendFire(Unit, Dt, bLoad);
	PoseCrew(Unit, Dt, bLoad);
}

void UVLCatapultCombat::TendFire(AVLKing* Unit, float Dt, bool bLoad)
{
	UVLSiege* Siege = UVLSiege::Get(this);
	if (!Siege)
	{
		return;
	}
	// lit as the shot is laid in the bucket when there is something to throw it at, else as the lever is pulled; with
	// no mark for a while it is snuffed (a fire nobody is going to throw is not kept burning)
	const bool bMark = IsAttacking() || Phase == EPhase::Winding;
	const bool bThrowing = Phase == EPhase::Loosing;
	if (bLit)
	{
		Unmarked = bMark ? 0.f : Unmarked + Dt;
	}
	const bool bWant = !Unit->IsDead() && bLoad && (bMark || (bLit && Unmarked < 2.5f));
	if (bWant && !bLit && !bThrowing)
	{
		bLit = true;
		Unmarked = 0.f;
		Fire = Siege->LightFire(BucketPoint(Unit));
	}
	else if (!bWant && bLit && !bThrowing)
	{
		bLit = false;
		Siege->SnuffFire(Fire);
	}
	if (bLit && Fire != 0)
	{
		Siege->MoveFire(Fire, BucketPoint(Unit) + FVector(0.f, 0.f, 10.f), !Unit->IsHidden());
	}
}

float UVLCatapultCombat::ReachHand(AVLKing* Unit, int32 Side, const FVector& Goal, const FVector& Pole)
{
	const FCrew& C = Crew;
	const FQuat Above = Unit->RigWorldRot(C.Chest);
	const FVector Shoulder = Unit->RigWorldLoc(C.Arm[Side]);
	const float A = float(C.Upper[Side].Size()), B = float(C.Lower[Side].Size());
	const FVector To = Goal - Shoulder;
	const float Far = float(To.Size());
	const FVector Dir = Far > 1.f ? To / Far : Above.RotateVector(FVector(0.f, 0.f, -1.f));
	const float Len = FMath::Clamp(Far, FMath::Abs(A - B) + 1.f, A + B - 0.1f);
	const float Cos = FMath::Clamp((A * A + Len * Len - B * B) / (2.f * A * Len), -1.f, 1.f);
	const float Sin = FMath::Sqrt(FMath::Max(0.f, 1.f - Cos * Cos));
	FVector Out = Pole - Dir * FVector::DotProduct(Pole, Dir);
	if (!Out.Normalize())
	{
		Out = FVector::CrossProduct(Dir, Above.GetRightVector()).GetSafeNormal(UE_SMALL_NUMBER, FVector::DownVector);
	}
	const FVector Elbow = Shoulder + Dir * (A * Cos) + Out * (A * Sin);
	const FVector Fist = Shoulder + Dir * Len;
	// (each bone turned the least from where the chest carries it: no twist of its own)
	const FQuat UpperQ = FQuat::FindBetweenVectors(Above.RotateVector(C.Upper[Side]), Elbow - Shoulder) * Above;
	const FQuat LowerQ = FQuat::FindBetweenVectors(UpperQ.RotateVector(C.Lower[Side]), Fist - Elbow) * UpperQ;
	Unit->RigSetWorldRot(C.Arm[Side], UpperQ);
	Unit->RigSetWorldRot(C.Fore[Side], LowerQ);
	return FMath::Abs(Far - Len);
}

void UVLCatapultCombat::PoseCrew(AVLKing* Unit, float Dt, bool bLoad)
{
	UWorld* World = GetWorld();
	const bool bDead = Unit->IsDead();
	const float T = Phase == EPhase::Reloading ? PhaseTime / FMath::Max(ReloadSeconds(), 0.1f) : 0.f;
	const float Pull = Phase == EPhase::Winding ? Smooth(Ramp(PhaseTime / FMath::Max(VLRules::CatapultWindUp, 0.05f), 0.35f, 0.95f)) : 0.f;
	// ---- the crank goes round as the arm comes down; the lever tips back as it is pulled
	CrankAngle = Phase == EPhase::Reloading ? 360.f * CrankTurns * Smooth(Ramp(T, WindFrom, WindTo)) : 0.f;
	Unit->RigSetRelRot(CrankNode, FRotator(-CrankAngle, 0.f, 0.f).Quaternion());
	float WantLever = -20.f;
	if (Phase == EPhase::Winding)
	{
		WantLever = FMath::Lerp(-20.f, 6.f, Pull);
	}
	else if (Phase == EPhase::Loosing || (Phase == EPhase::Reloading && T < WindFrom))
	{
		WantLever = 6.f;
	}
	LeverAngle = Dt > 0.f ? FMath::FInterpTo(LeverAngle, WantLever, Dt, 16.f) : WantLever;
	Unit->RigSetRelRot(LeverNode, FRotator(LeverAngle, 0.f, 0.f).Quaternion());
	FCrew& C = Crew;
	if (C.Root < 0 || !World || CVarCrew.GetValueOnGameThread() == 0)
	{
		Unit->RigSetRelScale(ShotNode, FVector(0.001f));
		return;
	}
	// ---- what he is doing: where he stands, what each hand holds, how he bends
	const bool bRolling = !bDead && Unit->GetVelocity().SizeSquared2D() > FMath::Square(30.f);
	int32 Station = 0;
	EHold Hold[2] = { EHold::Rest, EHold::Rest };
	float Lean = 0.f, Bow = 0.f, Squat = 0.f, Nod = 0.f;      // chest and pelvis pitch (forward: negative), knees, head
	bool bCarry = false;
	if (bDead)
	{
	}
	else if (bRolling)
	{
		Station = 1;                // behind it, both hands on the transom, leaning into it
		Hold[0] = Hold[1] = EHold::Push;
		Lean = -14.f;
		Bow = -8.f;
	}
	else if (Phase == EPhase::Reloading)
	{
		if (T < WindFrom)
		{
			Lean = 5.f;             // he watches the shot go
			Nod = 20.f;
		}
		else if (T < WindTo)
		{
			// winding: the grip goes round in front of him; he leans after it and gives at the knees as it comes low
			Hold[0] = Hold[1] = EHold::Crank;
			const float Rad = FMath::DegreesToRadians(CrankAngle);
			Lean = -8.f - 17.f * (0.5f + 0.5f * FMath::Sin(Rad));
			Bow = -4.f;
			Squat = 4.f + 7.f * (0.5f - 0.5f * FMath::Cos(Rad));
			Nod = -8.f;
		}
		else if (T < PickFrom)
		{
			Station = 1;            // round to the back
		}
		else if (T < LiftFrom)
		{
			Station = 1;            // he bends to the crate and takes a shot in both hands
			Hold[0] = Hold[1] = EHold::Crate;
			const float U = Smooth(Ramp(T, PickFrom, PickFrom + 0.05f));
			Bow = -30.f * U;
			Lean = -16.f * U;
			Squat = 20.f * U;
			Nod = -14.f * U;
			bCarry = T > PickFrom + 0.055f;
		}
		else if (T < LoadAt)
		{
			Station = 1;            // and lifts it into the bucket
			Hold[0] = Hold[1] = EHold::Bucket;
			const float U = Smooth(Ramp(T, LiftFrom, LoadAt - 0.02f));
			Bow = FMath::Lerp(-30.f, -5.f, U);
			Lean = FMath::Lerp(-16.f, -6.f, U);
			Squat = 20.f * (1.f - U);
			Nod = FMath::Lerp(-14.f, 14.f, U);
			bCarry = true;
		}
		else if (IsAttacking() && T > 0.965f)
		{
			Hold[0] = EHold::Lever;     // back at the lever
		}
	}
	else if (Phase == EPhase::Winding || Phase == EPhase::Loosing)
	{
		Hold[0] = EHold::Lever;                 // his left hand hauls it back (it stands before his left shoulder; his right cannot reach across to it)
		Lean = Phase == EPhase::Loosing ? 9.f : FMath::Lerp(-6.f, 9.f, Pull);
		Nod = Phase == EPhase::Loosing ? 12.f : 0.f;
	}
	else if (IsAttacking())
	{
		Hold[0] = EHold::Lever;                 // ready: a hand on the lever
	}
	// ---- his place: he walks from one station to the other (in the machine's frame, so he goes with it)
	FVector To = C.Stand[Station] - C.At;
	To.Z = 0.f;
	const float Off = float(To.Size());
	const float Step = 240.f * Dt;
	const bool bWalking = Off > 1.f && !bDead;
	if (bWalking)
	{
		C.At = Off <= Step ? C.Stand[Station] : C.At + To / Off * Step;
	}
	const float WantYaw = bWalking && Off > 14.f ? float(FMath::RadiansToDegrees(FMath::Atan2(To.Y, To.X))) : 0.f;
	C.Yaw = FMath::FixedTurn(C.Yaw, WantYaw, 540.f * Dt);
	const FTransform Fig = Unit->RigWorld(AVLKing::RigFigure);
	FVector RootAt = Fig.TransformPosition(C.At);
	FQuat RootQ = Fig.GetRotation() * FRotator(0.f, C.Yaw, 0.f).Quaternion();
	if (bDead)
	{
		// he falls as a man does (AVLKing::TickDeath), and goes into the ground with the wreck
		const float Fall = Smooth(DeadFor / 0.55f);
		RootQ = RootQ * FRotator(0.f, 0.f, -84.f * Fall).Quaternion();
		RootAt.Z += 16.f * Fall;
	}
	else
	{
		// his feet on the ground he stands on, not the machine's (a slope, a step)
		C.GroundIn -= Dt;
		if (C.GroundIn <= 0.f || !C.bHasGround)
		{
			C.GroundIn = (bRolling || bWalking) ? 0.04f : 0.5f;
			FHitResult Hit;
			FCollisionQueryParams Query(SCENE_QUERY_STAT(CatapultCrew), false, Unit);
			C.GroundWant = float(RootAt.Z);
			if (World->LineTraceSingleByObjectType(Hit, RootAt + FVector(0.f, 0.f, 90.f), RootAt - FVector(0.f, 0.f, 160.f), FCollisionObjectQueryParams(ECC_WorldStatic), Query))
			{
				C.GroundWant = float(Hit.ImpactPoint.Z);
			}
			if (!C.bHasGround)
			{
				C.GroundZ = C.GroundWant;
				C.bHasGround = true;
			}
		}
		C.GroundZ = FMath::FInterpTo(C.GroundZ, C.GroundWant, Dt, 16.f);
		// (a step or a slab's edge under him, not a slope: the machine itself stands level on a slope, its wheels'
		// plane the capsule's, and he keeps to that plane with it, or his hands would leave what they hold)
		RootAt.Z = FMath::Clamp(C.GroundZ, float(RootAt.Z) - 10.f, float(RootAt.Z) + 10.f);
	}
	Unit->RigSetWorldLocRot(C.Root, RootAt, RootQ);
	// ---- his walk: the feet's phase from the ground his own feet cover
	if (C.bHasLast && Dt > 0.f)
	{
		const float Moved = float(FVector::Dist2D(RootAt, C.LastWorld));
		if (Moved < 200.f)
		{
			C.Stride = FMath::Fmod(C.Stride + Moved / 150.f * 2.f * PI, 2.f * PI);
			C.Pace = FMath::FInterpTo(C.Pace, Moved / Dt, Dt, 10.f);
		}
	}
	C.LastWorld = RootAt;
	C.bHasLast = true;
	const float Gait = bDead ? 0.f : FMath::Clamp(C.Pace / 170.f, 0.f, 1.f);
	const float Swing = FMath::Sin(C.Stride);
	const float Drop = (C.Thigh + C.Shank) * (1.f - FMath::Cos(FMath::DegreesToRadians(Squat))) + Gait * 1.5f * FMath::Abs(Swing);
	for (int32 i = 0; i < 2; ++i)
	{
		const float S = i == 0 ? Swing : -Swing;
		const float Thigh = Squat + 30.f * Gait * S;
		const float Knee = -(2.f * Squat + Gait * (6.f + 30.f * FMath::Max(0.f, -S)));
		Unit->RigSetWorldLocRot(C.Leg[i], RootAt + RootQ.RotateVector(C.LegRest[i] - FVector(0.f, 0.f, Drop)), RootQ * FRotator(Thigh, 0.f, 0.f).Quaternion());
		Unit->RigSetRelRot(C.Shin[i], FRotator(Knee, 0.f, 0.f).Quaternion());
	}
	Unit->RigSetWorldLocRot(C.Body, RootAt + RootQ.RotateVector(C.BodyRest - FVector(0.f, 0.f, Drop)), RootQ * FRotator(Bow, 0.f, 0.f).Quaternion());
	Unit->RigSetRelRot(C.Chest, FRotator(Lean, 0.f, 0.f).Quaternion());
	Unit->RigSetRelRot(C.Head, FRotator(Nod - Bow * 0.5f - Lean * 0.5f, 0.f, 0.f).Quaternion());
	Unit->RigSetRelRot(C.HandR, FQuat::Identity);
	// ---- his hands: each goes to what it holds and stays on it
	const FQuat FigQ = Fig.GetRotation();
	FVector HandAt[2];
	for (int32 i = 0; i < 2; ++i)
	{
		const float Side = i == 0 ? -1.f : 1.f;
		const FVector RestAt = RootAt + RootQ.RotateVector(C.HandRest[i] + FVector(7.f + 13.f * Gait * -Side * Swing, -Side * 2.f, 2.f - Drop));
		if (!C.bHandSet)
		{
			C.HandNow[i] = Fig.InverseTransformPosition(RestAt);
			C.HandFrom[i] = C.HandNow[i];
			C.HandBlend[i] = 1.f;
		}
		if (Hold[i] != C.Hold[i])
		{
			C.Hold[i] = Hold[i];
			C.HandFrom[i] = C.HandNow[i];
			C.HandBlend[i] = 0.f;
		}
		FVector Goal = RestAt;
		float Rate = 5.f;
		switch (bDead ? EHold::Rest : Hold[i])
		{
		case EHold::Crank:
			Goal = Unit->RigWorldLoc(CrankGripNode) + FigQ.RotateVector(FVector(0.f, Side * 7.f, 0.f));
			break;
		case EHold::Lever:
			Goal = Unit->RigWorldLoc(LeverGripNode);
			break;
		case EHold::Push:
			Goal = Unit->RigWorldLoc(PushNode[i]);
			break;
		case EHold::Crate:
			Goal = Unit->RigWorldLoc(CrateNode) + FigQ.RotateVector(FVector(0.f, Side * 17.f, 0.f));
			Rate = 3.2f;
			break;
		case EHold::Bucket:
			Goal = Unit->RigWorldLoc(BucketNode) + FigQ.RotateVector(FVector(-4.f, Side * 17.f, 0.f));
			Rate = 1.25f;
			break;
		default:
			break;
		}
		C.HandBlend[i] = FMath::Min(1.f, C.HandBlend[i] + Dt * Rate);
		HandAt[i] = FMath::Lerp(Fig.TransformPosition(C.HandFrom[i]), Goal, Smooth(C.HandBlend[i]));
		C.HandNow[i] = Fig.InverseTransformPosition(HandAt[i]);
		const float Gap = ReachHand(Unit, i, HandAt[i], RootQ.RotateVector(FVector(-0.35f, Side * 0.55f, -1.f)));
		if (Hold[i] != EHold::Rest && C.HandBlend[i] >= 1.f && !bDead && Gap > WorstGrip)
		{
			WorstGrip = Gap;
			WorstHold = int32(Hold[i]) * 2 + i;
		}
	}
	C.bHandSet = true;
	// the shot he carries, between his fists
	if (bCarry && !bDead)
	{
		Unit->RigSetRelScale(ShotNode, FVector::OneVector);
		Unit->RigSetWorldLocRot(ShotNode, (HandAt[0] + HandAt[1]) * 0.5f + FVector(0.f, 0.f, 5.f), FigQ);
	}
	else
	{
		Unit->RigSetRelScale(ShotNode, FVector(0.001f));
	}
}

void UVLCatapultCombat::BreakUp(AVLKing* Unit)
{
	bBroken = true;
	if (UVLSiege* Siege = UVLSiege::Get(this))
	{
		Siege->SnuffFire(Fire);
	}
	bLit = false;
	const FVector At = Unit->GetFeet();
	const FQuat Q = Unit->GetActorQuat();
	UVLDestruction* Wreck = UVLDestruction::Get(this);
	// its loose parts are thrown off as rigid bodies, as a building's sections are (the same pool and budget); a part
	// over the budget stays on the wreck and goes into the ground with it
	auto Throw = [&](int32 Node, const FVector& Out, float Speed, float Up)
	{
		UStaticMeshComponent* Mesh = Node >= 0 ? Unit->RigMesh(Node) : nullptr;
		if (!Wreck || !Mesh || !Mesh->GetStaticMesh())
		{
			return;
		}
		const FTransform World = FTransform(Unit->RigMeshRot(Node)) * Unit->RigWorld(Node);
		const FVector Way = Q.RotateVector(Out).GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector);
		const FVector Spin = FVector::CrossProduct(FVector::UpVector, Way) * FMath::FRandRange(90.f, 220.f) + FMath::VRand() * 40.f;
		if (Wreck->ThrowPart(Mesh, World, Way * Speed * FMath::FRandRange(0.8f, 1.2f) + FVector(0.f, 0.f, Up), Spin))
		{
			Unit->RigSetRelScale(Node, FVector(0.001f));
		}
	};
	Throw(ArmNode, FVector(-1.f, 0.25f, 0.f), 230.f, 420.f);
	Throw(WheelNode[0], FVector(0.5f, -1.f, 0.f), 330.f, 180.f);
	Throw(WheelNode[3], FVector(-0.5f, 1.f, 0.f), 300.f, 160.f);
	Throw(CrankNode, FVector(-0.4f, 1.f, 0.f), 260.f, 300.f);
	Throw(PennantNode, FVector(0.3f, -1.f, 0.f), 150.f, 260.f);
	Unit->RigSetRelScale(RopeNode, FVector(0.001f));
	Unit->RigSetRelScale(StoneNode, FVector(0.001f));
	Unit->RigSetRelScale(EmbersNode, FVector(0.001f));
	if (UVLFX* Fx = UVLFX::Get(this))
	{
		const FLinearColor Timber(0.30f, 0.18f, 0.09f), Dark(0.16f, 0.10f, 0.06f);
		Fx->Burst(EVLFx::ImpactWood, At + FVector(0.f, 0.f, 150.f), FRotator::ZeroRotator, 1.5f);
		Fx->BurstTinted(EVLFx::DebrisBurst, At + FVector(0.f, 0.f, 90.f), FRotator::ZeroRotator, Timber, Dark);
		Fx->Burst(EVLFx::DustBurst, At + FVector(0.f, 0.f, 40.f));
	}
	if (UVLBattle* Battle = UVLBattle::Get(this))
	{
		Battle->PlayAt(TEXT("S_BuildingHit"), At, 0.8f, 8000.f, 0.1f);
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
		// (the owner's sound, 2026-12-09) the arm comes down onto its latch: a click, in each game of a match (the copy's
		// clocks run as the host's)
		if (const float Latch = WindTo * ReloadSeconds(); PhaseTime - DeltaTime < Latch && PhaseTime >= Latch)
		{
			UVLSoundscape::PlayCatapultLoad(this, Unit->GetActorLocation(), false);
		}
		if (Creak <= 0.f && PhaseTime < ReloadSeconds() * 0.8f && Battle)
		{
			Creak = 1.7f;
			Battle->PlayAt(TEXT("S_Woodwork"), Unit->GetActorLocation(), 0.3f, 3500.f, 0.3f);
		}
		if (PhaseTime >= ReloadSeconds())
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
	else if (bGround && (GroundOn.IsStale() || (GroundOn.IsValid() && Battle && !Battle->IsAlive(GroundOn.Get()))))
	{
		Stop();                     // attack ground on a building that has fallen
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

// ------------------------------------------------------------------------------------------------ the catapult tower's engine

AVLTowerEngine::AVLTowerEngine(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bAmbient = true;                    // (set before it is spawned: the battle's registry leaves it out)
	bReplicates = false;                // (each game of a multiplayer match has its own, run from the tower's replicated words)
	bTowerGuard = true;                 // (a tower's own: no outline through walls, no diamond, never anybody's to order)
	DisplayName = TEXT("Tower Catapult");
	UnitKind = TEXT("Catapult");        // (the catapult's kind: its combat component, its break-up, no jump; its figure is the tower's own rig)
}

FVector AVLTowerEngine::DeckPoint(const AActor* InTower)
{
	return InTower ? InTower->GetActorLocation() + FVector(0.f, 0.f, VLRules::CatTowerDeck * float(InTower->GetActorScale3D().Z)) : FVector::ZeroVector;
}

AVLTowerEngine* AVLTowerEngine::Spawn(UWorld* World, AActor* InTower, int32 InTeam)
{
	const TSoftObjectPtr<UVLCharacterData> Data = AVLTroop::DataFor(TEXT("CatapultTower"));
	const UVLCharacterData* Loaded = World && InTower ? Data.LoadSynchronous() : nullptr;
	if (!Loaded)
	{
		static bool bWarned = false;
		if (!bWarned)
		{
			bWarned = true;
			UE_LOG(LogSovereignRealms, Warning, TEXT("CATAPULT TOWER: no character data for its engine (%s; Tools/ue/import_catapult_tower.py)"), *Data.ToString());
		}
		return nullptr;
	}
	// facing out of the tower's front, its feet on the deck
	FRotator Face = InTower->GetActorRotation();
	if (const UVLBattle* Battle = UVLBattle::Get(World))
	{
		FVector Door, Rally, Front;
		Battle->FrontOf(InTower, Door, Rally, Front);
		Face = Front.Rotation();
	}
	const FTransform T(FRotator(0.f, Face.Yaw, 0.f), DeckPoint(InTower) + FVector(0.f, 0.f, Loaded->Height * 0.5f + 4.f));
	AVLTowerEngine* E = World->SpawnActorDeferred<AVLTowerEngine>(AVLTowerEngine::StaticClass(), T, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!E)
	{
		return nullptr;
	}
	E->SetCharacterData(Data);
	E->SetKind(TEXT("Catapult"));
	E->Team = InTeam;
	E->Tower = InTower;
	E->FinishSpawning(T);
	E->SetActorLocation(E->GetActorLocation() + (DeckPoint(InTower) - E->GetFeet()));      // (its feet on the boards, whatever its capsule)
	return E;
}

void AVLTowerEngine::BeginPlay()
{
	Super::BeginPlay();                 // (AVLTroop: the catapult's combat component)
	// it stands where it is put: nothing walks it, pushes it or lets it fall; nothing is traced or struck through it
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();
	GetCharacterMovement()->SetComponentTickEnabled(false);
	// (the catapult's own component, made by AVLTroop for its kind, poses another rig: asleep here)
	if (UVLCatapultCombat* Old = UVLCatapultCombat::For(this, false))
	{
		Old->SetComponentTickEnabled(false);
	}
	UVLTowerCatapult* Engine = NewObject<UVLTowerCatapult>(this, TEXT("TowerCatapult"));
	Engine->Tower = Tower;
	Engine->RegisterComponent();
	Engine->AddTickPrerequisiteActor(this);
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
	Fires.Reset();
	Afters.Reset();
	Blasts.Reset();
	Engines.Reset();
	Shards.Reset();
	Flashes.Reset();
	FreeShards.Reset();
	FreeFlashes.Reset();
	Holder = nullptr;
	Dust = nullptr;
	WarmFluidComp.Reset();
	bWarmedFluidBlast = false;
	Super::Deinitialize();
}

void UVLSiege::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	// Preload catapult FX & fragment meshes asynchronously at match start so the first shot/impact never stalls FlushAsyncLoading.
	static const TCHAR* FxNames[FxCount] = { TEXT("NS_Cat_FluidFire"), TEXT("NS_Cat_FluidBlast"), TEXT("NS_Cat_Flame"), TEXT("NS_Cat_Blast"), TEXT("NS_Cat_Trail"), TEXT("NS_Cat_Sparks"),
		TEXT("NS_Cat_Shatter"), TEXT("NS_Cat_ShatterSmall") };
	for (int32 i = 0; i < FxCount; ++i)
	{
		const FString Pkg = FString::Printf(TEXT("/Game/FX/catapult/%s"), FxNames[i]);
		if (FPackageName::DoesPackageExist(Pkg))
		{
			const FString Name(FxNames[i]);
			LoadPackageAsync(Pkg, FLoadPackageAsyncDelegate::CreateWeakLambda(this, [this, i, Name](const FName&, UPackage* Loaded, EAsyncLoadingResult::Type Result)
			{
				if (Result == EAsyncLoadingResult::Succeeded && Loaded && !FxSystems[i])
				{
					FxSystems[i] = FindObject<UNiagaraSystem>(Loaded, *Name);
					if (FxSystems[i])
					{
						bFxLooked[i] = true;
						// Warm NS_Cat_FluidBlast (Niagara Fluids 3D grid) once out of sight at match start so its
						// first-spawn simulation compilation (~140 ms) never stalls mid-battle on the first impact.
						if (i == FxFluidBlast && !bWarmedFluidBlast && CVarFluids.GetValueOnGameThread() > 0)
						{
							if (UWorld* World = GetWorld(); World && World->HasBegunPlay())
							{
								bWarmedFluidBlast = true;
								if (UNiagaraComponent* Warm = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, FxSystems[i], FVector(0.f, 0.f, -60000.f), FRotator::ZeroRotator, FVector(0.1f), true, true, ENCPoolMethod::None))
								{
									Warm->SetCastShadow(false);
									Warm->SetVisibility(false, true);
									WarmFluidComp = Warm;
									WarmFluidLeft = 0.2f;
								}
							}
						}
					}
				}
			}));
		}
	}
	for (int32 k = 1; k <= 5; ++k)
	{
		const FString Pkg = FString::Printf(TEXT("/Game/Units/CatapultTower/SM_CatTower_Frag%d"), k);
		if (FPackageName::DoesPackageExist(Pkg))
		{
			const FString Name = FString::Printf(TEXT("SM_CatTower_Frag%d"), k);
			LoadPackageAsync(Pkg, FLoadPackageAsyncDelegate::CreateWeakLambda(this, [this, Name](const FName&, UPackage* Loaded, EAsyncLoadingResult::Type Result)
			{
				if (Result == EAsyncLoadingResult::Succeeded && Loaded)
				{
					if (UStaticMesh* M = FindObject<UStaticMesh>(Loaded, *Name))
					{
						ShardMeshes.AddUnique(M);
						if (ShardMeshes.Num() >= 5) { bShardsLooked = true; }
					}
				}
			}));
		}
	}
	for (const TCHAR* MeshPkg : { TEXT("/Game/Units/Catapult/SM_Catapult_Fireball"), TEXT("/Game/Units/CatapultTower/SM_CatTower_Boulder") })
	{
		if (FPackageName::DoesPackageExist(MeshPkg))
		{
			const FString Name = FPackageName::GetShortName(MeshPkg);
			const bool bBoulder = Name.Contains(TEXT("Boulder"));
			LoadPackageAsync(MeshPkg, FLoadPackageAsyncDelegate::CreateWeakLambda(this, [this, Name, bBoulder](const FName&, UPackage* Loaded, EAsyncLoadingResult::Type Result)
			{
				if (Result == EAsyncLoadingResult::Succeeded && Loaded)
				{
					if (UStaticMesh* M = FindObject<UStaticMesh>(Loaded, *Name))
					{
						if (bBoulder) { BoulderMesh = M; }
						else if (!StoneMesh) { StoneMesh = M; bMeshLooked = true; }
					}
				}
			}));
		}
	}
}

float UVLSiege::FlightSeconds(float Distance)
{
	return 1.4f + FMath::Max(Distance, 0.f) / 2800.f;        // 12 m: 1.8 s; 50 m: 3.2 s
}

float UVLSiege::ArcHeight(float Distance)
{
	return 220.f + FMath::Max(Distance, 0.f) * 0.26f;         // 12 m: 5.3 m; 50 m: 15 m
}

// ---- the fire (VLCatapult.h, "THE FIRE")

UNiagaraSystem* UVLSiege::Fx(int32 Which)
{
	static const TCHAR* Names[FxCount] = { TEXT("NS_Cat_FluidFire"), TEXT("NS_Cat_FluidBlast"), TEXT("NS_Cat_Flame"), TEXT("NS_Cat_Blast"), TEXT("NS_Cat_Trail"), TEXT("NS_Cat_Sparks"),
		TEXT("NS_Cat_Shatter"), TEXT("NS_Cat_ShatterSmall") };
	if (Which < 0 || Which >= FxCount)
	{
		return nullptr;
	}
	if (!bFxLooked[Which])
	{
		bFxLooked[Which] = true;
		const FString Path = FString::Printf(TEXT("/Game/FX/catapult/%s.%s"), Names[Which], Names[Which]);
		FxSystems[Which] = LoadObject<UNiagaraSystem>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!FxSystems[Which])
		{
			UE_LOG(LogSovereignRealms, Warning, TEXT("no %s (Tools/fx/build_catapult_fx.py): that part of a catapult's fire is not shown"), *Path);
		}
	}
	return FxSystems[Which];
}

UNiagaraComponent* UVLSiege::Spawn(int32 Which, const FVector& At, bool bAutoDestroy, float Scale)
{
	UWorld* World = GetWorld();
	UNiagaraSystem* System = Fx(Which);
	if (!World || !System || World->GetNetMode() == NM_DedicatedServer)
	{
		return nullptr;
	}
	// (not pooled: a grid simulation given back to the pool keeps its last frame; these are few)
	return UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, System, At, FRotator::ZeroRotator, FVector(Scale), bAutoDestroy, true, ENCPoolMethod::None, true);
}

int32 UVLSiege::NumFluids() const
{
	int32 N = Blasts.Num();
	for (const FFire& F : Fires)
	{
		N += F.bFluid && F.Comp.IsValid() ? 1 : 0;
	}
	return N;
}

bool UVLSiege::FluidAllowed(const FVector& At) const
{
	const UVLFX* Lib = UVLFX::Get(this);
	return Lib && NumFluids() < CVarFluids.GetValueOnGameThread() && Lib->ViewDistance(At) <= CVarFluidDistance.GetValueOnGameThread();
}

int32 UVLSiege::LightFire(const FVector& At, float Big, bool bLite)
{
	const UVLFX* Lib = UVLFX::Get(this);
	if (!Lib || Lib->ViewDistance(At) > CVarFireDistance.GetValueOnGameThread())
	{
		return 0;
	}
	// (the second-generation maps: a brief glow at the arm as the shot is lit and thrown, in the fluid fires' light)
	if (UVLNinja* Ninja = UVLNinja::Get(this))
	{
		Ninja->Flash(At + FVector(0.f, 0.f, 60.f), 0.8f * Big, 0.7f);
	}
	FFire F;
	F.Big = Big;
	F.bFluid = !bLite && FluidAllowed(At) && Fx(FxFluidFire);
	F.Comp = F.bFluid ? Spawn(FxFluidFire, At + FVector(0.f, 0.f, CVarFireLift.GetValueOnGameThread() * CVarFireScale.GetValueOnGameThread() * Big), false, CVarFireScale.GetValueOnGameThread() * Big)
		: Spawn(FxFlame, At, false, Big);
	if (!F.Comp.IsValid() && F.bFluid)
	{
		F.bFluid = false;
		F.Comp = Spawn(FxFlame, At, false, Big);
	}
	if (!F.Comp.IsValid())
	{
		return 0;
	}
	++(F.bFluid ? FluidShown : LiteShown);
	F.Handle = NextFire++;
	Fires.Add(F);
	return F.Handle;
}

void UVLSiege::MoveFire(int32 Handle, const FVector& At, bool bShown)
{
	for (FFire& F : Fires)
	{
		if (F.Handle == Handle)
		{
			if (UNiagaraComponent* C = F.Comp.Get())
			{
				C->SetWorldLocation(F.bFluid ? At + FVector(0.f, 0.f, CVarFireLift.GetValueOnGameThread() * CVarFireScale.GetValueOnGameThread() * F.Big) : At);
				if (C->IsVisible() != bShown)
				{
					C->SetVisibility(bShown);
				}
			}
			return;
		}
	}
}

void UVLSiege::SnuffFire(int32& Handle)
{
	for (FFire& F : Fires)
	{
		if (F.Handle == Handle && F.Dying < 0.f)
		{
			F.Dying = 0.f;
			if (UNiagaraComponent* C = F.Comp.Get(); C && !F.bFluid)
			{
				C->Deactivate();        // (sprites: no new ones, those in the air live out their time. A fluid is faded: Tick)
			}
		}
	}
	Handle = 0;
}

void UVLSiege::Fireball(const FVector& At, float Big)
{
	UWorld* World = GetWorld();
	UVLFX* Lib = UVLFX::Get(this);
	if (!World || !Lib || Lib->ViewDistance(At) > CVarFireDistance.GetValueOnGameThread())
	{
		return;
	}
	const FVector Up = At + FVector(0.f, 0.f, 30.f * Big);
	// (the second-generation maps: the burst is a ball of FluidNinja's flame too, with its own light)
	if (UVLNinja* Ninja = UVLNinja::Get(this))
	{
		Ninja->Fireball(At, Big);
	}
	UNiagaraComponent* Fluid = FluidAllowed(At) ? Spawn(FxFluidBlast, Up, false, CVarBlastScale.GetValueOnGameThread() * Big) : nullptr;
	if (Fluid)
	{
		FBlastFx B;
		B.Comp = Fluid;
		Blasts.Add(B);
		++FluidShown;
		Spawn(FxSparks, Up, true, Big);
	}
	else
	{
		Spawn(FxBlast, Up, true, Big);
		++LiteShown;
	}
	// one small warm light for a moment, and a little fire left where it came down
	FAfter A;
	A.Light = Lib->AddFireLight(At + FVector(0.f, 0.f, 110.f * Big), FMath::Min(0.8f * Big, 2.5f));
	A.LightLeft = Big > 1.f ? 0.9f : 0.6f;
	int32 Burning = 0;
	for (const FAfter& O : Afters)
	{
		Burning += O.Burn.IsValid() ? 1 : 0;
	}
	const float Seconds = CVarBurn.GetValueOnGameThread();
	if (Seconds > 0.f && Burning < 6)
	{
		A.Burn = Lib->StartLoop(EVLFx::FireSmall, At + FVector(0.f, 0.f, 8.f), 0.75f * FMath::Min(Big, 1.8f));
		A.BurnLeft = Seconds * (Big > 1.f ? 1.5f : 1.f);
	}
	Afters.Add(A);
}

// ---- the shot breaks apart (VLCatapult.h, "THE SHOT BREAKS APART")

void UVLSiege::NeedHolder()
{
	UWorld* World = GetWorld();
	if (Holder || !World)
	{
		return;
	}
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

int32 UVLSiege::LightPiece(const FVector& At, float Big)
{
	FFire F;
	F.Big = Big;
	F.bFluid = false;
	F.Comp = Spawn(FxFlame, At, false, Big);
	if (!F.Comp.IsValid())
	{
		return 0;
	}
	++LiteShown;
	F.Handle = NextFire++;
	Fires.Add(F);
	return F.Handle;
}

void UVLSiege::Flash(const FVector& At, float Big)
{
	const float K = CVarFlash.GetValueOnGameThread();
	if (K <= 0.f || !Holder)
	{
		return;
	}
	// (three blows' flashes at once at most: the oldest, nearly out by then, gives up its lamp)
	if (Flashes.Num() >= 3)
	{
		if (UPointLightComponent* Old = Flashes[0].Lamp.Get())
		{
			Old->SetVisibility(false);
			FreeFlashes.Add(Old);
		}
		Flashes.RemoveAt(0);
	}
	UPointLightComponent* Lamp = nullptr;
	while (!Lamp && FreeFlashes.Num() > 0)
	{
		Lamp = FreeFlashes.Pop(EAllowShrinking::No);
	}
	if (!Lamp)
	{
		Lamp = NewObject<UPointLightComponent>(Holder);
		Lamp->SetMobility(EComponentMobility::Movable);
		Lamp->SetupAttachment(Holder->GetRootComponent());
		Lamp->SetUsingAbsoluteLocation(true);
		VLFireLampInit(Lamp, 70.f);         // (one family with the fires' lights: no shadows, candelas)
		Lamp->RegisterComponent();
	}
	// the fluid fires' hue: the golden hour's amber, which warms what it lights and does not dye it red
	const UVLDayNight* Day = UVLDayNight::Get(this);
	const float Night = Day ? Day->Night() : 0.f;
	VLFireLampLook(Lamp, true, 0.f, FLinearColor(1.f, VLDNTune(TEXT("FluidFireG"), 0.66f), VLDNTune(TEXT("FluidFireB"), 0.36f)));
	Lamp->SetAttenuationRadius(Big > 1.f ? 3200.f : 2200.f);
	Lamp->SetWorldLocation(At);
	Lamp->SetIntensity(0.f);
	Lamp->SetVisibility(true);
	FFlash F;
	F.Lamp = Lamp;
	// (a fire of size 1 is some 400 candelas at night and an eighth of it by day; a flash is three or four times that
	// at night, and by day still enough to warm sunlit ground some metres round the blow. It hangs four metres over
	// the point: nearer the ground the square of the distance burns a white patch into it)
	F.Peak = K * VLDNTune(TEXT("ShotFlash"), 1400.f) * FMath::Lerp(VLDNTune(TEXT("ShotFlashDay"), 0.55f), 1.f, Night) * (Big > 1.f ? 1.f : 0.45f);
	Flashes.Add(F);
}

void UVLSiege::Shatter(const FVector& At, const FVector& Normal, const FVector& Way, float Big)
{
	UWorld* World = GetWorld();
	const UVLFX* Lib = UVLFX::Get(this);
	if (!World || !Lib || CVarShatter.GetValueOnGameThread() == 0 || World->GetNetMode() == NM_DedicatedServer || Lib->ViewDistance(At) > CVarFireDistance.GetValueOnGameThread())
	{
		return;
	}
	NeedHolder();
	if (!Holder)
	{
		return;
	}
	const bool bBoulder = Big > 1.f;
	const FVector N = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	++Shattered;
	// ---- the fire dust: the sprites on every map, FluidNinja's dust in the fire's red with them where it runs
	Spawn(bBoulder ? FxShatter : FxShatterSmall, At + N * 30.f, true);
	if (UVLNinja* Ninja = UVLNinja::Get(this))
	{
		Ninja->FireDust(At, N, Big);
	}
	// ---- the flash
	Flash(At + N * (bBoulder ? 400.f : 300.f), Big);
	// ---- the pieces
	if (!bShardsLooked)
	{
		bShardsLooked = true;
		for (int32 k = 1; k <= 5; ++k)
		{
			const FString Path = FString::Printf(TEXT("/Game/Units/CatapultTower/SM_CatTower_Frag%d.SM_CatTower_Frag%d"), k, k);
			if (UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet))
			{
				ShardMeshes.Add(M);
			}
		}
		if (ShardMeshes.Num() == 0)
		{
			UE_LOG(LogSovereignRealms, Warning, TEXT("no /Game/Units/CatapultTower/SM_CatTower_Frag1..5 (Tools/units/catapult_tower_engine.py, then Tools/ue/import_catapult_tower.py): a shot's burst throws no pieces"));
		}
	}
	const int32 Count = FMath::Min(bBoulder ? 11 : 6, CVarShards.GetValueOnGameThread() - Shards.Num());
	if (ShardMeshes.Num() == 0 || Count <= 0)
	{
		return;
	}
	// (a catapult's shot is a third of the boulder across: its pieces are drawn a little larger than that, to be seen)
	const float Size = bBoulder ? 1.f : 0.42f, Throw = bBoulder ? 1.f : 0.7f;
	const FVector On(Way.X, Way.Y, 0.f);
	const FVector Fwd = On.GetSafeNormal(1.f, FVector::ZeroVector);
	const float Turn0 = FMath::FRandRange(0.f, 2.f * PI);
	const float Seconds = FMath::Max(CVarShardSeconds.GetValueOnGameThread(), 0.8f);
	for (int32 k = 0; k < Count; ++k)
	{
		UStaticMesh* Asset = ShardMeshes[k % ShardMeshes.Num()];
		UStaticMeshComponent* Mesh = nullptr;
		while (!Mesh && FreeShards.Num() > 0)
		{
			Mesh = FreeShards.Pop(EAllowShrinking::No);
		}
		if (!Mesh)
		{
			Mesh = NewObject<UStaticMeshComponent>(Holder);
			Mesh->SetMobility(EComponentMobility::Movable);
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->bAffectDistanceFieldLighting = false;
			Mesh->bAffectDynamicIndirectLighting = false;
			Mesh->SetupAttachment(Holder->GetRootComponent());
			Mesh->SetUsingAbsoluteLocation(true);
			Mesh->SetUsingAbsoluteRotation(true);
			Mesh->SetUsingAbsoluteScale(true);
			Mesh->RegisterComponent();
		}
		Mesh->SetStaticMesh(Asset);
		Mesh->SetCastShadow(k < 4);         // (the big ones: a shadow under a piece is what puts it on the ground)
		FShard S;
		S.Mesh = Mesh;
		S.Scale = Size * FMath::FRandRange(1.f, 1.35f);
		S.Radius = FMath::Max(float(Asset->GetBounds().SphereRadius) * S.Scale * 0.5f, 4.f);
		// thrown out all round, each its own share of up: most of them low and wide, a few high; and on with the shot
		const float A = Turn0 + (float(k) + FMath::FRandRange(0.f, 0.8f)) * 2.f * PI / float(Count);
		const float Lift = FMath::Square(FMath::FRand());
		const FVector Side(FMath::Cos(A), FMath::Sin(A), 0.f);
		const FVector Dir = (Side * (1.f - 0.6f * Lift) + N * (0.45f + 1.1f * Lift)).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
		S.Velocity = (Dir * FMath::FRandRange(420.f, 980.f) + Fwd * FMath::FRandRange(140.f, 460.f)) * Throw;
		S.At = At + N * (S.Radius + 12.f) + Side * (20.f * Size);
		S.Turn = FQuat(FMath::VRand(), FMath::FRandRange(0.f, 2.f * PI));
		S.SpinAxis = FVector::CrossProduct(FVector::UpVector, Side).GetSafeNormal(UE_SMALL_NUMBER, FVector::RightVector);
		S.SpinRate = FMath::FRandRange(260.f, 640.f);
		S.Life = Seconds * FMath::FRandRange(0.8f, 1.2f);
		if (k < (bBoulder ? 3 : 1))
		{
			S.Flame = LightPiece(S.At, bBoulder ? 0.9f : 0.5f);
		}
		Mesh->SetWorldTransform(FTransform(S.Turn, S.At, FVector(S.Scale)));
		Mesh->SetVisibility(true);
		Shards.Add(S);
		++ShardsThrown;
	}
}

void UVLSiege::LandSeen(const FVector& At, float Big, const FVector& Way)
{
	ShotWay = Way;
	Land(At, nullptr, UVLBattle::Neutral, 0.f, 1.f, false, nullptr, true, Big);
	ShotWay = FVector::ZeroVector;
}

void UVLSiege::TickShards(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	// ---- the flashes: up in a twentieth of a second, down in half a second
	for (int32 i = Flashes.Num() - 1; i >= 0; --i)
	{
		FFlash& F = Flashes[i];
		F.Age += DeltaSeconds;
		UPointLightComponent* Lamp = F.Lamp.Get();
		const float Rise = 0.045f, Fall = 0.16f;
		if (!Lamp || F.Age > 0.8f)
		{
			if (Lamp)
			{
				Lamp->SetVisibility(false);
				FreeFlashes.Add(Lamp);
			}
			Flashes.RemoveAt(i);
			continue;
		}
		Lamp->SetIntensity(F.Peak * (F.Age < Rise ? F.Age / Rise : FMath::Exp(-(F.Age - Rise) / Fall)));
	}
	if (Shards.Num() == 0 || !World)
	{
		return;
	}
	const UVLGrid* Grid = UVLGrid::Get(this);
	UVLNinja* Ninja = UVLNinja::Get(this);
	Ninja = Ninja && Ninja->IsOn() ? Ninja : nullptr;
	const float Gravity = 1500.f, Fade = 0.7f;
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(VLShard), false);
	for (int32 i = Shards.Num() - 1; i >= 0; --i)
	{
		FShard& S = Shards[i];
		S.Age += DeltaSeconds;
		UStaticMeshComponent* Mesh = S.Mesh.Get();
		if (!Mesh || S.Age >= S.Life)
		{
			SnuffFire(S.Flame);
			if (Mesh)
			{
				Mesh->SetVisibility(false);
				FreeShards.Add(Mesh);
			}
			Shards.RemoveAtSwap(i);
			continue;
		}
		if (!S.bRest)
		{
			S.Velocity.Z -= Gravity * Dt;
			const FVector Step = S.Velocity * Dt;
			const FVector Along = Step.GetSafeNormal(UE_SMALL_NUMBER, FVector::DownVector);
			FHitResult Hit;
			if (World->LineTraceSingleByChannel(Hit, S.At, S.At + Step + Along * S.Radius, ECC_Visibility, Query) && Hit.bBlockingHit && !Hit.bStartPenetrating)
			{
				// it strikes: a third of its speed back off the surface, half of what it had along it, its spin the roll
				const FVector Nrm = Hit.ImpactNormal;
				const float Into = float(FVector::DotProduct(S.Velocity, Nrm));
				S.At = Hit.ImpactPoint + Nrm * S.Radius;
				if (Into < 0.f)
				{
					const FVector Slide = S.Velocity - Nrm * Into;
					S.Velocity = Slide * 0.5f - Nrm * (Into * 0.3f);
					S.SpinAxis = FVector::CrossProduct(Nrm, Slide).GetSafeNormal(UE_SMALL_NUMBER, S.SpinAxis);
					S.SpinRate = FMath::Min(S.SpinRate * 0.6f, float(Slide.Size()) / FMath::Max(S.Radius, 4.f) * 57.3f);
					++S.Bounces;
					if (S.Bounces >= 3 || (Nrm.Z > 0.5f && S.Velocity.SizeSquared() < FMath::Square(150.f)))
					{
						S.bRest = true;
						S.Velocity = FVector::ZeroVector;
					}
				}
			}
			else
			{
				S.At += Step;
			}
			S.Turn = (FQuat(S.SpinAxis, FMath::DegreesToRadians(S.SpinRate * Dt)) * S.Turn).GetNormalized();
			// (into the water: it is out, and gone under)
			if (Grid && Grid->WaterLevelAt(S.At) > float(S.At.Z) + S.Radius)
			{
				S.Life = FMath::Min(S.Life, S.Age + 0.05f);
			}
		}
		// it burns away over its last moments
		const float Left = FMath::Clamp((S.Life - S.Age) / Fade, 0.f, 1.f);
		Mesh->SetWorldTransform(FTransform(S.Turn, S.At - FVector(0.f, 0.f, S.Radius * 0.6f * (1.f - Left)), FVector(S.Scale * FMath::Sqrt(Left))));
		if (S.Flame != 0)
		{
			if (Left < 1.f)
			{
				SnuffFire(S.Flame);
			}
			else
			{
				MoveFire(S.Flame, S.At + FVector(0.f, 0.f, S.Radius * 0.5f), true);
			}
		}
		// (the second-generation maps: fire streams off each piece into the fireball's blaze, while it is inside it)
		if (Ninja && Left >= 1.f && S.Age < 1.6f)
		{
			Ninja->Point(S.At, S.Velocity * -0.1f + FVector(0.f, 0.f, 110.f), GetDefault<UVLNinjaSettings>()->FlamePointSize * 0.8f);
		}
	}
}

void UVLSiege::Launch(AVLKing* By, const FVector& From, const FVector& To, bool bReal, int32 Fire, bool bForce)
{
	const VLRules::FTroop& Rules = VLRules::Troop(EVLUnitKind::Catapult);
	LaunchFor(nullptr, By ? By->Team : UVLBattle::Neutral, By, From, To, bReal, Fire, Rules.Damage, Rules.BuildingScale, 1.f, bForce);
}

void UVLSiege::LaunchFor(AActor* Credit, int32 Team, AVLKing* By, const FVector& From, const FVector& To, bool bReal, int32 Fire, float Damage, float BuildingScale, float Big, bool bForce)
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
		StoneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Units/Catapult/SM_Catapult_Fireball.SM_Catapult_Fireball"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!StoneMesh)
		{
			StoneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Voxel/Meshes/SM_CatapultStone.SM_CatapultStone"), nullptr, LOAD_NoWarn | LOAD_Quiet);       // (the stone of before the redesign)
		}
		if (!StoneMesh)
		{
			UE_LOG(LogSovereignRealms, Warning, TEXT("no SM_Catapult_Fireball (Tools/units/catapult_art.py, then Tools/ue/import_catapult.py): the shots fly unseen"));
		}
	}
	FShot S;
	S.From = From;
	S.To = To;
	const float Dist = float(FVector::Dist2D(From, To));
	S.Flight = FlightSeconds(Dist);
	S.Apex = ArcHeight(Dist);
	// (a tower's shot: the blows are the tower's, not its engine's, which is nobody's unit; its own side is spared)
	S.By = Credit ? nullptr : By;
	S.Credit = Credit;
	S.bSpareFriends = Credit != nullptr;
	S.Big = FMath::Max(Big, 0.1f);
	S.bForce = bForce;
	S.Team = Team;
	S.Damage = Damage;
	S.BuildingScale = BuildingScale;
	S.bReal = bReal;
	S.SpinAxis = FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-0.3f, 0.3f)).GetSafeNormal(UE_SMALL_NUMBER, FVector::RightVector);
	S.SpinRate = FMath::FRandRange(160.f, 320.f);
	if (Big > 1.f && !BoulderMesh)
	{
		BoulderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Units/CatapultTower/SM_CatTower_Boulder.SM_CatTower_Boulder"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	UStaticMesh* ShotMesh = Big > 1.f && BoulderMesh ? BoulderMesh.Get() : StoneMesh.Get();
	if (Holder && ShotMesh)
	{
		UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Holder);
		Mesh->SetStaticMesh(ShotMesh);
		if (Big > 1.f && !BoulderMesh)
		{
			Mesh->SetWorldScale3D(FVector(Big));        // (the boulder's mesh is missing: the catapult's shot, bigger)
		}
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
	// its flame (the bucket's, or one of its own) and the thin trail it leaves
	S.Fire = Fire != 0 ? Fire : LightFire(From, S.Big);
	if (const UVLFX* Lib = UVLFX::Get(this); Lib && Lib->ViewDistance(From) <= CVarFireDistance.GetValueOnGameThread())
	{
		S.Trail = Spawn(FxTrail, From, true, S.Big);
	}
	Shots.Add(S);
}

void UVLSiege::TendEngines()
{
	UWorld* World = GetWorld();
	UVLBattle* Battle = UVLBattle::Get(this);
	if (!World || !Battle)
	{
		return;
	}
	for (auto It = Engines.CreateIterator(); It; ++It)
	{
		// (a tower gone or fallen: its engine sees that itself and breaks up, UVLCatapultCombat::TickTower; here it is only forgotten)
		const FVLBuildingState* B = It.Key().IsValid() ? Battle->FindBuilding(It.Key().Get()) : nullptr;
		if (!B || !B->IsAlive() || !It.Value().IsValid() || It.Value()->IsDead())
		{
			if (AVLKing* Left = It.Value().Get(); Left && !It.Key().IsValid())
			{
				Left->Destroy();        // (the tower's actor itself is gone: a level torn down)
			}
			It.RemoveCurrent();
		}
	}
	for (const FVLBuildingState& B : Battle->GetBuildings())
	{
		AActor* A = B.Actor.Get();
		if (B.Kind != EVLBuilding::CatapultTower || !A || !B.IsAlive() || B.IsSite() || Engines.Contains(A))
		{
			continue;
		}
		if (AVLTowerEngine* E = AVLTowerEngine::Spawn(World, A, B.Team))
		{
			Engines.Add(A, E);
			UE_LOG(LogSovereignRealms, Log, TEXT("CATAPULT TOWER %s (team %d): its engine stands on the deck at %s"), *B.Name, B.Team, *E->GetFeet().ToCompactString());
		}
	}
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

float UVLSiege::Land(const FVector& At, AVLKing* By, int32 Team, float Damage, float BuildingScale, bool bReal, AActor* Credit, bool bSpareFriends, float Big, bool bForce)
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
		// (the tower's boulder: a wider blast)
		const float Splash = Big > 1.f ? VLRules::CatTowerSplash : VLRules::CatapultSplash, Core = Big > 1.f ? VLRules::CatTowerCore : VLRules::CatapultCore;
		const float Reach = Big > 1.f ? VLRules::CatTowerBuildingReach : VLRules::CatapultBuildingReach;
		const float Friendly = bSpareFriends ? 0.f : FMath::Clamp(CVarFriendlyFire.GetValueOnGameThread(), 0.f, 1.f);
		AActor* Striker = By ? static_cast<AActor*>(By) : Credit;       // (a tower's shot: the tower, as its arrows would be)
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
				B.Damage += Battle->Damage(U, Damage * Share, Striker, Team);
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
			if (A && S.IsAlive() && S.Team >= 0 && (S.Team != Team || bForce) && Battle->DistanceTo(A, At) <= Reach)      // (attack ground: its own side's too)
			{
				Struck.Add(A);
			}
		}
		for (AActor* A : Struck)
		{
			const bool bOwner = By && By->IsSiege();
			const float Amount = bOwner ? Damage : Damage * BuildingScale / FMath::Max(VLRules::Troop(EVLUnitKind::Archer).BuildingScale, 0.01f);
			B.Damage += Battle->TeamOf(A) == Team ? Battle->DamageOwnAt(A, Amount, bOwner ? static_cast<AActor*>(By) : Credit, Team, At)
				: Battle->DamageAt(A, Amount, bOwner ? static_cast<AActor*>(By) : Credit, Team, At);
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
	else if (bForce ? Battle->AnyBuildingAt(At, VLRules::CatapultBuildingReach) : Battle->BuildingAt(At, Team, VLRules::CatapultBuildingReach))
	{
		bOnBuilding = true;         // (the joining game: only for the sound)
	}
	Blast = B;
	// the blast, seen and heard
	// (the earth's own grey dust: less of it, and no wider than it was, under a shot that breaks apart: that one's dust is the fire's)
	const bool bShatters = CVarShatter.GetValueOnGameThread() != 0;
	Puff(At, FMath::RoundToInt((bShatters ? 8.f : 26.f) * FMath::Min(Big, 2.f)), (bShatters ? 1.f : 1.5f) * FMath::Min(Big, 2.2f));
	const FVector Seen = UVLDestruction::StoneHit(this, bOnBuilding ? (bForce ? Battle->AnyBuildingAt(At, VLRules::CatapultBuildingReach) : Battle->BuildingAt(At, Team, VLRules::CatapultBuildingReach)) : nullptr, At);       // masonry and dust off the building, clods off the ground (VLDestruction.*)
	Fireball(bOnBuilding ? Seen : At, Big);          // the burning shot bursts: a ball of fire and its smoke (on a building: on its roof or wall top)
	Shatter(bOnBuilding ? Seen : At, FVector::UpVector, ShotWay, Big);       // ... and breaks apart: its burning pieces, the red fire dust, the flash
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
	if (UNiagaraComponent* Warm = WarmFluidComp.Get())
	{
		WarmFluidLeft -= DeltaSeconds;
		if (WarmFluidLeft <= 0.f)
		{
			Warm->DeactivateImmediate();
			if (IsValid(Warm))
			{
				Warm->DestroyComponent();
			}
			WarmFluidComp.Reset();
		}
	}
	EngineClock -= DeltaSeconds;
	if (EngineClock <= 0.f)
	{
		EngineClock = 0.5f;
		TendEngines();
	}
	for (int32 i = Shots.Num() - 1; i >= 0; --i)
	{
		FShot& S = Shots[i];
		S.Time += DeltaSeconds;
		const float T = FMath::Clamp(S.Time / FMath::Max(S.Flight, 0.05f), 0.f, 1.f);
		const FVector P = FMath::Lerp(S.From, S.To, T) + FVector(0.f, 0.f, S.Apex * 4.f * T * (1.f - T));
		bool bSeen = true;
		if (UStaticMeshComponent* Mesh = S.Mesh.Get())
		{
			Mesh->SetWorldLocationAndRotation(P, FQuat(S.SpinAxis, FMath::DegreesToRadians(S.SpinRate * S.Time)));
			if (T > 0.5f && !Mesh->IsVisible())
			{
				Mesh->SetVisibility(true);
			}
			bSeen = Mesh->IsVisible();
		}
		MoveFire(S.Fire, P, bSeen);
		// (the second-generation maps: the burning shot leaves a trail of FluidNinja's flame)
		if (UVLNinja* Ninja = (bSeen && S.Fire != 0) ? UVLNinja::Get(this) : nullptr; Ninja && Ninja->IsOn())
		{
			const FVector Way = (S.To - S.From) / FMath::Max(S.Flight, 0.05f) + FVector(0.f, 0.f, S.Apex * 4.f * (1.f - 2.f * T) / FMath::Max(S.Flight, 0.05f));
			Ninja->Trail(S.Mesh.IsValid() ? S.Mesh->GetUniqueID() : uint32(i + 1), P, Way);
		}
		if (UNiagaraComponent* Trail = S.Trail.Get())
		{
			Trail->SetWorldLocation(P);
			if (Trail->IsVisible() != bSeen)
			{
				Trail->SetVisibility(bSeen);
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
			int32 Flame = Done.Fire;
			SnuffFire(Flame);
			if (UNiagaraComponent* Trail = Done.Trail.Get())
			{
				Trail->Deactivate();        // (it destroys itself once its last puff is gone)
			}
			// (the way it comes down: its pieces fly on with it, UVLSiege::Shatter)
			ShotWay = ((Done.To - Done.From) - FVector(0.f, 0.f, Done.Apex * 4.f)) / FMath::Max(Done.Flight, 0.05f);
			Land(Done.To, Done.By.Get(), Done.Team, Done.Damage, Done.BuildingScale, Done.bReal, Done.Credit.Get(), Done.bSpareFriends, Done.Big, Done.bForce);
		}
	}
	ShotWay = FVector::ZeroVector;
	TickShards(DeltaSeconds);
	if (Dust && World->GetTimeSeconds() < DustUntil)
	{
		Dust->Advance(DeltaSeconds);
	}
	// the fires put out die down and are taken away; the blasts' lights go out, the little fires burn out
	for (int32 i = Fires.Num() - 1; i >= 0; --i)
	{
		FFire& F = Fires[i];
		if (F.Dying >= 0.f)
		{
			F.Dying += DeltaSeconds;
		}
		if (UNiagaraComponent* C = F.Comp.Get(); C && F.bFluid)
		{
			// (User.Smoke, User.Flame: thin soft smoke while it burns; put out, its smoke thins and its flame dims)
			const float Left = F.Dying >= 0.f ? FMath::Clamp(1.f - F.Dying / 0.45f, 0.f, 1.f) : 1.f;
			C->SetVariableFloat(TEXT("Smoke"), CVarSmoke.GetValueOnGameThread() * Left);
			C->SetVariableFloat(TEXT("Flame"), Left);
		}
		if (!F.Comp.IsValid() || F.Dying > (F.bFluid ? 0.5f : 1.6f))
		{
			if (UNiagaraComponent* C = F.Comp.Get())
			{
				C->DestroyComponent();
			}
			Fires.RemoveAtSwap(i);
		}
	}
	// a blast's fluid: its fireball is gone in half a second, its smoke rolls for two and thins out
	const float BlastLife = FMath::Max(CVarBlastSeconds.GetValueOnGameThread(), 0.5f);
	for (int32 i = Blasts.Num() - 1; i >= 0; --i)
	{
		FBlastFx& B = Blasts[i];
		B.Age += DeltaSeconds;
		UNiagaraComponent* C = B.Comp.Get();
		if (C)
		{
			C->SetVariableFloat(TEXT("Smoke"), CVarSmoke.GetValueOnGameThread() * FMath::Clamp((BlastLife - B.Age) / (BlastLife * 0.5f), 0.f, 1.f));
		}
		if (!C || B.Age >= BlastLife)
		{
			if (C)
			{
				C->DestroyComponent();
			}
			Blasts.RemoveAtSwap(i);
		}
	}
	UVLFX* Lib = UVLFX::Get(this);
	for (int32 i = Afters.Num() - 1; i >= 0; --i)
	{
		FAfter& A = Afters[i];
		A.LightLeft -= DeltaSeconds;
		A.BurnLeft -= DeltaSeconds;
		if (A.Light != 0 && A.LightLeft <= 0.f && Lib)
		{
			Lib->RemoveFireLight(A.Light);
		}
		if (A.Burn.IsValid() && A.BurnLeft <= 0.f && Lib)
		{
			UNiagaraComponent* Loop = A.Burn.Get();
			Lib->StopLoop(Loop);
			A.Burn = nullptr;
		}
		if (A.LightLeft <= 0.f && A.BurnLeft <= 0.f)
		{
			Afters.RemoveAtSwap(i);
		}
	}
}

// ------------------------------------------------------------------------------------------------ console

namespace
{
	FAutoConsoleCommandWithWorldAndArgs CmdCatapult(TEXT("vl.Catapult"),
		TEXT("vl.Catapult: every catapult and what it is doing. vl.Catapult fire X Y [name]: the catapult named (else the first of the selection, else the first there is) throws at that spot of the ground. vl.Catapult stop [name]. vl.Catapult land X Y Z [big]: a shot lands at that point, seen only (the tower's boulder unless big is 1)"),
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
			if (Args.Num() >= 4 && Args[0].Equals(TEXT("land"), ESearchCase::IgnoreCase))
			{
				// a shot lands there, seen only: the blast, the pieces, the fire dust, the flash (big: the tower's boulder unless 1)
				if (UVLSiege* Siege = UVLSiege::Get(World))
				{
					const FVector Spot(FCString::Atof(*Args[1]), FCString::Atof(*Args[2]), FCString::Atof(*Args[3]));
					const float Big = Args.Num() >= 5 ? FCString::Atof(*Args[4]) : VLRules::CatTowerBig;
					Siege->LandSeen(Spot, Big, FVector(900.f, 300.f, -1400.f));
					UE_LOG(LogSovereignRealms, Log, TEXT("vl.Catapult: a shot (big %.1f) lands at %s: %d piece(s) in the air"), Big, *Spot.ToCompactString(), Siege->NumShards());
				}
				return;
			}
			const bool bFire = Args.Num() >= 3 && Args[0].Equals(TEXT("fire"), ESearchCase::IgnoreCase);
			const bool bStop = Args.Num() >= 1 && Args[0].Equals(TEXT("stop"), ESearchCase::IgnoreCase);
			if (bFire || bStop)
			{
				AVLKing* Pick = nullptr;
				if ((bFire && Args.Num() >= 4) || (bStop && Args.Num() >= 2))
				{
					const FString Name = Args[bFire ? 3 : 1].Replace(TEXT("_"), TEXT(" "));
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
				UVLCatapultCombat* Combat = UVLCatapultCombat::For(U, false);
				UE_LOG(LogSovereignRealms, Log, TEXT("catapult %s (team %d) at %s yaw %.0f health %.0f: %s%s; the crewman's hands were at most %.2f cm off what they held (%s)"), *U->GetDisplayName(), U->Team,
					*U->GetFeet().ToCompactString(), U->GetActorRotation().Yaw, U->GetHealth(), Combat ? *Combat->Describe() : TEXT("no component"), Combat && Combat->IsLit() ? TEXT(", its shot burning") : TEXT(""),
					Combat ? Combat->TakeWorstGrip() : 0.f, Combat ? *Combat->WorstGripWhat() : TEXT(""));
			}
			for (TActorIterator<AVLTowerEngine> It(World); It; ++It)
			{
				const UVLTowerCatapult* Engine = It->FindComponentByClass<UVLTowerCatapult>();
				UE_LOG(LogSovereignRealms, Log, TEXT("tower engine on %s (team %d) at %s yaw %.0f: %s"), It->Tower.IsValid() ? *It->Tower->GetName() : TEXT("no tower"), It->Team,
					*It->GetFeet().ToCompactString(), It->GetActorRotation().Yaw, Engine ? *Engine->Describe() : TEXT("no component"));
			}
			const UVLSiege* Siege = UVLSiege::Get(World);
			if (Siege)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("the fire: %d flame(s) alive, %d fluid simulation(s) of at most %d; since the map opened %d fluid, %d sprite"), Siege->NumFires(), Siege->NumFluids(),
					CVarFluids.GetValueOnGameThread(), Siege->FluidShown, Siege->LiteShown);
			}
			if (Siege)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("the bursts: %d shot(s) broke apart since the map opened, %d piece(s) thrown, %d alive now"), Siege->Shattered, Siege->ShardsThrown, Siege->NumShards());
			}
			const UVLSiege::FBlast Last = Siege ? Siege->LastBlast() : UVLSiege::FBlast();
			UE_LOG(LogSovereignRealms, Log, TEXT("%d catapult(s), %d stone(s) in the air; the last blast at %s, %.1f s ago: %d foe(s), %d friend(s), %d building(s), %.0f damage"), All.Num(), Siege ? Siege->NumInFlight() : 0,
				*Last.At.ToCompactString(), World->GetTimeSeconds() - Last.Time, Last.Units, Last.Friends, Last.Buildings, Last.Damage);
		}));
}
