// A building struck, damaged, falling: the chips, the smoke and the flames, the sections that fall. See VLDestruction.h.

#include "VLDestruction.h"
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLFX.h"
#include "VLGrid.h"
#include "VLMaps.h"
#include "VLNinja.h"
#include "NiagaraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/DecalComponent.h"
#include "Math/RandomStream.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"
#include "Materials/MaterialInterface.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "GeometryCollection/GeometryCollection.h"
#include "GeometryCollection/GeometryCollectionClusteringUtility.h"
#include "GeometryCollection/GeometryCollectionEngineConversion.h"
#include "UObject/SavePackage.h"
#endif

namespace
{
	TAutoConsoleVariable<int32> CVarBreak(TEXT("vl.FX.Break"), 1, TEXT("1: a destroyed building's sections fall (rigid bodies); 0: it slumps into the ground as before 2026-12-03"));
	TAutoConsoleVariable<int32> CVarBreakCollapses(TEXT("vl.FX.Break.MaxCollapses"), 5, TEXT("buildings whose sections are falling at one time; one more slumps into the ground the old way"));
	TAutoConsoleVariable<int32> CVarBreakBodies(TEXT("vl.FX.Break.MaxBodies"), 20, TEXT("falling sections (rigid bodies) in the world at one time"));
	TAutoConsoleVariable<float> CVarBreakDistance(TEXT("vl.FX.Break.Distance"), 30000.f, TEXT("a building farther than this from the camera (cm) slumps the old way: no sections, no bodies"));
	TAutoConsoleVariable<float> CVarBreakSeconds(TEXT("vl.FX.Break.Seconds"), 3.2f, TEXT("the longest a falling section stays a rigid body before it sinks into the ground"));
	TAutoConsoleVariable<float> CVarBreakPush(TEXT("vl.FX.Break.Push"), 1.f, TEXT("scales the push the sections are thrown off with"));
	// (2026-12-09, the second-generation maps: a building falls in the fragments Tools/fx/building_grid.py cut it into)
	TAutoConsoleVariable<int32> CVarGrid(TEXT("vl.FX.Break.Grid"), 1, TEXT("1: on a second-generation map a destroyed building falls in its grid fragments (/Game/FX/vfx/Break/<mesh>_Grd*: Tools/fx/building_grid.py); 0: in its few sections, as everywhere else"));
	TAutoConsoleVariable<int32> CVarGridBodies(TEXT("vl.FX.Break.Grid.MaxBodies"), 44, TEXT("grid fragments (rigid bodies) in the world at one time; a building that would go over it falls in its sections instead, or slumps"));
	TAutoConsoleVariable<int32> CVarChaos(TEXT("vl.FX.Break.Chaos"), 1, TEXT("1: where FluidNinja runs (a second-generation map) a building's grid fragments fall as one Chaos Geometry Collection (/Game/FX/vfx/Break/GC_<mesh>), whose chunks FluidNinja's own destructibles reader takes for the dust and the fire off them; 0: as separate rigid boxes, fed to FluidNinja by the game"));
	TAutoConsoleVariable<float> CVarGridPush(TEXT("vl.FX.Break.Grid.Push"), 1.f, TEXT("scales how hard the grid fragments are pushed outwards as they are let go (1: a crumble, not a blast)"));
	TAutoConsoleVariable<float> CVarGridSeconds(TEXT("vl.FX.Break.Grid.Seconds"), 3.0f, TEXT("the longest a grid fragment stays a rigid body (it falls, tumbles and lies as rubble) before it sinks; the footprint is given back to the troops 0.6 s after that, the rubble then half under. Set it the same on every machine of a match"));
	TAutoConsoleVariable<int32> CVarState(TEXT("vl.FX.State"), 1, TEXT("1: damaged buildings smoke (below vl.FX.State.Smoke of their health) and burn (below vl.FX.State.Fire); 0: none"));
	TAutoConsoleVariable<float> CVarStateSmoke(TEXT("vl.FX.State.Smoke"), 0.66f, TEXT("a building below this share of its health smokes"));
	TAutoConsoleVariable<float> CVarStateFire(TEXT("vl.FX.State.Fire"), 0.33f, TEXT("a building below this share of its health burns"));
	TAutoConsoleVariable<int32> CVarStateBuildings(TEXT("vl.FX.State.MaxBuildings"), 14, TEXT("damaged buildings that smoke or burn at one time (the nearest to the camera)"));
	TAutoConsoleVariable<int32> CVarStatePatches(TEXT("vl.FX.State.MaxPatches"), 96, TEXT("patches of flame on all burning buildings together (the nearest buildings get theirs first; every burning one keeps five)"));
	TAutoConsoleVariable<int32> CVarStateChar(TEXT("vl.FX.State.Char"), 1, TEXT("1: a burning patch chars the surface round it (a scorch decal with glowing embers); 0: none"));
	TAutoConsoleVariable<int32> CVarChimneys(TEXT("vl.FX.Chimneys"), 24, TEXT("chimneys, the nearest to the camera within 300 m, that smoke: the game's buildings and the level's houses that have one (the light everyday smoke; 0: none)"));
	TAutoConsoleVariable<float> CVarStateWreck(TEXT("vl.FX.State.WreckFire"), 7.f, TEXT("seconds a small fire and its light stay in the rubble of a building that fell while it burned (0: none); at most 4 at once"));
	TAutoConsoleVariable<float> CVarStateDistance(TEXT("vl.FX.State.Distance"), 40000.f, TEXT("no smoke or flames on a building farther than this from the camera (cm)"));

	UStaticMeshComponent* BuildingMesh(const AActor* A)
	{
		const AStaticMeshActor* SMA = Cast<AStaticMeshActor>(A);
		return SMA ? SMA->GetStaticMeshComponent() : (A ? A->FindComponentByClass<UStaticMeshComponent>() : nullptr);
	}

	/** Built of stone (chips of stone) or of timber (chips of wood)? */
	bool IsStone(EVLBuilding Kind)
	{
		return Kind == EVLBuilding::Castle || Kind == EVLBuilding::Tower || Kind == EVLBuilding::Treasury || Kind == EVLBuilding::Hall || Kind == EVLBuilding::Mine
			|| Kind == EVLBuilding::CatapultTower;
	}

	FRotator Along(const FVector& Normal)
	{
		return FRotationMatrix::MakeFromZ(Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector)).Rotator();
	}

	/** What a building's dust is like when a stone strikes it (UVLNinja: FluidNinja's dust on the second-generation maps). */
	EVLNinjaSurface DustOf(EVLBuilding Kind)
	{
		return IsStone(Kind) ? EVLNinjaSurface::Stone : ((Kind == EVLBuilding::Granary || Kind == EVLBuilding::Farm) ? EVLNinjaSurface::Thatch : EVLNinjaSurface::Wood);
	}

	/** What the open ground is at a point, from the name of the material under it (the terrain is baked block meshes
	 *  whose collision is their own faces: a trace knows the face, and so its material). False: water (no dust). */
	bool GroundDust(const UObject* WorldContext, const FVector& At, EVLNinjaSurface& Out)
	{
		Out = EVLNinjaSurface::Dirt;
		const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
		if (!World)
		{
			return false;
		}
		if (const UVLGrid* Grid = UVLGrid::Get(WorldContext); Grid && Grid->WaterLevelAt(At) > At.Z + 10.f)
		{
			return false;
		}
		FCollisionQueryParams Params(SCENE_QUERY_STAT(VLGroundDust), true);
		Params.bReturnFaceIndex = true;
		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, At + FVector(0.f, 0.f, 250.f), At - FVector(0.f, 0.f, 250.f), ECC_Visibility, Params))
		{
			return true;
		}
		int32 Section = 0;
		const UPrimitiveComponent* Comp = Hit.GetComponent();
		const UMaterialInterface* Mat = Comp ? Comp->GetMaterialFromCollisionFaceIndex(Hit.FaceIndex, Section) : nullptr;
		const FString Name = Mat ? Mat->GetName().ToLower() : FString();
		auto Has = [&Name](std::initializer_list<const TCHAR*> Words)
		{
			for (const TCHAR* W : Words)
			{
				if (Name.Contains(W))
				{
					return true;
				}
			}
			return false;
		};
		Out = Has({ TEXT("sand"), TEXT("beach") }) ? EVLNinjaSurface::Sand
			: Has({ TEXT("stone"), TEXT("rock"), TEXT("cobble"), TEXT("cliff"), TEXT("gravel"), TEXT("brick"), TEXT("slate"), TEXT("scree") }) ? EVLNinjaSurface::Stone
			: Has({ TEXT("grass"), TEXT("moss"), TEXT("meadow"), TEXT("turf"), TEXT("leaf"), TEXT("flower") }) ? EVLNinjaSurface::Grass
			: Has({ TEXT("plank"), TEXT("wood"), TEXT("beam"), TEXT("timber") }) ? EVLNinjaSurface::Wood
			: EVLNinjaSurface::Dirt;
		UE_LOG(LogSovereignRealms, Verbose, TEXT("fx: the ground at %s is %s (%s)"), *At.ToCompactString(), *Name, UVLNinja::NameOf(Out));
		return true;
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

void UVLDestruction::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	if (!bScorchLooked && FPackageName::DoesPackageExist(TEXT("/Game/FX/vfx/M_FX_Scorch")))
	{
		LoadPackageAsync(TEXT("/Game/FX/vfx/M_FX_Scorch"), FLoadPackageAsyncDelegate::CreateWeakLambda(this, [this](const FName&, UPackage* Loaded, EAsyncLoadingResult::Type Result)
		{
			if (Result == EAsyncLoadingResult::Succeeded && Loaded && !ScorchMaterial)
			{
				ScorchMaterial = FindObject<UMaterialInterface>(Loaded, TEXT("M_FX_Scorch"));
				if (ScorchMaterial)
				{
					bScorchLooked = true;
				}
			}
		}));
	}
}

void UVLDestruction::Deinitialize()
{
	Chunks.Reset();
	Collapses.Reset();
	Burning.Reset();
	Surfaces.Reset();
	Chimneys.Reset();
	Houses.Reset();
	bHousesFound = false;
	Hearths.Reset();
	DyingChars.Reset();
	FreeActors.Reset();
	Sets.Reset();
	Preloaded.Reset();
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
			KeptMeshes.AddUnique(M);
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
	// its grid fragments (the second-generation maps): the same building cut by rule into a dozen or so blocks
	if (VLMaps::IsSecondGen(GetWorld()))
	{
		auto LoadGrid = [this, &Name](const FString& Part) -> UStaticMesh*
		{
			const FString Asset = Name + TEXT("_Grd") + Part;
			UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/FX/vfx/Break/%s.%s"), *Asset, *Asset), nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (M)
			{
				KeptMeshes.AddUnique(M);
			}
			return M;
		};
		for (int32 i = 1; i <= 32; ++i)
		{
			UStaticMesh* M = LoadGrid(FString::FromInt(i));
			if (!M)
			{
				break;
			}
			Set.Grid.Add(M);
		}
		Set.GridBase = Set.Grid.Num() > 0 ? LoadGrid(TEXT("Base")) : nullptr;
		if (Set.Grid.Num() > 0)
		{
			const FString Asset = TEXT("GC_") + Name;
			Set.Collection = LoadObject<UGeometryCollection>(nullptr, *FString::Printf(TEXT("/Game/FX/vfx/Break/%s.%s"), *Asset, *Asset), nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (Set.Collection)
			{
				KeptCollections.AddUnique(Set.Collection);
			}
		}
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

void UVLDestruction::Preload(const UStaticMesh* Mesh)
{
	if (!Mesh || Preloaded.Contains(Mesh->GetFName()) || Sets.Contains(Mesh->GetFName()))
	{
		return;
	}
	Preloaded.Add(Mesh->GetFName());
	const FString Name = Mesh->GetName();
	TArray<FString> Parts = { TEXT("Base") };
	for (int32 i = 1; i <= 8; ++i)
	{
		Parts.Add(FString::FromInt(i));
	}
	const bool bGrid = VLMaps::IsSecondGen(GetWorld());
	if (bGrid)
	{
		// (its Geometry Collection too: loaded in the fall's own frame it was a hitch of half a second)
		const FString Asset = TEXT("GC_") + Name;
		const FString Package = TEXT("/Game/FX/vfx/Break/") + Asset;
		if (FPackageName::DoesPackageExist(Package))
		{
			LoadPackageAsync(Package, FLoadPackageAsyncDelegate::CreateWeakLambda(this, [this, Asset](const FName&, UPackage* Loaded, EAsyncLoadingResult::Type)
			{
				if (UGeometryCollection* GC = Loaded ? FindObject<UGeometryCollection>(Loaded, *Asset) : nullptr)
				{
					KeptCollections.AddUnique(GC);
					UWorld* World = GetWorld();
					if (!bWarmedChaos && World && World->HasBegunPlay() && CVarChaos.GetValueOnGameThread() != 0)
					{
						// (the first Geometry Collection of a map costs half a second where it is first made and broken:
						// one is made and broken now, far under the map, so that the first building to fall does not)
						bWarmedChaos = true;
						FActorSpawnParameters SP;
						SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
						SP.ObjectFlags |= RF_Transient;
						if (AActor* Holder = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform(FVector(0.f, 0.f, -60000.f)), SP))
						{
							UGeometryCollectionComponent* G = NewObject<UGeometryCollectionComponent>(Holder, TEXT("Warm"));
							G->SetMobility(EComponentMobility::Movable);
							G->SetRestCollection(GC);
							G->SetCollisionResponseToAllChannels(ECR_Ignore);
							G->SetCanEverAffectNavigation(false);
							G->SetCastShadow(false);
							G->SetEnableGravity(false);
							Holder->SetRootComponent(G);
							G->RegisterComponent();
							G->SetSimulatePhysics(true);
							G->CrumbleActiveClusters();
							Holder->SetLifeSpan(1.5f);
						}
					}
				}
			}));
		}
	}
	for (const TCHAR* Kind : { TEXT("_Brk"), TEXT("_Grd") })
	{
		if (Kind[1] == TEXT('G'))
		{
			if (!bGrid)
			{
				break;
			}
			for (int32 i = 9; i <= 32; ++i)
			{
				Parts.Add(FString::FromInt(i));
			}
		}
		for (const FString& Part : Parts)
		{
			const FString Asset = Name + Kind + Part;
			const FString Package = TEXT("/Game/FX/vfx/Break/") + Asset;
			if (!FPackageName::DoesPackageExist(Package))
			{
				if (Part != TEXT("Base"))
				{
					break;
				}
				continue;
			}
			LoadPackageAsync(Package, FLoadPackageAsyncDelegate::CreateWeakLambda(this, [this, Asset](const FName&, UPackage* Loaded, EAsyncLoadingResult::Type)
			{
				if (UStaticMesh* M = Loaded ? FindObject<UStaticMesh>(Loaded, *Asset) : nullptr)
				{
					KeptMeshes.AddUnique(M);
				}
			}));
		}
	}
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
				// (as it was made: a grid fragment that went under had let go of the ground, and slid on rubble's own surface)
				OutBox->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
				OutBox->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
				OutBox->SetPhysMaterialOverride(nullptr);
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
	for (const FRubble& R : Rubbles)
	{
		N += R.Velocity.Num();
	}
	return N;
}

float UVLDestruction::CollapseSeconds(const AActor* Building)
{
	const UStaticMeshComponent* Comp = BuildingMesh(Building);
	const UStaticMesh* Mesh = Comp ? Comp->GetStaticMesh() : nullptr;
	if (!Mesh || CVarGrid.GetValueOnGameThread() == 0 || CVarBreak.GetValueOnGameThread() == 0 || !VLMaps::IsSecondGen(GetWorld()))
	{
		return 2.6f;
	}
	bool* Have = HasGrid.Find(Mesh->GetFName());
	if (!Have)
	{
		Have = &HasGrid.Add(Mesh->GetFName(), FPackageName::DoesPackageExist(FString::Printf(TEXT("/Game/FX/vfx/Break/%s_Grd1"), *Mesh->GetName())));
	}
	return *Have ? FMath::Clamp(CVarGridSeconds.GetValueOnGameThread(), 1.5f, 8.f) + 0.6f : 2.6f;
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
	bool bWasBurning = false;
	int32 FallBlaze = 0;
	for (int32 i = Burning.Num() - 1; i >= 0; --i)
	{
		if (Burning[i].Building.Get() == A)
		{
			bWasBurning = bWasBurning || Burning[i].State >= 2;
			if (UVLNinja* Ninja = Burning[i].State >= 2 ? UVLNinja::Get(this) : nullptr)
			{
				// (its own blaze burns on through the fall: the fragments feed it)
				const int32 Held = Ninja->HoldFlame(Burning[i].Ninja, GetDefault<UVLNinjaSettings>()->FireballSeconds);
				FallBlaze = Held != 0 ? Held : FallBlaze;
			}
			StopBurn(Burning[i]);
			Burning.RemoveAtSwap(i);
		}
	}
	const FTransform T = Comp->GetComponentTransform();
	const float Far = Fx->ViewDistance(A->GetActorLocation());
	// (a site still rising has no sections of its own: the finished building's would fall out of a half-built one. It
	// slumps into the ground the old way, its rising walls with it (UVLConstruction::TickSites), the dust at its foot)
	const bool bSite = B.IsSite();
	const FBreakSet* Set = (!bSite && CVarBreak.GetValueOnGameThread() != 0 && Far <= CVarBreakDistance.GetValueOnGameThread()) ? SetFor(Comp->GetStaticMesh()) : nullptr;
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
	if (bSite)
	{
		Stands.Max.Z = Stands.Min.Z + (Stands.Max.Z - Stands.Min.Z) * FMath::Clamp(B.Build, 0.06f, 1.f);    // (as high as its walls had risen)
	}
	// the grid fragments (a second-generation map, within their own budget of bodies), else its few sections
	const bool bGrid = Set && Set->Grid.Num() > 0 && CVarGrid.GetValueOnGameThread() != 0 && Collapses.Num() < CVarBreakCollapses.GetValueOnGameThread()
		&& NumBodies() + Set->Grid.Num() <= CVarGridBodies.GetValueOnGameThread();
	const TArray<UStaticMesh*>& Pieces = bGrid ? Set->Grid : (Set ? Set->Falling : TArray<UStaticMesh*>());
	UStaticMesh* BaseMesh = Set ? (bGrid ? Set->GridBase : Set->Base) : nullptr;
	const EVLNinjaSurface Rubble = DustOf(B.Kind);
	{
		// (at the middle of each of its four walls, a little outside: dust inside the walls is hidden by them)
		const FVector C = Stands.GetCenter(), S = Stands.GetSize();
		const FVector Foot(C.X, C.Y, Stands.Min.Z + 50.f);
		const FVector HalfX(S.X * 0.5f + 60.f, 0.f, 0.f), HalfY(0.f, S.Y * 0.5f + 60.f, 0.f);
		// (the second-generation maps: the dust that rolls out is FluidNinja's, over the ground round the foot; where
		// it has no simulation free, the sprite bursts as before)
		UVLNinja* Ninja = UVLNinja::Get(this);
		const FVector Scale3 = T.GetScale3D().GetAbs();
		if (!Ninja || !Ninja->Collapse(T.TransformPosition(FVector(C.X, C.Y, Stands.Min.Z)), FVector2D(S.X * Scale3.X, S.Y * Scale3.Y) * 0.5f, float(S.Z * Scale3.Z), T.GetRotation().Rotator().Yaw, Rubble))
		{
			for (const FVector& Side : { HalfX, -HalfX, HalfY, -HalfY })
			{
				Fx->Burst(EVLFx::DustBurst, T.TransformPosition(Foot + Side));
			}
		}
	}
	if (!Set || Pieces.Num() == 0 || Collapses.Num() >= CVarBreakCollapses.GetValueOnGameThread()
		|| (!bGrid && NumBodies() + Pieces.Num() > CVarBreakBodies.GetValueOnGameThread()))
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
	for (const UStaticMesh* M : Pieces)
	{
		const FVector C = M->GetBoundingBox().GetCenter();
		LowZ = FMath::Min(LowZ, float(C.Z));
		HighZ = FMath::Max(HighZ, float(C.Z));
		Middle += C / float(Pieces.Num());
	}
	const float Push = CVarBreakPush.GetValueOnGameThread() * (bGrid ? CVarGridPush.GetValueOnGameThread() : 1.f);
	// (a building that falls while it burns: a blaze stands over its place for the fall, and every falling fragment
	// feeds it where it is, so fire streams off the fragments and trails behind them. The owner, 2026-12-09)
	bool bFlamingFall = false;
	if (UVLNinja* Ninja = (bWasBurning && bGrid) ? UVLNinja::Get(this) : nullptr; Ninja && Ninja->IsOn())
	{
		if (FallBlaze == 0)
		{
			FallBlaze = Ninja->Blaze(T.TransformPosition(FVector(Middle.X, Middle.Y, (LowZ + HighZ) * 0.5f)) + FVector(0.f, 0.f, 150.f), GetDefault<UVLNinjaSettings>()->FireballSeconds);
		}
		bFlamingFall = FallBlaze != 0;
	}
	// (sections standing on each other, a tower's stages, have no "outward": they go over one way, this fall's)
	const FVector OneWay = FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), 0.f).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	// (2026-12-10, the owner: "base our buildings' breaking on FluidNinja's own destructibles logic") where FluidNinja
	// runs, the grid fragments are one Chaos Geometry Collection: the building is swapped for it, Chaos breaks it, and
	// FluidNinja's containers at the fall read its chunks themselves (the Chaos data interface's trailing data: the
	// product's "SIM INPUT: DESTRUCTIBLES"), dust in the dust containers and fire in the blaze. Docs/UE59/FLUIDNINJA.md
	UGeometryCollectionComponent* Fallen = nullptr;
	if (UVLNinja* Ninja = (bGrid && Set->Collection && CVarChaos.GetValueOnGameThread() != 0) ? UVLNinja::Get(this) : nullptr; Ninja && Ninja->IsOn())
	{
		FActorSpawnParameters SP;
		SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SP.ObjectFlags |= RF_Transient;
		if (AActor* Holder = World->SpawnActor<AActor>(AActor::StaticClass(), T, SP))
		{
			if (!RubbleSurface)
			{
				RubbleSurface = NewObject<UPhysicalMaterial>(this, TEXT("VLRubble"), RF_Transient);
				RubbleSurface->Friction = 0.22f;
				RubbleSurface->StaticFriction = 0.22f;
				RubbleSurface->Restitution = 0.12f;
			}
			Fallen = NewObject<UGeometryCollectionComponent>(Holder, TEXT("Rubble"));
			Fallen->SetMobility(EComponentMobility::Movable);
			Fallen->SetRestCollection(Set->Collection);
			// (as the boxes: it strikes the ground, the other buildings and the other rubble; never a unit, a trace or the camera)
			Fallen->SetCollisionObjectType(ECC_PhysicsBody);
			Fallen->SetCollisionResponseToAllChannels(ECR_Ignore);
			Fallen->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
			Fallen->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
			Fallen->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Fallen->SetCanEverAffectNavigation(false);
			Fallen->SetGenerateOverlapEvents(false);
			Fallen->SetPhysMaterialOverride(RubbleSurface);
			Fallen->SetCastShadow(Comp->CastShadow);
			// (what FluidNinja's reader asks of a chunk's component: it reports its trailing, and has a physical material)
			Fallen->SetNotifyTrailings(true);
			Fallen->SetNotifyBreaks(true);
			Fallen->bNotifyCollisions = true;
			// the building's own materials (the enemy's red cloth), wherever the collection's is one of the mesh's
			const TArray<FStaticMaterial>& Own = Comp->GetStaticMesh()->GetStaticMaterials();
			for (int32 i = 0; i < Set->Collection->Materials.Num(); ++i)
			{
				const UMaterialInterface* Has = Set->Collection->Materials[i];
				const int32 Slot = Own.IndexOfByPredicate([Has](const FStaticMaterial& M) { return M.MaterialInterface == Has; });
				if (UMaterialInterface* M = Slot != INDEX_NONE ? Comp->GetMaterial(Slot) : nullptr)
				{
					Fallen->SetMaterial(i, M);
				}
			}
			Holder->SetRootComponent(Fallen);
			Fallen->SetWorldTransform(T);
			Fallen->RegisterComponent();
			Fallen->SetSimulatePhysics(true);
			Fallen->CrumbleActiveClusters();        // (all of it gives way at once: the pieces are pushed a moment later, TickRubbles)
			FRubble R;
			R.Actor = Holder;
			R.Comp = Fallen;
			R.Life = FMath::Clamp(CVarGridSeconds.GetValueOnGameThread(), 1.5f, 8.f);
			for (const UStaticMesh* M : Pieces)
			{
				// (the pushes of the boxes: the foot is kicked out along the ground, what is over it comes down turning)
				const FVector LC = M->GetBoundingBox().GetCenter();
				const float H = HighZ > LowZ + 50.f ? float((LC.Z - LowZ) / (HighZ - LowZ)) : 0.f;
				FVector Out = T.TransformVector(FVector(LC.X - Middle.X, LC.Y - Middle.Y, 0.f));
				Out.Z = 0.f;
				if (Out.SizeSquared() < FMath::Square(60.f))
				{
					Out = OneWay.RotateAngleAxis(FMath::FRandRange(-25.f, 25.f), FVector::UpVector);
				}
				Out = Out.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
				// (a good deal gentler than the boxes': the pieces are not held back by each other as those are)
				R.Velocity.Add((Out * (H < 0.34f ? FMath::FRandRange(330.f, 460.f) : 150.f + 170.f * H + FMath::FRandRange(0.f, 80.f)) + FVector::UpVector * (H > 0.5f ? FMath::FRandRange(-40.f, 60.f) : -30.f)) * Push * 0.55f);
				R.Spin.Add((FVector::CrossProduct(FVector::UpVector, Out) * (45.f + 60.f * H + FMath::FRandRange(0.f, 40.f)) + FMath::VRand() * 30.f) * Push);
				R.Centre.Add(LC);
				R.Radius.Add(float(M->GetBoundingBox().GetExtent().Size() * Scale.GetAbsMax()));
			}
			R.Last.SetNumZeroed(R.Centre.Num());
			R.LastVz.SetNumZeroed(R.Centre.Num());
			R.Landed.SetNumZeroed(R.Centre.Num());
			R.bBurning = bFlamingFall;
			R.Blaze = FallBlaze;
			R.Dust = uint8(Rubble);
			Rubbles.Add(R);
			++ChaosBroken;
		}
	}
	for (UStaticMesh* M : Pieces)
	{
		if (Fallen)
		{
			break;      // (the collection is all of them)
		}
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
		// (a grid fragment's box is a good deal smaller than the fragment: with room between them the blocks drop, slide
		// and turn instead of standing as the wall they were; and they slide easily)
		Box->SetBoxExtent(LB.GetExtent() * Scale.GetAbs() * (bGrid ? 0.8f : 0.94f), false);
		if (bGrid)
		{
			if (!RubbleSurface)
			{
				RubbleSurface = NewObject<UPhysicalMaterial>(this, TEXT("VLRubble"), RF_Transient);
				RubbleSurface->Friction = 0.22f;
				RubbleSurface->StaticFriction = 0.22f;
				RubbleSurface->Restitution = 0.12f;
			}
			Box->SetPhysMaterialOverride(RubbleSurface);
		}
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
		if (Out.SizeSquared() < FMath::Square(60.f))
		{
			Out = OneWay.RotateAngleAxis(FMath::FRandRange(-25.f, 25.f), FVector::UpVector);
		}
		Out = Out.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
		if (bGrid)
		{
			// a crumble, from the top down: the highest fragments are let go first and pushed out a little, the ones
			// under them a moment later with hardly a push (they drop where they stand), each with a tumble of its own.
			// All of it is over, and the rubble going under, as the battle gives the footprint back (2.6 s)
			const float Longest = FMath::Clamp(CVarGridSeconds.GetValueOnGameThread(), 1.5f, 8.f);
			// (all of it gives way within a moment: a stack of blocks let go from the top down just stands. The foot
			// is kicked out along the ground, so what is over it has nothing under it and comes down turning)
			C.Velocity = (Out * (H < 0.34f ? FMath::FRandRange(330.f, 460.f) : 150.f + 170.f * H + FMath::FRandRange(0.f, 80.f)) + FVector::UpVector * (H > 0.5f ? FMath::FRandRange(-40.f, 60.f) : -30.f)) * Push;
			C.Spin = (FVector::CrossProduct(FVector::UpVector, Out) * (45.f + 60.f * H + FMath::FRandRange(0.f, 40.f)) + FMath::VRand() * 30.f) * Push;
			C.Delay = FMath::FRandRange(0.f, 0.1f) + 0.1f * H;
			C.Life = FMath::Max(Longest - C.Delay - FMath::FRandRange(0.f, 0.3f), 1.2f);
			C.SinkSeconds = 1.2f;
			C.bGrid = true;
			C.Dust = uint8(Rubble);
			C.bBurning = bFlamingFall;
		}
		else
		{
			C.Velocity = (Out * (110.f + 420.f * H + FMath::FRandRange(0.f, 80.f)) + FVector::UpVector * (40.f + 220.f * H * FMath::FRandRange(0.6f, 1.f))) * Push;
			C.Spin = (FVector::CrossProduct(FVector::UpVector, Out) * (25.f + 100.f * H + FMath::FRandRange(0.f, 25.f)) + FMath::VRand() * 15.f) * Push;
			C.Delay = H > 0.25f ? FMath::FRandRange(0.f, 0.12f) * (1.f + (1.f - H)) : 0.25f + FMath::FRandRange(0.f, 0.25f);
			C.Life = H > 0.25f ? CVarBreakSeconds.GetValueOnGameThread() : FMath::Min(CVarBreakSeconds.GetValueOnGameThread(), 1.3f + FMath::FRandRange(0.f, 0.4f));
			C.SinkSeconds = 1.4f;
		}
		Chunks.Add(C);
	}
	if (BaseMesh)
	{
		// what does not fall sinks into the ground, as the whole building did
		UBoxComponent* Box = nullptr;
		UStaticMeshComponent* Mesh = nullptr;
		if (AActor* Chunk = TakeChunkActor(Box, Mesh))
		{
			Box->SetSimulatePhysics(false);
			Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Chunk->SetActorTransform(T, false, nullptr, ETeleportType::ResetPhysics);
			Dress(Mesh, BaseMesh);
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
			C.Depth = float(BaseMesh->GetBoundingBox().GetSize().Z * FMath::Abs(Scale.Z)) + 80.f;
			Chunks.Add(C);
		}
	}
	FCollapse Entry;
	Entry.Building = A;
	Collapses.Add(Entry);
	++Broken;
	GridBroken += bGrid ? 1 : 0;
	return true;
}

bool UVLDestruction::ThrowPart(const UStaticMeshComponent* Part, const FTransform& World, const FVector& Velocity, const FVector& Spin)
{
	const UVLFX* Fx = UVLFX::Get(this);
	UStaticMesh* Asset = Part ? Part->GetStaticMesh() : nullptr;
	if (!Fx || !Asset || CVarBreak.GetValueOnGameThread() == 0 || Fx->ViewDistance(World.GetLocation()) > CVarBreakDistance.GetValueOnGameThread()
		|| NumBodies() + 1 > CVarBreakBodies.GetValueOnGameThread())
	{
		return false;
	}
	UBoxComponent* Box = nullptr;
	UStaticMeshComponent* Mesh = nullptr;
	AActor* Chunk = TakeChunkActor(Box, Mesh);
	if (!Chunk)
	{
		return false;
	}
	const FBox LB = Asset->GetBoundingBox();
	Box->SetSimulatePhysics(false);
	Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Box->SetBoxExtent((LB.GetExtent() * World.GetScale3D().GetAbs() * 0.94f).ComponentMax(FVector(4.f)), false);
	Chunk->SetActorTransform(FTransform(World.GetRotation(), World.TransformPosition(LB.GetCenter())), false, nullptr, ETeleportType::ResetPhysics);
	Mesh->SetStaticMesh(Asset);
	Mesh->EmptyOverrideMaterials();
	for (int32 i = 0; i < Asset->GetStaticMaterials().Num(); ++i)
	{
		Mesh->SetMaterial(i, Part->GetMaterial(i));     // (the part's own: the enemy's red cloth)
	}
	Mesh->SetCastShadow(true);
	Mesh->SetWorldTransform(World);
	Chunk->SetActorHiddenInGame(false);
	Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	FChunk C;
	C.Actor = Chunk;
	C.Box = Box;
	C.Mesh = Mesh;
	C.Velocity = Velocity;
	C.Spin = Spin;
	C.Delay = 0.f;
	C.Life = FMath::Min(CVarBreakSeconds.GetValueOnGameThread(), 2.4f);
	C.SinkSeconds = 1.2f;
	Chunks.Add(C);
	return true;
}

void UVLDestruction::TickRubbles(float Dt)
{
	for (int32 i = Rubbles.Num() - 1; i >= 0; --i)
	{
		FRubble& R = Rubbles[i];
		AActor* A = R.Actor.Get();
		UGeometryCollectionComponent* G = R.Comp.Get();
		if (!A || !G)
		{
			Rubbles.RemoveAtSwap(i);
			continue;
		}
		R.Age += Dt;
		if (!R.bKicked && R.Age > 0.06f)
		{
			// (the cluster has broken by now: each piece is a body of its own; a piece's index is its fragment's)
			R.bKicked = true;
			for (int32 k = 0; k < R.Velocity.Num(); ++k)
			{
				G->ApplyLinearVelocity(k, R.Velocity[k]);
				G->ApplyAngularVelocity(k, FVector(FMath::DegreesToRadians(R.Spin[k].X), FMath::DegreesToRadians(R.Spin[k].Y), FMath::DegreesToRadians(R.Spin[k].Z)));
			}
		}
		// the chunks into FluidNinja's simulations at the fall, as its destructibles demo feeds them: where each piece is
		// and how it moves, every frame. A moving piece trails dust (fire, off a burning building's), and throws up dust
		// where it strikes the ground. (FluidNinja's own Chaos reader is given the same pieces by the solver, but paints
		// nothing from them in the game's pooled containers: Docs/UE59/FLUIDNINJA.md. This is the product's point input.)
		UVLNinja* Ninja = (!R.bDropped && Dt > UE_SMALL_NUMBER) ? UVLNinja::Get(this) : nullptr;
		if (Ninja && Ninja->IsOn())
		{
			const UVLNinjaSettings* Set = GetDefault<UVLNinjaSettings>();
			const TArray<FTransform> Now = G->GetComponentSpaceTransforms();
			const FTransform& ToWorld = G->GetComponentTransform();
			FVector Sum = FVector::ZeroVector;
			for (int32 k = 0; k < R.Centre.Num() && k < Now.Num(); ++k)
			{
				const FVector P = ToWorld.TransformPosition(Now[k].TransformPosition(R.Centre[k]));
				Sum += P;
				if (R.bHasLast)
				{
					const FVector V = (P - R.Last[k]) / Dt;
					const float Speed = float(V.Size());
					if (R.bBurning)
					{
						for (int32 n = 0; n < 2; ++n)
						{
							Ninja->Point(P + FMath::VRand() * R.Radius[k] * 0.45f, V * 0.3f + FVector(0.f, 0.f, 320.f), Set->FlamePointSize * 1.15f);
						}
					}
					else if (Speed > 90.f)
					{
						Ninja->Point(P + FMath::VRand() * R.Radius[k] * 0.4f, V * 0.25f + FVector(0.f, 0.f, 40.f), Set->BurstPointSize * FMath::Clamp(R.Radius[k] / 160.f, 0.8f, 2.2f) * Set->DebrisAmount);
					}
					if (!R.Landed[k] && R.LastVz[k] < -220.f && V.Z > -70.f)
					{
						R.Landed[k] = true;
						Ninja->Debris(P - FVector(0.f, 0.f, R.Radius[k] * 0.5f), R.Radius[k] / 200.f, EVLNinjaSurface(R.Dust));
					}
					R.LastVz[k] = float(V.Z);
				}
				R.Last[k] = P;
			}
			R.bHasLast = true;
			if (R.Blaze != 0 && R.Centre.Num() > 0)
			{
				// (the blaze goes down with the pieces: the fire is where they are, in the air and then on the ground)
				Ninja->MoveSim(R.Blaze, Sum / float(R.Centre.Num()) + FVector(0.f, 0.f, 220.f));
			}
		}
		if (!R.bDropped && R.Age >= R.Life)
		{
			// its time as rubble is over: it lets go of the ground and goes under, as the boxes do
			R.bDropped = true;
			A->SetActorEnableCollision(false);
			for (int32 k = 0; k < R.Velocity.Num(); ++k)
			{
				G->ApplyLinearVelocity(k, FVector(0.f, 0.f, -90.f));      // (and wakes: a sleeping piece would hang where it lay)
			}
		}
		if (R.Age >= R.Life + R.SinkSeconds)
		{
			A->Destroy();
			Rubbles.RemoveAtSwap(i);
		}
	}
}

#if WITH_EDITOR
namespace
{
	/** The editor's `vl.FX.Break.Collections`: every building's grid fragments (/Game/FX/vfx/Break/<mesh>_Grd1..N, the
	 *  block-grid cut of Tools/fx/building_grid.py) as one Chaos Geometry Collection, GC_<mesh>, beside them: a piece
	 *  per fragment in the fragments' order, all under one root, each with a box for its collision. Made again from
	 *  the fragments whenever they change (the chunk size and the per-building overrides are the grid tool's). */
	FAutoConsoleCommand BuildCollectionsCommand(TEXT("vl.FX.Break.Collections"), TEXT("(the editor) builds /Game/FX/vfx/Break/GC_<mesh> from each building's grid fragments, <mesh>_Grd1..N"),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			FAssetRegistryModule& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
			TArray<FAssetData> Assets;
			Registry.Get().GetAssetsByPath(FName(TEXT("/Game/FX/vfx/Break")), Assets, false);
			int32 Made = 0, Failed = 0;
			for (const FAssetData& First : Assets)
			{
				const FString FirstName = First.AssetName.ToString();
				if (!FirstName.EndsWith(TEXT("_Grd1")))
				{
					continue;
				}
				const FString Name = FirstName.LeftChop(5);
				TArray<UStaticMesh*> Pieces;
				for (int32 i = 1; i <= 32; ++i)
				{
					const FString Asset = FString::Printf(TEXT("%s_Grd%d"), *Name, i);
					UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/FX/vfx/Break/%s.%s"), *Asset, *Asset), nullptr, LOAD_NoWarn | LOAD_Quiet);
					if (!M)
					{
						break;
					}
					Pieces.Add(M);
				}
				const FString AssetName = TEXT("GC_") + Name;
				const FString PackageName = TEXT("/Game/FX/vfx/Break/") + AssetName;
				UPackage* Package = CreatePackage(*PackageName);
				Package->FullyLoad();
				UGeometryCollection* GC = FindObject<UGeometryCollection>(Package, *AssetName);
				const bool bNew = GC == nullptr;
				if (!GC)
				{
					GC = NewObject<UGeometryCollection>(Package, *AssetName, RF_Public | RF_Standalone);
				}
				GC->Materials.Reset();
				GC->SetGeometryCollection(MakeShared<FGeometryCollection, ESPMode::ThreadSafe>());
				bool bOk = Pieces.Num() > 0;
				for (const UStaticMesh* M : Pieces)
				{
					TArray<UMaterialInterface*> Materials;
					for (const FStaticMaterial& Slot : M->GetStaticMaterials())
					{
						Materials.Add(Slot.MaterialInterface);
					}
					bOk = FGeometryCollectionEngineConversion::AppendStaticMesh(M, Materials, FTransform::Identity, GC, false, false, false, false) && bOk;
				}
				if (!bOk)
				{
					++Failed;
					UE_LOG(LogSovereignRealms, Warning, TEXT("fx collections: %s FAILED (%d fragment(s))"), *AssetName, Pieces.Num());
					continue;
				}
				GC->GetGeometryCollection()->ReindexMaterials();
				GC->InitializeMaterials();
				FGeometryCollectionClusteringUtility::ClusterAllBonesUnderNewRoot(GC->GetGeometryCollection().Get());
				// each piece's collision: a box, a good deal smaller than the piece (with room between them the blocks drop,
				// slide and turn instead of standing as the wall they were)
				FGeometryCollectionSizeSpecificData& Size = GC->GetDefaultSizeSpecificData();
				if (Size.CollisionShapes.Num() == 0)
				{
					Size.CollisionShapes.AddDefaulted();
				}
				Size.CollisionShapes[0].CollisionType = ECollisionTypeEnum::Chaos_Volumetric;
				Size.CollisionShapes[0].ImplicitType = EImplicitTypeEnum::Chaos_Implicit_Box;
				Size.CollisionShapes[0].CollisionObjectReductionPercentage = 20.f;
				GC->EnableNanite = false;
				GC->EnableClustering = true;
				GC->InvalidateCollection();
				GC->CreateSimulationData();
				GC->RebuildRenderData();
				Package->MarkPackageDirty();
				if (bNew)
				{
					FAssetRegistryModule::AssetCreated(GC);
				}
				FSavePackageArgs Args;
				Args.TopLevelFlags = RF_Public | RF_Standalone;
				const bool bSaved = UPackage::SavePackage(Package, GC, *FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension()), Args);
				Made += bSaved ? 1 : 0;
				Failed += bSaved ? 0 : 1;
				UE_LOG(LogSovereignRealms, Log, TEXT("fx collections: %s: %d piece(s), %d transform(s), %d material(s)%s"), *AssetName, Pieces.Num(),
					GC->GetGeometryCollection()->NumElements(FGeometryCollection::TransformGroup), GC->Materials.Num(), bSaved ? TEXT("") : TEXT(" NOT SAVED"));
			}
			UE_LOG(LogSovereignRealms, Log, TEXT("fx collections: %d made, %d failed"), Made, Failed);
		}));
}
#endif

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
				// (a section that has come to rest goes under at once; a grid fragment lies as rubble for its time)
				bSink = Loose >= C.Life || (!C.bGrid && Loose > 0.6f && !Box->RigidBodyIsAwake());
				if (C.bBurning && !bSink)
				{
					// (a fragment of a burning building: flames off it as it falls and as it lies)
					if (UVLNinja* Ninja = UVLNinja::Get(this))
					{
						const FVector V = Box->GetPhysicsLinearVelocity();
						for (int32 k = 0; k < 3; ++k)
						{
							Ninja->Point(Box->Bounds.Origin + FMath::VRand() * float(Box->Bounds.SphereRadius) * 0.6f, V * 0.3f + FVector(0.f, 0.f, 320.f), GetDefault<UVLNinjaSettings>()->FlamePointSize * 1.5f);
						}
					}
				}
				if (C.bGrid && !C.bLanded && !bSink)
				{
					// the moment it strikes the ground: it was falling fast and now it is not. Its dust is FluidNinja's
					const float Vz = float(Box->GetPhysicsLinearVelocity().Z);
					if (C.LastVz < -220.f && Vz > -70.f)
					{
						C.bLanded = true;
						if (UVLNinja* Ninja = UVLNinja::Get(this))
						{
							const FVector Under(Box->Bounds.Origin.X, Box->Bounds.Origin.Y, Box->Bounds.Origin.Z - Box->Bounds.BoxExtent.Z + 20.f);
							Ninja->Debris(Under, float(Box->Bounds.SphereRadius) / 200.f, EVLNinjaSurface(C.Dust));
						}
					}
					C.LastVz = Vz;
				}
			}
			if (bSink)
			{
				C.Sink = 0.f;
				if (C.bFalls && C.bGrid)
				{
					// a grid fragment lets go of the ground and of the others and falls through: whether it lay as rubble
					// or was still coming down, it goes under the way it was moving, never stopped in the air
					Box->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Ignore);
					Box->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Ignore);
					Box->WakeAllRigidBodies();
					if (Fx && !(C.bLanded && UVLNinja::Get(this) && UVLNinja::Get(this)->IsOn()))
					{
						Fx->Burst(EVLFx::DustPuff, FVector(Box->Bounds.Origin.X, Box->Bounds.Origin.Y, Box->Bounds.Origin.Z - Box->Bounds.BoxExtent.Z + 30.f));
					}
				}
				else if (C.bFalls)
				{
					Box->SetSimulatePhysics(false);
					Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					C.Depth = float(Box->Bounds.BoxExtent.Z) * 2.f + 60.f;
					// (a grid fragment's dust was thrown when it struck the ground: the fluid's, where there was a simulation)
					if (Fx && !(C.bGrid && C.bLanded && UVLNinja::Get(this) && UVLNinja::Get(this)->IsOn()))
					{
						Fx->Burst(EVLFx::DustPuff, FVector(Box->Bounds.Origin.X, Box->Bounds.Origin.Y, Box->Bounds.Origin.Z - Box->Bounds.BoxExtent.Z + 30.f));
					}
				}
				C.SinkFrom = A->GetActorLocation();
			}
		}
		else
		{
			C.Sink += Dt;
			const float T = FMath::Clamp(C.Sink / FMath::Max(C.SinkSeconds, 0.1f), 0.f, 1.f);
			if (!(C.bFalls && C.bGrid))
			{
				A->SetActorLocation(C.SinkFrom - FVector(0.f, 0.f, C.Depth * T * T), false, nullptr, ETeleportType::TeleportPhysics);
			}
			if (T >= 1.f)
			{
				if (C.bFalls && C.bGrid)
				{
					Box->SetSimulatePhysics(false);
					Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				}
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
	if (UVLNinja* Ninja = UVLNinja::Get(this))
	{
		Ninja->StopFire(Burn.Ninja);       // (its sources stop; the smoke in the air thins out by itself)
	}
	Burn.Ninja = 0;
	if (Fx)
	{
		Fx->RemoveFireLight(Burn.Light);
	}
	Burn.Light = 0;
	while (Burn.Patches.Num() > 0)
	{
		RemovePatch(Burn);
	}
	Burn.Order.Reset();
	Burn.Target = 0;
}

const TArray<UVLDestruction::FSurfPoint>& UVLDestruction::SurfaceFor(UStaticMeshComponent* Comp)
{
	const UStaticMesh* Mesh = Comp->GetStaticMesh();
	const FName Key = Mesh ? Mesh->GetFName() : NAME_None;
	if (const TArray<FSurfPoint>* Have = Surfaces.Find(Key))
	{
		return *Have;
	}
	TArray<FSurfPoint>& Out = Surfaces.Add(Key);
	if (!Mesh)
	{
		return Out;
	}
	// the mesh itself is asked (its own triangles): rays down onto its roofs, rays in at its walls. Once per kind of
	// building; the same places every time (seeded by its name), kept in the mesh's own space
	const FBox LB = Mesh->GetBoundingBox();
	const FTransform T = Comp->GetComponentTransform();
	const FVector Size = LB.GetSize();
	FRandomStream Rand(GetTypeHash(Key));
	// (how far apart: spread over the building, not a clump; wider on a large one)
	const float Apart = FMath::Clamp(FMath::Sqrt(float(Size.X * Size.Y)) * 0.2f, 210.f, 360.f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(VLBurnSurface), true);
	auto Add = [&](const FHitResult& Hit, bool bRoof)
	{
		const FVector L = T.InverseTransformPosition(Hit.ImpactPoint);
		const FVector N = T.InverseTransformVectorNoScale(Hit.ImpactNormal).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
		for (const FSurfPoint& S : Out)
		{
			if (FVector::DistSquared(S.P, L) < FMath::Square(Apart))
			{
				return;
			}
		}
		Out.Add({ L, N, bRoof });
	};
	for (int32 i = 0; i < 110 && Out.Num() < 22; ++i)
	{
		const FVector L(Rand.FRandRange(float(LB.Min.X) + Size.X * 0.06f, float(LB.Max.X) - Size.X * 0.06f), Rand.FRandRange(float(LB.Min.Y) + Size.Y * 0.06f, float(LB.Max.Y) - Size.Y * 0.06f), 0.f);
		FHitResult Hit;
		if (Comp->LineTraceComponent(Hit, T.TransformPosition(FVector(L.X, L.Y, LB.Max.Z + 60.f)), T.TransformPosition(FVector(L.X, L.Y, LB.Min.Z - 10.f)), Params))
		{
			// (a roof or an upper floor, not the yard or the field at its foot)
			const FVector P = T.InverseTransformPosition(Hit.ImpactPoint);
			if (P.Z > LB.Min.Z + FMath::Max(Size.Z * 0.3f, 180.f) && Hit.ImpactNormal.Z > 0.3f)
			{
				Add(Hit, true);
			}
		}
	}
	const int32 Roofs = Out.Num();
	const FVector Mid = LB.GetCenter();
	for (int32 i = 0; i < 60 && Out.Num() < Roofs + 9; ++i)
	{
		const float A = Rand.FRandRange(0.f, 2.f * PI);
		const float Z = float(LB.Min.Z) + Size.Z * Rand.FRandRange(0.18f, 0.55f);
		const FVector Dir(FMath::Cos(A), FMath::Sin(A), 0.f);
		const FVector From = FVector(Mid.X, Mid.Y, Z) + Dir * float(Size.Size2D()) * 0.6f;
		FHitResult Hit;
		if (Comp->LineTraceComponent(Hit, T.TransformPosition(From), T.TransformPosition(FVector(Mid.X, Mid.Y, Z)), Params) && FMath::Abs(Hit.ImpactNormal.Z) < 0.5f)
		{
			Add(Hit, false);
		}
	}
	if (Out.Num() < 3)
	{
		// (a mesh that answers no trace: the places its sections give, as before)
		if (const FBreakSet* Set = SetFor(Mesh))
		{
			for (const FVector& R : Set->Roofs)
			{
				Out.Add({ R, FVector::UpVector, true });
			}
			for (const FVector& W : Set->Windows)
			{
				Out.Add({ W, FVector::UpVector, false });
			}
		}
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("fx: %s can burn in %d place(s) (%d on its roofs)"), *Key.ToString(), Out.Num(), Roofs);
	return Out;
}

namespace
{
	// WHICH MESHES HAVE A CHIMNEY, AND WHERE ITS TOP IS (the mesh's own space, cm; the middle of the stack's top).
	// Looked at mesh by mesh, 2026-12-03 (the owner: "add a white smoke coming out of chimneys for buildings that
	// already have that"): every building kind and every house the maps place, from above and from two sides
	// (C:/Dev/SR-batch-1203/vfx3/meshes: view_meshes.py). Not found by shape: that also took finials and dormers.
	//   with a chimney   the barracks and the barracks yard (the stone stack at the gable), the town hall (the stack
	//                    beside its tower), the three farmsteads (A: on the roof's left slope, B: through the ridge,
	//                    C: up the back gable), the two farm cottages, the harbour's warehouse
	//   without          the archery hall and range, the castle (a flag), the granary and the treasury (a roof
	//                    lantern), the siege workshop (a crane), the watch tower, the port's tower, the windmill, the dock
	// A new mesh with a chimney gets a row here.
	struct FChimneyRow
	{
		const TCHAR* Mesh;
		FVector Top;
	};
	const FChimneyRow ChimneyTable[] = {
		{ TEXT("SM_Barracks"), FVector(-394.f, 81.f, 638.f) },
		{ TEXT("SM_BarracksYard"), FVector(-675.f, -625.f, 800.f) },
		{ TEXT("SM_TownHall"), FVector(-338.f, -325.f, 913.f) },
		{ TEXT("SM_Farmstead"), FVector(-250.f, -425.f, 613.f) },
		{ TEXT("SM_Farmstead_A"), FVector(-250.f, -425.f, 613.f) },
		{ TEXT("SM_Farmstead_B"), FVector(594.f, -525.f, 713.f) },
		{ TEXT("SM_Farmstead_C"), FVector(-475.f, -844.f, 700.f) },
		{ TEXT("SM_FarmCottage_A"), FVector(-163.f, -81.f, 450.f) },
		{ TEXT("SM_FarmCottage_B"), FVector(25.f, -106.f, 488.f) },
		{ TEXT("SM_Port_Warehouse"), FVector(219.f, -119.f, 788.f) },
	};
}

const TArray<FVector>* UVLDestruction::ChimneysFor(const UStaticMesh* Mesh)
{
	if (!Mesh)
	{
		return nullptr;
	}
	const FName Key = Mesh->GetFName();
	if (const TArray<FVector>* Have = Chimneys.Find(Key))
	{
		return Have;
	}
	TArray<FVector>& Out = Chimneys.Add(Key);
	const FString Name = Key.ToString();
	for (const FChimneyRow& Row : ChimneyTable)
	{
		if (Name == Row.Mesh)
		{
			Out.Add(Row.Top);
		}
	}
	return &Out;
}

void UVLDestruction::FindHouses()
{
	// The houses the level itself places (not the game's buildings: a village's cottages, a harbour's warehouse):
	// every static mesh in the world whose mesh has a chimney, each instance of an instanced one. Once a level.
	bHousesFound = true;
	Houses.Reset();
	const UWorld* World = GetWorld();
	for (TObjectIterator<UStaticMeshComponent> It; It; ++It)
	{
		UStaticMeshComponent* Comp = *It;
		if (!Comp || Comp->GetWorld() != World || !Comp->IsRegistered() || !Comp->GetOwner())
		{
			continue;
		}
		const TArray<FVector>* Tops = ChimneysFor(Comp->GetStaticMesh());
		if (!Tops || Tops->Num() == 0)
		{
			continue;
		}
		TArray<FTransform, TInlineAllocator<4>> Where;
		if (const UInstancedStaticMeshComponent* Many = Cast<UInstancedStaticMeshComponent>(Comp))
		{
			for (int32 i = 0; i < Many->GetInstanceCount(); ++i)
			{
				FTransform T;
				if (Many->GetInstanceTransform(i, T, true))
				{
					Where.Add(T);
				}
			}
		}
		else
		{
			Where.Add(Comp->GetComponentTransform());
		}
		for (const FTransform& T : Where)
		{
			for (const FVector& Top : *Tops)
			{
				Houses.Add({ Comp->GetOwner(), T.TransformPosition(Top + FVector(0.f, 0.f, 12.f)) });
			}
		}
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("fx: %d chimney(s) on what the level places (its houses and its starting buildings)"), Houses.Num());
}

void UVLDestruction::TickChimneys()
{
	UVLBattle* Battle = UVLBattle::Get(this);
	UVLFX* Fx = UVLFX::Get(this);
	if (!Battle || !Fx)
	{
		return;
	}
	if (!bHousesFound)
	{
		FindHouses();
	}
	// what may smoke: the game's standing, finished buildings that have a chimney, and the level's own houses. The
	// nearest `vl.FX.Chimneys` to the camera within 300 m smoke: one quiet plume a chimney.
	struct FWant
	{
		AActor* Building;
		int32 House;
		FVector At;
		float Far;
	};
	TArray<FWant, TInlineAllocator<64>> Want;
	const int32 Max = CVarState.GetValueOnGameThread() != 0 ? FMath::Max(CVarChimneys.GetValueOnGameThread(), 0) : 0;
	const FVector Eye = Fx->ViewPoint();
	TSet<const AActor*, DefaultKeyFuncs<const AActor*>, TInlineSetAllocator<64>> Ours;
	for (const FVLBuildingState& B : Battle->GetBuildings())
	{
		AActor* A = B.Actor.Get();
		if (A)
		{
			Ours.Add(A);
		}
		UStaticMeshComponent* Comp = (A && B.IsAlive() && !B.IsSite() && !A->IsHidden()) ? BuildingMesh(A) : nullptr;
		const TArray<FVector>* Tops = Comp && Max > 0 ? ChimneysFor(Comp->GetStaticMesh()) : nullptr;
		if (Tops && Tops->Num() > 0)
		{
			const FVector At = Comp->GetComponentTransform().TransformPosition((*Tops)[0] + FVector(0.f, 0.f, 12.f));
			const float Far = float(FVector::Dist(Eye, At));
			if (Far < 30000.f)
			{
				Want.Add({ A, INDEX_NONE, At, Far });
			}
		}
	}
	for (int32 i = 0; i < Houses.Num() && Max > 0; ++i)
	{
		const AActor* Owner = Houses[i].Owner.Get();
		// (one of the game's buildings is in the list above while it stands, and smokes no more once it has fallen;
		// a house gone or hidden smokes no more)
		Houses[i].bGame = Houses[i].bGame || (Owner && Ours.Contains(Owner));
		if (!Owner || Owner->IsHidden() || Houses[i].bGame)
		{
			continue;
		}
		const float Far = float(FVector::Dist(Eye, Houses[i].At));
		if (Far < 30000.f)
		{
			Want.Add({ nullptr, i, Houses[i].At, Far });
		}
	}
	Want.Sort([](const FWant& X, const FWant& Y) { return X.Far < Y.Far; });
	Want.SetNum(FMath::Min(Want.Num(), Max), EAllowShrinking::No);
	auto Same = [](const FHearth& H, const FWant& W) { return W.Building ? H.Building.Get() == W.Building : (H.House == W.House && !H.Building.IsValid() && H.House != INDEX_NONE); };
	for (int32 i = Hearths.Num() - 1; i >= 0; --i)
	{
		if (!Want.FindByPredicate([&](const FWant& X) { return Same(Hearths[i], X); }))
		{
			for (TWeakObjectPtr<UNiagaraComponent>& L : Hearths[i].Loops)
			{
				UNiagaraComponent* C = L.Get();
				if (C)
				{
					Fx->StopLoop(C);
				}
			}
			Hearths.RemoveAtSwap(i, EAllowShrinking::No);
		}
	}
	for (const FWant& W : Want)
	{
		if (Hearths.FindByPredicate([&](const FHearth& X) { return Same(X, W); }))
		{
			continue;
		}
		FHearth& Hearth = Hearths.AddDefaulted_GetRef();
		Hearth.Building = W.Building;
		Hearth.House = W.House;
		if (UNiagaraComponent* C = Fx->StartLoop(EVLFx::ChimneySmoke, W.At))
		{
			Hearth.Loops.Add(C);
		}
	}
}

void UVLDestruction::AddPatch(FBurn& Burn)
{
	UVLFX* Fx = UVLFX::Get(this);
	const AActor* A = Burn.Building.Get();
	UStaticMeshComponent* Comp = BuildingMesh(A);
	if (!Fx || !Comp)
	{
		return;
	}
	const TArray<FSurfPoint>& Surf = SurfaceFor(Comp);
	if (Burn.Order.Num() == 0 && Surf.Num() > 0)
	{
		// the order the fire takes them in: it starts on a roof, and each next place is the nearest one to what burns
		// already (now and then the second nearest: it does not march in a line)
		TArray<int32> Left;
		for (int32 i = 0; i < Surf.Num(); ++i)
		{
			Left.Add(i);
		}
		int32 First = FMath::RandHelper(Surf.Num());
		for (int32 Try = 0; Try < 6 && !Surf[First].bRoof; ++Try)
		{
			First = FMath::RandHelper(Surf.Num());
		}
		Burn.Order.Add(First);
		Left.RemoveSingleSwap(First);
		while (Left.Num() > 0)
		{
			int32 Best = 0, Second = 0;
			float BestD = BIG_NUMBER, SecondD = BIG_NUMBER;
			for (int32 k = 0; k < Left.Num(); ++k)
			{
				float D = BIG_NUMBER;
				for (int32 Lit : Burn.Order)
				{
					D = FMath::Min(D, float(FVector::DistSquared(Surf[Lit].P, Surf[Left[k]].P)));
				}
				if (D < BestD)
				{
					Second = Best;
					SecondD = BestD;
					Best = k;
					BestD = D;
				}
				else if (D < SecondD)
				{
					Second = k;
					SecondD = D;
				}
			}
			const int32 Take = (SecondD < BIG_NUMBER && FMath::FRand() < 0.3f) ? Second : Best;
			Burn.Order.Add(Left[Take]);
			Left.RemoveAtSwap(Take);
		}
	}
	const int32 n = Burn.Patches.Num();
	if (!Burn.Order.IsValidIndex(n))
	{
		return;
	}
	const FSurfPoint& S = Surf[Burn.Order[n]];
	const FTransform T = Comp->GetComponentTransform();
	const FVector P = T.TransformPosition(S.P);
	const FVector N = T.TransformVectorNoScale(S.N).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	// one bigger, some smaller: the first a blaze, then licks, a blaze again every fourth (on a roof)
	const bool bBig = S.bRoof && (n % 4 == 0);
	FPatch& Patch = Burn.Patches.AddDefaulted_GetRef();
	Patch.Size = (bBig ? 290.f : 180.f) * FMath::FRandRange(0.85f, 1.15f);
	// its foot lies along the surface: the emitter's flat disc is turned to it (on a wall: half way, so the flames
	// still leave it upward)
	const FVector Lean = (N + FVector::UpVector * (S.bRoof ? 0.4f : 1.f)).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	Patch.Fire = Fx->StartLoop(bBig ? EVLFx::FireMedium : EVLFx::FireSmall, P + N * (bBig ? 14.f : 8.f), FMath::FRandRange(0.8f, 1.25f), Along(Lean));
	if (CVarStateChar.GetValueOnGameThread() != 0)
	{
		if (!bScorchLooked)
		{
			bScorchLooked = true;
			ScorchMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/FX/vfx/M_FX_Scorch.M_FX_Scorch"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		}
		if (ScorchMaterial)
		{
			if (!CharHolder)
			{
				FActorSpawnParameters Spawn;
				Spawn.ObjectFlags = RF_Transient;
				CharHolder = GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Spawn);
				if (CharHolder)
				{
					USceneComponent* Root = NewObject<USceneComponent>(CharHolder, TEXT("Root"));
					Root->SetMobility(EComponentMobility::Movable);
					CharHolder->SetRootComponent(Root);
					Root->RegisterComponent();
				}
			}
			if (CharHolder)
			{
				// the scorch: thrown onto the surface along its normal, turned at random; it starts small and spreads
				UDecalComponent* D = NewObject<UDecalComponent>(CharHolder);
				D->SetupAttachment(CharHolder->GetRootComponent());
				D->SetAbsolute(true, true, true);
				D->SetDecalMaterial(ScorchMaterial);
				D->DecalSize = FVector(55.f, Patch.Size, Patch.Size);
				FRotator Rot = (-N).Rotation();
				Rot.Roll = FMath::FRandRange(0.f, 360.f);
				D->SetWorldLocationAndRotation(P, Rot);
				D->SetWorldScale3D(FVector(1.f, 0.2f, 0.2f));
				D->RegisterComponent();
				Patch.Char = D;
			}
		}
	}
}

void UVLDestruction::RemovePatch(FBurn& Burn)
{
	if (Burn.Patches.Num() == 0)
	{
		return;
	}
	FPatch Patch = Burn.Patches.Pop(EAllowShrinking::No);
	UNiagaraComponent* C = Patch.Fire.Get();
	if (UVLFX* Fx = UVLFX::Get(this))
	{
		if (C)
		{
			Fx->StopLoop(C);
		}
	}
	if (UDecalComponent* D = Patch.Char.Get())
	{
		D->SetFadeOut(0.f, 1.5f, false);
		DyingChars.Add({ D, 1.7f });
	}
}

void UVLDestruction::TickPatches(float Dt)
{
	for (FBurn& Burn : Burning)
	{
		if (Burn.State < 2)
		{
			continue;
		}
		// it creeps: one more place catches every second or two until it has what its health asks; mended, the last lit go out
		Burn.Creep -= Dt;
		if (Burn.Patches.Num() < Burn.Target && (Burn.Creep <= 0.f || Burn.Patches.Num() < 2))
		{
			AddPatch(Burn);
			Burn.Creep = FMath::FRandRange(1.1f, 2.2f);
		}
		else if (Burn.Patches.Num() > Burn.Target && Burn.Creep <= 0.f)
		{
			RemovePatch(Burn);
			Burn.Creep = 0.6f;
		}
		// (the second-generation maps: every burning place feeds the building's blaze, so the fluid's flames rise from all
		// of them and roll together; and the fire's light is where the fire is, as big as there is fire)
		UVLNinja* Ninja = Burn.Ninja != 0 ? UVLNinja::Get(this) : nullptr;
		if (Ninja && Ninja->HasFlames(Burn.Ninja))
		{
			const bool bFeedFluid = Ninja->IsFireActive(Burn.Ninja);
			const UVLNinjaSettings* Set = GetDefault<UVLNinjaSettings>();
			FVector Sum = FVector::ZeroVector;
			int32 Lit = 0;
			for (const FPatch& Patch : Burn.Patches)
			{
				const UNiagaraComponent* Flames = Patch.Fire.Get();
				if (!Flames)
				{
					continue;
				}
				const FVector At = Flames->GetComponentLocation();
				Sum += At;
				++Lit;
				// (three points of fire a frame from each burning place, spread over it: the flames stand as wide as the patch
				// and rise; the fluid rolls them together)
				if (bFeedFluid)
				{
					const int32 Feed = FMath::RoundToInt(3.f * Set->BlazeAmount);
					for (int32 k = 0; k < Feed; ++k)
					{
						Ninja->Point(At + FVector(FMath::FRandRange(-120.f, 120.f), FMath::FRandRange(-120.f, 120.f), FMath::FRandRange(10.f, 90.f)),
							FVector(FMath::FRandRange(-90.f, 90.f), FMath::FRandRange(-90.f, 90.f), FMath::FRandRange(300.f, 520.f)), Set->FlamePointSize * FMath::Clamp(Patch.Size / 150.f, 0.7f, 1.6f));
					}
				}
			}
			if (UVLFX* Fx = Lit > 0 ? UVLFX::Get(this) : nullptr)
			{
				const FVector Middle = Sum / float(Lit);
				Fx->DriveFireLight(Burn.Light, FVector(Middle.X, Middle.Y, FMath::Max(Middle.Z + 180.f, Burn.FireAt.Z - 120.f)), FMath::Min(1.f + 0.14f * float(Lit), 2.8f));
			}
		}
		// the scorch spreads round each patch for its first seconds
		for (FPatch& Patch : Burn.Patches)
		{
			if (Patch.Age < 9.f)
			{
				Patch.Age += Dt;
				if (UDecalComponent* D = Patch.Char.Get())
				{
					const float S = FMath::Lerp(0.2f, 1.f, FMath::Sqrt(FMath::Clamp(Patch.Age / 9.f, 0.f, 1.f)));
					D->SetWorldScale3D(FVector(1.f, S, S));
				}
			}
		}
	}
	for (int32 i = DyingChars.Num() - 1; i >= 0; --i)
	{
		DyingChars[i].Left -= Dt;
		if (DyingChars[i].Left <= 0.f)
		{
			if (UDecalComponent* D = DyingChars[i].Char.Get())
			{
				D->DestroyComponent();
			}
			DyingChars.RemoveAtSwap(i, EAllowShrinking::No);
		}
	}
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
	// the damage's smoke: dark, from each roof (the flames themselves are patches on the surface: TickPatches). Bigger
	// and more of it on a bigger building (the owner, 2026-12-03): the column's puffs, their rise and so its height go
	// by the footprint, smoothly, 0.6 for a hut of 6 m to 1.7 for a hall of 20 m (the system's User.Scale)
	const FVector Foot = Comp->GetStaticMesh()->GetBoundingBox().GetSize();
	const float SmokeScale = FMath::Clamp(FMath::Sqrt(float(Foot.X * Foot.Y)) / 1150.f, 0.6f, 1.7f);
	// (the second-generation maps: the smoke is FluidNinja's, one column of fluid from the first roof, with a fluid
	// flame at its foot while the building burns; the flames on the surface, the embers and the light are as ever. With
	// no simulation free, or too far, the sprite columns as before)
	UVLNinja* Ninja = UVLNinja::Get(this);
	Burn.SmokeScale = SmokeScale;
	Burn.NinjaRetry = 2.f;
	if (Set->Roofs.Num() > 0)
	{
		Burn.SmokeAt = T.TransformPosition(Set->Roofs[0] + FVector(0.f, 0.f, State >= 2 ? 90.f : 20.f));
		if (Ninja && Ninja->IsOn())
		{
			Burn.Ninja = Ninja->StartFire(Burn.SmokeAt, SmokeScale, State >= 2);
		}
	}
	for (int32 i = 0; i < Set->Roofs.Num(); ++i)
	{
		if (i == 0 && Burn.Ninja != 0 && Ninja && Ninja->HasSmoke(Burn.Ninja))
		{
			continue;       // (the fluid's column stands there)
		}
		const int32 Before = Burn.Loops.Num();
		Add(EVLFx::SmokeColumn, Set->Roofs[i] + FVector(0.f, 0.f, State >= 2 ? 90.f : 20.f), SmokeScale);
		if (i == 0 && Burn.Loops.Num() > Before)
		{
			Burn.FirstSmoke = Burn.Loops.Last();
		}
	}
	if (State >= 2)
	{
		if (Set->Roofs.Num() > 0)
		{
			Add(EVLFx::Embers, Set->Roofs[0] + FVector(0.f, 0.f, 60.f));
		}
		// the fire's light: one for the whole building, over the middle of its burning roofs (a little above them, so
		// it lies on the roofs and on the ground and the troops round the walls); bigger with more roofs on fire
		FVector Mid = FVector::ZeroVector;
		for (const FVector& R : Set->Roofs)
		{
			Mid += R;
		}
		Mid = Set->Roofs.Num() > 0 ? Mid / float(Set->Roofs.Num()) : FVector(0.f, 0.f, 300.f);
		// (ABOVE the whole building: a light under the roof's skin would light none of its upper faces)
		Mid.Z = float(Comp->GetStaticMesh()->GetBoundingBox().Max.Z) + 230.f;
		Burn.FireAt = T.TransformPosition(Mid);
		Burn.Light = Fx->AddFireLight(Burn.FireAt, FMath::Min(1.f + 0.3f * float(FMath::Max(Set->Roofs.Num() - 1, 0)), 1.9f));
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
		float Share;
	};
	TArray<FWant, TInlineAllocator<32>> Want;
	// (the sections of every building that stands, loaded in the background before any of them is needed)
	for (const FVLBuildingState& B : Battle->GetBuildings())
	{
		if (const UStaticMeshComponent* Comp = B.IsAlive() ? BuildingMesh(B.Actor.Get()) : nullptr)
		{
			Preload(Comp->GetStaticMesh());
		}
	}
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
				Want.Add({ A, State, Far, Share });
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
			// (it fell while it burned: a small fire and its light stay in the rubble for a while)
			const AActor* Was = Burning[i].Building.Get();
			const FVLBuildingState* B = Was ? Battle->FindBuilding(Was) : nullptr;
			const float Seconds = CVarStateWreck.GetValueOnGameThread();
			if (Burning[i].State >= 2 && Was && (!B || !B->IsAlive()) && Seconds > 0.f && WreckFires.Num() < 4 && CVarState.GetValueOnGameThread() != 0)
			{
				const FVector At = Was->GetActorLocation() + FVector(0.f, 0.f, 40.f);
				FWreckFire& F = WreckFires.AddDefaulted_GetRef();
				F.Loop = Fx->StartLoop(EVLFx::FireSmall, At, 1.f);
				F.Light = Fx->AddFireLight(At + FVector(0.f, 0.f, 120.f), 0.7f);
				F.Left = Seconds;
			}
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
			// (between smoking and burning its patches are kept or put out by TickPatches, not all at once)
			TArray<FPatch> Keep = MoveTemp(Have->Patches);
			TArray<int32> Order = MoveTemp(Have->Order);
			Have->Patches.Reset();
			StartBurn(*Have, W.State);
			Have->Patches = MoveTemp(Keep);
			Have->Order = MoveTemp(Order);
			if (W.State < 2)
			{
				while (Have->Patches.Num() > 0)
				{
					RemovePatch(*Have);
				}
				Have->Order.Reset();
			}
		}
	}
	// the fluid smoke of the second-generation maps (UVLNinja), the nearest buildings first: one that lost its
	// simulation (the camera left, the budget shrank) shows its sprite column again; one without asks again now and
	// then, and gives its sprite column up when it gets one
	if (UVLNinja* Ninja = UVLNinja::Get(this))
	{
		for (const FWant& W : Want)
		{
			FBurn* Have = Burning.FindByPredicate([&](const FBurn& X) { return X.Building.Get() == W.Building; });
			if (!Have || Have->State <= 0 || Have->SmokeAt.IsZero())
			{
				continue;
			}
			if (Have->Ninja != 0 && !Ninja->IsFire(Have->Ninja))
			{
				Have->Ninja = 0;
				Have->NinjaRetry = 3.f;
				if (!Have->FirstSmoke.IsValid())
				{
					if (UNiagaraComponent* C = Fx->StartLoop(EVLFx::SmokeColumn, Have->SmokeAt, Have->SmokeScale))
					{
						Have->Loops.Add(C);
						Have->FirstSmoke = C;
					}
				}
			}
			else if (Have->Ninja == 0 && Ninja->IsOn())
			{
				Have->NinjaRetry -= 0.2f;
				if (Have->NinjaRetry <= 0.f)
				{
					Have->NinjaRetry = 2.f;
					Have->Ninja = Ninja->StartFire(Have->SmokeAt, Have->SmokeScale, Have->State >= 2);
					UNiagaraComponent* Sprite = Have->FirstSmoke.Get();
					if (Have->Ninja != 0 && Sprite && Ninja->HasSmoke(Have->Ninja))
					{
						Have->Loops.RemoveAll([Sprite](const TWeakObjectPtr<UNiagaraComponent>& L) { return L.Get() == Sprite; });
						Fx->StopLoop(Sprite);
						Have->FirstSmoke = nullptr;
					}
				}
			}
		}
	}
	// how many patches of flame each burning building should have: by its size and how far gone it is, the nearest first
	// out of the budget (every burning building keeps two)
	int32 Budget = FMath::Max(CVarStatePatches.GetValueOnGameThread(), 0);
	for (const FWant& W : Want)
	{
		FBurn* Have = W.State >= 2 ? Burning.FindByPredicate([&](const FBurn& X) { return X.Building.Get() == W.Building; }) : nullptr;
		const UStaticMeshComponent* Comp = Have ? BuildingMesh(W.Building) : nullptr;
		if (!Comp || !Comp->GetStaticMesh())
		{
			continue;
		}
		const FVector Size = Comp->GetStaticMesh()->GetBoundingBox().GetSize();
		const int32 Most = FMath::Clamp(FMath::RoundToInt(FMath::Sqrt(float(Size.X * Size.Y)) / 100.f * 0.8f), 5, 13);
		const float Gone = FMath::Clamp((CVarStateFire.GetValueOnGameThread() - W.Share) / FMath::Max(CVarStateFire.GetValueOnGameThread() - 0.06f, 0.01f), 0.f, 1.f);
		const int32 Wish = FMath::RoundToInt(FMath::Lerp(FMath::Max(3.f, Most * 0.35f), float(Most), Gone));
		// (every burning building has five whatever the budget says: a fire does not shrink as the camera turns away)
		Have->Target = FMath::Max(FMath::Min(Wish, Budget), FMath::Min(Wish, 5));
		Budget = FMath::Max(Budget - Have->Target, 0);
	}
}

void UVLDestruction::Tick(float DeltaSeconds)
{
	const UWorld* World = GetWorld();
	if (!World || World->IsPaused())
	{
		return;
	}
	const double Frame = FApp::GetDeltaTime();
	if (Chunks.Num() > 0 || Collapses.Num() > 0)
	{
		const double T0 = FPlatformTime::Seconds();
		TickChunks(DeltaSeconds);
		TickRubbles(DeltaSeconds);
		++Falling.Frames;
		Falling.Sum += Frame;
		if (Frame > Falling.Worst)
		{
			Falling.Worst = Frame;
			Falling.WorstAt = Falling.Clock;
		}
		if (Falling.Clock > 0.3 && Falling.Clock < 2.3)
		{
			Falling.WorstLater = FMath::Max(Falling.WorstLater, Frame);     // (after the first frames, before the battle frees the footprints)
		}
		Falling.Clock += Frame;
		Falling.Own += FPlatformTime::Seconds() - T0;
		Falling.PeakBodies = FMath::Max(Falling.PeakBodies, NumBodies());
		Falling.PeakCollapses = FMath::Max(Falling.PeakCollapses, Collapses.Num());
	}
	else
	{
		if (Falling.Frames > 0)
		{
			LastFall = Falling;
			Falling = FCost();
		}
		CalmFrame = CalmFrame <= 0.0 ? Frame : FMath::Lerp(CalmFrame, Frame, 0.05);
	}
	for (int32 i = WreckFires.Num() - 1; i >= 0; --i)
	{
		FWreckFire& F = WreckFires[i];
		F.Left -= DeltaSeconds;
		if (F.Left <= 0.f)
		{
			if (UVLFX* Fx = UVLFX::Get(this))
			{
				UNiagaraComponent* C = F.Loop.Get();
				if (C)
				{
					Fx->StopLoop(C);
				}
				Fx->RemoveFireLight(F.Light);
			}
			WreckFires.RemoveAtSwap(i, EAllowShrinking::No);
		}
	}
	TickPatches(DeltaSeconds);
	StateClock -= DeltaSeconds;
	if (StateClock <= 0.f)
	{
		StateClock = 0.2f;
		TickStates();
		TickChimneys();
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

FVector UVLDestruction::StoneHit(const UObject* WorldContext, AActor* Building, const FVector& At)
{
	UVLFX* Fx = UVLFX::Get(WorldContext);
	if (!Fx)
	{
		return At;
	}
	const UVLBattle* Battle = UVLBattle::Get(WorldContext);
	const FVLBuildingState* B = (Battle && Building) ? Battle->FindBuilding(Building) : nullptr;
	// (the second-generation maps: FluidNinja's dust rises from what was struck, in its colour; the lumps, chips and
	// clods below are the solid part of the same blow)
	UVLNinja* Ninja = UVLNinja::Get(WorldContext);
	if (!B)
	{
		Fx->Burst(EVLFx::ImpactDirt, At + FVector(0.f, 0.f, 10.f), FRotator::ZeroRotator, 1.5f);
		EVLNinjaSurface Ground = EVLNinjaSurface::Dirt;
		if (Ninja && Ninja->IsOn() && GroundDust(WorldContext, At, Ground))
		{
			Ninja->Impact(At, FVector::UpVector, Ground);
		}
		return At;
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
		// (a porch or a thin roof stops no trace, and the point is then the floor under it, out of sight: where a
		// section stands over the point, the burst is no lower than the middle of the highest one, about the roof's slope)
		UVLDestruction* D = Get(WorldContext);
		if (const FBreakSet* Set = D ? D->SetFor(Comp->GetStaticMesh()) : nullptr)
		{
			const FTransform T = Comp->GetComponentTransform();
			const FVector L = T.InverseTransformPosition(P);
			float Roof = -BIG_NUMBER;
			for (const UStaticMesh* M : Set->Falling)
			{
				const FBox Box = M->GetBoundingBox();
				if (L.X >= Box.Min.X && L.X <= Box.Max.X && L.Y >= Box.Min.Y && L.Y <= Box.Max.Y)
				{
					Roof = FMath::Max(Roof, float(Box.Min.Z + Box.GetSize().Z * 0.55f));
				}
			}
			if (Roof > L.Z + 100.f)
			{
				P = T.TransformPosition(FVector(L.X, L.Y, Roof));
				N = FVector::UpVector;
			}
		}
	}
	// its lumps in the building's own colours: what its walls are built of, what its roof is laid with
	const FLinearColor Walls = IsStone(B->Kind) ? FLinearColor(0.34f, 0.335f, 0.32f) : FLinearColor(0.30f, 0.18f, 0.09f);
	const FLinearColor Roof = (B->Kind == EVLBuilding::Granary || B->Kind == EVLBuilding::Farm) ? FLinearColor(0.46f, 0.34f, 0.10f)       // thatch
		: (B->Kind == EVLBuilding::Castle || B->Kind == EVLBuilding::Mine) ? FLinearColor(0.30f, 0.295f, 0.28f)                          // more stone
		: FLinearColor(0.10f, 0.20f, 0.07f);                                                                                                // green tiles
	Fx->BurstTinted(EVLFx::DebrisBurst, P + N * 20.f, Along(N), Walls, Roof);
	Fx->Burst(IsStone(B->Kind) ? EVLFx::ImpactStone : EVLFx::ImpactWood, P + N * 20.f, Along(N), 1.6f);
	if (Ninja && Ninja->IsOn())
	{
		Ninja->Impact(P, N, DustOf(B->Kind));
	}
	return P;
}

FVector UVLDestruction::RoofPoint(const AActor* Building)
{
	const UStaticMeshComponent* Comp = BuildingMesh(Building);
	const FBreakSet* Set = Comp ? SetFor(Comp->GetStaticMesh()) : nullptr;
	if (Set && Set->Roofs.Num() > 0)
	{
		return Comp->GetComponentTransform().TransformPosition(Set->Roofs[0]);
	}
	return Building ? Building->GetActorLocation() : FVector::ZeroVector;
}

void UVLDestruction::LogStats() const
{
	int32 Sinking = 0;
	for (const FChunk& C : Chunks)
	{
		Sinking += C.Sink >= 0.f ? 1 : 0;
	}
	UE_LOG(LogSovereignRealms, Log, TEXT("fx: %d building(s) falling in sections (%d bodies, %d section(s) sinking, %d actor(s) in the pool); since the map opened %d fell in sections (%d of them in grid fragments), %d slumped; %d building(s) smoking or burning"),
		Collapses.Num(), NumBodies(), Sinking, FreeActors.Num(), Broken, GridBroken, Slumped, Burning.Num());
	const FCost& F = Falling.Frames > 0 ? Falling : LastFall;
	if (F.Frames > 0)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("fx: the %s fall: %d frames, %.2f ms a frame on average, the worst %.2f ms at %.2f s, the worst while they fell (0.3 .. 2.3 s) %.2f ms (a calm frame: %.2f ms); at most %d building(s) and %d bodies at once; this code's own share %.3f ms a frame"),
			Falling.Frames > 0 ? TEXT("current") : TEXT("last"), F.Frames, F.Sum / F.Frames * 1000.0, F.Worst * 1000.0, F.WorstAt, F.WorstLater * 1000.0, CalmFrame * 1000.0, F.PeakCollapses, F.PeakBodies, F.Own / F.Frames * 1000.0);
	}
	for (const FBurn& B : Burning)
	{
		UE_LOG(LogSovereignRealms, Log, TEXT("fx:   %s %s (%d loop(s))"), B.Building.IsValid() ? *B.Building->GetName() : TEXT("-"), B.State >= 2 ? TEXT("burning") : TEXT("smoking"), B.Loops.Num());
	}
}

// ------------------------------------------------------------------------------------------------ console

namespace
{
	FAutoConsoleCommandWithWorldAndArgs CmdFx(TEXT("vl.FX"),
		TEXT("vl.FX: what effects are alive. vl.FX play <name> X Y Z|g [scale]: one effect of /Game/FX/vfx there (g: on the ground there; a loop runs 6 s). vl.FX health <0..1> [enemy|all]: every building's health to that share. vl.FX collapse [n|all] [enemy|mine|any] [X Y]: the n buildings nearest the camera (or that point) fall (never a castle). vl.FX arrow X Y Z [NX NY NZ] / vl.FX stone X Y Z: an arrow / a catapult's stone strikes there. vl.FX list: every building, where it stands, its mesh and health"),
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
				FVector At(Num(2, 0.f), Num(3, 0.f), Num(4, 0.f));
				if (Args[4] == TEXT("g"))
				{
					// (Z "g": on the ground there)
					FHitResult Ground;
					const float Top = float(Fx->ViewPoint().Z);
					if (World->LineTraceSingleByChannel(Ground, FVector(At.X, At.Y, Top), FVector(At.X, At.Y, Top - 100000.f), ECC_WorldStatic, FCollisionQueryParams(SCENE_QUERY_STAT(VLFxPlay), true)))
					{
						At = Ground.ImpactPoint + FVector(0.f, 0.f, 20.f);
					}
				}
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
						Near.Emplace(Args.Num() >= 5 ? float(FVector::Dist2D(A->GetActorLocation(), FVector(Num(3, 0.f), Num(4, 0.f), 0.f))) : Fx->ViewDistance(A->GetActorLocation()), A);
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
			else if (Verb == TEXT("list") && Battle)
			{
				for (const FVLBuildingState& B : Battle->GetBuildings())
				{
					const AActor* A = B.Actor.Get();
					const UStaticMeshComponent* Comp = BuildingMesh(A);
					if (A && B.IsAlive() && Comp && Comp->GetStaticMesh())
					{
						const FBox Box = Comp->Bounds.GetBox();
						const FVector Roof = D->RoofPoint(A);
						UE_LOG(LogSovereignRealms, Log, TEXT("fx building: %s | team %d | mesh %s | at %.0f %.0f %.0f | size %.0f %.0f %.0f | health %.0f of %.0f | site %d | roof %.0f %.0f %.0f"), *B.Name, B.Team, *Comp->GetStaticMesh()->GetName(),
							A->GetActorLocation().X, A->GetActorLocation().Y, A->GetActorLocation().Z, Box.GetSize().X, Box.GetSize().Y, Box.GetSize().Z, B.Health, B.MaxHealth, B.IsSite() ? 1 : 0, Roof.X, Roof.Y, Roof.Z);
					}
				}
			}
			else if ((Verb == TEXT("arrow") || Verb == TEXT("stone")) && Battle && Args.Num() >= 4)
			{
				FVector At(Num(1, 0.f), Num(2, 0.f), Num(3, 0.f));
				if (Args[3] == TEXT("g"))
				{
					FHitResult Ground;
					const float Top = float(Fx->ViewPoint().Z);
					if (World->LineTraceSingleByChannel(Ground, FVector(At.X, At.Y, Top), FVector(At.X, At.Y, Top - 100000.f), ECC_WorldStatic, FCollisionQueryParams(SCENE_QUERY_STAT(VLFxStone), true)))
					{
						At = Ground.ImpactPoint;
					}
				}
				AActor* Wall = Battle->BuildingAt(At, 0, 300.f);
				Wall = Wall ? Wall : Battle->BuildingAt(At, 1, 300.f);
				if (Verb == TEXT("arrow"))
				{
					// (as an arrow from the camera would: where the line to the point first meets the building)
					FVector Normal(Num(4, 0.f), Num(5, 0.f), Num(6, 1.f));
					FHitResult Hit;
					const FVector Eye = Fx->ViewPoint();
					if (UStaticMeshComponent* Comp = BuildingMesh(Wall); Comp && Args.Num() < 7
						&& Comp->LineTraceComponent(Hit, Eye, At + (At - Eye).GetSafeNormal() * 500.f, FCollisionQueryParams(SCENE_QUERY_STAT(VLFxArrow), true)))
					{
						At = Hit.ImpactPoint;
						Normal = Hit.ImpactNormal;
					}
					UVLDestruction::ArrowHit(World, Wall, At, Normal);
				}
				else
				{
					At = UVLDestruction::StoneHit(World, Wall, At);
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
