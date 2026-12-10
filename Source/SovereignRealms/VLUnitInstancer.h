#pragma once

#include "CoreMinimal.h"
#include "InstanceDataTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLUnitInstancer.generated.h"

class AActor;
class AVLKing;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * Shared instanced rendering for unit figure parts (FP-15).
 *
 * A Sovereign Realms unit is 14 to 38 rigid voxel parts. Rendering every troop with individual
 * UVLPartMeshComponents produces 7,000+ movable primitives and 17,000+ uninstanced CustomDepth
 * draw calls in a 200-troop battle (the main Render Thread bottleneck in UE 5.9).
 *
 * UVLUnitInstancer pools UInstancedStaticMeshComponents by (StaticMesh, TeamLook, CustomDepthStencil,
 * FlashLevel) on a single world-origin host actor. Each unit's FRigNode stores its persistent
 * FPrimitiveInstanceId so transform updates flow directly through UE 5.9's incremental
 * FPrimitiveInstanceDataManager without proxy recreation. Hit-flashing uses lightweight
 * shadowless/no-depth translucent overlay buckets so primary instances never churn buckets.
 *
 * Locally player-controlled / first-person units keep their own UVLPartMeshComponents so
 * SetOwnerNoSee, hidden shadows, and the FP view model work identically.
 * Toggle with `vl.Opt.UnitInstancing 0|1` (default 1).
 */
UCLASS()
class SOVEREIGNREALMS_API UVLUnitInstancer : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLUnitInstancer* Get(const UObject* WorldContext);
	static bool IsEnabled();

	virtual void Deinitialize() override;

	/** Sync one rig node's primary (and optional hit-flash overlay) instance transform & visibility.
	 *  Called on the Game Thread from AVLKing::RigFlushFinish. */
	void SyncNode(AVLKing* Unit, int32 NodeIndex, const FTransform& MeshWorld, bool bVisible, bool bTeleport);

	/** Move a unit's active instances when its team look or custom-depth stencil changes. */
	void RefreshUnitLook(AVLKing* Unit);

	/** Update a unit's hit-flash overlay level (0 = off, 1..4 = quantized FlashMID strength). */
	void SyncUnitFlash(AVLKing* Unit, uint8 NewFlashLevel);

	/** Remove every primary and flash instance owned by Unit (on hide, death cleanup, EndPlay, or switching to components). */
	void RemoveUnit(AVLKing* Unit);

	/** Update bAffectDynamicIndirectLighting / IndirectLightingCacheQuality across all opaque buckets. */
	void SetUnitGI(bool bEnableGI);

	/** Called once at the end of AVLKing::RigLateUpdate to settle previous-frame transforms for TSR velocity. */
	void EndFrame();

	/** Diagnostic summary for `vl.InstStats`. */
	FString Describe() const;

private:
	static constexpr int32 NumFlashLevels = 4;

	struct FBucketKey
	{
		TWeakObjectPtr<UStaticMesh> Mesh;
		uint8 TeamLook = 0;     // 0 = mesh default mats, 1 = enemy cloth mats
		uint8 Stencil = 0;      // 0 = no CustomDepth, 1 = player silhouette, 2 = occluder
		uint8 FlashLevel = 0;   // 0 = normal opaque, 1..4 = hit-flash translucent overlay

		bool operator==(const FBucketKey& O) const
		{
			return Mesh == O.Mesh && TeamLook == O.TeamLook && Stencil == O.Stencil && FlashLevel == O.FlashLevel;
		}
	};

	friend uint32 GetTypeHash(const FBucketKey& K)
	{
		uint32 H = GetTypeHash(K.Mesh);
		H = HashCombine(H, uint32(K.TeamLook) | (uint32(K.Stencil) << 8) | (uint32(K.FlashLevel) << 16));
		return H;
	}

	struct FBucket
	{
		FBucketKey Key;
		TObjectPtr<UInstancedStaticMeshComponent> ISM = nullptr;
		int32 ActiveCount = 0;
		int32 DirtyMin = MAX_int32;
		int32 DirtyMax = INDEX_NONE;
	};

	struct FPrevEntry
	{
		int32 Bucket = INDEX_NONE;
		FPrimitiveInstanceId Id;
		FTransform LastTransform;
	};

	void EnsureHost();
	int32 FindOrCreateBucket(const FBucketKey& Key, const UStaticMeshComponent* TemplateMesh, UMaterialInterface* FlashMat);
	UMaterialInstanceDynamic* GetFlashMID(UMaterialInterface* BaseFlashMat, uint8 FlashLevel);
	static uint8 ComputeTeamLook(const AVLKing* Unit);
	static uint8 ComputeStencil(const AVLKing* Unit);

	UPROPERTY(Transient)
	TObjectPtr<AActor> HostActor;

	TArray<FBucket> Buckets;
	TMap<FBucketKey, int32> BucketMap;

	// Shared quantized hit-flash MIDs per base FlashMaterial (4 levels: 0.25, 0.50, 0.75, 1.00 of HitFlashStrength)
	struct FFlashPalette
	{
		TObjectPtr<UMaterialInstanceDynamic> Levels[NumFlashLevels] = {};
	};
	TMap<TWeakObjectPtr<UMaterialInterface>, FFlashPalette> FlashPalettes;

	// Per-frame previous-transform settling for crisp TSR motion vectors
	uint64 FrameIndex = 1;
	TArray<FPrevEntry> MovedPrevFrame;
	TArray<FPrevEntry> MovedThisFrame;
	TSet<uint64> UpdatedThisFrameKeys;

	bool bUnitGI = false;
	int32 FrameUpdates = 0;
	int32 FrameAdds = 0;
	int32 FrameRemoves = 0;
};
