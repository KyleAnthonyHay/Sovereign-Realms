// The Catapult Tower's own engine: UVLTowerCatapult. See VLCatapultTower.h.

#include "VLCatapultTower.h"
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLCatapult.h"
#include "VLCharacterData.h"
#include "VLDestruction.h"
#include "VLFX.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "VLSoundscape.h"
#include "VLTroopShip.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

namespace
{
	float TowerRamp(float X, float From, float To)
	{
		return FMath::Clamp((X - From) / FMath::Max(To - From, 1.e-4f), 0.f, 1.f);
	}

	float TowerSmooth(float X)
	{
		X = FMath::Clamp(X, 0.f, 1.f);
		return X * X * (3.f - 2.f * X);
	}

	/** vl.Catapult.Log (VLCatapult.cpp): the tower's shots are logged with the catapults'. */
	bool TowerLog()
	{
		static const IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("vl.Catapult.Log"));
		return Var && Var->GetInt() != 0;
	}
}

UVLTowerCatapult::UVLTowerCatapult()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
}

void UVLTowerCatapult::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UVLSiege* Siege = UVLSiege::Get(this))
	{
		Siege->SnuffFire(Fire);
	}
	Super::EndPlay(EndPlayReason);
}

FString UVLTowerCatapult::Describe() const
{
	const TCHAR* Names[] = { TEXT("ready"), TEXT("winding"), TEXT("loosing"), TEXT("reloading") };
	return FString::Printf(TEXT("%s (%.1f s), %d shot(s), arm %.0f, mark %s%s%s"), Names[int32(Phase)], PhaseTime, Shots, ArmAngle, Mark.IsValid() ? *Mark->GetName() : (bHasMark ? TEXT("the host's") : TEXT("none")),
		Fire != 0 ? (bFireLite ? TEXT(", its boulder burning (sprites)") : TEXT(", its boulder burning")) : TEXT(""), bBroken ? TEXT(", BROKEN") : TEXT(""));
}

uint8 UVLTowerCatapult::NetWord() const
{
	return uint8(((Shots & 0x3F) << 2) | (Phase == EPhase::Winding ? 1 : 0) | (Phase == EPhase::Ready ? 2 : 0));
}

void UVLTowerCatapult::NetFollow(uint8 Net, const FVector& Aim)
{
	if (!bNetSeenSet)
	{
		bNetSeenSet = true;
		NetSeen = Net;
		Phase = (Net & 2) ? EPhase::Ready : EPhase::Reloading;
		PhaseTime = (Net & 2) ? 0.f : VLRules::CatTowerReload * 0.5f;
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

// ------------------------------------------------------------------------------------------------ its turn

void UVLTowerCatapult::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AVLKing* Unit = Cast<AVLKing>(GetOwner());
	UWorld* World = GetWorld();
	UVLBattle* Battle = UVLBattle::Get(this);
	if (!Unit || !World || !Battle || World->IsPaused())
	{
		return;
	}
	const float Dt = DeltaTime;
	AActor* A = Tower.Get();
	FVLBuildingState* B = A ? Battle->FindBuilding(A) : nullptr;
	if (bBroken || !B || !B->IsAlive() || B->IsSite() || B->Kind != EVLBuilding::CatapultTower)
	{
		// it goes with its tower: its loose parts are thrown off, what is left and the man come down with the deck
		if (!bBroken)
		{
			BreakUp(Unit);
		}
		DeadFor += Dt;
		FallSpeed += 980.f * Dt;
		FVector At = Unit->GetActorLocation();
		const float Floor = FootZ + float(At.Z - Unit->GetFeet().Z) + 15.f;
		if (At.Z > Floor)
		{
			At.Z = FMath::Max(double(Floor), At.Z - FallSpeed * Dt);
			Unit->SetActorLocation(At);
		}
		Pose(Unit, Dt);
		if (DeadFor > 3.f)
		{
			Unit->Destroy();
		}
		return;
	}
	FootZ = float(A->GetActorLocation().Z);
	if (Unit->Team != B->Team || LookTeam != B->Team)
	{
		Unit->Team = B->Team;
		LookTeam = B->Team;
		TInlineComponentArray<UStaticMeshComponent*> Parts(Unit);
		for (UStaticMeshComponent* Part : Parts)
		{
			AVLKing::ApplyPartLook(Part, B->Team);
		}
	}
	if (Unit->IsHidden() != A->IsHidden())
	{
		Unit->SetActorHiddenInGame(A->IsHidden());
	}
	// ---- the shot under way
	PhaseTime += Dt;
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
		const float T = PhaseTime / VLRules::CatTowerReload;
		Creak -= Dt;
		// (the owner's sound, 2026-12-09) the arm wound down onto its latch: a click (each game runs its own engine)
		if ((PhaseTime - Dt) / VLRules::CatTowerReload < WindTo && T >= WindTo)
		{
			UVLSoundscape::PlayCatapultLoad(this, Unit->GetActorLocation(), true);
		}
		if (Creak <= 0.f && ((T > WindFrom && T < WindTo) || T > RaiseFrom))
		{
			Creak = 1.5f;
			Battle->PlayAt(TEXT("S_Woodwork"), Unit->GetActorLocation(), 0.35f, 4000.f, 0.3f);
		}
		if (PhaseTime >= VLRules::CatTowerReload)
		{
			Phase = EPhase::Ready;
			PhaseTime = 0.f;
		}
	}
	const FVector Me = Unit->GetFeet();
	auto TurnTo = [&](const FVector& To3, float Rate)
	{
		FVector To = To3 - Me;
		To.Z = 0.f;
		const float WantYaw = To.SizeSquared() > 1.f ? float(To.Rotation().Yaw) : float(Unit->GetActorRotation().Yaw);
		Unit->SetActorRotation(FRotator(0.f, FMath::FixedTurn(float(Unit->GetActorRotation().Yaw), WantYaw, Rate * Dt), 0.f));
		return FMath::Abs(FMath::FindDeltaAngleDegrees(float(Unit->GetActorRotation().Yaw), WantYaw)) <= FaceWithin;
	};
	if (Battle->IsNetClient())
	{
		// ---- the joining game: the host's words
		NetFollow(B->EngineNet, B->EngineAim);
		bHasMark = !B->EngineAim.IsZero();
		if (Phase == EPhase::Winding && PhaseTime > VLRules::CatTowerWindUp + 1.f)
		{
			Phase = EPhase::Ready;
		}
		if (bHasMark && Phase != EPhase::Loosing)
		{
			TurnTo(B->EngineAim, TurnRate * 1.5f);
		}
		Pose(Unit, Dt);
		return;
	}
	// ---- the host: its mark, looked for twice a second while nothing is being thrown
	AActor* M = Mark.Get();
	const bool bWorking = B->IsWorking() && Battle->IsPlaying();
	// attack ground (UVLBattle::OrderBuildingFire): the player's mark, while it is within its band, and nothing else
	FVector Forced = FVector::ZeroVector;
	const bool bForced = bWorking && Battle->ForcedAim(*B, Forced);
	LookIn -= Dt;
	if (!bWorking || bForced)
	{
		M = nullptr;
		Mark = nullptr;
	}
	else if (LookIn <= 0.f && Phase != EPhase::Loosing && !(Phase == EPhase::Winding && PhaseTime > VLRules::CatTowerWindUp * 0.5f))
	{
		LookIn = 0.5f;
		AActor* Found = FindMark(Unit, *B);
		if (Found != M && TowerLog())
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("%s: its mark is %s"), *B->Name, Found ? *Found->GetName() : TEXT("nothing"));
		}
		M = Found;
		Mark = Found;
	}
	else if (Mark.IsStale() || (M && !Battle->IsAlive(M)))
	{
		M = nullptr;
		Mark = nullptr;
	}
	bHasMark = M != nullptr || bForced;
	if (!bHasMark)
	{
		if (Phase == EPhase::Winding)
		{
			Phase = EPhase::Ready;      // (the arm is let up again: Pose eases it back to its rest)
			PhaseTime = 0.f;
		}
		B->EngineNet = NetWord();
		B->EngineAim = FVector::ZeroVector;
		Pose(Unit, Dt);
		return;
	}
	Spot = bForced ? Forced : MarkPoint(Unit, M);
	const bool bFacing = TurnTo(Spot, TurnRate);
	if (Phase == EPhase::Ready && bFacing)
	{
		Phase = EPhase::Winding;
		PhaseTime = 0.f;
		Battle->PlayAt(TEXT("S_Woodwork"), Unit->GetActorLocation(), 0.45f, 4500.f, 0.15f);
	}
	else if (Phase == EPhase::Winding && PhaseTime >= VLRules::CatTowerWindUp && bFacing)
	{
		// the arm lets go: the boulder is thrown where its mark will be when it lands, a little off, more at a distance
		FVector To = Spot;
		const float Dist = float(FVector::Dist2D(To, Me));
		if (const AVLKing* Foe = Cast<AVLKing>(M))
		{
			FVector Ahead = Foe->GetVelocity() * UVLSiege::FlightSeconds(Dist);
			Ahead.Z = 0.f;
			To += Ahead.GetClampedToMaxSize(2600.f);
			FVector Out = To - Me;
			Out.Z = 0.f;
			if (Out.SizeSquared() < FMath::Square(VLRules::CatTowerMinRange))
			{
				const FVector Dir = Out.GetSafeNormal(UE_SMALL_NUMBER, (Spot - Me).GetSafeNormal2D());
				To = FVector(Me.X + Dir.X * VLRules::CatTowerMinRange, Me.Y + Dir.Y * VLRules::CatTowerMinRange, To.Z);
			}
			if (UVLGrid* Grid = UVLGrid::Get(this); Grid && Grid->IsBuilt())
			{
				const int32 Node = Grid->NearestNode(To + FVector(0.f, 0.f, 150.f), 3);
				To.Z = Node != INDEX_NONE ? Grid->NodePos(Node).Z : To.Z;
			}
		}
		const float Off = VLRules::CatapultScatter * (0.5f + 0.5f * FMath::Clamp(Dist / VLRules::CatTowerRange, 0.f, 1.f)) * FMath::Sqrt(FMath::FRand());
		const float Around = FMath::FRandRange(0.f, 2.f * PI);
		AimAt = To + FVector(FMath::Cos(Around), FMath::Sin(Around), 0.f) * Off;
		Phase = EPhase::Loosing;
		PhaseTime = 0.f;
		bStoneAway = false;
		bAimForced = bForced;
		LookIn = 0.f;
	}
	B->EngineNet = NetWord();
	B->EngineAim = Phase == EPhase::Loosing || (Phase == EPhase::Reloading && PhaseTime < 1.f) ? AimAt
		: FVector(FMath::RoundToFloat(Spot.X / 100.f) * 100.f, FMath::RoundToFloat(Spot.Y / 100.f) * 100.f, FMath::RoundToFloat(Spot.Z / 100.f) * 100.f + 1.f);
	Pose(Unit, Dt);
}

FVector UVLTowerCatapult::MarkPoint(const AVLKing* Unit, const AActor* To) const
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (const AVLKing* Foe = Cast<AVLKing>(To))
	{
		return Foe->GetFeet();
	}
	if (Battle && To && Battle->FindBuilding(To))
	{
		// a building: from the nearest point of its walls well in towards its middle, a little above the ground
		FVector Wall;
		Battle->DistanceTo(To, Unit->GetFeet(), &Wall);
		FVector Origin, Extent;
		To->GetActorBounds(true, Origin, Extent);
		const FVector In = FVector(Origin.X, Origin.Y, Wall.Z) - Wall;
		FVector P = Wall + In.GetSafeNormal2D() * FMath::Min(float(In.Size2D()), 450.f);
		P.Z = To->GetActorLocation().Z + FMath::Min(float(Extent.Z), 260.f);
		return P;
	}
	return To ? To->GetActorLocation() : Unit->GetFeet();
}

AActor* UVLTowerCatapult::FindMark(AVLKing* Unit, const FVLBuildingState& B) const
{
	UVLBattle* Battle = UVLBattle::Get(this);
	UWorld* World = GetWorld();
	if (!Battle || !World)
	{
		return nullptr;
	}
	const FVector Me = Unit->GetFeet();
	const float Min = VLRules::CatTowerMinRange, Max = VLRules::CatTowerRange;
	AActor* Best = nullptr;
	float BestScore = 0.f;
	// ---- the foe's troops: each is worth what stands well inside the blast with him (three together outweigh a ship or a building)
	FVLUnits Near;
	Battle->UnitsNear(Me, Max, Near);
	TArray<AVLKing*, TInlineAllocator<64>> Foes;
	for (AVLKing* F : Near)
	{
		if (F && F->IsAlive() && F->Team >= 0 && F->Team != B.Team && !F->bAmbient && !F->IsGarrisoned() && !AVLTroopShip::Of(F))
		{
			Foes.Add(F);
		}
	}
	const float Together2 = FMath::Square(VLRules::CatTowerSplash * 0.7f);
	for (AVLKing* F : Foes)
	{
		const FVector At = F->GetFeet();
		const float D = float(FVector::Dist2D(At, Me));
		if (D < Min || D > Max || !UVLBattle::IsNoticed(F, D, Max))
		{
			continue;
		}
		int32 Together = 0;
		for (const AVLKing* O : Foes)
		{
			Together += FVector::DistSquared2D(O->GetFeet(), At) <= Together2 ? 1 : 0;
		}
		const float Score = 100.f * FMath::Min(Together, 8) - D * 0.004f - (F->GetVelocity().SizeSquared2D() > FMath::Square(60.f) ? 15.f : 0.f) + (F == Mark.Get() ? 60.f : 0.f);
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = F;
		}
	}
	// ---- a foe's ship in reach (empty or not)
	if (const UVLFleet* Fleet = World->GetSubsystem<UVLFleet>())
	{
		for (const TWeakObjectPtr<AVLTroopShip>& S : Fleet->GetShips())
		{
			AVLTroopShip* Ship = S.Get();
			if (!Ship || !Ship->IsAfloat() || Ship->GetTeam() < 0 || Ship->GetTeam() == B.Team)
			{
				continue;
			}
			const float D = float(FVector::Dist2D(Ship->GetActorLocation(), Me));
			const float Score = 250.f - D * 0.004f;
			if (D >= Min && D <= Max && Score > BestScore)
			{
				BestScore = Score;
				Best = Ship;
			}
		}
	}
	// ---- a foe's building in reach (a site too)
	for (const FVLBuildingState& S : Battle->GetBuildings())
	{
		AActor* A = S.Actor.Get();
		if (!A || !S.IsAlive() || S.Team < 0 || S.Team == B.Team)
		{
			continue;
		}
		const float D = Battle->DistanceTo(A, Me);
		const float Score = 220.f - D * 0.004f;
		if (D >= Min && D <= Max && Score > BestScore)
		{
			BestScore = Score;
			Best = A;
		}
	}
	return Best;
}

void UVLTowerCatapult::Loose(AVLKing* Unit)
{
	UVLSiege* Siege = UVLSiege::Get(this);
	UVLBattle* Battle = UVLBattle::Get(this);
	if (!Siege || !Battle)
	{
		return;
	}
	// the bucket, at the angle the boulder leaves it
	const float Rad = FMath::DegreesToRadians(58.f);
	const FVector Bucket = Unit->GetFeet() + Unit->GetActorQuat().RotateVector(ArmPivot + FVector(-FMath::Cos(Rad), 0.f, FMath::Sin(Rad)) * ArmReach + FVector(0.f, 0.f, 50.f));
	const bool bReal = !Battle->IsNetClient();
	if (Fire != 0 && bFireLite)
	{
		Siege->SnuffFire(Fire);         // (the rest's sprites stay behind; the boulder takes a flame of its own)
	}
	const int32 Flame = Fire != 0 ? Fire : Siege->LightFire(Bucket, VLRules::CatTowerBig);
	Siege->LaunchFor(Tower.Get(), Unit->Team, Unit, Bucket, AimAt, bReal, Flame, VLRules::Troop(EVLUnitKind::Catapult).Damage, VLRules::CatTowerBuildingScale, VLRules::CatTowerBig,
		bAimForced);
	bAimForced = false;
	Fire = 0;
	RockRate = -30.f;
	Battle->PlayAt(TEXT("S_TargetThunk"), Unit->GetActorLocation(), 0.95f, 9000.f, 0.1f);
	Battle->PlayAt(TEXT("S_ArrowFly"), Unit->GetActorLocation(), 0.6f, 7000.f, 0.1f);
	if (bReal)
	{
		++Shots;
		if (TowerLog())
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("Tower Catapult looses at %s (%.0f cm off), shot %d"), *AimAt.ToCompactString(), FVector::Dist2D(AimAt, Unit->GetFeet()), Shots);
		}
	}
}

void UVLTowerCatapult::BreakUp(AVLKing* Unit)
{
	bBroken = true;
	if (!bRigFound)
	{
		FindRig(Unit);
	}
	if (UVLSiege* Siege = UVLSiege::Get(this))
	{
		Siege->SnuffFire(Fire);
	}
	const FVector At = Unit->GetFeet();
	const FQuat Q = Unit->GetActorQuat();
	UVLDestruction* Wreck = UVLDestruction::Get(this);
	auto Throw = [&](int32 Node, const FVector& Out, float Speed, float Up)
	{
		UStaticMeshComponent* Mesh = Node >= 0 ? Unit->RigMesh(Node) : nullptr;
		if (!Wreck || !Mesh || !Mesh->GetStaticMesh())
		{
			return;
		}
		const FTransform World = FTransform(Unit->RigMeshRot(Node)) * Unit->RigWorld(Node);
		const FVector Way = Q.RotateVector(Out).GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector);
		const FVector Spin = FVector::CrossProduct(FVector::UpVector, Way) * FMath::FRandRange(90.f, 200.f) + FMath::VRand() * 40.f;
		if (Wreck->ThrowPart(Mesh, World, Way * Speed * FMath::FRandRange(0.8f, 1.2f) + FVector(0.f, 0.f, Up), Spin))
		{
			Unit->RigSetRelScale(Node, FVector(0.001f));
		}
	};
	Throw(ArmNode, FVector(-1.f, 0.3f, 0.f), 260.f, 380.f);
	Throw(CrankNode, FVector(-0.3f, 1.f, 0.f), 280.f, 300.f);
	Throw(LeverNode, FVector(-0.6f, 1.f, 0.f), 220.f, 340.f);
	for (const int32 Node : { RopeNode, StoneNode, EmbersNode, ShotNode })
	{
		Unit->RigSetRelScale(Node, FVector(0.001f));
	}
	if (UVLFX* Fx = UVLFX::Get(this))
	{
		Fx->Burst(EVLFx::ImpactWood, At + FVector(0.f, 0.f, 200.f), FRotator::ZeroRotator, 2.f);
		Fx->BurstTinted(EVLFx::DebrisBurst, At + FVector(0.f, 0.f, 120.f), FRotator::ZeroRotator, FLinearColor(0.34f, 0.20f, 0.09f), FLinearColor(0.16f, 0.10f, 0.06f));
	}
}

// ------------------------------------------------------------------------------------------------ its figure

void UVLTowerCatapult::FindRig(AVLKing* Unit)
{
	const UVLCharacterData* Data = Unit->GetCharacterData();
	if (!Data)
	{
		return;
	}
	bRigFound = true;
	ChassisNode = Unit->RigFind(TEXT("Chassis"));
	ArmNode = Unit->RigFind(TEXT("Arm"));
	StoneNode = Unit->RigFind(TEXT("Stone"));
	EmbersNode = Unit->RigFind(TEXT("Embers"));
	BucketNode = Unit->RigFind(TEXT("Bucket"));
	RopeNode = Unit->RigFind(TEXT("Rope"));
	RopeTieNode = Unit->RigFind(TEXT("RopeTie"));
	CrankNode = Unit->RigFind(TEXT("Crank"));
	CrankGripNode = Unit->RigFind(TEXT("CrankGrip"));
	LeverNode = Unit->RigFind(TEXT("Lever"));
	LeverGripNode = Unit->RigFind(TEXT("LeverGrip"));
	PileNode = Unit->RigFind(TEXT("Pile"));
	ShotNode = Unit->RigFind(TEXT("Shot"));
	PileStoneNode = Unit->RigFind(TEXT("PileStone"));
	for (const FVLPart& P : Data->Parts)
	{
		if (P.Name == TEXT("Arm"))
		{
			ArmPivot = P.Pivot;
		}
	}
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
	const int32 StandNode[3] = { Unit->RigFind(TEXT("StandCrank")), Unit->RigFind(TEXT("StandPile")), Unit->RigFind(TEXT("StandLoad")) };
	if (C.Root < 0 || C.Body < 0 || C.Chest < 0 || C.Arm[0] < 0 || C.Arm[1] < 0 || C.Fore[0] < 0 || C.Fore[1] < 0 || C.Leg[0] < 0 || C.Leg[1] < 0 || StandNode[0] < 0 || StandNode[1] < 0 || StandNode[2] < 0)
	{
		C.Root = INDEX_NONE;
		UE_LOG(LogSovereignRealms, Warning, TEXT("CATAPULT TOWER: its engine's rig has no crewman (Tools/ue/import_catapult_tower.py)"));
		return;
	}
	C.BodyRest = Unit->RigRelLoc(C.Body);
	const int32 Grip[2] = { Unit->RigFind(TEXT("CrewGripL")), Unit->RigFind(TEXT("CrewGripR")) };
	for (int32 i = 0; i < 2; ++i)
	{
		C.Upper[i] = Unit->RigRelLoc(C.Fore[i]);
		C.Lower[i] = (i == 1 && C.HandR >= 0 ? Unit->RigRelLoc(C.HandR) : FVector::ZeroVector) + (Grip[i] >= 0 ? Unit->RigRelLoc(Grip[i]) : FVector(0.f, 0.f, -36.f));
		C.HandRest[i] = C.BodyRest + Unit->RigRelLoc(C.Chest) + Unit->RigRelLoc(C.Arm[i]) + C.Upper[i] + C.Lower[i];
		C.LegRest[i] = Unit->RigRelLoc(C.Leg[i]);
	}
	for (int32 i = 0; i < 3; ++i)
	{
		C.Stand[i] = Unit->RigRelLoc(StandNode[i]);
	}
	C.Thigh = C.Shin[0] >= 0 ? float(Unit->RigRelLoc(C.Shin[0]).Size()) : 33.f;
	C.Shank = FMath::Max(float(C.LegRest[0].Z) - C.Thigh, 10.f);
	C.At = C.Stand[0];
}

FVector UVLTowerCatapult::BucketPoint(AVLKing* Unit) const
{
	return BucketNode >= 0 ? Unit->RigWorldLoc(BucketNode) : Unit->GetFeet() + FVector(0.f, 0.f, 300.f);
}

void UVLTowerCatapult::Pose(AVLKing* Unit, float Dt)
{
	if (!bRigFound)
	{
		FindRig(Unit);
		if (!bRigFound)
		{
			return;
		}
	}
	const float T = Phase == EPhase::Reloading ? PhaseTime / VLRules::CatTowerReload : 0.f;
	const float W = Phase == EPhase::Winding ? PhaseTime / VLRules::CatTowerWindUp : 0.f;
	float Want = ArmRest;
	bool bLoad = true, bSnap = false;
	switch (Phase)
	{
	case EPhase::Winding:
		Want = FMath::Lerp(ArmRest, ArmCocked, TowerSmooth(TowerRamp(W, 0.f, PullFrom - 0.05f))) - 1.5f * TowerRamp(W, PullFrom, 1.f);
		bSnap = true;
		break;
	case EPhase::Loosing:
		Want = FMath::Lerp(ArmCocked, ArmLoosed, FMath::Pow(FMath::Clamp(PhaseTime / LooseSeconds, 0.f, 1.f), 1.6f));
		bLoad = !bStoneAway;
		bSnap = true;
		break;
	case EPhase::Reloading:
	{
		const float Quiver = 8.f * FMath::Exp(-4.5f * PhaseTime) * FMath::Cos(PhaseTime * 24.f);
		Want = T < RaiseFrom ? FMath::Lerp(ArmLoosed, ArmCocked, TowerSmooth(TowerRamp(T, WindFrom, WindTo))) + Quiver : FMath::Lerp(ArmCocked, ArmRest, TowerSmooth(TowerRamp(T, RaiseFrom, 0.99f)));
		bLoad = T >= LoadAt;
		bSnap = true;
		break;
	}
	default:
		break;
	}
	if (bBroken)
	{
		Want = ArmCocked;
		bLoad = false;
		bSnap = false;
	}
	ArmAngle = Dt > 0.f && !bSnap ? FMath::FInterpTo(ArmAngle, Want, Dt, 9.f) : Want;      // (a wind-up given up: the arm comes back up by itself)
	Unit->RigSetRelRot(ArmNode, FRotator(-ArmAngle, 0.f, 0.f).Quaternion());
	if (!bBroken)
	{
		Unit->RigSetRelScale(StoneNode, bLoad ? FVector::OneVector : FVector(0.001f));
		Unit->RigSetRelScale(EmbersNode, bLoad ? FVector::OneVector : FVector(0.001f));
	}
	// the crank goes round with the arm, both ways
	Unit->RigSetRelRot(CrankNode, FRotator(-(ArmLoosed - ArmAngle) * (360.f * CrankTurns / (ArmLoosed - ArmCocked)), 0.f, 0.f).Quaternion());
	// the lever tips back as it is pulled
	const float WantLever = Phase == EPhase::Winding ? FMath::Lerp(-14.f, 10.f, TowerSmooth(TowerRamp(W, PullFrom, 0.98f))) : ((Phase == EPhase::Loosing || (Phase == EPhase::Reloading && T < WindFrom)) ? 10.f : -14.f);
	LeverAngle = Dt > 0.f ? FMath::FInterpTo(LeverAngle, WantLever, Dt, 16.f) : WantLever;
	Unit->RigSetRelRot(LeverNode, FRotator(LeverAngle, 0.f, 0.f).Quaternion());
	// the frame shudders on its table as the arm lets go
	if (Dt > 0.f)
	{
		const float Step = FMath::Min(Dt, 0.05f);
		RockRate += (-Rock * 140.f - RockRate * 8.f) * Step;
		Rock = FMath::Clamp(Rock + RockRate * Step, -0.9f, 0.9f);
	}
	const float Wreck = bBroken ? TowerSmooth(DeadFor / 0.6f) : 0.f;
	Unit->RigSetRelRot(ChassisNode, FRotator(bBroken ? 6.f * Wreck : Rock, 0.f, -9.f * Wreck).Quaternion());
	// the rope: from the windlass to its tie on the arm, while the windlass holds the arm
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
	TendFire(Unit, Dt, bLoad);
	PoseCrew(Unit, Dt, T);
}

void UVLTowerCatapult::TendFire(AVLKing* Unit, float Dt, bool bLoad)
{
	UVLSiege* Siege = UVLSiege::Get(this);
	if (!Siege)
	{
		return;
	}
	// the boulder burns from the moment it lies in the bucket: sprites while it only waits (a fluid simulation is not
	// kept running for a flame nobody is throwing), the fluid flame once there is a mark (the catapults' shared budget)
	if (Phase == EPhase::Loosing)
	{
		if (Fire != 0)
		{
			Siege->MoveFire(Fire, BucketPoint(Unit) + FVector(0.f, 0.f, 25.f), !Unit->IsHidden());
		}
		return;
	}
	const bool bWant = !bBroken && bLoad;
	// (at rest too it is the fluid flame, as the picture has it, while fewer than two other simulations run: the
	// catapults' shots and blasts keep the rest of the shared budget, vl.Catapult.Fluids)
	const int32 Others = Siege->NumFluids() - ((Fire != 0 && !bFireLite) ? 1 : 0);
	const bool bWantLite = !(bHasMark || Phase == EPhase::Winding) && Others >= 2;
	if (Fire != 0 && (!bWant || bFireLite != bWantLite))
	{
		Siege->SnuffFire(Fire);
	}
	FireRetry -= Dt;
	if (bWant && Fire == 0 && FireRetry <= 0.f)
	{
		bFireLite = bWantLite;
		// (the flame in the bucket is as big as it was when the boulder was 0.95 m: more of the bigger boulder shows under it)
		Fire = Siege->LightFire(BucketPoint(Unit), VLRules::CatTowerBig * (bFireLite ? 1.3f : 0.62f), bFireLite);
		FireRetry = Fire != 0 ? 0.f : 2.f;
	}
	if (Fire != 0)
	{
		Siege->MoveFire(Fire, BucketPoint(Unit) + FVector(0.f, 0.f, 25.f), !Unit->IsHidden());
	}
}

void UVLTowerCatapult::ReachHand(AVLKing* Unit, int32 Side, const FVector& Goal, const FVector& Pole)
{
	// a two-bone solve in the world: his bones' lengths are the model's times his size
	const FCrew& C = Crew;
	const FQuat Above = Unit->RigWorldRot(C.Chest);
	const FVector Shoulder = Unit->RigWorldLoc(C.Arm[Side]);
	const float A = float(C.Upper[Side].Size()) * CrewScale, B = float(C.Lower[Side].Size()) * CrewScale;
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
	const FQuat UpperQ = FQuat::FindBetweenVectors(Above.RotateVector(C.Upper[Side]), Elbow - Shoulder) * Above;
	const FQuat LowerQ = FQuat::FindBetweenVectors(UpperQ.RotateVector(C.Lower[Side]), Fist - Elbow) * UpperQ;
	Unit->RigSetWorldRot(C.Arm[Side], UpperQ);
	Unit->RigSetWorldRot(C.Fore[Side], LowerQ);
}

void UVLTowerCatapult::PoseCrew(AVLKing* Unit, float Dt, float T)
{
	FCrew& C = Crew;
	if (C.Root < 0)
	{
		Unit->RigSetRelScale(ShotNode, FVector(0.001f));
		return;
	}
	const float S = CrewScale;
	const float W = Phase == EPhase::Winding ? PhaseTime / VLRules::CatTowerWindUp : 0.f;
	// ---- what he is doing: where he stands, what each hand holds, how he bends
	int32 Station = 0;
	EHold Hold[2] = { EHold::Rest, EHold::Rest };
	float Lean = 0.f, Bow = 0.f, Squat = 0.f, Nod = 0.f;
	bool bCarry = false;
	const float CrankRad = FMath::DegreesToRadians((ArmLoosed - ArmAngle) * (360.f * CrankTurns / (ArmLoosed - ArmCocked)));
	auto Cranking = [&]()
	{
		Hold[0] = Hold[1] = EHold::Crank;
		Lean = -8.f - 15.f * (0.5f + 0.5f * FMath::Sin(CrankRad));
		Bow = -4.f;
		Squat = 4.f + 8.f * (0.5f - 0.5f * FMath::Cos(CrankRad));
		Nod = -8.f;
	};
	if (bBroken)
	{
	}
	else if (Phase == EPhase::Reloading)
	{
		if (T < WindFrom)
		{
			Lean = 12.f;            // he starts back from the arm and watches the boulder go
			Nod = 22.f;
			Squat = 6.f;
		}
		else if (T < WindTo)
		{
			Cranking();
		}
		else if (T < PickFrom)
		{
			Station = 1;            // round to the cradle
		}
		else if (T < CarryFrom)
		{
			Station = 1;            // he bends to a boulder and takes it in both arms
			Hold[0] = Hold[1] = EHold::Pile;
			const float U = TowerSmooth(TowerRamp(T, PickFrom, PickFrom + 0.04f));
			Bow = -30.f * U;
			Lean = -18.f * U;
			Squat = 24.f * U;
			Nod = -12.f * U;
			bCarry = T > PickFrom + 0.05f;
		}
		else if (T < LiftFrom)
		{
			Station = 2;            // carries it to the bucket, leaning back against its weight
			bCarry = true;
			Lean = 8.f;
			Squat = 8.f;
		}
		else if (T < LoadAt)
		{
			Station = 2;            // and heaves it in
			Hold[0] = Hold[1] = EHold::Bucket;
			const float U = TowerSmooth(TowerRamp(T, LiftFrom, LoadAt - 0.02f));
			Lean = FMath::Lerp(8.f, -14.f, U);
			Bow = -8.f * U;
			Squat = 10.f * (1.f - U);
			bCarry = true;
		}
		else if (T >= RaiseFrom)
		{
			Cranking();             // back at the crank: the arm let up to its rest
		}
	}
	else if (Phase == EPhase::Winding)
	{
		if (W < PullFrom - 0.04f)
		{
			Cranking();
		}
		else
		{
			Hold[0] = EHold::Lever;
			Lean = FMath::Lerp(-6.f, 10.f, TowerSmooth(TowerRamp(W, PullFrom, 1.f)));
		}
	}
	else if (Phase == EPhase::Loosing)
	{
		Hold[0] = EHold::Lever;
		Lean = 12.f;
		Nod = 14.f;
	}
	else if (bHasMark)
	{
		Hold[0] = Hold[1] = EHold::Crank;       // a mark, the engine turning to it: his hands on the crank
		Lean = -6.f;
	}
	// ---- his place: he walks from one station to the next (in the engine's frame: he turns with it)
	FVector To = C.Stand[Station] - C.At;
	To.Z = 0.f;
	const float Off = float(To.Size());
	const float Step = 250.f * S * Dt;
	const bool bWalking = Off > 1.f && !bBroken;
	if (bWalking)
	{
		C.At = Off <= Step ? C.Stand[Station] : C.At + To / Off * Step;
	}
	const FTransform Fig = Unit->RigWorld(AVLKing::RigFigure);
	// at a station he faces what he works at: the crank ahead of him, the cradle, the bucket
	float FaceYaw = 0.f;
	if (Station != 0)
	{
		const FVector Target = Fig.InverseTransformPosition(Unit->RigWorldLoc(Station == 1 ? PileNode : BucketNode)) - C.At;
		FaceYaw = float(FMath::RadiansToDegrees(FMath::Atan2(Target.Y, Target.X)));
	}
	const float WantYaw = bWalking && Off > 20.f ? float(FMath::RadiansToDegrees(FMath::Atan2(To.Y, To.X))) : FaceYaw;
	C.Yaw = FMath::FixedTurn(C.Yaw, WantYaw, 500.f * Dt);
	FVector RootAt = Fig.TransformPosition(C.At);
	FQuat RootQ = Fig.GetRotation() * FRotator(0.f, C.Yaw, 0.f).Quaternion();
	if (bBroken)
	{
		const float Fall = TowerSmooth(DeadFor / 0.55f);
		RootQ = RootQ * FRotator(0.f, 0.f, -84.f * Fall).Quaternion();
		RootAt.Z += 16.f * Fall;
	}
	Unit->RigSetRelScale(C.Root, FVector(S));
	Unit->RigSetWorldLocRot(C.Root, RootAt, RootQ);
	// ---- his walk (measured in the engine's frame: its turning is not his walking)
	if (C.bHasLast && Dt > 0.f)
	{
		const float Moved = float(FVector::Dist2D(C.At, C.LastAt));
		if (Moved < 200.f)
		{
			C.Stride = FMath::Fmod(C.Stride + Moved / (150.f * S) * 2.f * PI, 2.f * PI);
			C.Pace = FMath::FInterpTo(C.Pace, Moved / Dt, Dt, 10.f);
		}
	}
	C.LastAt = C.At;
	C.bHasLast = true;
	const float Gait = bBroken ? 0.f : FMath::Clamp(C.Pace / (170.f * S), 0.f, 1.f);
	const float Swing = FMath::Sin(C.Stride);
	const float Drop = (C.Thigh + C.Shank) * (1.f - FMath::Cos(FMath::DegreesToRadians(Squat))) + Gait * 1.5f * FMath::Abs(Swing);
	for (int32 i = 0; i < 2; ++i)
	{
		const float Sg = i == 0 ? Swing : -Swing;
		const float Thigh = Squat + 30.f * Gait * Sg;
		const float Knee = -(2.f * Squat + Gait * (6.f + 30.f * FMath::Max(0.f, -Sg)));
		Unit->RigSetWorldLocRot(C.Leg[i], RootAt + RootQ.RotateVector((C.LegRest[i] - FVector(0.f, 0.f, Drop)) * S), RootQ * FRotator(Thigh, 0.f, 0.f).Quaternion());
		Unit->RigSetRelRot(C.Shin[i], FRotator(Knee, 0.f, 0.f).Quaternion());
	}
	Unit->RigSetWorldLocRot(C.Body, RootAt + RootQ.RotateVector((C.BodyRest - FVector(0.f, 0.f, Drop)) * S), RootQ * FRotator(Bow, 0.f, 0.f).Quaternion());
	Unit->RigSetRelRot(C.Chest, FRotator(Lean, 0.f, 0.f).Quaternion());
	Unit->RigSetRelRot(C.Head, FRotator(Nod - Bow * 0.5f - Lean * 0.5f, 0.f, 0.f).Quaternion());
	Unit->RigSetRelRot(C.HandR, FQuat::Identity);
	// ---- his hands
	const FQuat FigQ = Fig.GetRotation();
	const FVector Right = RootQ.GetRightVector();
	FVector HandAt[2];
	const FVector CarryAt = RootAt + RootQ.RotateVector(FVector(64.f, 0.f, 108.f - Drop) * S);      // the boulder he carries: before his chest
	for (int32 i = 0; i < 2; ++i)
	{
		const float Side = i == 0 ? -1.f : 1.f;
		const FVector RestAt = RootAt + RootQ.RotateVector((C.HandRest[i] + FVector(7.f + 13.f * Gait * -Side * Swing, -Side * 2.f, 2.f - Drop)) * S);
		if (!C.bHandSet)
		{
			C.HandNow[i] = Fig.InverseTransformPosition(RestAt);
			C.HandFrom[i] = C.HandNow[i];
			C.HandBlend[i] = 1.f;
		}
		const EHold Now = bBroken ? EHold::Rest : Hold[i];
		if (Now != C.Hold[i])
		{
			C.Hold[i] = Now;
			C.HandFrom[i] = C.HandNow[i];
			C.HandBlend[i] = 0.f;
		}
		FVector Goal = RestAt;
		float Rate = 5.f;
		switch (Now)
		{
		case EHold::Crank:
			Goal = Unit->RigWorldLoc(CrankGripNode) + FigQ.RotateVector(FVector(0.f, Side * 11.f, 0.f));
			break;
		case EHold::Lever:
			Goal = Unit->RigWorldLoc(LeverGripNode);
			break;
		case EHold::Pile:
			Goal = Unit->RigWorldLoc(PileNode) + Right * (Side * BoulderHalf);
			Rate = 3.6f;
			break;
		case EHold::Bucket:
			Goal = Unit->RigWorldLoc(BucketNode) + Right * (Side * BoulderHalf);
			Rate = 1.6f;
			break;
		default:
			if (bCarry)
			{
				Goal = CarryAt + Right * (Side * BoulderHalf);
				Rate = 4.f;
			}
			break;
		}
		C.HandBlend[i] = FMath::Min(1.f, C.HandBlend[i] + Dt * Rate);
		HandAt[i] = FMath::Lerp(Fig.TransformPosition(C.HandFrom[i]), Goal, TowerSmooth(C.HandBlend[i]));
		C.HandNow[i] = Fig.InverseTransformPosition(HandAt[i]);
		ReachHand(Unit, i, HandAt[i], RootQ.RotateVector(FVector(-0.35f, Side * 0.55f, -1.f)));
	}
	C.bHandSet = true;
	// the boulder in his arms, between his fists
	if (bCarry && !bBroken)
	{
		Unit->RigSetRelScale(ShotNode, FVector::OneVector);
		Unit->RigSetWorldLocRot(ShotNode, (HandAt[0] + HandAt[1]) * 0.5f, RootQ);
	}
	else
	{
		Unit->RigSetRelScale(ShotNode, FVector(0.001f));
	}
	// the boulder that waits in the cradle is the one he takes: out of the cradle from the moment it is in his arms,
	// and the next one there once he is back at the crank (it comes up in a third of a second)
	if (PileStoneNode >= 0)
	{
		const bool bTaken = !bBroken && Phase == EPhase::Reloading && T > PickFrom + 0.05f && T < RaiseFrom;
		PileShow = bTaken ? 0.f : FMath::Min(1.f, PileShow + Dt / 0.35f);
		Unit->RigSetRelScale(PileStoneNode, FVector(FMath::Max(0.001f, TowerSmooth(PileShow))));
	}
}
