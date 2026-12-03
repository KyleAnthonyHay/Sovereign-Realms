// A building struck, damaged, falling: the chips, the smoke and the flames, the sections that fall. See VLDestruction.h.

#include "VLDestruction.h"
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLFX.h"
#include "NiagaraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"

namespace
{
	TAutoConsoleVariable<int32> CVarBreak(TEXT("vl.FX.Break"), 1, TEXT("1: a destroyed building's sections fall (rigid bodies); 0: it slumps into the ground as before 2026-12-03"));
	TAutoConsoleVariable<int32> CVarBreakCollapses(TEXT("vl.FX.Break.MaxCollapses"), 5, TEXT("buildings whose sections are falling at one time; one more slumps into the ground the old way"));
	TAutoConsoleVariable<int32> CVarBreakBodies(TEXT("vl.FX.Break.MaxBodies"), 20, TEXT("falling sections (rigid bodies) in the world at one time"));
	TAutoConsoleVariable<float> CVarBreakDistance(TEXT("vl.FX.Break.Distance"), 30000.f, TEXT("a building farther than this from the camera (cm) slumps the old way: no sections, no bodies"));
	TAutoConsoleVariable<float> CVarBreakSeconds(TEXT("vl.FX.Break.Seconds"), 3.2f, TEXT("the longest a falling section stays a rigid body before it sinks into the ground"));
	TAutoConsoleVariable<float> CVarBreakPush(TEXT("vl.FX.Break.Push"), 1.f, TEXT("scales the push the sections are thrown off with"));
	TAutoConsoleVariable<int32> CVarState(TEXT("vl.FX.State"), 1, TEXT("1: damaged buildings smoke (below vl.FX.State.Smoke of their health) and burn (below vl.FX.State.Fire); 0: none"));
	TAutoConsoleVariable<float> CVarStateSmoke(TEXT("vl.FX.State.Smoke"), 0.66f, TEXT("a building below this share of its health smokes"));
	TAutoConsoleVariable<float> CVarStateFire(TEXT("vl.FX.State.Fire"), 0.33f, TEXT("a building below this share of its health burns"));
	TAutoConsoleVariable<int32> CVarStateBuildings(TEXT("vl.FX.State.MaxBuildings"), 14, TEXT("damaged buildings that smoke or burn at one time (the nearest to the camera)"));
	TAutoConsoleVariable<float> CVarStateDistance(TEXT("vl.FX.State.Distance"), 40000.f, TEXT("no smoke or flames on a building farther than this from the camera (cm)"));

	UStaticMeshComponent* BuildingMesh(const AActor* A)
	{
		const AStaticMeshActor* SMA = Cast<AStaticMeshActor>(A);
		return SMA ? SMA->GetStaticMeshComponent() : (A ? A->FindComponentByClass<UStaticMeshComponent>() : nullptr);
	}

	/** Built of stone (chips of stone) or of timber (chips of wood)? */
	bool IsStone(EVLBuilding Kind)
	{
		return Kind == EVLBuilding::Castle || Kind == EVLBuilding::Tower || Kind == EVLBuilding::Treasury || Kind == EVLBuilding::Hall || Kind == EVLBuilding::Mine;
	}

	FRotator Along(const FVector& Normal)
	{
		return FRotationMatrix::MakeFromZ(Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector)).Rotator();
	}
}

UVLDestruction* UVLDestruction::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLDestruction>() : nullptr;
}

bool UVLDestruction::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVLDestruction::Deinitialize()
{
	Chunks.Reset();
	Collapses.Reset();
	Burning.Reset();
	FreeActors.Reset();
	Sets.Reset();
	KeptMeshes.Reset();
	Super::Deinitialize();
}

// ------------------------------------------------------------------------------------------------ the sections

const UVLDestruction::FBreakSet* UVLDestruction::SetFor(const UStaticMesh* Mesh)
{
	if (!Mesh)
	{
		return nullptr;
	}
	const FName Key = Mesh->GetFName();
	if (const FBreakSet* Have = Sets.Find(Key))
	{
		return Have;
	}
	FBreakSet Set;
	const FString Name = Mesh->GetName();
	auto LoadPart = [this, &Name](const FString& Part) -> UStaticMesh*
	{
		const FString Asset = Name + TEXT("_Brk") + Part;
		UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/FX/vfx/Break/%s.%s"), *Asset, *Asset), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (M)
		{
			KeptMeshes.Add(M);
		}
		return M;
	};
	Set.Base = LoadPart(TEXT("Base"));
	for (int32 i = 1; i <= 8; ++i)
	{
		UStaticMesh* M = LoadPart(FString::FromInt(i));
		if (!M)
		{
			break;
		}
		Set.Falling.Add(M);
	}
	// where its smoke and its flames come from. The roofs: the upper sections (with one layer only, the sections
	// themselves); the windows: the long walls of the lower sections
	TArray<FBox> Boxes;
	for (const UStaticMesh* M : Set.Falling)
	{
		Boxes.Add(M->GetBoundingBox());
	}
	if (Boxes.Num() == 0)
	{
		Boxes.Add(Mesh->GetBoundingBox());
	}
	float LowZ = BIG_NUMBER;
	for (const FBox& B : Boxes)
	{
		LowZ = FMath::Min(LowZ, float(B.Min.Z));
	}
	TArray<FBox> Upper, Lower;
	for (const FBox& B : Boxes)
	{
		(B.Min.Z > LowZ + 120.f ? Upper : Lower).Add(B);
	}
	const bool bLayers = Upper.Num() > 0;
	if (!bLayers)
	{
		Upper = Lower;
	}
	auto ByVolume = [](const FBox& A, const FBox& B) { return A.GetVolume() > B.GetVolume(); };
	Upper.Sort(ByVolume);
	Lower.Sort(ByVolume);
	for (int32 i = 0; i < FMath::Min(Upper.Num(), 2); ++i)
	{
		const FBox& B = Upper[i];
		Set.Roofs.Add(FVector(B.GetCenter().X, B.GetCenter().Y, B.Min.Z + B.GetSize().Z * (bLayers ? 0.55f : 0.8f)));
	}
	for (int32 i = 0; i < FMath::Min(Lower.Num(), 2) && Set.Windows.Num() < 3; ++i)
	{
		const FBox& B = Lower[i];
		const FVector C = B.GetCenter(), S = B.GetSize();
		const bool bLongX = S.X >= S.Y;
		const FVector Long = bLongX ? FVector(S.X, 0.f, 0.f) : FVector(0.f, S.Y, 0.f);
		const FVector Short = bLongX ? FVector(0.f, S.Y, 0.f) : FVector(S.X, 0.f, 0.f);
		const float Z = B.Min.Z + S.Z * (bLayers ? 0.6f : 0.35f);
		const FVector Mid(C.X, C.Y, Z);
		Set.Windows.Add(Mid - Short * 0.44f - Long * 0.22f);
		Set.Windows.Add(Mid + Short * 0.44f + Long * 0.22f);
		Set.Windows.Add(Mid - Short * 0.44f + Long * 0.25f);
	}
	Set.Windows.SetNum(FMath::Min(Set.Windows.Num(), 3));
	return &Sets.Add(Key, MoveTemp(Set));
}

AActor* UVLDestruction::TakeChunkActor(UBoxComponent*& OutBox, UStaticMeshComponent*& OutMesh)
{
	UWorld* World = GetWorld();
	while (FreeActors.Num() > 0)
	{
		AActor* A = FreeActors.Pop(EAllowShrinking::No);
		if (IsValid(A))
		{
			OutBox = Cast<UBoxComponent>(A->GetRootComponent());
			OutMesh = A->FindComponentByClass<UStaticMeshComponent>();
			if (OutBox && OutMesh)
			{
				return A;
			}
			A->Destroy();
		}
	}
	if (!World)
	{
		return nullptr;
	}
	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SP.ObjectFlags |= RF_Transient;
	AActor* A = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SP);
	if (!A)
	{
		return nullptr;
	}
	UBoxComponent* Box = NewObject<UBoxComponent>(A, TEXT("Body"));
	Box->SetMobility(EComponentMobility::Movable);
	// it strikes the ground, the other buildings and the other sections; never a unit, an arrow's trace or the camera
	Box->SetCollisionObjectType(ECC_PhysicsBody);
	Box->SetCollisionResponseToAllChannels(ECR_Ignore);
	Box->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Box->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
	Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Box->SetGenerateOverlapEvents(false);
	Box->SetCanEverAffectNavigation(false);
	Box->SetLinearDamping(0.2f);
	Box->SetAngularDamping(0.7f);
	// (it goes to sleep early: nothing of the game waits on where a section comes to rest)
	Box->BodyInstance.SleepFamily = ESleepFamily::Custom;
	Box->BodyInstance.CustomSleepThresholdMultiplier = 8.f;
	Box->BodyInstance.bUseCCD = false;
	Box->SetHiddenInGame(true);
	A->SetRootComponent(Box);
	Box->RegisterComponent();
	UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(A, TEXT("Section"));
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->SetCanEverAffectNavigation(false);
	Mesh->bAffectDistanceFieldLighting = false;
	Mesh->bAffectDynamicIndirectLighting = false;
	Mesh->SetupAttachment(Box);
	Mesh->RegisterComponent();
	OutBox = Box;
	OutMesh = Mesh;
	return A;
}

int32 UVLDestruction::NumBodies() const
{
	int32 N = 0;
	for (const FChunk& C : Chunks)
	{
		N += (C.bFalls && C.Sink < 0.f) ? 1 : 0;
	}
	return N;
}

bool UVLDestruction::Owns(const AActor* Building) const
{
	for (const FCollapse& C : Collapses)
	{
		if (C.Building.Get() == Building)
		{
			return true;
		}
	}
	return false;
}

bool UVLDestruction::BeginCollapse(const FVLBuildingState& B)
{
	UWorld* World = GetWorld();
	AActor* A = B.Actor.Get();
	UVLFX* Fx = UVLFX::Get(this);
	UStaticMeshComponent* Comp = BuildingMesh(A);
	if (!World || !A || !Fx || !Comp || !Comp->GetStaticMesh() || A->IsHidden() || B.Kind == EVLBuilding::Mine)
	{
		return false;
	}
	// (its smoke and flames end with it)
	for (int32 i = Burning.Num() - 1; i >= 0; --i)
	{
		if (Burning[i].Building.Get() == A)
		{
			StopBurn(Burning[i]);
			Burning.RemoveAtSwap(i);
		}
	}
	const FTransform T = Comp->GetComponentTransform();
	const float Far = Fx->ViewDistance(A->GetActorLocation());
	const FBreakSet* Set = (CVarBreak.GetValueOnGameThread() != 0 && Far <= CVarBreakDistance.GetValueOnGameThread()) ? SetFor(Comp->GetStaticMesh()) : nullptr;
	// what stands (the sections that fall; else the whole mesh): its box, for the dust at its foot
	FBox Stands(ForceInit);
	if (Set)
	{
		for (const UStaticMesh* M : Set->Falling)
		{
			Stands += M->GetBoundingBox();
		}
	}
	if (!Stands.IsValid)
	{
		Stands = Comp->GetStaticMesh()->GetBoundingBox();
	}
	{
		const FVector C = Stands.GetCenter(), S = Stands.GetSize();
		const FVector Long = S.X >= S.Y ? FVector(S.X, 0.f, 0.f) : FVector(0.f, S.Y, 0.f);
		const float Size = float(FMath::Max(S.X, S.Y));
		const FVector Foot(C.X, C.Y, Stands.Min.Z + 40.f);
		if (Size > 1300.f)
		{
			Fx->Burst(EVLFx::DustBurst, T.TransformPosition(Foot - Long * 0.22f));
			Fx->Burst(EVLFx::DustBurst, T.TransformPosition(Foot + Long * 0.22f));
		}
		else
		{
			Fx->Burst(EVLFx::DustBurst, T.TransformPosition(Foot));
		}
	}
	if (!Set || Set->Falling.Num() == 0 || Collapses.Num() >= CVarBreakCollapses.GetValueOnGameThread()
		|| NumBodies() + Set->Falling.Num() > CVarBreakBodies.GetValueOnGameThread())
	{
		++Slumped;
		return false;
	}

	// ---- its own mesh goes, its sections stand in its place
	A->SetActorHiddenInGame(true);
	TInlineComponentArray<UPrimitiveComponent*> Prims(A);
	for (UPrimitiveComponent* P : Prims)
	{
		P->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Ignore);     // (its own walls, still up for the troops until the footprint is freed, stop no section)
	}
	auto Dress = [Comp](UStaticMeshComponent* To, UStaticMesh* Mesh)
	{
		To->SetStaticMesh(Mesh);
		To->EmptyOverrideMaterials();
		// the building's own materials, slot by slot (the enemy's red cloth)
		const TArray<FStaticMaterial>& Slots = Mesh->GetStaticMaterials();
		for (int32 i = 0; i < Slots.Num(); ++i)
		{
			const int32 Own = Comp->GetMaterialIndex(Slots[i].MaterialSlotName);
			if (UMaterialInterface* M = Own != INDEX_NONE ? Comp->GetMaterial(Own) : nullptr)
			{
				To->SetMaterial(i, M);
			}
		}
		To->SetCastShadow(Comp->CastShadow);
	};
	const FVector Scale = T.GetScale3D();
	float LowZ = BIG_NUMBER, HighZ = -BIG_NUMBER;
	FVector Middle = FVector::ZeroVector;
	for (const UStaticMesh* M : Set->Falling)
	{
		const FVector C = M->GetBoundingBox().GetCenter();
		LowZ = FMath::Min(LowZ, float(C.Z));
		HighZ = FMath::Max(HighZ, float(C.Z));
		Middle += C / float(Set->Falling.Num());
	}
	const float Push = CVarBreakPush.GetValueOnGameThread();
	for (UStaticMesh* M : Set->Falling)
	{
		UBoxComponent* Box = nullptr;
		UStaticMeshComponent* Mesh = nullptr;
		AActor* Chunk = TakeChunkActor(Box, Mesh);
		if (!Chunk)
		{
			continue;
		}
		const FBox LB = M->GetBoundingBox();
		const FVector LC = LB.GetCenter();
		Box->SetSimulatePhysics(false);
		Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Box->SetBoxExtent(LB.GetExtent() * Scale.GetAbs() * 0.94f, false);
		Chunk->SetActorTransform(FTransform(T.GetRotation(), T.TransformPosition(LC)), false, nullptr, ETeleportType::ResetPhysics);
		Dress(Mesh, M);
		Mesh->SetWorldTransform(T);
		Chunk->SetActorHiddenInGame(false);
		Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);

		FChunk C;
		C.Actor = Chunk;
		C.Box = Box;
		C.Mesh = Mesh;
		C.Building = A;
		// the higher, the sooner and the harder: the roof is thrown off, the walls topple after it
		const float H = HighZ > LowZ + 50.f ? float((LC.Z - LowZ) / (HighZ - LowZ)) : 0.f;
		FVector Out = T.TransformVector(FVector(LC.X - Middle.X, LC.Y - Middle.Y, 0.f));
		Out.Z = 0.f;
		if (Out.SizeSquared() < FMath::Square(40.f))
		{
			Out = FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), 0.f);
		}
		Out = Out.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
		C.Velocity = (Out * (90.f + 230.f * H + FMath::FRandRange(0.f, 70.f)) + FVector::UpVector * (40.f + 200.f * H * FMath::FRandRange(0.6f, 1.f))) * Push;
		C.Spin = (FVector::CrossProduct(FVector::UpVector, Out) * (20.f + 70.f * H + FMath::FRandRange(0.f, 25.f)) + FMath::VRand() * 15.f) * Push;
		C.Delay = H > 0.5f ? FMath::FRandRange(0.f, 0.12f) : 0.25f + FMath::FRandRange(0.f, 0.25f);
		C.Life = H > 0.5f ? CVarBreakSeconds.GetValueOnGameThread() : FMath::Min(CVarBreakSeconds.GetValueOnGameThread(), 1.6f + FMath::FRandRange(0.f, 0.4f));
		C.SinkSeconds = 1.4f;
		Chunks.Add(C);
	}
	if (Set->Base)
	{
		// what does not fall sinks into the ground, as the whole building did
		UBoxComponent* Box = nullptr;
		UStaticMeshComponent* Mesh = nullptr;
		if (AActor* Chunk = TakeChunkActor(Box, Mesh))
		{
			Box->SetSimulatePhysics(false);
			Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Chunk->SetActorTransform(T, false, nullptr, ETeleportType::ResetPhysics);
			Dress(Mesh, Set->Base);
			Mesh->SetWorldTransform(T);
			Chunk->SetActorHiddenInGame(false);
			FChunk C;
			C.Actor = Chunk;
			C.Box = Box;
			C.Mesh = Mesh;
			C.Building = A;
			C.bFalls = false;
			C.Delay = 0.5f;
			C.SinkSeconds = 2.0f;
			C.Depth = float(Set->Base->GetBoundingBox().GetSize().Z * FMath::Abs(Scale.Z)) + 80.f;
			Chunks.Add(C);
		}
	}
	FCollapse Entry;
	Entry.Building = A;
	Collapses.Add(Entry);
	++Broken;
	return true;
}

void UVLDestruction::TickChunks(float Dt)
{
	UVLFX* Fx = UVLFX::Get(this);
	for (int32 i = Chunks.Num() - 1; i >= 0; --i)
	{
		FChunk& C = Chunks[i];
		AActor* A = C.Actor.Get();
		UBoxComponent* Box = C.Box.Get();
		if (!A || !Box)
		{
			Chunks.RemoveAtSwap(i);
			continue;
		}
		C.Age += Dt;
		if (C.Sink < 0.f)
		{
			bool bSink = false;
			if (!C.bFalls)
			{
				bSink = C.Age >= C.Delay;
			}
			else if (!C.bLoose)
			{
				if (C.Age >= C.Delay)
				{
					C.bLoose = true;
					Box->SetSimulatePhysics(true);
					Box->SetPhysicsLinearVelocity(C.Velocity);
					Box->SetPhysicsAngularVelocityInDegrees(C.Spin);
				}
			}
			else
			{
				const float Loose = C.Age - C.Delay;
				bSink = Loose >= C.Life || (Loose > 0.6f && !Box->RigidBodyIsAwake());
			}
			if (bSink)
			{
				C.Sink = 0.f;
				if (C.bFalls)
				{
					Box->SetSimulatePhysics(false);
					Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					C.Depth = float(Box->Bounds.BoxExtent.Z) * 2.f + 60.f;
					if (Fx)
					{
						Fx->Burst(EVLFx::DustPuff, FVector(Box->Bounds.Origin.X, Box->Bounds.Origin.Y, Box->Bounds.Origin.Z - Box->Bounds.BoxExtent.Z + 30.f), FRotator::ZeroRotator, 1.6f);
					}
				}
				C.SinkFrom = A->GetActorLocation();
			}
		}
		else
		{
			C.Sink += Dt;
			const float T = FMath::Clamp(C.Sink / FMath::Max(C.SinkSeconds, 0.1f), 0.f, 1.f);
			A->SetActorLocation(C.SinkFrom - FVector(0.f, 0.f, C.Depth * T * T), false, nullptr, ETeleportType::TeleportPhysics);
			if (T >= 1.f)
			{
				A->SetActorHiddenInGame(true);
				if (UStaticMeshComponent* Mesh = C.Mesh.Get())
				{
					Mesh->SetStaticMesh(nullptr);
				}
				FreeActors.Add(A);
				Chunks.RemoveAtSwap(i);
			}
		}
	}
	for (int32 i = Collapses.Num() - 1; i >= 0; --i)
	{
		FCollapse& Col = Collapses[i];
		Col.Age += Dt;
		bool bAny = false;
		for (const FChunk& C : Chunks)
		{
			bAny = bAny || C.Building == Col.Building;
		}
		// (the battle frees the footprint 2.6 s after the fall began: it is this building's fall until then)
		if (!bAny && Col.Age > 3.f)
		{
			Collapses.RemoveAtSwap(i);
		}
	}
}

// ------------------------------------------------------------------------------------------------ smoking, burning

void UVLDestruction::StopBurn(FBurn& Burn)
{
	UVLFX* Fx = UVLFX::Get(this);
	for (TWeakObjectPtr<UNiagaraComponent>& L : Burn.Loops)
	{
		UNiagaraComponent* C = L.Get();
		if (Fx && C)
		{
			Fx->StopLoop(C);
		}
	}
	Burn.Loops.Reset();
	Burn.State = 0;
}

void UVLDestruction::StartBurn(FBurn& Burn, int32 State)
{
	StopBurn(Burn);
	Burn.State = State;
	UVLFX* Fx = UVLFX::Get(this);
	const AActor* A = Burn.Building.Get();
	const UStaticMeshComponent* Comp = BuildingMesh(A);
	const FBreakSet* Set = Comp ? SetFor(Comp->GetStaticMesh()) : nullptr;
	if (!Fx || !Set || State <= 0)
	{
		return;
	}
	const FTransform T = Comp->GetComponentTransform();
	auto Add = [&](EVLFx Kind, const FVector& Local, float Scale = 1.f)
	{
		if (UNiagaraComponent* C = Fx->StartLoop(Kind, T.TransformPosition(Local), Scale))
		{
			Burn.Loops.Add(C);
		}
	};
	for (int32 i = 0; i < Set->Roofs.Num(); ++i)
	{
		Add(EVLFx::SmokeColumn, Set->Roofs[i] + FVector(0.f, 0.f, State >= 2 ? 90.f : 20.f));
		if (State >= 2)
		{
			Add(EVLFx::FireMedium, Set->Roofs[i]);
		}
	}
	if (State >= 2)
	{
		for (const FVector& W : Set->Windows)
		{
			Add(EVLFx::FireSmall, W);
		}
		if (Set->Roofs.Num() > 0)
		{
			Add(EVLFx::Embers, Set->Roofs[0] + FVector(0.f, 0.f, 60.f));
		}
	}
}

void UVLDestruction::TickStates()
{
	UVLBattle* Battle = UVLBattle::Get(this);
	UVLFX* Fx = UVLFX::Get(this);
	if (!Battle || !Fx)
	{
		return;
	}
	struct FWant
	{
		AActor* Building;
		int32 State;
		float Far;
	};
	TArray<FWant, TInlineAllocator<32>> Want;
	if (CVarState.GetValueOnGameThread() != 0)
	{
		const float Smoke = CVarStateSmoke.GetValueOnGameThread(), Fire = CVarStateFire.GetValueOnGameThread();
		const float Reach = CVarStateDistance.GetValueOnGameThread();
		const FVector Eye = Fx->ViewPoint();
		for (const FVLBuildingState& B : Battle->GetBuildings())
		{
			AActor* A = B.Actor.Get();
			if (!A || !B.IsAlive() || B.IsSite() || B.Team < 0 || B.MaxHealth <= 0.f || A->IsHidden())
			{
				continue;
			}
			const float Share = B.Health / B.MaxHealth;
			const int32 State = Share < Fire ? 2 : (Share < Smoke ? 1 : 0);
			const float Far = float(FVector::Dist(Eye, A->GetActorLocation()));
			if (State > 0 && Far <= Reach)
			{
				Want.Add({ A, State, Far });
			}
		}
		Want.Sort([](const FWant& X, const FWant& Y) { return X.Far < Y.Far; });
		Want.SetNum(FMath::Min(Want.Num(), FMath::Max(CVarStateBuildings.GetValueOnGameThread(), 0)), EAllowShrinking::No);
	}
	// what no longer smokes or burns (mended, fallen, out of sight), and what does so differently
	for (int32 i = Burning.Num() - 1; i >= 0; --i)
	{
		const FWant* W = Want.FindByPredicate([&](const FWant& X) { return X.Building == Burning[i].Building.Get(); });
		if (!W)
		{
			StopBurn(Burning[i]);
			Burning.RemoveAtSwap(i);
		}
	}
	for (const FWant& W : Want)
	{
		FBurn* Have = Burning.FindByPredicate([&](const FBurn& X) { return X.Building.Get() == W.Building; });
		if (!Have)
		{
			Have = &Burning.AddDefaulted_GetRef();
			Have->Building = W.Building;
		}
		if (Have->State != W.State)
		{
			StartBurn(*Have, W.State);
		}
	}
}

void UVLDestruction::Tick(float DeltaSeconds)
{
	const UWorld* World = GetWorld();
	if (!World || World->IsPaused())
	{
		return;
	}
	if (Chunks.Num() > 0 || Collapses.Num() > 0)
	{
		TickChunks(DeltaSeconds);
	}
	StateClock -= DeltaSeconds;
	if (StateClock <= 0.f)
	{
		StateClock = 0.2f;
		TickStates();
	}
}

// ------------------------------------------------------------------------------------------------ struck

void UVLDestruction::ArrowHit(const UObject* WorldContext, AActor* Building, const FVector& At, const FVector& Normal)
{
	UVLFX* Fx = UVLFX::Get(WorldContext);
	const UVLBattle* Battle = UVLBattle::Get(WorldContext);
	const FVLBuildingState* B = Battle ? Battle->FindBuilding(Building) : nullptr;
	if (!Fx || !B || !B->IsAlive())
	{
		return;
	}
	const FVector N = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	Fx->Burst(IsStone(B->Kind) ? EVLFx::ImpactStone : EVLFx::ImpactWood, At + N * 8.f, Along(N));
}

void UVLDestruction::StoneHit(const UObject* WorldContext, AActor* Building, const FVector& At)
{
	UVLFX* Fx = UVLFX::Get(WorldContext);
	if (!Fx)
	{
		return;
	}
	const UVLBattle* Battle = UVLBattle::Get(WorldContext);
	const FVLBuildingState* B = (Battle && Building) ? Battle->FindBuilding(Building) : nullptr;
	if (!B)
	{
		Fx->Burst(EVLFx::ImpactDirt, At + FVector(0.f, 0.f, 10.f), FRotator::ZeroRotator, 1.5f);
		return;
	}
	// where it met the building: the roof or the wall top over the point it was thrown at (which is inside the walls)
	FVector P = At + FVector(0.f, 0.f, 150.f);
	FVector N = FVector::UpVector;
	if (UStaticMeshComponent* Comp = BuildingMesh(Building))
	{
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(VLStoneHit), true);
		if (Comp->LineTraceComponent(Hit, At + FVector(0.f, 0.f, 3000.f), At - FVector(0.f, 0.f, 100.f), Params))
		{
			P = Hit.ImpactPoint;
			N = (Hit.ImpactNormal + FVector::UpVector).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
		}
	}
	Fx->Burst(EVLFx::DebrisBurst, P + N * 20.f, Along(N));
	Fx->Burst(IsStone(B->Kind) ? EVLFx::ImpactStone : EVLFx::ImpactWood, P + N * 20.f, Along(N), 1.6f);
}

void UVLDestruction::LogStats() const
{
	int32 Sinking = 0;
	for (const FChunk& C : Chunks)
	{
		Sinking += C.Sink >= 0.f ? 1 : 0;
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("fx: %d building(s) falling in sections (%d bodies, %d section(s) sinking, %d actor(s) in the pool); since the map opened %d fell in sections, %d slumped; %d building(s) smoking or burning"),
		Collapses.Num(), NumBodies(), Sinking, FreeActors.Num(), Broken, Slumped, Burning.Num());
	for (const FBurn& B : Burning)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("fx:   %s %s (%d loop(s))"), B.Building.IsValid() ? *B.Building->GetName() : TEXT("-"), B.State >= 2 ? TEXT("burning") : TEXT("smoking"), B.Loops.Num());
	}
}

// ------------------------------------------------------------------------------------------------ console

namespace
{
	FAutoConsoleCommandWithWorldAndArgs CmdFx(TEXT("vl.FX"),
		TEXT("vl.FX: what effects are alive. vl.FX play <name> X Y Z [scale]: one effect of /Game/FX/vfx there (a loop runs 6 s). vl.FX health <0..1> [enemy|all]: every building's health to that share. vl.FX collapse [n|all] [enemy]: the n buildings nearest the camera fall (never a castle). vl.FX arrow X Y Z / vl.FX stone X Y Z: an arrow / a catapult's stone strikes there"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UVLFX* Fx = UVLFX::Get(World);
			UVLDestruction* D = UVLDestruction::Get(World);
			UVLBattle* Battle = UVLBattle::Get(World);
			if (!Fx || !D)
			{
				return;
			}
			auto Num = [&Args](int32 i, float Default) { return Args.IsValidIndex(i) ? FCString::Atof(*Args[i]) : Default; };
			const FString Verb = Args.Num() > 0 ? Args[0].ToLower() : FString();
			if (Verb == TEXT("play") && Args.Num() >= 5)
			{
				const EVLFx Kind = UVLFX::KindByName(Args[1]);
				const FVector At(Num(2, 0.f), Num(3, 0.f), Num(4, 0.f));
				if (Kind == EVLFx::Count)
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("vl.FX play: no effect named %s"), *Args[1]);
				}
				else if (UVLFX::IsLoop(Kind))
				{
					if (UNiagaraComponent* Loop = Fx->StartLoop(Kind, At, Num(5, 1.f)))
					{
						FTimerHandle Handle;
						World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(Fx, [Fx, Weak = TWeakObjectPtr<UNiagaraComponent>(Loop)]()
						{
							UNiagaraComponent* C = Weak.Get();
							Fx->StopLoop(C);
						}), Num(6, 6.f), false);
						UE_LOG(LogSovereignRealms, Log, TEXT("vl.FX play: %s at %s"), UVLFX::NameOf(Kind), *At.ToCompactString());
					}
				}
				else if (Fx->Burst(Kind, At, FRotator::ZeroRotator, Num(5, 1.f)))
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("vl.FX play: %s at %s"), UVLFX::NameOf(Kind), *At.ToCompactString());
				}
				else
				{
					UE_LOG(LogSovereignRealms, Log, TEXT("vl.FX play: %s left out (too far, over its cap, or no asset)"), UVLFX::NameOf(Kind));
				}
			}
			else if (Verb == TEXT("health") && Battle && Args.Num() >= 2)
			{
				const float Share = FMath::Clamp(Num(1, 1.f), 0.01f, 1.f);
				const FString Who = Args.Num() > 2 ? Args[2].ToLower() : TEXT("all");
				int32 N = 0;
				for (FVLBuildingState& B : Battle->GetBuildingsMutable())
				{
					if (B.IsAlive() && !B.IsSite() && B.Team >= 0 && (Who == TEXT("all") || (Who == TEXT("enemy")) == (B.Team == 1)))
					{
						B.Health = FMath::Max(1.f, B.MaxHealth * Share);
						++N;
					}
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("vl.FX health: %d building(s) at %.0f%% of their health"), N, Share * 100.f);
			}
			else if (Verb == TEXT("collapse") && Battle)
			{
				const bool bAll = Args.Num() > 1 && Args[1].ToLower() == TEXT("all");
				const int32 Count = bAll ? MAX_int32 : FMath::Max(1, FMath::RoundToInt(Num(1, 1.f)));
				const bool bEnemy = Args.Num() > 2 && Args[2].ToLower() == TEXT("enemy");
				const bool bMine = Args.Num() > 2 && Args[2].ToLower() == TEXT("mine");
				TArray<TPair<float, AActor*>> Near;
				for (const FVLBuildingState& B : Battle->GetBuildings())
				{
					AActor* A = B.Actor.Get();
					if (A && B.IsAlive() && B.Team >= 0 && B.Kind != EVLBuilding::Castle && B.Kind != EVLBuilding::Mine && (!bEnemy || B.Team == 1) && (!bMine || B.Team == 0))
					{
						Near.Emplace(Fx->ViewDistance(A->GetActorLocation()), A);
					}
				}
				Near.Sort([](const TPair<float, AActor*>& X, const TPair<float, AActor*>& Y) { return X.Key < Y.Key; });
				int32 N = 0;
				for (const TPair<float, AActor*>& P : Near)
				{
					if (N >= Count)
					{
						break;
					}
					Battle->Damage(P.Value, 1.e9f, nullptr, 1 - Battle->TeamOf(P.Value));
					++N;
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("vl.FX collapse: %d building(s) brought down"), N);
			}
			else if ((Verb == TEXT("arrow") || Verb == TEXT("stone")) && Battle && Args.Num() >= 4)
			{
				const FVector At(Num(1, 0.f), Num(2, 0.f), Num(3, 0.f));
				AActor* Wall = Battle->BuildingAt(At, 0, 300.f);
				Wall = Wall ? Wall : Battle->BuildingAt(At, 1, 300.f);
				if (Verb == TEXT("arrow"))
				{
					UVLDestruction::ArrowHit(World, Wall, At, FVector(Num(4, 0.f), Num(5, 0.f), Num(6, 1.f)));
				}
				else
				{
					UVLDestruction::StoneHit(World, Wall, At);
				}
				UE_LOG(LogSovereignRealms, Log, TEXT("vl.FX %s at %s: %s"), *Verb, *At.ToCompactString(), Wall ? *Wall->GetName() : TEXT("no building there"));
			}
			else
			{
				Fx->LogStats();
				D->LogStats();
			}
		}));
}
