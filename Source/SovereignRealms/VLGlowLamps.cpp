// The glow lamps (UVLDayNight, VLDayNight.h): every lantern, lamp and lit window of a mesh has its own light, wherever
// the mesh stands (the owner, 2026-12-05: "all lights should emit light, like the lanterns for buildings, etc. Each one
// of them should be emitting their own light").
//
// Where they are: VLGlowLamps.inl (Tools/ue/gen_glow_lamps.py), every lump of glowing voxels of each mesh, from the
// meshes' json. The level builder put a lamp at those places in the levels it built (Tools/ue/build_level.py lamps()),
// but nothing gave one to what is raised in the match (a farm, a barracks, a watch tower, a mine's lanterns), to a
// ship, or to a level's prop whose lamp was never baked. So the game looks for them itself: a few hundred actors a
// frame, round and round over the levels' actors (a building raised in the match is found within a second or two),
// and gives each lump of glow of a mesh in the table a light of the levels' lamps' look (UVLDayNight::AdoptLamp: warm,
// a soft broad pool, strong at night, faint by day, no shadows, out of the indirect lighting, no draw distance), made on
// the mesh's own actor and attached to the mesh, so it moves with a ship and goes with its building. Where the level
// already has a lamp at that place (within 90 cm), that lamp is taken over instead of doubled.
//
// A site's lights shine while its mesh is shown: not while a building is still rising (its own mesh stands hidden
// then), not while it is hidden in the fog of war, not once it has fallen; and they go when the mesh is changed or
// its actor is gone. The placement ghost and the copy that rises while a building is built (actors of the match
// without collision) are left alone. `vl.Lamps` says how many; `vl.Lamps.Glow 0` puts the made ones out.

#include "VLDayNight.h"
#include "SovereignRealms.h"
#include "VLFirelight.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Level.h"
#include "Engine/PointLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CsvProfiler.h"

/** A lump of glowing voxels of a mesh: the mesh, its place in the mesh's own space (cm), its size 0.25 .. 1. */
struct FVLGlowSpec
{
	const TCHAR* Mesh;
	float X, Y, Z, Size;
};

#include "VLGlowLamps.inl"

namespace VLGlow
{
	TAutoConsoleVariable<int32> CVarGlowLamps(TEXT("vl.Lamps.Glow"), 1,
		TEXT("1: every lantern, lamp and lit window of a mesh (VLGlowLamps.inl) has its own light, wherever the mesh stands. 0: those made for it go out"));
	TAutoConsoleVariable<int32> CVarGlowPerFrame(TEXT("vl.Lamps.GlowLook"), 256,
		TEXT("how many actors a frame the look for meshes with lanterns goes through (round and round)"));

	/** The table by mesh name: the rows of GGlowLamps. */
	const TMap<FName, TArray<int32>>& Table()
	{
		static const TMap<FName, TArray<int32>> ByMesh = []
		{
			TMap<FName, TArray<int32>> M;
			for (int32 i = 0; GGlowLamps[i].Mesh; ++i)
			{
				M.FindOrAdd(FName(GGlowLamps[i].Mesh)).Add(i);
			}
			return M;
		}();
		return ByMesh;
	}

	/** The cap on the lights one component (a mesh of many instances) may be given. */
	constexpr int32 MaxPerComponent = 256;
	/** How near a level's lamp must stand to a lump of glow to be taken for its light (cm). */
	constexpr float TakeDistance = 90.f;
}

void UVLDayNight::TickGlowLamps(float DeltaSeconds)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VL_GlowLamps);
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const bool bEnabled = VLGlow::CVarGlowLamps.GetValueOnGameThread() != 0;
	// ---- the look: a few hundred actors a frame, round and round over the levels' actors; between two rounds it rests
	// a second
	GlowClock -= DeltaSeconds;
	GlowRest -= DeltaSeconds;
	if (bEnabled && GlowRest <= 0.f)
	{
		const TArray<ULevel*>& Levels = World->GetLevels();
		int32 Budget = FMath::Max(VLGlow::CVarGlowPerFrame.GetValueOnGameThread(), 1);
		while (Budget > 0 && Levels.Num() > 0)
		{
			if (GlowLevelIndex >= Levels.Num())
			{
				GlowLevelIndex = 0;
				GlowCursor = 0;
				GlowRest = 1.f;
				break;
			}
			ULevel* Level = Levels[GlowLevelIndex];
			if (!Level || !Level->bIsVisible || GlowCursor >= Level->Actors.Num())
			{
				++GlowLevelIndex;
				GlowCursor = 0;
				continue;
			}
			AActor* A = Level->Actors[GlowCursor++];
			--Budget;
			if (IsValid(A) && !A->IsActorBeingDestroyed())
			{
				GlowLook(A, Level);
			}
		}
	}
	// ---- four times a second: each site shines while its mesh is shown
	if (GlowClock > 0.f)
	{
		return;
	}
	GlowClock = 0.25f;
	// (vl.Lamps.Glow switched: every site's lights are set again)
	const bool bSwitched = bEnabled != bGlowEnabled;
	bGlowEnabled = bEnabled;
	for (int32 i = GlowSites.Num() - 1; i >= 0; --i)
	{
		FGlowSite& S = GlowSites[i];
		UStaticMeshComponent* C = S.Comp.Get();
		const AActor* Owner = C ? C->GetOwner() : nullptr;
		if (!C || !Owner || C->GetStaticMesh() != S.Mesh.Get())
		{
			// gone, or another mesh: its lights go (a level's lamp taken over is put out), and a mesh on it is looked at again
			for (int32 k = 0; k < S.Lights.Num(); ++k)
			{
				if (UPointLightComponent* L = S.Lights[k].Get())
				{
					if (S.Made[k])
					{
						L->DestroyComponent();
					}
					else
					{
						L->SetVisibility(false);
					}
				}
			}
			if (C)
			{
				GlowSeen.Remove(C);
			}
			GlowSites.RemoveAtSwap(i, EAllowShrinking::No);
			continue;
		}
		const bool bShown = C->IsRegistered() && C->IsVisible() && !C->bHiddenInGame && !Owner->IsHidden();
		if (bShown == S.bOn && !bSwitched)
		{
			continue;
		}
		S.bOn = bShown;
		for (int32 k = 0; k < S.Lights.Num(); ++k)
		{
			// (with vl.Lamps.Glow 0 those made here go out; a level's own lamp follows its mesh still)
			const bool bOn = bShown && (bEnabled || !S.Made[k]);
			if (UPointLightComponent* L = S.Lights[k].Get(); L && L->IsVisible() != bOn)
			{
				L->SetVisibility(bOn);
			}
		}
	}
}

void UVLDayNight::GlowLook(AActor* A, ULevel* Level)
{
	const TMap<FName, TArray<int32>>& Table = VLGlow::Table();
	TInlineComponentArray<UStaticMeshComponent*> Comps(A);
	for (UStaticMeshComponent* C : Comps)
	{
		UStaticMesh* M = C ? C->GetStaticMesh() : nullptr;
		const TArray<int32>* Rows = M ? Table.Find(M->GetFName()) : nullptr;
		if (!Rows || GlowSeen.Contains(C))
		{
			continue;
		}
		// (the placement ghost and the copy that rises while a building is built: actors of the match, not of the level,
		// without collision. A level's own boat has none either, and is lit)
		const bool bOfLevel = A->HasAnyFlags(RF_WasLoaded) || A->IsNetStartupActor();
		if (!bOfLevel && A->IsA<AStaticMeshActor>() && C->GetCollisionEnabled() == ECollisionEnabled::NoCollision)
		{
			continue;
		}
		GlowSeen.Add(C);
		// the level's lamps (once a level): a lump of glow with one of them standing at it is lit by that one
		TArray<TPair<FVector, TWeakObjectPtr<UPointLightComponent>>>* Baked = GlowLevelLamps.Find(Level);
		if (!Baked)
		{
			Baked = &GlowLevelLamps.Add(Level);
			for (AActor* X : Level->Actors)
			{
				if (const APointLight* P = Cast<APointLight>(X))
				{
					if (UPointLightComponent* PC = Cast<UPointLightComponent>(P->GetLightComponent()))
					{
						Baked->Emplace(PC->GetComponentLocation(), PC);
					}
				}
			}
		}
		// where: each lump, on each instance of an instanced mesh (in the component's own space)
		TArray<FTransform, TInlineAllocator<1>> Places;
		if (const UInstancedStaticMeshComponent* ISM = Cast<UInstancedStaticMeshComponent>(C))
		{
			for (int32 n = 0; n < ISM->GetInstanceCount() && Places.Num() * Rows->Num() < VLGlow::MaxPerComponent; ++n)
			{
				FTransform T;
				if (ISM->GetInstanceTransform(n, T, false))
				{
					Places.Add(T);
				}
			}
		}
		else
		{
			Places.Add(FTransform::Identity);
		}
		const FTransform ToWorld = C->GetComponentTransform();
		const bool bShown = C->IsVisible() && !C->bHiddenInGame && !A->IsHidden();
		FGlowSite& S = GlowSites.AddDefaulted_GetRef();
		S.Comp = C;
		S.Mesh = M;
		S.bOn = bShown;
		for (const FTransform& Place : Places)
		{
			for (const int32 r : *Rows)
			{
				const FVLGlowSpec& G = GGlowLamps[r];
				const FVector Local = Place.TransformPosition(FVector(G.X, G.Y, G.Z));
				const FVector At = ToWorld.TransformPosition(Local);
				UPointLightComponent* PL = nullptr;
				for (const TPair<FVector, TWeakObjectPtr<UPointLightComponent>>& B : *Baked)
				{
					if (FVector::DistSquared(B.Key, At) < FMath::Square(VLGlow::TakeDistance) && B.Value.IsValid())
					{
						PL = B.Value.Get();
						break;
					}
				}
				const bool bMade = PL == nullptr;
				if (bMade)
				{
					// a light of the levels' lamps' look (no shadows, out of the indirect lighting: VLFirelight.h), on the
					// mesh's own actor, at the lump
					PL = NewObject<UPointLightComponent>(A);
					PL->SetMobility(EComponentMobility::Movable);
					PL->SetupAttachment(C);
					PL->SetRelativeLocation(Local);
					PL->SetUsingAbsoluteScale(true);
					VLFireLampInit(PL, 12.f);
					PL->SetVisibility(bShown);
					PL->RegisterComponent();
					// (as the level builder makes a lamp: 480 cm times 0.6 + 0.4 of its size)
					AdoptLamp(PL, G.Size, 480.f * (0.6f + 0.4f * G.Size));
					++GlowMade;
				}
				else
				{
					PL->SetVisibility(bShown);
					++GlowTaken;
				}
				S.Lights.Add(PL);
				S.Made.Add(bMade);
			}
		}
	}
}

FString UVLDayNight::DescribeLamps() const
{
	int32 All = 0, Shining = 0;
	for (const FLamp& L : Lamps)
	{
		if (const UPointLightComponent* C = L.Light.Get())
		{
			++All;
			Shining += C->IsVisible() ? 1 : 0;
		}
	}
	int32 SitesOn = 0, Lights = 0;
	for (const FGlowSite& S : GlowSites)
	{
		SitesOn += S.bOn ? 1 : 0;
		Lights += S.Lights.Num();
	}
	const float Draw = VLDNTune(TEXT("LampDraw"), 0.f);
	return FString::Printf(TEXT("lamps: %d (%d shining), draw distance %s; glow lamps: %d meshes with lanterns (%d shown), %d lights (%d made for them so far, %d of the level's own taken over)"),
		All, Shining, Draw > 0.f ? *FString::Printf(TEXT("%.0f cm"), Draw) : TEXT("none"), GlowSites.Num(), SitesOn, Lights, GlowMade, GlowTaken);
}

namespace VLGlow
{
	FAutoConsoleCommandWithWorldAndArgs CmdLamps(TEXT("vl.Lamps"), TEXT("vl.Lamps: the levels' lamps and the glow lamps (the lanterns of buildings, ships and props): how many, how many shining"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (const UVLDayNight* DN = UVLDayNight::Get(World))
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("%s"), *DN->DescribeLamps());
			}
		}));
}
