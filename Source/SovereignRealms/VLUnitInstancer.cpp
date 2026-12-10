#include "VLUnitInstancer.h"
#include "SovereignRealms.h"
#include "VLBattle.h"
#include "VLCharacterData.h"
#include "VLKing.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	TAutoConsoleVariable<int32> CVarUnitInstancing(TEXT("vl.Opt.UnitInstancing"), 1,
		TEXT("1: render unit parts through shared UInstancedStaticMeshComponents (FP-15). 0: individual UVLPartMeshComponents (for A/B comparing)"));
	TAutoConsoleVariable<int32> CVarUnitInstVelocity(TEXT("vl.Opt.UnitInstVelocity"), 1,
		TEXT("1: maintain per-instance previous transforms on opaque unit ISMs for crisp TSR motion vectors (fixes zoomed troop smear). 0: skip RenderVelocities pass on unit ISMs"));

	constexpr float GFlashLevelScale[4] = { 0.22f, 0.48f, 0.74f, 1.00f };

	// Small bounds-centered inflation (~1.5%) prevents depth z-fighting between the translucent flash ISM
	// and the opaque base ISM without shifting parts away from their joint pivots.
	FORCEINLINE FTransform MakeFlashTransform(const UStaticMesh* Asset, const FTransform& MeshWorld)
	{
		const FVector Center = Asset ? Asset->GetBounds().Origin : FVector::ZeroVector;
		constexpr double Inflate = 1.015;
		const FTransform LocalInflate(FQuat::Identity, Center * (1.0 - Inflate), FVector(Inflate));
		return LocalInflate * MeshWorld;
	}

	FORCEINLINE uint64 PackPrevKey(int32 Bucket, FPrimitiveInstanceId Id)
	{
		return (uint64(uint32(Bucket)) << 32) | uint64(uint32(Id.Id));
	}

	FAutoConsoleCommandWithWorldAndArgs CmdInstStats(TEXT("vl.InstStats"),
		TEXT("log UVLUnitInstancer bucket counts, active instances, and per-frame updates"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (const UVLUnitInstancer* Inst = UVLUnitInstancer::Get(World))
			{
				UE_LOG(LogSovereignRealms, Log, TEXT("instancer: %s"), *Inst->Describe());
			}
		}));
}

UVLUnitInstancer* UVLUnitInstancer::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVLUnitInstancer>() : nullptr;
}

bool UVLUnitInstancer::IsEnabled()
{
	return CVarUnitInstancing.GetValueOnGameThread() != 0;
}

void UVLUnitInstancer::Deinitialize()
{
	for (FBucket& B : Buckets)
	{
		if (B.ISM && IsValid(B.ISM))
		{
			B.ISM->ClearInstances();
			B.ISM->DestroyComponent();
		}
		B.ISM = nullptr;
		B.ActiveCount = 0;
	}
	Buckets.Reset();
	BucketMap.Reset();
	FlashPalettes.Reset();
	MovedPrevFrame.Reset();
	MovedThisFrame.Reset();
	UpdatedThisFrameKeys.Reset();
	if (HostActor && IsValid(HostActor))
	{
		HostActor->Destroy();
	}
	HostActor = nullptr;
	Super::Deinitialize();
}

void UVLUnitInstancer::EnsureHost()
{
	if (HostActor && IsValid(HostActor))
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	FActorSpawnParameters Params;
	Params.Name = MakeUniqueObjectName(World, AActor::StaticClass(), TEXT("VLUnitInstancerHost"));
	Params.ObjectFlags = RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	HostActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
	if (HostActor)
	{
		HostActor->ClearFlags(RF_Transactional);
		HostActor->SetActorEnableCollision(false);
		HostActor->SetActorTickEnabled(false);
		USceneComponent* Root = NewObject<USceneComponent>(HostActor, TEXT("Root"));
		Root->ClearFlags(RF_Transactional);
		Root->SetMobility(EComponentMobility::Static);
		Root->SetWorldTransform(FTransform::Identity);
		HostActor->SetRootComponent(Root);
		Root->RegisterComponent();
	}
}

UMaterialInstanceDynamic* UVLUnitInstancer::GetFlashMID(UMaterialInterface* BaseFlashMat, uint8 FlashLevel)
{
	if (!BaseFlashMat || FlashLevel < 1 || FlashLevel > NumFlashLevels)
	{
		return nullptr;
	}
	FFlashPalette& Pal = FlashPalettes.FindOrAdd(BaseFlashMat);
	const int32 Slot = int32(FlashLevel) - 1;
	if (!Pal.Levels[Slot] || !IsValid(Pal.Levels[Slot]))
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseFlashMat, this);
		if (MID)
		{
			static const FName FlashName(TEXT("Flash"));
			MID->SetScalarParameterValue(FlashName, GFlashLevelScale[Slot] * 0.92f);
		}
		Pal.Levels[Slot] = MID;
	}
	return Pal.Levels[Slot];
}

int32 UVLUnitInstancer::FindOrCreateBucket(const FBucketKey& Key, const UStaticMeshComponent* TemplateMesh, UMaterialInterface* FlashMat)
{
	if (const int32* Found = BucketMap.Find(Key))
	{
		return *Found;
	}
	UStaticMesh* Asset = Key.Mesh.Get();
	if (!Asset)
	{
		return INDEX_NONE;
	}
	EnsureHost();
	if (!HostActor)
	{
		return INDEX_NONE;
	}

	const int32 NewIdx = Buckets.Num();
	const FName CompName(*FString::Printf(TEXT("UnitISM_%d_%s_T%u_S%u_F%u"), NewIdx, *Asset->GetName(), Key.TeamLook, Key.Stencil, Key.FlashLevel));
	UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(HostActor, CompName);
	ISM->ClearFlags(RF_Transactional);
	ISM->SetStaticMesh(Asset);
	ISM->SetMobility(EComponentMobility::Movable);
	ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ISM->SetGenerateOverlapEvents(false);
	ISM->SetCanEverAffectNavigation(false);
	ISM->bSelectable = false;
	ISM->bUseAsOccluder = false;
	ISM->bHasPerInstanceHitProxies = false;
	ISM->bAffectDistanceFieldLighting = false;
	bVelocityOn = CVarUnitInstVelocity.GetValueOnGameThread() != 0;
	if (Key.FlashLevel == 0 && bVelocityOn)
	{
		ISM->SetHasPerInstancePrevTransforms(true);
	}

	if (Key.FlashLevel == 0)
	{
		ISM->SetCastShadow(true);
		ISM->bCastContactShadow = true;
		ISM->bAffectDynamicIndirectLighting = bUnitGI;
		ISM->IndirectLightingCacheQuality = bUnitGI ? ILCQ_Point : ILCQ_Off;
		ISM->SetRenderCustomDepth(Key.Stencil != 0);
		ISM->SetCustomDepthStencilValue(Key.Stencil);
		if (TemplateMesh)
		{
			const int32 NumMats = Asset->GetStaticMaterials().Num();
			for (int32 m = 0; m < NumMats; ++m)
			{
				UMaterialInterface* OverrideMat = TemplateMesh->GetMaterial(m);
				if (OverrideMat && OverrideMat != Asset->GetMaterial(m))
				{
					ISM->SetMaterial(m, OverrideMat);
				}
			}
		}
	}
	else
	{
		ISM->SetCastShadow(false);
		ISM->bCastContactShadow = false;
		ISM->bAffectDynamicIndirectLighting = false;
		ISM->IndirectLightingCacheQuality = ILCQ_Off;
		ISM->SetRenderCustomDepth(false);
		UMaterialInstanceDynamic* FlashMID = GetFlashMID(FlashMat, Key.FlashLevel);
		const int32 NumMats = FMath::Max(Asset->GetStaticMaterials().Num(), 1);
		for (int32 m = 0; m < NumMats; ++m)
		{
			ISM->SetMaterial(m, FlashMID);
		}
	}

	ISM->SetupAttachment(HostActor->GetRootComponent());
	ISM->SetWorldTransform(FTransform::Identity);
	ISM->RegisterComponent();

	FBucket& B = Buckets.AddDefaulted_GetRef();
	B.Key = Key;
	B.ISM = ISM;
	B.ActiveCount = 0;
	BucketMap.Add(Key, NewIdx);
	return NewIdx;
}

uint8 UVLUnitInstancer::ComputeTeamLook(const AVLKing* Unit)
{
	if (!Unit)
	{
		return 0;
	}
	const bool bEnemy = Unit->Team != 0;
	return (bEnemy && (!Unit->bAmbient || Unit->Team > 0)) ? 1 : 0;
}

uint8 UVLUnitInstancer::ComputeStencil(const AVLKing* Unit)
{
	if (!Unit || !Unit->bDepthOn)
	{
		return 0;
	}
	const bool bNoOutline = Unit->bTowerGuard || Unit->bAboardLook;
	return (Unit->Team != UVLBattle::Mine() || bNoOutline) ? 2 : 1;
}

void UVLUnitInstancer::SyncNode(AVLKing* Unit, int32 NodeIndex, const FTransform& MeshWorld, bool bVisible, bool bTeleport)
{
	if (!Unit || !Unit->RigNodes.IsValidIndex(NodeIndex))
	{
		return;
	}
	AVLKing::FRigNode& N = Unit->RigNodes[NodeIndex];
	UStaticMeshComponent* PartMesh = N.Mesh;
	UStaticMesh* Asset = PartMesh ? PartMesh->GetStaticMesh() : nullptr;

	auto RemovePrimary = [&]()
	{
		if (N.InstBucket != INDEX_NONE && N.InstId.IsValid() && Buckets.IsValidIndex(N.InstBucket))
		{
			FBucket& B = Buckets[N.InstBucket];
			if (B.ISM && B.ISM->IsValidId(N.InstId))
			{
				B.ISM->RemoveInstanceById(N.InstId);
				B.ActiveCount = FMath::Max(0, B.ActiveCount - 1);
				++FrameRemoves;
			}
		}
		N.InstBucket = INDEX_NONE;
		N.InstId = FPrimitiveInstanceId();
	};

	auto RemoveFlash = [&]()
	{
		if (N.FlashBucket != INDEX_NONE && N.FlashId.IsValid() && Buckets.IsValidIndex(N.FlashBucket))
		{
			FBucket& B = Buckets[N.FlashBucket];
			if (B.ISM && B.ISM->IsValidId(N.FlashId))
			{
				B.ISM->RemoveInstanceById(N.FlashId);
				B.ActiveCount = FMath::Max(0, B.ActiveCount - 1);
			}
		}
		N.FlashBucket = INDEX_NONE;
		N.FlashId = FPrimitiveInstanceId();
	};

	if (!bVisible || !Asset || Unit->IsHidden())
	{
		RemovePrimary();
		RemoveFlash();
		return;
	}

	// Fast path: 99%+ of moving limbs stay in the exact same bucket (team/stencil changes go through RefreshUnitLook).
	int32 WantBucket = INDEX_NONE;
	const bool bReuseBucket = N.InstBucket != INDEX_NONE && N.InstId.IsValid() && !Unit->bRigLookDirty && Buckets.IsValidIndex(N.InstBucket);
	if (bReuseBucket)
	{
		WantBucket = N.InstBucket;
	}
	else
	{
		FBucketKey WantKey;
		WantKey.Mesh = Asset;
		WantKey.TeamLook = ComputeTeamLook(Unit);
		WantKey.Stencil = ComputeStencil(Unit);
		WantKey.FlashLevel = 0;
		WantBucket = FindOrCreateBucket(WantKey, PartMesh, nullptr);
		if (WantBucket == INDEX_NONE)
		{
			return;
		}
	}

	if (N.InstBucket != WantBucket || !N.InstId.IsValid())
	{
		RemovePrimary();
		FBucket& B = Buckets[WantBucket];
		N.InstId = B.ISM->AddInstanceById(MeshWorld, /*bWorldSpace=*/false);
		N.InstBucket = WantBucket;
		Unit->bInstPresent = true;
		++B.ActiveCount;
		++FrameAdds;
	}
	else
	{
		FBucket& B = Buckets[WantBucket];
		if (B.ISM && B.ISM->IsValidId(N.InstId))
		{
			const int32 Idx = B.ISM->GetInstanceIndexForId(N.InstId);
			if (B.ISM->PerInstanceSMData.IsValidIndex(Idx))
			{
				B.ISM->PerInstanceSMData[Idx].Transform = MeshWorld.ToMatrixWithScale();
				if (B.ISM->PerInstancePrevTransform.IsValidIndex(Idx))
				{
					const FTransform& PrevXform = (bTeleport || !N.bSent) ? MeshWorld : N.PrevSent;
					B.ISM->PerInstancePrevTransform[Idx] = PrevXform.ToMatrixWithScale();
					const uint64 Packed = PackPrevKey(WantBucket, N.InstId);
					if (!UpdatedThisFrameKeys.Contains(Packed))
					{
						UpdatedThisFrameKeys.Add(Packed);
						if (!bTeleport)
						{
							MovedThisFrame.Add({ WantBucket, N.InstId, MeshWorld });
						}
					}
				}
				B.DirtyIndices.Add(Idx);
				++FrameUpdates;
			}
		}
	}

	// Keep active hit-flash overlay instance in sync with moving primary instance
	const uint8 WantFlash = Unit->InstFlashLevel;
	UMaterialInterface* FlashBase = WantFlash > 0 && Unit->Loaded ? Unit->Loaded->FlashMaterial.Get() : nullptr;
	if (WantFlash > 0 && FlashBase)
	{
		int32 WantFlashBucket = INDEX_NONE;
		if (N.FlashBucket != INDEX_NONE && N.FlashId.IsValid() && Buckets.IsValidIndex(N.FlashBucket) && Buckets[N.FlashBucket].Key.FlashLevel == WantFlash)
		{
			WantFlashBucket = N.FlashBucket;
		}
		else
		{
			FBucketKey FlashKey;
			FlashKey.Mesh = Asset;
			FlashKey.TeamLook = 0;
			FlashKey.Stencil = 0;
			FlashKey.FlashLevel = WantFlash;
			WantFlashBucket = FindOrCreateBucket(FlashKey, nullptr, FlashBase);
		}
		if (WantFlashBucket != INDEX_NONE)
		{
			const FTransform FlashWorld = MakeFlashTransform(Asset, MeshWorld);
			if (N.FlashBucket != WantFlashBucket || !N.FlashId.IsValid())
			{
				RemoveFlash();
				FBucket& FB = Buckets[WantFlashBucket];
				N.FlashId = FB.ISM->AddInstanceById(FlashWorld, /*bWorldSpace=*/false);
				N.FlashBucket = WantFlashBucket;
				++FB.ActiveCount;
			}
			else
			{
				FBucket& FB = Buckets[WantFlashBucket];
				if (FB.ISM && FB.ISM->IsValidId(N.FlashId))
				{
					const int32 Idx = FB.ISM->GetInstanceIndexForId(N.FlashId);
					if (FB.ISM->PerInstanceSMData.IsValidIndex(Idx))
					{
						FB.ISM->PerInstanceSMData[Idx].Transform = FlashWorld.ToMatrixWithScale();
						if (FB.ISM->PerInstancePrevTransform.IsValidIndex(Idx))
						{
							const FTransform PrevFlash = (bTeleport || !N.bSent) ? FlashWorld : MakeFlashTransform(Asset, N.PrevSent);
							FB.ISM->PerInstancePrevTransform[Idx] = PrevFlash.ToMatrixWithScale();
						}
						FB.DirtyIndices.Add(Idx);
					}
				}
			}
		}
	}
	else if (N.FlashBucket != INDEX_NONE)
	{
		RemoveFlash();
	}
}

void UVLUnitInstancer::RefreshUnitLook(AVLKing* Unit)
{
	if (!Unit || !Unit->bRigInstanced)
	{
		return;
	}
	if (Unit->IsHidden())
	{
		RemoveUnit(Unit);
		return;
	}
	const uint8 TeamLook = ComputeTeamLook(Unit);
	const uint8 Stencil = ComputeStencil(Unit);
	for (AVLKing::FRigNode& N : Unit->RigNodes)
	{
		if (N.InstBucket == INDEX_NONE || !N.InstId.IsValid() || !N.Mesh)
		{
			continue;
		}
		UStaticMesh* Asset = N.Mesh->GetStaticMesh();
		if (!Asset)
		{
			continue;
		}
		FBucketKey WantKey;
		WantKey.Mesh = Asset;
		WantKey.TeamLook = TeamLook;
		WantKey.Stencil = Stencil;
		WantKey.FlashLevel = 0;
		const int32 WantBucket = FindOrCreateBucket(WantKey, N.Mesh, nullptr);
		if (WantBucket == INDEX_NONE || WantBucket == N.InstBucket)
		{
			continue;
		}
		if (Buckets.IsValidIndex(N.InstBucket))
		{
			FBucket& OldB = Buckets[N.InstBucket];
			if (OldB.ISM && OldB.ISM->IsValidId(N.InstId))
			{
				OldB.ISM->RemoveInstanceById(N.InstId);
				OldB.ActiveCount = FMath::Max(0, OldB.ActiveCount - 1);
				++FrameRemoves;
			}
		}
		FBucket& NewB = Buckets[WantBucket];
		N.InstId = NewB.ISM->AddInstanceById(N.Sent, /*bWorldSpace=*/false);
		N.InstBucket = WantBucket;
		++NewB.ActiveCount;
		++FrameAdds;
	}
}

void UVLUnitInstancer::SyncUnitFlash(AVLKing* Unit, uint8 NewFlashLevel)
{
	if (!Unit || !Unit->bRigInstanced)
	{
		return;
	}
	Unit->InstFlashLevel = NewFlashLevel;
	UMaterialInterface* FlashBase = Unit->Loaded ? Unit->Loaded->FlashMaterial.Get() : nullptr;
	const bool bShowFlash = (NewFlashLevel > 0 && FlashBase != nullptr && !Unit->IsHidden());

	for (AVLKing::FRigNode& N : Unit->RigNodes)
	{
		if (!bShowFlash || N.InstBucket == INDEX_NONE || !N.InstId.IsValid() || !N.Mesh)
		{
			if (N.FlashBucket != INDEX_NONE && N.FlashId.IsValid() && Buckets.IsValidIndex(N.FlashBucket))
			{
				FBucket& FB = Buckets[N.FlashBucket];
				if (FB.ISM && FB.ISM->IsValidId(N.FlashId))
				{
					FB.ISM->RemoveInstanceById(N.FlashId);
					FB.ActiveCount = FMath::Max(0, FB.ActiveCount - 1);
				}
			}
			N.FlashBucket = INDEX_NONE;
			N.FlashId = FPrimitiveInstanceId();
			continue;
		}

		UStaticMesh* Asset = N.Mesh->GetStaticMesh();
		if (!Asset)
		{
			continue;
		}
		FBucketKey FlashKey;
		FlashKey.Mesh = Asset;
		FlashKey.TeamLook = 0;
		FlashKey.Stencil = 0;
		FlashKey.FlashLevel = NewFlashLevel;
		const int32 WantFlashBucket = FindOrCreateBucket(FlashKey, nullptr, FlashBase);
		if (WantFlashBucket == INDEX_NONE || WantFlashBucket == N.FlashBucket)
		{
			continue;
		}
		if (N.FlashBucket != INDEX_NONE && N.FlashId.IsValid() && Buckets.IsValidIndex(N.FlashBucket))
		{
			FBucket& OldFB = Buckets[N.FlashBucket];
			if (OldFB.ISM && OldFB.ISM->IsValidId(N.FlashId))
			{
				OldFB.ISM->RemoveInstanceById(N.FlashId);
				OldFB.ActiveCount = FMath::Max(0, OldFB.ActiveCount - 1);
			}
		}
		FBucket& NewFB = Buckets[WantFlashBucket];
		N.FlashId = NewFB.ISM->AddInstanceById(MakeFlashTransform(Asset, N.Sent), /*bWorldSpace=*/false);
		N.FlashBucket = WantFlashBucket;
		++NewFB.ActiveCount;
	}
}

void UVLUnitInstancer::RemoveUnit(AVLKing* Unit)
{
	if (!Unit)
	{
		return;
	}
	for (AVLKing::FRigNode& N : Unit->RigNodes)
	{
		if (N.InstBucket != INDEX_NONE && N.InstId.IsValid() && Buckets.IsValidIndex(N.InstBucket))
		{
			FBucket& B = Buckets[N.InstBucket];
			if (B.ISM && B.ISM->IsValidId(N.InstId))
			{
				B.ISM->RemoveInstanceById(N.InstId);
				B.ActiveCount = FMath::Max(0, B.ActiveCount - 1);
				++FrameRemoves;
			}
		}
		N.InstBucket = INDEX_NONE;
		N.InstId = FPrimitiveInstanceId();

		if (N.FlashBucket != INDEX_NONE && N.FlashId.IsValid() && Buckets.IsValidIndex(N.FlashBucket))
		{
			FBucket& FB = Buckets[N.FlashBucket];
			if (FB.ISM && FB.ISM->IsValidId(N.FlashId))
			{
				FB.ISM->RemoveInstanceById(N.FlashId);
				FB.ActiveCount = FMath::Max(0, FB.ActiveCount - 1);
			}
		}
		N.FlashBucket = INDEX_NONE;
		N.FlashId = FPrimitiveInstanceId();
		N.bSent = false;
		N.bSentVis = false;
	}
	Unit->InstFlashLevel = 0;
	Unit->bInstPresent = false;
}

void UVLUnitInstancer::SetUnitGI(bool bEnableGI)
{
	if (bUnitGI == bEnableGI)
	{
		return;
	}
	bUnitGI = bEnableGI;
	for (FBucket& B : Buckets)
	{
		if (B.Key.FlashLevel == 0 && B.ISM && IsValid(B.ISM))
		{
			B.ISM->bAffectDynamicIndirectLighting = bUnitGI;
			B.ISM->IndirectLightingCacheQuality = bUnitGI ? ILCQ_Point : ILCQ_Off;
			B.ISM->MarkRenderStateDirty();
		}
	}
}

void UVLUnitInstancer::EndFrame()
{
	// Support live runtime toggling of vl.Opt.UnitInstVelocity (opaque primary buckets only).
	const bool bWantVel = CVarUnitInstVelocity.GetValueOnGameThread() != 0;
	if (bWantVel != bVelocityOn)
	{
		bVelocityOn = bWantVel;
		MovedPrevFrame.Reset();
		MovedThisFrame.Reset();
		UpdatedThisFrameKeys.Reset();
		for (FBucket& B : Buckets)
		{
			if (B.Key.FlashLevel == 0 && B.ISM && IsValid(B.ISM))
			{
				B.ISM->SetHasPerInstancePrevTransforms(bVelocityOn);
			}
		}
	}
	// If per-instance velocity is enabled, settle previous transforms for limbs that stopped moving.
	if (MovedPrevFrame.Num() > 0)
	{
		for (const FPrevEntry& E : MovedPrevFrame)
		{
			const uint64 Packed = PackPrevKey(E.Bucket, E.Id);
			if (UpdatedThisFrameKeys.Contains(Packed))
			{
				continue;
			}
			if (Buckets.IsValidIndex(E.Bucket))
			{
				FBucket& B = Buckets[E.Bucket];
				if (B.ISM && B.ISM->IsValidId(E.Id))
				{
					const int32 Idx = B.ISM->GetInstanceIndexForId(E.Id);
					if (B.ISM->PerInstancePrevTransform.IsValidIndex(Idx))
					{
						B.ISM->PerInstancePrevTransform[Idx] = E.LastTransform.ToMatrixWithScale();
						B.DirtyIndices.Add(Idx);
					}
				}
			}
		}
		MovedPrevFrame.Reset();
	}
	if (MovedThisFrame.Num() > 0)
	{
		MovedPrevFrame = MoveTemp(MovedThisFrame);
		MovedThisFrame.Reset();
		UpdatedThisFrameKeys.Reset();
	}
	// Commit each modified bucket's sparse dirty runs via BatchUpdateInstancesData:
	// avoids flagging unmoved middle instances when sparse units in a bucket move.
	for (FBucket& B : Buckets)
	{
		if (B.DirtyIndices.Num() > 0 && B.ISM)
		{
			const int32 Count = B.ISM->PerInstanceSMData.Num();
			if (Count > 0)
			{
				B.DirtyIndices.Sort();
				int32 RunLo = INDEX_NONE, RunHi = INDEX_NONE;
				for (int32 RawIdx : B.DirtyIndices)
				{
					if (RawIdx < 0 || RawIdx >= Count)
					{
						continue;
					}
					if (RunLo == INDEX_NONE)
					{
						RunLo = RunHi = RawIdx;
					}
					else if (RawIdx <= RunHi + 12)
					{
						RunHi = FMath::Max(RunHi, RawIdx);
					}
					else
					{
						B.ISM->BatchUpdateInstancesData(RunLo, RunHi - RunLo + 1, &B.ISM->PerInstanceSMData[RunLo], /*bMarkRenderStateDirty=*/false, /*bTeleport=*/false);
						RunLo = RunHi = RawIdx;
					}
				}
				if (RunLo != INDEX_NONE)
				{
					B.ISM->BatchUpdateInstancesData(RunLo, RunHi - RunLo + 1, &B.ISM->PerInstanceSMData[RunLo], /*bMarkRenderStateDirty=*/false, /*bTeleport=*/false);
				}
			}
			B.DirtyIndices.Reset();
		}
	}
	++FrameIndex;
	FrameUpdates = FrameAdds = FrameRemoves = 0;
}

FString UVLUnitInstancer::Describe() const
{
	int32 OpaqueBuckets = 0, ActiveOpaqueBuckets = 0, FlashBuckets = 0, ActiveFlashBuckets = 0;
	int32 OpaqueInsts = 0, FlashInsts = 0, DepthBuckets = 0, DepthInsts = 0;
	for (const FBucket& B : Buckets)
	{
		const int32 Cnt = B.ISM ? B.ISM->GetInstanceCount() : 0;
		if (B.Key.FlashLevel == 0)
		{
			++OpaqueBuckets;
			OpaqueInsts += Cnt;
			if (Cnt > 0)
			{
				++ActiveOpaqueBuckets;
				if (B.Key.Stencil != 0)
				{
					++DepthBuckets;
					DepthInsts += Cnt;
				}
			}
		}
		else
		{
			++FlashBuckets;
			FlashInsts += Cnt;
			if (Cnt > 0)
			{
				++ActiveFlashBuckets;
			}
		}
	}
	return FString::Printf(TEXT("enabled=%d, opaque=%d/%d buckets (%d insts, %d CustomDepth buckets / %d insts), flash=%d/%d buckets (%d insts)"),
		IsEnabled() ? 1 : 0, ActiveOpaqueBuckets, OpaqueBuckets, OpaqueInsts, DepthBuckets, DepthInsts,
		ActiveFlashBuckets, FlashBuckets, FlashInsts);
}
