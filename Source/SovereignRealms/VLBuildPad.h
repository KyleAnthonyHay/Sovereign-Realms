#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLBuildPad.generated.h"

class AStaticMeshActor;

/**
 * THE GROUND UNDER A BUILDING RAISED IN THE MATCH (the owner, 10 Dec 2026: "the building should dig into the ground ...
 * or slightly change the land around it. That might be a better way"). Placement forgives a footprint uneven by up to
 * VLBuild::LevelTolerance and stands the building on the highest ground under it (UVLConstruction::CheckPlacement), so
 * on a gentle slope its low side stood over a gap of up to a few slabs. Now the land is raised to meet it: a terrace of
 * the map's own 50 cm columns (the ground's lattice, found from the chunk under it), every column under the footprint
 * that lies lower brought up to the building's floor, and an apron round it stepping down half a slab a column (at
 * most ApronRings columns out) until it meets the ground; the apron leaves alone ground that falls away by more than
 * MaxApronFill (a step of the land's own) and the columns beside anything standing on the ground (a map's rock, barrel,
 * hay, wall: never buried). Its faces are the ground's own: the material of the face each
 * column stands on, with the ground's vertex layout (UV1, UV2: a side's own metres, so M_RD_Ground draws a riser's turf
 * and bank as on any slab step; a top is a top), so it reads as the slope cut to a level, not as a plinth.
 *
 * Why raised land and not a building sunk to its lowest point: the ground is baked static Nanite chunks (the new maps)
 * or level blocks (the older ones), which cannot be cut at runtime; and a building sunk under the high side would have
 * that ground through the floor of its open yards (the barracks' and ranges' yards, a farm's fields). Raising the low
 * side only adds geometry, keeps every footprint's floor clear, and is the "change the land around it" the owner
 * preferred.
 *
 * Deterministic: a pad depends on its building's mesh, place and turn, and on the map's own ground alone (other pads,
 * buildings raised in the match, their props, units and trees are looked through), so the host, a joining player and a
 * saved game all raise the same terrace whatever the order buildings arrive in. Nothing is replicated or saved: it is
 * raised again wherever its building is (UVLConstruction::PlaceBuilding, RestoreBuilding, Rotate).
 *
 * The pad is an actor of its own tagged Ground and Pad (the path grid walks on it, a placement stands on it, the
 * collapse's dust reads its material as the ground's), its collision its own faces. The plants of the map's forests
 * (AVLForest undergrowth: Foliage Type 1's grass, flowers, stones) on the apron are lifted onto it; under the footprint
 * they were taken away with the trees already. It stays when its building falls or is pulled down (the ruin's ground);
 * it goes, its plants set down again, when its building's actor goes (a site cancelled, a joining game's copy
 * replaced) or the building is turned (raised again where it stands now). Console: vl.BuildPads (0 off), vl.Pads.
 */
UCLASS()
class SOVEREIGNREALMS_API UVLBuildPads : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLBuildPads* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Deinitialize() override;

	/** The ground's columns and the apron's steps (cm). */
	static constexpr float Cell = 50.f;
	static constexpr float ApronDrop = 25.f;        // half a slab down each column out
	static constexpr int32 ApronRings = 3;
	static constexpr float MaxApronFill = 50.f;     // round the footprint, ground further down than this is a step of its own: left as it is

	/** The top the land is raised to at a point Outside cm beyond a footprint whose floor is at Top (Chebyshev distance
	 *  from the footprint's box, measured at a column's middle); false beyond the apron. The ghost's preview uses it. */
	static bool ApronTop(float Top, float Outside, float& OutTop);

	/** Raises (again) the pad of a building raised in the match, as it stands now (its old one goes first). Returns the
	 *  ground that changed (not valid: nothing was raised), for the path grid. */
	FBox2D Raise(AActor* Building);
	/** Takes its pad away (its plants set down again). Returns the ground that changed. */
	FBox2D Lower(const AActor* Building);
	AActor* PadOf(const AActor* Building) const;
	static bool IsPad(const AActor* A);
	void LogPads() const;

private:
	UFUNCTION()
	void OnBuildingDestroyed(AActor* Gone);

	struct FColumn
	{
		FVector2D At = FVector2D::ZeroVector;       // its middle
		float Top = 0.f;                            // raised to
		float Ground = 0.f;                         // the map's own ground there
	};
	struct FPad
	{
		TWeakObjectPtr<AStaticMeshActor> Actor;
		TArray<FColumn> Columns;
		FBox2D Area = FBox2D(ForceInit);
		FVector2D Phase = FVector2D::ZeroVector;    // the lattice's offset
	};
	TMap<TWeakObjectPtr<const AActor>, FPad> Pads;

	/** The forests' undergrowth standing on the pad's raised columns: lifted onto them (bUp), or set down again. */
	int32 MovePlants(const FPad& Pad, bool bUp) const;
};
