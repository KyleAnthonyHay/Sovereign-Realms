#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLTrees.generated.h"

class AVLForest;
class AVLKing;
class UHierarchicalInstancedStaticMeshComponent;
class UStaticMeshComponent;

/**
 * One tree of a forest taken out of its instanced components so that Builders can fell it (VLTrees.h): its trunk and
 * crown as two meshes of their own, where and as the instances stood (the trunk collides as before, so the path grid
 * does not change). It leans a little as the work goes on, then falls over about a second, sinks and goes with a
 * puff of the forest's dust.
 */
UCLASS(NotBlueprintable)
class SOVEREIGNREALMS_API AVLTree : public AActor
{
	GENERATED_BODY()

public:
	AVLTree();
	virtual void Tick(float DeltaSeconds) override;

	/** Takes on one tree's look: the forest's trunk and crown components (Crown may be null), the instance's world transform. */
	void Setup(AVLForest* InForest, const UHierarchicalInstancedStaticMeshComponent* TrunkFrom, const UHierarchicalInstancedStaticMeshComponent* CrownFrom,
		const FTransform& T, float InReach, TCHAR InKind);
	/** Standing (not falling, not gone): Builders can work at it. */
	bool IsStanding() const { return !bFalling && IsValid(this) && !IsActorBeingDestroyed(); }
	/** It falls away from Away (a direction on the ground), sinks and goes (collision off at once). */
	void Fell(const FVector& Away);
	/** Its lean for the work done so far (Frac 0..1). */
	void ShowWork(float Frac);
	/** Where its trunk stands (the instance's origin: the foot of the trunk). */
	FVector Foot() const { return Base.GetLocation(); }
	/** How tall it is, cm (the crown's top over its foot). */
	float Tall() const;
	/** The ground its trunk and roots take (the path grid is sampled again there when it goes). */
	FBox2D Ground() const;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Trunk;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Crown;

	TWeakObjectPtr<AVLForest> Forest;
	FTransform Base;
	float Reach = 0.f;          // (the forest kind's, at scale 1: for clearing round a building, AVLForest::ClearTrees)
	float Scale = 1.f;
	TCHAR Kind = TEXT('A');
	float Seconds = 12.f;       // to fell it with one Builder (UVLTrees::ClearSeconds)

	// the work done on it (UVLTrees::AddWork)
	float Done = 0.f;
	uint64 Frame = 0;           // the frame its Builders last worked it, and how many did then (VLBuild::PerBuilding)
	int32 InFrame = 0;
	float NextChips = 0.f;
	FVector Away = FVector::ZeroVector;     // the way it leans and falls (away from the first Builder at it)

private:
	bool bFalling = false;
	float FallClock = 0.f;
};

/**
 * Felling trees (the owner's call, 2026-12-02: "have builders be able to clear trees"). The trees of a level's forest
 * (AVLForest: instances of SM_Tree2_<k>_Trunk and _Leaves) block walking; Builders take one down, as they clear a rock
 * (VLRocks.h):
 *
 *   ordering   select Builders and right-click a tree, its trunk or its crown (AVLKing::OrderOn: the pointer's ray
 *              against each tree's trunk and crown boxes; Shift: on the end of their queues). The tree is taken out of
 *              the forest's components as an AVLTree actor, which UVLBuilderWork takes as its job
 *   the work   by its kind, with one Builder: D 6 s, C 8 s, A and B 12 s, times its scale; each Builder at it adds as
 *              much again (VLBuild::ExtraSpeed), up to VLBuild::PerBuilding. It leans a little as they work, chips fly
 *   felled     it falls away from them over a second and sinks, with the forest's dust; its trunk stops nothing from the
 *              first moment, and the path grid is sampled again round it. Free
 *   saved      the felled trees and the work on others, by where their trunks stood (UVLSaveGame::TreesCleared,
 *              TreeWorkAt, TreeWork; a queued one: FVLSavedTask::Tree)
 *   multiplayer the joining player's order goes to the host (EVLNetOrder::ClearTree, the trunk's place); a tree felled on
 *              the host falls there too (AVLPlayerController::ClientTreeCleared), and a rejoin is told the felled ones
 * Console: vl.Trees (how many, felled, at work), vl.Trees clear | near | order (the tree nearest the played unit).
 */
UCLASS()
class SOVEREIGNREALMS_API UVLTrees : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLTrees* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Deinitialize() override;

	/** Seconds to fell a tree with one Builder: by its kind (D 6, C 8, A and B 12), times its scale. */
	static float ClearSeconds(TCHAR Kind, float Scale);
	/** A tree Builders can work at (an AVLTree still standing). */
	static bool IsTree(const AActor* Actor);

	/** A tree of the forest (still an instance, or already taken out). */
	struct FHit
	{
		AVLTree* Tree = nullptr;                // taken out already
		int32 Pick = INDEX_NONE;                // or: one of the forest's (Picks)
		FVector Foot = FVector::ZeroVector;
		float Scale = 1.f;
		TCHAR Kind = TEXT('A');
		bool IsValid() const { return Tree != nullptr || Pick != INDEX_NONE; }
	};
	/** The tree the ray (Origin, unit Dir) meets first within MaxT: its trunk's or its crown's box. */
	bool PickOnRay(const FVector& Origin, const FVector& Dir, float MaxT, FHit& Out);
	/** The tree whose trunk stands nearest Point, within Radius (on the ground plane). */
	bool PickNear(const FVector& Point, float Radius, FHit& Out);
	/** The tree as an actor Builders can be sent to (taken out of the forest's components if it is still an instance). */
	AVLTree* Take(const FHit& Hit);
	/** A standing tree by where its trunk stands (a saved game's queued "fell it", the host's word): taken out. */
	AVLTree* FindTree(const FVector& Foot);

	/** The closest point of its trunk to From, on the ground plane (and the distance to it). */
	static float DistanceTo(const AActor* Tree, const FVector& From, FVector* OutPoint = nullptr);
	/** The Builders among Units go and fell the tree standing at Foot (bQueue: on the end of their queues). */
	bool OrderClear(const TArray<AVLKing*>& Units, const FVector& Foot, bool bQueue = false);
	/** A Builder at the tree gives it a frame of work (UVLBuilderWork); true when that felled it. */
	bool AddWork(AActor* Tree, const AVLKing* Builder, float Dt);
	struct FWorkView
	{
		AActor* Tree = nullptr;
		float Frac = 0.f;
		int32 Builders = 0;
	};
	/** The trees taken out (ordered, at work, half felled): how far along, and how many Builders work at each now. */
	void GetWork(TArray<FWorkView>& Out) const;
	/** It is felled now (bQuiet: it simply goes, no fall, no dust, and the caller samples the grid: OutChanged). */
	void Clear(AVLTree* Tree, bool bQuiet = false, FBox2D* OutChanged = nullptr);
	/** The tree standing at Foot is felled (the host's word on the joining player's game; a saved game's felled ones). */
	bool ClearAt(const FVector& Foot, bool bQuiet, FBox2D* OutChanged = nullptr);

	// ---- saved games
	void SaveTo(TArray<FVector>& OutCleared, TArray<FVector>& OutWorkAt, TArray<float>& OutWork) const;
	/** The saved state on a fresh map: the felled trees go (silently; their ground added to OutChanged for the grid). */
	void RestoreFrom(const TArray<FVector>& InCleared, const TArray<FVector>& WorkAt, const TArray<float>& InWork, TArray<FBox2D>& OutChanged);
	const TArray<FVector>& GetCleared() const { return Cleared; }

	int32 NumStanding();
	void LogStatus();

private:
	/** Each tree of the forests, for picking: its trunk's and its crown's boxes in the world. Read again whenever the
	 *  forests' trunk count has changed (a tree taken out, trees cleared for a building). */
	struct FPick
	{
		TWeakObjectPtr<AVLForest> Forest;
		int32 TrunkKind = INDEX_NONE;       // AVLForest::Kinds
		int32 CrownKind = INDEX_NONE;
		FVector Foot = FVector::ZeroVector;
		float Scale = 1.f;
		TCHAR Kind = TEXT('A');
		FBox TrunkBox = FBox(ForceInit);
		FBox CrownBox = FBox(ForceInit);
	};
	void RefreshPicks();
	TArray<FPick> Picks;
	int32 PickedCount = INDEX_NONE;
	TArray<TWeakObjectPtr<AVLTree>> Taken;
	TArray<FVector> Cleared;
};
