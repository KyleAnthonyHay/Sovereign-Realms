#include "VLSwordsmanCombat.h"
#include "SovereignRealms.h"
#include "VLCommand.h"
#include "VLGrid.h"
#include "VLKing.h"
#include "VLBattle.h"
#include "VLTroopShip.h"
#include "Algo/Sort.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

namespace
{
	TAutoConsoleVariable<float> CVarSwingVolume(TEXT("vl.Sword.SwingVolume"), 0.3f, TEXT("volume of a sword swing's whoosh"));
	TAutoConsoleVariable<float> CVarHitVolume(TEXT("vl.Sword.HitVolume"), 0.42f, TEXT("volume of a blow's thunk on a training dummy"));
	TAutoConsoleVariable<float> CVarTroopVolume(TEXT("vl.Sword.TroopVolume"), 0.65f, TEXT("troops fighting on orders are this much quieter than the unit the player controls (a share of the volumes)"));
	TAutoConsoleVariable<float> CVarSoundGap(TEXT("vl.Sword.SoundGap"), 0.12f, TEXT("seconds at least between two whooshes, and between two thunks (a group's sounds do not pile up)"));
	TAutoConsoleVariable<float> CVarNear(TEXT("vl.Sword.Near"), 900.f, TEXT("full volume within this many cm of where the player is looking"));
	TAutoConsoleVariable<float> CVarRange(TEXT("vl.Sword.Range"), 4500.f, TEXT("silent from this many cm"));
	TAutoConsoleVariable<int32> CVarCombatLog(TEXT("vl.CombatLog"), 0, TEXT("1: log every swing, every blow that lands and every combat sound"));

	bool CombatLog()
	{
		return CVarCombatLog.GetValueOnGameThread() != 0;
	}

	bool IsPlayers(const AVLKing* Unit)
	{
		return Unit && Cast<APlayerController>(Unit->GetController()) != nullptr;
	}

	/** The unit the player is playing (in the overview the player's own unit takes orders like any other). */
	bool InPlayersHands(const AVLKing* Unit)
	{
		return IsPlayers(Unit) && Unit->IsHeroMode();
	}

	// how far beyond its permitted area a place to strike from may lie (cm): well inside the 300 UVLBattle allows a
	// Guard's own feet before it walks back (TickAutoCombat), so the approach never takes it where the battle recalls it
	constexpr float AreaSlack = 100.f;

	void LoadSet(const TCHAR* Base, TArray<TObjectPtr<USoundBase>>& Out)
	{
		for (int32 i = 1; i <= 8; ++i)
		{
			const FString Name = i == 1 ? FString(Base) : FString::Printf(TEXT("%s_%d"), Base, i);
			if (USoundBase* S = LoadObject<USoundBase>(nullptr, *FString::Printf(TEXT("/Game/Voxel/Audio/%s.%s"), *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet))
			{
				Out.Add(S);
			}
		}
		if (Out.Num() == 0)
		{
			UE_LOG(LogSovereignRealms, Warning, TEXT("no %s sounds (copy them to SourceArt/Audio and run Tools/ue/import_audio.py)"), Base);
		}
	}
}

// ------------------------------------------------------------------------------------------------ whoosh, thunk, wobble

UVLSwordFx* UVLSwordFx::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLSwordFx>() : nullptr;
}

bool UVLSwordFx::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVLSwordFx::Load()
{
	if (bLoaded)
	{
		return;
	}
	bLoaded = true;
	LoadSet(TEXT("S_SwordSwing"), SwingSounds);
	LoadSet(TEXT("S_TargetThunk"), ThunkSounds);
	// placed left and right by where it happens; how loud it is, is worked out in Play
	Pan = NewObject<USoundAttenuation>(this);
	Pan->Attenuation.bAttenuate = false;
	Pan->Attenuation.bSpatialize = true;
}

void UVLSwordFx::Play(TArray<TObjectPtr<USoundBase>>& Set, int32& Last, double& LastTime, const TCHAR* What, const FVector& At, float Volume, const AVLKing* By)
{
	Load();
	UWorld* World = GetWorld();
	if (!World || Set.Num() == 0)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	if (LastTime >= 0.0 && Now - LastTime < CVarSoundGap.GetValueOnGameThread() && !IsPlayers(By))
	{
		return;                     // one of these only just sounded (the player's own blows are always heard)
	}
	const APlayerController* PC = World->GetFirstPlayerController();
	const AVLKing* Player = PC ? Cast<AVLKing>(PC->GetPawn()) : nullptr;
	const float Far = Player ? Player->ListenDistance(At) : 0.f;
	const float Near = CVarNear.GetValueOnGameThread();
	const float Fade = FMath::Square(FMath::GetMappedRangeValueClamped(FVector2D(Near, FMath::Max(CVarRange.GetValueOnGameThread(), Near + 1.f)), FVector2D(1.f, 0.f), Far));
	Volume *= Fade * ((By && !IsPlayers(By)) ? CVarTroopVolume.GetValueOnGameThread() : 1.f) * FMath::FRandRange(0.85f, 1.f) * UVLBattle::EffectsVolume;      // (Settings > Sound effects)
	if (Volume <= 0.004f)
	{
		return;
	}
	int32 Index = FMath::RandRange(0, Set.Num() - 1);
	if (Index == Last && Set.Num() > 1)
	{
		Index = (Index + FMath::RandRange(1, Set.Num() - 1)) % Set.Num();       // never the same twice running
	}
	Last = Index;
	LastTime = Now;
	const float Pitch = FMath::FRandRange(0.93f, 1.07f);
	UGameplayStatics::PlaySoundAtLocation(World, Set[Index], At, Volume, Pitch, 0.f, Pan);
	if (CombatLog())
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("sword sound t=%.3f %s clip %d vol %.3f pitch %.2f by %s, %.0f cm from the focus"), Now, What, Index + 1, Volume, Pitch,
			By ? *By->GetDisplayName() : TEXT("-"), Far);
	}
}

void UVLSwordFx::Swing(const AVLKing* By)
{
	if (By)
	{
		Play(SwingSounds, LastSwing, LastSwingTime, TEXT("swing"), By->GetActorLocation() + By->GetActorForwardVector() * 60.f, CVarSwingVolume.GetValueOnGameThread(), By);
	}
}

void UVLSwordFx::HitDummy(AActor* Dummy, const FVector& Away, const AVLKing* By)
{
	if (!Dummy)
	{
		return;
	}
	FWobble* W = Wobbles.FindByPredicate([Dummy](const FWobble& X) { return X.Actor.Get() == Dummy; });
	if (!W)
	{
		FWobble New;
		New.Actor = Dummy;
		New.Base = Dummy->GetActorRotation();       // (it stood still: this is its rest pose)
		W = &Wobbles.Add_GetRef(New);
	}
	W->Away = FVector(Away.X, Away.Y, 0.f).GetSafeNormal();
	W->Time = 0.f;
	Play(ThunkSounds, LastThunk, LastThunkTime, TEXT("thunk"), Dummy->GetActorLocation() + FVector(0.f, 0.f, 90.f), CVarHitVolume.GetValueOnGameThread(), By);
	if (!By || !By->IsTroop() || CombatLog())
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("hit %s%s%s"), *Dummy->GetName(), By ? TEXT(" by ") : TEXT(""), By ? *By->GetDisplayName() : TEXT(""));
	}
}

void UVLSwordFx::Tick(float DeltaSeconds)
{
	for (int32 i = Wobbles.Num() - 1; i >= 0; --i)
	{
		FWobble& W = Wobbles[i];
		AActor* A = W.Actor.Get();
		if (!A)
		{
			Wobbles.RemoveAt(i);
			continue;
		}
		W.Time += DeltaSeconds;
		// knocked back, then rocking on its foot until it settles
		const float Tilt = 24.f * FMath::Exp(-3.2f * W.Time) * FMath::Cos(W.Time * 13.f - 0.6f);
		const FVector Axis = FVector::CrossProduct(FVector::UpVector, W.Away).GetSafeNormal();
		A->SetActorRotation(FQuat(Axis, FMath::DegreesToRadians(Tilt)) * W.Base.Quaternion());
		if (W.Time > 2.5f)
		{
			A->SetActorRotation(W.Base);
			Wobbles.RemoveAt(i);
		}
	}
}

// ------------------------------------------------------------------------------------------------ a swordsman on orders

UVLSwordsmanCombat::UVLSwordsmanCombat()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

bool UVLSwordsmanCombat::CanFight(const AVLKing* Unit)
{
	return Unit && Unit->IsAlive() && (Unit->KindId() == EVLUnitKind::Swordsman || !Unit->IsTroop());
}

UVLSwordsmanCombat* UVLSwordsmanCombat::For(AVLKing* Unit, bool bCreate)
{
	if (!Unit)
	{
		return nullptr;
	}
	// (B: the unit remembers its component, and that it has been looked for: no component search per call)
	UVLSwordsmanCombat* Combat = Unit->SwordCombat;
	if (!Combat && !(Unit->CompLooked & 1))
	{
		Combat = Unit->FindComponentByClass<UVLSwordsmanCombat>();
		Unit->SwordCombat = Combat;
		Unit->CompLooked |= 1;
	}
	if (!Combat && bCreate && CanFight(Unit))
	{
		Combat = NewObject<UVLSwordsmanCombat>(Unit, TEXT("SwordsmanCombat"));
		Combat->RegisterComponent();
		Unit->SwordCombat = Combat;
	}
	return Combat;
}

int32 UVLSwordsmanCombat::OrderAttack(const TArray<AVLKing*>& InUnits, AActor* Target, bool bRun)
{
	if (!Target)
	{
		return 0;
	}
	FVector Centre = Target->GetActorLocation();
	UVLBattle* Battle = UVLBattle::Get(Target);
	const AVLKing* Foe = Cast<AVLKing>(Target);
	TArray<AVLKing*> Units;
	FVector2D Mid = FVector2D::ZeroVector;
	for (AVLKing* U : InUnits)
	{
		if (CanFight(U) && !InPlayersHands(U) && !U->IsGarrisoned() && !Units.Contains(U))
		{
			Units.Add(U);
			Mid += FVector2D(U->GetActorLocation());
		}
	}
	// (2026-12-01, the deck agent) a ship lying landed, or a foe on its deck: they storm it, up its gangplank, and fight
	// on its deck (AVLTroopShip::OrderStorm, VLTroopShipBoarding.cpp); those it has no room for fight as before
	int32 Stormed = 0;
	if (AVLTroopShip* Deck = Units.Num() > 0 ? AVLTroopShip::StormTarget(Target, Units[0]->Team) : nullptr)
	{
		Stormed = Deck->OrderStorm(Units, bRun);
		Mid = FVector2D::ZeroVector;
		for (const AVLKing* U : Units)
		{
			Mid += FVector2D(U->GetActorLocation());
		}
		if (Units.Num() == 0)
		{
			return Stormed;
		}
	}
	const int32 N = Units.Num();
	if (N == 0)
	{
		return 0;
	}
	Mid /= float(N);
	// (a unit's own fight, UVLBattle's: not at a target it has just given up on, for want of a way to it; the
	// player's orders are always tried)
	const UVLCommand* Command = UVLCommand::Get(Target);
	const bool bOwnFight = Command && Command->bOwnFight;    // (UVLBattle::Engage: not a chain's item, a fall-in, a resumed order)
	if (Foe)
	{
		// a foe that moves: each runs it down by its own route to its own slot round it, and fights where they meet.
		// One with a blow still to land finishes it first (Defer)
		int32 Taken = 0;
		for (AVLKing* U : Units)
		{
			UVLSwordsmanCombat* Combat = For(U);
			if (bOwnFight && Combat->CannotReach(Target))
			{
				continue;
			}
			++Taken;
			const bool bStay = bOwnFight && U->IsHolding();     // (holding its ground: no walk to it)
			if (!Combat->Defer(U, Target, TArray<FVector>(), bRun, bStay))
			{
				Combat->Start(U, Target, TArray<FVector>(), bRun, bStay);
			}
		}
		UE_LOG(LogSovereignRealms, Log, TEXT("attack: %d swordsman(men) on %s"), Taken, *Foe->GetDisplayName());
		return Taken;
	}
	if (Battle && (Battle->FindBuilding(Target) || Cast<AVLTroopShip>(Target)))
	{
		// a building (or a foe's ship: its hull's side; only one at the shore can be reached, else they stop short on
		// the ground nearest it and give up, GiveUpBeyond): the rings go round the point of its walls nearest the
		// group, a step out from them
		FVector Wall;
		Battle->DistanceTo(Target, FVector(Mid.X, Mid.Y, Centre.Z), &Wall);
		const FVector Out = (FVector(Mid.X, Mid.Y, Wall.Z) - Wall).GetSafeNormal2D();
		Centre = Wall + Out * 80.f;
	}
	const FVector2D C2(Centre);
	const UVLSwordsmanCombat* Tune = GetDefault<UVLSwordsmanCombat>();
	// Places on rings round the dummy, each ring filled from the side the group comes from (a few stand before it,
	// a company surrounds it). The nearest take the inner ring; along a ring they keep the order they are in round
	// the dummy, so nobody crosses a neighbour's way.
	const FVector2D Toward = Mid - C2;
	const float Base = Toward.SizeSquared() > 1.f ? FMath::Atan2(Toward.Y, Toward.X) : 0.f;
	auto Bearing = [&](const AVLKing* U)
	{
		const FVector2D D = FVector2D(U->GetActorLocation()) - C2;
		return FMath::FindDeltaAngleRadians(Base, FMath::Atan2(D.Y, D.X));
	};
	Units.Sort([&](const AVLKing& A, const AVLKing& B) { return FVector2D::DistSquared(FVector2D(A.GetActorLocation()), C2) < FVector2D::DistSquared(FVector2D(B.GetActorLocation()), C2); });
	TArray<FVector2D> Slots2D;
	float Radius = FMath::Max(Tune->RingRadius, 60.f);
	const float Room = FMath::Max(Tune->RingSpacing, 40.f);
	for (int32 Done = 0; Done < N;)
	{
		const int32 Cap = FMath::Max(1, FMath::FloorToInt(2.f * PI * Radius / Room));
		const int32 K = FMath::Min(N - Done, Cap);
		const float Step = K == Cap ? 2.f * PI / float(K) : Room / Radius;
		Algo::Sort(MakeArrayView(Units.GetData() + Done, K), [&](const AVLKing* A, const AVLKing* B) { return Bearing(A) < Bearing(B); });
		for (int32 j = 0; j < K; ++j)
		{
			const float Angle = Base + (float(j) - 0.5f * float(K - 1)) * Step;
			Slots2D.Add(C2 + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius);
		}
		Done += K;
		Radius += FMath::Max(Tune->RingStep, 30.f);
	}
	UVLGrid* Grid = UVLGrid::Get(Target);
	const bool bGrid = Grid && Grid->EnsureBuilt();
	TArray<FVector> Slots;
	if (bGrid)
	{
		// the ground beside the dummy that the group can walk to, and the places moved onto standable ground near it
		int32 Lead = Grid->NodeAt(Units[0]->GetFeet());
		if (Lead == INDEX_NONE)
		{
			Lead = Grid->NearestNode(Units[0]->GetFeet(), 6);
		}
		int32 Beside = Grid->NearestNode(Centre, 60, Grid->RegionOf(Lead));
		if (Beside == INDEX_NONE)
		{
			Beside = Grid->NearestNode(Centre, 60);
		}
		if (Beside != INDEX_NONE)
		{
			Grid->FitSlots(Grid->NodePos(Beside), Slots2D, Slots);
		}
	}
	// SPREAD ROUND A BUILDING (the owner, 2026-12-01): each its own place along the walls (UVLBattle::SiegeSlot), the
	// nearest of them first, each taking the free place nearest it: a crowd wraps round the building instead of heaping
	// on the point of its walls nearest the group (the rings above are only for those it has no place for)
	TMap<AVLKing*, FVector> Siege;
	if (Battle && Battle->FindBuilding(Target))
	{
		TArray<AVLKing*> ByWall = Units;
		ByWall.Sort([Battle, Target](const AVLKing& A, const AVLKing& B) { return Battle->DistanceTo(Target, A.GetFeet()) < Battle->DistanceTo(Target, B.GetFeet()); });
		for (AVLKing* U : ByWall)
		{
			FVector P;
			if (!(bOwnFight && (For(U)->CannotReach(Target) || U->IsHolding())) && Battle->SiegeSlot(U, Target, false, 0.f, false, P))
			{
				Siege.Add(U, P);
			}
		}
	}
	int32 Taken = 0;
	for (int32 i = 0; i < N; ++i)
	{
		AVLKing* U = Units[i];
		UVLSwordsmanCombat* Combat = For(U);
		if (bOwnFight && Combat->CannotReach(Target))
		{
			continue;
		}
		++Taken;
		const FVector* Placed = Siege.Find(U);
		const FVector Slot = Placed ? *Placed : Slots.IsValidIndex(i) ? Slots[i] : FVector(Slots2D[i].X, Slots2D[i].Y, U->GetFeet().Z);
		TArray<FVector> Path;
		if (!bGrid || !Grid->FindPath(U->GetFeet(), Slot, Path) || Path.Num() == 0)       // each to its own place: the way round the dummy differs
		{
			Path = { Slot };
		}
		// (at a run when it is more than a few steps: the same rule as the chase's and the archers' walk into range)
		const bool bRunThere = bRun || FVector::Dist2D(U->GetFeet(), Slot) > ChargeBeyond;
		const bool bStay = bOwnFight && U->IsHolding();
		if (!Combat->Defer(U, Target, Path, bRunThere, bStay))
		{
			Combat->Start(U, Target, Path, bRunThere, bStay);
		}
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("attack: %d swordsman(men) on %s at %s%s"), Taken, *Target->GetName(), *Centre.ToCompactString(),
		Siege.Num() > 0 ? *FString::Printf(TEXT(", %d spread round its walls"), Siege.Num()) : TEXT(""));
	return Taken;
}

bool UVLSwordsmanCombat::Defer(const AVLKing* Unit, AActor* InTarget, const TArray<FVector>& Path, bool bRun, bool bStay)
{
	// PROTECT AN ATTACK UNDER WAY (the owner, 2026-11-30): a swing whose blow has yet to land is finished on the target
	// it was aimed at (if that still stands); the new one is taken up the moment the blow has landed (TickComponent).
	// Asked again meanwhile, the latest wins; the troop's beat (ReadyAt) is not touched either way.
	const UVLBattle* Battle = UVLBattle::Get(this);
	AActor* Now = Target.Get();
	if (!Unit || !Now || !Unit->IsSwingCommitted() || (Battle && !Battle->IsAlive(Now)))
	{
		return false;
	}
	if (InTarget == Now)
	{
		Pending = nullptr;          // (back to the one it is striking: nothing to change)
		PendingPath.Reset();
		return true;
	}
	if (CombatLog() && Pending.Get() != InTarget)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("%s finishes its swing at %s before it takes up %s"), *Unit->GetDisplayName(), *Now->GetName(), InTarget ? *InTarget->GetName() : TEXT("-"));
	}
	Pending = InTarget;
	PendingPath = Path;
	bPendingRun = bRun;
	bPendingStay = bStay;
	SetComponentTickEnabled(true);
	return true;
}

void UVLSwordsmanCombat::TakePending(AVLKing* Unit)
{
	AActor* Next = Pending.Get();
	const TArray<FVector> Path = MoveTemp(PendingPath);
	Pending = nullptr;
	PendingPath.Reset();
	if (Next && Unit)
	{
		Start(Unit, Next, Path, bPendingRun, bPendingStay);
	}
}

void UVLSwordsmanCombat::Start(AVLKing* Unit, AActor* InTarget, const TArray<FVector>& Path, bool bRun, bool bStay)
{
	Begin(InTarget);
	bStayPut = bStay;
	if (bStayPut)
	{
		return;                     // (holding its ground: it strikes from where it stands)
	}
	if (const AVLKing* Foe = Cast<AVLKing>(InTarget))
	{
		Chase(Unit, Foe);
	}
	else if (Path.Num() > 0)
	{
		Unit->FollowPath(Path, bRun);
	}
}

bool UVLSwordsmanCombat::CannotReach(const AActor* Other) const
{
	const UWorld* World = GetWorld();
	return Other && World && GaveUpOn.Get() == Other && World->GetTimeSeconds() - GaveUpAt < UnreachableSeconds;
}

void UVLSwordsmanCombat::Begin(AActor* InTarget)
{
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	if (InTarget != Target.Get())
	{
		Swings = 0;
	}
	// a fight taken up fresh (nothing to fight for a while): its first swing waits a moment, once it is in reach. A
	// mere change of target keeps the troop's beat as it is (ReadyAt)
	bFresh = Now - LastFightAt > FreshFightSeconds && Now - LastSwingAt > FreshFightSeconds;
	Target = InTarget;
	Pending = nullptr;
	PendingPath.Reset();
	bEngaged = false;
	bChasing = false;
	bApproached = false;
	bStayPut = false;           // (Start says when it holds its ground)
	Slot = 0;
	SiegeTry = 0;
	bSiegeSpot = false;
	StallClock = -1.f;
	RepathIn = 0.f;
	SetComponentTickEnabled(Target.IsValid());
}

void UVLSwordsmanCombat::Stop()
{
	if (Target.IsValid() && CombatLog())
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("%s leaves off %s after %d swing(s)"), *CastChecked<AVLKing>(GetOwner())->GetDisplayName(), *Target->GetName(), Swings);
	}
	Target = nullptr;
	Pending = nullptr;
	PendingPath.Reset();
	bEngaged = false;
	bChasing = false;
	SetComponentTickEnabled(false);
}

bool UVLSwordsmanCombat::CheckHeadway(AVLKing* Unit, float Dist, float DeltaTime)
{
	// BLOCKED MOVEMENT (the owner, 2026-11-30): an approach that neither moves it nor brings it closer is going
	// nowhere: another slot round the target (another way in); none of StallSlots got anywhere: the target is out of
	// its reach, and it lets go (as a chase that came no closer always did). No standing and trying again later.
	const FVector2D Pos(Unit->GetActorLocation());
	if (StallClock < 0.f)
	{
		StallClock = 0.f;
		StallAt = Pos;
		StallDist = Dist;
		return true;
	}
	StallClock += DeltaTime;
	if (StallClock < StallSeconds)
	{
		return true;
	}
	const bool bStuck = FVector2D::Distance(Pos, StallAt) < StallMove && StallDist - Dist < StallMove;
	StallClock = 0.f;
	StallAt = Pos;
	StallDist = Dist;
	if (!bStuck)
	{
		return true;
	}
	AActor* Goal = Target.Get();
	if (++Slot > StallSlots)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("%s cannot get at %s: gives up the chase"), *Unit->GetDisplayName(), Goal ? *Goal->GetName() : TEXT("-"));
		GaveUpOn = Goal;
		GaveUpAt = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		if (bChasing && Unit->HasOrder())
		{
			Unit->StopOrder();
		}
		Stop();
		return false;
	}
	if (CombatLog())
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("%s is blocked on its way to %s (%.0f cm off): tries slot %d"), *Unit->GetDisplayName(), Goal ? *Goal->GetName() : TEXT("-"), Dist, Slot);
	}
	return Chase(Unit, Goal);   // (at once, by the new slot; none within its permitted area: let go)
}

void UVLSwordsmanCombat::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AVLKing* Unit = Cast<AVLKing>(GetOwner());
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (!Unit || InPlayersHands(Unit) || Unit->IsGarrisoned() || Unit->IsDead())
	{
		Stop();                     // the player has taken this one over (or it has fallen)
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	// a target taken up while a blow was still to land: once it has landed (or its target is gone), on to the new one
	if (Pending.IsValid() || PendingPath.Num() > 0)
	{
		const AActor* Was = Target.Get();
		if (!Pending.IsValid() || (Battle && !Battle->IsAlive(Pending.Get())))
		{
			Pending = nullptr;      // (the new one has fallen meanwhile: on with the old)
			PendingPath.Reset();
		}
		else if (!Unit->IsSwingCommitted() || !Was || (Battle && !Battle->IsAlive(Was)))
		{
			TakePending(Unit);
		}
	}
	AActor* Dummy = Target.Get();
	if (!Dummy || (Battle && !Battle->IsAlive(Dummy)))
	{
		if (bChasing && Unit->HasOrder())
		{
			Unit->StopOrder();      // (its run at a foe that has just fallen: it stops there, and looks round for the next)
		}
		Stop();                     // the target is gone (fallen, destroyed)
		return;
	}
	LastFightAt = Now;
	const AVLKing* Foe = Cast<AVLKing>(Dummy);
	const float Dist = DistanceTo(Unit, Dummy);
	if (Unit->HasOrder())
	{
		if (!bChasing)
		{
			return;                 // on the way to its place (a building's, a dummy's), or marching on it in formation
		}
		// (a building's place along its walls: it walks on to it, not just into reach, so the crowd spreads round it)
		const bool bAtSpot = !bSiegeSpot || FVector::Dist2D(Unit->GetFeet(), ChasePoint) < 120.f;
		if ((Dist <= Reach && bAtSpot) || (Dist <= BlowReach && Unit->GetVelocity().Size2D() < 50.f))
		{
			// in reach (or within a blow's reach and getting no further in): the walk in stops and the fight starts
			Unit->StopOrder();
			bChasing = false;
		}
		else
		{
			// (a run taken up on an order that has since become a fight of its own: its place weighed against its
			// permitted area once; every fresh route after is chosen within it, Chase)
			if (!bAreaChecked && IsBounded(Unit))
			{
				bAreaChecked = true;
				if (Battle && !Battle->IsInPermittedArea(Unit, ChasePoint, AreaSlack) && !Chase(Unit, Dummy))
				{
					return;
				}
			}
			// on its way in: a fresh route while a foe keeps moving off (from where it was when the route was made)
			if (!CheckHeadway(Unit, Dist, DeltaTime))
			{
				return;
			}
			RepathIn -= DeltaTime;
			if (RepathIn <= 0.f && Foe && FVector::Dist2D(Foe->GetFeet(), ChasedAt) > 150.f)
			{
				Chase(Unit, Dummy);
			}
			return;
		}
	}
	else if (Dist > BlowReach && bStayPut)
	{
		// holding its ground: out of a blow's reach it only turns to the foe (UVLBattle lets go of one that stays off)
		bEngaged = false;
		const FVector Way = (Dummy->GetActorLocation() - Unit->GetActorLocation()).GetSafeNormal2D();
		if (!Way.IsNearlyZero())
		{
			Unit->SetActorRotation(FRotator(0.f, FMath::FixedTurn(Unit->GetActorRotation().Yaw, Way.Rotation().Yaw, TurnRate * DeltaTime), 0.f));
		}
		return;
	}
	else if (Dist > BlowReach)
	{
		// OUT OF STRIKING RANGE, standing (its walk in is over, the foe has stepped off, it was pushed out): it walks
		// in again at once, to a place within reach (the owner, 2026-11-30: no stepping in and standing to wait). Only
		// Reach..BlowReach is the hysteresis: anywhere within BlowReach it swings, beyond it it walks.
		if (!Foe && !bApproached && Dist > GiveUpBeyond)
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("%s could not get to %s (%.0f cm away): no attack"), *Unit->GetDisplayName(), *Dummy->GetName(), Dist);
			GaveUpOn = Dummy;
			GaveUpAt = Now;
			Stop();
			return;
		}
		bEngaged = false;
		if (!CheckHeadway(Unit, Dist, DeltaTime))
		{
			return;
		}
		// (a route that ended short of it: walked again after a quarter of a second at most; CheckHeadway counts)
		RepathIn = FMath::Min(RepathIn, 0.25f) - DeltaTime;
		if (RepathIn <= 0.f && !Unit->HasOrder())
		{
			Chase(Unit, Dummy);     // (within its permitted area in a fight of its own; none there: let go)
		}
		return;
	}
	StallClock = -1.f;              // (in reach: the next walk in is looked at afresh, from its own slot)
	Slot = 0;
	FVector To = Dummy->GetActorLocation() - Unit->GetActorLocation();
	To.Z = 0.f;
	if (Battle && (Battle->FindBuilding(Dummy) || Cast<AVLTroopShip>(Dummy)))
	{
		FVector Wall;
		Battle->DistanceTo(Dummy, Unit->GetFeet(), &Wall);
		To = Wall - Unit->GetActorLocation();
		To.Z = 0.f;
	}
	if (!bEngaged)
	{
		bEngaged = true;
		if (bFresh)
		{
			// (the start of a fight: each on its own beat, so a group that reaches its foe together does not swing as one)
			bFresh = false;
			ReadyAt = FMath::Max(ReadyAt, Now + FMath::FRandRange(0.05f, FMath::Max(FirstSwingDelay, 0.06f)));
		}
		if (!Foe || CombatLog())
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("%s engages %s from %.0f cm"), *Unit->GetDisplayName(), *Dummy->GetName(), Dist);
		}
	}
	if (To.Size() < 1.f || Unit->GetCharacterMovement()->IsFalling())
	{
		return;
	}
	const FVector Dir = To.GetSafeNormal();
	const FRotator Rot = Unit->GetActorRotation();
	const float WantYaw = Dir.Rotation().Yaw;
	Unit->SetActorRotation(FRotator(0.f, FMath::FixedTurn(Rot.Yaw, WantYaw, TurnRate * DeltaTime), 0.f));
	// THE TROOP'S BEAT (the owner, 2026-11-30): one swing every SwingInterval, whatever it swings at; a new target
	// neither restarts the wait nor cuts it short
	if (Now >= ReadyAt && FMath::Abs(FMath::FindDeltaAngleDegrees(Unit->GetActorRotation().Yaw, WantYaw)) <= FaceWithin)
	{
		ReadyAt = Now + FMath::Max(SwingInterval, 0.1f) * (1.f + FMath::FRandRange(-SwingJitter, SwingJitter));
		LastSwingAt = Now;
		++Swings;
		Unit->Attack();             // the next swing of the combo (the stance holds between them)
		if (CombatLog())
		{
			UE_LOG(LogSovereignRealms, Log, TEXT("%s swings at %s (%d), %.0f cm"), *Unit->GetDisplayName(), *Dummy->GetName(), Swings, Dist);
		}
	}
}

float UVLSwordsmanCombat::DistanceTo(const AVLKing* Unit, const AActor* To) const
{
	const UVLBattle* Battle = UVLBattle::Get(this);
	if (Battle && Battle->FindBuilding(To))
	{
		return FMath::Max(0.f, Battle->DistanceTo(To, Unit->GetFeet()) - VLRules::MeleeBuildingPad) + 100.f;     // to its hit box (a blade's)
	}
	if (const AVLTroopShip* Ship = Cast<AVLTroopShip>(To))
	{
		// to its hull's side, so that its BlowReach is the blow's own reach of a hull (VLRules::MeleeShipReach); a
		// hull out of a blade's reach in height is as far as can be
		if (FMath::Abs(Ship->GetActorLocation().Z - Unit->GetFeet().Z) >= VLRules::MeleeShipRise)
		{
			return TNumericLimits<float>::Max() * 0.5f;
		}
		return FMath::Max(0.f, Ship->HullDistance(Unit->GetFeet()) - (VLRules::MeleeShipReach - BlowReach));
	}
	// a unit or a dummy: across the ground, and the height beyond what a blade reaches up or down (a blow lands within
	// 150 cm of height: AVLKing::HitDummies). A foe on a ledge right above is not "in reach": it is walked to (or given
	// up, CheckHeadway), not swung at from below forever
	const FVector A = To->GetActorLocation(), B = Unit->GetActorLocation();
	const float Up = FMath::Max(0.f, float(FMath::Abs(A.Z - B.Z)) - 140.f);
	return FMath::Sqrt(float(FVector::DistSquared2D(A, B)) + Up * Up);
}

bool UVLSwordsmanCombat::IsBounded(const AVLKing* Unit) const
{
	// a fight of its own (UVLBattle's: bAutoAttack; its commander's orders are never bounded). A Guard's area, a ward's
	// and Hold's always hold; an aggressive unit's only while nobody strikes it (UVLBattle lets an aggressive chase go at
	// its leash only once it has not been struck for 2 s: TickAutoCombat)
	if (!Unit || !Unit->bAutoAttack)
	{
		return false;
	}
	if (Unit->Stance == EVLStance::Defensive || Unit->IsHolding() || Unit->IsHoldGuard())
	{
		return true;
	}
	const UVLCommand* Command = UVLCommand::Get(this);
	if (Command && Command->GuardWardOf(Unit))
	{
		return true;
	}
	const UWorld* World = GetWorld();
	return World && World->GetTimeSeconds() - Unit->LastStruckTime > 2.0;
}

bool UVLSwordsmanCombat::ApproachPoint(const AVLKing* Unit, const AActor* Goal, FVector& OutPoint) const
{
	const FVector Me = Unit->GetFeet();
	const UVLBattle* Battle = UVLBattle::Get(this);
	// (a blocked try: the next slot along, one way then the other, further each time)
	const float Turn = Slot == 0 ? 0.f : float((Slot + 1) / 2) * ((Slot % 2) ? 1.f : -1.f);
	const AVLTroopShip* Ship = Cast<AVLTroopShip>(Goal);
	const bool bWalls = Battle && (Battle->FindBuilding(Goal) || Ship);
	const AVLKing* Foe = Cast<AVLKing>(Goal);
	const FVector Centre = Foe ? Foe->GetFeet() : FVector(Goal->GetActorLocation().X, Goal->GetActorLocation().Y, Me.Z);
	const FVector2D C2(Centre);
	TFunction<FVector(float)> SlotAt;
	FVector Wall = Centre;
	bSiegeSpot = false;
	if (bWalls && !Ship)
	{
		// SPREAD ROUND A BUILDING (the owner, 2026-12-01): its own place along the walls (UVLBattle::SiegeSlot), kept
		// while it attacks the building; a blocked try (Slot moved on) takes the next free one. Outside its permitted
		// area in a fight of its own: the walls' own nearest point, as below
		const bool bNext = Slot > 0 && Slot != SiegeTry;
		SiegeTry = Slot;
		FVector P;
		UVLBattle* Sieges = UVLBattle::Get(this);
		if (Sieges && Sieges->SiegeSlot(Unit, Goal, false, 0.f, bNext, P))
		{
			if (!IsBounded(Unit) || Battle->IsInPermittedArea(Unit, P, AreaSlack))
			{
				OutPoint = P;
				bSiegeSpot = true;
				return true;
			}
			Sieges->ReleaseSiegeSlot(Unit);
		}
	}
	if (bWalls)
	{
		// a building, a ship's hull: a step out from the point of its walls nearest it (each attacker its own point)
		Battle->DistanceTo(Goal, Me, &Wall);
		FVector Out = (Me - Wall).GetSafeNormal2D();
		if (Out.IsNearlyZero())
		{
			Out = -Unit->GetActorForwardVector().GetSafeNormal2D();
		}
		const FVector Along(-Out.Y, Out.X, 0.f);
		const float Spacing = FMath::Max(RingSpacing, 40.f) * 1.5f;
		SlotAt = [Wall, Out, Along, Spacing, Me](float T)
		{
			const FVector P = Wall + Out * 80.f + Along * (T * Spacing);
			return FVector(P.X, P.Y, Me.Z);
		};
	}
	else
	{
		const FVector2D Mine = FVector2D(Me) - C2;
		const float MyBearing = Mine.SizeSquared() > 1.f ? FMath::Atan2(Mine.Y, Mine.X) : 0.f;
		// MILD SPREADING (the owner, 2026-11-30): those of its side on the same target near it each take their own slot
		// on a ring RingRadius round it (well within reach), RingSpacing apart, in the order of their bearings round it,
		// centred on the side they come from (as UVLSwordsmanCombat::OrderAttack places them round a dummy). Only where
		// it is walked to: it stops as soon as it is within Reach, so the spacing never keeps it from striking.
		TArray<float, TInlineAllocator<16>> Bearings;
		FVector2D Sum(FMath::Cos(MyBearing), FMath::Sin(MyBearing));
		if (Battle)
		{
			FVLUnits Near;
			Battle->UnitsNear(Centre, 900.f, Near);
			for (AVLKing* F : Near)
			{
				if (F == Unit || F->Team != Unit->Team || !F->IsAlive())
				{
					continue;
				}
				const UVLSwordsmanCombat* Other = For(F, false);
				if (!Other || Other->GetTarget() != Goal)
				{
					continue;
				}
				const FVector2D D = FVector2D(F->GetActorLocation()) - C2;
				if (D.SizeSquared() > 1.f)
				{
					const float B = FMath::Atan2(D.Y, D.X);
					Bearings.Add(B);
					Sum += FVector2D(FMath::Cos(B), FMath::Sin(B));
				}
			}
		}
		const float Mean = Sum.SizeSquared() > 0.01f ? FMath::Atan2(Sum.Y, Sum.X) : MyBearing;
		const float MyRel = FMath::FindDeltaAngleRadians(Mean, MyBearing);
		int32 Rank = 0;
		for (const float B : Bearings)
		{
			Rank += FMath::FindDeltaAngleRadians(Mean, B) < MyRel ? 1 : 0;
		}
		const int32 K = Bearings.Num() + 1;
		const float Radius = FMath::Max(RingRadius, 60.f);
		float Step = FMath::Max(RingSpacing, 40.f) / Radius;
		if (Step * float(K) > 2.f * PI)
		{
			Step = 2.f * PI / float(K);
		}
		const float Base = Mean + (float(Rank) - 0.5f * float(K - 1)) * Step;
		const UVLGrid* Grid = UVLGrid::Get(this);
		SlotAt = [C2, Centre, Me, Base, Step, Radius, Grid](float T)
		{
			const float Angle = Base + T * Step;
			FVector P(C2.X + FMath::Cos(Angle) * Radius, C2.Y + FMath::Sin(Angle) * Radius, Centre.Z);
			// (a slot on ground nobody stands on, a cliff, a wall: the point just short of it on its own line, as it was)
			if (Grid && Grid->IsBuilt() && Grid->NodeAt(P) == INDEX_NONE)
			{
				P = Centre + (Me - Centre).GetSafeNormal2D() * 110.f;
			}
			return P;
		};
	}
	OutPoint = SlotAt(Turn);
	if (!Battle || !IsBounded(Unit) || Battle->IsInPermittedArea(Unit, OutPoint, AreaSlack))
	{
		return true;
	}
	// THE PERMITTED AREA (a fight of its own, UVLBattle::IsInPermittedArea): that slot lies outside it. The others round
	// the target, either way, the nearest first; else the area's own nearest point to the target, if a blow reaches it
	// from there. None: there is no place within its area to strike it from
	for (int32 i = 1; i <= 8; ++i)
	{
		const FVector P = SlotAt(Turn + float((i + 1) / 2) * ((i % 2) ? 1.f : -1.f));
		if (Battle->IsInPermittedArea(Unit, P, AreaSlack))
		{
			OutPoint = P;
			return true;
		}
	}
	FVector AreaAt;
	float AreaRadius = -1.f;
	Battle->PermittedArea(Unit, AreaAt, AreaRadius);
	const FVector2D ToGoal = FVector2D(bWalls ? Wall : Centre) - FVector2D(AreaAt);
	FVector2D Edge = FVector2D(AreaAt) + ToGoal.GetSafeNormal() * FMath::Min(float(ToGoal.Size()), FMath::Max(AreaRadius, 0.f) + AreaSlack);
	if (bWalls && !Ship)
	{
		// A BUILDING: the point of its walls nearest the AREA's centre, not the one nearest the unit (2026-12-09, "if there
		// is a building close to them in the middle of a battle they will WALK back"). UVLBattle::CanPursue lets it go
		// for a building by the building's nearest point to the area; measured from the wall on the unit's side (a big
		// building, the unit beyond it or along it) the area's edge was often out of a blow's reach of the walls, so it
		// let go of a building it had just been allowed, and walked all the way back to its post in mid-battle. A step out
		// from that point towards the centre (as the slots: 80 cm), or the area's edge on that line.
		FVector Near;
		Battle->DistanceTo(Goal, AreaAt, &Near);
		const FVector2D ToNear = FVector2D(Near) - FVector2D(AreaAt);
		const float D = ToNear.Size();
		if (D > 1.f)
		{
			Edge = FVector2D(AreaAt) + ToNear / D * FMath::Min(FMath::Max(D - 80.f, 0.f), FMath::Max(AreaRadius, 0.f) + AreaSlack);
		}
	}
	const FVector P(Edge.X, Edge.Y, Me.Z);
	const float Gap = Ship ? Ship->HullDistance(P) - (VLRules::MeleeShipReach - BlowReach)
		: bWalls ? FMath::Max(0.f, Battle->DistanceTo(Goal, P) - VLRules::MeleeBuildingPad) + 100.f
		: float(FVector::Dist2D(P, Centre));
	if (Gap <= Reach)
	{
		OutPoint = P;
		return true;
	}
	return false;
}

void UVLSwordsmanCombat::LetGo(AVLKing* Unit, const AActor* Goal)
{
	UE_LOG(LogSovereignRealms, Log, TEXT("%s cannot get at %s from within its permitted area: lets it go"), *Unit->GetDisplayName(), Goal ? *Goal->GetName() : TEXT("-"));
	GaveUpOn = const_cast<AActor*>(Goal);
	GaveUpAt = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (bChasing && Unit->HasOrder())
	{
		Unit->StopOrder();
	}
	Stop();
	// (as UVLBattle's leash: a free unit away from its post walks straight back to it; one fighting back on an order or
	// on a walk takes that up again on the battle's next look, TickAutoCombat. Not while a foe it may go for is left
	// within its area, other than this one: it takes that one up at the next look, UVLBattle::HasFoeToFight, 2026-12-09)
	UVLBattle* Battle = UVLBattle::Get(this);
	const UVLCommand* Command = UVLCommand::Get(this);
	if (Battle && Command && !Unit->HasOrder() && !Unit->bAttackMove && !Unit->IsGarrisoned() && !Command->HasSavedAttack(Unit) && !Command->HasSavedWalk(Unit)
		&& !Command->FollowedBy(Unit) && !Command->GuardWardOf(Unit) && !Command->HasChain(Unit) && FVector::Dist2D(Unit->GetFeet(), Unit->Post) > 600.f
		&& !Battle->HasFoeToFight(Unit))
	{
		Unit->bAutoAttack = false;
		Battle->ReturnToPost(Unit);
	}
}

bool UVLSwordsmanCombat::Chase(AVLKing* Unit, const AActor* Goal)
{
	// to its place: its own slot round a foe or a dummy, a step out from a building's wall (within its permitted area in
	// a fight of its own: none there, it lets go)
	const FVector Me = Unit->GetFeet();
	FVector P;
	const bool bBounded = IsBounded(Unit);
	if (!ApproachPoint(Unit, Goal, P))
	{
		LetGo(Unit, Goal);
		return false;
	}
	ChasePoint = P;
	bAreaChecked = bBounded;
	const AVLKing* Foe = Cast<AVLKing>(Goal);
	ChasedAt = Foe ? Foe->GetFeet() : Goal->GetActorLocation();
	TArray<FVector> Path;
	UVLGrid* Grid = UVLGrid::Get(this);
	if (!(Grid && Grid->EnsureBuilt() && Grid->FindPath(Me, P, Path) && Path.Num() > 0))
	{
		Path = { P };
	}
	Unit->FollowPath(Path, FVector::Dist2D(Me, ChasedAt) > ChargeBeyond);
	bChasing = true;
	bApproached = true;
	bEngaged = false;
	RepathIn = RepathSeconds * FMath::FRandRange(0.8f, 1.2f);
	return true;
}

// ------------------------------------------------------------------------------------------------ console

namespace
{
	FAutoConsoleCommandWithWorldAndArgs CmdDummies(TEXT("vl.Dummies"), TEXT("log every training dummy: its number, where it stands and where it shows in the view (fractions, for vl.Click)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			UVLCommand* Command = UVLCommand::Get(World);
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			if (!Command)
			{
				return;
			}
			TArray<AActor*> Dummies;
			Command->GetDummies(Dummies);
			int32 SX = 1, SY = 1;
			if (PC)
			{
				PC->GetViewportSize(SX, SY);
			}
			for (int32 i = 0; i < Dummies.Num(); ++i)
			{
				FVector2D S = FVector2D::ZeroVector;
				const bool bSeen = PC && PC->ProjectWorldLocationToScreen(Dummies[i]->GetActorLocation() + FVector(0.f, 0.f, 80.f), S);
				UE_LOG(LogSovereignRealms, Log, TEXT("dummy %d %s at %s, in the view at %.3f %.3f%s"), i + 1, *Dummies[i]->GetName(), *Dummies[i]->GetActorLocation().ToCompactString(),
					S.X / FMath::Max(SX, 1), S.Y / FMath::Max(SY, 1), bSeen ? TEXT("") : TEXT(" (not in it)"));
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("%d training dummy(ies)"), Dummies.Num());
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdAttackDummy(TEXT("vl.AttackDummy"),
		TEXT("vl.AttackDummy <who> [N] [run]: order them to attack training dummy N of vl.Dummies (default: the one nearest them), as a left click on it does. who: selection | all | troops | swordsmen | archers | a name (Swordsman_2)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLCommand* Command = UVLCommand::Get(World);
			if (!Command || Args.Num() < 1)
			{
				return;
			}
			const FString& Who = Args[0];
			TArray<AVLKing*> Units;
			if (Who.Equals(TEXT("selection"), ESearchCase::IgnoreCase) || Who.Equals(TEXT("sel"), ESearchCase::IgnoreCase))
			{
				Command->GetSelection(Units);
			}
			else
			{
				const FString Name = Who.Replace(TEXT("_"), TEXT(" "));
				for (TActorIterator<AVLKing> It(World); It; ++It)
				{
					if (Who.Equals(TEXT("all"), ESearchCase::IgnoreCase)
						|| (Who.Equals(TEXT("troops"), ESearchCase::IgnoreCase) && It->IsTroop())
						|| (Who.Equals(TEXT("archers"), ESearchCase::IgnoreCase) && It->GetKind() == TEXT("Archer"))
						|| (Who.Equals(TEXT("swordsmen"), ESearchCase::IgnoreCase) && It->GetKind() == TEXT("Swordsman"))
						|| It->GetDisplayName().Equals(Name, ESearchCase::IgnoreCase))
					{
						Units.Add(*It);
					}
				}
			}
			TArray<AActor*> Dummies;
			Command->GetDummies(Dummies);
			if (Units.Num() == 0 || Dummies.Num() == 0)
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("attack: %d unit(s), %d dummy(ies): nothing to do"), Units.Num(), Dummies.Num());
				return;
			}
			AActor* Dummy = nullptr;
			if (Args.Num() > 1 && Args[1].IsNumeric())
			{
				Dummy = Dummies[FMath::Clamp(FCString::Atoi(*Args[1]) - 1, 0, Dummies.Num() - 1)];
			}
			else
			{
				const FVector From = Units[0]->GetActorLocation();
				Dummy = Dummies[0];
				for (AActor* D : Dummies)
				{
					if (FVector::DistSquared(D->GetActorLocation(), From) < FVector::DistSquared(Dummy->GetActorLocation(), From))
					{
						Dummy = D;
					}
				}
			}
			const int32 Ordered = Command->OrderAttack(Units, Dummy, Args.Last().Equals(TEXT("run"), ESearchCase::IgnoreCase));
			UE_LOG(LogSovereignRealms, Log, TEXT("attack order: %d of %d unit(s) on %s"), Ordered, Units.Num(), *Dummy->GetName());
		}));
}
