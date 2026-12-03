#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VLDestruction.generated.h"

class AActor;
class UBoxComponent;
class UNiagaraComponent;
class UStaticMesh;
class UStaticMeshComponent;
struct FVLBuildingState;

/**
 * WHAT A BUILDING LOOKS LIKE AS IT IS HURT AND AS IT FALLS (the owner's brief of 2026-12-03; README, "Effects").
 *
 *   struck          an arrow in its wall: a few chips of what it is built of (ArrowHit: NS_Impact_Wood / _Stone, thrown
 *                   off the wall where the arrow went in); a catapult's stone: lumps of masonry and dust where it
 *                   came down on the roof or the wall (StoneHit: NS_Debris_Burst and chips; on open ground clods of
 *                   earth, NS_Impact_Dirt)
 *   damaged         by its health (TickStates, five times a second): whole above 66%; SMOKING below 66% (a thin
 *                   column of smoke from each roof); BURNING below 33% (flames on the roofs and in the windows,
 *                   sparks, the smoke). Mended, it goes back. The places come from its sections (the roofs: the
 *                   upper sections; the windows: the long walls of the lower ones), so every building has them
 *   destroyed       ITS SECTIONS FALL (BeginCollapse, called by UVLBattle::TickCollapse on the collapse's first frame;
 *                   the owner: "define detachable sections for each building model, such as roof sections, walls, or
 *                   towers, then let physics handle their fall"). The building's own mesh is hidden and its sections
 *                   stand in its place, each a rigid body (Chaos) with a box for its shape: the upper ones are thrown
 *                   off first, the lower ones topple a moment later. They strike the ground and each other, never the
 *                   troops; a section that has come to rest (or has had its seconds) sinks into the ground and is
 *                   gone. What does not fall (the yard, the fences, the fields: the section "Base") sinks as the
 *                   whole building did before. Dust rolls out at the foot (NS_Dust_Burst), and a puff where each
 *                   section comes to rest. The footprint is freed by the battle as before, 2.6 s after the fall began
 *
 * The sections: /Game/FX/vfx/Break/<mesh>_Brk1..N and <mesh>_BrkBase, cut from each building's mesh by
 * Tools/fx/building_breaks.py (2 for a small building, 3 or 4 for a large one), in the building's own space. A
 * building with none (a mine: it never falls) slumps into the ground as before.
 *
 * THE BUDGET (a large battle: many buildings falling at once):
 *   vl.FX.Break.MaxCollapses   buildings whose sections are falling at one time (5); one more slumps the old way
 *   vl.FX.Break.MaxBodies      rigid bodies in the world at one time (20)
 *   vl.FX.Break.Distance       a building farther than this from the camera slumps the old way (cm, 30000)
 *   vl.FX.Break.Seconds        the longest a section stays a rigid body (3.2 s); they sleep early (a high sleep
 *                              threshold, damping) and the bodies are recycled (a pool of section actors)
 *   vl.FX.State.MaxBuildings   damaged buildings that smoke or burn at one time (14, the nearest to the camera)
 *   vl.FX.State.Distance       none farther than this from the camera (cm, 40000)
 * and every effect goes through UVLFX (pooled, capped per kind, culled by distance).
 *
 * Multiplayer: nothing here is replicated or needs to be. Each game shows the fall of what its own copy of the battle
 * says has fallen (the joining game's copy collapses by the same UVLBattle::TickCollapse), and the states from its own
 * copy's health. The bodies touch no unit and nothing of the game's rules.
 *
 * Console: `vl.FX` (what is alive, the sections and bodies), `vl.FX play <name> X Y Z`, `vl.FX health <0..1> [enemy|all]`
 * (set every building's health to that share), `vl.FX collapse [n|all] [enemy|mine|any] [X Y]` (the n buildings
 * nearest the camera, or that point, fall; never a castle), `vl.FX list`, `vl.FX arrow X Y Z`, `vl.FX stone X Y Z`.
 */
UCLASS()
class SOVEREIGNREALMS_API UVLDestruction : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UVLDestruction* Get(const UObject* WorldContext);
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Tick(float DeltaSeconds) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UVLDestruction, STATGROUP_Tickables); }
	virtual void Deinitialize() override;

	/** The first frame of a building's collapse. True: its sections fall in its place (its own mesh is hidden and
	 *  stays where it stands: the battle only runs its clock). False: the battle slumps it into the ground as before. */
	bool BeginCollapse(const FVLBuildingState& B);
	/** Are this building's sections falling in its place (BeginCollapse said so)? */
	bool Owns(const AActor* Building) const;

	/** An arrow went into a building's wall at a point (Normal: out of the wall). */
	static void ArrowHit(const UObject* WorldContext, AActor* Building, const FVector& At, const FVector& Normal);
	/** A catapult's stone came down at a point: on Building (null: open ground). Returns where the burst was put
	 *  (on a building: its roof or wall top over the point). */
	static FVector StoneHit(const UObject* WorldContext, AActor* Building, const FVector& At);

	/** Where a building's first roof is (where its smoke rises); with no sections, where it stands. */
	FVector RoofPoint(const AActor* Building);
	void LogStats() const;
	int32 NumBodies() const;
	int32 NumCollapses() const { return Collapses.Num(); }

private:
	/** A building mesh's sections and the places its smoke and flames come from (the mesh's own space). */
	struct FBreakSet
	{
		TArray<UStaticMesh*> Falling;
		UStaticMesh* Base = nullptr;
		TArray<FVector> Roofs;          // where smoke rises and the roof burns
		TArray<FVector> Windows;        // where flames show in the walls
	};
	/** A section in the world: a box that falls with the section's mesh on it (or, the base, a mesh that sinks). */
	struct FChunk
	{
		TWeakObjectPtr<AActor> Actor;
		TWeakObjectPtr<UBoxComponent> Box;
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
		TWeakObjectPtr<AActor> Building;
		bool bFalls = true;
		float Age = 0.f;
		float Delay = 0.f;              // seconds it stands before it is let go
		float Life = 3.f;               // the longest it is a rigid body
		float Sink = -1.f;              // seconds into its sinking; < 0: not yet
		float SinkSeconds = 1.5f;
		float Depth = 300.f;
		FVector SinkFrom = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		FVector Spin = FVector::ZeroVector;
		bool bLoose = false;
	};
	struct FCollapse
	{
		TWeakObjectPtr<AActor> Building;
		float Age = 0.f;
	};
	struct FBurn
	{
		TWeakObjectPtr<AActor> Building;
		int32 State = 0;
		TArray<TWeakObjectPtr<UNiagaraComponent>> Loops;
	};

	const FBreakSet* SetFor(const UStaticMesh* Mesh);
	/** Asks for a building mesh's sections to be loaded in the background (once), so that no frame waits for them. */
	void Preload(const UStaticMesh* Mesh);
	AActor* TakeChunkActor(UBoxComponent*& OutBox, UStaticMeshComponent*& OutMesh);
	void TickChunks(float Dt);
	void TickStates();
	void StopBurn(FBurn& Burn);
	void StartBurn(FBurn& Burn, int32 State);

	TMap<FName, FBreakSet> Sets;
	TSet<FName> Preloaded;                              // building meshes whose sections were asked for
	UPROPERTY()
	TArray<TObjectPtr<UStaticMesh>> KeptMeshes;         // (the sections' meshes, kept loaded)
	UPROPERTY()
	TArray<TObjectPtr<AActor>> FreeActors;              // section actors waiting to be used again
	TArray<FChunk> Chunks;
	TArray<FCollapse> Collapses;
	TArray<FBurn> Burning;
	float StateClock = 0.f;
	int32 Broken = 0, Slumped = 0;
	// what the falls cost (vl.FX): the frames while sections were falling, against the frames just before
	struct FCost
	{
		int32 Frames = 0;
		double Sum = 0.0, Worst = 0.0, Own = 0.0, Clock = 0.0, WorstAt = 0.0, WorstLater = 0.0;
		int32 PeakBodies = 0, PeakCollapses = 0;
	};
	FCost Falling, LastFall;
	double CalmFrame = 0.0;         // seconds a frame, smoothed, while nothing falls
};
