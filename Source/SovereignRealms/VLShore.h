#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLShore.generated.h"

class AActor;
class UStaticMesh;

/**
 * The shorelines (the owner's call, 2026-11-29, References: Saved/AgentRefs/shoreline_reference.png): where the land
 * met the sea it was a stone cliff straight into the water on every map. Now a beach lies at the water's edge: sand,
 * a wet band of it along the waterline (the water's own foam breaks on it: UVLWaterLook measures the shore from what
 * stands in the water, so it follows the sand), small clusters of stone and tufts of grass on the dry sand, and the
 * land coming down to it in blocky terraces of grass and earth where it is low. Where the land is a cliff (more than
 * TerraceRim over the sea: the plains of the Realm, the bluffs and plateaus of the Highlands and Realm v3) the cliff
 * stands, with the beach and two steps of stone rubble at its foot.
 *
 * It is made when play starts, for whatever level is open (the maps' ground is baked by the Blender scripts into
 * their files; nothing in them changes): the level is sampled from above round the water's edge on the ground's own
 * 50 cm blocks, and the shore is built as voxel meshes in the ground's style (the same textures, laid out in world
 * space on the same texel grid, the same cell-to-cell tint and corner shading), one static mesh actor per 26 m tile,
 * tagged Ground and with full collision, before anything samples the level: the path grid (units stand on the sand
 * where they can reach it, and clicks land on it), the fog, the cameras, the ships' chart (no hull sails onto a
 * beach), the water's shore measure. The beach keeps clear of the quays, piers, docks and bridges (a hull's length
 * round anything paved at the water: the ships' berths stay as they were) and of what else stands at the water.
 *
 * Only the sea gets a beach (the lowest water of the level); rivers, brooks and ponds above it keep their banks.
 * The hidden walls of the levels stand where they stood, so where units could not reach the water before they still
 * cannot: the beaches change the look, not the ways.
 *
 * Console: vl.Shore (what was built), vl.Shore rebuild | clear (then the path grid and the water are measured again).
 * vl.Shore.On 0 in the command line / console before a level opens: no beaches.
 */
UCLASS()
class SOVEREIGNREALMS_API UVLShore : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLShore* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	/** Samples the level and builds the shore (again: the old one goes first). */
	void Build();
	/** Takes the shore away. */
	void Clear();
	bool IsBuilt() const { return Actors.Num() > 0; }
	FString Describe() const;

	/** The height of the beach's dry sand over the sea (cm), and of the wet band at the waterline. */
	static constexpr float BeachUp = 50.f;
	static constexpr float WetUp = 25.f;
	/** Land this high over the sea at the water's edge, or lower, steps down to the beach in terraces; higher keeps its cliff. */
	static constexpr float TerraceRim = 260.f;

private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> Actors;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMesh>> Meshes;

	float SeaZ = 0.f;
	int32 Tiles = 0, Columns = 0, Quads = 0, Pebbles = 0, Tufts = 0, Terraced = 0, Cliffs = 0;
	double BuildMs = 0.0;
	FString Why;
};
